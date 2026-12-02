// E2 suite: the LSP bridge through MainWindow (test_e2_lsp.h).
//   dangling editor  the bridge's active editor was a raw pointer refreshed
//                    only on tab changes; closing pane 2's current tab while
//                    pane 1 had focus left it pointing at a freed editor,
//                    which the next server start read (heap use-after-free)
//   handler pile-up  each language toggle back to a server's language
//                    connected the editor's result handlers again
#include "support.h"
#include "test_e2_lsp.h"

#include "core/document.h"
#include "core/lspclient.h"
#include "core/lspmanager.h"
#include "ui/editor.h"
#include "ui/lspbridge.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"
#include "ui/tabwidget.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>

namespace {

TabWidget *secondPane(MainWindow &window)
{
    for (TabWidget *tabs : window.findChildren<TabWidget *>())
        if (tabs != window.tabWidget()) return tabs;
    return nullptr;
}

// QObject::dumpObjectInfo's lines, captured.
QStringList s_captured;
void capture(QtMsgType, const QMessageLogContext &, const QString &message)
{
    s_captured << message;
}

// How many receivers the client's signal has, from dumpObjectInfo: the lines
// under "signal: <signature>" up to the next signal or section.
int receiverCount(QObject *sender, const QString &signature)
{
    s_captured.clear();
    const QtMessageHandler previous = qInstallMessageHandler(capture);
    sender->dumpObjectInfo();
    qInstallMessageHandler(previous);
    const QStringList lines = s_captured.join(QLatin1Char('\n')).split(QLatin1Char('\n'));
    int count = 0;
    bool inSignal = false;
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("signal:")) || !line.startsWith(QLatin1String("     ")))
            inSignal = trimmed == QLatin1String("signal: ") + signature;
        else if (inSignal)
            ++count;
    }
    return count;
}

// The notification bar's message, or empty while it is hidden.
QString barText(MainWindow &window)
{
    auto *bar = window.findChild<NotificationBar *>();
    if (!bar || bar->isHidden())
        return QString();
    const QList<QLabel *> labels = bar->findChildren<QLabel *>();
    return labels.isEmpty() ? QString() : labels.first()->text();
}

QPushButton *barButton(MainWindow &window, const QString &text)
{
    for (QPushButton *button : window.findChild<NotificationBar *>()->findChildren<QPushButton *>())
        if (button->text() == text && button->isVisibleTo(button->parentWidget()))
            return button;
    return nullptr;
}

// A C++ project whose server exits during initialize; the paths of n files.
QStringList failingCppProject(const regression::TempDir &dir, int files)
{
    const QString log = dir.filePath(QStringLiteral("server.log"));
    QStringList paths;
    if (!e2ConfigureServers({QStringLiteral("c++")}, QCoreApplication::applicationFilePath(),
                            e2ServerArgs(log, QStringLiteral("exitinit")))
        || !regression::writeBytes(dir.filePath("compile_flags.txt"), "-std=c++17\n"))
        return paths;
    for (int i = 0; i < files; ++i) {
        const QString path = dir.filePath(QStringLiteral("f%1.cpp").arg(i));
        if (regression::writeBytes(path, "int x;\n"))
            paths << path;
    }
    return paths;
}

} // namespace

// The QA repro (qa_ui_lsp): a C++ server that cannot start, so rootPath() is
// read before the start fails; x lives in another folder than a.
void TestE2Lsp::activeEditorDoesNotDangleAfterPane2Close()
{
    QVERIFY(e2ConfigureServers({QStringLiteral("c++")}, QStringLiteral("/nonexistent/e2-lsp-server"), {}));
    regression::TempDir dir;
    QVERIFY(regression::writeBytes(dir.filePath("compile_flags.txt"), "-std=c++17\n"));
    QVERIFY(QDir().mkpath(dir.filePath("other")));
    for (const char *name : {"a.txt", "other/x.txt", "z.txt"})
        QVERIFY(regression::writeBytes(dir.filePath(name), "text\n"));

    MainWindow window;
    window.resize(1200, 800);
    window.show();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    Editor *a = window.openFile(dir.filePath("a.txt"));
    Editor *x = window.openFile(dir.filePath("other/x.txt"));
    Editor *z = window.openFile(dir.filePath("z.txt"));
    QVERIFY(a && x && z);

    // z then x to pane 2; x is pane 2's current and the active editor.
    QVERIFY(QMetaObject::invokeMethod(&window, "moveToOtherView", Qt::DirectConnection));
    window.tabWidget()->setCurrentWidget(x);
    x->setFocus();
    QVERIFY(QMetaObject::invokeMethod(&window, "moveToOtherView", Qt::DirectConnection));
    TabWidget *pane2 = secondPane(window);
    QVERIFY(pane2);
    QCOMPARE(pane2->currentWidget(), x);
    QCOMPARE(window.currentEditor(), x);

    // Click into pane 1, then close x with its tab's close button.
    a->setFocus();
    QTRY_COMPARE(window.currentEditor(), a);
    emit pane2->tabCloseRequested(pane2->indexOf(x));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QCOMPARE(pane2->count(), 1);

    // Language menu on a: onDocumentLanguageChanged -> onEditorOpened ->
    // rootPath(), which read the freed x (ASan: heap-use-after-free).
    a->document()->setLanguage(QStringLiteral("C++"));
    QCoreApplication::processEvents();
    auto *bridge = window.findChild<LSPBridge *>();
    QVERIFY(bridge);
    QString root;
    QVERIFY(QMetaObject::invokeMethod(bridge, "rootPathForTest", Qt::DirectConnection, Q_RETURN_ARG(QString, root)));
    QVERIFY2(root != dir.filePath("other"), qPrintable(root));
}

// Toggling a document's language away from and back to C++ reopens it on the
// same client; the editor's result handlers stay connected once.
void TestE2Lsp::languageToggleDoesNotPileUpResultHandlers()
{
    regression::TempDir dir;
    const QString log = dir.filePath(QStringLiteral("server.log"));
    QVERIFY(e2ConfigureServers({QStringLiteral("c++")}, QCoreApplication::applicationFilePath(),
                               e2ServerArgs(log, QStringLiteral("ok"))));
    QVERIFY(regression::writeBytes(dir.filePath("compile_flags.txt"), "-std=c++17\n"));
    const QString path = dir.filePath(QStringLiteral("a.cpp"));
    QVERIFY(regression::writeBytes(path, "int main() {}\n"));

    MainWindow window;
    Editor *a = window.openFile(path);
    QVERIFY(a);
    const QString language = a->document()->language();
    LSPClient *client = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((client = LSPManager::instance().clientForDocument(language, path))
                                 && client->isInitialized(), 10000);
    const QString hover = QStringLiteral("hoverResult(QString)");
    QTRY_COMPARE_WITH_TIMEOUT(receiverCount(client, hover), 1, 5000);

    for (int i = 0; i < 3; ++i) {
        a->document()->setLanguage(QStringLiteral("Plain Text"));
        QCoreApplication::processEvents();
        a->document()->setLanguage(language);
        QCoreApplication::processEvents();
    }
    QCOMPARE(LSPManager::instance().clientForDocument(language, path), client);
    QCOMPARE(receiverCount(client, hover), 1);
    QCOMPARE(receiverCount(client, QStringLiteral("diagnosticsPublished(QString,QList<Diagnostic>)")), 1);
}

// Umar G2: each open of a file of the language restarts the server, which
// fails again; the user is told once per server command per session.
void TestE2Lsp::initFailureIsShownOncePerCommand()
{
    regression::TempDir dir;
    const QStringList paths = failingCppProject(dir, 2);
    QCOMPARE(paths.size(), 2);
    MainWindow window;
    QVERIFY(window.openFile(paths[0]));
    QTRY_VERIFY_WITH_TIMEOUT(barText(window).contains(QStringLiteral("could not start")), 5000);
    QPushButton *dismiss = barButton(window, QStringLiteral("Dismiss"));
    QVERIFY(dismiss);
    dismiss->click();
    QVERIFY(barText(window).isEmpty());

    const int failuresBefore = regression::readBytes(dir.filePath("server.log")).count("initialize");
    QVERIFY(window.openFile(paths[1]));
    QTRY_VERIFY_WITH_TIMEOUT(regression::readBytes(dir.filePath("server.log")).count("initialize")
                                 > failuresBefore, 5000);  // the server was started again
    QTest::qWait(500);  // and has exited by now
    QVERIFY2(barText(window).isEmpty(), qPrintable(barText(window)));
}

// Umar G2: a notice that asks something (here an action button, as Reopen
// with Encoding shows) stays up; the init-failure notice waits its turn.
void TestE2Lsp::initFailureDoesNotReplaceAQuestion()
{
    regression::TempDir dir;
    const QStringList paths = failingCppProject(dir, 1);
    QCOMPARE(paths.size(), 1);
    MainWindow window;
    auto *bar = window.findChild<NotificationBar *>();
    QVERIFY(bar);
    bar->showAction(QStringLiteral("E2 question"), QStringLiteral("E2 act"));
    QVERIFY(window.openFile(paths[0]));
    QTRY_VERIFY_WITH_TIMEOUT(regression::readBytes(dir.filePath("server.log")).contains("initialize"), 5000);
    QTest::qWait(500);  // the server has exited and its failure was reported
    QCOMPARE(barText(window), QStringLiteral("E2 question"));
    QPushButton *act = barButton(window, QStringLiteral("E2 act"));
    QVERIFY(act);
    act->click();
    QTRY_VERIFY_WITH_TIMEOUT(barText(window).contains(QStringLiteral("could not start")), 2000);
}
