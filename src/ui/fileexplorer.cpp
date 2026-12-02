#include "fileexplorer.h"
#include "ui/theme.h"
#include "ui/untrustedtext.h"
#include "gitstatusdelegate.h"
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTimer>

FileExplorer::FileExplorer(QWidget *parent)
    : QWidget(parent)
{
    setupUi();
    setupGitStatus();
    setupReveal();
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
    m_treeView->installEventFilter(this);
    // Stage 2 §3.1: the file-operation menu (fileexplorer_menu.cpp).
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_treeView, &QWidget::customContextMenuRequested, this, &FileExplorer::onContextMenu);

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
    m_revealPath.clear();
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
    m_revealPath.clear();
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
    if (isUnderRoot(QDir::cleanPath(path)))
        m_gitRefreshTimer->start();
}

// A cleanPath prefix test on whole components: "repo2/a" is not under "repo".
bool FileExplorer::isUnderRoot(const QString &cleanPath) const
{
    if (m_rootPath.isEmpty())
        return false;
    const QString root = QDir::cleanPath(m_rootPath);
    const QString prefix = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
    return cleanPath.startsWith(prefix);
}

// Whether the tree shows the file: no dot file or dot folder on the way down
// from the root (the model has no QDir::Hidden), and a name the filter keeps.
// QFileSystemModel::index() would add a filtered-out file back, so this is
// tested before it is called.
bool FileExplorer::isListed(const QString &cleanPath) const
{
    const QString root = QDir::cleanPath(m_rootPath);
    const QStringList parts = cleanPath.mid(root.length()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        if (part.startsWith(QLatin1Char('.'))) return false;
    }
    const QStringList filters = m_model->nameFilters();
    return filters.isEmpty() || QDir::match(filters, QFileInfo(cleanPath).fileName());
}

// A listing reaches the model as rows, then directoryLoaded, and only then
// the model's delayed sort (QFileSystemModel, Qt 6.2.4), which can move the
// row again. So a pending reveal runs again on the listing of each folder
// above the file and on each sort. It stops following for good once the user
// acts on the tree: moving the selection, scrolling, or expanding or
// collapsing a folder (Collapse All emits collapsed for each folder, Qt
// 6.2.4); and on the next reveal or root.
void FileExplorer::setupReveal()
{
    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString &dir) {
        const QString prefix = dir.endsWith(QLatin1Char('/')) ? dir : dir + QLatin1Char('/');
        if (!m_revealPath.isEmpty() && m_revealPath.startsWith(prefix)) revealNow();
    });
    connect(m_model, &QAbstractItemModel::layoutChanged, this, [this]() {
        if (!m_revealPath.isEmpty()) revealNow();
    });
    connect(m_treeView->selectionModel(), &QItemSelectionModel::currentChanged, this, [this]() {
        if (!m_revealing) m_revealPath.clear();
    });
    connect(m_treeView->verticalScrollBar(), &QAbstractSlider::actionTriggered, this,
            [this]() { m_revealPath.clear(); });  // only a user's scroll triggers an action
    const auto userToggled = [this]() {
        if (!m_revealing) m_revealPath.clear();
    };
    connect(m_treeView, &QTreeView::expanded, this, userToggled);
    connect(m_treeView, &QTreeView::collapsed, this, userToggled);
}

void FileExplorer::revealPath(const QString &path)
{
    const QString file = QDir::cleanPath(path);
    if (m_treeView->isHidden() || !isUnderRoot(file) || !isListed(file))
        return;
    m_revealPath = file;
    revealNow();
}

// setCurrentIndex emits neither clicked nor doubleClicked, so nothing opens.
void FileExplorer::revealNow()
{
    const QModelIndex index = m_model->index(m_revealPath);
    if (!index.isValid())
        return;
    m_revealing = true;
    for (QModelIndex up = index.parent(); up.isValid() && up != m_treeView->rootIndex(); up = up.parent())
        m_treeView->expand(up);
    m_treeView->setCurrentIndex(index);
    m_treeView->scrollTo(index, QAbstractItemView::EnsureVisible);
    m_revealing = false;
}

void FileExplorer::focusTree()
{
    m_treeView->setFocus(Qt::OtherFocusReason);
}

// Stage 2 §3.1 (R1-6): F2 and Delete belong to the tree while it has focus.
// Accepting their ShortcutOverride keeps the window's F2 (Rename Symbol) from
// firing, and the KeyPress that follows runs Rename or Move to Trash. A
// QAction F2 would be ambiguous with that shortcut, so neither would fire.
bool FileExplorer::eventFilter(QObject *watched, QEvent *event)
{
    const bool override = event->type() == QEvent::ShortcutOverride;
    if (watched == m_treeView && (override || event->type() == QEvent::KeyPress)) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        const bool ours = keyEvent->modifiers() == Qt::NoModifier
                          && (keyEvent->key() == Qt::Key_F2 || keyEvent->key() == Qt::Key_Delete);
        if (ours && override) {
            event->accept();
            return true;
        }
        if (ours && handleFileOpKey(keyEvent->key()))
            return true;
    }
    if (watched == m_treeView && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        const QModelIndex index = m_treeView->currentIndex();
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && index.isValid() && !m_model->isDir(index)) {
            emit fileActivated(m_model->filePath(index), Mode::Pinned);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

bool FileExplorer::showChangedItem(const QString &path, bool expand)
{
    const QString clean = QDir::cleanPath(path);
    if (m_treeView->isHidden() || !isUnderRoot(clean) || !isListed(clean))
        return false;
    revealPath(clean);
    if (expand) m_treeView->expand(m_model->index(clean));
    return true;
}

void FileExplorer::refreshGitMarkers()
{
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
        "QTreeView { background-color: %1; color: %2; border: none;"
        " selection-background-color: %3; selection-color: %4; }"
        "QTreeView::item:selected, QTreeView::branch:selected { background-color: %3; color: %4; }"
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
