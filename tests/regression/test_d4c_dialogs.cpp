#include "test_d4c_dialogs.h"

#include "core/documentmanager.h"
#include "ui/commandpalette.h"
#include "ui/endpointconfigdialog.h"
#include "ui/gitcommitdialog.h"
#include "ui/preferencesdialog.h"
#include "ui/remoteconnectiondialog.h"
#include "ui/searchdialog.h"
#include "ui/themeeditor.h"

#include <QComboBox>
#include <QMetaMethod>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>

#include <memory>
#include <vector>

namespace {

bool runGit(const QString &dir, const QStringList &args)
{
    QProcess git;
    git.setWorkingDirectory(dir);
    git.start(QStringLiteral("git"),
              QStringList{QStringLiteral("-c"), QStringLiteral("user.name=D4c"),
                          QStringLiteral("-c"), QStringLiteral("user.email=d4c@example.invalid")}
                  + args);
    return git.waitForFinished(10000) && git.exitStatus() == QProcess::NormalExit
        && git.exitCode() == 0;
}

bool writeText(const QString &path, const QByteArray &text)
{
    return regression::writeBytes(path, text);
}

// A repository whose status lists one entry per branch of loadFileList:
// added, staged modified, staged deleted, renamed, modified, deleted,
// untracked, and a type change (" T", shown as the raw status letters).
bool buildStatusRepo(const QString &dir)
{
    const QStringList tracked = {QStringLiteral("a.txt"), QStringLiteral("b.txt"),
                                 QStringLiteral("c.txt"), QStringLiteral("d.txt"),
                                 QStringLiteral("r.txt"), QStringLiteral("t.txt")};
    if (!runGit(dir, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("-b"),
                      QStringLiteral("main")}))
        return false;
    for (const QString &name : tracked) {
        if (!writeText(dir + QLatin1Char('/') + name, name.toUtf8() + "\n"))
            return false;
    }
    if (!runGit(dir, {QStringLiteral("add"), QStringLiteral(".")})
        || !runGit(dir, {QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"),
                         QStringLiteral("base")}))
        return false;
    bool ok = writeText(dir + QStringLiteral("/added.txt"), "new\n")
        && writeText(dir + QStringLiteral("/b.txt"), "b changed\n")
        && runGit(dir, {QStringLiteral("add"), QStringLiteral("added.txt"), QStringLiteral("b.txt")})
        && runGit(dir, {QStringLiteral("rm"), QStringLiteral("-q"), QStringLiteral("c.txt")})
        && runGit(dir, {QStringLiteral("mv"), QStringLiteral("r.txt"), QStringLiteral("r2.txt")})
        && writeText(dir + QStringLiteral("/a.txt"), "a changed\n")
        && QFile::remove(dir + QStringLiteral("/d.txt"))
        && writeText(dir + QStringLiteral("/u.txt"), "untracked\n")
        && QFile::remove(dir + QStringLiteral("/t.txt"))
        && QFile::link(QStringLiteral("a.txt"), dir + QStringLiteral("/t.txt"));
    return ok;
}

QString comboState(const QList<QComboBox *> &combos)
{
    QStringList parts;
    for (QComboBox *combo : combos) {
        QStringList items;
        for (int i = 0; i < combo->count(); ++i) items << combo->itemText(i);
        parts << QStringLiteral("[%1] current=%2").arg(items.join(QLatin1Char(',')),
                                                       d4c::quoted(combo->currentText()));
    }
    return parts.join(QStringLiteral("; "));
}

} // namespace

void TestD4cDialogs::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
}

void TestD4cDialogs::commandPaletteTree()
{
    CommandPalette palette;
    D4C_SNAPSHOT("d4c_commandpalette.txt", d4c::WidgetDumper().dump(&palette));
}

void TestD4cDialogs::endpointConfigTree()
{
    EndpointConfigDialog dialog;
    D4C_SNAPSHOT("d4c_endpointconfigdialog.txt", d4c::WidgetDumper().dump(&dialog));
}

void TestD4cDialogs::gitCommitTree()
{
    regression::TempDir repo;
    QVERIFY(repo.isValid());
    QVERIFY(buildStatusRepo(repo.path()));
    GitCommitDialog dialog(repo.path());
    D4C_SNAPSHOT("d4c_gitcommitdialog.txt", d4c::WidgetDumper().dump(&dialog));
}

void TestD4cDialogs::preferencesTree()
{
    PreferencesDialog dialog;
    D4C_SNAPSHOT("d4c_preferencesdialog.txt", d4c::WidgetDumper().dump(&dialog));
}

void TestD4cDialogs::remoteConnectionTree()
{
    RemoteConnectionDialog dialog;
    D4C_SNAPSHOT("d4c_remoteconnectiondialog.txt", d4c::WidgetDumper().dump(&dialog));
}

void TestD4cDialogs::searchDialogTree()
{
    SearchDialog dialog;
    D4C_SNAPSHOT("d4c_searchdialog.txt", d4c::WidgetDumper().dump(&dialog));
}

// Every button but the folder browser ("..." opens a file dialog), clicked in
// creation order: the signals the dialog emits and the history each search
// box holds afterwards.
void TestD4cDialogs::searchDialogButtons()
{
    SearchDialog dialog;
    const QMetaObject *mo = dialog.metaObject();
    std::vector<std::unique_ptr<QSignalSpy>> spies;
    QStringList names;
    for (int i = QDialog::staticMetaObject.methodOffset(); i < mo->methodCount(); ++i) {
        if (mo->method(i).methodType() != QMetaMethod::Signal)
            continue;
        spies.push_back(std::make_unique<QSignalSpy>(&dialog, mo->method(i)));
        names << QString::fromLatin1(mo->method(i).methodSignature());
    }
    const QList<QComboBox *> combos = dialog.findChildren<QComboBox *>();
    QStringList lines;
    int n = 0;
    for (QPushButton *button : dialog.findChildren<QPushButton *>()) {
        if (button->text() == QLatin1String("..."))
            continue;
        dialog.setSearchText(QStringLiteral("text%1").arg(n++));
        for (auto &spy : spies) spy->clear();
        button->click();
        QStringList fired;
        for (size_t s = 0; s < spies.size(); ++s)
            if (!spies[s]->isEmpty()) fired << names.at(int(s)) + QLatin1Char('x')
                    + QString::number(spies[s]->count());
        lines << QStringLiteral("%1: %2 | %3").arg(d4c::quoted(button->text()),
                                                   fired.join(QLatin1Char(' ')), comboState(combos));
    }
    D4C_SNAPSHOT("d4c_searchdialog_buttons.txt", lines.join(QLatin1Char('\n')) + QLatin1Char('\n'));
}

void TestD4cDialogs::themeEditorTree()
{
    ThemeEditorDialog dialog;
    const d4c::ExtraDump colour = [](const QWidget *w) -> QStringList {
        if (auto *button = qobject_cast<const ColorButton *>(w))
            return {QStringLiteral("color: ") + button->color().name(QColor::HexArgb)};
        return {};
    };
    D4C_SNAPSHOT("d4c_themeeditor.txt", d4c::WidgetDumper(colour).dump(&dialog));
}

PRIMEEDIT_REGRESSION_MAIN(TestD4cDialogs)
