// 1.2.4 regression tests for the save-time encoding paths: an encoding the
// converter cannot open (#4) and the retry after Save as UTF-8 (#6). Every
// test drives a real MainWindow.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QTimer>

#include <sys/stat.h>

namespace {

// Answers the Nth QMessageBox with the button whose text contains labels[N],
// keeping every box's text and button labels. A box with no such button is a
// miss and is closed with its escape button, so a test fails instead of hanging.
class SequenceAnswerer
{
public:
    explicit SequenceAnswerer(const QStringList &labels) : m_labels(labels)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this]() { answer(); });
        m_timer.start(20);
    }
    int missed() const { return m_missed; }
    int shown() const { return int(m_texts.size()); }
    QStringList texts() const { return m_texts; }
    QStringList buttons() const { return m_buttons; }

private:
    void answer()
    {
        auto *box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box || box->property("answered").toBool()) return;
        box->setProperty("answered", true);
        const QString wanted = m_labels.value(int(m_texts.size()));
        m_texts << box->text();
        QAbstractButton *chosen = nullptr;
        for (QAbstractButton *b : box->buttons()) {
            const QString label = b->text().remove(QLatin1Char('&'));
            m_buttons << label;
            if (!wanted.isEmpty() && !chosen && label.contains(wanted, Qt::CaseInsensitive)) chosen = b;
        }
        if (!chosen) {
            ++m_missed;
            chosen = box->escapeButton() ? box->escapeButton() : box->buttons().value(0);
        }
        if (chosen) chosen->click();
    }

    QTimer m_timer;
    QStringList m_labels;
    QStringList m_texts;
    QStringList m_buttons;
    int m_missed = 0;
};

// Makes a folder refuse new files (so an atomic save cannot make its temp
// file) for the life of the guard; the file inside stays writable.
class LockedFolder
{
public:
    explicit LockedFolder(const QString &path) : m_path(QFile::encodeName(path)) { ::chmod(m_path.constData(), 0555); }
    ~LockedFolder() { ::chmod(m_path.constData(), 0700); }
private:
    QByteArray m_path;
};

bool showActive(QWidget &w)
{
    w.show();
    w.activateWindow();
    return QTest::qWaitForWindowActive(&w);
}

void typeAtEnd(Editor *editor, const QString &text)
{
    editor->setFocus();
    moveTo(editor, editor->textLength());
    typeText(editor, text);
}

QString path(const regression::TempDir &tmp, const char *name) { return tmp.filePath(QString::fromLatin1(name)); }

} // namespace

class TestSaveEncodingRetry : public QObject
{
    Q_OBJECT

private slots:
    void cleanup() { DocumentManager::instance().closeAllDocuments(); }
    void unknownEncodingSaveNeverOffersReplace();
    void saveAsUtf8RetryOffersSaveDirectly();
    void failedSaveAsUtf8KeepsTheOldEncoding();
    void failedSaveAsUtf8KeepsReopenWithEncodingChoice();
};

// 1.2.4 (#4): an encoding the converter cannot open gives a plain error; the
// Replace-with-? choice, which would turn every character into ?, is not shown.
void TestSaveEncodingRetry::unknownEncodingSaveNeverOffersReplace()
{
    regression::TempDir tmp;
    const QString file = path(tmp, "plain.txt");
    const QByteArray bytes("plain\n");
    QVERIFY(regression::writeBytes(file, bytes));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(file);
    QVERIFY(editor);
    editor->document()->setEncoding(QStringLiteral("x-no-such-encoding"));
    typeAtEnd(editor, QStringLiteral("more"));
    const QString typed = editor->rawText();

    SequenceAnswerer answer({QStringLiteral("OK")});
    mw.saveFile();
    QCOMPARE(answer.shown(), 1);
    QCOMPARE(answer.missed(), 0);
    QVERIFY2(answer.texts().value(0).contains(QStringLiteral("x-no-such-encoding")), qPrintable(answer.texts().value(0)));
    for (const QString &button : answer.buttons())
        QVERIFY2(!button.contains(QStringLiteral("Replace")), qPrintable(button));
    QCOMPARE(editor->rawText(), typed);
    QCOMPARE(regression::readBytes(file), bytes);
    QVERIFY(editor->document()->isModified());
}

// 1.2.4 (#6): the save after "Save as UTF-8" gets the same handling as any
// save, so a folder that refuses the temp file still offers Save Directly.
void TestSaveEncodingRetry::saveAsUtf8RetryOffersSaveDirectly()
{
    regression::TempDir tmp;
    const QString folder = path(tmp, "locked");
    QVERIFY(QDir().mkpath(folder));
    const QString file = folder + QStringLiteral("/latin1.txt");
    QVERIFY(regression::writeBytes(file, QByteArray("plain caf\xE9\n")));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(file);
    QVERIFY(editor);
    QCOMPARE(editor->document()->encoding(), QStringLiteral("ISO-8859-1"));
    moveTo(editor, editor->textLength());
    editor->insertText(QStringLiteral("م"));

    LockedFolder locked(folder);
    SequenceAnswerer answer({QStringLiteral("Save as UTF-8"), QStringLiteral("Save Directly")});
    mw.saveFile();
    QCOMPARE(answer.missed(), 0);
    QCOMPARE(answer.shown(), 2);
    QCOMPARE(regression::readBytes(file), QStringLiteral("plain café\nم").toUtf8());
    QCOMPARE(editor->document()->encoding(), QStringLiteral("UTF-8"));
    QVERIFY(!editor->document()->isModified());
}

// 1.2.4 (#6): when the UTF-8 save does not happen, the document keeps the
// encoding it had, so nothing changed behind the user's back.
void TestSaveEncodingRetry::failedSaveAsUtf8KeepsTheOldEncoding()
{
    regression::TempDir tmp;
    const QString folder = path(tmp, "locked");
    QVERIFY(QDir().mkpath(folder));
    const QString file = folder + QStringLiteral("/latin1.txt");
    const QByteArray bytes("plain caf\xE9\n");
    QVERIFY(regression::writeBytes(file, bytes));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(file);
    QVERIFY(editor);
    moveTo(editor, editor->textLength());
    editor->insertText(QStringLiteral("م"));

    LockedFolder locked(folder);
    SequenceAnswerer answer({QStringLiteral("Save as UTF-8"), QStringLiteral("Cancel")});
    mw.saveFile();
    QCOMPARE(answer.missed(), 0);
    QCOMPARE(answer.shown(), 2);
    QCOMPARE(regression::readBytes(file), bytes);
    QCOMPARE(editor->document()->encoding(), QStringLiteral("ISO-8859-1"));
    QVERIFY(editor->document()->isModified());
    // The format-dirty flag went back too: undoing the typed character leaves
    // the document clean, as before the save was tried.
    editor->undo();
    QVERIFY(!editor->document()->isModified());
}

// 1.2.4 (#6): a Reopen with Encoding choice survives a failed Save as UTF-8,
// so a later reload still decodes with it.
void TestSaveEncodingRetry::failedSaveAsUtf8KeepsReopenWithEncodingChoice()
{
    regression::TempDir tmp;
    const QString folder = path(tmp, "locked");
    QVERIFY(QDir().mkpath(folder));
    const QString file = folder + QStringLiteral("/cp1252.txt");
    const QByteArray bytes("plain caf\xE9\n");
    QVERIFY(regression::writeBytes(file, bytes));
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.openFile(file);
    QVERIFY(editor);
    QVERIFY(editor->document()->reloadWithEncoding(QStringLiteral("windows-1252")));
    QCOMPARE(editor->document()->encodingChoice().forced, QStringLiteral("windows-1252"));
    moveTo(editor, editor->textLength());
    editor->insertText(QStringLiteral("م"));

    LockedFolder locked(folder);
    SequenceAnswerer answer({QStringLiteral("Save as UTF-8"), QStringLiteral("Cancel")});
    mw.saveFile();
    QCOMPARE(answer.missed(), 0);
    QCOMPARE(editor->document()->encoding(), QStringLiteral("windows-1252"));
    QCOMPARE(editor->document()->encodingChoice().forced, QStringLiteral("windows-1252"));
    QCOMPARE(regression::readBytes(file), bytes);
}

PRIMEEDIT_REGRESSION_MAIN(TestSaveEncodingRetry)

#include "test_save_encoding_retry.moc"
