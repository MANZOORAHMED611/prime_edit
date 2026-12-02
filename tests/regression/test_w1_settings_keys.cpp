// W1 R6 (spec 2026-12-01-dead-code-wire-or-remove.md, sections 3.1 and 5):
// editor.minimap, files.trimTrailingWhitespace and files.insertFinalNewline
// had no reader, so they are no longer read or written. An old settings.json
// that holds them still loads, its live keys still apply, and the next save
// drops the three. A save never rewrites the file's text, whatever those
// stale keys say.
#include "support.h"

#include "core/documentmanager.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "utils/settings.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

QString settingsFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
           + QStringLiteral("/settings.json");
}

// A settings.json as 1.1.5 wrote it: the three retired keys, set away from
// their old defaults, next to a live key (tabWidth) with a non-default value.
bool writeOldSettings()
{
    QJsonObject editor;
    editor[QStringLiteral("minimap")] = false;
    editor[QStringLiteral("tabWidth")] = 7;
    QJsonObject files;
    files[QStringLiteral("trimTrailingWhitespace")] = true;
    files[QStringLiteral("insertFinalNewline")] = true;
    files[QStringLiteral("encoding")] = QStringLiteral("UTF-8");
    QJsonObject root;
    root[QStringLiteral("editor")] = editor;
    root[QStringLiteral("files")] = files;
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
    return regression::writeBytes(settingsFile(), QJsonDocument(root).toJson());
}

QJsonObject readSettings()
{
    return QJsonDocument::fromJson(regression::readBytes(settingsFile())).object();
}

} // namespace

class TestW1SettingsKeys : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void retiredKeysLoadAndDropOutAtNextSave();
    void saveKeepsTrailingSpacesAndMissingFinalNewline();
};

void TestW1SettingsKeys::cleanup()
{
    DocumentManager::instance().closeAllDocuments();
    QFile::remove(settingsFile());
    Settings::instance().reset();
}

// R6: the live key applies, and the next save omits the three retired keys.
void TestW1SettingsKeys::retiredKeysLoadAndDropOutAtNextSave()
{
    QVERIFY(writeOldSettings());
    Settings &s = Settings::instance();
    s.load();
    QCOMPARE(s.tabWidth(), 7);

    s.save();
    const QJsonObject root = readSettings();
    const QJsonObject editor = root.value(QStringLiteral("editor")).toObject();
    const QJsonObject files = root.value(QStringLiteral("files")).toObject();
    QCOMPARE(editor.value(QStringLiteral("tabWidth")).toInt(), 7);
    QVERIFY2(!editor.contains(QStringLiteral("minimap")), "editor.minimap still written");
    QVERIFY2(!files.contains(QStringLiteral("trimTrailingWhitespace")),
             "files.trimTrailingWhitespace still written");
    QVERIFY2(!files.contains(QStringLiteral("insertFinalNewline")),
             "files.insertFinalNewline still written");
}

// R6 / R10 guarantee: with the stale keys stored as true, a save writes the
// text exactly as edited, trailing spaces kept and no final newline added.
void TestW1SettingsKeys::saveKeepsTrailingSpacesAndMissingFinalNewline()
{
    QVERIFY(writeOldSettings());
    Settings::instance().load();
    regression::TempDir dir;
    const QString path = dir.filePath(QStringLiteral("spaces.txt"));
    QVERIFY(regression::writeBytes(path, QByteArray("a  \nb  ")));

    MainWindow mw;
    Editor *editor = mw.openFile(path);
    QVERIFY(editor);
    moveTo(editor, 0);
    typeText(editor, QStringLiteral("Z"));
    mw.saveFile();
    QCOMPARE(regression::readBytes(path), QByteArray("Za  \nb  "));
}

PRIMEEDIT_REGRESSION_MAIN(TestW1SettingsKeys)

#include "test_w1_settings_keys.moc"
