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

// Theme JSON conversion
QJsonObject Theme::toJson() const
{
    QJsonObject obj;
    obj["name"] = name;
    obj["author"] = author;
    obj["isDark"] = isDark;

    // Helper lambda to convert QColor to string
    auto colorToString = [](const QColor &c) { return c.name(); };

    // Editor colors
    obj["background"] = colorToString(background);
    obj["foreground"] = colorToString(foreground);
    obj["selectionBackground"] = colorToString(selectionBackground);
    obj["selectionForeground"] = selectionForeground.isValid() ? selectionForeground.name() : QString();  // "" = keep syntax colours
    obj["currentLineBackground"] = colorToString(currentLineBackground);
    obj["lineNumberForeground"] = colorToString(lineNumberForeground);
    obj["lineNumberBackground"] = colorToString(lineNumberBackground);

    // Syntax colors
    obj["keyword"] = colorToString(keyword);
    obj["string"] = colorToString(string);
    obj["comment"] = colorToString(comment);
    obj["number"] = colorToString(number);
    obj["function"] = colorToString(function);
    obj["type"] = colorToString(type);
    obj["variable"] = colorToString(variable);
    obj["operator"] = colorToString(operator_);

    // UI colors
    obj["menuBackground"] = colorToString(menuBackground);
    obj["menuForeground"] = colorToString(menuForeground);
    obj["toolbarBackground"] = colorToString(toolbarBackground);
    obj["statusBarBackground"] = colorToString(statusBarBackground);
    obj["statusBarForeground"] = colorToString(statusBarForeground);
    obj["tabActiveBackground"] = colorToString(tabActiveBackground);
    obj["tabInactiveBackground"] = colorToString(tabInactiveBackground);
    obj["tabForeground"] = colorToString(tabForeground);

    // Accent colors
    obj["accentPrimary"] = colorToString(accentPrimary);
    obj["accentSecondary"] = colorToString(accentSecondary);
    obj["borderColor"] = colorToString(borderColor);

    // Gutter colors
    obj["foldMarginBackground"] = colorToString(foldMarginBackground);
    obj["bookmarkMarginBackground"] = colorToString(bookmarkMarginBackground);

    // Editor feature colors
    obj["indentGuideColor"] = colorToString(indentGuideColor);
    obj["whitespaceColor"] = colorToString(whitespaceColor);
    obj["markHighlightColor"] = colorToString(markHighlightColor);
    obj["bracketMatchBackground"] = colorToString(bracketMatchBackground);
    obj["bracketErrorBackground"] = colorToString(bracketErrorBackground);

    // Diagnostic colors
    obj["errorForeground"] = colorToString(errorForeground);
    obj["warningForeground"] = colorToString(warningForeground);
    obj["infoForeground"] = colorToString(infoForeground);
    obj["hintForeground"] = colorToString(hintForeground);

    return obj;
}

Theme Theme::fromJson(const QJsonObject &json)
{
    Theme theme;
    theme.name = json["name"].toString();
    theme.author = json["author"].toString();
    theme.isDark = json["isDark"].toBool();

    // Helper lambda
    auto stringToColor = [](const QString &s) { return QColor(s); };

    theme.background = stringToColor(json["background"].toString());
    theme.foreground = stringToColor(json["foreground"].toString());
    theme.selectionBackground = stringToColor(json["selectionBackground"].toString());
    theme.selectionForeground = stringToColor(json["selectionForeground"].toString());
    theme.currentLineBackground = stringToColor(json["currentLineBackground"].toString());
    theme.lineNumberForeground = stringToColor(json["lineNumberForeground"].toString());
    theme.lineNumberBackground = stringToColor(json["lineNumberBackground"].toString());

    theme.keyword = stringToColor(json["keyword"].toString());
    theme.string = stringToColor(json["string"].toString());
    theme.comment = stringToColor(json["comment"].toString());
    theme.number = stringToColor(json["number"].toString());
    theme.function = stringToColor(json["function"].toString());
    theme.type = stringToColor(json["type"].toString());
    theme.variable = stringToColor(json["variable"].toString());
    theme.operator_ = stringToColor(json["operator"].toString());

    theme.menuBackground = stringToColor(json["menuBackground"].toString());
    theme.menuForeground = stringToColor(json["menuForeground"].toString());
    theme.toolbarBackground = stringToColor(json["toolbarBackground"].toString());
    theme.statusBarBackground = stringToColor(json["statusBarBackground"].toString());
    theme.statusBarForeground = stringToColor(json["statusBarForeground"].toString());
    theme.tabActiveBackground = stringToColor(json["tabActiveBackground"].toString());
    theme.tabInactiveBackground = stringToColor(json["tabInactiveBackground"].toString());
    theme.tabForeground = stringToColor(json["tabForeground"].toString());

    theme.accentPrimary = stringToColor(json["accentPrimary"].toString());
    theme.accentSecondary = stringToColor(json["accentSecondary"].toString());
    theme.borderColor = stringToColor(json["borderColor"].toString());

    theme.foldMarginBackground = stringToColor(json["foldMarginBackground"].toString());
    theme.bookmarkMarginBackground = stringToColor(json["bookmarkMarginBackground"].toString());

    theme.indentGuideColor = stringToColor(json["indentGuideColor"].toString());
    theme.whitespaceColor = stringToColor(json["whitespaceColor"].toString());
    theme.markHighlightColor = stringToColor(json["markHighlightColor"].toString());
    theme.bracketMatchBackground = stringToColor(json["bracketMatchBackground"].toString());
    theme.bracketErrorBackground = stringToColor(json["bracketErrorBackground"].toString());

    theme.errorForeground = stringToColor(json["errorForeground"].toString());
    theme.warningForeground = stringToColor(json["warningForeground"].toString());
    theme.infoForeground = stringToColor(json["infoForeground"].toString());
    theme.hintForeground = stringToColor(json["hintForeground"].toString());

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

// Built-in themes
Theme Theme::defaultDark()
{
    Theme t;
    t.name = "Default Dark";
    t.author = "PrimeEdit";
    t.isDark = true;

    t.background = QColor("#1e1f22");
    t.foreground = QColor("#bcbec4");
    t.selectionBackground = QColor("#214283");
    t.selectionForeground = QColor("#ffffff");
    t.currentLineBackground = QColor("#26282e");
    t.lineNumberForeground = QColor("#5f636a");
    t.lineNumberBackground = QColor("#1b1c1f");

    t.keyword = QColor("#cf8e6d");
    t.string = QColor("#6aab73");
    t.comment = QColor("#7a7e85");
    t.number = QColor("#2aacb8");
    t.function = QColor("#56a8f5");
    t.type = QColor("#16baac");
    t.variable = QColor("#c77dbb");
    t.operator_ = QColor("#bcbec4");

    t.menuBackground = QColor("#2d2d2d");
    t.menuForeground = QColor("#cccccc");
    t.toolbarBackground = QColor("#2d2d2d");
    t.statusBarBackground = QColor("#007acc");
    t.statusBarForeground = QColor("#ffffff");
    t.tabActiveBackground = QColor("#1e1e1e");
    t.tabInactiveBackground = QColor("#2d2d2d");
    t.tabForeground = QColor("#cccccc");

    t.accentPrimary = QColor("#3574f0");
    t.accentSecondary = QColor("#00a0ff");
    t.borderColor = QColor("#3e3e3e");

    t.foldMarginBackground = QColor("#1b1c1f");
    t.bookmarkMarginBackground = QColor("#1b1c1f");
    t.indentGuideColor = QColor("#313438");
    t.whitespaceColor = QColor("#3c3f44");
    t.markHighlightColor = QColor("#5c4b16");
    t.bracketMatchBackground = QColor("#3b514d");
    t.bracketErrorBackground = QColor("#5e2b2b");

    t.errorForeground = QColor("#f48771");
    t.warningForeground = QColor("#cca700");
    t.infoForeground = QColor("#75beff");
    t.hintForeground = QColor("#eeeeee");

    return t;
}

Theme Theme::defaultLight()
{
    Theme t;
    t.name = "Default Light";
    t.author = "PrimeEdit";
    t.isDark = false;

    t.background = QColor("#ffffff");
    t.foreground = QColor("#1f2328");
    t.selectionBackground = QColor("#cce0fa");
    t.selectionForeground = QColor("#1f2328");
    t.currentLineBackground = QColor("#f4f7fb");
    t.lineNumberForeground = QColor("#9aa2ab");
    t.lineNumberBackground = QColor("#f7f8fa");

    t.keyword = QColor("#0033b3");
    t.string = QColor("#067d17");
    t.comment = QColor("#8c8c8c");
    t.number = QColor("#1750eb");
    t.function = QColor("#00627a");
    t.type = QColor("#008080");
    t.variable = QColor("#871094");
    t.operator_ = QColor("#3a3f44");

    t.menuBackground = QColor("#f3f3f3");
    t.menuForeground = QColor("#000000");
    t.toolbarBackground = QColor("#f3f3f3");
    t.statusBarBackground = QColor("#007acc");
    t.statusBarForeground = QColor("#ffffff");
    t.tabActiveBackground = QColor("#ffffff");
    t.tabInactiveBackground = QColor("#ececec");
    t.tabForeground = QColor("#333333");

    t.accentPrimary = QColor("#0969da");
    t.accentSecondary = QColor("#0098ff");
    t.borderColor = QColor("#d4d4d4");

    t.foldMarginBackground = QColor("#f7f8fa");
    t.bookmarkMarginBackground = QColor("#f7f8fa");
    t.indentGuideColor = QColor("#e6e9ed");
    t.whitespaceColor = QColor("#d0d7de");
    t.markHighlightColor = QColor("#fff1a8");
    t.bracketMatchBackground = QColor("#d6e8fb");
    t.bracketErrorBackground = QColor("#ffd8d6");

    t.errorForeground = QColor("#e51400");
    t.warningForeground = QColor("#bf8803");
    t.infoForeground = QColor("#1a85ff");
    t.hintForeground = QColor("#6c6c6c");

    return t;
}

Theme Theme::olive()
{
    Theme t;
    t.name = "Olive";
    t.author = "PrimeEdit";
    t.isDark = false;

    t.background = QColor("#f8f9f5");
    t.foreground = QColor("#3d4a2c");
    t.selectionBackground = QColor("#c8d5a8");
    t.selectionForeground = QColor("#2a3518");
    t.currentLineBackground = QColor("#eef2e6");
    t.lineNumberForeground = QColor("#7a8f5c");
    t.lineNumberBackground = QColor("#f3f6ec");

    t.keyword = QColor("#556b2f");
    t.string = QColor("#9b6b3f");
    t.comment = QColor("#7a8f5c");
    t.number = QColor("#6b8e23");
    t.function = QColor("#8b7355");
    t.type = QColor("#6b7c58");
    t.variable = QColor("#4a5a3a");
    t.operator_ = QColor("#3d4a2c");

    t.menuBackground = QColor("#eef2e6");
    t.menuForeground = QColor("#3d4a2c");
    t.toolbarBackground = QColor("#dce5c8");
    t.statusBarBackground = QColor("#6b8e23");
    t.statusBarForeground = QColor("#ffffff");
    t.tabActiveBackground = QColor("#f8f9f5");
    t.tabInactiveBackground = QColor("#e5e9dc");
    t.tabForeground = QColor("#3d4a2c");

    t.accentPrimary = QColor("#6b8e23");
    t.accentSecondary = QColor("#8fbc8f");
    t.borderColor = QColor("#b8c89f");

    t.foldMarginBackground = QColor("#eef2e6");
    t.bookmarkMarginBackground = QColor("#f3f6ec");
    t.indentGuideColor = QColor("#c8d5a8");
    t.whitespaceColor = QColor("#b8c89f");
    t.markHighlightColor = QColor("#e6db74");
    t.bracketMatchBackground = QColor("#a8d98a");
    t.bracketErrorBackground = QColor("#d4765b");

    t.errorForeground = QColor("#a0522d");
    t.warningForeground = QColor("#cd853f");
    t.infoForeground = QColor("#6b8e23");
    t.hintForeground = QColor("#7a8f5c");

    return t;
}

Theme Theme::monokai()
{
    Theme t;
    t.name = "Monokai";
    t.author = "Wimer Hazenberg";
    t.isDark = true;

    t.background = QColor("#272822");
    t.foreground = QColor("#f8f8f2");
    t.selectionBackground = QColor("#49483e");
    t.selectionForeground = QColor("#f8f8f2");
    t.currentLineBackground = QColor("#3e3d32");
    t.lineNumberForeground = QColor("#90908a");
    t.lineNumberBackground = QColor("#272822");

    t.keyword = QColor("#f92672");
    t.string = QColor("#e6db74");
    t.comment = QColor("#75715e");
    t.number = QColor("#ae81ff");
    t.function = QColor("#a6e22e");
    t.type = QColor("#66d9ef");
    t.variable = QColor("#f8f8f2");
    t.operator_ = QColor("#f92672");

    t.menuBackground = QColor("#2d2d2d");
    t.menuForeground = QColor("#f8f8f2");
    t.toolbarBackground = QColor("#2d2d2d");
    t.statusBarBackground = QColor("#1e1f1c");
    t.statusBarForeground = QColor("#f8f8f2");
    t.tabActiveBackground = QColor("#272822");
    t.tabInactiveBackground = QColor("#3e3d32");
    t.tabForeground = QColor("#f8f8f2");

    t.accentPrimary = QColor("#f92672");
    t.accentSecondary = QColor("#a6e22e");
    t.borderColor = QColor("#49483e");

    t.foldMarginBackground = QColor("#2d2d2d");
    t.bookmarkMarginBackground = QColor("#272822");
    t.indentGuideColor = QColor("#464741");
    t.whitespaceColor = QColor("#3e3d32");
    t.markHighlightColor = QColor("#544f19");
    t.bracketMatchBackground = QColor("#2e5e1a");
    t.bracketErrorBackground = QColor("#6e1a1a");

    t.errorForeground = QColor("#f92672");
    t.warningForeground = QColor("#e6db74");
    t.infoForeground = QColor("#66d9ef");
    t.hintForeground = QColor("#75715e");

    return t;
}

Theme Theme::dracula()
{
    Theme t;
    t.name = "Dracula";
    t.author = "Zeno Rocha";
    t.isDark = true;

    t.background = QColor("#282a36");
    t.foreground = QColor("#f8f8f2");
    t.selectionBackground = QColor("#44475a");
    t.selectionForeground = QColor("#f8f8f2");
    t.currentLineBackground = QColor("#44475a");
    t.lineNumberForeground = QColor("#6272a4");
    t.lineNumberBackground = QColor("#282a36");

    t.keyword = QColor("#ff79c6");
    t.string = QColor("#f1fa8c");
    t.comment = QColor("#6272a4");
    t.number = QColor("#bd93f9");
    t.function = QColor("#50fa7b");
    t.type = QColor("#8be9fd");
    t.variable = QColor("#f8f8f2");
    t.operator_ = QColor("#ff79c6");

    t.menuBackground = QColor("#21222c");
    t.menuForeground = QColor("#f8f8f2");
    t.toolbarBackground = QColor("#21222c");
    t.statusBarBackground = QColor("#191a21");
    t.statusBarForeground = QColor("#f8f8f2");
    t.tabActiveBackground = QColor("#282a36");
    t.tabInactiveBackground = QColor("#21222c");
    t.tabForeground = QColor("#f8f8f2");

    t.accentPrimary = QColor("#ff79c6");
    t.accentSecondary = QColor("#bd93f9");
    t.borderColor = QColor("#44475a");

    t.foldMarginBackground = QColor("#21222c");
    t.bookmarkMarginBackground = QColor("#282a36");
    t.indentGuideColor = QColor("#44475a");
    t.whitespaceColor = QColor("#3b3e50");
    t.markHighlightColor = QColor("#4a4520");
    t.bracketMatchBackground = QColor("#1a5e2a");
    t.bracketErrorBackground = QColor("#5e1a1a");

    t.errorForeground = QColor("#ff5555");
    t.warningForeground = QColor("#ffb86c");
    t.infoForeground = QColor("#8be9fd");
    t.hintForeground = QColor("#6272a4");

    return t;
}

Theme Theme::nord()
{
    Theme t;
    t.name = "Nord";
    t.author = "Arctic Ice Studio";
    t.isDark = true;

    t.background = QColor("#2e3440");
    t.foreground = QColor("#d8dee9");
    t.selectionBackground = QColor("#434c5e");
    t.selectionForeground = QColor("#d8dee9");
    t.currentLineBackground = QColor("#3b4252");
    t.lineNumberForeground = QColor("#4c566a");
    t.lineNumberBackground = QColor("#2e3440");

    t.keyword = QColor("#81a1c1");
    t.string = QColor("#a3be8c");
    t.comment = QColor("#616e88");
    t.number = QColor("#b48ead");
    t.function = QColor("#88c0d0");
    t.type = QColor("#8fbcbb");
    t.variable = QColor("#d8dee9");
    t.operator_ = QColor("#81a1c1");

    t.menuBackground = QColor("#3b4252");
    t.menuForeground = QColor("#d8dee9");
    t.toolbarBackground = QColor("#3b4252");
    t.statusBarBackground = QColor("#434c5e");
    t.statusBarForeground = QColor("#eceff4");
    t.tabActiveBackground = QColor("#2e3440");
    t.tabInactiveBackground = QColor("#3b4252");
    t.tabForeground = QColor("#d8dee9");

    t.accentPrimary = QColor("#88c0d0");
    t.accentSecondary = QColor("#81a1c1");
    t.borderColor = QColor("#434c5e");

    t.foldMarginBackground = QColor("#3b4252");
    t.bookmarkMarginBackground = QColor("#2e3440");
    t.indentGuideColor = QColor("#434c5e");
    t.whitespaceColor = QColor("#3b4252");
    t.markHighlightColor = QColor("#4a4520");
    t.bracketMatchBackground = QColor("#1a5e3a");
    t.bracketErrorBackground = QColor("#5e2a2a");

    t.errorForeground = QColor("#bf616a");
    t.warningForeground = QColor("#ebcb8b");
    t.infoForeground = QColor("#88c0d0");
    t.hintForeground = QColor("#4c566a");

    return t;
}

Theme Theme::solarizedDark()
{
    Theme t;
    t.name = "Solarized Dark";
    t.author = "Ethan Schoonover";
    t.isDark = true;

    t.background = QColor("#002b36");
    t.foreground = QColor("#839496");
    t.selectionBackground = QColor("#073642");
    t.selectionForeground = QColor("#93a1a1");
    t.currentLineBackground = QColor("#073642");
    t.lineNumberForeground = QColor("#586e75");
    t.lineNumberBackground = QColor("#002b36");

    t.keyword = QColor("#859900");
    t.string = QColor("#2aa198");
    t.comment = QColor("#586e75");
    t.number = QColor("#d33682");
    t.function = QColor("#268bd2");
    t.type = QColor("#b58900");
    t.variable = QColor("#839496");
    t.operator_ = QColor("#859900");

    t.menuBackground = QColor("#073642");
    t.menuForeground = QColor("#839496");
    t.toolbarBackground = QColor("#073642");
    t.statusBarBackground = QColor("#073642");
    t.statusBarForeground = QColor("#93a1a1");
    t.tabActiveBackground = QColor("#002b36");
    t.tabInactiveBackground = QColor("#073642");
    t.tabForeground = QColor("#839496");

    t.accentPrimary = QColor("#268bd2");
    t.accentSecondary = QColor("#2aa198");
    t.borderColor = QColor("#073642");

    t.foldMarginBackground = QColor("#073642");
    t.bookmarkMarginBackground = QColor("#002b36");
    t.indentGuideColor = QColor("#0a4a5a");
    t.whitespaceColor = QColor("#073642");
    t.markHighlightColor = QColor("#3a4a00");
    t.bracketMatchBackground = QColor("#0a4a2a");
    t.bracketErrorBackground = QColor("#5e1a1a");

    t.errorForeground = QColor("#dc322f");
    t.warningForeground = QColor("#b58900");
    t.infoForeground = QColor("#268bd2");
    t.hintForeground = QColor("#586e75");

    return t;
}

Theme Theme::solarizedLight()
{
    Theme t;
    t.name = "Solarized Light";
    t.author = "Ethan Schoonover";
    t.isDark = false;

    t.background = QColor("#fdf6e3");
    t.foreground = QColor("#657b83");
    t.selectionBackground = QColor("#eee8d5");
    t.selectionForeground = QColor("#586e75");
    t.currentLineBackground = QColor("#eee8d5");
    t.lineNumberForeground = QColor("#93a1a1");
    t.lineNumberBackground = QColor("#fdf6e3");

    t.keyword = QColor("#859900");
    t.string = QColor("#2aa198");
    t.comment = QColor("#93a1a1");
    t.number = QColor("#d33682");
    t.function = QColor("#268bd2");
    t.type = QColor("#b58900");
    t.variable = QColor("#657b83");
    t.operator_ = QColor("#859900");

    t.menuBackground = QColor("#eee8d5");
    t.menuForeground = QColor("#657b83");
    t.toolbarBackground = QColor("#eee8d5");
    t.statusBarBackground = QColor("#eee8d5");
    t.statusBarForeground = QColor("#586e75");
    t.tabActiveBackground = QColor("#fdf6e3");
    t.tabInactiveBackground = QColor("#eee8d5");
    t.tabForeground = QColor("#657b83");

    t.accentPrimary = QColor("#268bd2");
    t.accentSecondary = QColor("#2aa198");
    t.borderColor = QColor("#eee8d5");

    t.foldMarginBackground = QColor("#eee8d5");
    t.bookmarkMarginBackground = QColor("#fdf6e3");
    t.indentGuideColor = QColor("#d6cdb5");
    t.whitespaceColor = QColor("#d6cdb5");
    t.markHighlightColor = QColor("#e6db74");
    t.bracketMatchBackground = QColor("#b4deb4");
    t.bracketErrorBackground = QColor("#e8a0a0");

    t.errorForeground = QColor("#dc322f");
    t.warningForeground = QColor("#b58900");
    t.infoForeground = QColor("#268bd2");
    t.hintForeground = QColor("#93a1a1");

    return t;
}

// The selection is Notepad++'s default "Selected text colour"
// (PowerEditor/src/stylers.model.xml): a light grey band under text that keeps
// its syntax colours, so the theme has no selection foreground. toJson writes
// that as "", which fromJson reads back as "none" (QColor().name() would read
// back as black).
Theme Theme::notepadpp()
{
    Theme t;
    t.name = "Notepad++";
    t.author = "Classic";
    t.isDark = false;

    t.background = QColor("#ffffff");
    t.foreground = QColor("#000000");
    t.selectionBackground = QColor("#c0c0c0");
    t.selectionForeground = QColor();
    t.currentLineBackground = QColor("#f1f4f9");
    t.lineNumberForeground = QColor("#8a9099");
    t.lineNumberBackground = QColor("#f5f6f8");

    t.keyword = QColor("#0000ff");
    t.string = QColor("#808080");
    t.comment = QColor("#008000");
    t.number = QColor("#ff8000");
    t.function = QColor("#000080");
    t.type = QColor("#0000ff");
    t.variable = QColor("#000000");
    t.operator_ = QColor("#000080");

    t.menuBackground = QColor("#f0f0f0");
    t.menuForeground = QColor("#000000");
    t.toolbarBackground = QColor("#f0f0f0");
    t.statusBarBackground = QColor("#f0f0f0");
    t.statusBarForeground = QColor("#000000");
    t.tabActiveBackground = QColor("#ffffff");
    t.tabInactiveBackground = QColor("#e8e8e8");
    t.tabForeground = QColor("#000000");

    t.accentPrimary = QColor("#0078d7");
    t.accentSecondary = QColor("#005a9e");
    t.borderColor = QColor("#c0c0c0");

    t.foldMarginBackground = QColor("#f5f6f8");
    t.bookmarkMarginBackground = QColor("#f5f6f8");
    t.indentGuideColor = QColor("#e1e4e8");
    t.whitespaceColor = QColor("#c8ccd2");
    t.markHighlightColor = QColor("#ffff00");
    t.bracketMatchBackground = QColor("#90ee90");
    t.bracketErrorBackground = QColor("#ff6666");

    t.errorForeground = QColor("#ff0000");
    t.warningForeground = QColor("#ff8000");
    t.infoForeground = QColor("#0000ff");
    t.hintForeground = QColor("#808080");

    return t;
}

// ThemeManager implementation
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
