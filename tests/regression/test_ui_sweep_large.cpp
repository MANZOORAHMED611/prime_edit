// UI sweep suite, second half: whole-text commands on LargeFile views, paste
// with an empty clipboard, the Find dialog's captions and the read-only
// wording (sweep bugs B2, B3, B13, B14, B19).
#include "test_ui_sweep.h"

using namespace sweep;

namespace {

// A LargeView of 400 short lines: the size thresholds are lowered, so the
// view kind is the one a 60 MiB file gets without the cost.
Editor *openLargeView(MainWindow &mw, const regression::TempDir &dir, qint64 lines = 400)
{
    const QString path = dir.filePath("big.log");
    if (!regression::writeBytes(path, numberedLines(lines))) return nullptr;
    Document::setSizeThresholdsForTest(1024, 4096);
    Editor *editor = mw.openFile(path);
    return editor && editor->document()->viewKind() == ViewKind::LargeView ? editor : nullptr;
}

// A LongLineView: one line over the (lowered) long-line threshold.
Editor *openLongLineView(MainWindow &mw, const regression::TempDir &dir)
{
    const QString path = dir.filePath("long.json");
    if (!regression::writeBytes(path, QByteArray(5000, 'a') + "\nshort\n")) return nullptr;
    Document::setLongLineThresholdForTest(1024);
    Editor *editor = mw.openFile(path);
    return editor && editor->document()->viewKind() == ViewKind::LongLineView ? editor : nullptr;
}

} // namespace

// B2: Print on a LargeView (60 MiB) or LongLineView (2 MiB line) laid out the
// whole text for the preview and froze for minutes. Print is a whole-text
// consumer (spec 3.8.8): off for LargeFile views, with a notice if reached.
void TestUiSweep::printIsOffForLargeFileViews()
{
    HookGuard guard;
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QAction *print = menuAction(mw, QStringLiteral("File"), QStringLiteral("Print..."));
    QVERIFY(print);
    QVERIFY2(print->isEnabled(), "control: Print is off for the startup Untitled tab");

    QVERIFY(openLargeView(mw, dir));
    QVERIFY2(!print->isEnabled(), "Print is enabled for a LargeView");
    ModalCatcher catcher;
    QVERIFY(QMetaObject::invokeMethod(&mw, "printFile", Qt::DirectConnection));
    QVERIFY2(catcher.seen().isEmpty(), qPrintable(catcher.seen().join(" | ")));
    QVERIFY2(notificationText(mw).contains(QStringLiteral("large-file")), qPrintable(notificationText(mw)));

    QVERIFY(openLongLineView(mw, dir));
    QVERIFY2(!print->isEnabled(), "Print is enabled for a LongLineView");
}

// B3: View > Summary on a LargeView built the whole text and split it into
// words: ~9.5 s and a multiple of the file in memory for 60 MiB. Lines and
// characters come from the buffer; words are not counted for such a view.
void TestUiSweep::summaryOfLargeViewBuildsNoWholeText()
{
    HookGuard guard;
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = openLargeView(mw, dir, 16 * kMiB / 80);
    QVERIFY(editor);
    QVERIFY(resetPeakRss());
    const qint64 before = peakRssKiB();
    ModalCatcher catcher;
    QVERIFY(QMetaObject::invokeMethod(&mw, "showSummary", Qt::DirectConnection));
    const qint64 grewKiB = peakRssKiB() - before;
    qInfo("Summary of a 16 MiB LargeView: peak RSS +%lld KiB", grewKiB);
    QCOMPARE(catcher.seen().size(), 1);
    const QString shown = catcher.seen().first();
    QVERIFY2(shown.contains(QStringLiteral("Lines: %1").arg(editor->lineCount())), qPrintable(shown));
    QVERIFY2(shown.contains(QStringLiteral("Characters: %1").arg(editor->textLength())), qPrintable(shown));
    // The text alone is 32 MiB as a QString.
    QVERIFY2(grewKiB < 12 * 1024, qPrintable(QString("peak RSS +%1 KiB").arg(grewKiB)));
}
