// Editors and the two panes: creating an editor, finding its tab, and the
// split view.
#include "mainwindow.h"
#include "tabwidget.h"
#include "editor.h"
#include "statusbar.h"
#include "lspbridge.h"
#include "markdownmode.h"
#include "documentmap.h"
#include "functionlist.h"
#include "core/document.h"
#include "core/pluginmanager.h"

#include <QApplication>
#include <QDockWidget>
#include <QSplitter>

Editor *MainWindow::createEditor(Document *document)
{
    Editor *editor = new Editor(document, this);

    connect(document, &Document::modifiedChanged, this, &MainWindow::onDocumentModified);
    connect(editor, &Editor::cursorPositionChanged, this, &MainWindow::onCursorPositionChanged);
    // An EOL conversion and its Undo/Redo, from any view: queued, because
    // Undo reports it from inside Scintilla's step.
    connect(document, &Document::lineEndingChanged, editor, [this, editor]() {
        if (currentEditor() == editor) m_statusBar->updateFromEditor(editor);
    }, Qt::QueuedConnection);

    // Forward editor events to plugin system
    connect(editor, &Editor::textChanged, this, []() {
        PluginManager::instance().broadcastTextChanged();
    });
    // 3.8.8: no selection string for a LargeFile view, nor with no plugin.
    connect(editor, &Editor::selectionChanged, this, [editor]() {
        if (editor->document()->isPartialView() || PluginManager::instance().plugins().isEmpty()) return;
        PluginManager::instance().broadcastSelectionChanged(editor->selectedText());
    });

    // Undo/redo state tracking
    connect(editor, &Editor::undoAvailable, this, [this](bool available) {
        if (m_actions.undo) m_actions.undo->setEnabled(available);
    });
    connect(editor, &Editor::redoAvailable, this, [this](bool available) {
        if (m_actions.redo) m_actions.redo->setEnabled(available);
    });

    // Selection state for Cut/Copy
    connect(editor, &Editor::selectionChanged, this, [this]() {
        Editor *e = currentEditor();
        bool hasSel = e && e->hasSelection();
        if (m_actions.cut) m_actions.cut->setEnabled(hasSel);
        if (m_actions.copy) m_actions.copy->setEnabled(hasSel);
    });
    prepareNppViewState(editor);  // Show Wrap Symbol, sync scrolling
    connectPreviewPins(editor);   // folder pane preview tabs (mainwindow_preview.cpp)

    return editor;
}

int MainWindow::findEditorIndex(Editor *editor) const
{
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        if (m_tabWidget->widget(i) == editor) {
            return i;
        }
    }
    if (m_tabWidget2) {
        for (int i = 0; i < m_tabWidget2->count(); ++i) {
            if (m_tabWidget2->widget(i) == editor) {
                return i;
            }
        }
    }
    return -1;
}

int MainWindow::findEditorIndex(Document *document) const
{
    for (int i = 0; i < m_tabWidget->count(); ++i) {
        Editor *editor = qobject_cast<Editor*>(m_tabWidget->widget(i));
        if (editor && editor->document() == document) {
            return i;
        }
    }
    if (m_tabWidget2) {
        for (int i = 0; i < m_tabWidget2->count(); ++i) {
            Editor *editor = qobject_cast<Editor*>(m_tabWidget2->widget(i));
            if (editor && editor->document() == document) {
                return i;
            }
        }
    }
    return -1;
}

void MainWindow::updateTabTextForDocument(Document *doc)
{
    if (!doc) return;
    auto updateInWidget = [&](TabWidget *tw) {
        if (!tw) return;
        for (int i = 0; i < tw->count(); ++i) {
            Editor *e = qobject_cast<Editor*>(tw->widget(i));
            if (e && e->document() == doc) {
                QString title = doc->displayName();
                if (doc->isModified()) title += " *";
                tw->setTabText(i, title);

                // Update icon: tint red when modified, restore when saved
                QString filePath = doc->filePath();
                if (doc->isModified()) {
                    tw->setTabIcon(i, TabBar::badgeIcon(QColor("#e53935"), QStringLiteral("MOD")));
                } else {
                    tw->setTabIcon(i, TabBar::iconForFile(filePath));
                }
            }
        }
    };
    updateInWidget(m_tabWidget);
    updateInWidget(m_tabWidget2);
}

TabWidget *MainWindow::activeTabWidget() const
{
    if (m_tabWidget2) {
        // Try focus-based detection first
        QWidget *focused = QApplication::focusWidget();
        if (focused) {
            QWidget *parent = focused;
            while (parent) {
                if (parent == m_tabWidget2) return m_tabWidget2;
                if (parent == m_tabWidget) return m_tabWidget;
                parent = parent->parentWidget();
            }
        }
        // Fall back to last known active (handles menus/dialogs)
        if (m_lastActiveTabWidget && m_lastActiveTabWidget == m_tabWidget2)
            return m_tabWidget2;
    }
    return m_tabWidget;
}

TabWidget *MainWindow::inactiveTabWidget() const
{
    if (!m_tabWidget2) return nullptr;
    return (activeTabWidget() == m_tabWidget) ? m_tabWidget2 : m_tabWidget;
}

void MainWindow::connectTabWidget(TabWidget *tw)
{
    connectBulkClose(tw);
    connectTabPins(tw);
    if (tw == m_tabWidget) {
        connect(tw, &QTabWidget::currentChanged,
                this, &MainWindow::onTabChanged);
        connect(tw, &QTabWidget::tabCloseRequested,
                this, &MainWindow::onTabCloseRequested);
    } else {
        connect(tw, &QTabWidget::currentChanged,
                this, &MainWindow::onTab2Changed);
        connect(tw, &QTabWidget::tabCloseRequested,
                this, &MainWindow::onTabCloseRequested);
    }
}

void MainWindow::splitView(Qt::Orientation orientation)
{
    if (m_tabWidget2) {
        // Already split — just change orientation
        m_splitter->setOrientation(orientation);
        return;
    }

    m_splitter->setOrientation(orientation);

    m_tabWidget2 = new TabWidget(this);
    m_splitter->addWidget(m_tabWidget2);
    connectTabWidget(m_tabWidget2);
    // Half each, as Notepad++ splits; the new pane's size hint alone gave it a
    // tenth of the window (B15).
    const int total = orientation == Qt::Horizontal ? m_splitter->width() : m_splitter->height();
    m_splitter->setSizes({total / 2, total - total / 2});
    syncScrollActionsToSplit();
    // The new pane starts empty. Splitting never clones the current document:
    // a Document is shown by at most one editor (spec D5).
}

void MainWindow::unsplit()
{
    if (!m_tabWidget2) return;

    // Move all tabs from m_tabWidget2 to m_tabWidget
    while (m_tabWidget2->count() > 0) {
        QWidget *w = m_tabWidget2->widget(0);
        QString title = m_tabWidget2->tabText(0);
        QIcon icon = m_tabWidget2->tabIcon(0);
        m_tabWidget2->removeTab(0);
        int idx = m_tabWidget->addTab(w, icon, title);
        Q_UNUSED(idx);
        pinPreviewTab(qobject_cast<Editor *>(w));  // pane 1 keeps one preview (C2)
    }

    // Deferred: a close chosen from pane 2's own tab menu reaches here while
    // that menu, a child of the pane's tab bar, is still on the stack (B1).
    TabWidget *closed = m_tabWidget2;
    m_tabWidget2 = nullptr;
    disconnect(closed, nullptr, this, nullptr);
    closed->hide();
    // Out of the splitter now, so a split made before the deferred delete
    // runs sees only pane 1. Children, the running menu among them, stay.
    closed->setParent(nullptr);
    closed->deleteLater();

    focusCurrentEditorIn(m_tabWidget);
    onTabChanged(m_tabWidget->currentIndex());  // status bar and panels (B6)
    syncScrollActionsToSplit();
}

void MainWindow::splitVertical()
{
    splitView(Qt::Horizontal); // side by side
}

void MainWindow::splitHorizontal()
{
    splitView(Qt::Vertical); // one above other
}

void MainWindow::closeSplit()
{
    unsplit();
}

void MainWindow::focusOtherSplit()
{
    if (!m_tabWidget2) return;

    TabWidget *other = inactiveTabWidget();
    if (other && other->currentWidget()) {
        other->currentWidget()->setFocus();
    }
}

void MainWindow::onTab2Changed(int index)
{
    Q_UNUSED(index);
    // Only update if the second tab widget is focused
    if (activeTabWidget() == m_tabWidget2) {
        focusCurrentEditorIn(m_tabWidget2);
        updateWindowTitle();
        updateStatusBar();
        updateMenuState();

        if (m_documentMap) {
            m_documentMap->setEditor(currentEditor());
        }
        if (m_functionListDock && m_functionListDock->isVisible()
            && m_functionList) {
            m_functionList->setEditor(currentEditor());
        }
        if (m_lspBridge) {
            m_lspBridge->onEditorChanged(currentEditor());
        }
        if (m_markdownMode) {
            m_markdownMode->setActiveEditor(currentEditor());
        }
        showPendingReloadBar();
        noteTabActivated();
        revealInFolderPane();
    }
}

void MainWindow::checkUnsplitNeeded()
{
    if (m_tabWidget2 && m_tabWidget2->count() == 0) {
        unsplit();
    }
}
