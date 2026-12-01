#include "charsetdetector.h"

#include <QStringDecoder>

#include <cstring>

namespace {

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

// The 1.0.0 heuristics, unchanged except that they see every byte they are
// given (1.0.0 stopped at 8 KB), return the spec 9.1 spellings, and try
// BOM-less UTF-16 first (T1.8). A wrong
// guess is caught by the lossless check on load, which opens the file
// read-only and offers Reopen with Encoding.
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

QString CharsetDetector::detectWithoutBom(const unsigned char *bytes, qsizetype len)
{
    const QString utf16 = detectUtf16(bytes, len);
    if (!utf16.isEmpty()) {
        return utf16;
    }

    if (isValidUtf8(bytes, len)) {
        return "UTF-8";
    }

    const qsizetype highBytes = countHighBytes(bytes, len, 0x80, 0xFF);

    // Windows-1252: bytes in 0x80-0x9F are control chars in
    // ISO-8859-1 but printable in Windows-1252
    if (countHighBytes(bytes, len, 0x80, 0x9F) > 0) {
        return "windows-1252";
    }

    // Shift-JIS: lead bytes 0x81-0x9F and 0xE0-0xEF
    qsizetype sjisLeads = 0;
    for (qsizetype i = 0; i < len - 1; ++i) {
        if ((bytes[i] >= 0x81 && bytes[i] <= 0x9F)
            || (bytes[i] >= 0xE0 && bytes[i] <= 0xEF)) {
            if (bytes[i + 1] >= 0x40 && bytes[i + 1] <= 0xFC
                && bytes[i + 1] != 0x7F) {
                sjisLeads++;
                i++; // skip trail byte
            }
        }
    }
    if (sjisLeads > highBytes / 3) {
        return "Shift_JIS";
    }

    return "ISO-8859-1";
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
