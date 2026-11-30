// Toolbar and tab icons must stay sharp on scaled (HiDPI) displays.
// Bug: tab badges were painted into a fixed 16x16 device-pixel QPixmap, so on a
// 1.7x screen Qt upscaled them and they rendered blurry. The toolbar drew its
// icons at 20px; the owner chose 24px (2026-11-29).
#include "support.h"

#include "core/documentmanager.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QToolBar>

namespace {

// The device pixels Qt hands the tab bar for a 16px icon at the given scale.
QSize devicePixels(const QIcon &icon, qreal scale)
{
    const QPixmap px = icon.pixmap(QSize(16, 16), scale);
    return px.size();
}

bool showActive(QWidget &w)
{
    w.show();
    w.activateWindow();
    return QTest::qWaitForWindowActive(&w);
}

} // namespace

class TestUiIcons : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void toolbarIconsAre24px();
    void fileBadgeHasDevicePixelsAtEachScale_data();
    void fileBadgeHasDevicePixelsAtEachScale();
    void modifiedBadgeHasDevicePixelsAtDoubleScale();
    void aboutShowsApplicationVersion();
};

void TestUiIcons::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
}

void TestUiIcons::toolbarIconsAre24px()
{
    MainWindow mw;
    auto *toolbar = mw.findChild<QToolBar *>(QStringLiteral("MainToolBar"));
    QVERIFY(toolbar);
    QCOMPARE(toolbar->iconSize(), QSize(24, 24));
}

void TestUiIcons::fileBadgeHasDevicePixelsAtEachScale_data()
{
    QTest::addColumn<qreal>("scale");
    QTest::addColumn<QSize>("expected");
    QTest::newRow("1x") << qreal(1.0) << QSize(16, 16);
    QTest::newRow("2x") << qreal(2.0) << QSize(32, 32);
    QTest::newRow("3x") << qreal(3.0) << QSize(48, 48);
}

void TestUiIcons::fileBadgeHasDevicePixelsAtEachScale()
{
    QFETCH(qreal, scale);
    QFETCH(QSize, expected);
    const QIcon icon = TabBar::iconForFile(QStringLiteral("/tmp/notes.md"));
    QCOMPARE(devicePixels(icon, scale), expected);
}

void TestUiIcons::modifiedBadgeHasDevicePixelsAtDoubleScale()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("a.txt"));
    QVERIFY(regression::writeBytes(path, "hello\n"));

    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    typeText(editor, QStringLiteral("x"));
    QVERIFY(editor->document()->isModified());

    auto *tabs = mw.findChild<TabWidget *>();
    QVERIFY(tabs);
    QTRY_COMPARE(devicePixels(tabs->tabIcon(tabs->currentIndex()), 2.0), QSize(32, 32));
}

// Help > About must show the running version, not a hard-coded one
// (1.1.0 shipped saying "PrimeEdit 1.0").
void TestUiIcons::aboutShowsApplicationVersion()
{
    const QString previous = QCoreApplication::applicationVersion();
    QCoreApplication::setApplicationVersion(QStringLiteral("9.8.7"));
    const QString text = MainWindow::aboutText();
    QCoreApplication::setApplicationVersion(previous);
    QVERIFY2(text.contains(QStringLiteral("PrimeEdit 9.8.7")), qPrintable(text));
    // The tagline is the project's own one-line description (review R1).
    QVERIFY2(text.contains(QStringLiteral("A fast, native text editor for Linux.")), qPrintable(text));
    QVERIFY2(!text.contains(QStringLiteral("structured documents")), qPrintable(text));

    // The heading stays on one line even in a box too narrow for it.
    QTextDocument doc;
    doc.setHtml(text);
    doc.setTextWidth(60);
    doc.documentLayout()->documentSize();
    const QTextBlock heading = doc.firstBlock();
    QVERIFY2(heading.text().contains(QStringLiteral("9.8.7")), qPrintable(heading.text()));
    QCOMPARE(heading.layout()->lineCount(), 1);
}

PRIMEEDIT_REGRESSION_MAIN(TestUiIcons)

#include "test_ui_icons.moc"
