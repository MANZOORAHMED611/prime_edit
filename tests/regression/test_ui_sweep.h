// Shared by test_ui_sweep.cpp and test_ui_sweep_large.cpp: regressions for the
// 1.1.0 release-candidate feature sweep (bugs B1-B19). Every case drives a real
// MainWindow, offscreen, through the same slot, menu or event a user reaches.
#pragma once

#include "support.h"

#include "core/document.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/statusbar.h"
#include "ui/tabwidget.h"

#include <QAbstractButton>
#include <QAction>
#include <QClipboard>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QTimer>

namespace sweep {

inline constexpr qint64 kMiB = 1024 * 1024;

// Shows the window and waits until it is active, so focus moves are real.
inline bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

inline TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget()) return tw;
    }
    return nullptr;
}

// True when keyboard focus is on `w` or inside it.
inline bool hasFocusIn(QWidget *w)
{
    QWidget *f = QApplication::focusWidget();
    return w && f && (f == w || w->isAncestorOf(f));
}

inline QString focusName()
{
    QWidget *f = QApplication::focusWidget();
    return f ? QString::fromLatin1(f->metaObject()->className()) : QStringLiteral("(none)");
}

// The status-bar label whose text contains `key` ("Length :").
inline QString statusLabel(MainWindow &mw, const QString &key)
{
    auto *bar = mw.findChild<StatusBarWidget *>();
    if (!bar) return QString();
    for (QLabel *label : bar->findChildren<QLabel *>()) {
        if (label->text().contains(key)) return label->text();
    }
    return QString();
}

inline QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible()) return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>()) parts << label->text();
    return parts.join(QLatin1Char(' '));
}

// The menu-bar action `text` (mnemonics ignored) under the menu `menuTitle`.
inline QAction *menuAction(MainWindow &mw, const QString &menuTitle, const QString &text)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (!top->menu() || top->text().remove(QLatin1Char('&')) != menuTitle) continue;
        for (QAction *a : top->menu()->actions()) {
            if (a->text().remove(QLatin1Char('&')) == text) return a;
        }
    }
    return nullptr;
}

// Chooses `item` in the next popup menu that opens, as a user would: Return on
// the item when it is enabled, Escape otherwise. Records what it saw.
class PopupChooser
{
public:
    explicit PopupChooser(const QString &item) : m_item(item)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { poll(); });
        m_timer.start(20);
    }
    bool sawItem() const { return m_saw; }
    bool itemEnabled() const { return m_enabled; }

private:
    void poll()
    {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu) return;
        m_timer.stop();
        for (QAction *a : menu->actions()) {
            if (a->text().remove(QLatin1Char('&')) != m_item) continue;
            m_saw = true;
            m_enabled = a->isEnabled();
            if (m_enabled) {
                menu->setActiveAction(a);
                QTest::keyClick(menu, Qt::Key_Return);
                return;
            }
        }
        QTest::keyClick(menu, Qt::Key_Escape);
    }

    QString m_item;
    QTimer m_timer;
    bool m_saw = false;
    bool m_enabled = false;
};

// Closes every modal dialog that opens while it is alive and keeps the class
// name and, for a message box, the text of each.
class ModalCatcher
{
public:
    ModalCatcher()
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { poll(); });
        m_timer.start(20);
    }
    const QStringList &seen() const { return m_seen; }

private:
    void poll()
    {
        QWidget *modal = QApplication::activeModalWidget();
        auto *dialog = qobject_cast<QDialog *>(modal);
        if (!dialog) return;
        auto *box = qobject_cast<QMessageBox *>(dialog);
        m_seen << (box ? box->text() : QString::fromLatin1(dialog->metaObject()->className()));
        dialog->reject();
    }

    QTimer m_timer;
    QStringList m_seen;
};

// /proc/self/clear_refs "5" resets VmHWM to the current RSS, so VmHWM read
// afterwards is the peak of what ran in between, freed allocations included.
inline qint64 peakRssKiB()
{
    QFile status(QStringLiteral("/proc/self/status"));
    const QByteArray all = status.open(QIODevice::ReadOnly) ? status.readAll() : QByteArray();
    const qsizetype at = all.indexOf("VmHWM:");
    return at < 0 ? -1 : all.mid(at + 6, all.indexOf('\n', at) - at - 6).trimmed().split(' ').first().toLongLong();
}

inline bool resetPeakRss()
{
    QFile refs(QStringLiteral("/proc/self/clear_refs"));
    return refs.open(QIODevice::WriteOnly) && refs.write("5") == 1;
}

// Restores every Document test hook a case changed.
struct HookGuard {
    ~HookGuard()
    {
        Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
        Document::setMemoryBudgetForTest(-1);
        Document::setLongLineThresholdForTest(-1);
    }
};

// 80-byte numbered lines of three words each.
inline QByteArray numberedLines(qint64 count)
{
    QByteArray bytes;
    bytes.reserve(count * 80);
    for (qint64 i = 1; i <= count; ++i) {
        QByteArray line = "line " + QByteArray::number(i).rightJustified(10, '0') + ' ';
        bytes += line + QByteArray(79 - line.size(), 'x') + '\n';
    }
    return bytes;
}

} // namespace sweep

class TestUiSweep : public QObject
{
    Q_OBJECT

private slots:
    // test_ui_sweep.cpp: panes, tabs and focus.
    void closingLastPane2TabFromItsMenuKeepsRunning();
    void closeAllFromPane2TabMenuKeepsRunning();
    void openNewAndStartupFocusTheEditor();
    void switchingTabsFocusesTheEditor();
    void closeSplitFocusesTheEditor();
    void statusBarFollowsTheEditorAfterUnsplit();
    void fileCloseAllLeavesOneUntitledTab();
    void newSplitPaneGetsHalfTheWindow();
    void splitRightAfterCloseSplitGetsHalfTheWindow();
    // test_ui_sweep_large.cpp: LargeFile views, paste, dialogs and wording.
    void printIsOffForLargeFileViews();
    void summaryOfLargeViewBuildsNoWholeText();
    void pasteWithEmptyClipboardDoesNothing();
    void onlyPlainPasteChordsPaste();
    void middleClickPasteNeedsSelectionData();
    void findDialogShowsEveryCaptionWhole();
    void largeViewRefusalsReadCleanly();
};
