// S4 views suite, second half (spec 2026-11-28-scintilla-migration.md 3.5.2,
// 3.5.3, 3.8.4, 3.8.7, 3.8.8, 5.4 A2, 5.5): view-kind notices, whole-text
// consumers off for LargeFile views, the Markdown overlay, the plugin API, and
// the R1-9 cases 7 and 8 on a 60 MiB LargeView.
#include "test_s4_views.h"

using namespace s4;

namespace {

// A ~20 KB C++ file of 300 small functions, and a Markdown file of headings.
QByteArray functionsSource()
{
    QByteArray bytes;
    for (int i = 0; i < 300; ++i) bytes += "int function" + QByteArray::number(i) + "()\n{\n    return 0;\n}\n";
    return bytes;
}

QByteArray markdownSource()
{
    QByteArray bytes;
    for (int i = 0; i < 300; ++i) bytes += "# Heading " + QByteArray::number(i) + "\n\nSome text here.\n\n";
    return bytes;
}

int functionRows(MainWindow &mw)
{
    auto *panel = mw.findChild<FunctionListPanel *>();
    if (!panel) return -1;
    panel->setEditor(mw.currentEditor());
    auto *tree = panel->findChild<QTreeView *>();
    return tree && tree->model() ? tree->model()->rowCount() : -1;
}

QString openLargeViewSixtyMiB(const regression::TempDir &dir, MainWindow &mw, Editor **editor)
{
    const QString path = dir.filePath("sixty.txt");
    if (!regression::writeBytes(path, numberedLines(60 * kMiB / 80))) return QStringLiteral("write failed");
    *editor = mw.openFile(path);
    if (!*editor) return QStringLiteral("open failed");
    if ((*editor)->document()->viewKind() != ViewKind::LargeView) return QStringLiteral("not a LargeView");
    return QString();
}

} // namespace

// A2 and 3.5.2/3.5.3: the open notice names the view kind truthfully. A
// LargeView is whole and read-only (not "part of" anything), a LongLineView
// says its lines were wrapped, and only a Preview says part of the file is
// loaded. The save and conversion refusals use the same wording.
void TestS4Views::viewKindNoticesNameTheView()
{
    HookGuard guard;
    regression::TempDir dir;
    const QString big = dir.filePath("big.log");
    QVERIFY(regression::writeBytes(big, numberedLines(400)));
    Document::setSizeThresholdsForTest(1024, 4096);
    {
        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(big);
        QVERIFY(editor);
        QCOMPARE(editor->document()->viewKind(), ViewKind::LargeView);
        const QString notice = notificationText(mw);
        QVERIFY2(notice.contains(QStringLiteral("read-only"), Qt::CaseInsensitive), qPrintable(notice));
        QVERIFY2(!notice.contains(QStringLiteral("part of"), Qt::CaseInsensitive), qPrintable(notice));
        QVERIFY(QMetaObject::invokeMethod(&mw, "convertToUTF8BOM", Qt::DirectConnection));
        const QString refusal = notificationText(mw);
        QVERIFY2(refusal.contains(QStringLiteral("read-only"), Qt::CaseInsensitive), qPrintable(refusal));
        QVERIFY2(!refusal.contains(QStringLiteral("part of"), Qt::CaseInsensitive), qPrintable(refusal));
    }
    Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
    Document::setLongLineThresholdForTest(1024);
    const QString wide = dir.filePath("wide.json");
    QVERIFY(regression::writeBytes(wide, QByteArray(5000, 'a') + "\nshort\n"));
    {
        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(wide);
        QVERIFY(editor);
        QCOMPARE(editor->document()->viewKind(), ViewKind::LongLineView);
        const QString notice = notificationText(mw);
        QVERIFY2(notice.contains(QStringLiteral("too long to edit")), qPrintable(notice));
        QVERIFY2(notice.contains(QStringLiteral("4,096 bytes")), qPrintable(notice));
    }
    Document::setLongLineThresholdForTest(-1);
    Document::setMemoryBudgetForTest(kMiB);
    const QString preview = dir.filePath("preview.txt");
    QVERIFY(regression::writeBytes(preview, numberedLines(3 * kMiB / 80)));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(preview);
    QVERIFY(editor);
    QCOMPARE(editor->document()->viewKind(), ViewKind::Preview);
    const QString notice = notificationText(mw);
    QVERIFY2(notice.contains(QStringLiteral("part of"), Qt::CaseInsensitive), qPrintable(notice));
}

// 3.8.8: the function list and the Markdown outline and preview do not build
// whole-text strings for a LargeFile view. Each check has a small-file control
// that shows it can fail.
void TestS4Views::wholeTextConsumersOffForLargeView()
{
    HookGuard guard;
    regression::TempDir dir;
    const QString smallCpp = dir.filePath("small.cpp");
    const QString bigCpp = dir.filePath("big.cpp");
    const QString smallMd = dir.filePath("small.md");
    const QString bigMd = dir.filePath("big.md");
    QVERIFY(regression::writeBytes(smallCpp, "int one()\n{\n    return 1;\n}\n"));
    QVERIFY(regression::writeBytes(bigCpp, functionsSource()));
    QVERIFY(regression::writeBytes(smallMd, "# One\n\ntext\n"));
    QVERIFY(regression::writeBytes(bigMd, markdownSource()));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QDockWidget *outline = mw.findChild<QDockWidget *>(QStringLiteral("markdownOutlineDock"));
    QVERIFY(outline);

    QVERIFY(mw.openFile(smallCpp));
    QVERIFY2(functionRows(mw) > 0, "control: the function list found nothing in a small file");
    mw.findChild<MarkdownModeController *>()->outlineAction()->setChecked(true);  // off by default
    QVERIFY(mw.openFile(smallMd));
    QTRY_VERIFY2(outline->isVisible(), "control: no outline for a small Markdown file");

    Document::setSizeThresholdsForTest(1024, 4096);
    Editor *cpp = mw.openFile(bigCpp);
    QVERIFY(cpp);
    QCOMPARE(cpp->document()->viewKind(), ViewKind::LargeView);
    QCOMPARE(functionRows(mw), 0);
    Editor *md = mw.openFile(bigMd);
    QVERIFY(md);
    QCOMPARE(md->document()->viewKind(), ViewKind::LargeView);
    QVERIFY2(!outline->isVisible(), "the outline parsed a LargeFile view");
    auto *markdown = mw.findChild<MarkdownModeController *>();
    QVERIFY(markdown);
    markdown->cycle(md);
    QCOMPARE(MarkdownModeController::modeOf(md), MarkdownModeController::Mode::Source);
    QVERIFY(!markdown->dock()->isVisible());
}

// 3.8.4: the Rendered overlay covers the whole Scintilla view, viewport
// included, and follows it when the window resizes.
void TestS4Views::markdownOverlayCoversTheEditor()
{
    regression::TempDir dir;
    const QString path = dir.filePath("doc.md");
    QVERIFY(regression::writeBytes(path, "# Title\n\nBody text.\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    auto *markdown = mw.findChild<MarkdownModeController *>();
    QVERIFY(markdown);
    markdown->setMode(editor, MarkdownModeController::Mode::Rendered);
    auto *overlay = editor->findChild<MarkdownPreview *>(QStringLiteral("markdownRenderedOverlay"));
    QVERIFY(overlay);
    QTRY_VERIFY(overlay->isVisible());
    QCOMPARE(overlay->geometry(), editor->rect());
    QVERIFY(overlay->geometry().contains(editor->viewport()->geometry()));
    mw.resize(900, 600);
    QTRY_COMPARE(overlay->geometry(), editor->rect());
    QVERIFY(overlay->geometry().contains(editor->viewport()->geometry()));
}

// 3.8.7: the plugin API's cursor position and column are UTF-16 units.
void TestS4Views::pluginCursorPositionIsUtf16()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    setEditorText(editor, QStringLiteral("\U0001F600x"));
    moveTo(editor, 3);
    EditorAPI *api = mw.editorAPI();
    QVERIFY(api);
    QCOMPARE(api->cursorPosition(), 3);
    QCOMPARE(api->cursorColumn(), 4);
    api->setCursorPosition(2);
    QCOMPARE(editor->cursorPosition(), 2);
}

// Case 7 (R1-9): in a 60 MiB LargeView, after Ctrl+End, 20 caret moves each
// update the status bar in <= 10 ms (median; a timing case, 5.2 rule 4).
void TestS4Views::largeViewCaretMovesUpdateStatusFast()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = nullptr;
    const QString failure = openLargeViewSixtyMiB(dir, mw, &editor);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    auto *bar = mw.findChild<StatusBarWidget *>();
    QVERIFY(bar);
    keyChord(editor, Qt::Key_End, Qt::ControlModifier);
    QVector<qint64> micros;
    for (int i = 0; i < 20; ++i) {
        QElapsedTimer timer;
        timer.start();
        keyChord(editor, Qt::Key_Up);
        bar->updateFromEditor(editor);
        micros << timer.nsecsElapsed() / 1000;
    }
    std::sort(micros.begin(), micros.end());
    qInfo("caret move + status update: median %lld us, max %lld us", micros[10], micros.last());
    timingCheck("caret move + status update, median", micros[10] / 1000, 10);
    const qint64 lines = 60 * kMiB / 80 + 1;
    QVERIFY2(statusLabel(mw, QStringLiteral("Ln :")).startsWith(QStringLiteral("Ln : %1 ").arg(lines - 20)),
             qPrintable(statusLabel(mw, QStringLiteral("Ln :"))));
}

// Case 8 (R1-9): Select All in that view, plus the status-bar update, raises
// the peak RSS by less than 1 MiB: nothing builds a QString of the selection.
void TestS4Views::largeViewSelectAllAllocatesNothing()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = nullptr;
    const QString failure = openLargeViewSixtyMiB(dir, mw, &editor);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    auto *bar = mw.findChild<StatusBarWidget *>();
    QVERIFY(bar);
    QTest::qWait(100);
    QVERIFY(resetPeakRss());
    const qint64 before = peakRssKiB();
    QVERIFY(QMetaObject::invokeMethod(&mw, "selectAll", Qt::DirectConnection));
    editor->repaint();
    QTest::qWait(100);
    bar->updateFromEditor(editor);
    const qint64 delta = peakRssKiB() - before;
    qInfo("Select All + status update: peak RSS +%lld KiB", delta);
    QVERIFY(editor->hasSelection());
    QCOMPARE(editor->selectionLength(), editor->textLength());
#ifdef PRIMEEDIT_TIMING_ASSERTS
    QVERIFY2(delta < 1024, qPrintable(QStringLiteral("peak RSS rose by %1 KiB").arg(delta)));
#else
    QVERIFY2(delta < 32768, qPrintable(QStringLiteral("peak RSS rose by %1 KiB").arg(delta)));
#endif
}

// Section 12, SB5 gate O1: a one-line notice keeps the bar slim, as in
// Notepad++. It must not take a share of the window's height from the editor:
// at 1380x880 it grew to about 400 px. Both the info form (Dismiss) and the
// question form (two buttons) are checked.
void TestS4Views::notificationBarFitsItsText()
{
    MainWindow mw;
    mw.resize(1380, 880);
    mw.show();
    QVERIFY(QTest::qWaitForWindowExposed(&mw));
    auto *bar = mw.findChild<NotificationBar *>();
    QVERIFY(bar);
    const int limit = 3 * QFontMetrics(bar->font()).lineSpacing();
    mw.showNotification(QStringLiteral("One line of notice text."));
    QTRY_VERIFY(bar->isVisible());
    QCoreApplication::processEvents();
    QVERIFY2(bar->height() <= limit,
             qPrintable(QStringLiteral("info bar %1 px, limit %2 px").arg(bar->height()).arg(limit)));
    bar->showChoice(QStringLiteral("'x.txt' was changed by another program."), QStringLiteral("Reload"),
                    QStringLiteral("Keep mine"));
    QCoreApplication::processEvents();
    QVERIFY2(bar->height() <= limit,
             qPrintable(QStringLiteral("choice bar %1 px, limit %2 px").arg(bar->height()).arg(limit)));
    QVERIFY(mw.tabWidget()->height() > mw.height() / 2);
}

void TestS4Views::longNoticeWrapsWithoutWideningWindow_data()
{
    QTest::addColumn<int>("phraseCount");
    for (int n : {1, 4, 8, 20, 40}) QTest::addRow("%d phrases", n) << n;
}

// SC7-T gate F3: a long single-line notice widened a 1380 px window to
// 2660 px. The label wraps instead, and the Fixed-height bar grows to its
// wrapped height, so all of the text shows without clipping. PR #20 gate V1:
// nor may the first show size the hidden bar at Qt's default width and so
// make the window taller (880 px to 1877 px for 20 phrases).
void TestS4Views::longNoticeWrapsWithoutWideningWindow()
{
    QFETCH(int, phraseCount);
    MainWindow mw;
    mw.resize(1380, 880);
    mw.show();
    QVERIFY(QTest::qWaitForWindowExposed(&mw));
    auto *bar = mw.findChild<NotificationBar *>();
    QVERIFY(bar);
    QStringList phrases;
    for (int i = 1; i <= phraseCount; ++i) phrases << QStringLiteral("notice phrase number %1 of many").arg(i);
    mw.showNotification(phrases.join(QStringLiteral(", ")));
    QTRY_VERIFY(bar->isVisible());
    QCoreApplication::processEvents();
    QVERIFY2(mw.width() <= 1380, qPrintable(QStringLiteral("window %1 px wide").arg(mw.width())));
    QVERIFY2(mw.height() <= 880, qPrintable(QStringLiteral("window %1 px tall").arg(mw.height())));
    QVERIFY2(bar->width() <= mw.width(), qPrintable(QStringLiteral("bar %1 px wide").arg(bar->width())));
    QCOMPARE(bar->height(), bar->sizeHint().height());
    auto *label = bar->findChild<QLabel *>();
    QVERIFY(label);
    QVERIFY2(label->height() >= label->heightForWidth(label->width()),
             qPrintable(QStringLiteral("label %1 px, needs %2 px").arg(label->height())
                            .arg(label->heightForWidth(label->width()))));
}
