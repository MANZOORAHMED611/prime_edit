// T5 (spec 2026-12-02-folder-pane.md, section 3.5): the "folderPane" key of
// session.json, {"root": "/abs/clean/path", "visible": bool}. visible is the
// user's intent (View > Folder Pane checked), never the dock's visibility.
#include "support.h"

#include "core/session.h"
#include "ui/mainwindow.h"
#include "utils/settings.h"

#include <QAction>
#include <QDockWidget>
#include <QLabel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

QString dataDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir + QStringLiteral("/sessions"));
    return dir;
}

QString sessionPath()
{
    return dataDir() + QStringLiteral("/session.json");
}

QJsonObject readJson(const QString &path)
{
    return QJsonDocument::fromJson(regression::readBytes(path)).object();
}

bool writeJson(const QString &path, const QJsonObject &json)
{
    return regression::writeBytes(path, QJsonDocument(json).toJson());
}

QJsonObject folderKey(const QString &root, bool visible)
{
    return QJsonObject{{"root", root}, {"visible", visible}};
}

QDockWidget *folderDock(MainWindow &window)
{
    return window.findChild<QDockWidget *>(QStringLiteral("folderPaneDock"));
}

// A 1.1.7 session.json: no "folderPane" key.
QJsonObject session117(const QString &file)
{
    const QJsonObject doc{{"path", file}, {"bookmarks", QJsonArray()}, {"foldedRegions", QJsonArray()}};
    return QJsonObject{{"files", QJsonArray{doc}}, {"activeTab", 0}};
}

} // namespace

class TestF2SessionFolder : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void keyRoundTrips_data();
    void keyRoundTrips();
    void noRootWritesNoKey();
    void missingFolderKeepsKeyAndHidesPane();
    void badRootIsIgnored_data();
    void badRootIsIgnored();
    void sessionWithoutKeyLoadsUnchanged();
    void namedSessionsCarryTheFolder();
    void restoreSessionOffDoesNotApplyKey();
    void loadingKeyAppliesPaneVisibility();
};

void TestF2SessionFolder::init()
{
    QFile::remove(sessionPath());
    Settings::instance().setRestoreSession(true);
}

void TestF2SessionFolder::keyRoundTrips_data()
{
    QTest::addColumn<bool>("visible");
    QTest::newRow("visible") << true;
    QTest::newRow("hidden") << false;
}

void TestF2SessionFolder::keyRoundTrips()
{
    QFETCH(bool, visible);
    regression::TempDir folder;
    MainWindow first;
    first.setFolderRoot(folder.path() + QStringLiteral("/"), visible);
    Session::instance().save(&first);
    QCOMPARE(readJson(sessionPath()).value("folderPane").toObject(), folderKey(folder.path(), visible));

    MainWindow second;
    Session::instance().restoreFiles(&second);
    QCOMPARE(second.folderRoot(), folder.path());
    QCOMPARE(second.folderPaneAction()->isChecked(), visible);
    QCOMPARE(folderDock(second)->isHidden(), !visible);
}

void TestF2SessionFolder::noRootWritesNoKey()
{
    regression::TempDir dir;
    const QString file = dir.filePath(QStringLiteral("only.txt"));
    QVERIFY(regression::writeBytes(file, "x\n"));
    MainWindow window;
    QVERIFY(window.openFile(file));
    Session::instance().save(&window);
    const QJsonObject json = readJson(sessionPath());
    QVERIFY(json.contains("files"));
    QVERIFY(!json.contains("folderPane"));
}

// An external drive not mounted yet: the folder is kept, the pane stays
// hidden, and the key is written back as it was.
void TestF2SessionFolder::missingFolderKeepsKeyAndHidesPane()
{
    regression::TempDir dir;
    const QString missing = dir.filePath(QStringLiteral("not-mounted"));
    QVERIFY(writeJson(sessionPath(), QJsonObject{{"files", QJsonArray()}, {"activeTab", 0},
                                                 {"folderPane", folderKey(missing, true)}}));
    MainWindow window;
    Session::instance().restoreFiles(&window);
    QCOMPARE(window.folderRoot(), missing);
    QVERIFY(window.folderPaneAction()->isChecked());
    QVERIFY(folderDock(window)->isHidden());

    QFile::remove(sessionPath());
    Session::instance().save(&window);
    QCOMPARE(readJson(sessionPath()).value("folderPane").toObject(), folderKey(missing, true));
}

void TestF2SessionFolder::badRootIsIgnored_data()
{
    QTest::addColumn<QJsonValue>("pane");
    QTest::newRow("number root") << QJsonValue(QJsonObject{{"root", 42}, {"visible", true}});
    QTest::newRow("relative root") << QJsonValue(folderKey(QStringLiteral("rel/dir"), true));
    QTest::newRow("empty root") << QJsonValue(folderKey(QString(), true));
    QTest::newRow("no root") << QJsonValue(QJsonObject{{"visible", true}});
    QTest::newRow("not an object") << QJsonValue(QStringLiteral("/tmp"));
}

void TestF2SessionFolder::badRootIsIgnored()
{
    QFETCH(QJsonValue, pane);
    QVERIFY(writeJson(sessionPath(), QJsonObject{{"files", QJsonArray()}, {"folderPane", pane}}));
    MainWindow window;
    Session::instance().restoreFiles(&window);
    QVERIFY2(window.folderRoot().isEmpty(), qPrintable(window.folderRoot()));
    QVERIFY(!window.folderPaneAction()->isChecked());
}

// 1.1.7 wrote no key: its files load as before and no folder appears.
void TestF2SessionFolder::sessionWithoutKeyLoadsUnchanged()
{
    regression::TempDir dir;
    const QString file = dir.filePath(QStringLiteral("old.txt"));
    QVERIFY(regression::writeBytes(file, "old\n"));
    QVERIFY(writeJson(sessionPath(), session117(file)));
    MainWindow window;
    Session::instance().restoreFiles(&window);
    QVERIFY(window.folderRoot().isEmpty());
    QCOMPARE(window.currentEditor() != nullptr, true);
    Session::instance().save(&window);
    QVERIFY(!readJson(sessionPath()).contains("folderPane"));
}

// Named sessions use the same functions: one saved with a folder brings it
// back; one without the key leaves the current folder as it is.
void TestF2SessionFolder::namedSessionsCarryTheFolder()
{
    regression::TempDir saved;
    regression::TempDir current;
    MainWindow first;
    first.setFolderRoot(saved.path(), true);
    Session::instance().saveSession(QStringLiteral("f2-with-folder"), &first);

    MainWindow second;
    second.setFolderRoot(current.path(), true);
    Session::instance().loadSession(QStringLiteral("f2-with-folder"), &second);
    QCOMPARE(second.folderRoot(), saved.path());

    regression::TempDir dir;
    const QString file = dir.filePath(QStringLiteral("n.txt"));
    QVERIFY(regression::writeBytes(file, "n\n"));
    QVERIFY(writeJson(dataDir() + QStringLiteral("/sessions/f2-no-folder.json"), session117(file)));
    Session::instance().loadSession(QStringLiteral("f2-no-folder"), &second);
    QCOMPARE(second.folderRoot(), saved.path());
    Session::instance().deleteSession(QStringLiteral("f2-with-folder"));
    Session::instance().deleteSession(QStringLiteral("f2-no-folder"));
}

// Restore follows the "restore session" preference, as files and geometry do.
void TestF2SessionFolder::restoreSessionOffDoesNotApplyKey()
{
    regression::TempDir folder;
    QVERIFY(writeJson(sessionPath(), QJsonObject{{"files", QJsonArray()},
                                                 {"folderPane", folderKey(folder.path(), true)}}));
    Settings::instance().setRestoreSession(false);
    MainWindow window;
    window.restoreStartupState();
    Settings::instance().setRestoreSession(true);
    QVERIFY(window.folderRoot().isEmpty());

    MainWindow restored;
    restored.restoreStartupState();
    QCOMPARE(restored.folderRoot(), folder.path());
}

// Umar's F2b gate (m1): applying the key sets View > Folder Pane to visible
// and shows the dock only when visible and the root is a folder. Loading a
// named session into a window whose pane is showing must not leave the dock
// open with the action unchecked, nor a "Folder not found" pane open.
void TestF2SessionFolder::loadingKeyAppliesPaneVisibility()
{
    regression::TempDir current;
    regression::TempDir other;
    const QString missing = other.filePath(QStringLiteral("not-mounted"));
    const QString sessions = dataDir() + QStringLiteral("/sessions/");
    QVERIFY(writeJson(sessions + "f2-hidden.json",
                      QJsonObject{{"files", QJsonArray()}, {"folderPane", folderKey(other.path(), false)}}));
    QVERIFY(writeJson(sessions + "f2-missing.json",
                      QJsonObject{{"files", QJsonArray()}, {"folderPane", folderKey(missing, true)}}));
    MainWindow window;
    window.show();
    window.setFolderRoot(current.path(), true);
    QVERIFY(folderDock(window)->isVisible());

    Session::instance().loadSession(QStringLiteral("f2-hidden"), &window);
    QCOMPARE(window.folderRoot(), other.path());
    QVERIFY(!window.folderPaneAction()->isChecked());
    QVERIFY2(folderDock(window)->isHidden(), "visible:false left the dock shown");

    window.setFolderRoot(current.path(), true);
    Session::instance().loadSession(QStringLiteral("f2-missing"), &window);
    QCOMPARE(window.folderRoot(), missing);
    QVERIFY(window.folderPaneAction()->isChecked());
    QVERIFY2(folderDock(window)->isHidden(), "a missing root left the dock shown");

    window.folderPaneAction()->trigger();  // F1: the first click shows the pane
    QVERIFY(window.folderPaneAction()->isChecked());
    QVERIFY(folderDock(window)->isVisible());
    auto *label = folderDock(window)->findChild<QLabel *>(QStringLiteral("folderPathLabel"));
    QVERIFY(label && label->text().startsWith(QStringLiteral("Folder not found")));
    Session::instance().deleteSession(QStringLiteral("f2-hidden"));
    Session::instance().deleteSession(QStringLiteral("f2-missing"));
}

PRIMEEDIT_REGRESSION_MAIN(TestF2SessionFolder)
#include "test_f2_session_folder.moc"
