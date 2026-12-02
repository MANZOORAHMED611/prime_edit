// Notepad++ commands that existed only as stubs or unreachable code (spec
// 2026-12-01-dead-code-wire-or-remove §3.2, W2): Show Wrap Symbol,
// Synchronize Vertical/Horizontal Scrolling, Fold/Unfold Current Level and
// Toggle Current Fold, File > Close Multiple Documents, and the Find
// References results. The command slots themselves are in
// mainwindow_extended.cpp.
#include "mainwindow.h"
#include "editor.h"
#include "searchresultspanel.h"
#include "tabwidget.h"
#include "core/document.h"
#include "core/lspclient.h"

#include <QAction>
#include <QDockWidget>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QStatusBar>

namespace {

// The scroll position an editor last reported, so the next report gives the
// delta to mirror. Dynamic properties: they die with the editor.
constexpr char kSyncLine[] = "nppSyncFirstLine";
constexpr char kSyncX[] = "nppSyncXOffset";

// A reference's line text is read from a closed regular file, and at most
// this much of it.
constexpr qint64 kMaxReferenceFileBytes = 16 * 1024 * 1024;

void rememberScroll(Editor *editor)
{
    editor->setProperty(kSyncLine, int(editor->send(SCI_GETFIRSTVISIBLELINE)));
    editor->setProperty(kSyncX, int(editor->send(SCI_GETXOFFSET)));
}

} // namespace

// Notepad++'s View > Show Symbol group. Wrap Symbol is window state; the
// others follow the current editor (updateMenuState).
void MainWindow::setupShowSymbolActions()
{
    m_showWhitespaceAction = m_viewMenu->addAction(tr("Show &Whitespace"));
    m_showWhitespaceAction->setCheckable(true);
    connect(m_showWhitespaceAction, &QAction::toggled, this, &MainWindow::toggleWhitespace);

    m_showEOLAction = m_viewMenu->addAction(tr("Show &End of Line"));
    m_showEOLAction->setCheckable(true);
    connect(m_showEOLAction, &QAction::toggled, this, &MainWindow::toggleEndOfLine);

    m_showIndentGuideAction = m_viewMenu->addAction(tr("Show Indent &Guide"));
    m_showIndentGuideAction->setCheckable(true);
    connect(m_showIndentGuideAction, &QAction::toggled, this, &MainWindow::toggleIndentGuide);

    m_wrapSymbolAction = m_viewMenu->addAction(tr("Show Wrap &Symbol"));
    m_wrapSymbolAction->setCheckable(true);
    connect(m_wrapSymbolAction, &QAction::toggled, this, &MainWindow::toggleWrapSymbol);
}

// The current-level commands take Notepad++'s shortcuts. All five are enabled
// when the current editor folds (updateMenuState).
void MainWindow::setupFoldActions()
{
    m_foldAllAction = m_viewMenu->addAction(tr("Fold All"), this, &MainWindow::foldAll);
    m_unfoldAllAction = m_viewMenu->addAction(tr("Unfold All"), this, &MainWindow::unfoldAll);
    QAction *fold = m_viewMenu->addAction(tr("Fold Current Level"), this, &MainWindow::foldCurrentLevel);
    fold->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_F));
    QAction *unfold = m_viewMenu->addAction(tr("Unfold Current Level"), this, &MainWindow::unfoldCurrentLevel);
    unfold->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::SHIFT | Qt::Key_F));
    QAction *toggle = m_viewMenu->addAction(tr("Toggle Current Fold"), this, &MainWindow::toggleFold);
    m_foldActions = {m_foldAllAction, m_unfoldAllAction, fold, unfold, toggle};
}

// Greyed until the window is split (syncScrollActionsToSplit).
void MainWindow::setupSyncScrollActions()
{
    m_syncVScrollAction = m_viewMenu->addAction(tr("Synchronize Vertical Scrolling"));
    m_syncHScrollAction = m_viewMenu->addAction(tr("Synchronize Horizontal Scrolling"));
    for (QAction *action : {m_syncVScrollAction, m_syncHScrollAction}) {
        action->setCheckable(true);
        action->setEnabled(false);
    }
    connect(m_syncVScrollAction, &QAction::toggled, this, &MainWindow::syncVerticalScroll);
    connect(m_syncHScrollAction, &QAction::toggled, this, &MainWindow::syncHorizontalScroll);
}

// The same closeTabsInPane path as the tab menu, on the active pane, so the
// save prompts and draft handling are identical.
void MainWindow::setupCloseMultipleMenu()
{
    QMenu *menu = m_fileMenu->addMenu(tr("Close &Multiple Documents"));
    menu->addAction(tr("Close All but This"), this, &MainWindow::closeOtherTabs);
    menu->addAction(tr("Close All to the Left"), this, &MainWindow::closeTabsToLeft);
    menu->addAction(tr("Close All to the Right"), this, &MainWindow::closeTabsToRight);
}

// Every new editor: the window's Show Wrap Symbol state, and its scrolls
// reported for sync scrolling. Scintilla emits both signals synchronously,
// from inside the scroll, with the new position.
void MainWindow::prepareNppViewState(Editor *editor)
{
    applyWrapSymbol(editor);
    rememberScroll(editor);
    connect(editor, &Editor::verticalScrolled, this, [this, editor]() { mirrorScroll(editor); });
    connect(editor, &Editor::horizontalScrolled, this, [this, editor]() { mirrorScroll(editor); });
}

void MainWindow::applyWrapSymbol(Editor *editor) const
{
    const bool on = m_wrapSymbolAction && m_wrapSymbolAction->isChecked();
    editor->send(SCI_SETWRAPVISUALFLAGS, on ? SC_WRAPVISUALFLAG_END : SC_WRAPVISUALFLAG_NONE);
}

// The current editor of the other pane when editor is the current one of its
// pane; null otherwise or when not split.
Editor *MainWindow::otherPaneEditor(const Editor *editor) const
{
    if (!m_tabWidget2)
        return nullptr;
    TabWidget *other = nullptr;
    if (m_tabWidget->currentWidget() == editor)
        other = m_tabWidget2;
    else if (m_tabWidget2->currentWidget() == editor)
        other = m_tabWidget;
    return other ? qobject_cast<Editor *>(other->currentWidget()) : nullptr;
}

// Notepad++: the other pane moves by the same delta, vertically in lines,
// horizontally in pixels. The target's own scroll report arrives while
// m_mirroringScroll is set and only records its new position.
void MainWindow::mirrorScroll(Editor *source)
{
    const int lineDelta = int(source->send(SCI_GETFIRSTVISIBLELINE)) - source->property(kSyncLine).toInt();
    const int xDelta = int(source->send(SCI_GETXOFFSET)) - source->property(kSyncX).toInt();
    rememberScroll(source);
    Editor *target = m_mirroringScroll ? nullptr : otherPaneEditor(source);
    const bool vertical = m_syncVScrollAction && m_syncVScrollAction->isChecked() && lineDelta != 0;
    const bool horizontal = m_syncHScrollAction && m_syncHScrollAction->isChecked() && xDelta != 0;
    if (!target || (!vertical && !horizontal))
        return;
    m_mirroringScroll = true;
    if (vertical)
        target->send(SCI_LINESCROLL, 0, lineDelta);
    if (horizontal)
        target->send(SCI_SETXOFFSET, qMax(0, int(target->send(SCI_GETXOFFSET)) + xDelta));
    m_mirroringScroll = false;
    rememberScroll(target);
}

// Sync scrolling needs two panes: greyed with one, and off after an unsplit.
void MainWindow::syncScrollActionsToSplit()
{
    const bool split = m_tabWidget2 != nullptr;
    for (QAction *action : {m_syncVScrollAction, m_syncHScrollAction}) {
        if (!action)
            continue;
        if (!split)
            action->setChecked(false);
        action->setEnabled(split);
    }
}

void MainWindow::resetBeginEndSelect()
{
    disconnect(m_beginSelectReset);
    m_beginSelectEditor = nullptr;
    m_beginSelectAnchor = -1;
}

// The text of line (0-based) of path: from its open document, unsaved edits
// included, else from the file on disk, read once per file.
QString MainWindow::referenceLineText(const QString &path, int line,
                                      QHash<QString, QStringList> *diskLines) const
{
    for (Editor *editor : allEditors()) {
        if (editor->document() && editor->document()->filePath() == path)
            return editor->lineText(line + 1);
    }
    if (!diskLines->contains(path)) {
        // Regular files only: a FIFO blocks open() and a device such as
        // /dev/zero never ends, and both report size 0. The read is bounded
        // too, in case the file grows after the check.
        QFile file(path);
        QStringList lines;
        const QFileInfo info(path);
        if (info.isFile() && info.size() <= kMaxReferenceFileBytes && file.open(QIODevice::ReadOnly))
            lines = QString::fromUtf8(file.read(kMaxReferenceFileBytes)).split(QLatin1Char('\n'));
        diskLines->insert(path, lines);
    }
    QString text = diskLines->value(path).value(line);
    if (text.endsWith(QLatin1Char('\r')))
        text.chop(1);
    return text;
}

void MainWindow::showReferenceResults(const QVector<Location> &locations)
{
    if (locations.isEmpty()) {
        statusBar()->showMessage(tr("No references found"), 5000);
        return;
    }
    const QString group = tr("References to %1").arg(m_referencesSymbol);
    QHash<QString, QStringList> diskLines;
    m_searchResultsPanel->clear();
    for (const Location &location : locations) {
        SearchResult row;
        row.filePath = LSPClient::pathFromUri(location.uri);
        row.line = location.line + 1;
        row.column = location.character;
        // A non-file URI (jdt://, ...) has no path, and an empty one would
        // match every untitled document: no line text, and no activation.
        const bool local = !row.filePath.isEmpty();
        if (local)
            row.lineText = referenceLineText(row.filePath, location.line, &diskLines);
        m_searchResultsPanel->addReferenceResult(group, row, local ? QString() : location.uri);
    }
    m_searchResultsPanel->setHeaderText(tr("%1: %n reference(s)", nullptr, int(locations.size())).arg(group));
    m_searchResultsDock->show();
}
