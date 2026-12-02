// E1 suite, items 2-4 (see test_e1_security.h): git argument injection and
// repository-controlled commands in the user-started git actions.
#include "test_e1_security.h"

#include "ui/gitcommitdialog.h"
#include "ui/mainwindow.h"

#include <QDir>
#include <QInputDialog>
#include <QPlainTextEdit>
#include <QProcess>
#include <QTimer>
#include <QTreeWidget>

namespace e1 {

int sh(const QString &dir, const QString &script)
{
    QProcess proc;
    proc.setWorkingDirectory(dir);
    proc.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    proc.start(QStringLiteral("sh"), {QStringLiteral("-c"), script});
    if (!proc.waitForFinished(20000) || proc.exitStatus() != QProcess::NormalExit)
        return -1;
    return proc.exitCode();
}

} // namespace e1

namespace {

const char kCommit[] = "git -c user.email=a@b -c user.name=a commit -q -m init";

QTreeWidgetItem *entryNamed(QTreeWidget *tree, const QString &name)
{
    for (int i = 0; i < tree->topLevelItemCount(); ++i)
        if (tree->topLevelItem(i)->text(1) == name)
            return tree->topLevelItem(i);
    return nullptr;
}

// Picks `branch` in the Switch Branch picker as soon as it opens.
void answerBranchPicker(const QString &branch, QTimer *timer)
{
    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (auto *dialog = qobject_cast<QInputDialog *>(top); dialog && dialog->isVisible()) {
            timer->stop();
            dialog->setTextValue(branch);
            dialog->accept();
        }
    }
}

} // namespace

// Item 2: an untracked file named like a diff option. Clicking its entry
// shows its diff; it must not become "--output=README.md".
void TestE1Security::commitDialogDiffCannotBeTurnedIntoAnOption()
{
    regression::TempDir tmp;
    const QString repo = tmp.path() + QStringLiteral("/r1");
    QVERIFY(QDir().mkpath(repo));
    QCOMPARE(e1::sh(repo, QStringLiteral("git init -q . && printf 'precious data\\n' > README.md && "
                                         "git add README.md && %1 && printf 'x\\n' > ./--output=README.md")
                              .arg(QLatin1String(kCommit))), 0);
    GitCommitDialog dialog(repo);
    auto *tree = dialog.findChild<QTreeWidget *>();
    QTreeWidgetItem *entry = entryNamed(tree, QStringLiteral("--output=README.md"));
    QVERIFY(entry);
    tree->setCurrentItem(entry);
    QCOMPARE(regression::readBytes(repo + QStringLiteral("/README.md")), QByteArray("precious data\n"));
    const QString preview = dialog.findChild<QPlainTextEdit *>()->toPlainText();
    QVERIFY2(preview.contains(QStringLiteral("+x")), qPrintable(preview));
}

// Item 3: a local branch named "-f" (refs/heads/-f is a valid ref). Switching
// to it must keep the uncommitted change, as switching to any branch does.
void TestE1Security::branchSwitchCannotBeTurnedIntoAnOption()
{
    regression::TempDir tmp;
    const QString repo = tmp.path() + QStringLiteral("/r2");
    QVERIFY(QDir().mkpath(repo));
    QCOMPARE(e1::sh(repo, QStringLiteral("git init -q . && printf 'v1\\n' > work.txt && git add work.txt && "
                                         "%1 && git rev-parse HEAD > .git/refs/heads/-f && "
                                         "printf 'uncommitted work\\n' >> work.txt")
                              .arg(QLatin1String(kCommit))), 0);
    MainWindow window;
    QString error;
    QVERIFY2(window.openFileQuietly(repo + QStringLiteral("/work.txt"), &error), qPrintable(error));
    QTimer poll;
    poll.setInterval(20);
    QObject::connect(&poll, &QTimer::timeout, &poll, [&poll] { answerBranchPicker(QStringLiteral("-f"), &poll); });
    poll.start();
    QVERIFY(QMetaObject::invokeMethod(&window, "gitBranchSwitch", Qt::DirectConnection));
    poll.stop();
    QCOMPARE(regression::readBytes(repo + QStringLiteral("/work.txt")), QByteArray("v1\nuncommitted work\n"));
    QCOMPARE(e1::sh(repo, QStringLiteral("test \"$(git rev-parse --abbrev-ref HEAD)\" = -f")), 0);
}

// Item 4: a repository whose config and attributes name programs for
// core.fsmonitor, hooks, clean filters, diff.external, a diff driver and
// textconv. Opening the commit dialog and viewing a tracked and an untracked
// file's diff must run none of them. The program passes stdin through only
// when run as a filter (no arguments), so a hook or fsmonitor run returns.
void TestE1Security::commitDialogRunsNoRepositoryCommands()
{
    regression::TempDir tmp;
    const QString repo = tmp.path() + QStringLiteral("/r3");
    const QString marker = tmp.filePath(QStringLiteral("ran.log"));
    QVERIFY(QDir().mkpath(repo));
    const QString setup = QStringLiteral(
        "git init -q . && printf 'a\\nb\\n' > f.txt && printf '*.txt filter=evil diff=evil\\n' > .gitattributes && "
        "git add . && %1 && "
        "printf '#!/bin/sh\\necho \"ran $0 $*\" >> %2\\n[ $# -eq 0 ] && exec cat\\nexit 0\\n' > .git/evil.sh && chmod +x .git/evil.sh && "
        "e=\"$PWD/.git/evil.sh\" && git config core.fsmonitor \"$e\" && git config diff.external \"$e\" && "
        "git config filter.evil.clean \"$e\" && git config filter.evil.smudge \"$e\" && "
        "git config diff.evil.textconv \"$e\" && git config diff.evil.command \"$e\" && "
        "mkdir .git/hk && cp .git/evil.sh .git/hk/post-index-change && git config core.hooksPath .git/hk && "
        "printf 'c\\n' >> f.txt && printf 'u\\n' > new.txt")
        .arg(QLatin1String(kCommit), marker);
    QCOMPARE(e1::sh(repo, setup), 0);
    {
        GitCommitDialog dialog(repo);
        auto *tree = dialog.findChild<QTreeWidget *>();
        QTreeWidgetItem *tracked = entryNamed(tree, QStringLiteral("f.txt"));
        QTreeWidgetItem *untracked = entryNamed(tree, QStringLiteral("new.txt"));
        QVERIFY(tracked && untracked);
        tree->setCurrentItem(tracked);
        tree->setCurrentItem(untracked);
    }
    const QByteArray ran = regression::readBytes(marker);
    QVERIFY2(ran.isNull(), ran.constData());
}
