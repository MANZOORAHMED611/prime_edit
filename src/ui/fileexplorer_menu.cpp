// The folder pane's context menu and its name dialog (spec
// 2026-12-02-folder-pane-stage2, §3.1, §3.3, §3.7). The pane only asks: every
// file operation is a request to MainWindow (operationRequested), which
// collects the open documents, calls FileOps and applies the result. Nothing
// here creates, renames, moves or deletes a file (C1, test_s2_no_permanent_delete).
#include "fileexplorer.h"
#include "core/fileops.h"
#include "ui/untrustedtext.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QTreeView>
#include <QVBoxLayout>

namespace {

// A QInputDialog that refuses an invalid name in place: OK keeps it open and
// shows FileOps::validateName's reason under the field (§3.3).
class NameDialog : public QInputDialog
{
public:
    NameDialog(QWidget *parent, const QString &title, const QString &initial)
        : QInputDialog(parent)
    {
        setWindowTitle(title);
        setLabelText(tr("Name:"));
        setTextValue(initial);
        m_error = UntrustedText::plainLabel(QString(), this);
        m_error->setObjectName(QStringLiteral("nameErrorLabel"));
        m_error->setWordWrap(true);
        m_error->hide();
        connect(this, &QInputDialog::textValueChanged, m_error, &QWidget::hide);
    }

    void done(int result) override
    {
        if (result == QDialog::Accepted) {
            const FileOpResult check = FileOps::validateName(textValue());
            if (!check.ok) {
                m_error->setText(check.message);
                m_error->show();
                return;
            }
        }
        QInputDialog::done(result);
    }

protected:
    // The layout exists from the first show (QInputDialog builds it then):
    // the reason goes right under the field, and the base name of the current
    // name is selected (the part before the last '.', unless it starts with '.').
    void showEvent(QShowEvent *event) override
    {
        QInputDialog::showEvent(event);
        auto *edit = findChild<QLineEdit *>();
        auto *box = qobject_cast<QVBoxLayout *>(layout());
        if (!edit || !box) return;
        if (box->indexOf(m_error) < 0) box->insertWidget(box->indexOf(edit) + 1, m_error);
        const QString name = edit->text();
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        edit->setSelection(0, dot > 0 ? dot : name.size());
    }

private:
    QLabel *m_error = nullptr;
};

// The name the user accepted, or an empty string for Cancel.
QString askName(QWidget *parent, const QString &title, const QString &initial)
{
    NameDialog dialog(parent, title, initial);
    return dialog.exec() == QDialog::Accepted ? dialog.textValue() : QString();
}

QAction *addEntry(QMenu *menu, const QString &text, const char *name)
{
    QAction *action = menu->addAction(text);
    action->setObjectName(QLatin1String(name));
    return action;
}

} // namespace

// The item under the cursor is selected first, so the menu acts on the
// visible selection. The empty area stands for the root (§3.1).
void FileExplorer::onContextMenu(const QPoint &pos)
{
    if (m_treeView->isHidden() || m_rootPath.isEmpty())
        return;
    const QModelIndex index = m_treeView->indexAt(pos);
    if (index.isValid())
        m_treeView->setCurrentIndex(index);
    const QString path = index.isValid() ? m_model->filePath(index) : QDir::cleanPath(m_rootPath);
    const ItemKind kind = !index.isValid() ? ItemKind::Root
                          : m_model->isDir(index) ? ItemKind::Folder : ItemKind::File;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("folderPaneContextMenu"));
    addEditEntries(&menu, path, kind);
    menu.addSeparator();
    addPathEntries(&menu, path, kind);
    menu.exec(m_treeView->viewport()->mapToGlobal(pos));
}

// Open, New File, New Folder, Rename and Move to Trash. F2 and Delete are
// shown in the shortcut column only; the tree's event filter handles them.
void FileExplorer::addEditEntries(QMenu *menu, const QString &path, ItemKind kind)
{
    if (kind == ItemKind::File) {
        connect(addEntry(menu, tr("Open"), "fileOpOpen"), &QAction::triggered, this,
                [this, path]() { emit fileActivated(path, Mode::Pinned); });
    }
    // New on a file creates the item in that file's folder.
    const QString folder = kind == ItemKind::File ? QFileInfo(path).path() : path;
    connect(addEntry(menu, tr("New File..."), "fileOpNewFile"), &QAction::triggered, this,
            [this, folder]() { requestNew(Operation::NewFile, folder); });
    connect(addEntry(menu, tr("New Folder..."), "fileOpNewFolder"), &QAction::triggered, this,
            [this, folder]() { requestNew(Operation::NewFolder, folder); });
    if (kind == ItemKind::Root)
        return;  // the root is not an item: never renamed or trashed here
    connect(addEntry(menu, tr("Rename...") + QStringLiteral("\tF2"), "fileOpRename"), &QAction::triggered,
            this, [this, path]() { requestRename(path); });
    connect(addEntry(menu, tr("Move to Trash...") + QStringLiteral("\tDelete"), "fileOpTrash"),
            &QAction::triggered, this, [this, path]() { emit operationRequested(Operation::Trash, path, QString()); });
}

// Copy Path, Copy Relative Path, Open Containing Folder or Open in File
// Manager, Find in Files, and Refresh on the root (§3.7).
void FileExplorer::addPathEntries(QMenu *menu, const QString &path, ItemKind kind)
{
    connect(addEntry(menu, tr("Copy Path"), "fileOpCopyPath"), &QAction::triggered, this,
            [this, path]() { copyToClipboard(QFileInfo(path).absoluteFilePath()); });
    if (kind != ItemKind::Root) {
        const QString relative = QDir(QDir::cleanPath(m_rootPath)).relativeFilePath(path);
        connect(addEntry(menu, tr("Copy Relative Path"), "fileOpCopyRelativePath"), &QAction::triggered, this,
                [this, relative]() { copyToClipboard(relative); });
    }
    if (kind == ItemKind::File) {
        connect(addEntry(menu, tr("Open Containing Folder"), "fileOpOpenContainingFolder"), &QAction::triggered,
                this, [this, path]() { emit operationRequested(Operation::OpenContainingFolder, path, QString()); });
    } else {
        connect(addEntry(menu, tr("Open in File Manager"), "fileOpOpenInFileManager"), &QAction::triggered,
                this, [this, path]() { emit operationRequested(Operation::OpenInFileManager, path, QString()); });
    }
    const QString folder = kind == ItemKind::File ? QFileInfo(path).path() : path;
    connect(addEntry(menu, tr("Find in Files..."), "fileOpFindInFiles"), &QAction::triggered, this,
            [this, folder]() { emit operationRequested(Operation::FindInFiles, folder, QString()); });
    if (kind == ItemKind::Root) {
        connect(addEntry(menu, tr("Refresh"), "fileOpRefresh"), &QAction::triggered, this, &FileExplorer::onRefresh);
    }
}

// F2 (Rename) and Delete (Move to Trash) on the current item. False when
// there is no item, so the key does what it would otherwise do.
bool FileExplorer::handleFileOpKey(int key)
{
    const QModelIndex index = m_treeView->currentIndex();
    if (!index.isValid() || m_treeView->isHidden())
        return false;
    const QString path = m_model->filePath(index);
    if (key == Qt::Key_F2)
        requestRename(path);
    else
        emit operationRequested(Operation::Trash, path, QString());
    return true;
}

void FileExplorer::requestNew(Operation operation, const QString &folder)
{
    const QString name = askName(this, operation == Operation::NewFile ? tr("New File") : tr("New Folder"), QString());
    if (!name.isEmpty())
        emit operationRequested(operation, folder, folder + QLatin1Char('/') + name);
}

// An unchanged name is no rename at all.
void FileExplorer::requestRename(const QString &path)
{
    const QFileInfo item(path);
    const QString name = askName(this, tr("Rename"), item.fileName());
    if (!name.isEmpty() && name != item.fileName())
        emit operationRequested(Operation::Rename, path, item.path() + QLatin1Char('/') + name);
}

void FileExplorer::copyToClipboard(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}
