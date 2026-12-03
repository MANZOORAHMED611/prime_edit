#include "gitcommitdialog.h"
#include "ui/untrustedtext.h"

#include "core/gitsafe.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QFont>
#include <QFileInfo>

GitCommitDialog::GitCommitDialog(const QString &repoPath, QWidget *parent)
    : QDialog(parent)
    , m_repoPath(repoPath)
{
    setWindowTitle(tr("Git Commit"));
    setMinimumSize(700, 500);
    setupUi();
    refresh();
}

void GitCommitDialog::setupUi()
{
    auto *mainLayout = new QVBoxLayout(this);

    // Branch label
    m_branchLabel = UntrustedText::plainLabel(QString(), this);  // a branch name may hold "<"
    m_branchLabel->setStyleSheet("font-weight: bold; padding: 4px;");
    mainLayout->addWidget(m_branchLabel);

    setupFilePanes(mainLayout);
    setupMessageArea(mainLayout);
    setupButtonRow(mainLayout);
}

// Splitter: file tree with checkboxes + diff preview.
void GitCommitDialog::setupFilePanes(QBoxLayout *mainLayout)
{
    m_splitter = new QSplitter(Qt::Horizontal, this);

    m_fileTree = new QTreeWidget(this);
    m_fileTree->setHeaderLabels({tr("Status"), tr("File")});
    m_fileTree->header()->setStretchLastSection(true);
    m_fileTree->setRootIsDecorated(false);
    m_fileTree->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_fileTree, &QTreeWidget::currentItemChanged,
            this, &GitCommitDialog::onFileSelectionChanged);
    m_splitter->addWidget(m_fileTree);

    m_diffPreview = new QPlainTextEdit(this);
    m_diffPreview->setReadOnly(true);
    QFont monoFont("Monospace", 9);
    monoFont.setStyleHint(QFont::Monospace);
    m_diffPreview->setFont(monoFont);
    m_splitter->addWidget(m_diffPreview);
    m_splitter->setSizes({250, 450});

    mainLayout->addWidget(m_splitter, 1);
}

void GitCommitDialog::setupMessageArea(QBoxLayout *mainLayout)
{
    auto *msgLayout = new QVBoxLayout;
    auto *msgHeader = new QHBoxLayout;
    msgHeader->addWidget(new QLabel(tr("Commit Message:"), this));
    m_charCount = new QLabel("0", this);
    m_charCount->setStyleSheet("color: gray;");
    msgHeader->addStretch();
    msgHeader->addWidget(m_charCount);
    msgLayout->addLayout(msgHeader);

    m_commitMessage = new QTextEdit(this);
    m_commitMessage->setMaximumHeight(100);
    m_commitMessage->setPlaceholderText(
        tr("Enter commit message..."));
    connect(m_commitMessage, &QTextEdit::textChanged, this, [this]() {
        int len = m_commitMessage->toPlainText().length();
        m_charCount->setText(QString::number(len));
        // Warn if first line exceeds 72 chars
        QString firstLine = m_commitMessage->toPlainText()
                                .split('\n').first();
        if (firstLine.length() > 72) {
            m_charCount->setStyleSheet("color: orange; font-weight: bold;");
        } else {
            m_charCount->setStyleSheet("color: gray;");
        }
    });
    msgLayout->addWidget(m_commitMessage);
    mainLayout->addLayout(msgLayout);
}

// Bottom row: amend checkbox + buttons.
void GitCommitDialog::setupButtonRow(QBoxLayout *mainLayout)
{
    auto *bottomLayout = new QHBoxLayout;
    m_amendCheck = new QCheckBox(tr("Amend last commit"), this);
    connect(m_amendCheck, &QCheckBox::toggled,
            this, &GitCommitDialog::onAmendToggled);
    bottomLayout->addWidget(m_amendCheck);
    bottomLayout->addStretch();

    m_cancelButton = new QPushButton(tr("Cancel"), this);
    connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    bottomLayout->addWidget(m_cancelButton);

    m_commitButton = new QPushButton(tr("Commit"), this);
    m_commitButton->setDefault(true);
    connect(m_commitButton, &QPushButton::clicked,
            this, &GitCommitDialog::onCommitClicked);
    bottomLayout->addWidget(m_commitButton);

    mainLayout->addLayout(bottomLayout);
}

void GitCommitDialog::refresh()
{
    loadBranchName();
    loadFileList();
}

void GitCommitDialog::loadBranchName()
{
    QString branch = runGit({"rev-parse", "--abbrev-ref", "HEAD"}).trimmed();
    m_branchLabel->setText(tr("Branch: %1").arg(branch));
}

namespace {

// The status column for one "git status --porcelain" entry, and whether the
// entry is staged (it starts checked). A rename's path becomes the new name.
QString describeStatus(QChar indexStatus, QChar workStatus, QString *filePath, bool *staged)
{
    *staged = true;
    if (indexStatus == 'A')
        return GitCommitDialog::tr("Added");
    if (indexStatus == 'M')
        return GitCommitDialog::tr("Modified (staged)");
    if (indexStatus == 'D')
        return GitCommitDialog::tr("Deleted (staged)");
    if (indexStatus == 'R') {
        // Renamed entries use "old -> new" format; extract the new name
        int arrowIdx = filePath->indexOf(" -> ");
        if (arrowIdx >= 0) {
            *filePath = filePath->mid(arrowIdx + 4);
        }
        return GitCommitDialog::tr("Renamed");
    }
    *staged = false;
    if (workStatus == 'M')
        return GitCommitDialog::tr("Modified");
    if (workStatus == 'D')
        return GitCommitDialog::tr("Deleted");
    if (indexStatus == '?' && workStatus == '?')
        return GitCommitDialog::tr("Untracked");
    return QString(indexStatus) + QString(workStatus);
}

} // namespace

void GitCommitDialog::loadFileList()
{
    m_fileTree->clear();

    // Get status -- porcelain for easy parsing
    QString status = runInspectingGit({"status", "--porcelain", "-unormal"});
    const QStringList lines = status.split('\n', Qt::SkipEmptyParts);

    for (const QString &line : lines) {
        if (line.length() < 4) continue;

        QString filePath = line.mid(3).trimmed();
        bool staged = false;
        const QString statusText = describeStatus(line.at(0), line.at(1), &filePath, &staged);

        auto *item = new QTreeWidgetItem(m_fileTree);
        item->setCheckState(0, staged ? Qt::Checked : Qt::Unchecked);
        item->setText(0, statusText);
        item->setText(1, filePath);
        item->setData(0, Qt::UserRole, staged);
        item->setData(1, Qt::UserRole, filePath);
    }
}

void GitCommitDialog::onFileSelectionChanged()
{
    QTreeWidgetItem *item = m_fileTree->currentItem();
    if (!item) return;

    QString filePath = item->data(1, Qt::UserRole).toString();
    bool staged = item->checkState(0) == Qt::Checked;
    showDiffForFile(filePath, staged);
}

void GitCommitDialog::showDiffForFile(const QString &filePath, bool staged)
{
    // No external diff, diff driver or textconv: the repository names those.
    const QStringList diff0 = {"diff", "--no-color", "--no-ext-diff", "--no-textconv"};
    QStringList args = diff0;
    if (staged) args << "--cached";
    args << "HEAD" << "--" << filePath;

    QString diff = runInspectingGit(args);
    if (diff.isEmpty()) {
        // Try without HEAD for untracked files. "--" first: an untracked file
        // named "--output=README.md" is a path, never an option.
        diff = runInspectingGit(diff0 + QStringList{"--no-index", "--", "/dev/null", filePath});
    }
    m_diffPreview->setPlainText(diff);
}

void GitCommitDialog::onAmendToggled(bool checked)
{
    if (checked) {
        // Pre-fill with last commit message
        QString lastMsg = runGit({"log", "-1", "--format=%B"}).trimmed();
        m_commitMessage->setText(lastMsg);
    }
}

void GitCommitDialog::onCommitClicked()
{
    QString message = m_commitMessage->toPlainText().trimmed();
    if (message.isEmpty()) {
        QMessageBox::warning(this, tr("Commit"),
                             tr("Commit message cannot be empty."));
        return;
    }

    // Stage checked files, unstage unchecked files
    for (int i = 0; i < m_fileTree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_fileTree->topLevelItem(i);
        QString filePath = item->data(1, Qt::UserRole).toString();
        if (item->checkState(0) == Qt::Checked) {
            runGit({"add", "--", filePath});
        } else {
            // Reset if it was staged
            bool wasStagedOriginally = item->data(0, Qt::UserRole).toBool();
            if (wasStagedOriginally) {
                runGit({"reset", "HEAD", "--", filePath});
            }
        }
    }

    // Check if there are staged changes
    QString stagedCheck = runGit({"diff", "--cached", "--name-only"});
    if (stagedCheck.trimmed().isEmpty() && !m_amendCheck->isChecked()) {
        QMessageBox::warning(this, tr("Commit"),
                             tr("No files staged for commit."));
        return;
    }

    // Commit
    QStringList commitArgs = {"commit", "-m", message};
    if (m_amendCheck->isChecked()) {
        commitArgs << "--amend";
    }

    QString result = runGit(commitArgs);

    // Get the new commit hash
    QString hash = runGit({"rev-parse", "--short", "HEAD"}).trimmed();

    emit commitCreated(hash, message);
    accept();
}

// Staging and committing are the user running git: their hooks and filters run
// as they would on the command line.
QString GitCommitDialog::runGit(const QStringList &args) const
{
    QProcess proc;
    proc.setWorkingDirectory(m_repoPath);
    proc.start("git", args);
    proc.waitForFinished(10000);
    return QString::fromUtf8(proc.readAllStandardOutput());
}

// The status listing and the diff preview run when the dialog merely opens or
// an entry is clicked, so like the gutter they go through GitSafe: no
// fsmonitor, no hooks, no filter the repository defines. Empty when those
// filters cannot be switched off.
QString GitCommitDialog::runInspectingGit(const QStringList &args) const
{
    bool overridable = false;
    const QStringList noFilters = GitSafe::filterOverrides(m_repoPath, &overridable);
    if (!overridable) return QString();
    QByteArray out;
    GitSafe::run(m_repoPath, noFilters + args, &out, 10000);
    return QString::fromUtf8(out);
}
