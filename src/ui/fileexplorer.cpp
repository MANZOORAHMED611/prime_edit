#include "fileexplorer.h"
#include "ui/theme.h"
#include "ui/untrustedtext.h"
#include "gitstatusdelegate.h"
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QTimer>

FileExplorer::FileExplorer(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    setupGitStatus();
    updatePathLabel();  // no root until the window sets one

    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, &FileExplorer::applyTheme);
    connect(&ThemeManager::instance(), &ThemeManager::themesChanged, this, &FileExplorer::applyTheme);
    applyTheme();
}

FileExplorer::~FileExplorer()
{
}

// Git status is read on a pool thread; its result lands here, on the UI
// thread, and is dropped if a newer update started meanwhile.
void FileExplorer::setupGitStatus()
{
    m_gitWatcher = new QFutureWatcher<GitStatusResult>(this);
    connect(m_gitWatcher, &QFutureWatcherBase::finished, this, [this] {
        // A finish for a future the watcher no longer watches must not reach
        // result(), which would block until the running read ends.
        if (!m_gitWatcher->isFinished())
            return;
        m_gitDelegate->applyResult(m_gitWatcher->result());
    });
    connect(m_gitDelegate, &GitStatusDelegate::statusesChanged, m_treeView->viewport(),
            QOverload<>::of(&QWidget::update));

    m_gitRefreshTimer = new QTimer(this);
    m_gitRefreshTimer->setSingleShot(true);
    m_gitRefreshTimer->setInterval(500);
    connect(m_gitRefreshTimer, &QTimer::timeout, this, [this] {
        if (QFileInfo(m_rootPath).isDir())
            m_gitDelegate->updateFromRepository(m_rootPath, m_gitWatcher);
    });
}

void FileExplorer::setupUi()
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    setupButtons(layout);

    // Path label
    m_pathLabel = UntrustedText::plainLabel(QString(), this);  // a folder path
    m_pathLabel->setObjectName(QStringLiteral("folderPathLabel"));
    m_pathLabel->setWordWrap(true);
    layout->addWidget(m_pathLabel);

    // Filter
    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText(tr("Filter files..."));
    m_filterEdit->setClearButtonEnabled(true);
    connect(m_filterEdit, &QLineEdit::textChanged, this, &FileExplorer::onFilterChanged);
    layout->addWidget(m_filterEdit);

    setupTree(layout);
    connect(m_collapseAllBtn, &QToolButton::clicked, m_treeView, &QTreeView::collapseAll);

    setLayout(layout);
}

// The tree of the root, hidden until a root that exists is set.
void FileExplorer::setupTree(QVBoxLayout *layout)
{
    // Tree view
    m_model = new QFileSystemModel(this);
    m_model->setRootPath("");
    m_model->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);

    m_treeView = new QTreeView(this);
    m_treeView->setModel(m_model);
    m_treeView->setAnimated(true);
    m_treeView->setIndentation(20);
    m_treeView->setSortingEnabled(true);
    m_treeView->sortByColumn(0, Qt::AscendingOrder);
    // A single click expands a folder (onItemClicked); a double-click on one
    // must not toggle it a second time.
    m_treeView->setExpandsOnDoubleClick(false);

    // Set Git status delegate
    m_gitDelegate = new GitStatusDelegate(this);
    m_treeView->setItemDelegate(m_gitDelegate);

    // Hide columns except name
    m_treeView->hideColumn(1); // Size
    m_treeView->hideColumn(2); // Type
    m_treeView->hideColumn(3); // Date Modified

    m_treeView->header()->hide();
    m_treeView->setHeaderHidden(true);
    m_treeView->hide();  // shown once a root that exists is set

    connect(m_treeView, &QTreeView::doubleClicked, this, &FileExplorer::onItemDoubleClicked);
    connect(m_treeView, &QTreeView::clicked, this, &FileExplorer::onItemClicked);

    layout->addWidget(m_treeView, 1);
}

// Open Folder, Refresh and Collapse All, drawn with the toolbar's icon set.
// There is no Go Up: the root is fixed (spec §3.1).
void FileExplorer::setupButtons(QVBoxLayout *layout)
{
    QHBoxLayout *row = new QHBoxLayout();
    row->setContentsMargins(4, 4, 4, 4);
    row->setSpacing(2);

    m_openFolderBtn = addButton(row, QStringLiteral(":/icons/toolbar/folder-open.svg"), tr("Open Folder"));
    connect(m_openFolderBtn, &QToolButton::clicked, this, &FileExplorer::openFolderRequested);
    m_refreshBtn = addButton(row, QStringLiteral(":/icons/toolbar/refresh.svg"), tr("Refresh"));
    connect(m_refreshBtn, &QToolButton::clicked, this, &FileExplorer::onRefresh);
    m_collapseAllBtn = addButton(row, QStringLiteral(":/icons/toolbar/unfold-less.svg"), tr("Collapse All"));
    row->addStretch();

    layout->addLayout(row);
}

QToolButton *FileExplorer::addButton(QHBoxLayout *row, const QString &icon, const QString &toolTip)
{
    QToolButton *button = new QToolButton(this);
    button->setIcon(QIcon(icon));
    button->setIconSize(QSize(18, 18));
    button->setAutoRaise(true);
    button->setToolTip(toolTip);
    button->setAccessibleName(toolTip);
    row->addWidget(button);
    return button;
}

void FileExplorer::setRootPath(const QString &path)
{
    m_rootPath = path;
    const bool exists = QFileInfo(path).isDir();
    if (exists) {
        QModelIndex index = m_model->setRootPath(path);
        m_treeView->setRootIndex(index);
    }
    m_treeView->setVisible(exists);
    updatePathLabel();

    // Update Git status indicators. A root that is not a folder starts no
    // read, and drops the markers and any read still running.
    m_gitDelegate->updateFromRepository(exists ? path : QString(), m_gitWatcher);

    emit rootPathChanged(path);
}

void FileExplorer::clearRoot()
{
    m_rootPath.clear();
    m_treeView->hide();
    m_gitRefreshTimer->stop();
    // Also outdates a read still running, so its result is dropped.
    m_gitDelegate->updateFromRepository(QString(), m_gitWatcher);
    updatePathLabel();
    emit rootPathChanged(QString());
}

QString FileExplorer::rootPath() const
{
    return m_rootPath;
}

void FileExplorer::noteFileSaved(const QString &path)
{
    if (m_rootPath.isEmpty())
        return;
    const QString root = QDir::cleanPath(m_rootPath);
    const QString prefix = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
    if (QDir::cleanPath(path).startsWith(prefix))  // whole components: not "repo2" for "repo"
        m_gitRefreshTimer->start();
}

void FileExplorer::setFilter(const QString &filter)
{
    m_filterEdit->setText(filter);
}

// A double-click on a file opens it pinned; on a folder it does nothing more
// than its clicks did, and never changes the root.
void FileExplorer::onItemDoubleClicked(const QModelIndex &index)
{
    if (!m_model->isDir(index)) {
        emit fileActivated(m_model->filePath(index), Mode::Pinned);
    }
}

// A single click expands or collapses a folder, and opens a file.
void FileExplorer::onItemClicked(const QModelIndex &index)
{
    if (m_model->isDir(index)) {
        m_treeView->setExpanded(index, !m_treeView->isExpanded(index));
        return;
    }
    emit fileActivated(m_model->filePath(index), Mode::Preview);
}

void FileExplorer::onRefresh()
{
    if (m_rootPath.isEmpty()) {
        return;
    }
    if (m_treeView->isHidden()) {  // "Folder not found": look for it again
        setRootPath(m_rootPath);
        return;
    }
    // Re-set root path to refresh
    QString path = m_rootPath;
    m_model->setRootPath("");
    m_model->setRootPath(path);
    m_treeView->setRootIndex(m_model->index(path));

    // Refresh Git status
    m_gitDelegate->updateFromRepository(path, m_gitWatcher);
}

void FileExplorer::onFilterChanged(const QString &text)
{
    if (text.isEmpty()) {
        m_model->setNameFilters(QStringList());
        m_model->setNameFilterDisables(false);
    } else {
        QStringList filters;
        filters << "*" + text + "*";
        m_model->setNameFilters(filters);
        m_model->setNameFilterDisables(false);
    }
}

// The current theme's colours (§3.6), re-applied on every theme switch and
// whenever the theme list changes.
void FileExplorer::applyTheme()
{
    const Theme theme = ThemeManager::instance().currentTheme();
    setStyleSheet(QStringLiteral(
        "QTreeView { background-color: %1; color: %2; border: none; }"
        "QTreeView::item:selected { background-color: %3; color: %4; }"
        "QLineEdit { background-color: %1; color: %2; border: 1px solid %5; padding: 2px; }"
        "QLabel#folderPathLabel { padding: 4px; background-color: %6; color: %7; }")
        .arg(theme.background.name(), theme.foreground.name(), theme.selectionBackground.name(),
             theme.selectionForeground.name(), theme.borderColor.name(),
             theme.toolbarBackground.name(), theme.menuForeground.name()));
}

void FileExplorer::updatePathLabel()
{
    if (m_rootPath.isEmpty()) {
        m_pathLabel->setText(tr("No folder open"));
        m_pathLabel->setToolTip(QString());
        return;
    }
    if (!QFileInfo(m_rootPath).isDir()) {
        m_pathLabel->setText(tr("Folder not found: %1").arg(m_rootPath));
        m_pathLabel->setToolTip(UntrustedText::toolTip(m_rootPath));
        return;
    }
    QString displayPath = m_rootPath;
    // Shorten home path
    const QString home = QDir::homePath();
    if (displayPath == home || displayPath.startsWith(home + QLatin1Char('/'))) {
        displayPath = "~" + displayPath.mid(home.length());
    }
    m_pathLabel->setText(displayPath);
    m_pathLabel->setToolTip(UntrustedText::toolTip(m_rootPath));
}
