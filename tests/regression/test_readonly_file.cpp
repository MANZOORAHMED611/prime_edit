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
    void cleanup() { DocumentManager::instance().closeAllDocuments(); }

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
};

PRIMEEDIT_REGRESSION_MAIN(TestReadOnlyFile)

#include "test_readonly_file.moc"
