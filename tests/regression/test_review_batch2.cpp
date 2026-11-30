// Review batch 2 for 1.1.0 (Umar's screenshot review): R2 Function List
// filled when shown, R3 Cancel by default on prompts that discard edits, R4 no
// permanently disabled Settings items, R9 the Document Map preference applied
// at startup, R10 save-time rewrites off for a fresh profile.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/preferencesdialog.h"
#include "utils/settings.h"

#include <QAction>
#include <QCheckBox>
#include <QDockWidget>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include <QTreeView>

namespace {

bool showActive(QWidget &w)
{
    w.show();
    w.activateWindow();
    return QTest::qWaitForWindowActive(&w);
}

QString plain(const QAction *a) { return a->text().remove(QLatin1Char('&')); }

QMenu *topMenu(MainWindow &mw, const QString &title)
{
    for (QAction *a : mw.menuBar()->actions()) {
        if (plain(a) == title) return a->menu();
    }
    return nullptr;
}

// The first action with this label in the menu or any of its submenus.
QAction *findItem(QMenu *menu, const QString &label)
{
    if (!menu) return nullptr;
    for (QAction *a : menu->actions()) {
        if (plain(a) == label) return a;
        if (QAction *found = findItem(a->menu(), label)) return found;
    }
    return nullptr;
}

QDockWidget *dock(MainWindow &mw, const QString &title)
{
    for (QDockWidget *d : mw.findChildren<QDockWidget *>()) {
        if (d->windowTitle() == title) return d;
    }
    return nullptr;
}

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
           + QStringLiteral("/settings.json");
}

bool writeSettings(const QJsonObject &root)
{
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    return regression::writeBytes(settingsFile(), QJsonDocument(root).toJson());
}

} // namespace

class TestReviewBatch2 : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();
    void viewMenuTogglesFunctionList();
    void functionListFillsWhenDockShown();
    void functionListFollowsEdits();

private:
    bool m_freshTrim = true;
    bool m_freshFinalNewline = true;
    bool m_freshDocumentMap = true;
};

// A fresh profile: no settings file, and Settings as the app first reads it.
void TestReviewBatch2::initTestCase()
{
    QFile::remove(settingsFile());
    Settings &s = Settings::instance();
    s.load();
    m_freshTrim = s.trimTrailingWhitespace();
    m_freshFinalNewline = s.insertFinalNewline();
    m_freshDocumentMap = s.showMinimap();
}

void TestReviewBatch2::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
    QFile::remove(settingsFile());
    Settings::instance().setShowMinimap(false);
}

// R2: View > Function List exists, as in Notepad++, and follows the dock.
void TestReviewBatch2::viewMenuTogglesFunctionList()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    QAction *item = findItem(topMenu(mw, QStringLiteral("View")), QStringLiteral("Function List"));
    QVERIFY(item);
    QVERIFY(item->isCheckable());
    QVERIFY(!item->isChecked());
    item->trigger();
    QDockWidget *d = dock(mw, QStringLiteral("Function List"));
    QVERIFY(d);
    QVERIFY(d->isVisible());
    QVERIFY(item->isChecked());
}

// R2: showing the dock lists the open file's functions at once, not only after
// the next tab change. 500 ms is under the 1 s edit debounce, so only the
// visibility hook can fill it in time.
void TestReviewBatch2::functionListFillsWhenDockShown()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("a.cpp"));
    QVERIFY(regression::writeBytes(path, "int alpha(int x)\n{\n    return x;\n}\n\nvoid beta()\n{\n}\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(mw.openFile(path));
    QDockWidget *d = dock(mw, QStringLiteral("Function List"));
    QVERIFY(d);
    d->show();
    auto *tree = d->findChild<QTreeView *>();
    QVERIFY(tree);
    QTRY_COMPARE_WITH_TIMEOUT(tree->model()->rowCount(), 2, 500);
}

// R2: an edit that adds a function reaches the list (debounced).
void TestReviewBatch2::functionListFollowsEdits()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("b.cpp"));
    QVERIFY(regression::writeBytes(path, "int alpha(int x)\n{\n    return x;\n}\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    QDockWidget *d = dock(mw, QStringLiteral("Function List"));
    QVERIFY(d);
    d->show();
    auto *tree = d->findChild<QTreeView *>();
    QVERIFY(tree);
    QTRY_COMPARE_WITH_TIMEOUT(tree->model()->rowCount(), 1, 500);
    editor->setFocus();
    moveTo(editor, editor->textLength());
    keyChord(editor, Qt::Key_Return);
    typeText(editor, QStringLiteral("void gamma()"));
    QTRY_COMPARE(tree->model()->rowCount(), 2);
}

PRIMEEDIT_REGRESSION_MAIN(TestReviewBatch2)

#include "test_review_batch2.moc"
