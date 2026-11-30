// Sweep finding B4 (spec docs/superpowers/specs/2026-11-26-phase1-data-loss-fixes.md
// D12): "a file without write permission" is one of the read-only causes the
// Editor mirrors. A 0444 file opened through MainWindow refuses every keystroke
// and every edit action, and says why. A writable file in an unwritable
// directory is not read-only: it keeps the D7 "Save directly" flow.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/notificationbar.h"

#include <QAction>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QLabel>

#include <functional>
#include <utility>

namespace {

constexpr QFile::Permissions kReadOnlyFile = QFile::ReadOwner | QFile::ReadGroup | QFile::ReadOther;
constexpr QFile::Permissions kReadOnlyDir = kReadOnlyFile | QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
const QByteArray kOriginal("beta\nalpha\n    gamma\n");

// Restores a scratch path's mode on scope exit so TempDir can remove it.
struct ModeRestorer {
    QString path;
    ~ModeRestorer() { QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner); }
};

bool showActive(QWidget &w)
{
    w.show();
    w.activateWindow();
    return QTest::qWaitForWindowActive(&w);
}

QAction *actionNamed(MainWindow &mw, const QString &label)
{
    for (QAction *a : mw.findChildren<QAction*>()) {
        if (a->text().remove(QLatin1Char('&')) == label) return a;
    }
    return nullptr;
}

QString notificationText(MainWindow &mw)
{
    auto *bar = mw.findChild<NotificationBar*>();
    if (!bar || !bar->isVisible()) return QString();
    QStringList parts;
    for (QLabel *label : bar->findChildren<QLabel*>()) parts << label->text();
    return parts.join(QLatin1Char(' '));
}

using Step = std::pair<QString, std::function<void(Editor *)>>;

// Keystrokes and chords: what a user types into the editor itself.
QList<Step> keySteps()
{
    return {
        {QStringLiteral("typing"), [](Editor *e) { typeText(e, QStringLiteral("typed")); }},
        {QStringLiteral("Enter"), [](Editor *e) { keyChord(e, Qt::Key_Return); }},
        {QStringLiteral("Tab"), [](Editor *e) { keyChord(e, Qt::Key_Tab); }},
        {QStringLiteral("Backspace"), [](Editor *e) { moveTo(e, 3); keyChord(e, Qt::Key_Backspace); }},
        {QStringLiteral("Delete"), [](Editor *e) { moveTo(e, 0); keyChord(e, Qt::Key_Delete); }},
        {QStringLiteral("Ctrl+V"), [](Editor *e) { keyChord(e, Qt::Key_V, Qt::ControlModifier); }},
        {QStringLiteral("Ctrl+Shift+D"), [](Editor *e) { keyChord(e, Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier); }},
        {QStringLiteral("Ctrl+Shift+K"), [](Editor *e) { keyChord(e, Qt::Key_K, Qt::ControlModifier | Qt::ShiftModifier); }},
        {QStringLiteral("Alt+Down"), [](Editor *e) { moveTo(e, 0); keyChord(e, Qt::Key_Down, Qt::AltModifier); }},
        {QStringLiteral("Alt+Up"), [](Editor *e) { moveTo(e, 6); keyChord(e, Qt::Key_Up, Qt::AltModifier); }},
    };
}

// Menu actions, triggered the way the menu does it, from the start of line 1.
QStringList menuActions()
{
    return {QStringLiteral("Paste"), QStringLiteral("Duplicate Line"), QStringLiteral("Delete Line"),
            QStringLiteral("Move Line Down"), QStringLiteral("Move Line Up"), QStringLiteral("Toggle Comment"),
            QStringLiteral("Sort Lines Lexicographically Ascending"), QStringLiteral("Join Lines"),
            QStringLiteral("UPPERCASE"), QStringLiteral("Increase Line Indent"),
            QStringLiteral("Date Time (short)")};
}

} // namespace

class TestReadOnlyFile : public QObject
{
    Q_OBJECT

private:
    void checkUnchanged(Editor *editor, const QString &path, const QString &step)
    {
        const QByteArray what = step.toUtf8();
        QVERIFY2(editor->rawText() == QString::fromUtf8(kOriginal), ("text changed by " + what).constData());
        QVERIFY2(!editor->document()->isModified(), ("modified set by " + what).constData());
        QVERIFY2(!contentModified(editor), ("editor modified set by " + what).constData());
        QCOMPARE(regression::readBytes(path), kOriginal);
    }

private slots:
    void cleanup()
    {
        DocumentManager::instance().closeAllDocuments();
        Document::setSizeThresholdsForTest(Document::MEDIUM_FILE_THRESHOLD, Document::LARGE_FILE_THRESHOLD);
        Document::setLongLineThresholdForTest(-1);
    }

    void fileWithoutWritePermissionOpensReadOnly()
    {
        regression::TempDir tmp;
        const QString path = tmp.filePath(QStringLiteral("readonly.py"));
        QVERIFY(regression::writeBytes(path, kOriginal));
        QVERIFY(QFile::setPermissions(path, kReadOnlyFile));
        ModeRestorer restore{path};

        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        QVERIFY2(editor->document()->isReadOnly(), "a 0444 file opened writable in the Document");
        QVERIFY2(editor->isReadOnly(), "the editor does not mirror the 0444 file's read-only state");
        QVERIFY2(notificationText(mw).contains(QStringLiteral("read-only")),
                 qPrintable(QStringLiteral("no read-only notice on open: '%1'").arg(notificationText(mw))));
    }

    void fileWithoutWritePermissionRefusesKeystrokes()
    {
        regression::TempDir tmp;
        const QString path = tmp.filePath(QStringLiteral("readonly.py"));
        QVERIFY(regression::writeBytes(path, kOriginal));
        QVERIFY(QFile::setPermissions(path, kReadOnlyFile));
        ModeRestorer restore{path};
        QApplication::clipboard()->setText(QStringLiteral("pasted"));

        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        editor->setFocus();
        for (const Step &step : keySteps()) {
            moveTo(editor, 0);
            step.second(editor);
            checkUnchanged(editor, path, step.first);
            if (QTest::currentTestFailed()) return;
        }
    }

    void fileWithoutWritePermissionRefusesEditActions()
    {
        regression::TempDir tmp;
        const QString path = tmp.filePath(QStringLiteral("readonly.py"));
        QVERIFY(regression::writeBytes(path, kOriginal));
        QVERIFY(QFile::setPermissions(path, kReadOnlyFile));
        ModeRestorer restore{path};
        QApplication::clipboard()->setText(QStringLiteral("pasted"));

        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        for (const QString &label : menuActions()) {
            QAction *action = actionNamed(mw, label);
            QVERIFY2(action, qPrintable(QStringLiteral("no action '%1'").arg(label)));
            moveTo(editor, 0);
            action->trigger();
            checkUnchanged(editor, path, label);
            if (QTest::currentTestFailed()) return;
        }
        // Sort and case conversion with a whole-document selection.
        for (const QString &label : {QStringLiteral("Sort Lines Lexicographically Ascending"),
                                     QStringLiteral("UPPERCASE")}) {
            selectRange(editor, 0, editor->textLength());
            actionNamed(mw, label)->trigger();
            checkUnchanged(editor, path, label + QStringLiteral(" (selection)"));
            if (QTest::currentTestFailed()) return;
        }
    }

    // The B4 distinction: an unwritable directory does not make its writable
    // file read-only (D7 offers "Save directly" for it instead).
    void writableFileInUnwritableDirectoryStaysEditable()
    {
        regression::TempDir tmp;
        const QString dir = tmp.filePath(QStringLiteral("locked-dir"));
        QVERIFY(QDir().mkpath(dir));
        const QString path = dir + QStringLiteral("/note.txt");
        QVERIFY(regression::writeBytes(path, kOriginal));
        QVERIFY(QFile::setPermissions(dir, kReadOnlyDir));
        ModeRestorer restore{dir};

        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        QVERIFY(!editor->document()->isReadOnly());
        QVERIFY(!editor->isReadOnly());
        editor->setFocus();
        moveTo(editor, 0);
        typeText(editor, QStringLiteral("x"));
        QVERIFY(editor->rawText().startsWith(QLatin1Char('x')));
        QVERIFY(editor->document()->isModified());
    }

    // Notepad++ parity and 1.0.2 behaviour: a file you may not write can still
    // be saved elsewhere. The tab then follows the copy and becomes editable.
    void saveAsFromWriteProtectedFileWritesCopyAndBecomesEditable()
    {
        regression::TempDir tmp;
        const QString path = tmp.filePath(QStringLiteral("readonly.py"));
        const QString copy = tmp.filePath(QStringLiteral("copy.py"));
        QVERIFY(regression::writeBytes(path, kOriginal));
        QVERIFY(QFile::setPermissions(path, kReadOnlyFile));
        ModeRestorer restore{path};

        MainWindow mw;
        QVERIFY(showActive(mw));
        Editor *editor = mw.openFile(path);
        QVERIFY(editor);
        Document *doc = editor->document();
        QVERIFY(doc->isReadOnly());

        QCOMPARE(doc->saveAs(copy), SaveResult::Ok);
        QCOMPARE(regression::readBytes(copy), kOriginal);
        QCOMPARE(regression::readBytes(path), kOriginal);
        QCOMPARE(doc->filePath(), copy);
        QVERIFY2(!doc->isReadOnly(), "the document stayed read-only after Save As to a writable path");
        QVERIFY2(!editor->isReadOnly(), "the tab stayed read-only after Save As to a writable path");
        editor->setFocus();
        moveTo(editor, 0);
        typeText(editor, QStringLiteral("x"));
        QVERIFY(editor->rawText().startsWith(QLatin1Char('x')));
        QVERIFY(doc->isModified());
        QCOMPARE(doc->save(), SaveResult::Ok);
        QCOMPARE(regression::readBytes(copy), QByteArray("x") + kOriginal);
        QCOMPARE(regression::readBytes(path), kOriginal);
    }

    // Save, and Save As onto the same unwritable file, stay refused.
    void saveOfWriteProtectedFileStaysRefused()
    {
        regression::TempDir tmp;
        const QString path = tmp.filePath(QStringLiteral("readonly.py"));
        QVERIFY(regression::writeBytes(path, kOriginal));
        QVERIFY(QFile::setPermissions(path, kReadOnlyFile));
        ModeRestorer restore{path};

        Document doc;
        QVERIFY(doc.load(path));
        QCOMPARE(doc.save(), SaveResult::ReadOnly);
        QVERIFY2(doc.lastError().contains(QStringLiteral("read-only")), qPrintable(doc.lastError()));
        QCOMPARE(doc.saveAs(path), SaveResult::ReadOnly);
        QCOMPARE(doc.saveAs(tmp.filePath(QStringLiteral("./readonly.py"))), SaveResult::ReadOnly);
        QVERIFY(doc.isReadOnly());
        QCOMPARE(regression::readBytes(path), kOriginal);
    }

    // Every other read-only cause keeps refusing Save As, also with 0444 on top.
    void otherReadOnlyCausesStillRefuseSaveAs_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<int>("tier");  // 0 normal, 1 partial view, 2 long-line view
        QTest::addColumn<bool>("lockFile");
        QTest::addColumn<int>("expected");
        const QByteArray lossy("\xFF\xFEh\0i\0\x00\xD8!\0\n\0", 12);
        const QByteArray lines = QByteArray("abcdefghij\n").repeated(40);
        const int readOnly = int(SaveResult::ReadOnly);
        const int partial = int(SaveResult::PartialView);
        QTest::newRow("lossy decode") << lossy << 0 << false << readOnly;
        QTest::newRow("lossy decode, 0444") << lossy << 0 << true << readOnly;
        QTest::newRow("partial view") << lines << 1 << false << partial;
        QTest::newRow("partial view, 0444") << lines << 1 << true << partial;
        QTest::newRow("long-line view") << QByteArray(400, 'm') << 2 << false << partial;
        QTest::newRow("long-line view, 0444") << QByteArray(400, 'm') << 2 << true << partial;
    }

    void otherReadOnlyCausesStillRefuseSaveAs()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(int, tier);
        QFETCH(bool, lockFile);
        QFETCH(int, expected);
        regression::TempDir tmp;
        const QString path = tmp.filePath(QStringLiteral("source.txt"));
        const QString copy = tmp.filePath(QStringLiteral("copy.txt"));
        QVERIFY(regression::writeBytes(path, bytes));
        if (lockFile) QVERIFY(QFile::setPermissions(path, kReadOnlyFile));
        ModeRestorer restore{path};
        if (tier == 1) Document::setSizeThresholdsForTest(100, 200);
        if (tier == 2) Document::setLongLineThresholdForTest(100);

        Document doc;
        QVERIFY(doc.load(path));
        QVERIFY(doc.isReadOnly());
        QCOMPARE(int(doc.saveAs(copy)), expected);
        QVERIFY(!QFile::exists(copy));
        QVERIFY(doc.isReadOnly());
        QCOMPARE(doc.filePath(), path);
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestReadOnlyFile)

#include "test_readonly_file.moc"
