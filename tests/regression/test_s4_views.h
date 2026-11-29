// Shared by test_s4_views.cpp and test_s4_views_mw.cpp, the two halves of the
// S4 views suite (spec 2026-11-28-scintilla-migration.md 5.5), split to keep
// each file under 500 lines. Scintilla state is read through
// ScintillaEditBase::send, found with qobject_cast, so the suite also compiles,
// and fails, against the QWidget document map of the task base.
#pragma once

#include "support.h"

#include "core/document.h"
#include "core/plugininterface.h"
#include "editor_driver.h"
#include "ui/documentmap.h"
#include "ui/editor.h"
#include "ui/functionlist.h"
#include "ui/markdownmode.h"
#include "ui/markdownpreview.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/statusbar.h"
#include "ui/tabwidget.h"

#include <ScintillaEdit.h>

#include <QAbstractScrollArea>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QTreeView>

#include <algorithm>

namespace s4 {

inline constexpr qint64 kMiB = 1024 * 1024;

inline ScintillaEditBase *sci(QObject *o) { return qobject_cast<ScintillaEditBase *>(o); }

// -1 when the widget is not a ScintillaEdit, so every check below fails there.
inline sptr_t msg(QObject *o, unsigned int m, uptr_t w = 0, sptr_t l = 0)
{
    ScintillaEditBase *s = sci(o);
    return s ? s->send(m, w, l) : -1;
}

inline DocumentMapWidget *documentMap(MainWindow &mw) { return mw.findChild<DocumentMapWidget *>(); }

// The widget a click lands on: a scroll area's viewport, else the widget.
inline QWidget *clickSurface(QWidget *w)
{
    auto *area = qobject_cast<QAbstractScrollArea *>(w);
    return area ? area->viewport() : w;
}

inline QDockWidget *dockTitled(MainWindow &mw, const QString &title)
{
    for (QDockWidget *dock : mw.findChildren<QDockWidget *>()) {
        if (dock->windowTitle() == title) return dock;
    }
    return nullptr;
}

inline QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar *>();
    if (!bar || !bar->isVisible()) return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel *>()) parts << label->text();
    return parts.join(QLatin1Char(' '));
}

// The status-bar label whose text contains `key` ("Col :", "Length :").
inline QString statusLabel(MainWindow &mw, const QString &key)
{
    auto *bar = mw.findChild<StatusBarWidget *>();
    if (!bar) return QString();
    for (QLabel *label : bar->findChildren<QLabel *>()) {
        if (label->text().contains(key)) return label->text();
    }
    return QString();
}

inline TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget()) return tw;
    }
    return nullptr;
}

inline QByteArray numberedLine(qint64 n)
{
    QByteArray line = "line " + QByteArray::number(n).rightJustified(10, '0') + ' ';
    line += QByteArray(79 - line.size(), 'x');
    return line + '\n';
}

inline QByteArray numberedLines(qint64 count)
{
    QByteArray bytes;
    bytes.reserve(count * 80);
    for (qint64 i = 1; i <= count; ++i) bytes += numberedLine(i);
    return bytes;
}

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

inline void timingCheck(const char *what, qint64 ms, qint64 targetMs)
{
    qInfo("%s: %lld ms (target %lld ms)", what, ms, targetMs);
#ifdef PRIMEEDIT_TIMING_ASSERTS
    QVERIFY2(ms <= 2 * targetMs, qPrintable(QString("%1 took %2 ms").arg(what).arg(ms)));
#endif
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

inline bool showActive(MainWindow &mw)
{
    mw.resize(1200, 800);
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowExposed(&mw);
}

} // namespace s4

class TestS4Views : public QObject
{
    Q_OBJECT

private slots:
    // test_s4_views.cpp: minimap, Move to Other View, status bar
    void minimapSharesTheBuffer();
    void minimapNeverSetsReadOnlyAndIgnoresKeys();
    void minimapClickScrollsTheEditor();
    void minimapFollowsTabsAndReloads();
    void moveToOtherViewKeepsUndo();
    void moveThenUndoReadsClean();
    void statusBarColumnIsUtf16();
    void statusBarLengthAndLines();
    void gutterClicksToggleBookmarkAndFold();
    void tabCloseCrossOnActiveOrHoveredTab();
    // test_s4_views_mw.cpp: notices, consumers, plugin API, large views
    void viewKindNoticesNameTheView();
    void wholeTextConsumersOffForLargeView();
    void markdownOverlayCoversTheEditor();
    void pluginCursorPositionIsUtf16();
    void largeViewCaretMovesUpdateStatusFast();
    void largeViewSelectAllAllocatesNothing();
    void notificationBarFitsItsText();
    void longNoticeWrapsWithoutWideningWindow_data();
    void longNoticeWrapsWithoutWideningWindow();
};
