// MainWindow: untitled names and the tabs that hold them.
#include "mainwindow.h"
#include "editor.h"
#include "lspbridge.h"
#include "tabwidget.h"
#include "core/document.h"
#include "core/documentmanager.h"
#include "core/textcodec.h"
#include "utils/settings.h"

#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>

namespace {

// N when name is exactly the translated "Untitled N" with N >= 1, else 0.
int untitledNumber(const QString &name)
{
    const QStringList parts = MainWindow::tr("Untitled %1").split(QStringLiteral("%1"));
    if (parts.size() != 2)
        return 0;
    const QRegularExpression pattern(QStringLiteral("^%1([1-9][0-9]{0,8})%2$")
                                         .arg(QRegularExpression::escape(parts.at(0)),
                                              QRegularExpression::escape(parts.at(1))));
    const QRegularExpressionMatch match = pattern.match(name);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

} // namespace

bool MainWindow::isUntitledNameFree(const QString &name) const
{
    for (const Editor *editor : allEditors()) {
        const Document *doc = editor->document();
        if (doc && doc->isUntitled() && doc->untitledName() == name)
            return false;
    }
    return true;
}

// The lowest number no open untitled document uses, as Notepad++ numbers its
// "new N" tabs, so names stay unique however tabs were closed or restored.
QString MainWindow::nextUntitledName() const
{
    QSet<int> used;
    for (const Editor *editor : allEditors()) {
        const Document *doc = editor->document();
        if (doc && doc->isUntitled())
            used.insert(untitledNumber(doc->untitledName()));
    }
    int n = 1;
    while (used.contains(n))
        ++n;
    return tr("Untitled %1").arg(n);
}

Editor *MainWindow::newUntitledFile(const QString &preferredName, TabWidget *pane)
{
    TabWidget *tw = pane ? pane : m_tabWidget;
    const QString name = untitledNumber(preferredName) > 0 && isUntitledNameFree(preferredName)
        ? preferredName : nextUntitledName();
    Document *doc = DocumentManager::instance().createDocument();
    doc->setUntitledName(name);
    // Preferences > New Document > Encoding (files.encoding), as in Notepad++;
    // an unknown or empty name gives UTF-8. A restored draft sets its own.
    const QString encoding = TextCodec::canonicalName(Settings::instance().defaultEncoding());
    doc->setInitialEncoding(encoding.isEmpty() ? QStringLiteral("UTF-8") : encoding);
    Editor *editor = createEditor(doc);

    const int index = tw->addTab(editor, name);
    tw->setTabIcon(index, TabBar::iconForFile(QString()));
    tw->setCurrentIndex(index);
    focusCurrentEditorIn(tw);

    if (m_lspBridge) m_lspBridge->onEditorOpened(editor);

    updateWindowTitle();
    return editor;
}

// Closes the tabs of one pane that scope selects around anchor, in tab order.
// The first Cancel (or failed save) stops the whole operation and leaves the
// rest open, as Notepad++ does; Discard goes on to the next tab.
bool MainWindow::closeTabsInPane(TabWidget *tw, int anchor, CloseScope scope)
{
    if (!tw)
        return false;
    QList<QPointer<Editor>> targets;
    for (int i = 0; i < tw->count(); ++i) {
        const bool selected = scope == CloseScope::All
            || (scope == CloseScope::Others && i != anchor)
            || (scope == CloseScope::Left && i < anchor)
            || (scope == CloseScope::Right && i > anchor);
        if (auto *editor = qobject_cast<Editor *>(tw->widget(i)); selected && editor)
            targets.append(editor);
    }
    const QPointer<TabWidget> pane(tw);
    for (const QPointer<Editor> &editor : targets) {
        if (!pane || !editor)
            continue;
        const int index = pane->indexOf(editor);
        if (index >= 0 && !closeTab(pane, index))
            return false;
    }
    return true;
}

// The tab menu of either pane acts on that pane, whichever has focus.
void MainWindow::connectBulkClose(TabWidget *tw)
{
    connect(tw, &TabWidget::closeOthersRequested, this,
            [this, tw](int index) { closeTabsInPane(tw, index, CloseScope::Others); });
    connect(tw, &TabWidget::closeToLeftRequested, this,
            [this, tw](int index) { closeTabsInPane(tw, index, CloseScope::Left); });
    connect(tw, &TabWidget::closeToRightRequested, this,
            [this, tw](int index) { closeTabsInPane(tw, index, CloseScope::Right); });
    connect(tw, &TabWidget::closeAllRequested, this,
            [this, tw]() { closeTabsInPane(tw, 0, CloseScope::All); });
}

// Untouched since New: untitled, unmodified, empty, with no undo or redo
// history and no draft or original path attached.
bool MainWindow::isPristineUntitled(const Editor *editor) const
{
    const Document *doc = editor ? editor->document() : nullptr;
    return doc && doc->isUntitled() && !doc->isModified() && editor->isEmpty()
        && !editor->canUndo() && !editor->canRedo()
        && doc->property("originalFilePath").toString().isEmpty();
}

// The window's only tab when it is pristine (Notepad++ replaces such a "new 1"
// when a file is opened); null when there are other tabs or a second view.
Editor *MainWindow::solePristineUntitled() const
{
    if (m_tabWidget2 || m_tabWidget->count() != 1)
        return nullptr;
    auto *editor = qobject_cast<Editor *>(m_tabWidget->widget(0));
    return isPristineUntitled(editor) ? editor : nullptr;
}

Editor *MainWindow::untitledTabForDraft(const QString &preferredName)
{
    Editor *editor = solePristineUntitled();
    if (!editor)
        return newUntitledFile(preferredName);
    if (untitledNumber(preferredName) > 0)
        editor->document()->setUntitledName(preferredName);  // the only document
    updateTabTextForDocument(editor->document());
    updateWindowTitle();
    return editor;
}

void MainWindow::setupWindowMenu()
{
    m_windowMenu = menuBar()->addMenu(tr("&Window"));
    // Tab names change without a tab change (an edit adds "*"), so the list is
    // rebuilt each time the menu opens, and only then: a rebuild on a tab
    // change would delete the item whose triggered() made that change.
    connect(m_windowMenu, &QMenu::aboutToShow, this, &MainWindow::updateWindowMenu);
    updateWindowMenu();
}
