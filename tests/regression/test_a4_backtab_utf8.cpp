// A4: Shift+Tab (SCI_BACKTAB) on a caret that is not in the indentation moves
// the caret back to the previous tab stop. Vendored Scintilla 5.6.9 stepped
// back one byte at a time (Editor::Indent), so after a multi-byte character
// the caret landed inside it; the next keystroke split the character and the
// buffer, and the saved file, stopped being valid UTF-8. The fix is recorded
// patch third_party/patches/0004-backtab-whole-characters.patch.
// Positions in this suite are Scintilla byte positions, not facade UTF-16.
#include "support.h"

#include "core/document.h"
#include "editor_driver.h"
#include "ui/editor.h"

#include <ScintillaEdit.h>

#include <QApplication>

namespace {

constexpr int kTabWidth = 4;

sptr_t sci(Editor *editor, unsigned int message, uptr_t w = 0, sptr_t l = 0)
{
    return static_cast<ScintillaEditBase *>(editor)->send(message, w, l);
}

QByteArray bufferBytes(Editor *editor)
{
    const auto length = int(sci(editor, SCI_GETLENGTH));
    const auto *data = reinterpret_cast<const char *>(sci(editor, SCI_GETCHARACTERPOINTER));
    return QByteArray(data, length);
}

// Strict UTF-8: no stray continuation bytes, no truncated or overlong
// sequences, no surrogates, nothing above U+10FFFF.
bool isValidUtf8(const QByteArray &bytes)
{
    const auto *p = reinterpret_cast<const unsigned char *>(bytes.constData());
    const int n = bytes.size();
    for (int i = 0; i < n;) {
        const unsigned char lead = p[i];
        int len = 0;
        unsigned int cp = 0;
        if (lead < 0x80) { i++; continue; }
        if (lead >= 0xC2 && lead <= 0xDF) { len = 2; cp = lead & 0x1F; }
        else if (lead >= 0xE0 && lead <= 0xEF) { len = 3; cp = lead & 0x0F; }
        else if (lead >= 0xF0 && lead <= 0xF4) { len = 4; cp = lead & 0x07; }
        else return false;
        if (i + len > n)
            return false;
        for (int k = 1; k < len; ++k) {
            if ((p[i + k] & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (p[i + k] & 0x3F);
        }
        if ((len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) || (len == 4 && (cp < 0x10000 || cp > 0x10FFFF)))
            return false;
        i += len;
    }
    return true;
}

bool isCharBoundary(const QByteArray &bytes, int pos)
{
    return pos <= 0 || pos >= bytes.size() || (static_cast<unsigned char>(bytes.at(pos)) & 0xC0) != 0x80;
}

QByteArray hex(const QByteArray &bytes)
{
    return bytes.toHex(' ');
}

struct Fixture {
    Document doc;
    Editor *editor = nullptr;
    explicit Fixture(const QString &text)
    {
        doc.setText(text);
        doc.setModified(false);
        editor = new Editor(&doc);
        editor->resize(800, 600);
        editor->show();
        editor->setFocus();
        QApplication::processEvents();
        sci(editor, SCI_SETTABWIDTH, kTabWidth);
        sci(editor, SCI_SETUSETABS, 1);
        sci(editor, SCI_SETTABINDENTS, 1);
    }
    ~Fixture() { delete editor; }

    int column(int pos) { return int(sci(editor, SCI_GETCOLUMN, uptr_t(pos))); }
    int caret() { return int(sci(editor, SCI_GETCURRENTPOS)); }

    // Resets the text, puts the caret at byte `pos`, presses Shift+Tab, and
    // returns the caret byte position it lands on.
    int backtabFrom(const QString &text, int pos)
    {
        setEditorText(editor, text);
        sci(editor, SCI_GOTOPOS, uptr_t(pos));
        keyChord(editor, Qt::Key_Backtab, Qt::ShiftModifier);
        return caret();
    }
};

// Previous tab stop of a caret at `column`, as SCI_BACKTAB defines it.
int previousTabStop(int column)
{
    return qMax(0, ((column - 1) / kTabWidth) * kTabWidth);
}

} // namespace

class TestA4BacktabUtf8 : public QObject
{
    Q_OBJECT

private:
    // Backtab from `from`, then type Z. The caret must land on `expected`
    // (a character boundary at the previous tab stop), and the buffer must be
    // the original with Z inserted there, still valid UTF-8.
    void checkCase(const QString &text, int from, int expected)
    {
        Fixture f(text);
        const QByteArray before = text.toUtf8();
        const int expectedColumn = previousTabStop(f.column(from));
        const int landed = f.backtabFrom(text, from);
        const QByteArray ctx = QStringLiteral("from=%1 landed=%2 expected=%3 bytes=%4")
                                   .arg(from).arg(landed).arg(expected)
                                   .arg(QString::fromLatin1(hex(before))).toUtf8();
        QVERIFY2(isCharBoundary(before, landed), ctx.constData());
        QVERIFY2(landed == expected, ctx.constData());
        QVERIFY2(f.column(landed) == expectedColumn, ctx.constData());
        typeText(f.editor, QStringLiteral("Z"));
        const QByteArray after = bufferBytes(f.editor);
        QVERIFY2(isValidUtf8(after), (ctx + " after=" + hex(after)).constData());
        QByteArray want = before;
        want.insert(expected, 'Z');
        QVERIFY2(after == want, (ctx + " after=" + hex(after)).constData());
    }

private slots:
    void validatorSanity()
    {
        QVERIFY(isValidUtf8(QStringLiteral("\tمرحبا 日本語 😀").toUtf8()));
        QVERIFY(!isValidUtf8(QByteArray::fromHex("09d95a85")));
        QVERIFY(!isValidUtf8(QByteArray::fromHex("e6")));
    }

    // The QA repro: caret after the first Arabic letter (byte 3, column 5).
    // The previous tab stop is column 4, just after the tab (byte 1).
    void arabicAfterFirstLetter() { checkCase(QStringLiteral("\tمرحبا بالعالم\n"), 3, 1); }

    // Further into the Arabic word: still back to the stop after the tab.
    void arabicMidWord() { checkCase(QStringLiteral("\tمرحبا بالعالم\n"), 7, 1); }

    // Past column 8 in the Arabic: back to column 8, a whole character.
    // "\t" + 4 letters (8 bytes) reaches column 8 at byte 9.
    void arabicSecondStop() { checkCase(QStringLiteral("\tمرحبا بالعالم\n"), 13, 9); }

    // CJK, three bytes per character: carets 3, 6, 9 and 10 all fall back to
    // column 0 (byte 0); the bug left them at byte 2.
    void cjkAfterFirst() { checkCase(QStringLiteral("日本語 x"), 3, 0); }
    void cjkAfterSecond() { checkCase(QStringLiteral("日本語 x"), 6, 0); }
    void cjkAfterThird() { checkCase(QStringLiteral("日本語 x"), 9, 0); }
    void cjkAfterSpace() { checkCase(QStringLiteral("日本語 x"), 10, 0); }

    // Four-byte emoji: "abcd" then emoji from byte 4. Column 5 and column 7
    // both fall back to column 4, byte 4.
    void emojiAfterFirst() { checkCase(QStringLiteral("abcd😀😀😀x"), 8, 4); }
    void emojiAfterThird() { checkCase(QStringLiteral("abcd😀😀😀x"), 16, 4); }

    // ASCII control: behaviour unchanged (byte == column).
    void asciiUnchanged()
    {
        checkCase(QStringLiteral("abcdefgh ij"), 6, 4);
        checkCase(QStringLiteral("abcdefgh ij"), 9, 8);
        checkCase(QStringLiteral("abcdefgh ij"), 3, 0);
    }

    // Every caret boundary on a few mixed lines: Backtab then Z always leaves
    // the caret on a boundary at the previous tab stop and valid UTF-8.
    void exhaustiveMixedLines()
    {
        const QStringList lines = {
            QStringLiteral("\tمرحبا بالعالم"),
            QStringLiteral("a日b本語\tc😀d é"),
            QStringLiteral("x\t😀😀ab日本\tمر"),
        };
        for (const QString &line : lines) {
            Fixture f(line);
            const QByteArray before = line.toUtf8();
            for (int pos = 0; pos <= before.size(); ++pos) {
                if (!isCharBoundary(before, pos))
                    continue;
                setEditorText(f.editor, line);
                const int indentation = int(sci(f.editor, SCI_GETLINEINDENTATION, 0));
                const int col = f.column(pos);
                if (col <= indentation)
                    continue; // the dedent branch, not this bug
                const int landed = f.backtabFrom(line, pos);
                const QByteArray ctx = QStringLiteral("line=%1 from=%2 landed=%3")
                                           .arg(QString::fromLatin1(hex(before))).arg(pos).arg(landed).toUtf8();
                QVERIFY2(isCharBoundary(before, landed), ctx.constData());
                QVERIFY2(f.column(landed) <= previousTabStop(col), ctx.constData());
                typeText(f.editor, QStringLiteral("Z"));
                const QByteArray after = bufferBytes(f.editor);
                QVERIFY2(isValidUtf8(after), (ctx + " after=" + hex(after)).constData());
            }
        }
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestA4BacktabUtf8)

#include "test_a4_backtab_utf8.moc"
