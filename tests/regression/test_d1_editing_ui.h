// Helpers for test_d1_editing_ui.cpp, kept apart for the 500-line file limit.
#pragma once

#include "support.h"

#include "core/document.h"
#include "core/texttransforms.h"
#include "editor_driver.h"
#include "ui/commandpalette.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/searchdialog.h"
#include "ui/tabwidget.h"

#include <QAction>
#include <QClipboard>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QSet>

namespace d1 {

inline bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

inline bool invoke(MainWindow &mw, const char *slot)
{
    return QMetaObject::invokeMethod(&mw, slot, Qt::DirectConnection);
}

inline QMenu *topMenu(MainWindow &mw, const QString &title)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (top->menu() && top->text().remove(QLatin1Char('&')) == title)
            return top->menu();
    }
    return nullptr;
}

inline QAction *menuItem(QMenu *menu, const QString &text)
{
    for (QAction *a : menu ? menu->actions() : QList<QAction *>()) {
        if (a->text().remove(QLatin1Char('&')) == text)
            return a;
    }
    return nullptr;
}

inline QAction *editMenuAction(MainWindow &mw, const QString &text)
{
    return menuItem(topMenu(mw, QStringLiteral("Edit")), text);
}

inline QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible())
        return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>())
        parts << label->text();
    return parts.join(QLatin1Char(' '));
}

inline void hideNotification(MainWindow &mw)
{
    if (auto *bar = mw.findChild<NotificationBar *>())
        bar->hide();
}

inline TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget())
            return tw;
    }
    return nullptr;
}

inline Editor *openWith(MainWindow &mw, const regression::TempDir &dir, const QString &name,
                 const QByteArray &bytes)
{
    const QString path = dir.filePath(name);
    return regression::writeBytes(path, bytes) ? mw.openFile(path) : nullptr;
}

// A rectangle from (anchorLine, anchorCol) to (caretLine, caretCol), 0-based,
// on ASCII text, where bytes and UTF-16 positions agree.
inline void selectRectangle(Editor *e, int anchorLine, int anchorCol, int caretLine, int caretCol)
{
    e->send(SCI_SETRECTANGULARSELECTIONANCHOR, e->send(SCI_POSITIONFROMLINE, anchorLine) + anchorCol);
    e->send(SCI_SETRECTANGULARSELECTIONCARET, e->send(SCI_POSITIONFROMLINE, caretLine) + caretCol);
}

// The paths a user pastes through.
enum class PastePath { CtrlV, EditMenu };

inline void pasteThrough(MainWindow &mw, Editor *e, PastePath path)
{
    if (path == PastePath::CtrlV)
        keyChord(e, Qt::Key_V, Qt::ControlModifier);
    else
        editMenuAction(mw, QStringLiteral("Paste"))->trigger();
}

} // namespace d1
