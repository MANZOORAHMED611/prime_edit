// D2 suite, second half: files and git markers.
#include "test_d2_session_files.h"

#include "core/macrorecorder.h"
#include "ui/markdownpreview.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QSignalSpy>
#include <QTextDocument>

#include <atomic>
#include <chrono>
#include <thread>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace d2;

// Item 4: File > Reload and the external-change reload re-detected the
// encoding, dropping the user's Reopen with Encoding choice. Notepad++ keeps
// the buffer's encoding across Reload from Disk.
void TestD2SessionFiles::reloadKeepsReopenWithEncodingChoice()
{
    regression::TempDir dir;
    const QString path = dir.filePath("latin.txt");
    QVERIFY(regression::writeBytes(path, "caf\xc3\xa9\n"));
    MainWindow window;
    window.show();
    Editor *editor = window.openFile(path);
    QVERIFY(editor);
    Document *doc = editor->document();
    QCOMPARE(doc->encoding(), QStringLiteral("UTF-8"));
    QVERIFY(doc->reloadWithEncoding(QStringLiteral("ISO-8859-1")));
    QCOMPARE(doc->encoding(), QStringLiteral("ISO-8859-1"));

    window.reloadFromDisk();  // File > Reload
    QCOMPARE(doc->encoding(), QStringLiteral("ISO-8859-1"));
    QCOMPARE(editor->toPlainText(), QString::fromUtf8("caf\xc3\x83\xc2\xa9\n"));

    // The external-change reload (reloadEditor) is the same Document::load.
    QVERIFY(regression::writeBytes(path, "na\xc3\xafve\n"));
    QVERIFY(doc->load(path));
    QCOMPARE(doc->encoding(), QStringLiteral("ISO-8859-1"));
}

// A conversion (Encoding > Convert to ...) is not a claim about how the bytes
// on disk decode, so a reload after it detects again, as before.
void TestD2SessionFiles::reloadAfterConversionDetectsAgain()
{
    regression::TempDir dir;
    const QString path = dir.filePath("utf8.txt");
    QVERIFY(regression::writeBytes(path, "caf\xc3\xa9\n"));
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY(doc.reloadWithEncoding(QStringLiteral("ISO-8859-1")));
    doc.setEncoding(QStringLiteral("UTF-16LE"));
    QVERIFY(doc.load(path));
    QCOMPARE(doc.encoding(), QStringLiteral("UTF-8"));
}

namespace {

// Counts the key presses it receives, in a counter that outlives it.
class KeySink : public QWidget
{
public:
    explicit KeySink(int *presses) : m_presses(presses) {}

protected:
    void keyPressEvent(QKeyEvent *) override { ++*m_presses; }

private:
    int *m_presses;
};

void recordMacro(int steps)
{
    MacroRecorder &macros = MacroRecorder::instance();
    macros.startRecording();
    for (int i = 0; i < steps; ++i) macros.recordText(QStringLiteral("x"));
    macros.stopRecording();
}

// Caret moves only, so closing the tab never asks to save.
void recordCaretMacro(int steps)
{
    MacroRecorder &macros = MacroRecorder::instance();
    macros.startRecording();
    for (int i = 0; i < steps; ++i) {
        QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        macros.recordKeyEvent(&right);
    }
    macros.stopRecording();
}

} // namespace

// Item 5: playback kept sending key events to its raw target pointer after a
// step's processEvents() let the target be destroyed (heap-use-after-free
// under ASan). Playback now stops once the target is gone.
void TestD2SessionFiles::macroPlaybackStopsWhenTargetIsDestroyed()
{
    recordMacro(5);
    int presses = 0;
    int pressesAtDeath = -1;
    auto *sink = new KeySink(&presses);
    QTimer::singleShot(0, [&]() {
        pressesAtDeath = presses;
        delete sink;
    });
    QSignalSpy stopped(&MacroRecorder::instance(), &MacroRecorder::playbackStopped);
    MacroRecorder::instance().playback(sink);
    QCOMPARE(pressesAtDeath, 1);
    QCOMPARE(presses, pressesAtDeath);
    QVERIFY(!MacroRecorder::instance().isPlayingBack());
    QCOMPARE(stopped.count(), 1);
}

// The same through the window: the macro's tab is closed while it plays.
void TestD2SessionFiles::macroPlaybackSurvivesItsTabClosing()
{
    recordCaretMacro(20);
    MainWindow window;
    window.show();
    QPointer<Editor> editor = window.newUntitledFile();
    QVERIFY(editor);
    ModalCounter modals;
    QTimer::singleShot(0, &window, [&]() { window.closeFile(window.currentTabIndex()); });
    QVERIFY(QMetaObject::invokeMethod(&window, "playbackMacro"));
    QVERIFY(!MacroRecorder::instance().isPlayingBack());
    QTRY_VERIFY(editor.isNull());
}

namespace {

// loadResource is protected; the probe calls it the way the document does.
class PreviewProbe : public MarkdownPreview
{
public:
    using MarkdownPreview::loadResource;
};

// Opens the FIFO for writing once the deadline passes, which releases a
// reader blocked in open(2). Without a blocked reader the open fails (ENXIO)
// and it keeps trying until stop, so it never blocks itself.
class FifoReleaser
{
public:
    FifoReleaser(const QString &path, int afterMs)
        : m_thread([this, path, afterMs]() { run(QFile::encodeName(path), afterMs); }) {}
    ~FifoReleaser()
    {
        m_stop = true;
        m_thread.join();
    }

private:
    void run(const QByteArray &path, int afterMs)
    {
        QElapsedTimer clock;
        clock.start();
        while (!m_stop) {
            if (clock.elapsed() >= afterMs) {
                const int fd = ::open(path.constData(), O_WRONLY | O_NONBLOCK);
                if (fd >= 0) {
                    ::close(fd);
                    return;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    std::atomic<bool> m_stop{false};
    std::thread m_thread;
};

} // namespace

// Item 7: a Markdown image pointing at a FIFO froze the UI: the format probe
// (QImageReader::imageFormat) opened it, and open(2) on a FIFO blocks until a
// writer appears. Only regular files are read now.
void TestD2SessionFiles::markdownImageOnFifoDoesNotBlock()
{
    regression::TempDir dir;
    const QString fifo = dir.filePath("pipe.png");
    QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
    PreviewProbe preview;
    QElapsedTimer clock;
    clock.start();
    QVariant image;
    {
        FifoReleaser releaser(fifo, 1500);
        preview.render(QStringLiteral("text\n"), dir.path());
        image = preview.loadResource(QTextDocument::ImageResource, QUrl(QStringLiteral("pipe.png")));
    }
    const qint64 blockedMs = clock.elapsed();
    QVERIFY2(blockedMs < 1000, qPrintable(QStringLiteral("blocked for %1 ms").arg(blockedMs)));
    QVERIFY(image.isNull());
}
