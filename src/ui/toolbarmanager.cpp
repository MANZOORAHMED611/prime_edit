#include "toolbarmanager.h"
#include "mainwindow.h"
#include <QStyle>
#include <QApplication>

ToolbarManager::ToolbarManager(MainWindow *mainWindow, QObject *parent)
    : QObject(parent)
    , m_mainWindow(mainWindow)
    , m_toolbar(nullptr)
{
}

// One toolbar button; a null name is a separator. Shortcuts stay on the menu
// actions: the same key on a toolbar action makes Qt's shortcut ambiguous.
struct ToolbarButtonSpec {
    const char *name;     // key for ToolbarManager::action()
    const char *text;
    const char *tooltip;
    const char *slot;     // MainWindow slot, as SLOT() spells it
    const char *icon;
    bool checkable;
    bool enabled;
};

namespace {

#define TR(text) QT_TRANSLATE_NOOP("ToolbarManager", text)

const ToolbarButtonSpec kSeparator = {nullptr, nullptr, nullptr, nullptr, nullptr, false, true};

const ToolbarButtonSpec kButtons[] = {
    // Group 1 — File
    {"new", TR("New"), TR("New File (Ctrl+N)"), SLOT(newFile()), ":/icons/toolbar/file-new.svg", false, true},
    {"open", TR("Open"), TR("Open File (Ctrl+O)"), SLOT(openFile()),
     ":/icons/toolbar/folder-open.svg", false, true},
    {"save", TR("Save"), TR("Save (Ctrl+S)"), SLOT(saveFile()),
     ":/icons/toolbar/content-save.svg", false, true},
    {"saveAll", TR("Save All"), TR("Save All (Ctrl+Shift+S)"), SLOT(saveAllFiles()),
     ":/icons/toolbar/content-save-all.svg", false, true},
    {"close", TR("Close"), TR("Close (Ctrl+W)"), SLOT(closeFile()), ":/icons/toolbar/close.svg", false, true},
    {"closeAll", TR("Close All"), TR("Close All Files"), SLOT(closeAllFiles()),
     ":/icons/toolbar/close-all.svg", false, true},
    kSeparator,
    // Group 2 — Edit
    {"cut", TR("Cut"), TR("Cut (Ctrl+X)"), SLOT(cut()), ":/icons/toolbar/content-cut.svg", false, true},
    {"copy", TR("Copy"), TR("Copy (Ctrl+C)"), SLOT(copy()), ":/icons/toolbar/content-copy.svg", false, true},
    {"paste", TR("Paste"), TR("Paste (Ctrl+V)"), SLOT(paste()),
     ":/icons/toolbar/content-paste.svg", false, true},
    {"undo", TR("Undo"), TR("Undo (Ctrl+Z)"), SLOT(undo()), ":/icons/toolbar/undo.svg", false, true},
    {"redo", TR("Redo"), TR("Redo (Ctrl+Y)"), SLOT(redo()), ":/icons/toolbar/redo.svg", false, true},
    kSeparator,
    // Group 3 — Search
    {"find", TR("Find"), TR("Find (Ctrl+F)"), SLOT(find()), ":/icons/toolbar/magnify.svg", false, true},
    {"replace", TR("Replace"), TR("Replace (Ctrl+H)"), SLOT(replace()),
     ":/icons/toolbar/find-replace.svg", false, true},
    kSeparator,
    // Group 4 — View
    {"zoomIn", TR("Zoom In"), TR("Zoom In (Ctrl++)"), SLOT(zoomIn()),
     ":/icons/toolbar/magnify-plus.svg", false, true},
    {"zoomOut", TR("Zoom Out"), TR("Zoom Out (Ctrl+-)"), SLOT(zoomOut()),
     ":/icons/toolbar/magnify-minus.svg", false, true},
    {"wordWrap", TR("Wrap"), TR("Toggle Word Wrap"), SLOT(toggleWordWrap()),
     ":/icons/toolbar/wrap.svg", true, true},
    {"showWhitespace", TR("Whitespace"), TR("Show Whitespace Characters"), SLOT(toggleWhitespace()),
     ":/icons/toolbar/keyboard-space.svg", true, true},
    {"showEOL", TR("EOL"), TR("Show End of Line"), SLOT(toggleEndOfLine()),
     ":/icons/toolbar/format-pilcrow.svg", true, true},
    {"showIndent", TR("Indent Guide"), TR("Show Indent Guides"), SLOT(toggleIndentGuide()),
     ":/icons/toolbar/format-line-weight.svg", true, true},
    kSeparator,
    // Group 5 — Macro; Stop is enabled once recording starts
    {"startRecording", TR("Record"), TR("Start Recording Macro (F9)"), SLOT(startRecordingMacro()),
     ":/icons/toolbar/record-circle.svg", false, true},
    {"stopRecording", TR("Stop"), TR("Stop Recording Macro"), SLOT(stopRecordingMacro()),
     ":/icons/toolbar/stop-circle.svg", false, false},
    {"playback", TR("Play"), TR("Play Macro (F10)"), SLOT(playbackMacro()),
     ":/icons/toolbar/play-circle.svg", false, true},
    kSeparator,
    // Group 6 — Format
    {"toggleComment", TR("Comment"), TR("Toggle Comment (Ctrl+/)"), SLOT(toggleComment()),
     ":/icons/toolbar/comment-outline.svg", false, true},
    {"increaseIndent", TR("Indent"), TR("Increase Indent (Tab)"), SLOT(increaseIndent()),
     ":/icons/toolbar/format-indent-increase.svg", false, true},
    {"decreaseIndent", TR("Outdent"), TR("Decrease Indent (Shift+Tab)"), SLOT(decreaseIndent()),
     ":/icons/toolbar/format-indent-decrease.svg", false, true},
};

#undef TR

} // namespace

void ToolbarManager::createToolbars()
{
    m_toolbar = m_mainWindow->addToolBar(tr("Main"));
    m_toolbar->setObjectName("MainToolBar");
    m_toolbar->setIconSize(QSize(24, 24));
    m_toolbar->setMovable(false);

    for (const ToolbarButtonSpec &spec : kButtons) {
        if (spec.name)
            m_toolbar->addAction(createAction(spec));
        else
            m_toolbar->addSeparator();
    }
}

QAction* ToolbarManager::createAction(const ToolbarButtonSpec &spec)
{
    QAction *action = new QAction(tr(spec.text), m_mainWindow);
    action->setToolTip(tr(spec.tooltip));

    QIcon icon(QString::fromLatin1(spec.icon));
    if (!icon.isNull()) {
        action->setIcon(icon);
    } else {
        action->setIcon(m_mainWindow->style()->standardIcon(QStyle::SP_FileIcon));
    }

    connect(action, SIGNAL(triggered()), m_mainWindow, spec.slot);
    // Only the calls the buttons need: setEnabled(true) would also mark the
    // action explicitly enabled.
    if (spec.checkable)
        action->setCheckable(true);
    if (!spec.enabled)
        action->setEnabled(false);

    m_actions[QString::fromLatin1(spec.name)] = action;
    return action;
}

QAction* ToolbarManager::action(const QString &name) const
{
    return m_actions.value(name, nullptr);
}
