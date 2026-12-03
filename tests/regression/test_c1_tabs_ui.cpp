// C1: tab and interface bugs (QA on 1.1.1). Every case drives a real
// MainWindow.
// 1. An untitled tab lost its number once edited ("Untitled 2" became
//    "Untitled *", then "Untitled" after undo), in the tab, the close prompt,
//    the Window menu, the title bar and the cached draft.
// 2. Cancel did not stop Close Tabs to the Left/Right/Others or the tab
//    menu's bulk closes: the same file was asked about again, or the next one.
// 3. The Markdown preview and outline followed only pane 1: after a tab change
//    inside pane 2, Ctrl+Shift+M set the mode but nothing was shown.
// 4. Opening a file left the empty "Untitled 1" tab open. Notepad++ replaces
//    an untouched new tab; never one with text, undo history or a draft.
// 5. The Column Editor ignored virtual space: a rectangle at column 4 across
//    the 2-character line "ab" gave "abX", not "ab  X" (Notepad++ pads).
#include "support.h"

#include "core/document.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/markdownmode.h"
#include "ui/tabwidget.h"

#include <QAbstractButton>
#include <QAction>
#include <QContextMenuEvent>
#include <QDir>
#include <QDockWidget>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSet>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>

namespace {

// Answers every QMessageBox opened while it is alive with one button and
// keeps each prompt's text, so a test can count prompts and read them.
class PromptAnswerer
{
public:
    explicit PromptAnswerer(QMessageBox::StandardButton answer)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this, answer]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || !box->button(answer))
                return;
            m_texts.append(box->text());
            box->button(answer)->click();
        });
        m_timer.start(20);
    }
    int answered() const { return int(m_texts.size()); }
    QStringList texts() const { return m_texts; }

private:
    QTimer m_timer;
    QStringList m_texts;
};

bool showActive(MainWindow &mw)
{
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget())
            return tw;
    }
    return nullptr;
}

bool moveCurrentToOtherView(MainWindow &mw)
{
    return QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection);
}

QString tabTextOf(TabWidget *tw, Editor *editor)
{
    return tw->tabText(tw->indexOf(editor));
}

QStringList windowMenuTitles(MainWindow &mw)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (top->text().remove(QLatin1Char('&')) != QLatin1String("Window") || !top->menu())
            continue;
        emit top->menu()->aboutToShow();
        QStringList titles;
        for (QAction *a : top->menu()->actions())
            titles << a->text();
        return titles;
    }
    return {};
}

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + "/sessions/unsaved";
}

void resetCache()
{
    for (const QString &suffix : {"", ".new", ".old", "_tmp", ".corrupt"})
        QDir(cacheDir() + suffix).removeRecursively();
    QDir().mkpath(cacheDir());
}

bool writeUntitledDraft(const QString &name, const QString &text, const QString &title)
{
    QJsonObject obj;
    obj["text"] = text;
    obj["originalFilePath"] = QString();
    obj["encoding"] = "UTF-8";
    obj["title"] = title;
    return regression::writeBytes(cacheDir() + "/" + name, QJsonDocument(obj).toJson());
}

// Picks one item from the next popup menu, as a user choosing it would.
class PopupChooser
{
public:
    explicit PopupChooser(const QString &item) : m_item(item)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { poll(); });
        m_timer.start(20);
    }
    bool chose() const { return m_chose; }

private:
    void poll()
    {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu)
            return;
        m_timer.stop();
        for (QAction *a : menu->actions()) {
            if (a->text().remove(QLatin1Char('&')) == m_item && a->isEnabled()) {
                m_chose = true;
                menu->setActiveAction(a);
                QTest::keyClick(menu, Qt::Key_Return);
                return;
            }
        }
        QTest::keyClick(menu, Qt::Key_Escape);
    }

    QString m_item;
    QTimer m_timer;
    bool m_chose = false;
};

// A right-click on tab index of tw, choosing item from the tab menu.
bool chooseFromTabMenu(TabWidget *tw, int index, const QString &item)
{
    QTabBar *bar = tw->tabBar();
    const QPoint pos = bar->tabRect(index).center();
    PopupChooser chooser(item);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, bar->mapToGlobal(pos));
    QApplication::sendEvent(bar, &event);
    return chooser.chose();
}

// Opens name in dir with some text; modified adds one typed character.
Editor *openFixture(MainWindow &mw, const regression::TempDir &dir, const QString &name,
                    bool modified)
{
    const QString path = dir.filePath(name);
    if (!regression::writeBytes(path, "text\n"))
        return nullptr;
    Editor *editor = mw.openFile(path);
    if (editor && modified)
        typeText(editor, QStringLiteral("x"));
    return editor;
}

bool isOpen(MainWindow &mw, Editor *editor)
{
    return mw.allEditors().contains(editor);
}

// View > Markdown Preview (Ctrl+Shift+M); the dock's own toggle action has
// the same text and no shortcut.
QAction *markdownToggle(MainWindow &mw)
{
    const QKeySequence keys(Qt::CTRL | Qt::SHIFT | Qt::Key_M);
    for (QAction *a : mw.findChildren<QAction *>()) {
        if (a->text().remove(QLatin1Char('&')) == QLatin1String("Markdown Preview")
            && a->shortcut() == keys)
            return a;
    }
    return nullptr;
}

// The side-by-side preview's text, or a null string while its dock is hidden.
QString sidePreviewText(MainWindow &mw)
{
    auto *dock = mw.findChild<QDockWidget *>(QStringLiteral("markdownPreviewDock"));
    if (!dock || !dock->isVisible())
        return QString();
    auto *preview = qobject_cast<QTextBrowser *>(dock->widget());
    return preview ? preview->toPlainText() : QString();
}

QString outlineFirstHeading(MainWindow &mw)
{
    auto *dock = mw.findChild<QDockWidget *>(QStringLiteral("markdownOutlineDock"));
    auto *tree = dock ? qobject_cast<QTreeWidget *>(dock->widget()) : nullptr;
    if (!dock || !dock->isVisible() || !tree || tree->topLevelItemCount() == 0)
        return QString();
    return tree->topLevelItem(0)->text(0);
}

Editor *openMarkdown(MainWindow &mw, const regression::TempDir &dir, const QString &name,
                     const QByteArray &heading)
{
    const QString path = dir.filePath(name);
    if (!regression::writeBytes(path, "# " + heading + "\n\nbody\n"))
        return nullptr;
    return mw.openFile(path);
}

Editor *editorWithText(const MainWindow &mw, const QString &text)
{
    for (Editor *editor : mw.allEditors()) {
        if (editor->toPlainText() == text)
            return editor;
    }
    return nullptr;
}

} // namespace

class TestC1TabsUi : public QObject
{
    Q_OBJECT

private slots:
    void init() { resetCache(); }
    void cleanupTestCase() { resetCache(); }

    // Bug 1
    void untitledNumberSurvivesEditAndUndo();
    void editedUntitledTabsKeepDistinctNamesEverywhere();
    void untitledNameSurvivesMoveToOtherView();
    void restoredUntitledDraftsKeepUniqueNumbers();

    // Bug 2
    void closeTabsToLeftStopsAtCancel();
    void closeTabsToLeftDiscardContinues();
    void closeOtherTabsStopsAtCancel();
    void closeTabsToRightStopsAtCancel();
    void tabMenuCloseToLeftStopsAtCancel();
    void tabMenuCloseAllStopsAtCancel();
    void pane2TabMenuCloseOthersStopsAtCancel();

    // Bug 3
    void markdownPreviewFollowsPane2TabChange();
    void markdownPanelsFollowFocusBetweenPanes();

    // Bug 4
    void openingFileReplacesPristineUntitled();
    void openingFileKeepsUntitledWithText();
    void openingFileKeepsUntitledWithUndoHistory();
    void openingFileKeepsUntitledAmongOtherTabs();
    void restoredDraftTakesPristineTabAndIsKept();

    // Bug 5
    void columnTextPadsShortLines();
    void columnNumbersPadShortLines();
    void columnTextPadsAfterTab();
};

// Bug 1: New gave "Untitled 2"; one typed character made it "Untitled *" and
// undo made it "Untitled". The title bar followed the same wrong name.
void TestC1TabsUi::untitledNumberSurvivesEditAndUndo()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    TabWidget *tabs = mw.tabWidget();
    QCOMPARE(tabTextOf(tabs, editor), QStringLiteral("Untitled 2"));

    typeText(editor, QStringLiteral("x"));
    QCOMPARE(tabTextOf(tabs, editor), QStringLiteral("Untitled 2 *"));
    QVERIFY2(mw.windowTitle().startsWith(QStringLiteral("Untitled 2 *")), qPrintable(mw.windowTitle()));
    QCOMPARE(editor->document()->displayName(), QStringLiteral("Untitled 2"));

    undo(editor);
    QCOMPARE(tabTextOf(tabs, editor), QStringLiteral("Untitled 2"));
    QVERIFY2(mw.windowTitle().startsWith(QStringLiteral("Untitled 2 -")), qPrintable(mw.windowTitle()));
}

// Bug 1: two edited new documents both read "Untitled *", the close prompt
// asked about "Untitled" and the Window menu listed "Untitled 1 | Untitled |
// Untitled 3".
void TestC1TabsUi::editedUntitledTabsKeepDistinctNamesEverywhere()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *second = mw.currentEditor();
    typeText(second, QStringLiteral("a"));
    mw.newFile();
    Editor *third = mw.currentEditor();
    typeText(third, QStringLiteral("b"));
    undo(third);  // back to its save point: no "*", but still "Untitled 3"

    TabWidget *tabs = mw.tabWidget();
    QCOMPARE(tabTextOf(tabs, second), QStringLiteral("Untitled 2 *"));
    QCOMPARE(tabTextOf(tabs, third), QStringLiteral("Untitled 3"));
    QCOMPARE(windowMenuTitles(mw),
             (QStringList{"Untitled 1", "Untitled 2 *", "Untitled 3"}));

    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(!mw.closeFile(tabs->indexOf(second)));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY2(cancel.texts().first().contains(QStringLiteral("'Untitled 2'")),
             qPrintable(cancel.texts().first()));
}

// Bug 1: the name is the document's, so it stays when the tab moves to the
// other view and is edited and undone there.
void TestC1TabsUi::untitledNameSurvivesMoveToOtherView()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(moveCurrentToOtherView(mw));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    QCOMPARE(tabTextOf(pane2, editor), QStringLiteral("Untitled 2"));
    typeText(editor, QStringLiteral("x"));
    QCOMPARE(tabTextOf(pane2, editor), QStringLiteral("Untitled 2 *"));
    undo(editor);
    QCOMPARE(tabTextOf(pane2, editor), QStringLiteral("Untitled 2"));
}

// Bug 1: restored untitled drafts came back as fresh "Untitled N" tabs, which
// then lost their numbers like any other. A draft keeps the number it was
// cached with unless that name is taken; the names stay unique.
void TestC1TabsUi::restoredUntitledDraftsKeepUniqueNumbers()
{
    QVERIFY(writeUntitledDraft("a.json", "first draft", "Untitled 7"));
    QVERIFY(writeUntitledDraft("b.json", "second draft", "Untitled 7"));
    MainWindow mw;
    Session::instance().restoreDrafts(&mw);
    Editor *first = editorWithText(mw, "first draft");
    Editor *second = editorWithText(mw, "second draft");
    QVERIFY(first && second);
    const QString firstName = first->document()->displayName();
    const QString secondName = second->document()->displayName();
    QCOMPARE(firstName, QStringLiteral("Untitled 7"));
    QVERIFY2(secondName.startsWith(QStringLiteral("Untitled ")) && secondName != firstName,
             qPrintable(secondName));
    QCOMPARE(tabTextOf(mw.tabWidget(), first), QStringLiteral("Untitled 7 *"));

    // The draft is cached again under its own name, not the tab's "*" text.
    QVERIFY(Session::instance().saveUnsavedDocuments(&mw));
    QSet<QString> titles;
    QDir dir(cacheDir());
    for (const QString &name : dir.entryList({"*.json"}, QDir::Files))
        titles.insert(QJsonDocument::fromJson(regression::readBytes(dir.filePath(name)))
                          .object()["title"].toString());
    QVERIFY2(titles.contains(QStringLiteral("Untitled 7")), qPrintable(QStringList(titles.values()).join(", ")));
}

// Bug 2: l1 and l2 modified, r current. Cancel on l1 asked about l1 a second
// time (closeFile(0) in a loop) and left l2 open only by accident.
void TestC1TabsUi::closeTabsToLeftStopsAtCancel()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *l1 = openFixture(mw, dir, "l1.txt", true);
    Editor *l2 = openFixture(mw, dir, "l2.txt", true);
    Editor *r = openFixture(mw, dir, "r.txt", false);
    QVERIFY(l1 && l2 && r);
    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeTabsToLeft", Qt::DirectConnection));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY2(cancel.texts().first().contains("l1.txt"), qPrintable(cancel.texts().first()));
    QVERIFY(isOpen(mw, l1));
    QVERIFY(isOpen(mw, l2));
    QVERIFY(isOpen(mw, r));
}

// Bug 2: "No" (discard) is not a cancel: every tab to the left closes.
void TestC1TabsUi::closeTabsToLeftDiscardContinues()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *l1 = openFixture(mw, dir, "l1.txt", true);
    Editor *l2 = openFixture(mw, dir, "l2.txt", true);
    Editor *r = openFixture(mw, dir, "r.txt", false);
    QVERIFY(l1 && l2 && r);
    PromptAnswerer discard(QMessageBox::Discard);
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeTabsToLeft", Qt::DirectConnection));
    QCOMPARE(discard.answered(), 2);
    QCOMPARE(mw.tabWidget()->count(), 1);
    QVERIFY(isOpen(mw, r));
}

// Bug 2: Close Others went on to the tabs left of the current one after a
// Cancel on a tab to its right.
void TestC1TabsUi::closeOtherTabsStopsAtCancel()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *left = openFixture(mw, dir, "left.txt", true);
    Editor *right = openFixture(mw, dir, "right.txt", true);
    Editor *middle = openFixture(mw, dir, "middle.txt", false);
    QVERIFY(left && middle && right);
    mw.tabWidget()->tabBar()->moveTab(mw.tabWidget()->indexOf(middle), mw.tabWidget()->indexOf(right));
    mw.tabWidget()->setCurrentWidget(middle);
    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeOtherTabs", Qt::DirectConnection));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY(isOpen(mw, left));
    QVERIFY(isOpen(mw, right));
    QVERIFY(isOpen(mw, middle));
}

void TestC1TabsUi::closeTabsToRightStopsAtCancel()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *first = openFixture(mw, dir, "first.txt", false);
    Editor *a = openFixture(mw, dir, "a.txt", true);
    Editor *b = openFixture(mw, dir, "b.txt", true);
    QVERIFY(first && a && b);
    mw.tabWidget()->setCurrentWidget(first);
    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeTabsToRight", Qt::DirectConnection));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY(isOpen(mw, a));
    QVERIFY(isOpen(mw, b));
}

// Bug 2: the tab menu's bulk closes sent one close request per tab, so a
// Cancel only skipped that tab.
void TestC1TabsUi::tabMenuCloseToLeftStopsAtCancel()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *l1 = openFixture(mw, dir, "l1.txt", true);
    Editor *l2 = openFixture(mw, dir, "l2.txt", true);
    Editor *r = openFixture(mw, dir, "r.txt", false);
    QVERIFY(l1 && l2 && r);
    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(chooseFromTabMenu(mw.tabWidget(), mw.tabWidget()->indexOf(r), "Close to the Left"));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY(isOpen(mw, l1));
    QVERIFY(isOpen(mw, l2));
}

void TestC1TabsUi::tabMenuCloseAllStopsAtCancel()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *a = openFixture(mw, dir, "a.txt", true);
    Editor *b = openFixture(mw, dir, "b.txt", true);
    QVERIFY(a && b);
    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(chooseFromTabMenu(mw.tabWidget(), 0, "Close All"));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY(isOpen(mw, a));
    QVERIFY(isOpen(mw, b));
}

void TestC1TabsUi::pane2TabMenuCloseOthersStopsAtCancel()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openFixture(mw, dir, "stays.txt", false));  // pane 1 keeps a tab
    Editor *a = openFixture(mw, dir, "a.txt", true);
    Editor *b = openFixture(mw, dir, "b.txt", false);
    Editor *c = openFixture(mw, dir, "c.txt", true);
    QVERIFY(a && b && c);
    for (Editor *e : {a, b, c}) {
        mw.tabWidget()->setCurrentWidget(e);
        e->setFocus();
        QVERIFY(moveCurrentToOtherView(mw));
    }
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    QCOMPARE(pane2->count(), 3);
    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(chooseFromTabMenu(pane2, pane2->indexOf(b), "Close Others"));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY(isOpen(mw, a));
    QVERIFY(isOpen(mw, c));
}

namespace {

// Pane 2 holds gamma.md and beta.md (current), pane 1 alpha.md. Returns false
// if the layout could not be built.
bool markdownSplit(MainWindow &mw, const regression::TempDir &dir, Editor **alpha,
                   Editor **beta, Editor **gamma)
{
    *alpha = openMarkdown(mw, dir, "alpha.md", "Alpha");
    *gamma = openMarkdown(mw, dir, "gamma.md", "Gamma");
    if (!*alpha || !*gamma || !moveCurrentToOtherView(mw))
        return false;
    (*alpha)->setFocus();
    *beta = openMarkdown(mw, dir, "beta.md", "Beta");
    if (!*beta || !moveCurrentToOtherView(mw))
        return false;
    TabWidget *pane2 = secondPane(mw);
    return pane2 && pane2->count() == 2 && pane2->currentWidget() == *beta;
}

} // namespace

// Bug 3: onTab2Changed never told the Markdown controller, so after a tab
// change inside pane 2 the toggle set the mode on gamma while the controller
// still drove beta: no preview, and the outline showed beta's headings.
void TestC1TabsUi::markdownPreviewFollowsPane2TabChange()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *alpha = nullptr, *beta = nullptr, *gamma = nullptr;
    QVERIFY(markdownSplit(mw, dir, &alpha, &beta, &gamma));
    mw.findChild<MarkdownModeController *>()->outlineAction()->setChecked(true);  // off by default
    QVERIFY(MarkdownModeController::isMarkdown(gamma));
    secondPane(mw)->setCurrentWidget(gamma);
    QTRY_VERIFY(gamma->hasFocus());
    QTRY_COMPARE(outlineFirstHeading(mw), QStringLiteral("Gamma"));

    QAction *toggle = markdownToggle(mw);
    QVERIFY(toggle);
    toggle->trigger();
    QCOMPARE(MarkdownModeController::modeOf(gamma), MarkdownModeController::Mode::SideBySide);
    QTRY_VERIFY2(sidePreviewText(mw).contains(QStringLiteral("Gamma")), qPrintable(sidePreviewText(mw)));
}

// Bug 3: the preview and outline follow the focused editor in either view,
// also when focus moves to the other pane without a tab change.
void TestC1TabsUi::markdownPanelsFollowFocusBetweenPanes()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *alpha = nullptr, *beta = nullptr, *gamma = nullptr;
    QVERIFY(markdownSplit(mw, dir, &alpha, &beta, &gamma));
    mw.findChild<MarkdownModeController *>()->outlineAction()->setChecked(true);  // off by default
    QAction *toggle = markdownToggle(mw);
    QVERIFY(toggle);
    toggle->trigger();  // beta, focused in pane 2: side by side
    QTRY_VERIFY(sidePreviewText(mw).contains(QStringLiteral("Beta")));

    alpha->setFocus();  // pane 1, source mode
    QTRY_VERIFY(alpha->hasFocus());
    QTRY_VERIFY2(sidePreviewText(mw).isNull(), qPrintable(sidePreviewText(mw)));
    QTRY_COMPARE(outlineFirstHeading(mw), QStringLiteral("Alpha"));

    beta->setFocus();
    QTRY_VERIFY(beta->hasFocus());
    QTRY_VERIFY2(sidePreviewText(mw).contains(QStringLiteral("Beta")), qPrintable(sidePreviewText(mw)));
    QTRY_COMPARE(outlineFirstHeading(mw), QStringLiteral("Beta"));
}

// Bug 4: the launch's empty "Untitled 1" stayed beside the file opened from
// the command line, a forwarded launch or File > Open.
void TestC1TabsUi::openingFileReplacesPristineUntitled()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QCOMPARE(mw.tabWidget()->count(), 1);
    Editor *file = openFixture(mw, dir, "a.txt", false);
    QVERIFY(file);
    QCOMPARE(mw.tabWidget()->count(), 1);
    QCOMPARE(mw.tabWidget()->tabText(0), QStringLiteral("a.txt"));
    QCOMPARE(mw.currentEditor(), file);
}

void TestC1TabsUi::openingFileKeepsUntitledWithText()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *untitled = mw.currentEditor();
    typeText(untitled, QStringLiteral("keep me"));
    QVERIFY(openFixture(mw, dir, "a.txt", false));
    QCOMPARE(mw.tabWidget()->count(), 2);
    QVERIFY(isOpen(mw, untitled));
}

// Empty and unmodified again after undo, but redo would bring text back.
void TestC1TabsUi::openingFileKeepsUntitledWithUndoHistory()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *untitled = mw.currentEditor();
    typeText(untitled, QStringLiteral("x"));
    undo(untitled);
    QVERIFY(untitled->isEmpty() && !untitled->document()->isModified());
    QVERIFY(openFixture(mw, dir, "a.txt", false));
    QCOMPARE(mw.tabWidget()->count(), 2);
    QVERIFY(isOpen(mw, untitled));
}

// Only a window whose one tab is the untouched new document is replaced; an
// empty tab among others was made on purpose and stays.
void TestC1TabsUi::openingFileKeepsUntitledAmongOtherTabs()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    QVERIFY(openFixture(mw, dir, "a.txt", false));
    QCOMPARE(mw.tabWidget()->count(), 3);
}

// A restored untitled draft takes the launch's empty tab, and opening a file
// afterwards never replaces the draft.
void TestC1TabsUi::restoredDraftTakesPristineTabAndIsKept()
{
    QVERIFY(writeUntitledDraft("a.json", "draft text", "Untitled 4"));
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Session::instance().restoreDrafts(&mw);
    Editor *draft = editorWithText(mw, "draft text");
    QVERIFY(draft);
    QCOMPARE(mw.tabWidget()->count(), 1);
    QCOMPARE(draft->document()->displayName(), QStringLiteral("Untitled 4"));
    QVERIFY(openFixture(mw, dir, "a.txt", false));
    QCOMPARE(mw.tabWidget()->count(), 2);
    QVERIFY(isOpen(mw, draft));
}

namespace {

// An empty rectangle at column `column` of line 0, down `rows` lines, made
// with Alt+Shift+Down as a user would.
Editor *columnFixture(MainWindow &mw, const QString &text, int column, int rows)
{
    Editor *editor = mw.currentEditor();
    if (!editor)
        return nullptr;
    editor->setTabWidth(4);
    setEditorText(editor, text);
    moveTo(editor, 0);
    for (int i = 0; i < column; ++i)  // keys, so Scintilla remembers the column
        keyChord(editor, Qt::Key_Right);
    for (int i = 0; i < rows; ++i)
        keyChord(editor, Qt::Key_Down, Qt::AltModifier | Qt::ShiftModifier);
    return editor->isColumnSelectionActive() ? editor : nullptr;
}

} // namespace

// Bug 5: the insertion went in at the end of the short line, not at the
// rectangle's column.
void TestC1TabsUi::columnTextPadsShortLines()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = columnFixture(mw, "abcdef\nab\nabcdef", 4, 2);
    QVERIFY(editor);
    editor->insertTextAtColumn(QStringLiteral("X"));
    QCOMPARE(editor->toPlainText(), QStringLiteral("abcdXef\nab  X\nabcdXef"));
    undo(editor);  // padding and insertion are one undo step
    QCOMPARE(editor->toPlainText(), QStringLiteral("abcdef\nab\nabcdef"));
}

void TestC1TabsUi::columnNumbersPadShortLines()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = columnFixture(mw, "abcdef\n\nabcdef", 3, 2);
    QVERIFY(editor);
    editor->insertNumbersAtColumn(1, 1, false);
    QCOMPARE(editor->toPlainText(), QStringLiteral("abc1def\n   2\nabc3def"));
}

// "\tb" ends at visual column 5 with tab width 4: column 7 needs two spaces.
void TestC1TabsUi::columnTextPadsAfterTab()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = columnFixture(mw, "abcdefgh\n\tb\nabcdefgh", 7, 2);
    QVERIFY(editor);
    editor->insertTextAtColumn(QStringLiteral("X"));
    QCOMPARE(editor->toPlainText(), QStringLiteral("abcdefgXh\n\tb  X\nabcdefgXh"));
}

PRIMEEDIT_REGRESSION_MAIN(TestC1TabsUi)
#include "test_c1_tabs_ui.moc"
