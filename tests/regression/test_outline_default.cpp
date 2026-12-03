// The Markdown Outline panel stays closed until asked for. It used to open on
// the left for every Markdown tab, and closing it lasted only until the next
// launch, because the View > Markdown Outline toggle started checked.
#include "support.h"

#include "ui/mainwindow.h"
#include "ui/markdownmode.h"

#include <QAction>
#include <QDockWidget>

class TestOutlineDefault : public QObject
{
    Q_OBJECT

private:
    static bool showActive(MainWindow &mw)
    {
        mw.resize(1200, 800);
        mw.show();
        mw.activateWindow();
        return QTest::qWaitForWindowActive(&mw);
    }

private slots:
    void outlineStaysClosedForMarkdown();
    void toggleStillShowsOutline();
};

void TestOutlineDefault::outlineStaysClosedForMarkdown()
{
    regression::TempDir dir;
    const QString md = dir.filePath("notes.md");
    QVERIFY(regression::writeBytes(md, "# One\n\n## Two\n\ntext\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    auto *markdown = mw.findChild<MarkdownModeController *>();
    QVERIFY(markdown);
    QVERIFY(mw.openFile(md));
    QTest::qWait(200);
    QVERIFY2(!markdown->outlineAction()->isChecked(), "the Outline toggle starts checked");
    QVERIFY2(!markdown->outlineDock()->isVisible(), "the Outline panel opened for a Markdown tab");
}

void TestOutlineDefault::toggleStillShowsOutline()
{
    regression::TempDir dir;
    const QString md = dir.filePath("notes.md");
    QVERIFY(regression::writeBytes(md, "# One\n\ntext\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    auto *markdown = mw.findChild<MarkdownModeController *>();
    QVERIFY(markdown);
    QVERIFY(mw.openFile(md));
    markdown->outlineAction()->setChecked(true);
    QTRY_VERIFY(markdown->outlineDock()->isVisible());
    markdown->outlineAction()->setChecked(false);
    QTRY_VERIFY(!markdown->outlineDock()->isVisible());
}

QTEST_MAIN(TestOutlineDefault)
#include "test_outline_default.moc"
