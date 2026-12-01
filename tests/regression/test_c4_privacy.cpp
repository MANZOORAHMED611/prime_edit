// C4: privacy and resource limits (QA on 1.1.1).
// 1. The LLM endpoint API key was written to eval-endpoint.json at 0664 in a
//    0775 directory, and any http:// URL was accepted, so the Bearer key could
//    travel unencrypted to a remote host.
// The permission cases run with umask 0002 set explicitly (initTestCase), the
// umask under which QA saw group-readable files.
#include "support.h"

#include "core/llmevaluator.h"

#include <QDir>
#include <QFileInfo>
#include <QSignalSpy>
#include <QStandardPaths>

#include <sys/stat.h>
#include <unistd.h>

namespace {

// Permission bits of a path, or -1 if it cannot be stat'ed.
int modeOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return static_cast<int>(st.st_mode & 07777);
}

QString octal(int mode) { return QString::number(mode, 8); }

QString configDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

QString endpointPath() { return configDir() + QStringLiteral("/eval-endpoint.json"); }

#define COMPARE_MODE(path, expected) \
    QVERIFY2(modeOf(path) == (expected), \
             qPrintable(QStringLiteral("%1 has mode %2, expected %3") \
                            .arg(path, octal(modeOf(path)), octal(expected))))

} // namespace

class TestC4Privacy : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void endpointKeyFileIsPrivate();
    void endpointRefusesPlainHttpToRemoteHost();
    void endpointUrlRules();
};

void TestC4Privacy::initTestCase()
{
    ::umask(0002);
}

// Bug 1: the key file is 0600 and its directory 0700, created that way and
// tightened when they already exist with wider modes.
void TestC4Privacy::endpointKeyFileIsPrivate()
{
    QFile::remove(endpointPath());
    QDir().mkpath(configDir());
    ::chmod(QFile::encodeName(configDir()).constData(), 0775);

    EvalEndpoint endpoint;
    endpoint.apiKey = QStringLiteral("sk-c4-secret");
    endpoint.type = EvalEndpoint::OpenAICompatible;
    endpoint.url = QStringLiteral("https://api.example.com/v1/chat/completions");
    LLMEvaluator::saveEndpoint(endpoint);
    COMPARE_MODE(endpointPath(), 0600);
    COMPARE_MODE(configDir(), 0700);
    QCOMPARE(LLMEvaluator::loadEndpoint().apiKey, QStringLiteral("sk-c4-secret"));

    // A key file left group-readable by an older version is tightened on load.
    ::chmod(QFile::encodeName(endpointPath()).constData(), 0664);
    QCOMPARE(LLMEvaluator::loadEndpoint().apiKey, QStringLiteral("sk-c4-secret"));
    COMPARE_MODE(endpointPath(), 0600);
    QFile::remove(endpointPath());
}

// Bug 1: http is refused for a non-loopback host, with an error that names
// https, and nothing is sent. 192.0.2.1 is TEST-NET-1 (RFC 5737), never routed.
void TestC4Privacy::endpointRefusesPlainHttpToRemoteHost()
{
    LLMEvaluator evaluator;
    QSignalSpy errors(&evaluator, &LLMEvaluator::errorOccurred);
    EvalEndpoint endpoint;
    endpoint.apiKey = QStringLiteral("sk-c4-secret");
    endpoint.url = QStringLiteral("http://192.0.2.1/api/generate");
    evaluator.evaluate(QStringLiteral("private text"), endpoint);
    QVERIFY2(errors.count() == 1 || errors.wait(1000), "no error for plain http to a remote host");
    const QString message = errors.first().first().toString();
    QVERIFY2(message.contains(QStringLiteral("https")), qPrintable(message));
    evaluator.cancel();
}

// Guard for the rule itself: https anywhere, http only to loopback (Ollama).
void TestC4Privacy::endpointUrlRules()
{
    for (const char *ok : {"https://api.openai.com/v1/chat/completions",
                           "http://localhost:11434/api/generate", "http://LOCALHOST:1/x",
                           "http://127.0.0.1:11434/api/generate", "http://[::1]:11434/x"})
        QVERIFY2(LLMEvaluator::endpointUrlError(QString::fromLatin1(ok)).isEmpty(), ok);
    for (const char *bad : {"http://api.example.com/v1", "http://192.168.1.5:11434/x",
                            "ftp://localhost/x", "localhost:11434", ""})
        QVERIFY2(!LLMEvaluator::endpointUrlError(QString::fromLatin1(bad)).isEmpty(), bad);
}

PRIMEEDIT_REGRESSION_MAIN(TestC4Privacy)
#include "test_c4_privacy.moc"
