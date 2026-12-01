#ifndef LANGUAGEMANAGER_H
#define LANGUAGEMANAGER_H

#include <QString>
#include <QStringList>
#include <QMap>

class LanguageManager
{
public:
    static LanguageManager &instance();

    QString languageForExtension(const QString &extension) const;
    QString languageForFilename(const QString &filename) const;
    QString languageForShebang(const QString &shebang) const;
    // The language a file opens in: its file name (Makefile, CMakeLists.txt,
    // .gitignore), then its extension, then the shebang on its first line.
    QString languageForFile(const QString &path, const QString &firstLine) const;

    QStringList availableLanguages() const;
    QStringList extensionsForLanguage(const QString &language) const;

    QString detectLanguage(const QString &filename, const QString &content) const;
    // A language named on the command line (-l): a PrimeEdit language name in
    // any case, a file extension (cpp, cs, js), or Notepad++'s "normal" for
    // plain text. Empty when it names no known language.
    QString resolveLanguageName(const QString &name) const;
    QString definitionPath(const QString &language) const;

private:
    LanguageManager();
    void initMappings();
    void initConfigFileMappings();

    QStringList m_menuOnlyLanguages;
    QMap<QString, QString> m_extensionToLanguage;
    QMap<QString, QStringList> m_languageToExtensions;
    QMap<QString, QString> m_filenameToLanguage;
    QMap<QString, QString> m_shebangToLanguage;
};

#endif // LANGUAGEMANAGER_H
