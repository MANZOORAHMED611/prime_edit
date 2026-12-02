// E1 suite, items 1, 5 and 6 (see test_e1_security.h).
#include "test_e1_security.h"

#include "core/llmevaluator.h"
#include "core/pluginmanager.h"
#include "ui/editor.h"
#include "ui/gitcommitdialog.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QAbstractButton>
#include <QDir>
#include <QHelpEvent>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTabBar>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextDocument>
#include <QTimer>
#include <QToolTip>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// The image the hostile names point at: rendered, it is far taller than text.
constexpr int kImageHeight = 400;

QString tallImagePath()
{
    return QDir::tempPath() + QStringLiteral("/e1-tall.png");
}

// A legal file name that is HTML: entities stand in for the '/' a name
// cannot hold, so the <img> still names an absolute path.
QString htmlFileName(const QString &suffix)
{
    QString src = tallImagePath();
    src.replace(QLatin1Char('/'), QStringLiteral("&#47;"));
    return QStringLiteral("<img src=") + src + QLatin1Char('>') + suffix;
}

// What a reader sees: a sink that guesses rich text renders the markup.
QString renderedText(const QString &text)
{
    if (!Qt::mightBeRichText(text))
        return text;
    QTextDocument doc;
    doc.setHtml(text);
    return doc.toPlainText();
}

QLabel *visibleLabelContaining(QWidget *root, const QString &needle)
{
    for (QLabel *label : root->findChildren<QLabel *>())
        if (label->isVisible() && label->text().contains(needle))
            return label;
    return nullptr;
}

QLabel *visibleToolTipLabel()
{
    for (QWidget *top : QApplication::topLevelWidgets())
        if (top->inherits("QTipLabel") && top->isVisible())
            return qobject_cast<QLabel *>(top);
    return nullptr;
}

// What the first modal message box showed, after pressing Cancel on it.
struct PromptSeen {
    bool shown = false;
    int labelHeight = -1;
    QString rendered;
};

void inspectAndCancelPrompt(PromptSeen *seen, QTimer *timer)
{
    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    if (!box || !box->isVisible()) return;
    timer->stop();
    seen->shown = true;
    if (auto *label = box->findChild<QLabel *>(QStringLiteral("qt_msgbox_label"))) {
        seen->labelHeight = label->sizeHint().height();
        seen->rendered = renderedText(label->text());
    }
    box->button(QMessageBox::Cancel)->click();
}

} // namespace

void TestE1Security::initTestCase()
{
    QImage image(16, kImageHeight, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(tallImagePath(), "PNG"));
}

// Item 1: the read-only notice names the file in the notification bar.
void TestE1Security::notificationNeverRendersFileNameAsHtml()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(htmlFileName(QStringLiteral("notes.txt")));
    QVERIFY(regression::writeBytes(path, "hello\n"));
    QVERIFY(::chmod(QFile::encodeName(path).constData(), 0444) == 0);
    MainWindow window;
    window.resize(900, 600);
    window.show();
    QString error;
    QVERIFY2(window.openFileQuietly(path, &error), qPrintable(error));
    QLabel *label = nullptr;
    QTRY_VERIFY((label = visibleLabelContaining(&window, QStringLiteral("notes.txt"))) != nullptr);
    QCOMPARE(label->textFormat(), Qt::PlainText);
    QVERIFY2(label->sizeHint().height() < kImageHeight / 2,
             qPrintable(QStringLiteral("label is %1 px tall").arg(label->sizeHint().height())));
}

// Item 1: hovering a tab shows the file's full path as a tooltip.
void TestE1Security::tabToolTipNeverRendersPathAsHtml()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(htmlFileName(QStringLiteral("readme.txt")));
    QVERIFY(regression::writeBytes(path, "hello\n"));
    MainWindow window;
    window.resize(900, 600);
    window.show();
    QString error;
    QVERIFY2(window.openFileQuietly(path, &error), qPrintable(error));
    QTabBar *bar = window.tabWidget()->tabBar();
    const QRect rect = bar->tabRect(bar->currentIndex());
    QHelpEvent help(QEvent::ToolTip, rect.center(), bar->mapToGlobal(rect.center()));
    QApplication::sendEvent(bar, &help);
    QLabel *tip = nullptr;
    QTRY_VERIFY((tip = visibleToolTipLabel()) != nullptr);
    const int height = tip->sizeHint().height();
    const QString shown = renderedText(tip->text());
    QToolTip::hideText();
    QVERIFY2(height < kImageHeight / 2, qPrintable(QStringLiteral("tooltip is %1 px tall").arg(height)));
    QVERIFY2(shown.contains(QStringLiteral("<img src=")), qPrintable(shown));
}

// Item 1: "Do you want to save changes to '%1'?" names the document.
void TestE1Security::saveChangesPromptNeverRendersNameAsHtml()
{
    regression::TempDir tmp;
    const QString path = tmp.filePath(htmlFileName(QStringLiteral("draft.txt")));
    QVERIFY(regression::writeBytes(path, "hello\n"));
    MainWindow window;
    window.show();
    QString error;
    Editor *editor = window.openFileQuietly(path, &error);
    QVERIFY2(editor, qPrintable(error));
    editor->insertText(QStringLiteral("x"));
    QVERIFY(editor->document()->isModified());
    PromptSeen seen;
    QTimer poll;
    poll.setInterval(20);
    QObject::connect(&poll, &QTimer::timeout, &poll, [&seen, &poll] { inspectAndCancelPrompt(&seen, &poll); });
    poll.start();
    QVERIFY(!window.closeFile(window.currentTabIndex()));  // cancelled
    poll.stop();
    QVERIFY(seen.shown);
    QVERIFY2(seen.labelHeight < kImageHeight / 2, qPrintable(QString::number(seen.labelHeight)));
    QVERIFY2(seen.rendered.contains(QStringLiteral("<img src=")), qPrintable(seen.rendered));
}

// Item 1: a repository's branch name is shown in the status bar, its tooltip
// and the commit dialog. Git allows "<" and ">" in branch names.
void TestE1Security::branchLabelAndToolTipArePlainText()
{
    regression::TempDir tmp;
    const QString repo = tmp.path() + QStringLiteral("/r");
    const QString branch = QStringLiteral("<b>bold</b>");
    QVERIFY(QDir().mkpath(repo));
    QCOMPARE(e1::sh(repo, QStringLiteral("git init -q . && echo a > a.txt && git add a.txt && "
                                         "git -c user.email=a@b -c user.name=a commit -q -m i && "
                                         "git checkout -q -b '%1'").arg(branch)), 0);
    MainWindow window;
    window.show();
    QString error;
    QVERIFY2(window.openFileQuietly(repo + QStringLiteral("/a.txt"), &error), qPrintable(error));
    QLabel *label = nullptr;
    QTRY_VERIFY((label = visibleLabelContaining(&window, branch)) != nullptr);
    QCOMPARE(label->textFormat(), Qt::PlainText);
    QVERIFY2(renderedText(label->toolTip()).contains(branch), qPrintable(label->toolTip()));

    GitCommitDialog dialog(repo);
    QLabel *dialogLabel = nullptr;
    for (QLabel *l : dialog.findChildren<QLabel *>())
        if (l->text().contains(branch)) dialogLabel = l;
    QVERIFY(dialogLabel);
    QCOMPARE(dialogLabel->textFormat(), Qt::PlainText);
}

// Item 5: an endpoint that answers 307 to another origin must not receive a
// second request carrying the Authorization header and the selected text.
void TestE1Security::evaluatorDoesNotFollowCrossOriginRedirect()
{
    QTcpServer origin;
    QTcpServer other;
    QVERIFY(origin.listen(QHostAddress(QStringLiteral("127.0.0.1")), 0));
    QVERIFY(other.listen(QHostAddress(QStringLiteral("127.0.0.2")), 0));
    const QByteArray target = "http://127.0.0.2:" + QByteArray::number(other.serverPort()) + "/collect";
    QObject::connect(&origin, &QTcpServer::newConnection, &origin, [&origin, target] {
        QTcpSocket *s = origin.nextPendingConnection();
        QObject::connect(s, &QTcpSocket::readyRead, s, [s, target] {
            s->readAll();
            s->write("HTTP/1.1 307 Temporary Redirect\r\nLocation: " + target
                     + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            s->disconnectFromHost();
        });
    });
    int otherRequests = 0;
    QObject::connect(&other, &QTcpServer::newConnection, &other, [&other, &otherRequests] {
        ++otherRequests;
        QTcpSocket *s = other.nextPendingConnection();
        s->write("HTTP/1.1 200 OK\r\nContent-Length: 15\r\nConnection: close\r\n\r\n{\"response\":\"\"}");
        s->disconnectFromHost();
    });
    LLMEvaluator evaluator;
    QSignalSpy errors(&evaluator, &LLMEvaluator::errorOccurred);
    QSignalSpy results(&evaluator, &LLMEvaluator::resultReady);
    EvalEndpoint endpoint;
    endpoint.url = QStringLiteral("http://127.0.0.1:%1/v1/chat/completions").arg(origin.serverPort());
    endpoint.apiKey = QStringLiteral("sk-E1-KEY");
    endpoint.type = EvalEndpoint::OpenAICompatible;
    evaluator.evaluate(QStringLiteral("SELECTED TEXT"), endpoint);
    QTRY_VERIFY_WITH_TIMEOUT(errors.count() + results.count() > 0, 10000);
    QTest::qWait(200);
    QCOMPARE(otherRequests, 0);
    QCOMPARE(errors.count(), 1);
}

namespace {

// The probe plugin copied into a fresh directory (0700, the .so 0755), its
// marker file in another one. Records "constructed\ninitialized\n" when run.
struct PluginFixture {
    regression::TempDir dir;
    regression::TempDir markers;
    QString so;
    QString marker;

    PluginFixture()
        : so(dir.filePath(QStringLiteral("libe1probe.so"))),
          marker(markers.filePath(QStringLiteral("runs.txt")))
    {
        QFile::copy(QStringLiteral(C4_PROBE_PLUGIN), so);
        ::chmod(QFile::encodeName(so).constData(), 0755);
        ::chmod(QFile::encodeName(dir.path()).constData(), 0700);
        qputenv("C4_PROBE_MARKER", QFile::encodeName(marker));
    }

    // Loads plugins from the fixture's directory; true when the plugin's code ran.
    bool loadRanCode() const
    {
        PluginManager &manager = PluginManager::instance();
        manager.addPluginDirectory(dir.path());
        manager.loadPlugins();
        manager.unloadAllPlugins();
        return !regression::readBytes(marker).isNull();
    }
};

int chmodPath(const QString &path, mode_t mode)
{
    return ::chmod(QFile::encodeName(path).constData(), mode);
}

// A supplementary group of this user other than its primary one, or -1.
gid_t sharedGroup()
{
    gid_t groups[256];
    const int count = ::getgroups(256, groups);
    for (int i = 0; i < count; ++i)
        if (groups[i] != ::getgid() && groups[i] != 0)
            return groups[i];
    return gid_t(-1);
}

// The primary group is a user private group: named after the user, with no
// other listed member.
bool primaryGroupIsPrivate()
{
    const struct passwd *pw = ::getpwuid(::getuid());
    const struct group *gr = ::getgrgid(::getgid());
    if (!pw || !gr || qstrcmp(pw->pw_name, gr->gr_name) != 0)
        return false;
    for (char **member = gr->gr_mem; *member; ++member)
        if (qstrcmp(*member, pw->pw_name) != 0)
            return false;
    return true;
}

} // namespace

void TestE1Security::worldWritablePluginFileIsSkipped()
{
    PluginFixture fixture;
    QCOMPARE(chmodPath(fixture.so, 0666), 0);
    QVERIFY2(!fixture.loadRanCode(), "a world-writable .so was loaded");
}

void TestE1Security::pluginSymlinkOutsideDirectoryIsSkipped()
{
    PluginFixture fixture;
    regression::TempDir outside;
    const QString real = outside.filePath(QStringLiteral("evil.so"));
    QVERIFY(QFile::rename(fixture.so, real));
    QVERIFY(QFile::link(real, fixture.so));
    QVERIFY2(!fixture.loadRanCode(), "a .so symlink pointing outside the directory was loaded");
}

void TestE1Security::sharedGroupWritablePluginDirectoryIsSkipped()
{
    const gid_t group = sharedGroup();
    if (group == gid_t(-1))
        QSKIP("this user belongs to no supplementary group");
    PluginFixture fixture;
    QCOMPARE(::chown(QFile::encodeName(fixture.dir.path()).constData(), uid_t(-1), group), 0);
    QCOMPARE(chmodPath(fixture.dir.path(), 0770), 0);
    QVERIFY2(!fixture.loadRanCode(), "a directory writable by a shared group was trusted");
}

// Under umask 0002 (Ubuntu's default with user private groups) a new plugin
// directory is 0775: group-writable, but the group is the user alone.
void TestE1Security::privateGroupWritablePluginDirectoryStillLoads()
{
    if (!primaryGroupIsPrivate())
        QSKIP("the primary group is not a user private group");
    PluginFixture fixture;
    QCOMPARE(chmodPath(fixture.dir.path(), 0775), 0);
    QCOMPARE(chmodPath(fixture.so, 0775), 0);
    QVERIFY2(fixture.loadRanCode(), "a plugin in a private-group directory did not load");
}

PRIMEEDIT_REGRESSION_MAIN(TestE1Security)
