#include "theme.h"
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QStandardPaths>
#include <QApplication>
#include <QFileInfo>
#include <QSaveFile>

#include "utils/fileutils.h"

namespace {

struct ColorField {
    const char *key;
    QColor Theme::*member;
};

// Every colour a theme file holds: its JSON key and the Theme member.
const ColorField kColorFields[] = {
    // Editor colors
    {"background", &Theme::background},
    {"foreground", &Theme::foreground},
    {"selectionBackground", &Theme::selectionBackground},
    {"selectionForeground", &Theme::selectionForeground},
    {"currentLineBackground", &Theme::currentLineBackground},
    {"lineNumberForeground", &Theme::lineNumberForeground},
    {"lineNumberBackground", &Theme::lineNumberBackground},
    // Syntax colors
    {"keyword", &Theme::keyword},
    {"string", &Theme::string},
    {"comment", &Theme::comment},
    {"number", &Theme::number},
    {"function", &Theme::function},
    {"type", &Theme::type},
    {"variable", &Theme::variable},
    {"operator", &Theme::operator_},
    // UI colors
    {"menuBackground", &Theme::menuBackground},
    {"menuForeground", &Theme::menuForeground},
    {"toolbarBackground", &Theme::toolbarBackground},
    {"statusBarBackground", &Theme::statusBarBackground},
    {"statusBarForeground", &Theme::statusBarForeground},
    {"tabActiveBackground", &Theme::tabActiveBackground},
    {"tabInactiveBackground", &Theme::tabInactiveBackground},
    {"tabForeground", &Theme::tabForeground},
    // Accent colors
    {"accentPrimary", &Theme::accentPrimary},
    {"accentSecondary", &Theme::accentSecondary},
    {"borderColor", &Theme::borderColor},
    // Gutter colors
    {"foldMarginBackground", &Theme::foldMarginBackground},
    {"bookmarkMarginBackground", &Theme::bookmarkMarginBackground},
    // Editor feature colors
    {"indentGuideColor", &Theme::indentGuideColor},
    {"whitespaceColor", &Theme::whitespaceColor},
    {"markHighlightColor", &Theme::markHighlightColor},
    {"bracketMatchBackground", &Theme::bracketMatchBackground},
    {"bracketErrorBackground", &Theme::bracketErrorBackground},
    // Diagnostic colors
    {"errorForeground", &Theme::errorForeground},
    {"warningForeground", &Theme::warningForeground},
    {"infoForeground", &Theme::infoForeground},
    {"hintForeground", &Theme::hintForeground},
};

} // namespace

// Theme JSON conversion
QJsonObject Theme::toJson() const
{
    QJsonObject obj;
    obj["name"] = name;
    obj["author"] = author;
    obj["isDark"] = isDark;
    for (const ColorField &field : kColorFields)
        obj[field.key] = (this->*field.member).name();
    // No selection foreground (keep syntax colours) is "", not QColor().name()'s black.
    obj["selectionForeground"] = selectionForeground.isValid() ? selectionForeground.name() : QString();
    return obj;
}

Theme Theme::fromJson(const QJsonObject &json)
{
    Theme theme;
    theme.name = json["name"].toString();
    theme.author = json["author"].toString();
    theme.isDark = json["isDark"].toBool();
    for (const ColorField &field : kColorFields)
        theme.*field.member = QColor(json[field.key].toString());
    return theme;
}

QString Theme::toStyleSheet() const
{
    QString qss;
    qss += QString("QMainWindow { background-color: %1; }\n").arg(background.name());
    qss += QString("QMenuBar { background-color: %1; color: %2; }\n")
        .arg(menuBackground.name(), menuForeground.name());
    qss += QString("QMenuBar::item:selected { background-color: %1; color: %2; }\n")
        .arg(accentPrimary.name(), menuForeground.name());
    qss += QString("QMenu { background-color: %1; color: %2; }\n")
        .arg(menuBackground.name(), menuForeground.name());
    qss += QString("QMenu::item:selected { background-color: %1; color: %2; }\n")
        .arg(accentPrimary.name(), menuForeground.name());
    qss += QString("QToolBar { background-color: %1; border: none; }\n")
        .arg(toolbarBackground.name());
    qss += QString("QStatusBar { background-color: %1; color: %2; }\n")
        .arg(statusBarBackground.name(), statusBarForeground.name());
    qss += QString("QTabBar::tab { background-color: %1; color: %2; }\n")
        .arg(tabInactiveBackground.name(), tabForeground.name());
    qss += QString("QTabBar::tab:selected { background-color: %1; }\n")
        .arg(tabActiveBackground.name());
    return qss;
}

ThemeManager::ThemeManager()
{
    loadBuiltInThemes();
    m_currentTheme = Theme::notepadpp();  // Set Notepad++ as default theme
}

ThemeManager::~ThemeManager()
{
}

ThemeManager& ThemeManager::instance()
{
    static ThemeManager instance;
    return instance;
}

void ThemeManager::loadBuiltInThemes()
{
    m_themes["Olive"] = Theme::olive();
    m_themes["Default Dark"] = Theme::defaultDark();
    m_themes["Default Light"] = Theme::defaultLight();
    m_themes["Monokai"] = Theme::monokai();
    m_themes["Dracula"] = Theme::dracula();
    m_themes["Nord"] = Theme::nord();
    m_themes["Solarized Dark"] = Theme::solarizedDark();
    m_themes["Solarized Light"] = Theme::solarizedLight();
    m_themes["Notepad++"] = Theme::notepadpp();
}

namespace {

const QStringList &builtInThemeNames()
{
    static const QStringList names = {
        QStringLiteral("Default Dark"), QStringLiteral("Default Light"), QStringLiteral("Olive"),
        QStringLiteral("Monokai"), QStringLiteral("Dracula"), QStringLiteral("Nord"),
        QStringLiteral("Solarized Dark"), QStringLiteral("Solarized Light"), QStringLiteral("Notepad++")};
    return names;
}

// File-name stem for a theme that has no file yet (spec §3.3 T1b): only
// [A-Za-z0-9 _-], at most 64 characters. A name with nothing usable (empty,
// "." or "..") becomes "theme". Loaded themes keep their own file name.
QString themeSlug(const QString &name)
{
    QString slug;
    for (const QChar c : name) {
        const ushort u = c.unicode();
        if (u < 128 && (c.isLetterOrNumber() || c == QLatin1Char(' ') || c == QLatin1Char('_')
                        || c == QLatin1Char('-'))) {
            slug += c;
        }
    }
    slug = slug.trimmed().left(64).trimmed();
    return slug.isEmpty() ? QStringLiteral("theme") : slug;
}

} // namespace

bool ThemeManager::isBuiltInTheme(const QString &name)
{
    return builtInThemeNames().contains(name);
}

void ThemeManager::loadThemes()
{
    QString dir = themesDirectory();
    QDir themesDir(dir);

    if (!themesDir.exists()) {
        return;
    }

    QStringList themeFiles = themesDir.entryList(QStringList() << "*.json", QDir::Files);
    for (const QString &fileName : themeFiles) {
        QString filePath = themesDir.absoluteFilePath(fileName);
        QFile file(filePath);
        if (file.open(QIODevice::ReadOnly)) {
            QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
            Theme theme = Theme::fromJson(doc.object());
            // Only a parsed, named theme is listed and owns its file: saving
            // must never overwrite a file this loader could not read (T1a).
            if (doc.isObject() && !theme.name.isEmpty()) {
                theme.name = loadedThemeName(theme.name, filePath);
                m_themes[theme.name] = theme;
                m_themeFiles[theme.name] = filePath;
            }
        }
    }
    emit themesChanged();
}

// A user file never replaces a built-in theme or another file's theme: a
// name that a built-in or a different file already has is listed as
// "<name> (imported)", "<name> (imported 2)", ..., as Import names it, and
// the file is left as it is. A reload finds the name it got the first time.
QString ThemeManager::loadedThemeName(const QString &name, const QString &filePath) const
{
    for (auto it = m_themeFiles.cbegin(); it != m_themeFiles.cend(); ++it) {
        if (it.value() == filePath
            && (it.key() == name || it.key().startsWith(name + QStringLiteral(" (imported")))) {
            return it.key();
        }
    }
    const QString owner = m_themeFiles.value(name);
    if (!isBuiltInTheme(name) && (owner.isEmpty() || owner == filePath)) {
        return name;
    }
    return unusedImportName(name);
}

bool ThemeManager::saveTheme(const Theme &theme, QString *error)
{
    auto fail = [error](const QString &why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (isBuiltInTheme(theme.name)) {
        return fail(tr("'%1' is a built-in theme and cannot be overwritten.").arg(theme.name));
    }
    if (!FileUtils::ensurePrivateDir(themesDirectory())) {
        return fail(tr("Cannot create the themes folder %1.").arg(themesDirectory()));
    }
    const QString path = m_themeFiles.contains(theme.name) ? m_themeFiles.value(theme.name)
                                                           : newThemePath(theme.name);
    if (!isInsideThemesDirectory(path)) {
        return fail(tr("%1 is not inside the themes folder; nothing was written.").arg(path));
    }
    const QByteArray bytes = QJsonDocument(theme.toJson()).toJson(QJsonDocument::Indented);
    if (!FileUtils::writeFileAtomic(path, bytes)) {
        return fail(tr("Cannot write %1. The previous file is unchanged.").arg(path));
    }
    m_themes[theme.name] = theme;
    m_themeFiles[theme.name] = path;
    emit themesChanged();
    return true;
}

bool ThemeManager::deleteTheme(const QString &name, QString *error)
{
    auto fail = [error](const QString &why) {
        if (error) {
            *error = why;
        }
        return false;
    };
    if (isBuiltInTheme(name)) {
        return fail(tr("'%1' is a built-in theme and cannot be deleted.").arg(name));
    }
    const QString path = m_themeFiles.value(name);
    if (path.isEmpty()) {
        return fail(tr("Theme '%1' has no file.").arg(name));
    }
    if (!isInsideThemesDirectory(path)) {
        return fail(tr("%1 is not inside the themes folder; nothing was deleted.").arg(path));
    }
    if (!QFile::remove(path)) {
        return fail(tr("Cannot delete %1.").arg(path));
    }
    m_themes.remove(name);
    m_themeFiles.remove(name);
    emit themesChanged();
    return true;
}

// <themes>/<slug>.json, or <slug>-2.json, -3, ... when that name is taken by
// any file (another theme's, or one the loader could not read) (T1b).
QString ThemeManager::newThemePath(const QString &name) const
{
    const QString stem = themesDirectory() + QLatin1Char('/') + themeSlug(name);
    const QList<QString> claimed = m_themeFiles.values();
    QString path = stem + QStringLiteral(".json");
    for (int n = 2; QFileInfo::exists(path) || QFileInfo(path).isSymLink() || claimed.contains(path); ++n) {
        path = QStringLiteral("%1-%2.json").arg(stem).arg(n);
    }
    return path;
}

// True when `path`, with every symlink resolved, names an entry directly in
// the canonical themes folder (T1c). A dangling symlink is refused.
bool ThemeManager::isInsideThemesDirectory(const QString &path) const
{
    const QString dir = QFileInfo(themesDirectory()).canonicalFilePath();
    const QFileInfo info(path);
    if (dir.isEmpty() || info.fileName().isEmpty() || info.fileName() == QLatin1String(".")
        || info.fileName() == QLatin1String("..")) {
        return false;
    }
    QString resolved;
    if (info.exists()) {
        resolved = info.canonicalFilePath();
    } else if (!info.isSymLink()) {
        const QString parent = QFileInfo(info.absolutePath()).canonicalFilePath();
        resolved = parent.isEmpty() ? QString() : parent + QLatin1Char('/') + info.fileName();
    }
    return !resolved.isEmpty() && QFileInfo(resolved).absolutePath() == dir;
}

QVector<Theme> ThemeManager::themes() const
{
    return m_themes.values().toVector();
}

Theme ThemeManager::theme(const QString &name) const
{
    return m_themes.value(name, Theme::defaultDark());
}

Theme ThemeManager::currentTheme() const
{
    return m_currentTheme;
}

void ThemeManager::applyTheme(const QString &name)
{
    if (m_themes.contains(name)) {
        applyTheme(m_themes[name]);
    }
}

void ThemeManager::applyTheme(const Theme &theme)
{
    m_currentTheme = theme;
    QString stylesheet = theme.toStyleSheet();
    qApp->setStyleSheet(stylesheet);
    emit themeChanged(m_currentTheme);
}

bool ThemeManager::importTheme(const QString &filePath, QString *importedName, QString *error)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = tr("Cannot read %1.").arg(filePath);
        }
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        if (error) {
            *error = tr("%1 is not a theme file.").arg(filePath);
        }
        return false;
    }
    Theme theme = Theme::fromJson(doc.object());
    // A nameless theme could not be found again after a reload (gate m4).
    if (theme.name.trimmed().isEmpty()) {
        theme.name = QStringLiteral("Imported theme");
    }
    theme.name = unusedImportName(theme.name);
    if (!saveTheme(theme, error)) {
        return false;
    }
    if (importedName) {
        *importedName = theme.name;
    }
    return true;
}

// `name` if no theme (built-in or user) has it, else "<name> (imported)",
// "<name> (imported 2)", ... (T3).
QString ThemeManager::unusedImportName(const QString &name) const
{
    auto taken = [this](const QString &n) { return m_themes.contains(n) || isBuiltInTheme(n); };
    if (!taken(name)) {
        return name;
    }
    QString candidate = QStringLiteral("%1 (imported)").arg(name);
    for (int n = 2; taken(candidate); ++n) {
        candidate = QStringLiteral("%1 (imported %2)").arg(name).arg(n);
    }
    return candidate;
}

bool ThemeManager::exportTheme(const Theme &theme, const QString &filePath)
{
    // A user-chosen destination: atomic, but with the user's usual mode.
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray bytes = QJsonDocument(theme.toJson()).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

QString ThemeManager::themesDirectory() const
{
    QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return dataDir + "/themes";
}
