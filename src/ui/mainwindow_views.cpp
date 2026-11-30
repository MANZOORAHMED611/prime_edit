// MainWindow: the panels that follow the active tab, and the notices that name
// a read-only view's kind. Spec 2026-11-28-scintilla-migration.md, 3.5.2,
// 3.5.3, 3.8.3 and amendment A2.
#include "mainwindow.h"
#include "documentmap.h"
#include "editor.h"
#include "functionlist.h"
#include "lspbridge.h"
#include "markdownmode.h"
#include "core/document.h"
#include "utils/settings.h"

#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QMenu>

void MainWindow::onTabChanged(int index)
{
    Q_UNUSED(index);
    updateWindowTitle();
    updateStatusBar();
    updateMenuState();

    if (m_documentMap) {
        m_documentMap->setEditor(currentEditor());
    }

    if (m_functionListDock && m_functionListDock->isVisible() && m_functionList) {
        m_functionList->setEditor(currentEditor());
    }

    if (m_lspBridge) {
        m_lspBridge->onEditorChanged(currentEditor());
    }

    if (m_markdownMode) {
        m_markdownMode->setActiveEditor(currentEditor());
    }

    updateGitBranch();
    showPendingReloadBar();
}

// View > Document Map and View > Function List (review R2, R9). The map's
// item keeps the preference in step, so Preferences never contradicts the
// dock. Tab changes refresh the Function List only while it is visible, so
// becoming visible must fill it for the current file.
void MainWindow::setupPanelMenuItems()
{
    QAction *documentMapAction = m_viewMenu->addAction(tr("Document &Map"));
    documentMapAction->setCheckable(true);
    documentMapAction->setChecked(Settings::instance().showMinimap());
    connect(documentMapAction, &QAction::toggled, m_documentMapDock, &QDockWidget::setVisible);
    connect(documentMapAction, &QAction::toggled, this, [](bool on) { Settings::instance().setShowMinimap(on); });
    connect(m_documentMapDock, &QDockWidget::visibilityChanged, documentMapAction, &QAction::setChecked);

    QAction *functionListAction = m_functionListDock->toggleViewAction();
    functionListAction->setText(tr("Functio&n List"));
    m_viewMenu->addAction(functionListAction);
    connect(m_functionListDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible) m_functionList->setEditor(currentEditor());
    });
}

// The open notice, by view kind (A2): a LargeView holds the whole file, so it
// says read-only and never "part of"; a LongLineView says its lines were
// wrapped; only a Preview says part of the file is loaded.
QString MainWindow::partialViewNotice(const Document *doc) const
{
    const qint64 mib = QFileInfo(doc->filePath()).size() / (1024 * 1024);
    switch (doc->viewKind()) {
    case ViewKind::LargeView:
        return tr("'%1' is large (%2 MB). It is shown whole, read-only: "
                  "saving and encoding or line-ending changes are disabled.")
            .arg(doc->displayName()).arg(mib);
    case ViewKind::LongLineView:
        return tr("'%1' has lines too long to edit. It is shown read-only, with long lines "
                  "wrapped every 4,096 bytes; copied text contains those breaks.")
            .arg(doc->displayName());
    case ViewKind::Preview:
    case ViewKind::Editable:
        break;
    }
    return tr("'%1' is large (%2 MB), so only part of it is loaded. It is read-only: "
              "saving and encoding or line-ending changes are disabled.")
        .arg(doc->displayName()).arg(mib);
}

// The start of a save or conversion refusal for a read-only view, by kind.
QString MainWindow::partialViewReason(const Document *doc) const
{
    switch (doc->viewKind()) {
    case ViewKind::LargeView:
        return tr("'%1' is large, so it is open read-only").arg(doc->displayName());
    case ViewKind::LongLineView:
        return tr("'%1' has lines too long to edit, so it is open read-only").arg(doc->displayName());
    case ViewKind::Preview:
    case ViewKind::Editable:
        break;
    }
    return tr("Only part of '%1' is loaded").arg(doc->displayName());
}
