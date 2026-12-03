// The nine built-in themes. Each lists its colours by Theme member, so a
// misspelt field is a compile error; a member left out stays an invalid
// QColor. Split from theme.cpp to keep each file under 500 lines.
#include "theme.h"

#include <initializer_list>
#include <utility>

namespace {

struct PresetIdentity {
    const char *name;
    const char *author;
    bool isDark;
};

using PresetColor = std::pair<QColor Theme::*, const char *>;

Theme presetTheme(const PresetIdentity &identity, std::initializer_list<PresetColor> colors)
{
    Theme t;
    t.name = identity.name;
    t.author = identity.author;
    t.isDark = identity.isDark;
    for (const auto &[member, hex] : colors)
        t.*member = QColor(hex);
    return t;
}

} // namespace

Theme Theme::defaultDark()
{
    return presetTheme({"Default Dark", "PrimeEdit", true}, {
        {&Theme::background, "#1e1f22"},
        {&Theme::foreground, "#bcbec4"},
        {&Theme::selectionBackground, "#214283"},
        {&Theme::selectionForeground, "#ffffff"},
        {&Theme::currentLineBackground, "#26282e"},
        {&Theme::lineNumberForeground, "#5f636a"},
        {&Theme::lineNumberBackground, "#1b1c1f"},

        {&Theme::keyword, "#cf8e6d"},
        {&Theme::string, "#6aab73"},
        {&Theme::comment, "#7a7e85"},
        {&Theme::number, "#2aacb8"},
        {&Theme::function, "#56a8f5"},
        {&Theme::type, "#16baac"},
        {&Theme::variable, "#c77dbb"},
        {&Theme::operator_, "#bcbec4"},

        {&Theme::menuBackground, "#2d2d2d"},
        {&Theme::menuForeground, "#cccccc"},
        {&Theme::toolbarBackground, "#2d2d2d"},
        {&Theme::statusBarBackground, "#007acc"},
        {&Theme::statusBarForeground, "#ffffff"},
        {&Theme::tabActiveBackground, "#1e1e1e"},
        {&Theme::tabInactiveBackground, "#2d2d2d"},
        {&Theme::tabForeground, "#cccccc"},

        {&Theme::accentPrimary, "#3574f0"},
        {&Theme::accentSecondary, "#00a0ff"},
        {&Theme::borderColor, "#3e3e3e"},

        {&Theme::foldMarginBackground, "#1b1c1f"},
        {&Theme::bookmarkMarginBackground, "#1b1c1f"},
        {&Theme::indentGuideColor, "#313438"},
        {&Theme::whitespaceColor, "#3c3f44"},
        {&Theme::markHighlightColor, "#5c4b16"},
        {&Theme::bracketMatchBackground, "#3b514d"},
        {&Theme::bracketErrorBackground, "#5e2b2b"},

        {&Theme::errorForeground, "#f48771"},
        {&Theme::warningForeground, "#cca700"},
        {&Theme::infoForeground, "#75beff"},
        {&Theme::hintForeground, "#eeeeee"},
    });
}

Theme Theme::defaultLight()
{
    return presetTheme({"Default Light", "PrimeEdit", false}, {
        {&Theme::background, "#ffffff"},
        {&Theme::foreground, "#1f2328"},
        {&Theme::selectionBackground, "#cce0fa"},
        {&Theme::selectionForeground, "#1f2328"},
        {&Theme::currentLineBackground, "#f4f7fb"},
        {&Theme::lineNumberForeground, "#9aa2ab"},
        {&Theme::lineNumberBackground, "#f7f8fa"},

        {&Theme::keyword, "#0033b3"},
        {&Theme::string, "#067d17"},
        {&Theme::comment, "#8c8c8c"},
        {&Theme::number, "#1750eb"},
        {&Theme::function, "#00627a"},
        {&Theme::type, "#008080"},
        {&Theme::variable, "#871094"},
        {&Theme::operator_, "#3a3f44"},

        {&Theme::menuBackground, "#f3f3f3"},
        {&Theme::menuForeground, "#000000"},
        {&Theme::toolbarBackground, "#f3f3f3"},
        {&Theme::statusBarBackground, "#007acc"},
        {&Theme::statusBarForeground, "#ffffff"},
        {&Theme::tabActiveBackground, "#ffffff"},
        {&Theme::tabInactiveBackground, "#ececec"},
        {&Theme::tabForeground, "#333333"},

        {&Theme::accentPrimary, "#0969da"},
        {&Theme::accentSecondary, "#0098ff"},
        {&Theme::borderColor, "#d4d4d4"},

        {&Theme::foldMarginBackground, "#f7f8fa"},
        {&Theme::bookmarkMarginBackground, "#f7f8fa"},
        {&Theme::indentGuideColor, "#e6e9ed"},
        {&Theme::whitespaceColor, "#d0d7de"},
        {&Theme::markHighlightColor, "#fff1a8"},
        {&Theme::bracketMatchBackground, "#d6e8fb"},
        {&Theme::bracketErrorBackground, "#ffd8d6"},

        {&Theme::errorForeground, "#e51400"},
        {&Theme::warningForeground, "#bf8803"},
        {&Theme::infoForeground, "#1a85ff"},
        {&Theme::hintForeground, "#6c6c6c"},
    });
}

Theme Theme::olive()
{
    return presetTheme({"Olive", "PrimeEdit", false}, {
        {&Theme::background, "#f8f9f5"},
        {&Theme::foreground, "#3d4a2c"},
        {&Theme::selectionBackground, "#c8d5a8"},
        {&Theme::selectionForeground, "#2a3518"},
        {&Theme::currentLineBackground, "#eef2e6"},
        {&Theme::lineNumberForeground, "#7a8f5c"},
        {&Theme::lineNumberBackground, "#f3f6ec"},

        {&Theme::keyword, "#556b2f"},
        {&Theme::string, "#9b6b3f"},
        {&Theme::comment, "#7a8f5c"},
        {&Theme::number, "#6b8e23"},
        {&Theme::function, "#8b7355"},
        {&Theme::type, "#6b7c58"},
        {&Theme::variable, "#4a5a3a"},
        {&Theme::operator_, "#3d4a2c"},

        {&Theme::menuBackground, "#eef2e6"},
        {&Theme::menuForeground, "#3d4a2c"},
        {&Theme::toolbarBackground, "#dce5c8"},
        {&Theme::statusBarBackground, "#6b8e23"},
        {&Theme::statusBarForeground, "#ffffff"},
        {&Theme::tabActiveBackground, "#f8f9f5"},
        {&Theme::tabInactiveBackground, "#e5e9dc"},
        {&Theme::tabForeground, "#3d4a2c"},

        {&Theme::accentPrimary, "#6b8e23"},
        {&Theme::accentSecondary, "#8fbc8f"},
        {&Theme::borderColor, "#b8c89f"},

        {&Theme::foldMarginBackground, "#eef2e6"},
        {&Theme::bookmarkMarginBackground, "#f3f6ec"},
        {&Theme::indentGuideColor, "#c8d5a8"},
        {&Theme::whitespaceColor, "#b8c89f"},
        {&Theme::markHighlightColor, "#e6db74"},
        {&Theme::bracketMatchBackground, "#a8d98a"},
        {&Theme::bracketErrorBackground, "#d4765b"},

        {&Theme::errorForeground, "#a0522d"},
        {&Theme::warningForeground, "#cd853f"},
        {&Theme::infoForeground, "#6b8e23"},
        {&Theme::hintForeground, "#7a8f5c"},
    });
}

Theme Theme::monokai()
{
    return presetTheme({"Monokai", "Wimer Hazenberg", true}, {
        {&Theme::background, "#272822"},
        {&Theme::foreground, "#f8f8f2"},
        {&Theme::selectionBackground, "#49483e"},
        {&Theme::selectionForeground, "#f8f8f2"},
        {&Theme::currentLineBackground, "#3e3d32"},
        {&Theme::lineNumberForeground, "#90908a"},
        {&Theme::lineNumberBackground, "#272822"},

        {&Theme::keyword, "#f92672"},
        {&Theme::string, "#e6db74"},
        {&Theme::comment, "#75715e"},
        {&Theme::number, "#ae81ff"},
        {&Theme::function, "#a6e22e"},
        {&Theme::type, "#66d9ef"},
        {&Theme::variable, "#f8f8f2"},
        {&Theme::operator_, "#f92672"},

        {&Theme::menuBackground, "#2d2d2d"},
        {&Theme::menuForeground, "#f8f8f2"},
        {&Theme::toolbarBackground, "#2d2d2d"},
        {&Theme::statusBarBackground, "#1e1f1c"},
        {&Theme::statusBarForeground, "#f8f8f2"},
        {&Theme::tabActiveBackground, "#272822"},
        {&Theme::tabInactiveBackground, "#3e3d32"},
        {&Theme::tabForeground, "#f8f8f2"},

        {&Theme::accentPrimary, "#f92672"},
        {&Theme::accentSecondary, "#a6e22e"},
        {&Theme::borderColor, "#49483e"},

        {&Theme::foldMarginBackground, "#2d2d2d"},
        {&Theme::bookmarkMarginBackground, "#272822"},
        {&Theme::indentGuideColor, "#464741"},
        {&Theme::whitespaceColor, "#3e3d32"},
        {&Theme::markHighlightColor, "#544f19"},
        {&Theme::bracketMatchBackground, "#2e5e1a"},
        {&Theme::bracketErrorBackground, "#6e1a1a"},

        {&Theme::errorForeground, "#f92672"},
        {&Theme::warningForeground, "#e6db74"},
        {&Theme::infoForeground, "#66d9ef"},
        {&Theme::hintForeground, "#75715e"},
    });
}

Theme Theme::dracula()
{
    return presetTheme({"Dracula", "Zeno Rocha", true}, {
        {&Theme::background, "#282a36"},
        {&Theme::foreground, "#f8f8f2"},
        {&Theme::selectionBackground, "#44475a"},
        {&Theme::selectionForeground, "#f8f8f2"},
        {&Theme::currentLineBackground, "#44475a"},
        {&Theme::lineNumberForeground, "#6272a4"},
        {&Theme::lineNumberBackground, "#282a36"},

        {&Theme::keyword, "#ff79c6"},
        {&Theme::string, "#f1fa8c"},
        {&Theme::comment, "#6272a4"},
        {&Theme::number, "#bd93f9"},
        {&Theme::function, "#50fa7b"},
        {&Theme::type, "#8be9fd"},
        {&Theme::variable, "#f8f8f2"},
        {&Theme::operator_, "#ff79c6"},

        {&Theme::menuBackground, "#21222c"},
        {&Theme::menuForeground, "#f8f8f2"},
        {&Theme::toolbarBackground, "#21222c"},
        {&Theme::statusBarBackground, "#191a21"},
        {&Theme::statusBarForeground, "#f8f8f2"},
        {&Theme::tabActiveBackground, "#282a36"},
        {&Theme::tabInactiveBackground, "#21222c"},
        {&Theme::tabForeground, "#f8f8f2"},

        {&Theme::accentPrimary, "#ff79c6"},
        {&Theme::accentSecondary, "#bd93f9"},
        {&Theme::borderColor, "#44475a"},

        {&Theme::foldMarginBackground, "#21222c"},
        {&Theme::bookmarkMarginBackground, "#282a36"},
        {&Theme::indentGuideColor, "#44475a"},
        {&Theme::whitespaceColor, "#3b3e50"},
        {&Theme::markHighlightColor, "#4a4520"},
        {&Theme::bracketMatchBackground, "#1a5e2a"},
        {&Theme::bracketErrorBackground, "#5e1a1a"},

        {&Theme::errorForeground, "#ff5555"},
        {&Theme::warningForeground, "#ffb86c"},
        {&Theme::infoForeground, "#8be9fd"},
        {&Theme::hintForeground, "#6272a4"},
    });
}

Theme Theme::nord()
{
    return presetTheme({"Nord", "Arctic Ice Studio", true}, {
        {&Theme::background, "#2e3440"},
        {&Theme::foreground, "#d8dee9"},
        {&Theme::selectionBackground, "#434c5e"},
        {&Theme::selectionForeground, "#d8dee9"},
        {&Theme::currentLineBackground, "#3b4252"},
        {&Theme::lineNumberForeground, "#4c566a"},
        {&Theme::lineNumberBackground, "#2e3440"},

        {&Theme::keyword, "#81a1c1"},
        {&Theme::string, "#a3be8c"},
        {&Theme::comment, "#616e88"},
        {&Theme::number, "#b48ead"},
        {&Theme::function, "#88c0d0"},
        {&Theme::type, "#8fbcbb"},
        {&Theme::variable, "#d8dee9"},
        {&Theme::operator_, "#81a1c1"},

        {&Theme::menuBackground, "#3b4252"},
        {&Theme::menuForeground, "#d8dee9"},
        {&Theme::toolbarBackground, "#3b4252"},
        {&Theme::statusBarBackground, "#434c5e"},
        {&Theme::statusBarForeground, "#eceff4"},
        {&Theme::tabActiveBackground, "#2e3440"},
        {&Theme::tabInactiveBackground, "#3b4252"},
        {&Theme::tabForeground, "#d8dee9"},

        {&Theme::accentPrimary, "#88c0d0"},
        {&Theme::accentSecondary, "#81a1c1"},
        {&Theme::borderColor, "#434c5e"},

        {&Theme::foldMarginBackground, "#3b4252"},
        {&Theme::bookmarkMarginBackground, "#2e3440"},
        {&Theme::indentGuideColor, "#434c5e"},
        {&Theme::whitespaceColor, "#3b4252"},
        {&Theme::markHighlightColor, "#4a4520"},
        {&Theme::bracketMatchBackground, "#1a5e3a"},
        {&Theme::bracketErrorBackground, "#5e2a2a"},

        {&Theme::errorForeground, "#bf616a"},
        {&Theme::warningForeground, "#ebcb8b"},
        {&Theme::infoForeground, "#88c0d0"},
        {&Theme::hintForeground, "#4c566a"},
    });
}

Theme Theme::solarizedDark()
{
    return presetTheme({"Solarized Dark", "Ethan Schoonover", true}, {
        {&Theme::background, "#002b36"},
        {&Theme::foreground, "#839496"},
        {&Theme::selectionBackground, "#073642"},
        {&Theme::selectionForeground, "#93a1a1"},
        {&Theme::currentLineBackground, "#073642"},
        {&Theme::lineNumberForeground, "#586e75"},
        {&Theme::lineNumberBackground, "#002b36"},

        {&Theme::keyword, "#859900"},
        {&Theme::string, "#2aa198"},
        {&Theme::comment, "#586e75"},
        {&Theme::number, "#d33682"},
        {&Theme::function, "#268bd2"},
        {&Theme::type, "#b58900"},
        {&Theme::variable, "#839496"},
        {&Theme::operator_, "#859900"},

        {&Theme::menuBackground, "#073642"},
        {&Theme::menuForeground, "#839496"},
        {&Theme::toolbarBackground, "#073642"},
        {&Theme::statusBarBackground, "#073642"},
        {&Theme::statusBarForeground, "#93a1a1"},
        {&Theme::tabActiveBackground, "#002b36"},
        {&Theme::tabInactiveBackground, "#073642"},
        {&Theme::tabForeground, "#839496"},

        {&Theme::accentPrimary, "#268bd2"},
        {&Theme::accentSecondary, "#2aa198"},
        {&Theme::borderColor, "#073642"},

        {&Theme::foldMarginBackground, "#073642"},
        {&Theme::bookmarkMarginBackground, "#002b36"},
        {&Theme::indentGuideColor, "#0a4a5a"},
        {&Theme::whitespaceColor, "#073642"},
        {&Theme::markHighlightColor, "#3a4a00"},
        {&Theme::bracketMatchBackground, "#0a4a2a"},
        {&Theme::bracketErrorBackground, "#5e1a1a"},

        {&Theme::errorForeground, "#dc322f"},
        {&Theme::warningForeground, "#b58900"},
        {&Theme::infoForeground, "#268bd2"},
        {&Theme::hintForeground, "#586e75"},
    });
}

Theme Theme::solarizedLight()
{
    return presetTheme({"Solarized Light", "Ethan Schoonover", false}, {
        {&Theme::background, "#fdf6e3"},
        {&Theme::foreground, "#657b83"},
        {&Theme::selectionBackground, "#eee8d5"},
        {&Theme::selectionForeground, "#586e75"},
        {&Theme::currentLineBackground, "#eee8d5"},
        {&Theme::lineNumberForeground, "#93a1a1"},
        {&Theme::lineNumberBackground, "#fdf6e3"},

        {&Theme::keyword, "#859900"},
        {&Theme::string, "#2aa198"},
        {&Theme::comment, "#93a1a1"},
        {&Theme::number, "#d33682"},
        {&Theme::function, "#268bd2"},
        {&Theme::type, "#b58900"},
        {&Theme::variable, "#657b83"},
        {&Theme::operator_, "#859900"},

        {&Theme::menuBackground, "#eee8d5"},
        {&Theme::menuForeground, "#657b83"},
        {&Theme::toolbarBackground, "#eee8d5"},
        {&Theme::statusBarBackground, "#eee8d5"},
        {&Theme::statusBarForeground, "#586e75"},
        {&Theme::tabActiveBackground, "#fdf6e3"},
        {&Theme::tabInactiveBackground, "#eee8d5"},
        {&Theme::tabForeground, "#657b83"},

        {&Theme::accentPrimary, "#268bd2"},
        {&Theme::accentSecondary, "#2aa198"},
        {&Theme::borderColor, "#eee8d5"},

        {&Theme::foldMarginBackground, "#eee8d5"},
        {&Theme::bookmarkMarginBackground, "#fdf6e3"},
        {&Theme::indentGuideColor, "#d6cdb5"},
        {&Theme::whitespaceColor, "#d6cdb5"},
        {&Theme::markHighlightColor, "#e6db74"},
        {&Theme::bracketMatchBackground, "#b4deb4"},
        {&Theme::bracketErrorBackground, "#e8a0a0"},

        {&Theme::errorForeground, "#dc322f"},
        {&Theme::warningForeground, "#b58900"},
        {&Theme::infoForeground, "#268bd2"},
        {&Theme::hintForeground, "#93a1a1"},
    });
}

// The selection is Notepad++'s default "Selected text colour"
// (PowerEditor/src/stylers.model.xml): a light grey band under text that keeps
// its syntax colours, so the theme has no selection foreground. toJson writes
// that as "", which fromJson reads back as "none" (QColor().name() would read
// back as black).
Theme Theme::notepadpp()
{
    return presetTheme({"Notepad++", "Classic", false}, {
        {&Theme::background, "#ffffff"},
        {&Theme::foreground, "#000000"},
        {&Theme::selectionBackground, "#c0c0c0"},
        // No selectionForeground: it stays invalid (see above).
        {&Theme::currentLineBackground, "#f1f4f9"},
        {&Theme::lineNumberForeground, "#8a9099"},
        {&Theme::lineNumberBackground, "#f5f6f8"},

        {&Theme::keyword, "#0000ff"},
        {&Theme::string, "#808080"},
        {&Theme::comment, "#008000"},
        {&Theme::number, "#ff8000"},
        {&Theme::function, "#000080"},
        {&Theme::type, "#0000ff"},
        {&Theme::variable, "#000000"},
        {&Theme::operator_, "#000080"},

        {&Theme::menuBackground, "#f0f0f0"},
        {&Theme::menuForeground, "#000000"},
        {&Theme::toolbarBackground, "#f0f0f0"},
        {&Theme::statusBarBackground, "#f0f0f0"},
        {&Theme::statusBarForeground, "#000000"},
        {&Theme::tabActiveBackground, "#ffffff"},
        {&Theme::tabInactiveBackground, "#e8e8e8"},
        {&Theme::tabForeground, "#000000"},

        {&Theme::accentPrimary, "#0078d7"},
        {&Theme::accentSecondary, "#005a9e"},
        {&Theme::borderColor, "#c0c0c0"},

        {&Theme::foldMarginBackground, "#f5f6f8"},
        {&Theme::bookmarkMarginBackground, "#f5f6f8"},
        {&Theme::indentGuideColor, "#e1e4e8"},
        {&Theme::whitespaceColor, "#c8ccd2"},
        {&Theme::markHighlightColor, "#ffff00"},
        {&Theme::bracketMatchBackground, "#90ee90"},
        {&Theme::bracketErrorBackground, "#ff6666"},

        {&Theme::errorForeground, "#ff0000"},
        {&Theme::warningForeground, "#ff8000"},
        {&Theme::infoForeground, "#0000ff"},
        {&Theme::hintForeground, "#808080"},
    });
}
