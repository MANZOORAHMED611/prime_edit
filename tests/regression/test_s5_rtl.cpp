// S5 RTL suite (spec 2026-11-28-scintilla-migration.md, section 3.9, spec
// change SC6, cases 1-7). A style run whose first strong character is Arabic
// used to be measured as an RTL paragraph by PlatQt: its positions ran
// backwards and its width collapsed to about zero, so Scintilla never painted
// it (an Arabic-led plain-text line drew blank). Cases 1-6 fail on the
// unpatched base; case 7 (the accepted R1 overlap reference) passes on both.
// Scintilla state is read through ScintillaEditBase::send.
#include "support.h"

#include "core/document.h"
#include "ui/editor.h"
#include "ui/theme.h"
#include "utils/settings.h"

#include <ScintillaEdit.h>

#include <QImage>
#include <QVector>

namespace {

ScintillaEditBase *sci(Editor *e) { return qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(e)); }

sptr_t msg(Editor *e, unsigned int m, uptr_t w = 0, sptr_t l = 0)
{
    ScintillaEditBase *s = sci(e);
    return s ? s->send(m, w, l) : -1;
}

constexpr sptr_t kTolerancePx = 2;

// A shown editor holding `line` on line 1 and `second` on line 2, styled,
// with the caret parked on line 2 and the caret-line highlight off, so the
// only ink in line 1's band is line 1's text.
struct Fixture {
    Document doc;
    Editor *editor = nullptr;
    Fixture(const QString &line, const QString &language, const QString &second = QStringLiteral("x"))
    {
        doc.setText(line + QLatin1Char('\n') + second + QLatin1Char('\n'));
        if (!language.isEmpty()) doc.setLanguage(language);
        doc.setModified(false);
        editor = new Editor(&doc);
        editor->resize(900, 300);
        editor->show();
        msg(editor, SCI_COLOURISE, 0, -1);
        msg(editor, SCI_SETCARETLINEVISIBLE, 0);
        msg(editor, SCI_SETCARETSTYLE, CARETSTYLE_INVISIBLE);
        msg(editor, SCI_GOTOPOS, msg(editor, SCI_POSITIONFROMLINE, 1));
    }
    ~Fixture() { delete editor; }

    sptr_t lineEnd() const { return msg(editor, SCI_GETLINEENDPOSITION, 0); }
    sptr_t xAt(sptr_t pos) const { return msg(editor, SCI_POINTXFROMPOSITION, 0, pos); }
    int lineHeight() const { return int(msg(editor, SCI_TEXTHEIGHT, 0)); }

    // Horizontal extent of line 1, in pixels, from its first to its last byte.
    sptr_t layoutWidth() const { return xAt(lineEnd()) - xAt(0); }

    // Text-area left edge, defined without asking Scintilla where text is:
    // the margins plus the left text padding.
    sptr_t textLeft() const
    {
        sptr_t left = msg(editor, SCI_GETMARGINLEFT);
        for (int m = 0; m < 5; ++m) left += msg(editor, SCI_GETMARGINWIDTHN, m);
        return left;
    }

    // Line 1's width as shaped text: SCI_TEXTWIDTH (QFontMetricsF::
    // horizontalAdvance, direction-independent) summed over its style runs.
    sptr_t shapedWidth() const
    {
        sptr_t total = 0;
        sptr_t start = 0;
        const sptr_t end = lineEnd();
        QByteArray buf(int(end) + 1, '\0');
        Sci_TextRangeFull range{{0, end}, buf.data()};
        msg(editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<sptr_t>(&range));
        for (sptr_t i = 1; i <= end; ++i) {
            const sptr_t style = msg(editor, SCI_GETSTYLEAT, start);
            if (i < end && msg(editor, SCI_GETSTYLEAT, i) == style) continue;
            const QByteArray run = buf.mid(int(start), int(i - start));
            total += msg(editor, SCI_TEXTWIDTH, style, reinterpret_cast<sptr_t>(run.constData()));
            start = i;
        }
        return total;
    }

    // Every character boundary of line 1, start and end included.
    QVector<sptr_t> charPositions() const
    {
        QVector<sptr_t> out;
        const sptr_t end = lineEnd();
        for (sptr_t p = 0;; p = msg(editor, SCI_POSITIONAFTER, p)) {
            out << p;
            if (p >= end) break;
        }
        return out;
    }

    // Pixels in a band [x0, x1) of line `line` (0-based) that differ from
    // the background (sampled at the far right of the text area).
    int inkPixels(int line, int x0, int x1) const
    {
        const QImage img = sci(editor)->viewport()->grab().toImage();
        const qreal dpr = img.devicePixelRatio();
        const int top = int(line * lineHeight() * dpr), bottom = int((line + 1) * lineHeight() * dpr);
        const QRgb bg = img.pixel(img.width() - 5, (top + bottom) / 2);
        int ink = 0;
        for (int y = top; y < bottom && y < img.height(); ++y)
            for (int x = int(x0 * dpr); x < int(x1 * dpr) && x < img.width(); ++x)
                if (img.pixel(x, y) != bg) ++ink;
        return ink;
    }
    int lineInk() const { return inkPixels(0, int(textLeft()) + 2, sci(editor)->viewport()->width() - 10); }
};

void addRows(bool withEmoji)
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("language");
    const QString comment = QStringLiteral("// تعليق بالعربية ✓");
    const QString arabic = QStringLiteral("مرحبا بالعالم");
    QTest::newRow("cpp comment, original line") << comment << QStringLiteral("cpp");
    QTest::newRow("cpp comment, no check mark") << QStringLiteral("// تعليق بالعربية") << QStringLiteral("cpp");
    QTest::newRow("plain text, comment") << comment << QString();
    QTest::newRow("plain text, Arabic only") << arabic << QString();
    QTest::newRow("cpp, Arabic only") << arabic << QStringLiteral("cpp");
    QTest::newRow("cpp code, trailing comment")
        << QStringLiteral("int total = add_numbers(2, 3); // نداء") << QStringLiteral("cpp");
    if (withEmoji) QTest::newRow("plain text, Arabic-led emoji") << QStringLiteral("🎉 مرحبا") << QString();
}

QString px(sptr_t v) { return QString::number(qlonglong(v)); }

} // namespace

class TestS5Rtl : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void widthMatchesShapedText_data() { addRows(true); }
    void widthMatchesShapedText();
    void positionsAreMonotonic_data() { addRows(true); }
    void positionsAreMonotonic();
    void hitTestRoundTrips_data() { addRows(false); }
    void hitTestRoundTrips();
    void caretAndSelectionReachLineEnd_data() { addRows(false); }
    void caretAndSelectionReachLineEnd();
    void slashesDrawAtTheLeft();
    void mixedLineKeepsItsWidth();
};

void TestS5Rtl::initTestCase()
{
    ThemeManager::instance().applyTheme(QStringLiteral("Default Light"));
    Settings::instance().setHighlightCurrentLine(false);
}

// Cases 1 and 6: line 1's laid-out width equals its shaped width within
// 2 px, and the line is painted.
void TestS5Rtl::widthMatchesShapedText()
{
    QFETCH(QString, line);
    QFETCH(QString, language);
    Fixture f(line, language);
    const sptr_t width = f.layoutWidth(), shaped = f.shapedWidth();
    QVERIFY2(qAbs(width - shaped) <= kTolerancePx,
             qPrintable(QStringLiteral("line 1 laid out %1 px wide, its text is %2 px").arg(px(width), px(shaped))));
    const int ink = f.lineInk();
    QVERIFY2(ink > 50, qPrintable(QStringLiteral("line 1 painted %1 ink pixels").arg(ink)));
}

// Cases 2 and 6: x is non-decreasing over line 1's character positions.
void TestS5Rtl::positionsAreMonotonic()
{
    QFETCH(QString, line);
    QFETCH(QString, language);
    Fixture f(line, language);
    sptr_t previous = f.xAt(0);
    for (sptr_t p : f.charPositions()) {
        const sptr_t x = f.xAt(p);
        QVERIFY2(x >= previous, qPrintable(QStringLiteral("x(%1) = %2 < previous %3").arg(px(p), px(x), px(previous))));
        previous = x;
    }
}

// Case 3: clicking 1 px right of a position's x lands on that position.
void TestS5Rtl::hitTestRoundTrips()
{
    QFETCH(QString, line);
    QFETCH(QString, language);
    Fixture f(line, language);
    const sptr_t y = msg(f.editor, SCI_POINTYFROMPOSITION, 0, 0) + f.lineHeight() / 2;
    for (sptr_t p : f.charPositions()) {
        const sptr_t hit = msg(f.editor, SCI_CHARPOSITIONFROMPOINT, uptr_t(f.xAt(p) + 1), y);
        QVERIFY2(hit == p, qPrintable(QStringLiteral("x(%1)+1 hit %2").arg(px(p), px(hit))));
    }
}

// Case 4: the caret after End, and the end of a Home/Shift+End selection,
// sit at the text-area left edge plus the shaped width (within 2 px).
void TestS5Rtl::caretAndSelectionReachLineEnd()
{
    QFETCH(QString, line);
    QFETCH(QString, language);
    Fixture f(line, language);
    const sptr_t expected = f.textLeft() + f.shapedWidth();
    msg(f.editor, SCI_GOTOPOS, 0);
    msg(f.editor, SCI_LINEEND);
    const sptr_t caretX = f.xAt(msg(f.editor, SCI_GETCURRENTPOS));
    QVERIFY2(qAbs(caretX - expected) <= kTolerancePx,
             qPrintable(QStringLiteral("caret x %1, line end x %2").arg(px(caretX), px(expected))));
    msg(f.editor, SCI_HOME);
    msg(f.editor, SCI_LINEENDEXTEND);
    const sptr_t selX = f.xAt(msg(f.editor, SCI_GETSELECTIONEND));
    QVERIFY2(qAbs(selX - expected) <= kTolerancePx,
             qPrintable(QStringLiteral("selection end x %1, line end x %2").arg(px(selX), px(expected))));
}

// Case 5: on "// مرحبا" the first two character cells hold the same ink as
// a line "//" in the same fixture (the slashes stay at the left).
void TestS5Rtl::slashesDrawAtTheLeft()
{
    Fixture f(QStringLiteral("// مرحبا"), QString(), QStringLiteral("//"));
    const int x0 = int(f.textLeft());
    const int x1 = x0 + int(msg(f.editor, SCI_TEXTWIDTH, STYLE_DEFAULT, reinterpret_cast<sptr_t>("//")));
    const int arabicLine = f.inkPixels(0, x0, x1), slashesLine = f.inkPixels(1, x0, x1);
    QVERIFY2(slashesLine > 0, "the reference line \"//\" painted nothing");
    QCOMPARE(arabicLine, slashesLine);
}

// Case 7, R1 reference: an LTR-led mixed line keeps a positive width
// (overlap is the accepted R1 regression; this only guards against blank).
void TestS5Rtl::mixedLineKeepsItsWidth()
{
    Fixture f(QStringLiteral("hello مرحبا world"), QString());
    QVERIFY(f.layoutWidth() > 0);
    QVERIFY(f.lineInk() > 50);
}

PRIMEEDIT_REGRESSION_MAIN(TestS5Rtl)

#include "test_s5_rtl.moc"
