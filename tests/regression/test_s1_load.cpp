// S1 load suite (spec 2026-11-28-scintilla-migration.md, section 3.5 and 5.5):
// the whole-file LargeView (the 5.2 bug), the long-line view on
// tests/100mb.json, tier and budget selection, the Preview cut, strict UTF-8
// with the decode fallback, and drafts whose original opens as a partial view.
#include "support.h"

#include "core/charsetdetector.h"
#include "core/document.h"
#include "core/session.h"
#include "core/textbuffer.h"
#include "core/utf8scan.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QStandardPaths>
#include <QTabWidget>

namespace {

constexpr qint64 kMiB = 1024 * 1024;
constexpr qint64 kPreview = 2 * kMiB;

// Restores every load hook however a case ends.
struct HookGuard {
    ~HookGuard()
    {
        Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
        Document::setMemoryBudgetForTest(-1);
        Document::setLongLineThresholdForTest(-1);
        Document::setUtf16CapForTest(-1);
    }
};

QByteArray bufferBytes(TextBuffer *buffer)
{
    return buffer ? QByteArray(buffer->bufferPointer(), buffer->length()) : QByteArray();
}

// Numbered lines of exactly 80 bytes, LF included.
QByteArray numberedLine(qint64 n)
{
    QByteArray line = "line " + QByteArray::number(n).rightJustified(10, '0') + ' ';
    line += QByteArray(79 - line.size(), 'x');
    return line + '\n';
}

QByteArray numberedLines(qint64 count)
{
    QByteArray bytes;
    bytes.reserve(count * 80);
    for (qint64 i = 1; i <= count; ++i)
        bytes += numberedLine(i);
    return bytes;
}

QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible()) return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>()) parts << label->text();
    return parts.join(QLatin1Char(' '));
}

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/sessions/unsaved";
}

QList<Editor *> allEditorsIn(MainWindow &window)
{
    return window.findChildren<Editor *>();
}

void timingCheck(const char *what, qint64 ms, qint64 targetMs)
{
    qInfo("%s: %lld ms (target %lld ms)", what, ms, targetMs);
#ifdef PRIMEEDIT_TIMING_ASSERTS
    QVERIFY2(ms <= 2 * targetMs, qPrintable(QString("%1 took %2 ms").arg(what).arg(ms)));
#endif
}

} // namespace

class TestS1Load : public QObject
{
    Q_OBJECT

private slots:
    void largeFileHoldsWholeTextAtDocumentLevel();
    void longLineJsonOpensAsLongLineView();
    void tierSelectionAtThresholdsAndBudget();
    void previewOverBudgetShowsPartNotice();
    void reflowNeverSplitsCodePoint();
    void mediumIsEditableAndRoundTripsUtf16();
    void invalidUtf8OpensThroughDecodePath();
    void previewCutRespectsCodePoints();
    void draftForLongLineOriginalGoesToNewTab();
    void utf16CapForcesPreview();
    void encodingAndFlagsMatchDetectorPath();
};

// Case 8a (3.5.4): a 60 MiB file over the Large threshold is whole in the
// buffer. On the base a LargeFile document holds no text at all.
void TestS1Load::largeFileHoldsWholeTextAtDocumentLevel()
{
    regression::TempDir dir;
    const QString path = dir.filePath("sixty.txt");
    const qint64 lines = 60 * kMiB / 80;
    QVERIFY(regression::writeBytes(path, numberedLines(lines)));
    Document doc;
    QVERIFY(doc.load(path));
    QCOMPARE(doc.viewKind(), ViewKind::LargeView);
    QVERIFY(doc.isPartialView());
    QVERIFY(doc.isReadOnly());
    const QString last = QString::fromLatin1(numberedLine(lines));
    QVERIFY2(doc.text().endsWith(last), "the last line of the file is not in the document");
}

// Case 9a (3.5.3): the 97 MB single line opens whole as a LongLineView, wrapped
// every 4,096 bytes.
void TestS1Load::longLineJsonOpensAsLongLineView()
{
    const QString path = QFINDTESTDATA("../100mb.json");
    QVERIFY2(!path.isEmpty(), "tests/100mb.json not found");
    const qint64 size = QFileInfo(path).size();
    Document doc;
    QElapsedTimer timer;
    timer.start();
    QVERIFY(doc.load(path));
    const qint64 ms = timer.elapsed();
    QCOMPARE(doc.viewKind(), ViewKind::LongLineView);
    QVERIFY(doc.isPartialView());
    QVERIFY(doc.isMinified());
    TextBuffer *buffer = doc.buffer();
    QVERIFY(buffer);

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    file.seek(size - 1);
    QCOMPARE(file.read(1), QByteArray("\n"));
    const qint64 lineLength = size - 1;
    QCOMPARE(buffer->length(), size + (lineLength - 1) / 4096);
    const qint64 lastLineLength = lineLength % 4096 ? lineLength % 4096 : 4096;
    file.seek(lineLength - lastLineLength);
    const QByteArray expected = file.read(lastLineLength);
    const qint64 lastLine = buffer->lineFromPosition(buffer->length()) - 1;
    const qint64 start = buffer->lineStart(lastLine);
    QCOMPARE(buffer->lineStart(lastLine + 1) - 1 - start, lastLineLength);
    QCOMPARE(QByteArray(buffer->rangePointer(start, lastLineLength), lastLineLength), expected);
    timingCheck("load tests/100mb.json", ms, 2500);
}

// Case 11 (3.5.2): Small, Medium and LargeView at the thresholds, and the
// budget hook turning any tier into a Preview.
void TestS1Load::tierSelectionAtThresholdsAndBudget()
{
    HookGuard guard;
    regression::TempDir dir;
    Document::setSizeThresholdsForTest(800, 1600);
    struct Row { qint64 size; Document::FileMode mode; ViewKind kind; };
    const QList<Row> rows = {
        {800, Document::SmallFile, ViewKind::Editable},
        {880, Document::MediumFile, ViewKind::Editable},
        {1600, Document::MediumFile, ViewKind::Editable},
        {1680, Document::LargeFile, ViewKind::LargeView},
    };
    for (const Row &row : rows) {
        const QString path = dir.filePath(QString("tier%1.txt").arg(row.size));
        QVERIFY(regression::writeBytes(path, numberedLines(row.size / 80)));
        Document doc;
        QVERIFY(doc.load(path));
        const QString label = QString::number(row.size);
        QVERIFY2(doc.fileMode() == row.mode, qPrintable(label));
        QVERIFY2(doc.viewKind() == row.kind, qPrintable(label));
        QVERIFY2(doc.isReadOnly() == (row.mode == Document::LargeFile), qPrintable(label));
        QVERIFY2(bufferBytes(doc.buffer()) == numberedLines(row.size / 80), qPrintable(label));
    }
    Document::setMemoryBudgetForTest(1);
    Document doc;
    QVERIFY(doc.load(dir.filePath("tier800.txt")));
    QCOMPARE(doc.viewKind(), ViewKind::Preview);
    QCOMPARE(doc.fileMode(), Document::LargeFile);
    QVERIFY(doc.isPartialView());
    QVERIFY(doc.isReadOnly());
}

// Case 12 (3.5.2): over the budget a 3 MiB file opens as a 2 MiB Preview with
// today's "only part of it is loaded" notice.
void TestS1Load::previewOverBudgetShowsPartNotice()
{
    HookGuard guard;
    regression::TempDir dir;
    const QString path = dir.filePath("preview.txt");
    const QByteArray bytes = numberedLines(3 * kMiB / 80);
    QVERIFY(regression::writeBytes(path, bytes));
    Document::setMemoryBudgetForTest(kMiB);
    Document doc;
    QVERIFY(doc.load(path));
    QCOMPARE(doc.viewKind(), ViewKind::Preview);
    QVERIFY(doc.isPartialView());
    QCOMPARE(bufferBytes(doc.buffer()), bytes.left(kPreview));

    MainWindow mw;
    mw.show();
    QVERIFY(QTest::qWaitForWindowExposed(&mw));
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    QCOMPARE(editor->document()->viewKind(), ViewKind::Preview);
    QVERIFY2(notificationText(mw).contains(QStringLiteral("part of"), Qt::CaseInsensitive),
             qPrintable(QStringLiteral("bar says: ") + notificationText(mw)));
}

// Case 13 (3.5.3): a 4-byte character straddling byte 4,096 stays whole, in
// the byte pass and in a LongLineView.
void TestS1Load::reflowNeverSplitsCodePoint()
{
    HookGuard guard;
    const QByteArray emoji("\xF0\x9F\x98\x80");
    const QByteArray line = QByteArray(4094, 'a') + emoji + QByteArray(9000, 'b');
    const QByteArray wrapped = Utf8Scan::reflow(line, 4096);
    QVERIFY(wrapped.contains('\n'));
    QCOMPARE(QByteArray(wrapped).replace('\n', QByteArray()), line);
    for (const QByteArray &part : wrapped.split('\n')) {
        QVERIFY(Utf8Scan::validate(part.constData(), part.size()).valid);
        QVERIFY(part.size() <= 4096 + 3);
    }
    regression::TempDir dir;
    const QString path = dir.filePath("straddle.txt");
    QVERIFY(regression::writeBytes(path, line + '\n'));
    Document::setLongLineThresholdForTest(8192);
    Document doc;
    QVERIFY(doc.load(path));
    QCOMPARE(doc.viewKind(), ViewKind::LongLineView);
    const QByteArray held = bufferBytes(doc.buffer());
    QVERIFY(Utf8Scan::validate(held.constData(), held.size()).valid);
    QCOMPARE(held, wrapped + '\n');
}

// Case 14: Medium stays editable and round-trips UTF-16 on the new path
// (test_t1_3_encoding mediumModeDecodesUtf16, re-asserted).
void TestS1Load::mediumIsEditableAndRoundTripsUtf16()
{
    HookGuard guard;
    Document::setSizeThresholdsForTest(1024, kMiB);
    regression::TempDir dir;
    const QString path = dir.filePath("medium16.txt");
    QString text;
    for (int i = 0; i < 200; ++i)
        text += QString::fromUtf8("line %1 \xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9\n").arg(i);
    QByteArray bytes("\xFF\xFE", 2);
    bytes.append(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    QVERIFY(regression::writeBytes(path, bytes));
    Document doc;
    QVERIFY(doc.load(path));
    QCOMPARE(doc.fileMode(), Document::MediumFile);
    QCOMPARE(doc.viewKind(), ViewKind::Editable);
    QVERIFY(!doc.isReadOnly());
    QCOMPARE(doc.encoding(), QString("UTF-16LE-BOM"));
    QCOMPARE(doc.text(), text);
    QCOMPARE(bufferBytes(doc.buffer()), text.toUtf8());
    QCOMPARE(doc.save(), SaveResult::Ok);
    QCOMPARE(regression::readBytes(path), bytes);
}

// Case 15 (R1-2): bytes the lenient detector calls UTF-8 that fail strict
// validation, and windows-1252 bytes reopened as UTF-8, open through the
// decode path: read-only, lossy, and the buffer is valid UTF-8 (B1).
void TestS1Load::invalidUtf8OpensThroughDecodePath()
{
    regression::TempDir dir;
    const QList<QByteArray> fixtures = {QByteArray("abc \xC0\xAF def\n"), QByteArray("x \xED\xA0\x80 y\n")};
    for (const QByteArray &bytes : fixtures) {
        const QString path = dir.filePath("bad.txt");
        QVERIFY(regression::writeBytes(path, bytes));
        Document doc;
        QVERIFY(doc.load(path));
        const QString label = QString::fromLatin1(bytes.toHex());
        QVERIFY2(doc.encoding() == QStringLiteral("UTF-8"), qPrintable(label + " " + doc.encoding()));
        QVERIFY2(doc.isReadOnly() && doc.wasDecodedLossily(), qPrintable(label));
        const QByteArray held = bufferBytes(doc.buffer());
        QVERIFY2(!held.isEmpty() && Utf8Scan::validate(held.constData(), held.size()).valid, qPrintable(label));
    }
    // 0x93/0x94 (curly quotes) pin the detector to windows-1252.
    const QString path = dir.filePath("cp1252.txt");
    QVERIFY(regression::writeBytes(path, "\x93quoted\x94 caf\xE9\n"));
    Document doc;
    QVERIFY(doc.load(path));
    QCOMPARE(doc.encoding(), QStringLiteral("windows-1252"));
    QVERIFY(!doc.isReadOnly());
    QVERIFY(doc.reloadWithEncoding(QStringLiteral("UTF-8")));
    QCOMPARE(doc.encoding(), QStringLiteral("UTF-8"));
    QVERIFY(doc.isReadOnly());
    QVERIFY(doc.wasDecodedLossily());
    const QByteArray held = bufferBytes(doc.buffer());
    QVERIFY(!held.isEmpty() && Utf8Scan::validate(held.constData(), held.size()).valid);
}

// Case 16 (R1-2): the Preview cut never splits a 4-byte UTF-8 character or a
// UTF-16LE surrogate pair straddling the 2 MiB mark, so the decode is lossless.
void TestS1Load::previewCutRespectsCodePoints()
{
    HookGuard guard;
    Document::setMemoryBudgetForTest(kMiB);
    regression::TempDir dir;
    const QString utf8Path = dir.filePath("cut8.txt");
    QVERIFY(regression::writeBytes(utf8Path, QByteArray(kPreview - 2, 'a') + "\xF0\x9F\x98\x80" + "tail\n"));
    Document utf8;
    QVERIFY(utf8.load(utf8Path));
    QCOMPARE(utf8.viewKind(), ViewKind::Preview);
    QVERIFY(!utf8.wasDecodedLossily());
    // A Preview wraps long lines (3.5.2), so compare with the wrapped prefix.
    QCOMPARE(bufferBytes(utf8.buffer()), Utf8Scan::reflow(QByteArray(kPreview - 2, 'a'), 4096));

    const QString utf16Path = dir.filePath("cut16.txt");
    const qint64 units = (kPreview - 4) / 2;
    QByteArray utf16("\xFF\xFE", 2);
    for (qint64 i = 0; i < units; ++i)
        utf16.append("a\0", 2);
    utf16.append("\x3D\xD8\x00\xDE", 4);  // U+1F600: high at 2 MiB - 2, low at 2 MiB
    utf16.append("z\0\n\0", 4);
    QVERIFY(regression::writeBytes(utf16Path, utf16));
    Document doc16;
    QVERIFY(doc16.load(utf16Path));
    QCOMPARE(doc16.viewKind(), ViewKind::Preview);
    QCOMPARE(doc16.encoding(), QStringLiteral("UTF-16LE-BOM"));
    QVERIFY(!doc16.wasDecodedLossily());
    QCOMPARE(doc16.text().remove(QLatin1Char('\n')), QString(units, QLatin1Char('a')));
}

// Case 17 (R1-3, P1.11 F4): the original has a line over L, so it opens as a
// LongLineView (a partial view); its draft lands in a writable untitled tab.
void TestS1Load::draftForLongLineOriginalGoesToNewTab()
{
    HookGuard guard;
    Document::setLongLineThresholdForTest(256);
    regression::TempDir dir;
    const QString path = dir.filePath("longline.txt");
    const QByteArray fileBytes = QByteArray(300, 'q') + "\nshort\n";
    QVERIFY(regression::writeBytes(path, fileBytes));
    QDir(cacheDir()).removeRecursively();
    QVERIFY(QDir().mkpath(cacheDir()));
    const QString draftText = QStringLiteral("draft text\n");
    const QJsonObject draft{{"text", draftText}, {"originalFilePath", path},
                            {"encoding", "UTF-8"}, {"title", "draft"}, {"lineEnding", "LF"}};
    QVERIFY(regression::writeBytes(cacheDir() + "/a.json", QJsonDocument(draft).toJson()));

    MainWindow window;
    Session::instance().restoreDrafts(&window);
    Editor *fileEditor = nullptr;
    Editor *draftEditor = nullptr;
    for (Editor *e : allEditorsIn(window)) {
        if (e->document()->filePath() == path) fileEditor = e;
        if (e->toPlainText() == draftText) draftEditor = e;
    }
    QVERIFY(fileEditor);
    QCOMPARE(fileEditor->document()->viewKind(), ViewKind::LongLineView);
    QVERIFY(fileEditor->document()->isPartialView());
    QCOMPARE(fileEditor->toPlainText(), QString::fromLatin1(fileBytes));
    QVERIFY2(draftEditor, "the draft text is in no tab");
    QVERIFY(draftEditor != fileEditor);
    QVERIFY(draftEditor->document()->isUntitled());
    QVERIFY(!draftEditor->document()->isReadOnly());
    QCOMPARE(draftEditor->document()->property("originalFilePath").toString(), path);
    QDir(cacheDir()).removeRecursively();
}

// Case 20 (R1-9): a text whose UTF-16 length is over the cap opens as a Preview.
void TestS1Load::utf16CapForcesPreview()
{
    HookGuard guard;
    Document::setUtf16CapForTest(100);
    regression::TempDir dir;
    const QString path = dir.filePath("cap.txt");
    QVERIFY(regression::writeBytes(path, numberedLines(10)));
    Document doc;
    QVERIFY(doc.load(path));
    QCOMPARE(doc.viewKind(), ViewKind::Preview);
    QVERIFY(doc.isPartialView());
    QVERIFY(doc.isReadOnly());
}

// Equivalence guard for the whole-file encoding shortcut (perf/large-open):
// load must name the encoding the detector names and keep the same EOL and
// flags. Passes on the base too; it fails if the shortcut ever diverges.
void TestS1Load::encodingAndFlagsMatchDetectorPath()
{
    struct Case {
        const char *label;
        QByteArray bytes;
        const char *encoding;
        int eol;  // Document::LineEnding, or -1 for the configured default
        bool mixed, readOnly, lossy;
    };
    const QList<Case> cases = {
        {"utf8 lf", "plain\ntext\n", "UTF-8", Document::Unix, false, false, false},
        {"utf8 arabic crlf", "\xD8\xA8\xD8\xB3\xD9\x85\r\n\xD9\x84\r\n", "UTF-8", Document::Windows, false, false, false},
        {"utf8 bom crlf", "\xEF\xBB\xBF" "a\r\nb\r\n", "UTF-8-BOM", Document::Windows, false, false, false},
        {"utf8 mixed", "a\r\nb\nc\r\n", "UTF-8", Document::Windows, true, false, false},
        {"utf8 nul mid-line", QByteArray("ab\0cd\nef\n", 9), "UTF-8", Document::Unix, false, false, false},
        {"utf16le no bom", QByteArray("a\0b\0\r\0\n\0c\0d\0\r\0\n\0", 16), "UTF-16LE", Document::Windows, false, false, false},
        {"utf16be no bom", QByteArray("\0a\0b\0\n\0c\0\n", 10), "UTF-16BE", Document::Unix, false, false, false},
        {"cp1252", "\x93quoted\x94 caf\xE9\n", "windows-1252", Document::Unix, false, false, false},
        {"invalid utf8 overlong", "ab \xC0\xAF cd\n", "UTF-8", Document::Unix, false, true, true},
        {"empty", "", "UTF-8", -1, false, false, false},
    };
    regression::TempDir dir;
    for (const Case &c : cases) {
        const QString path = dir.filePath("eq.txt");
        QVERIFY(regression::writeBytes(path, c.bytes));
        const CharsetGuess guess = CharsetDetector::detectCharset(c.bytes);
        const QString detected = guess.hasBom ? guess.name + QStringLiteral("-BOM") : guess.name;
        Document doc;
        QVERIFY2(doc.load(path), c.label);
        QVERIFY2(doc.encoding() == detected, qPrintable(QString("%1: %2 vs detector %3").arg(c.label, doc.encoding(), detected)));
        QVERIFY2(doc.encoding() == QLatin1String(c.encoding), qPrintable(QString("%1: %2").arg(c.label, doc.encoding())));
        if (c.eol >= 0)
            QVERIFY2(doc.lineEnding() == c.eol, c.label);
        QVERIFY2(doc.hadMixedLineEndings() == c.mixed, c.label);
        QVERIFY2(doc.isReadOnly() == c.readOnly, c.label);
        QVERIFY2(doc.wasDecodedLossily() == c.lossy, c.label);
    }
}

PRIMEEDIT_REGRESSION_MAIN(TestS1Load)

#include "test_s1_load.moc"
