#ifndef THEME_H
#define THEME_H

#include <QObject>
#include <QString>
#include <QColor>
#include <QFont>
#include <QJsonObject>
#include <QMap>

struct Theme {
    QString name;
    QString author;
    bool isDark;

    // Editor colors
    QColor background;
    QColor foreground;
    QColor selectionBackground;
    QColor selectionForeground;
    QColor currentLineBackground;
    QColor lineNumberForeground;
    QColor lineNumberBackground;

    // Syntax colors
    QColor keyword;
    QColor string;
    QColor comment;
    QColor number;
    QColor function;
    QColor type;
    QColor variable;
    QColor operator_;

    // UI colors
    QColor menuBackground;
    QColor menuForeground;
    QColor toolbarBackground;
    QColor statusBarBackground;
    QColor statusBarForeground;
    QColor tabActiveBackground;
    QColor tabInactiveBackground;
    QColor tabForeground;

    // Accent colors
    QColor accentPrimary;
    QColor accentSecondary;
    QColor borderColor;

    // Gutter colors
    QColor foldMarginBackground;
    QColor bookmarkMarginBackground;

    // Editor feature colors
    QColor indentGuideColor;
    QColor whitespaceColor;
    QColor markHighlightColor;
    QColor bracketMatchBackground;
    QColor bracketErrorBackground;

    // Diagnostic colors
    QColor errorForeground;
    QColor warningForeground;
    QColor infoForeground;
    QColor hintForeground;

    // Convert to/from JSON
    QJsonObject toJson() const;
    static Theme fromJson(const QJsonObject &json);

    // Generate stylesheet
    QString toStyleSheet() const;

    // Built-in themes
    static Theme defaultLight();
    static Theme defaultDark();
    static Theme olive();
    static Theme solarizedLight();
    static Theme solarizedDark();
    static Theme monokai();
    static Theme dracula();
    static Theme nord();
    static Theme notepadpp();
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    static ThemeManager& instance();

    // Theme management. Loading records each user theme's source file; save
    // and delete act on that file (spec 2026-12-01 §3.3 T1). A theme with no
    // file yet gets a slug of its name. Every write is atomic and 0600 (T2),
    // and a path that resolves outside the themes folder is refused. Built-in
    // themes are read-only (T3). On failure `error` says why.
    void loadThemes();
    bool saveTheme(const Theme &theme, QString *error = nullptr);
    bool deleteTheme(const QString &name, QString *error = nullptr);
    static bool isBuiltInTheme(const QString &name);

    // Get themes
    QVector<Theme> themes() const;
    Theme theme(const QString &name) const;
    Theme currentTheme() const;

    // Apply theme
    void applyTheme(const QString &name);
    void applyTheme(const Theme &theme);

    // Import never overwrites: a name already in use becomes
    // "<name> (imported)", "<name> (imported 2)", ... (T3). `importedName`
    // receives the name it was saved under.
    bool importTheme(const QString &filePath, QString *importedName = nullptr,
                     QString *error = nullptr);
    // Exports `theme` as given: the dialog passes its working copy (T4).
    bool exportTheme(const Theme &theme, const QString &filePath);

signals:
    void themeChanged(const Theme &theme);
    // A theme was loaded, saved (imported) or deleted: lists of themes rebuild.
    void themesChanged();

private:
    ThemeManager();
    ~ThemeManager();

    QString themesDirectory() const;
    void loadBuiltInThemes();
    QString newThemePath(const QString &name) const;
    bool isInsideThemesDirectory(const QString &path) const;
    QString unusedImportName(const QString &name) const;
    QString loadedThemeName(const QString &name, const QString &filePath) const;

    QMap<QString, Theme> m_themes;
    // Theme name -> the file it was loaded from or last saved to.
    QMap<QString, QString> m_themeFiles;
    Theme m_currentTheme;
};

#endif // THEME_H
