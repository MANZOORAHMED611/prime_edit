#include "charsetdetector.h"
#include "textcodec.h"

#include <QStringDecoder>

#include <cstring>
#include <unicode/ucsdet.h>

namespace {

// ICU's statistical detector reads at most this much: its n-gram scores
// settle long before, and a large file must not pay for a full scan.
constexpr int32_t kStatisticalSample = 64 * 1024;
// Below this confidence an ICU match is noise. Real Russian prose scores
// 28-31 past 20 words (28 at 40); 27 would also take two-word Greek as
// windows-1256. Across the gate's Latin-1 corpora no
// non-Western top match scores above 10 except ISO-8859-8, which those files
// fail the lossless test for.
constexpr int32_t kMinConfidence = 28;
// A single-byte guess needs this many high bytes: ICU reads one Greek word as
// windows-1256 (42) and "\xC9\xC9\xC9\xC9" as KOI8-R (50).
constexpr qsizetype kMinSingleByteHighBytes = 8;

// Charsets ICU may report that PrimeEdit takes from its statistical detector.
// Western ones (ISO-8859-1/2/9, windows-1250/1252/1254) are left to the
// byte rules, which keep the spec 9.1 names; UTF-16/32 and EBCDIC (IBM420,
// IBM424) are never a BOM-less legacy text file's charset here.
const char *const kStatisticalCharsets[] = {
    "Shift_JIS", "EUC-JP", "GB18030", "Big5", "EUC-KR",
    "windows-1251", "KOI8-R", "ISO-8859-5",
    "windows-1256", "ISO-8859-6", "windows-1253", "ISO-8859-7",
    "windows-1255", "ISO-8859-8",
};

const char *const kMultiByteCharsets[] = {
    "Shift_JIS", "EUC-JP", "GB18030", "Big5", "EUC-KR",
};

const char *const kWesternCharsets[] = {
    "ISO-8859-1", "ISO-8859-2", "ISO-8859-9",
    "windows-1250", "windows-1252", "windows-1254",
};

template <size_t N>
bool listed(const char *const (&list)[N], const char *name)
{
    for (const char *entry : list) {
        if (std::strcmp(entry, name) == 0)
            return true;
    }
    return false;
}

// The load's own test (TextCodec): no decode error, and re-encoding gives the
// input bytes back. A charset that fails it opens read-only, and ISO-8859-1
// passes it for any bytes, so a failing guess is never taken.
bool losslessIn(const unsigned char *bytes, qsizetype len, const char *charset)
{
    const QByteArray data = QByteArray::fromRawData(reinterpret_cast<const char *>(bytes), len);
    return TextCodec::decode(data, QString::fromLatin1(charset)).lossless;
}

// windows-1252 leaves 0x81, 0x8D, 0x8F, 0x90 and 0x9D unassigned; ICU passes
// them through as C1 controls without an error, so test them by value.
bool hasUnassignedWindows1252(const unsigned char *bytes, qsizetype len)
{
    for (qsizetype i = 0; i < len; ++i) {
        const unsigned char c = bytes[i];
        if (c == 0x81 || c == 0x8D || c == 0x8F || c == 0x90 || c == 0x9D)
            return true;
    }
    return false;
}

qsizetype highByteCount(const unsigned char *bytes, qsizetype len)
{
    qsizetype count = 0;
    for (qsizetype i = 0; i < len; ++i)
        count += bytes[i] >= 0x80;
    return count;
}

// ICU's top guess, taken when it is a listed non-Western charset with enough
// confidence (and, for a single-byte charset, enough high bytes) that decodes
// losslessly. ICU names logical-order Hebrew ISO-8859-8-I; the bytes are
// ISO-8859-8's.
QString acceptedGuess(const char *name, int32_t confidence, const unsigned char *bytes, qsizetype len)
{
    if (std::strcmp(name, "ISO-8859-8-I") == 0)
        name = "ISO-8859-8";
    if (!listed(kStatisticalCharsets, name) || confidence < kMinConfidence)
        return QString();
    if (!listed(kMultiByteCharsets, name) && highByteCount(bytes, len) < kMinSingleByteHighBytes)
        return QString();
    return losslessIn(bytes, len, name) ? QString::fromLatin1(name) : QString();
}

bool isAsciiLetter(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

// High bytes 0xC0-0xFF (Latin-1 letters) with an ASCII letter beside them:
// the shape of an accented letter inside a Latin word.
qsizetype latinLetterBytes(const unsigned char *bytes, qsizetype len)
{
    qsizetype count = 0;
    for (qsizetype i = 0; i < len; ++i) {
        if (bytes[i] < 0xC0)
            continue;
        if ((i > 0 && isAsciiLetter(bytes[i - 1])) || (i + 1 < len && isAsciiLetter(bytes[i + 1])))
            ++count;
    }
    return count;
}

bool isTextControl(char32_t cp)
{
    return cp == '\t' || cp == '\n' || cp == '\v' || cp == '\f' || cp == '\r';
}

// Decoded UTF-16 reads as text: at most 1 unit in 20 is unassigned, a lone
// surrogate or a control character, and a file whose bytes hold a line feed
// decodes to text that holds one.
bool plausibleUtf16(const unsigned char *bytes, qsizetype len, QStringConverter::Encoding encoding)
{
    QStringDecoder decoder(encoding);
    const QString text = decoder(QByteArrayView(reinterpret_cast<const char *>(bytes), len));
    if (decoder.hasError())
        return false;
    qsizetype odd = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        char32_t cp = text.at(i).unicode();
        if (text.at(i).isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
            cp = QChar::surrogateToUcs4(text.at(i), text.at(++i));
        const QChar::Category category = QChar::category(cp);
        odd += category == QChar::Other_NotAssigned || category == QChar::Other_Surrogate
            || (category == QChar::Other_Control && !isTextControl(cp));
    }
    if (odd * 20 > text.size())
        return false;
    return !std::memchr(bytes, '\n', size_t(len)) || text.contains(QLatin1Char('\n'));
}

} // namespace

QString CharsetDetector::detect(const QByteArray &data)
{
    const CharsetGuess guess = detectCharset(data);
    if (guess.hasBom && guess.name == QLatin1String("UTF-8"))
        return QStringLiteral("UTF-8-BOM");
    return guess.name;
}

CharsetGuess CharsetDetector::detectCharset(const QByteArray &data)
{
    const unsigned char *bytes =
        reinterpret_cast<const unsigned char *>(data.constData());
    const qsizetype len = data.size();

    // BOM markers first. UTF-32LE before UTF-16LE: both start with FF FE.
    if (len >= 4 && bytes[0] == 0xFF && bytes[1] == 0xFE
        && bytes[2] == 0x00 && bytes[3] == 0x00) {
        return {"UTF-32LE", true};
    }
    if (len >= 4 && bytes[0] == 0x00 && bytes[1] == 0x00
        && bytes[2] == 0xFE && bytes[3] == 0xFF) {
        return {"UTF-32BE", true};
    }
    if (len >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB
        && bytes[2] == 0xBF) {
        return {"UTF-8", true};
    }
    if (len >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        return {"UTF-16LE", true};
    }
    if (len >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
        return {"UTF-16BE", true};
    }
    return {detectWithoutBom(bytes, len), false};
}

// The 1.0.0 heuristics, made to see every byte they are given (1.0.0 stopped
// at 8 KB), to return the spec 9.1 spellings, and to try BOM-less UTF-16
// first (T1.8). B4 added ICU's statistical detector for non-Western legacy
// charsets and never picks a legacy charset that would not decode losslessly
// (ISO-8859-1 always does). The load still opens a lossy decode read-only and
// offers Reopen with Encoding, for an encoding the user chooses.
// BOM-less UTF-16: NUL bytes are valid UTF-8, so this runs first. Text with
// any Latin content has many code units whose high byte is NUL, all at one
// parity: odd offsets for little endian, even for big endian. Requires 1 in 4
// units and at least two, nearly none at the other parity, and decoded text
// that reads as text (B4: "a\0b\0c\n" decoded to "ab" U+0A63).
QString CharsetDetector::detectUtf16(const unsigned char *bytes, qsizetype len)
{
    if (len < 4 || len % 2 != 0) {
        return QString();
    }
    qsizetype evenNuls = 0;
    qsizetype oddNuls = 0;
    for (qsizetype i = 0; i < len; i += 2) {
        evenNuls += bytes[i] == 0;
        oddNuls += bytes[i + 1] == 0;
    }
    const qsizetype units = len / 2;
    if (oddNuls >= 2 && oddNuls * 4 >= units && evenNuls * 20 <= oddNuls
        && plausibleUtf16(bytes, len, QStringConverter::Utf16LE)) {
        return "UTF-16LE";
    }
    if (evenNuls >= 2 && evenNuls * 4 >= units && oddNuls * 20 <= evenNuls
        && plausibleUtf16(bytes, len, QStringConverter::Utf16BE)) {
        return "UTF-16BE";
    }
    return QString();
}

// Valid UTF-8 with NULs that cannot be UTF-16 (E2, Umar G1). In UTF-16 the
// NULs of ASCII text are high bytes, all at one parity (odd offsets for LE,
// even for BE). A UTF-8 lead byte (C2 and up) at that parity is the high byte
// of a code unit from U+C200 up, and the sequence must also cross a code
// unit boundary (anything but a pair at an even offset, which is exactly one
// unit, U+C294 in BE). In LE that needs Hangul, a surrogate or private use
// chained into valid UTF-8 through the next unit, and in BE a private-use
// unit; Latin, Cyrillic, CJK ideographs and the like can never do it. Any
// other UTF-8 sequence can be one ordinary code unit (c5 8f is U+8FC5 in LE),
// so it decides nothing and the UTF-16 test runs.
bool CharsetDetector::utf8LeadAtNulParity(const unsigned char *bytes, qsizetype len)
{
    qsizetype nuls[2] = {0, 0};
    for (qsizetype i = 0; i < len; ++i)
        nuls[i % 2] += bytes[i] == 0;
    if (nuls[0] + nuls[1] == 0 || !isValidUtf8(bytes, len))
        return false;
    const qsizetype highParity = nuls[1] >= nuls[0] ? 1 : 0;
    for (qsizetype i = 0; i < len;) {
        if (bytes[i] < 0x80) {
            ++i;
            continue;
        }
        const int length = (bytes[i] & 0xE0) == 0xC0 ? 2 : (bytes[i] & 0xF0) == 0xE0 ? 3 : 4;
        const bool oneUnit = i % 2 == 0 && length == 2;
        if (i % 2 == highParity && !oneUnit)
            return true;
        i += length;
    }
    return false;
}

QString CharsetDetector::detectWithoutBom(const unsigned char *bytes, qsizetype len)
{
    if (utf8LeadAtNulParity(bytes, len)) {
        return "UTF-8";
    }
    const QString utf16 = detectUtf16(bytes, len);
    if (!utf16.isEmpty()) {
        return utf16;
    }

    if (isValidUtf8(bytes, len)) {
        return "UTF-8";
    }

    // Legacy charsets never contain NUL: NUL text keeps the Western guess
    // (and T1.8's read-only treatment) rather than a statistical one.
    if (!std::memchr(bytes, 0, size_t(len))) {
        const QString nonWestern = detectNonWestern(bytes, len);
        if (!nonWestern.isEmpty()) {
            return nonWestern;
        }
    }
    return detectWestern(bytes, len);
}

// ICU's top-ranked match, ignoring UTF-16/32 (no NUL here, so never right).
// Only the top one: when it fails, a lower-ranked guess is usually another
// script (GBK with 0x80 read as EUC-JP), so the byte rules decide instead.
// Empty when it does not qualify (acceptedGuess).
QString CharsetDetector::detectNonWestern(const unsigned char *bytes, qsizetype len)
{
    UErrorCode status = U_ZERO_ERROR;
    UCharsetDetector *detector = ucsdet_open(&status);
    const int32_t sample = int32_t(qMin<qsizetype>(len, kStatisticalSample));
    ucsdet_setText(detector, reinterpret_cast<const char *>(bytes), sample, &status);
    int32_t count = 0;
    const UCharsetMatch **matches = ucsdet_detectAll(detector, &count, &status);
    QString found;
    for (int32_t i = 0; U_SUCCESS(status) && i < count; ++i) {
        const char *name = ucsdet_getName(matches[i], &status);
        const int32_t confidence = ucsdet_getConfidence(matches[i], &status);
        if (U_FAILURE(status) || std::strncmp(name, "UTF-", 4) == 0)
            continue;
        found = acceptedGuess(name, confidence, bytes, len);
        break;
    }
    ucsdet_close(detector);
    return found;
}

// Windows-1252 when bytes 0x80-0x9F occur (control characters in ISO-8859-1,
// printable in windows-1252) and none is one of the five it leaves
// unassigned; Shift_JIS when it decodes losslessly and looks like Japanese
// rather than accented Latin; otherwise ISO-8859-1, which decodes every byte
// losslessly (and, without 0x80-0x9F, gives the same text as windows-1252).
QString CharsetDetector::detectWestern(const unsigned char *bytes, qsizetype len)
{
    if (countHighBytes(bytes, len, 0x80, 0x9F) > 0
        && !hasUnassignedWindows1252(bytes, len)) {
        return "windows-1252";
    }
    if (looksLikeShiftJis(bytes, len)) {
        return "Shift_JIS";
    }
    return "ISO-8859-1";
}

// Shift_JIS lead bytes are 0x81-0x9F and 0xE0-0xEF; the second range is also
// a-grave to i-diaeresis in Latin-1. Double-byte pairs must be over a third of
// the high bytes and outnumber Latin letters beside ASCII letters
// (B4: "r\xE9sum\xE9" is not Japanese), and the bytes must decode losslessly.
bool CharsetDetector::looksLikeShiftJis(const unsigned char *bytes, qsizetype len)
{
    qsizetype pairs = 0;
    for (qsizetype i = 0; i < len - 1; ++i) {
        if ((bytes[i] >= 0x81 && bytes[i] <= 0x9F)
            || (bytes[i] >= 0xE0 && bytes[i] <= 0xEF)) {
            if (bytes[i + 1] >= 0x40 && bytes[i + 1] <= 0xFC
                && bytes[i + 1] != 0x7F) {
                pairs++;
                i++; // skip trail byte
            }
        }
    }
    const qsizetype highBytes = countHighBytes(bytes, len, 0x80, 0xFF);
    return pairs > highBytes / 3 && pairs > latinLetterBytes(bytes, len)
        && losslessIn(bytes, len, "Shift_JIS");
}

bool CharsetDetector::isValidUtf8(
    const unsigned char *data, qsizetype length)
{
    for (qsizetype i = 0; i < length;) {
        if (data[i] < 0x80) {
            i++;
            continue;
        }

        int seqLen;
        if ((data[i] & 0xE0) == 0xC0) {
            seqLen = 2;
        } else if ((data[i] & 0xF0) == 0xE0) {
            seqLen = 3;
        } else if ((data[i] & 0xF8) == 0xF0) {
            seqLen = 4;
        } else {
            return false;
        }

        if (i + seqLen > length) {
            return false;
        }
        for (int j = 1; j < seqLen; j++) {
            if ((data[i + j] & 0xC0) != 0x80) {
                return false;
            }
        }
        i += seqLen;
    }
    return true;
}

qsizetype CharsetDetector::countHighBytes(
    const unsigned char *data, qsizetype length,
    int rangeStart, int rangeEnd)
{
    qsizetype count = 0;
    for (qsizetype i = 0; i < length; ++i) {
        if (data[i] >= rangeStart && data[i] <= rangeEnd) {
            count++;
        }
    }
    return count;
}
