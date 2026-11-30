// Review batch 2 for 1.1.0 (Umar's screenshot review): R2 Function List
// filled when shown, R3 Cancel by default on prompts that discard edits, R4 no
// permanently disabled Settings items, R9 Document Map hidden at startup as in
// 1.0.2 and kept open when tabbed, R10 save-time rewrites off for a fresh
// profile; no dead Preferences controls.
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

// Answers the next QMessageBox the way a user at the keyboard would: records
// its default button, then presses the key on the focused button. Any other
// dialog that follows (Reopen's encoding list) is rejected.
class PromptKeyPresser : public QObject
{
public:
    explicit PromptKeyPresser(int key) : m_key(key)
    {
        connect(&m_timer, &QTimer::timeout, this, [this]() { poll(); });
        m_timer.start(20);
    }
    bool seen() const { return m_seen; }
    bool closedByKey() const { return m_closedByKey; }
    QMessageBox::StandardButton defaultButton() const { return m_default; }

private:
    void poll()
    {
        QWidget *modal = QApplication::activeModalWidget();
        auto *box = qobject_cast<QMessageBox *>(modal);
        if (box && !m_seen) {
            m_seen = true;
            m_default = box->defaultButton() ? box->standardButton(box->defaultButton())
                                             : QMessageBox::NoButton;
            QWidget *target = box->focusWidget() ? box->focusWidget() : box;
            QTest::keyClick(target, Qt::Key(m_key));
            m_closedByKey = !box->isVisible();
        } else if (auto *dialog = qobject_cast<QDialog *>(modal)) {
            dialog->reject();  // a key that did not close the box, or a later dialog
        }
    }
    QTimer m_timer;
    int m_key;
    bool m_seen = false;
    bool m_closedByKey = false;
    QMessageBox::StandardButton m_default = QMessageBox::NoButton;
};

QAction *firstCharacterSet(MainWindow &mw)
{
    QAction *sets = findItem(topMenu(mw, QStringLiteral("Encoding")), QStringLiteral("Character Sets"));
    if (!sets || !sets->menu() || sets->menu()->actions().isEmpty()) return nullptr;
    QMenu *region = sets->menu()->actions().first()->menu();
    return region && !region->actions().isEmpty() ? region->actions().first() : nullptr;
}

QAction *promptAction(MainWindow &mw, const QString &which)
{
    if (which == QLatin1String("reload"))
        return findItem(topMenu(mw, QStringLiteral("File")), QStringLiteral("Reload from Disk"));
    if (which == QLatin1String("reopen"))
        return findItem(topMenu(mw, QStringLiteral("Encoding")), QStringLiteral("Reopen with Encoding..."));
    return firstCharacterSet(mw);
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
    void reopeningFunctionListAfterClosingItsFileIsSafe();
    void destructivePromptsDefaultToKeepingEdits_data();
    void destructivePromptsDefaultToKeepingEdits();
    void settingsMenuHasNoDisabledPlaceholders();
    void documentMapHiddenAtStartupWhateverIsStored_data();
    void documentMapHiddenAtStartupWhateverIsStored();
    void documentMapSurvivesTabifyAndMinimise();
    void preferencesHasNoDocumentMapControl();
    void freshProfileHasSaveRewritesOff();
    void storedSaveRewriteChoicesAreHonoured_data();
    void storedSaveRewriteChoicesAreHonoured();
    void preferencesHasNoInertSaveRewriteControls();

private:
    bool m_freshTrim = true;
    bool m_freshFinalNewline = true;
};

// A fresh profile: no settings file, and Settings as the app first reads it.
void TestReviewBatch2::initTestCase()
{
    QFile::remove(settingsFile());
    Settings &s = Settings::instance();
    s.load();
    m_freshTrim = s.trimTrailingWhitespace();
    m_freshFinalNewline = s.insertFinalNewline();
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

// R2 (gate B1): hidden, the panel kept a raw pointer to the editor it last
// listed. Closing that file and showing the panel again used the freed editor.
void TestReviewBatch2::reopeningFunctionListAfterClosingItsFileIsSafe()
{
    regression::TempDir tmp;
    const QString b = tmp.filePath(QStringLiteral("b.cpp"));
    const QString a = tmp.filePath(QStringLiteral("a.cpp"));
    QVERIFY(regression::writeBytes(b, "void beta()\n{\n}\n"));
    QVERIFY(regression::writeBytes(a, "int alpha(int x)\n{\n    return x;\n}\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(mw.openFile(b));
    QVERIFY(mw.openFile(a));
    QAction *item = findItem(topMenu(mw, QStringLiteral("View")), QStringLiteral("Function List"));
    QAction *close = findItem(topMenu(mw, QStringLiteral("File")), QStringLiteral("Close"));
    QVERIFY(item);
    QVERIFY(close);
    item->trigger();
    item->trigger();
    QVERIFY(!item->isChecked());
    close->trigger();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // as before a user's next click
    item->trigger();
    auto *tree = dock(mw, QStringLiteral("Function List"))->findChild<QTreeView *>();
    QVERIFY(tree);
    QTRY_COMPARE_WITH_TIMEOUT(tree->model()->rowCount(), 1, 500);
    QCOMPARE(tree->model()->index(0, 0).data().toString(), QStringLiteral("beta"));
}

void TestReviewBatch2::destructivePromptsDefaultToKeepingEdits_data()
{
    QTest::addColumn<QString>("which");
    QTest::addColumn<int>("key");
    QTest::addColumn<int>("expectedDefault");
    const int no = QMessageBox::No;
    const int cancel = QMessageBox::Cancel;
    QTest::newRow("reload, Return") << QStringLiteral("reload") << int(Qt::Key_Return) << no;
    QTest::newRow("reload, Escape") << QStringLiteral("reload") << int(Qt::Key_Escape) << no;
    QTest::newRow("reopen, Return") << QStringLiteral("reopen") << int(Qt::Key_Return) << cancel;
    QTest::newRow("reopen, Escape") << QStringLiteral("reopen") << int(Qt::Key_Escape) << cancel;
    QTest::newRow("charset, Return") << QStringLiteral("charset") << int(Qt::Key_Return) << cancel;
    QTest::newRow("charset, Escape") << QStringLiteral("charset") << int(Qt::Key_Escape) << cancel;
}

// R3: File > Reload from Disk, Encoding > Reopen with Encoding and Encoding >
// Character Sets on a modified file ask first. The safe answer is the
// default, so Return or Escape keeps the unsaved edits.
void TestReviewBatch2::destructivePromptsDefaultToKeepingEdits()
{
    QFETCH(QString, which);
    QFETCH(int, key);
    QFETCH(int, expectedDefault);
    regression::TempDir tmp;
    const QString path = tmp.filePath(QStringLiteral("edit.txt"));
    QVERIFY(regression::writeBytes(path, "saved\n"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    editor->setFocus();
    moveTo(editor, editor->textLength());
    typeText(editor, QStringLiteral("unsaved"));
    QVERIFY(editor->document()->isModified());
    QAction *action = promptAction(mw, which);
    QVERIFY(action);

    PromptKeyPresser presser(key);
    action->trigger();
    QVERIFY(presser.seen());
    QCOMPARE(int(presser.defaultButton()), expectedDefault);
    QVERIFY(presser.closedByKey());
    QVERIFY(editor->document()->isModified());
    QVERIFY(editor->toPlainText().contains(QStringLiteral("unsaved")));
}

// R4: no Settings item is shown permanently disabled. Style Configurator and
// Shortcut Mapper are hidden for 1.1.0 until they exist.
void TestReviewBatch2::settingsMenuHasNoDisabledPlaceholders()
{
    MainWindow mw;
    QMenu *menu = topMenu(mw, QStringLiteral("Settings"));
    QVERIFY(menu);
    for (QAction *a : menu->actions()) {
        if (a->isSeparator() || !a->isVisible()) continue;
        QVERIFY2(a->isEnabled(), qPrintable(plain(a)));
    }
    for (const QString &label : {QStringLiteral("Style Configurator..."), QStringLiteral("Shortcut Mapper...")}) {
        QAction *a = findItem(menu, label);
        QVERIFY2(!a || !a->isVisible(), qPrintable(label));
    }
}

// R9 (rework): startup stays as in 1.0.2. The map is hidden whatever
// "minimap" holds, and View > Document Map shows it for the session.
void TestReviewBatch2::documentMapHiddenAtStartupWhateverIsStored_data()
{
    QTest::addColumn<bool>("stored");
    QTest::newRow("minimap true") << true;
    QTest::newRow("minimap false") << false;
}

void TestReviewBatch2::documentMapHiddenAtStartupWhateverIsStored()
{
    QFETCH(bool, stored);
    Settings::instance().setShowMinimap(stored);
    MainWindow mw;
    QVERIFY(showActive(mw));
    QDockWidget *d = dock(mw, QStringLiteral("Document Map"));
    QVERIFY(d);
    QVERIFY(!d->isVisible());
    QAction *item = findItem(topMenu(mw, QStringLiteral("View")), QStringLiteral("Document Map"));
    QVERIFY(item);
    QVERIFY(!item->isChecked());
}

// R9 (gate B2/M1): tabbing the map behind Function List, or minimising the
// window, hides it from view but is not the user closing it. The map stays
// open and View > Document Map stays checked.
void TestReviewBatch2::documentMapSurvivesTabifyAndMinimise()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    QDockWidget *map = dock(mw, QStringLiteral("Document Map"));
    QDockWidget *functions = dock(mw, QStringLiteral("Function List"));
    QAction *item = findItem(topMenu(mw, QStringLiteral("View")), QStringLiteral("Document Map"));
    QVERIFY(map && functions && item);
    item->trigger();
    functions->show();
    QVERIFY(map->isVisible());

    mw.tabifyDockWidget(map, functions);
    functions->raise();
    QTest::qWait(50);
    QVERIFY(!map->isHidden());
    QVERIFY(item->isChecked());

    mw.showMinimized();
    QTest::qWait(50);
    mw.showNormal();
    QTest::qWait(50);
    QVERIFY(!map->isHidden());
    QVERIFY(item->isChecked());
}

// R9 (rework): "Show minimap" never decided the map at startup, so Preferences
// shows no Document Map control (same rule as R4: no dead controls).
void TestReviewBatch2::preferencesHasNoDocumentMapControl()
{
    PreferencesDialog prefs;
    for (QCheckBox *c : prefs.findChildren<QCheckBox *>()) {
        const QString text = c->text().remove(QLatin1Char('&'));
        if (text.contains(QStringLiteral("minimap"), Qt::CaseInsensitive)
            || text.contains(QStringLiteral("document map"), Qt::CaseInsensitive)) {
            QVERIFY2(c->isHidden(), qPrintable(text));
        }
    }
}

// R10: a fresh profile does not trim trailing whitespace or add a final
// newline on save (Notepad++ defaults); Restore Defaults agrees.
void TestReviewBatch2::freshProfileHasSaveRewritesOff()
{
    QVERIFY(!m_freshTrim);
    QVERIFY(!m_freshFinalNewline);
    Settings::instance().reset();
    QVERIFY(!Settings::instance().trimTrailingWhitespace());
    QVERIFY(!Settings::instance().insertFinalNewline());
}

void TestReviewBatch2::storedSaveRewriteChoicesAreHonoured_data()
{
    QTest::addColumn<bool>("stored");
    QTest::newRow("stored on") << true;
    QTest::newRow("stored off") << false;
}

// R10: a value the user stored is kept, whatever the new default.
void TestReviewBatch2::storedSaveRewriteChoicesAreHonoured()
{
    QFETCH(bool, stored);
    QJsonObject files;
    files[QStringLiteral("trimTrailingWhitespace")] = stored;
    files[QStringLiteral("insertFinalNewline")] = stored;
    QJsonObject root;
    root[QStringLiteral("files")] = files;
    QVERIFY(writeSettings(root));
    Settings &s = Settings::instance();
    s.setTrimTrailingWhitespace(!stored);
    s.setInsertFinalNewline(!stored);
    s.load();
    QCOMPARE(s.trimTrailingWhitespace(), stored);
    QCOMPARE(s.insertFinalNewline(), stored);
}

// R10 (gate m2): no save path reads these two preferences, so Preferences
// does not offer them (same rule as R4: no dead controls).
void TestReviewBatch2::preferencesHasNoInertSaveRewriteControls()
{
    PreferencesDialog prefs;
    for (QCheckBox *c : prefs.findChildren<QCheckBox *>()) {
        const QString text = c->text().remove(QLatin1Char('&'));
        if (text == QStringLiteral("Trim trailing whitespace on save")
            || text == QStringLiteral("Insert final newline on save")) {
            QVERIFY2(c->isHidden(), qPrintable(text));
        }
    }
}

PRIMEEDIT_REGRESSION_MAIN(TestReviewBatch2)

#include "test_review_batch2.moc"
