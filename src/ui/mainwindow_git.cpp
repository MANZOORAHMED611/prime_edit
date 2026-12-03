// Git operations: commit, switch branch, and the status-bar branch label.
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "editor.h"
#include "gitcommitdialog.h"
#include "core/document.h"
#include "core/gitsafe.h"

#include <QDir>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QStatusBar>

namespace {

// The current file's folder; the working directory for an untitled tab.
QString gitStartDir(const Editor *editor)
{
    if (editor && editor->document() &&
        !editor->document()->filePath().isEmpty()) {
        QFileInfo fi(editor->document()->filePath());
        return fi.absolutePath();
    }
    return QDir::currentPath();
}

// Resolves the repository's top level into *topLevel with proc, which the
// caller goes on using. False, after telling the user, outside a repository.
bool gitTopLevel(QWidget *parent, QProcess &proc, const QString &dir, QString *topLevel)
{
    proc.setWorkingDirectory(dir);
    proc.start("git", {"rev-parse", "--show-toplevel"});
    proc.waitForFinished(3000);
    if (proc.exitCode() != 0) {
        QMessageBox::warning(parent, MainWindow::tr("Git"),
                             MainWindow::tr("Not inside a Git repository."));
        return false;
    }
    *topLevel = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    return true;
}

} // namespace

void MainWindow::gitCommit()
{
    QProcess proc;
    QString repoPath;
    if (!gitTopLevel(this, proc, gitStartDir(currentEditor()), &repoPath)) return;

    auto *dialog = new GitCommitDialog(repoPath, this);
    connect(dialog, &GitCommitDialog::commitCreated,
            this, [this](const QString &hash, const QString &message) {
        statusBar()->showMessage(
            tr("Committed %1: %2").arg(hash, message), 5000);
        updateGitBranch();
    });
    dialog->exec();
    dialog->deleteLater();
}

// "git checkout <name>" read a local branch named "-f" as --force and
// discarded uncommitted work. git switch (2.23+) takes only a branch after
// "--", so every listed name, even "-f", is a branch; --no-guess: only the
// local branches listed, never a new one tracking a remote.
void MainWindow::gitBranchSwitch()
{
    QProcess proc;
    QString repoPath;
    if (!gitTopLevel(this, proc, gitStartDir(currentEditor()), &repoPath)) return;

    // Get branch list
    proc.setWorkingDirectory(repoPath);
    proc.start("git", {"branch", "--list", "--format=%(refname:short)"});
    proc.waitForFinished(5000);
    QStringList branches = QString::fromUtf8(proc.readAllStandardOutput())
                               .trimmed().split('\n', Qt::SkipEmptyParts);

    if (branches.isEmpty()) {
        QMessageBox::information(this, tr("Git"),
                                 tr("No branches found."));
        return;
    }

    // Get current branch for pre-selection
    proc.start("git", {"rev-parse", "--abbrev-ref", "HEAD"});
    proc.waitForFinished(3000);
    QString currentBranch =
        QString::fromUtf8(proc.readAllStandardOutput()).trimmed();

    bool ok;
    QString selected = QInputDialog::getItem(
        this, tr("Switch Branch"), tr("Select branch:"),
        branches, branches.indexOf(currentBranch), false, &ok);

    if (!ok || selected.isEmpty() || selected == currentBranch)
        return;

    proc.start("git", {"switch", "--no-guess", "--", selected});
    proc.waitForFinished(10000);

    if (proc.exitCode() != 0) {
        QString err = QString::fromUtf8(proc.readAllStandardError());
        QMessageBox::warning(this, tr("Git"),
                             UntrustedText::richText(tr("Failed to switch branch:\n%1").arg(err)));
    } else {
        statusBar()->showMessage(
            tr("Switched to branch: %1").arg(selected), 5000);
        updateGitBranch();
    }
}

void MainWindow::updateGitBranch()
{
    if (!m_gitBranchLabel) return;

    const QString repoPath = gitStartDir(currentEditor());

    // Runs on every tab switch, so it goes through GitSafe like the gutter.
    QByteArray out;
    if (GitSafe::run(repoPath, {"rev-parse", "--abbrev-ref", "HEAD"}, &out, 3000) == 0) {
        QString branch = QString::fromUtf8(out).trimmed();
        m_gitBranchLabel->setText(branch);
        m_gitBranchLabel->setToolTip(UntrustedText::toolTip(tr("Git branch: %1").arg(branch)));
        m_gitBranchLabel->show();
    } else {
        m_gitBranchLabel->hide();
    }
}
