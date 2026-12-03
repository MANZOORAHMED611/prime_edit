// D4c: TerminalWidget's widget tree, and what executeInShell does for each
// kind of command: the program and arguments it starts, the environment and
// working directory the shell sees, the built-in cd and clear, the guard
// while a command runs, and the output it writes, colour by colour.
// Everything runs inside the suite's scratch HOME and a temporary directory.
#include "test_d4c_dialogs.h"

#include "ui/terminalwidget.h"

#include <QLineEdit>
#include <QProcess>
#include <QSignalSpy>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>

namespace {

// Paths that differ per machine and run, replaced by placeholders. The
// scratch HOME holds TMPDIR and sits below the build directory (the test's
// working directory), so the longest goes first.
QString normalized(QString text, const QString &tmp)
{
    text.replace(tmp, QStringLiteral("<TMP>"));
    text.replace(QDir::homePath(), QStringLiteral("<HOME>"));
    text.replace(QDir::currentPath(), QStringLiteral("<CWD>"));
    return text;
}

// The output pane, one line per run of text in one colour.
QString outputDump(QTextEdit *output, const QString &tmp)
{
    QStringList lines;
    for (QTextBlock b = output->document()->begin(); b.isValid(); b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            lines << QStringLiteral("  %1 %2").arg(f.charFormat().foreground().color().name(),
                                                   d4c::quoted(normalized(f.text(), tmp)));
        }
        lines << QStringLiteral("  <block end>");
    }
    return lines.join(QLatin1Char('\n'));
}

struct TerminalProbe {
    TerminalWidget *term;
    QString tmp;
    QStringList log;

    QLineEdit *input() const { return term->findChild<QLineEdit *>(); }
    QTextEdit *output() const { return term->findChild<QTextEdit *>(); }

    // Runs command, records the state right after the call, and waits for
    // the shell when wait is set.
    void run(const QString &command, bool wait)
    {
        QSignalSpy finished(term, &TerminalWidget::processFinished);
        term->executeCommand(command);
        QProcess *proc = term->findChild<QProcess *>();
        log << QStringLiteral("run %1: wd=%2 inputEnabled=%3 state=%4 program=%5 args=%6 procWd=%7")
                   .arg(d4c::quoted(normalized(command, tmp)),
                        d4c::quoted(normalized(term->workingDirectory(), tmp)))
                   .arg(input()->isEnabled()).arg(int(proc->state()))
                   .arg(d4c::quoted(proc->program()),
                        d4c::quoted(normalized(proc->arguments().join(QLatin1Char('|')), tmp)),
                        d4c::quoted(normalized(proc->workingDirectory(), tmp)));
        if (wait) {
            const bool done = finished.wait(10000);
            log << QStringLiteral("  finished=%1 exit=%2 inputEnabled=%3").arg(done)
                       .arg(finished.isEmpty() ? -1 : finished.first().first().toInt())
                       .arg(input()->isEnabled());
        }
    }

    void snapshotOutput(const QString &label)
    {
        log << QStringLiteral("output %1:").arg(label) << outputDump(output(), tmp);
    }
};

} // namespace

void TestD4cDialogs::terminalTree()
{
    TerminalWidget term;
    QString text = d4c::WidgetDumper().dump(&term);
    text.replace(QDir::currentPath(), QStringLiteral("<CWD>"));
    D4C_SNAPSHOT("d4c_terminalwidget.txt", text);
}

void TestD4cDialogs::terminalExecuteInShell()
{
    // The cd cases create a folder in HOME: it must be the suite's scratch one.
    QVERIFY2(QDir::homePath().contains(QLatin1String("home-test_d4c_dialogs")),
             qPrintable(QDir::homePath()));
    regression::TempDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sub")));
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sub dir")));
    QVERIFY(QDir::home().mkpath(QStringLiteral("d4c-home-dir")));
    qputenv("D4C_PROBE", "probe-value");

    TerminalWidget term;
    term.setWorkingDirectory(dir.path());
    TerminalProbe p{&term, dir.path(), {}};

    // $0's directory is left out: Qt resolves the program on PATH itself.
    p.run(QStringLiteral("printf '%s|%s|%s|%s\\n' \"${0##*/}\" \"$PWD\" \"$HOME\" \"$D4C_PROBE\""), true);
    p.run(QStringLiteral("echo to-stderr >&2"), true);
    p.run(QStringLiteral("exit 3"), true);
    p.run(QStringLiteral("sleep 1"), false);
    p.run(QStringLiteral("echo while-running"), false);
    QSignalSpy finished(&term, &TerminalWidget::processFinished);
    QVERIFY(finished.wait(10000));
    for (const char *cd : {"cd sub", "cd ..", "  cd 'sub dir'  ", "cd \"<TMP>/sub\"", "cd ~",
                           "cd ~/d4c-home-dir", "cd missing", "cd <TMP>"}) {
        p.run(QString::fromLatin1(cd).replace(QStringLiteral("<TMP>"), dir.path()), false);
    }
    p.run(QStringLiteral("pwd"), true);
    p.snapshotOutput(QStringLiteral("before clear"));

    QSignalSpy executed(&term, &TerminalWidget::commandExecuted);
    QTest::keyClicks(p.input(), QStringLiteral("clear"));
    QTest::keyClick(p.input(), Qt::Key_Return);
    p.log << QStringLiteral("commandExecuted=%1 input=%2").arg(executed.count())
                 .arg(d4c::quoted(p.input()->text()));
    p.snapshotOutput(QStringLiteral("after clear"));
    p.run(QStringLiteral("echo again"), true);
    p.run(QStringLiteral("cls"), false);
    p.snapshotOutput(QStringLiteral("after cls"));
    qunsetenv("D4C_PROBE");
    D4C_SNAPSHOT("d4c_terminal_exec.txt", p.log.join(QLatin1Char('\n')) + QLatin1Char('\n'));
}
