// W2 suite (test_w2_npp_commands.h): C1-C5 and C7, and main(). C6 is in
// test_w2_references.cpp.
#include "test_w2_npp_commands.h"

#include "core/document.h"
#include "core/lspmanager.h"
#include "core/session.h"
#include "utils/settings.h"

#include <QAbstractButton>
#include <QContextMenuEvent>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QShortcut>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>

#include <Scintilla.h>

using namespace w2;

namespace {

// Answers every modal QMessageBox with one button and keeps each text.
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
    QStringList texts() const { return m_texts; }

private:
    QTimer m_timer;
    QStringList m_texts;
};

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

bool chooseFromTabMenu(TabWidget *tw, int index, const QString &item)
{
    QTabBar *bar = tw->tabBar();
    const QPoint pos = bar->tabRect(index).center();
    PopupChooser chooser(item);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, bar->mapToGlobal(pos));
    QApplication::sendEvent(bar, &event);
    return chooser.chose();
}

bool moveCurrentToOtherView(MainWindow &mw)
{
    return QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection);
}

int wrapFlags(Editor *e)
{
    return int(e->send(SCI_GETWRAPVISUALFLAGS));
}

int xOffset(Editor *e)
{
    return int(e->send(SCI_GETXOFFSET));
}

// count lines, each long enough to scroll sideways.
QByteArray longLines(int count)
{
    QByteArray bytes;
    for (int i = 0; i < count; ++i)
        bytes += "line " + QByteArray::number(i) + ' ' + QByteArray(300, 'x') + '\n';
    return bytes;
}

// a.txt in pane 1 and b.txt in pane 2, both scrollable both ways.
bool splitScrollable(MainWindow &mw, const regression::TempDir &dir, Editor **a, Editor **b)
{
    *a = openWith(mw, dir, QStringLiteral("a.txt"), longLines(400));
    *b = openWith(mw, dir, QStringLiteral("b.txt"), longLines(400));
    if (!*a || !*b || !moveCurrentToOtherView(mw) || !mw.isSplit())
        return false;
    for (Editor *e : {*a, *b})
        e->setWordWrapEnabled(false);
    QTest::qWait(50);
    return true;
}

const QString kNested = QStringLiteral("void f() {\n    if (x) {\n        a();\n    }\n    b();\n}\n");

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/sessions/unsaved";
}

// What closing to the left of r.txt left behind: the prompts, which tabs are
// open, the modified tab's text and the drafts cached afterwards.
struct CloseOutcome {
    QStringList prompts;
    bool leftOpen = false;
    bool rightOpen = false;
    QString leftText;
    QStringList drafts;
};

void clearDraftCache()
{
    QDir(cacheDir()).removeRecursively();
    QDir().mkpath(cacheDir());
}

// The drafts the window caches now. The cache is emptied afterwards, so the
// next window does not reopen a file with this draft in it.
QStringList cachedDraftTexts(MainWindow &mw)
{
    clearDraftCache();
    Session::instance().saveUnsavedDocuments(&mw);
    QStringList texts;
    QDir dir(cacheDir());
    for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files))
        texts << QJsonDocument::fromJson(regression::readBytes(dir.filePath(name))).object()["text"].toString();
    clearDraftCache();
    return texts;
}

// l1.txt (modified) and r.txt (current), in a folder of their own (an open
// Document outlives its window); Close to the Left of r, from the File submenu
// or from r's tab menu, answering every prompt with answer.
CloseOutcome closeToLeft(bool fromFileMenu, QMessageBox::StandardButton answer)
{
    CloseOutcome out;
    regression::TempDir dir;
    clearDraftCache();
    MainWindow mw;
    if (!showActive(mw))
        return out;
    Editor *left = openWith(mw, dir, QStringLiteral("l1.txt"), "text\n");
    Editor *right = openWith(mw, dir, QStringLiteral("r.txt"), "text\n");
    if (!left || !right)
        return out;
    typeText(left, QStringLiteral("x"));
    mw.tabWidget()->setCurrentWidget(right);
    PromptAnswerer answerer(answer);
    if (fromFileMenu) {
        QAction *item = menuItem(topMenu(mw, QStringLiteral("File")), QStringLiteral("Close All to the Left"));
        if (!item)
            return out;
        item->trigger();
    } else if (!chooseFromTabMenu(mw.tabWidget(), mw.tabWidget()->indexOf(right), QStringLiteral("Close to the Left"))) {
        return out;
    }
    out.prompts = answerer.texts();
    out.leftOpen = mw.allEditors().contains(left);
    out.rightOpen = mw.allEditors().contains(right);
    out.leftText = out.leftOpen ? left->toPlainText() : QString();
    out.drafts = cachedDraftTexts(mw);
    return out;
}

} // namespace

void TestW2NppCommands::cleanup()
{
    Settings::instance().setDefaultEncoding(QStringLiteral("UTF-8"));
    LSPManager::instance().stopAllServers();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                  + QStringLiteral("/lsp-servers.json"));
}

// C1: Show Wrap Symbol said "not yet implemented" and had no menu entry. It is
// window state: every editor in both panes, and each one opened while it is on.
void TestW2NppCommands::wrapSymbolAppliesToEveryEditor()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *a = openWith(mw, dir, QStringLiteral("a.txt"), "a\n");
    Editor *b = openWith(mw, dir, QStringLiteral("b.txt"), "b\n");
    QVERIFY(a && b);
    QVERIFY(moveCurrentToOtherView(mw));
    QAction *wrap = viewItem(mw, QStringLiteral("Show Wrap Symbol"));
    QVERIFY2(wrap, "View > Show Wrap Symbol is missing");
    QVERIFY(wrap->isCheckable());
    wrap->trigger();
    QVERIFY(wrap->isChecked());
    QCOMPARE(wrapFlags(a), int(SC_WRAPVISUALFLAG_END));
    QCOMPARE(wrapFlags(b), int(SC_WRAPVISUALFLAG_END));
    Editor *c = openWith(mw, dir, QStringLiteral("c.txt"), "c\n");
    QVERIFY(c);
    QCOMPARE(wrapFlags(c), int(SC_WRAPVISUALFLAG_END));
    wrap->trigger();
    QVERIFY(!wrap->isChecked());
    for (Editor *e : {a, b, c})
        QCOMPARE(wrapFlags(e), int(SC_WRAPVISUALFLAG_NONE));
}

// C2: scrolling one pane scrolls the other by the same number of lines, both
// ways, and the mirrored scroll does not echo back.
void TestW2NppCommands::syncVerticalScrollMirrorsByLines()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *a = nullptr;
    Editor *b = nullptr;
    QVERIFY(splitScrollable(mw, dir, &a, &b));
    QAction *sync = viewItem(mw, QStringLiteral("Synchronize Vertical Scrolling"));
    QVERIFY2(sync, "View > Synchronize Vertical Scrolling is missing");
    QVERIFY(sync->isEnabled());
    sync->trigger();
    QVERIFY(sync->isChecked());
    b->send(SCI_LINESCROLL, 0, 3);  // pane 2 starts 3 lines lower
    QCOMPARE(a->firstVisibleLine(), 3);
    a->send(SCI_LINESCROLL, 0, 10);
    QCOMPARE(a->firstVisibleLine(), 13);
    QCOMPARE(b->firstVisibleLine(), 13);
    b->send(SCI_LINESCROLL, 0, -4);
    QCOMPARE(b->firstVisibleLine(), 9);
    QCOMPARE(a->firstVisibleLine(), 9);
    QCOMPARE(xOffset(b), 0);  // vertical only
}

// C2: horizontally the delta is in pixels (Scintilla's own unit).
void TestW2NppCommands::syncHorizontalScrollMirrorsByPixels()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *a = nullptr;
    Editor *b = nullptr;
    QVERIFY(splitScrollable(mw, dir, &a, &b));
    QAction *sync = viewItem(mw, QStringLiteral("Synchronize Horizontal Scrolling"));
    QVERIFY2(sync, "View > Synchronize Horizontal Scrolling is missing");
    QVERIFY(sync->isEnabled());
    sync->trigger();
    const int startA = xOffset(a);
    const int startB = xOffset(b);
    a->send(SCI_LINESCROLL, 5, 0);
    const int moved = xOffset(a) - startA;
    QVERIFY(moved > 0);
    QCOMPARE(xOffset(b) - startB, moved);
    b->send(SCI_LINESCROLL, -2, 0);
    QCOMPARE(xOffset(a) - startA, xOffset(b) - startB);
    QVERIFY(xOffset(a) - startA < moved);
    QCOMPARE(b->firstVisibleLine(), 0);  // horizontal only
}

// C2: greyed with one pane; unsplitting turns both off.
void TestW2NppCommands::syncScrollNeedsASplit()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QAction *vertical = viewItem(mw, QStringLiteral("Synchronize Vertical Scrolling"));
    QAction *horizontal = viewItem(mw, QStringLiteral("Synchronize Horizontal Scrolling"));
    QVERIFY(vertical && horizontal);
    QVERIFY(vertical->isCheckable() && horizontal->isCheckable());
    QVERIFY(!vertical->isEnabled());
    QVERIFY(!horizontal->isEnabled());
    Editor *a = nullptr;
    Editor *b = nullptr;
    QVERIFY(splitScrollable(mw, dir, &a, &b));
    QVERIFY(vertical->isEnabled() && horizontal->isEnabled());
    vertical->trigger();
    horizontal->trigger();
    QVERIFY(vertical->isChecked() && horizontal->isChecked());
    QVERIFY(QMetaObject::invokeMethod(&mw, "closeSplit", Qt::DirectConnection));
    QVERIFY(!mw.isSplit());
    QVERIFY(!vertical->isChecked() && !horizontal->isChecked());
    QVERIFY(!vertical->isEnabled() && !horizontal->isEnabled());
}

// C3: the first Begin/End Select records the anchor, the second selects from
// it to the caret. An edit in between starts over.
void TestW2NppCommands::beginEndSelectSelectsFromAnchor()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("s.txt"), "0123456789abcdefghijklmnopqrstuvwxyz\n");
    QVERIFY(e);
    QAction *item = menuItem(topMenu(mw, QStringLiteral("Edit")), QStringLiteral("Begin/End Select"));
    QVERIFY2(item, "Edit > Begin/End Select is missing");
    moveTo(e, 5);
    item->trigger();
    QVERIFY(!e->hasSelection());
    moveTo(e, 20);
    item->trigger();
    QCOMPARE(e->selectedText(), QStringLiteral("56789abcdefghij"));
    QCOMPARE(e->cursorPosition(), 20);

    moveTo(e, 5);
    item->trigger();  // anchor at 5
    moveTo(e, 30);
    typeText(e, QStringLiteral("!"));  // the edit drops the anchor
    moveTo(e, 20);
    item->trigger();  // a new anchor at 20, nothing selected
    QVERIFY(!e->hasSelection());
    moveTo(e, 22);
    item->trigger();
    QCOMPARE(e->selectedText(), QStringLiteral("kl"));
}

// C3 (output gate, minor 2): the guide promises that a call in another tab
// starts over. The anchor set in a.txt is not used in b.txt, nor b.txt's back
// in a.txt.
void TestW2NppCommands::beginEndSelectInAnotherTabStartsOver()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *a = openWith(mw, dir, QStringLiteral("a.txt"), "0123456789abcdefghij\n");
    Editor *b = openWith(mw, dir, QStringLiteral("b.txt"), "ABCDEFGHIJKLMNOPQRST\n");
    QVERIFY(a && b);
    QAction *item = menuItem(topMenu(mw, QStringLiteral("Edit")), QStringLiteral("Begin/End Select"));
    QVERIFY(item);
    mw.tabWidget()->setCurrentWidget(a);
    moveTo(a, 2);
    item->trigger();  // anchor in a.txt
    mw.tabWidget()->setCurrentWidget(b);
    QCOMPARE(mw.currentEditor(), b);
    moveTo(b, 10);
    item->trigger();  // a new anchor in b.txt, nothing selected
    QVERIFY(!b->hasSelection());
    moveTo(b, 12);
    item->trigger();
    QCOMPARE(b->selectedText(), QStringLiteral("KL"));
    moveTo(b, 4);
    item->trigger();  // anchor in b.txt
    mw.tabWidget()->setCurrentWidget(a);
    moveTo(a, 6);
    item->trigger();  // a new anchor in a.txt
    QVERIFY(!a->hasSelection());
    moveTo(a, 8);
    item->trigger();
    QCOMPARE(a->selectedText(), QStringLiteral("67"));
}

// C4: Ctrl+Alt+F and Ctrl+Alt+Shift+F as in Notepad++, held by nothing else.
void TestW2NppCommands::foldLevelShortcutsAreUnique()
{
    MainWindow mw;
    QAction *fold = viewItem(mw, QStringLiteral("Fold Current Level"));
    QAction *unfold = viewItem(mw, QStringLiteral("Unfold Current Level"));
    QAction *toggle = viewItem(mw, QStringLiteral("Toggle Current Fold"));
    QVERIFY2(fold && unfold && toggle, "View > Fold/Unfold Current Level or Toggle Current Fold is missing");
    const QKeySequence foldKeys(Qt::CTRL | Qt::ALT | Qt::Key_F);
    const QKeySequence unfoldKeys(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_F);
    QCOMPARE(fold->shortcut(), foldKeys);
    QCOMPARE(unfold->shortcut(), unfoldKeys);
    for (QAction *a : mw.findChildren<QAction *>()) {
        if (a == fold || a == unfold)
            continue;
        QVERIFY2(!a->shortcuts().contains(foldKeys) && !a->shortcuts().contains(unfoldKeys), qPrintable(a->text()));
    }
    for (QShortcut *s : mw.findChildren<QShortcut *>())
        QVERIFY2(s->key() != foldKeys && s->key() != unfoldKeys, qPrintable(s->key().toString()));
}

// C4: with the caret in a block's body, the enclosing block folds (Notepad++);
// foldAt did nothing unless the caret line was a header. Unfold and Toggle
// follow the same rule.
void TestW2NppCommands::foldCurrentLevelFoldsEnclosingBlock()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("n.cpp"), kNested.toUtf8());
    QVERIFY(e);
    QAction *fold = viewItem(mw, QStringLiteral("Fold Current Level"));
    QAction *unfold = viewItem(mw, QStringLiteral("Unfold Current Level"));
    QAction *toggle = viewItem(mw, QStringLiteral("Toggle Current Fold"));
    QVERIFY(fold && unfold && toggle);
    QVERIFY(fold->isEnabled());
    moveTo(e, int(kNested.indexOf(QStringLiteral("a();"))));
    fold->trigger();
    QVERIFY(e->isFoldedLine(1));
    QVERIFY(!e->isFoldedLine(0));
    unfold->trigger();  // the caret was parked on the header
    QVERIFY(!e->isFoldedLine(1));
    moveTo(e, int(kNested.indexOf(QStringLiteral("b();"))));
    fold->trigger();
    QVERIFY(e->isFoldedLine(0));
    toggle->trigger();
    QVERIFY(!e->isFoldedLine(0));
    moveTo(e, int(kNested.indexOf(QStringLiteral("a();"))));
    toggle->trigger();
    QVERIFY(e->isFoldedLine(1));
    QVERIFY(!e->isFoldedLine(0));
}

// C4: on a header line, that block folds, not its parent.
void TestW2NppCommands::foldCurrentLevelOnHeaderFoldsThatBlock()
{
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *e = openWith(mw, dir, QStringLiteral("n.cpp"), kNested.toUtf8());
    QVERIFY(e);
    QAction *fold = viewItem(mw, QStringLiteral("Fold Current Level"));
    QVERIFY(fold);
    moveTo(e, int(kNested.indexOf(QStringLiteral("if"))));
    fold->trigger();
    QVERIFY(e->isFoldedLine(1));
    QVERIFY(!e->isFoldedLine(0));
}

// C5: File > Close Multiple Documents uses the tab menu's path: the same
// prompt, the same tabs left open and the same drafts, for Cancel and Discard.
void TestW2NppCommands::closeMultipleDocumentsMatchesTabMenu()
{
    for (QMessageBox::StandardButton answer : {QMessageBox::Cancel, QMessageBox::Discard}) {
        const CloseOutcome tabMenu = closeToLeft(false, answer);
        const CloseOutcome fileMenu = closeToLeft(true, answer);
        QCOMPARE(tabMenu.prompts.size(), 1);
        QVERIFY2(tabMenu.prompts.constFirst().contains(QStringLiteral("l1.txt")), qPrintable(tabMenu.prompts.join('|')));
        QCOMPARE(fileMenu.prompts, tabMenu.prompts);
        QCOMPARE(fileMenu.leftOpen, tabMenu.leftOpen);
        QCOMPARE(fileMenu.rightOpen, true);
        QCOMPARE(fileMenu.leftText, tabMenu.leftText);
        QCOMPARE(fileMenu.drafts, tabMenu.drafts);
        QCOMPARE(fileMenu.leftOpen, answer == QMessageBox::Cancel);
    }
    MainWindow mw;
    QMenu *file = topMenu(mw, QStringLiteral("File"));
    QVERIFY(menuItem(file, QStringLiteral("Close All but This")));
    QVERIFY(menuItem(file, QStringLiteral("Close All to the Right")));
    QVERIFY(menuItem(file, QStringLiteral("Close Multiple Documents")));
}

// C7: Preferences > New Document > Encoding (files.encoding) was written and
// never read. A new untitled tab now takes it, unmodified; an unknown value
// gives UTF-8; opening a file still detects its encoding.
void TestW2NppCommands::newDocumentTakesPreferredEncoding()
{
    regression::TempDir dir;
    Settings::instance().setDefaultEncoding(QStringLiteral("UTF-16LE-BOM"));
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *e = mw.currentEditor();
    QVERIFY(e && e->document());
    QCOMPARE(e->document()->encoding(), QStringLiteral("UTF-16LE-BOM"));
    QVERIFY(!e->document()->isModified());
    typeText(e, QStringLiteral("hi"));
    e->syncToDocument();
    QCOMPARE(e->document()->saveAs(dir.filePath(QStringLiteral("new.txt"))), SaveResult::Ok);
    QCOMPARE(regression::readBytes(dir.filePath(QStringLiteral("new.txt"))), QByteArray("\xFF\xFEh\0i\0", 6));

    Editor *opened = openWith(mw, dir, QStringLiteral("u.txt"), "h\xC3\xA9llo\n");
    QVERIFY(opened);
    QCOMPARE(opened->document()->encoding(), QStringLiteral("UTF-8"));

    Settings::instance().setDefaultEncoding(QStringLiteral("no-such-encoding"));
    mw.newFile();
    Editor *unknown = mw.currentEditor();
    QVERIFY(unknown && unknown != e);
    QCOMPARE(unknown->document()->encoding(), QStringLiteral("UTF-8"));
    typeText(unknown, QStringLiteral("hi"));
    unknown->syncToDocument();
    QCOMPARE(unknown->document()->saveAs(dir.filePath(QStringLiteral("plain.txt"))), SaveResult::Ok);
    QCOMPARE(regression::readBytes(dir.filePath(QStringLiteral("plain.txt"))), QByteArray("hi"));
}

int main(int argc, char *argv[])
{
    if (argc == 4 && qstrcmp(argv[1], "--fake-lsp-c3") == 0)
        return runC3FakeServer(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3]));
    QApplication app(argc, argv);
    isolateFromUserData();
    TestW2NppCommands tc;
    return QTest::qExec(&tc, argc, argv) == 0 ? 0 : 1;
}
