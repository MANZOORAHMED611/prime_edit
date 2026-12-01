#include "utf8scan.h"

#include <QStringDecoder>

#include <algorithm>
#include <cstring>

namespace {

bool isContinuation(unsigned char c)
{
    return (c & 0xC0) == 0x80;
}

// Length of the well-formed sequence at p (Unicode Table 3-7), or 0. The
// second-byte ranges exclude overlongs (E0, F0), surrogates (ED) and values
// above U+10FFFF (F4).
int sequenceLength(const unsigned char *p, qint64 available)
{
    const unsigned char lead = p[0];
    int length = 0;
    unsigned char low = 0x80;
    unsigned char high = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        low = lead == 0xE0 ? 0xA0 : low;
        high = lead == 0xED ? 0x9F : high;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        low = lead == 0xF0 ? 0x90 : low;
        high = lead == 0xF4 ? 0x8F : high;
    } else {
        return 0;
    }
    if (available < length || p[1] < low || p[1] > high)
        return 0;
    for (int k = 2; k < length; ++k) {
        if (!isContinuation(p[k]))
            return 0;
    }
    return length;
}

bool asciiWord(const unsigned char *p)
{
    quint64 word;
    std::memcpy(&word, p, sizeof word);
    return (word & 0x8080808080808080ULL) == 0;
}

// Counted in 64 KiB blocks into a 32-bit total so the compiler vectorises the
// inner loop; std::count's 64-bit accumulator ran at under 2 GB/s.
qint64 countByte(const char *data, qint64 size, char byte)
{
    constexpr qint64 kBlock = 64 * 1024;
    qint64 total = 0;
    for (qint64 at = 0; at < size; at += kBlock) {
        const qint64 end = std::min(size, at + kBlock);
        quint32 block = 0;
        for (qint64 i = at; i < end; ++i)
            block += data[i] == byte;
        total += block;
    }
    return total;
}

} // namespace

namespace Utf8Scan {

Validation validate(const char *data, qint64 size)
{
    const auto *p = reinterpret_cast<const unsigned char *>(data);
    qint64 units = 0;
    qint64 i = 0;
    while (i < size) {
        if (size - i >= 8 && asciiWord(p + i)) {
            i += 8;
            units += 8;
            continue;
        }
        if (p[i] < 0x80) {
            ++i;
            ++units;
            continue;
        }
        const int length = sequenceLength(p + i, size - i);
        if (length == 0)
            return {};
        i += length;
        units += length == 4 ? 2 : 1;
    }
    return {true, units};
}

// The common case, a file with no CR, is two vectorised passes and no writes.
EolCounts normaliseEols(QByteArray &bytes)
{
    EolCounts counts;
    const char *first = static_cast<const char *>(std::memchr(bytes.constData(), '\r', size_t(bytes.size())));
    if (!first) {
        counts.lf = countByte(bytes.constData(), bytes.size(), '\n');
        return counts;
    }
    const qint64 start = first - bytes.constData();
    counts.lf = countByte(bytes.constData(), start, '\n');
    char *d = bytes.data();
    const qint64 n = bytes.size();
    qint64 out = start;
    for (qint64 in = start; in < n; ++in) {
        const char c = d[in];
        if (c == '\r') {
            const bool crlf = in + 1 < n && d[in + 1] == '\n';
            ++(crlf ? counts.crlf : counts.cr);
            in += crlf ? 1 : 0;
            d[out++] = '\n';
        } else {
            counts.lf += c == '\n';
            d[out++] = c;
        }
    }
    bytes.truncate(out);
    return counts;
}

bool hasNulBesideLineBreak(const char *data, qint64 size)
{
    const auto isBreak = [](char c) { return c == '\r' || c == '\n'; };
    const char *end = data + size;
    for (const char *p = data; p < end; ++p) {
        p = static_cast<const char *>(std::memchr(p, '\0', size_t(end - p)));
        if (!p)
            return false;
        if ((p > data && isBreak(p[-1])) || (p + 1 < end && isBreak(p[1])))
            return true;
    }
    return false;
}

// Splits on LF with memchr; only a segment longer than the best so far is
// scanned again for CR, which only T1.8 text (kept unnormalised) contains.
qint64 longestLine(const char *data, qint64 size)
{
    const auto find = [data](char byte, qint64 from, qint64 to) {
        const void *hit = std::memchr(data + from, byte, size_t(to - from));
        return hit ? static_cast<const char *>(hit) - data : to;
    };
    qint64 longest = 0;
    for (qint64 line = 0; line <= size;) {
        const qint64 stop = find('\n', line, size);
        if (stop - line > longest) {
            for (qint64 seg = line; seg <= stop;) {
                const qint64 segEnd = find('\r', seg, stop);
                longest = std::max(longest, segEnd - seg);
                seg = segEnd + 1;
            }
        }
        line = stop + 1;
    }
    return longest;
}

QByteArray reflow(const QByteArray &bytes, qint64 width)
{
    QByteArray out;
    out.reserve(bytes.size() + bytes.size() / width + 1);
    qint64 run = 0;
    for (const char c : bytes) {
        if (c == '\n') {
            run = 0;
        } else {
            if (run >= width && !isContinuation(static_cast<unsigned char>(c))) {
                out.append('\n');
                run = 0;
            }
            ++run;
        }
        out.append(c);
    }
    return out;
}

// Two passes: count the breaks to size the result exactly, then write the
// prefix and the converted text into that one array.
QByteArray convertEols(const char *data, qint64 size, const QByteArray &ending, const QByteArray &prefix)
{
    qint64 breaks = 0;
    qint64 crlf = 0;
    for (qint64 i = 0; i < size; ++i) {
        if (data[i] == '\r' || data[i] == '\n') {
            ++breaks;
            if (data[i] == '\r' && i + 1 < size && data[i + 1] == '\n') {
                ++crlf;
                ++i;
            }
        }
    }
    QByteArray out(prefix.size() + size - crlf - breaks + breaks * ending.size(), Qt::Uninitialized);
    char *w = std::copy(prefix.constData(), prefix.constData() + prefix.size(), out.data());
    for (qint64 i = 0; i < size; ++i) {
        if (data[i] != '\r' && data[i] != '\n') {
            *w++ = data[i];
            continue;
        }
        if (data[i] == '\r' && i + 1 < size && data[i + 1] == '\n')
            ++i;
        w = std::copy(ending.constData(), ending.constData() + ending.size(), w);
    }
    return out;
}

qint64 previewCut(const char *data, qint64 size, const QByteArray &encodingBase)
{
    const auto *p = reinterpret_cast<const unsigned char *>(data);
    const QByteArray base = encodingBase.toUpper();
    if (base == "UTF-8") {
        qint64 lead = size;
        while (lead > 0 && size - lead < 3 && isContinuation(p[lead - 1]))
            --lead;
        if (lead == 0 || p[lead - 1] < 0xC0)
            return size;
        const unsigned char c = p[lead - 1];
        const qint64 need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        return size - (lead - 1) < need ? lead - 1 : size;
    }
    if (base == "UTF-16LE" || base == "UTF-16BE") {
        qint64 cut = size & ~qint64(1);
        if (cut >= 2) {
            const unsigned char high = base == "UTF-16LE" ? p[cut - 1] : p[cut - 2];
            if (high >= 0xD8 && high <= 0xDB)
                cut -= 2;
        }
        return cut;
    }
    if (base == "UTF-32LE" || base == "UTF-32BE")
        return size & ~qint64(3);
    return size;
}

// Stateless matters: without it the decoder holds back an incomplete trailing
// sequence instead of emitting U+FFFD as fromUtf8 does. Probed on Qt 6.2.4:
// with both flags the output equals fromUtf8 on every input that does not
// start with EF BB BF (200k random byte strings), and keeps all leading
// U+FEFF characters, where peeling one BOM and calling fromUtf8 on the rest
// would drop the second. Text not starting with EF BB BF takes fromUtf8
// itself, which is faster than the decoder.
QString toQString(const char *data, qint64 size)
{
    if (size < 3 || std::memcmp(data, "\xEF\xBB\xBF", 3) != 0)
        return QString::fromUtf8(data, size);
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    return decoder(QByteArrayView(data, size));
}

} // namespace Utf8Scan
