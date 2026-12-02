// E2 suite (Batch E, second QA pass on 1.1.6): core bugs outside the LSP.
//   LLM reply   a UTF-8 character split across two network reads became two
//               U+FFFD; an endless reply grew without bound
//   Save As     onto a FIFO replaced it with a regular file
//   Detection   valid UTF-8 holding NULs opened as UTF-16LE gibberish
//   Git gutter  a CR-only file had every line marked; deleting all text
//               showed nothing
#include "support.h"

#include "core/charsetdetector.h"
#include "core/document.h"
#include "core/gitgutter.h"
#include "core/llmevaluator.h"

#include <QPointer>
#include <QProcess>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <random>

#include <sys/stat.h>
#include <unistd.h>

namespace {

// A local "model" that answers the first request with `body`, in two writes
// `gapMs` apart, cut after byte `cut`.
struct SplitServer {
    QTcpServer server;
    QByteArray body;
    int cut = 0;
    int gapMs = 300;

    SplitServer(const QByteArray &replyBody, int cutAt) : body(replyBody), cut(cutAt)
    {
        server.listen(QHostAddress::LocalHost, 0);
        QObject::connect(&server, &QTcpServer::newConnection, [this]() {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
                socket->readAll();
                if (socket->property("answered").toBool())
                    return;
                socket->setProperty("answered", true);
                answer(socket);
            });
        });
    }
    void answer(QTcpSocket *socket)
    {
        const QByteArray head = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
            + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
        socket->write(head + body.left(cut));
        socket->flush();
        QPointer<QTcpSocket> guard(socket);
        QTimer::singleShot(gapMs, socket, [this, guard]() {
            if (!guard) return;
            guard->write(body.mid(cut));
            guard->disconnectFromHost();
        });
    }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1/api/generate").arg(server.serverPort()); }
};

int git(const QString &dir, const QStringList &args)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.start(QStringLiteral("git"), QStringList{"-c", "user.name=t", "-c", "user.email=t@t", "-c",
                                               "core.autocrlf=false", "-c", "commit.gpgsign=false"} + args);
    return p.waitForFinished(10000) ? p.exitCode() : -1;
}

// A repository holding one committed file; the path of that file.
QString committedFile(const regression::TempDir &dir, const QString &name, const QByteArray &bytes)
{
    const QString path = dir.filePath(name);
    if (git(dir.path(), {"init", "-q"}) != 0 || !regression::writeBytes(path, bytes)
        || git(dir.path(), {"add", "-A"}) != 0 || git(dir.path(), {"commit", "-q", "--no-verify", "-m", "i"}) != 0)
        return QString();
    return path;
}

QString describe(const QVector<GitLineChange> &changes)
{
    QStringList parts;
    for (const GitLineChange &c : changes)
        parts << QStringLiteral("%1@%2+%3").arg(int(c.type)).arg(c.startLine).arg(c.lineCount);
    return parts.join(QLatin1Char(' '));
}

bool isFifo(const QString &path)
{
    struct stat st {};
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISFIFO(st.st_mode);
}

// Short ASCII text with a few CJK ideographs (U+4E00-U+9FEF, none with a NUL
// low byte), at least as much ASCII as CJK and at least two ASCII
// characters: what the UTF-16 parity test accepts. Deterministic per seed.
QString cjkSample(std::mt19937 &random, int first, int last)
{
    std::uniform_int_distribution<int> cjkCount(1, 5);
    std::uniform_int_distribution<int> extraAscii(0, 6);
    std::uniform_int_distribution<int> ideograph(first, last);
    std::uniform_int_distribution<int> letter('a', 'z');
    const int cjk = cjkCount(random);
    QList<QChar> chars;
    for (int i = 0; i < cjk; ++i) {
        int cp = ideograph(random);
        if ((cp & 0xFF) == 0)
            ++cp;
        chars << QChar(char16_t(cp));
    }
    for (int i = 0, n = qMax(2, cjk) + extraAscii(random); i < n; ++i)
        chars << QChar(char16_t(letter(random)));
    std::shuffle(chars.begin(), chars.end(), random);
    QString text;
    for (QChar c : chars)
        text += c;
    return text + QLatin1Char('\n');
}

QByteArray utf16Bytes(const QString &text, bool littleEndian)
{
    QByteArray bytes;
    for (QChar c : text) {
        const char lo = char(c.unicode() & 0xFF);
        const char hi = char(c.unicode() >> 8);
        bytes += littleEndian ? QByteArray{&lo, 1} + QByteArray{&hi, 1} : QByteArray{&hi, 1} + QByteArray{&lo, 1};
    }
    return bytes;
}

} // namespace

class TestE2Core : public QObject
{
    Q_OBJECT

private slots:
    void llmReplySplitInsideACharacter();
    void llmReplyOverTheCapIsAnError();
    void saveAsOntoFifoIsRefused();
    void saveAsThroughSymlinkToRegularFileWorks();
    void validUtf8WithNulsOpensAsUtf8();
    void bomlessUtf16StillDetected();
    void bomlessUtf16WithCjkStaysUtf16();
    void bomlessUtf16CjkSweep_data();
    void bomlessUtf16CjkSweep();
    void gitGutterCrOnlyFileHasNoFalseMarks();
    void gitGutterAllTextDeletedIsMarked();
};

// "مرحبا café" cut between the two bytes of é (C3 | A9).
void TestE2Core::llmReplySplitInsideACharacter()
{
    const QString expected = QString::fromUtf8("\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7 caf\xC3\xA9");
    const QByteArray body = "{\"response\": \"" + expected.toUtf8() + "\"}";
    SplitServer server(body, int(body.indexOf("\xC3\xA9") + 1));
    QVERIFY(server.server.isListening());
    LLMEvaluator evaluator;
    QSignalSpy results(&evaluator, &LLMEvaluator::resultReady);
    QSignalSpy errors(&evaluator, &LLMEvaluator::errorOccurred);
    EvalEndpoint endpoint;
    endpoint.url = server.url();
    evaluator.evaluate(QStringLiteral("x"), endpoint);
    QTRY_VERIFY_WITH_TIMEOUT(results.count() + errors.count() > 0, 10000);
    QCOMPARE(errors.count(), 0);
    const QString got = results.first().first().toString();
    QVERIFY2(!got.contains(QChar(0xFFFD)), qPrintable(got.toUtf8().toHex(' ')));
    QCOMPARE(got, expected);
}

// A reply past the cap is dropped with an error, never handed on.
void TestE2Core::llmReplyOverTheCapIsAnError()
{
    const QByteArray body = "{\"response\": \"" + QByteArray(4096, 'a') + "\"}";
    SplitServer server(body, 100);
    LLMEvaluator evaluator;
    QVERIFY(QMetaObject::invokeMethod(&evaluator, "setResponseLimit", Q_ARG(qint64, 1024)));
    QSignalSpy results(&evaluator, &LLMEvaluator::resultReady);
    QSignalSpy errors(&evaluator, &LLMEvaluator::errorOccurred);
    EvalEndpoint endpoint;
    endpoint.url = server.url();
    evaluator.evaluate(QStringLiteral("x"), endpoint);
    QTRY_VERIFY_WITH_TIMEOUT(results.count() + errors.count() > 0, 10000);
    QTest::qWait(500);  // the rest of the reply would arrive by now
    QCOMPARE(results.count(), 0);
    QCOMPARE(errors.count(), 1);
    QVERIFY2(errors.first().first().toString().contains(QStringLiteral("larger")),
             qPrintable(errors.first().first().toString()));
}

void TestE2Core::saveAsOntoFifoIsRefused()
{
    regression::TempDir dir;
    const QString fifo = dir.filePath(QStringLiteral("pipe"));
    QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
    Document doc;
    doc.setText(QStringLiteral("hello\n"));
    QVERIFY(doc.saveAs(fifo) != SaveResult::Ok);
    QVERIFY2(doc.lastError().contains(QStringLiteral("not a regular file")), qPrintable(doc.lastError()));
    QVERIFY2(isFifo(fifo), "the FIFO was replaced");
    QVERIFY(doc.filePath() != fifo);

    const QString folder = dir.filePath(QStringLiteral("folder"));
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(doc.saveAs(folder) != SaveResult::Ok);
    QVERIFY2(doc.lastError().contains(QStringLiteral("folder")), qPrintable(doc.lastError()));
    QVERIFY(QFileInfo(folder).isDir());
}

void TestE2Core::saveAsThroughSymlinkToRegularFileWorks()
{
    regression::TempDir dir;
    const QString target = dir.filePath(QStringLiteral("real.txt"));
    const QString link = dir.filePath(QStringLiteral("link.txt"));
    QVERIFY(regression::writeBytes(target, "old\n"));
    QVERIFY(QFile::link(target, link));
    Document doc;
    doc.setText(QStringLiteral("new\n"));
    QCOMPARE(doc.saveAs(link), SaveResult::Ok);
    QCOMPARE(regression::readBytes(link), QByteArray("new\n"));
}

// The QA input: U+FFFD, NUL, あ, é, NUL, Ж. Two NULs at odd offsets looked
// like UTF-16LE to the parity test.
void TestE2Core::validUtf8WithNulsOpensAsUtf8()
{
    regression::TempDir dir;
    const QByteArray bytes = QByteArray::fromHex("efbfbd00e38182c3a900d096");
    const QString path = dir.filePath(QStringLiteral("nuls.txt"));
    QVERIFY(regression::writeBytes(path, bytes));
    Document doc;
    QVERIFY2(doc.load(path), qPrintable(doc.lastError()));
    QCOMPARE(doc.encoding(), QStringLiteral("UTF-8"));
    QCOMPARE(doc.text(), QString::fromUtf8(bytes));
}

// Controls: BOM-less UTF-16 (ASCII and accented) is still UTF-16.
void TestE2Core::bomlessUtf16StillDetected()
{
    regression::TempDir dir;
    struct Case { const char *name; QByteArray bytes; const char *encoding; QString text; };
    const QList<Case> cases = {
        {"le.txt", QByteArray("a\0b\0c\0\n\0", 8), "UTF-16LE", QStringLiteral("abc\n")},
        {"be.txt", QByteArray("\0a\0b\0c\0\n", 8), "UTF-16BE", QStringLiteral("abc\n")},
        {"le-accent.txt", QByteArray("c\0a\0f\0\xE9\0\n\0", 10), "UTF-16LE",
         QString::fromUtf8("caf\xC3\xA9\n")},
    };
    for (const Case &c : cases) {
        const QString path = dir.filePath(QString::fromLatin1(c.name));
        QVERIFY(regression::writeBytes(path, c.bytes));
        Document doc;
        QVERIFY2(doc.load(path), qPrintable(doc.lastError()));
        QVERIFY2(doc.encoding() == QLatin1String(c.encoding), qPrintable(c.name + (": " + doc.encoding())));
        QCOMPARE(doc.text(), c.text);
    }
}

// Umar G1: U+8FC5 is c5 8f in UTF-16LE, a valid UTF-8 pair, so the first
// UTF-8 rule opened this file as UTF-8.
void TestE2Core::bomlessUtf16WithCjkStaysUtf16()
{
    regression::TempDir dir;
    const QString text = QString::fromUtf8("ab\xE8\xBF\x85" "cd\n");
    const QString path = dir.filePath(QStringLiteral("le-cjk.txt"));
    QVERIFY(regression::writeBytes(path, utf16Bytes(text, true)));
    QCOMPARE(utf16Bytes(text, true).toHex(' '), QByteArray("61 00 62 00 c5 8f 63 00 64 00 0a 00"));
    Document doc;
    QVERIFY2(doc.load(path), qPrintable(doc.lastError()));
    QCOMPARE(doc.encoding(), QStringLiteral("UTF-16LE"));
    QCOMPARE(doc.text(), text);
}

void TestE2Core::bomlessUtf16CjkSweep_data()
{
    QTest::addColumn<bool>("littleEndian");
    QTest::addColumn<int>("first");
    QTest::addColumn<int>("last");
    QTest::newRow("UTF-16LE CJK") << true << 0x4E01 << 0x9FEF;
    QTest::newRow("UTF-16BE CJK") << false << 0x4E01 << 0x9FEF;
    QTest::newRow("UTF-16LE Hangul") << true << 0xAC00 << 0xD7A3;
    QTest::newRow("UTF-16BE Hangul") << false << 0xAC00 << 0xD7A3;
}

// 5000 random short CJK+ASCII strings per byte order (fixed seed): every
// one stays UTF-16. Umar measured up to 4.8% of LE samples flipping to UTF-8.
void TestE2Core::bomlessUtf16CjkSweep()
{
    QFETCH(bool, littleEndian);
    QFETCH(int, first);
    QFETCH(int, last);
    const QString expected = littleEndian ? QStringLiteral("UTF-16LE") : QStringLiteral("UTF-16BE");
    std::mt19937 random(20261202);
    QStringList wrong;
    for (int i = 0; i < 5000; ++i) {
        const QByteArray bytes = utf16Bytes(cjkSample(random, first, last), littleEndian);
        const QString got = CharsetDetector::detect(bytes);
        if (got != expected)
            wrong << QStringLiteral("%1 -> %2").arg(QString::fromLatin1(bytes.toHex(' ')), got);
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("%1 of 5000 misdetected, e.g. %2")
                                             .arg(wrong.size()).arg(wrong.mid(0, 3).join(QStringLiteral("; ")))));
}

// The blob holds CR-only line ends; the editor's lines are the same lines.
void TestE2Core::gitGutterCrOnlyFileHasNoFalseMarks()
{
    regression::TempDir dir;
    const QString path = committedFile(dir, QStringLiteral("cr.txt"), "a\rb\rc\r");
    QVERIFY(!path.isEmpty());
    Document doc;
    QVERIFY(doc.load(path));
    GitGutter gutter;
    gutter.updateForFile(path, doc.text(), doc.encoding());
    QCOMPARE(describe(gutter.changes()), QString());
    gutter.updateForFile(path, QStringLiteral("a\rb\rc\r"), doc.encoding());
    QCOMPARE(describe(gutter.changes()), QString());
    gutter.updateForFile(path, QStringLiteral("a\nX\nc\n"), doc.encoding());
    QCOMPARE(describe(gutter.changes()), QStringLiteral("%1@2+1").arg(int(GitLineChange::Modified)));
}

// An empty buffer is the buffer, not "use the saved file" (a null string).
void TestE2Core::gitGutterAllTextDeletedIsMarked()
{
    regression::TempDir dir;
    const QString path = committedFile(dir, QStringLiteral("lf.txt"), "a\nb\nc\n");
    QVERIFY(!path.isEmpty());
    GitGutter gutter;
    gutter.updateForFile(path, QString(), QStringLiteral("UTF-8"));
    QCOMPARE(describe(gutter.changes()), QString());
    gutter.updateForFile(path, QStringLiteral(""), QStringLiteral("UTF-8"));
    QCOMPARE(describe(gutter.changes()), QStringLiteral("%1@1+0").arg(int(GitLineChange::Deleted)));
    QVERIFY(gutter.hasChangeAt(1));
}

PRIMEEDIT_REGRESSION_MAIN(TestE2Core)
#include "test_e2_core.moc"
