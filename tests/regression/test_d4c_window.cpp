// D4c: the main toolbar (ToolbarManager) and the status bar (StatusBarWidget),
// as MainWindow builds them.
#include "test_d4c_dialogs.h"

#include "ui/mainwindow.h"
#include "ui/statusbar.h"

#include <QAction>
#include <QDir>
#include <QDirIterator>
#include <QIcon>
#include <QImage>
#include <QToolBar>

namespace {

QStringList *g_captured = nullptr;

void captureMessage(QtMsgType, const QMessageLogContext &, const QString &msg)
{
    if (g_captured)
        *g_captured << msg.split(QLatin1Char('\n'));
}

// The MainWindow slots obj's signals call, as QObject::dumpObjectInfo
// reports them ("signal -> MainWindow::unnamed slot()"). Connections inside
// Qt (the tool button's own) are left out: they differ between Qt versions.
QStringList outgoingConnections(QObject *obj)
{
    QStringList captured;
    g_captured = &captured;
    const QtMessageHandler previous = qInstallMessageHandler(captureMessage);
    obj->dumpObjectInfo();
    qInstallMessageHandler(previous);
    g_captured = nullptr;

    QStringList out;
    QString signal;
    for (const QString &line : captured) {
        const QString t = line.trimmed();
        if (t.startsWith(QLatin1String("SIGNALS IN")))
            break;
        if (t.startsWith(QLatin1String("signal: ")))
            signal = t.mid(8);
        else if (t.startsWith(QLatin1String("--> MainWindow::")))
            out << signal + QStringLiteral(" -> ") + t.mid(4);
    }
    return out;
}

QImage rendered(const QIcon &icon)
{
    return icon.pixmap(QSize(24, 24)).toImage();
}

// The toolbar resources whose rendering is the action's icon; QIcon keeps
// no file name, so the path is recovered by comparing pixels.
QString iconPaths(const QIcon &icon)
{
    if (icon.isNull())
        return QStringLiteral("(none)");
    QStringList files;
    QDirIterator it(QStringLiteral(":/icons/toolbar"));
    while (it.hasNext()) files << it.next();
    files.sort();
    const QImage target = rendered(icon);
    QStringList matches;
    for (const QString &file : files) {
        if (rendered(QIcon(file)) == target)
            matches << file;
    }
    return matches.isEmpty() ? QStringLiteral("(no toolbar resource)") : matches.join(QLatin1Char('|'));
}

QString toolbarDump(QToolBar *toolbar)
{
    QStringList lines;
    lines << QStringLiteral("toolbar %1 title=%2 iconSize=%3x%4 movable=%5 visible=%6")
                 .arg(d4c::quoted(toolbar->objectName()), d4c::quoted(toolbar->windowTitle()))
                 .arg(toolbar->iconSize().width()).arg(toolbar->iconSize().height())
                 .arg(toolbar->isMovable()).arg(!toolbar->isHidden());
    int index = 0;
    for (QAction *action : toolbar->actions()) {
        lines << QStringLiteral("[%1]").arg(index++);
        // Receiver counts include the tool button's connection inside Qt.
        for (const QString &line : d4c::actionLines(action, QStringLiteral("  "))) {
            if (!line.trimmed().startsWith(QLatin1String("receivers:")))
                lines << line;
        }
        if (action->isSeparator())
            continue;
        lines << QStringLiteral("  icon: ") + iconPaths(action->icon());
        for (const QString &c : outgoingConnections(action))
            lines << QStringLiteral("  connection: ") + c;
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

// MainWindow shows the git branch of the working directory, which is the
// checkout running the suite. Starting in an empty folder with git barred
// from looking above it keeps the branch out of the dump.
class OutsideGitRepository
{
public:
    OutsideGitRepository() : m_previous(QDir::currentPath())
    {
        qputenv("GIT_CEILING_DIRECTORIES", QDir::tempPath().toLocal8Bit());
        QDir::setCurrent(m_dir.path());
    }
    ~OutsideGitRepository()
    {
        QDir::setCurrent(m_previous);
        qunsetenv("GIT_CEILING_DIRECTORIES");
    }
    bool isValid() const { return m_dir.isValid() && QDir::currentPath() == m_dir.path(); }

private:
    QString m_previous;
    regression::TempDir m_dir;
};

} // namespace

void TestD4cDialogs::toolbarActions()
{
    OutsideGitRepository noRepo;
    QVERIFY(noRepo.isValid());
    MainWindow mw;
    auto *toolbar = mw.findChild<QToolBar *>(QStringLiteral("MainToolBar"));
    QVERIFY(toolbar);
    D4C_SNAPSHOT("d4c_toolbar.txt", toolbarDump(toolbar));
}

void TestD4cDialogs::statusBarTree()
{
    OutsideGitRepository noRepo;
    QVERIFY(noRepo.isValid());
    MainWindow mw;
    auto *statusBar = mw.findChild<StatusBarWidget *>();
    QVERIFY(statusBar);
    D4C_SNAPSHOT("d4c_statusbar.txt", d4c::WidgetDumper().dump(statusBar));
}
