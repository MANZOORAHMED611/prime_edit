#pragma once

// Folder pane Stage 2, UI suites (spec 2026-12-02-folder-pane-stage2, §6):
// test_s2_menu (T2, T6), test_s2_rename (T3), test_s2_trash (T4) and
// test_s2_missing_ui (T5, the UI half). Shared helpers.
//
// Trash isolation (R1-8, G-5): support.h enables QStandardPaths test mode, so
// Qt's home Trash is $HOME/.qttest/share/Trash. trashIsolated() checks that
// this location, XDG_DATA_HOME, TMPDIR and the working directory all lie
// inside the scratch HOME ctest set, that HOME is not the account's real
// home, and that the fixture is on HOME's device. Every trash test asserts it
// before acting.

#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "core/fileops.h"
#include "ui/editor.h"
#include "ui/fileexplorer.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/tabwidget.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileSystemModel>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>
#include <QTreeView>

#include <functional>
#include <memory>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace s2ui {

// Drives the popups and modal dialogs an operation opens. Each step gets the
// active popup or modal widget and returns true once it is done. A modal no
// step expects is recorded and closed, so a stray box never blocks a suite.
// Steps act through queued calls: a click that opens a nested dialog must
// return to the event loop, where this timer can fire again.
class UiScript
{
public:
    using Step = std::function<bool(QWidget *)>;
    UiScript()
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { tick(); });
        m_timer.start(15);
    }
    void add(const Step &step) { m_steps.append(step); }
    bool done() const { return m_steps.isEmpty(); }
    QStringList unexpected;

private:
    void tick()
    {
        QWidget *w = QApplication::activePopupWidget();
        if (!w) w = QApplication::activeModalWidget();
        if (!w || !w->isVisible() || m_busy == w) return;
        if (handledMenu(w)) {
            // Answered, yet still up: a close that came while QMenu::popup()
            // was still showing it is undone by popup(). Close it again.
            m_busy = w;
            QTimer::singleShot(0, w, [w]() { w->close(); });
            QTimer::singleShot(60, &m_timer, [this]() { m_busy = nullptr; });
            return;
        }
        if (m_steps.isEmpty()) {
            unexpected << describe(w);
            m_busy = w;
            QTimer::singleShot(0, w, [w]() { w->close(); });
            return;
        }
        if (m_steps.first()(w)) {
            m_steps.removeFirst();
            if (qobject_cast<QMenu *>(w)) m_menus.append(w);
            m_busy = w;  // closing: not handed to the next step
            QTimer::singleShot(60, &m_timer, [this]() { m_busy = nullptr; });
        }
    }
    static QString describe(QWidget *w)
    {
        auto *box = qobject_cast<QMessageBox *>(w);
        return QString::fromLatin1(w->metaObject()->className()) + QLatin1Char(':') + w->windowTitle()
            + (box ? QLatin1Char(':') + box->text() : QString());
    }
    // A menu a step already answered is never a new, unexpected one.
    bool handledMenu(QWidget *w) const
    {
        for (const QPointer<QWidget> &menu : m_menus)
            if (menu == w) return true;
        return false;
    }
    QList<Step> m_steps;
    QList<QPointer<QWidget>> m_menus;
    QPointer<QWidget> m_busy;
    QTimer m_timer;
};

inline void queueClick(QAbstractButton *button)
{
    QTimer::singleShot(0, button, &QAbstractButton::click);
}

// Picks the menu entry with this objectName, as a user does with the keys.
inline UiScript::Step pickEntry(const QString &objectName, QStringList *texts = nullptr)
{
    auto seenTicks = std::make_shared<int>(0);
    return [objectName, texts, seenTicks](QWidget *w) {
        auto *menu = qobject_cast<QMenu *>(w);
        if (!menu) return false;
        // The first ticks can come while QMenu::popup() is still showing the
        // menu (it processes events), and a menu closed then is shown again.
        // List it at once; act only once it has been up for about 100 ms.
        if ((*seenTicks)++ == 0) {
            for (QAction *action : menu->actions())
                if (texts && !action->isSeparator()) *texts << action->text();
        }
        if (*seenTicks < 7) return false;
        QAction *chosen = nullptr;
        for (QAction *action : menu->actions())
            if (action->objectName() == objectName) chosen = action;
        if (!chosen) {  // only listing it
            QTimer::singleShot(0, menu, [menu]() { menu->close(); });
            return true;
        }
        QPointer<QMenu> guard(menu);
        QTimer::singleShot(0, menu, [guard, chosen]() {
            if (!guard) return;
            guard->setActiveAction(chosen);
            QTest::keyClick(guard, Qt::Key_Return);
        });
        return true;
    };
}

// What a name dialog showed when it opened.
struct NameDialogSeen {
    QString title;
    QString initial;
    QString selected;
    QString error;  // the reason under the field after OK, if it stayed open
    bool stayedOpen = false;
};

inline QLabel *nameErrorLabel(QWidget *dialog)
{
    return dialog->findChild<QLabel *>(QStringLiteral("nameErrorLabel"));
}

// Types name into a QInputDialog and presses OK (an empty name: Cancel).
inline UiScript::Step answerName(const QString &name, NameDialogSeen *seen = nullptr)
{
    return [name, seen](QWidget *w) {
        auto *dialog = qobject_cast<QInputDialog *>(w);
        if (!dialog) return false;
        auto *edit = dialog->findChild<QLineEdit *>();
        if (seen) {
            seen->title = dialog->windowTitle();
            seen->initial = dialog->textValue();
            seen->selected = edit ? edit->selectedText() : QString();
        }
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        if (!buttons) return false;
        if (name.isEmpty()) {
            queueClick(buttons->button(QDialogButtonBox::Cancel));
            return true;
        }
        dialog->setTextValue(name);
        queueClick(buttons->button(QDialogButtonBox::Ok));
        return true;
    };
}

// For an invalid name: after OK the dialog is still open with the reason
// under the field; this step records that and cancels.
inline UiScript::Step expectStillOpen(NameDialogSeen *seen)
{
    return [seen](QWidget *w) {
        auto *dialog = qobject_cast<QInputDialog *>(w);
        if (!dialog) return false;
        seen->stayedOpen = dialog->isVisible();
        if (QLabel *label = nameErrorLabel(dialog)) seen->error = label->isVisible() ? label->text() : QString();
        queueClick(dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel));
        return true;
    };
}

// What a message box showed.
struct BoxSeen {
    QString title;
    QString text;
    QString defaultButton;
    Qt::TextFormat format = Qt::AutoText;
};

// Records a QMessageBox and presses the button labelled buttonText.
inline UiScript::Step answerBox(const QString &buttonText, BoxSeen *seen = nullptr)
{
    return [buttonText, seen](QWidget *w) {
        auto *box = qobject_cast<QMessageBox *>(w);
        if (!box) return false;
        if (seen) {
            seen->title = box->windowTitle();
            seen->text = box->text();
            seen->format = box->textFormat();
            seen->defaultButton = box->defaultButton() ? box->defaultButton()->text() : QString();
        }
        for (QAbstractButton *button : box->buttons()) {
            if (button->text().remove(QLatin1Char('&')) == buttonText) {
                queueClick(button);
                return true;
            }
        }
        return false;
    };
}

inline FileExplorer *explorerOf(MainWindow &mw)
{
    auto *dock = mw.findChild<QDockWidget *>(QStringLiteral("folderPaneDock"));
    return dock ? qobject_cast<FileExplorer *>(dock->widget()) : nullptr;
}

inline QTreeView *treeOf(MainWindow &mw)
{
    FileExplorer *explorer = explorerOf(mw);
    return explorer ? explorer->findChild<QTreeView *>() : nullptr;
}

inline QFileSystemModel *modelOf(MainWindow &mw)
{
    QTreeView *tree = treeOf(mw);
    return tree ? qobject_cast<QFileSystemModel *>(tree->model()) : nullptr;
}

inline bool makeFile(const QString &path, const QByteArray &bytes = QByteArray("text\n"))
{
    return QDir().mkpath(QFileInfo(path).absolutePath()) && regression::writeBytes(path, bytes);
}

inline bool exists(const QString &path)
{
    struct stat st {};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

// A shown, active window with root in the folder pane and the tree listed.
inline bool openOn(MainWindow &mw, const QString &root)
{
    mw.resize(1100, 700);
    mw.show();
    mw.activateWindow();
    if (!explorerOf(mw) || !QTest::qWaitForWindowActive(&mw)) return false;
    mw.setFolderRoot(root, true);
    return QTest::qWaitFor([&]() { return modelOf(mw)->rowCount(treeOf(mw)->rootIndex()) > 0; }, 5000);
}

// The row of path once the model lists it (the root's subfolders expanded).
inline QModelIndex waitIndex(MainWindow &mw, const QString &path)
{
    QModelIndex index;
    (void)QTest::qWaitFor([&]() {
        index = modelOf(mw)->index(path);
        if (!index.isValid()) return false;
        for (QModelIndex up = index.parent(); up.isValid() && up != treeOf(mw)->rootIndex(); up = up.parent())
            treeOf(mw)->expand(up);
        treeOf(mw)->scrollTo(index);
        return treeOf(mw)->visualRect(index).isValid();
    }, 5000);
    return index;
}

// The right-click on path's row, or on the empty area below the rows (an
// empty path): the tree's customContextMenuRequested at that point.
inline bool rightClick(MainWindow &mw, const QString &path)
{
    QTreeView *tree = treeOf(mw);
    QPoint pos(5, tree->viewport()->height() - 3);
    if (!path.isEmpty()) {
        const QModelIndex index = waitIndex(mw, path);
        if (!index.isValid()) return false;
        pos = tree->visualRect(index).center();
    } else if (tree->indexAt(pos).isValid()) {
        return false;
    }
    emit tree->customContextMenuRequested(pos);
    return true;
}

// Selects path in the tree and gives the tree the keyboard focus.
inline bool selectInTree(MainWindow &mw, const QString &path)
{
    const QModelIndex index = waitIndex(mw, path);
    if (!index.isValid()) return false;
    treeOf(mw)->setCurrentIndex(index);
    treeOf(mw)->setFocus();
    return QTest::qWaitFor([&]() { return treeOf(mw)->hasFocus(); }, 2000);
}

// Runs a menu entry on path through the script, then the dialog steps, and
// waits until every step ran.
inline bool runEntry(MainWindow &mw, UiScript &script, const QString &path, const QString &entry,
                     const QList<UiScript::Step> &then = {})
{
    script.add(pickEntry(entry));
    for (const UiScript::Step &step : then) script.add(step);
    if (!rightClick(mw, path)) return false;
    return QTest::qWaitFor([&]() { return script.done(); }, 8000);
}

inline QString barText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || bar->isHidden()) return QString();
    const QList<QLabel *> labels = bar->findChildren<QLabel *>();
    return labels.isEmpty() ? QString() : labels.first()->text();
}

inline QPushButton *barButton(MainWindow &mw, const QString &text)
{
    auto *bar = mw.findChild<NotificationBar *>();
    for (QPushButton *button : bar ? bar->findChildren<QPushButton *>() : QList<QPushButton *>())
        if (button->text() == text && button->isVisibleTo(bar)) return button;
    return nullptr;
}

inline Editor *editorFor(MainWindow &mw, const QString &path)
{
    for (Editor *editor : mw.allEditors())
        if (editor->document() && editor->document()->filePath() == path) return editor;
    return nullptr;
}

inline TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>())
        if (tw != mw.tabWidget()) return tw;
    return nullptr;
}

inline QString tabTextOf(Editor *editor)
{
    auto *tabs = editor ? qobject_cast<QTabWidget *>(editor->parentWidget() ? editor->parentWidget()->parentWidget() : nullptr)
                        : nullptr;
    return tabs ? tabs->tabText(tabs->indexOf(editor)) : QString();
}

inline QString canonicalHome()
{
    return QDir(QDir::homePath()).canonicalPath();
}

inline bool insideHome(const QString &path)
{
    const QString resolved = QFileInfo(path).canonicalFilePath();
    return !resolved.isEmpty()
        && (resolved == canonicalHome() || resolved.startsWith(canonicalHome() + QLatin1Char('/')));
}

// Creates the scratch data folders ctest names inside HOME, so the checks
// below can resolve them. Nothing outside HOME is ever created.
inline void prepareScratchData()
{
    // A menu that is still animating open shows itself again after a close.
    QApplication::setEffectEnabled(Qt::UI_AnimateMenu, false);
    QApplication::setEffectEnabled(Qt::UI_FadeMenu, false);
    for (const QString &dir : {qEnvironmentVariable("XDG_DATA_HOME"),
                               QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)}) {
        if (QDir::cleanPath(dir).startsWith(QDir::cleanPath(QDir::homePath()) + QLatin1Char('/')))
            QDir().mkpath(dir);
    }
}

// Spec §6 Trash isolation, with G-5: Qt's actual home Trash location
// (GenericDataLocation under test mode) must be inside the scratch HOME.
inline bool trashIsolated(const QString &fixture)
{
    const passwd *pw = ::getpwuid(::getuid());
    const QString realHome = pw ? QDir(QFile::decodeName(pw->pw_dir)).canonicalPath() : QString();
    struct stat home {}, item {};
    return !realHome.isEmpty() && canonicalHome() != realHome
        && insideHome(qEnvironmentVariable("XDG_DATA_HOME"))
        && insideHome(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        && insideHome(qEnvironmentVariable("TMPDIR")) && insideHome(QDir::currentPath()) && insideHome(fixture)
        && ::stat(QFile::encodeName(QDir::homePath()).constData(), &home) == 0
        && ::lstat(QFile::encodeName(fixture).constData(), &item) == 0 && home.st_dev == item.st_dev
        && insideHome(FileOps::resolveTrash(fixture).section(QLatin1Char('/'), 0, -2));
}

#define S2UI_ASSERT_TRASH_ISOLATION(fixture) \
    QVERIFY2(s2ui::trashIsolated(fixture), "trash isolation not met; refusing to trash")

// The file a trashed item became, in the resolved Trash.
inline QString trashedCopy(const QString &trash, const QString &name)
{
    return trash + QStringLiteral("/files/") + name;
}

} // namespace s2ui
