#include "syntax/themestylemap.h"

#include "syntax/jsonrulelexer.h"
#include "syntax/themestyletables.h"
#include "ui/editorids.h"
#include "ui/theme.h"
#include "utils/settings.h"

#include <ScintillaEditBase.h>

#include <QFont>
#include <QPointer>

using namespace EditorIds;

namespace {

constexpr int kSemanticClasses = STYLE_JSON_VARIABLE;  // ids 1..11

sptr_t bgr(const QColor &c)
{
    return sptr_t(c.red() | (c.green() << 8) | (c.blue() << 16));
}

sptr_t rgba(const QColor &c, int alpha = 0xFF)
{
    return sptr_t(uint32_t(bgr(c)) | (uint32_t(alpha) << 24));
}

// `a` moved towards `b` by `t` (0..1).
QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

// The old highlighter's formats (highlighter.cpp:15-35 at ce5d206).
QColor classColour(const Theme &theme, int cls)
{
    switch (cls) {
    case STYLE_JSON_KEYWORD:
    case STYLE_JSON_TAG:
        return theme.keyword;
    case STYLE_JSON_TYPE:
        return theme.type;
    case STYLE_JSON_FUNCTION:
        return theme.function;
    case STYLE_JSON_STRING:
        return theme.string;
    case STYLE_JSON_NUMBER:
        return theme.number;
    case STYLE_JSON_COMMENT:
        return theme.comment;
    case STYLE_JSON_OPERATOR:
        return theme.operator_;
    case STYLE_JSON_PREPROCESSOR:
    case STYLE_JSON_ATTRIBUTE:
    case STYLE_JSON_VARIABLE:
        return theme.variable;
    default:
        return theme.foreground;
    }
}

void paintStyle(ScintillaEditBase *view, const Theme &theme, int style, int cls)
{
    view->send(SCI_STYLESETFORE, style, bgr(classColour(theme, cls)));
    view->send(SCI_STYLESETBOLD, style, cls == STYLE_JSON_KEYWORD || cls == ThemeStyleTables::CLASS_STRONG);
    view->send(SCI_STYLESETITALIC, style, cls == STYLE_JSON_COMMENT || cls == ThemeStyleTables::CLASS_EMPHASIS);
}

QByteArray lexerName(ScintillaEditBase *view)
{
    const sptr_t length = view->send(SCI_GETLEXERLANGUAGE);
    QByteArray name(int(qMax<sptr_t>(length, 0)), '\0');
    if (length > 0)
        view->send(SCI_GETLEXERLANGUAGE, 0, reinterpret_cast<sptr_t>(name.data()));
    return name;
}

void applyLexerStyles(ScintillaEditBase *view, const Theme &theme)
{
    const QByteArray name = lexerName(view);
    if (name.isEmpty())
        return;
    if (name == JsonRuleLexer::kName) {
        for (int cls = 1; cls <= kSemanticClasses; ++cls)
            paintStyle(view, theme, cls, cls);
        return;
    }
    const ThemeStyleTables::LexerTable *table = ThemeStyleTables::forLexer(name.constData());
    for (size_t i = 0; table && i < table->count; ++i)
        paintStyle(view, theme, table->entries[i].style, table->entries[i].semanticClass);
}

// The old editor's fallback order after the user's font (editor.cpp:241-245
// at ce5d206). Scintilla gives QFont one family name, so the order is kept
// as that family's substitution list.
// SC6: Noto Color Emoji last, for emoji DejaVu lacks (U+1F389).
void registerFallbacks(const QString &family)
{
    const QStringList fallbacks = {"DejaVu Sans Mono", "Liberation Mono", "Courier New",
                                   "Noto Sans Arabic", "Amiri", "Noto Color Emoji"};
    QStringList missing;
    const QStringList present = QFont::substitutes(family);
    for (const QString &f : fallbacks) {
        if (f.compare(family, Qt::CaseInsensitive) != 0 && !present.contains(f, Qt::CaseInsensitive))
            missing << f;
    }
    if (!missing.isEmpty())
        QFont::insertSubstitutions(family, missing);
}

void applyDefaultStyle(ScintillaEditBase *view, const Theme &theme, const QFont &font)
{
    const QByteArray family = font.family().toUtf8();
    registerFallbacks(font.family());
    view->send(SCI_STYLESETFONT, STYLE_DEFAULT, reinterpret_cast<sptr_t>(family.constData()));
    view->send(SCI_STYLESETSIZEFRACTIONAL, STYLE_DEFAULT, sptr_t(qMax(1.0, font.pointSizeF()) * SC_FONT_SIZE_MULTIPLIER));
    view->send(SCI_STYLESETFORE, STYLE_DEFAULT, bgr(theme.foreground));
    view->send(SCI_STYLESETBACK, STYLE_DEFAULT, bgr(theme.background));
    view->send(SCI_STYLESETBOLD, STYLE_DEFAULT, 0);
    view->send(SCI_STYLESETITALIC, STYLE_DEFAULT, 0);
    view->send(SCI_STYLECLEARALL);
}

// Selected text, as 1.0.2 drew it: in the theme's selectionForeground on every
// kind of selection. A theme without one keeps the syntax colours under the
// selection, as Notepad++ does; the elements are reset, not left at the
// previous theme's colour.
void applySelectionText(ScintillaEditBase *view, const Theme &theme)
{
    const int elements[] = {SC_ELEMENT_SELECTION_TEXT, SC_ELEMENT_SELECTION_ADDITIONAL_TEXT,
                            SC_ELEMENT_SELECTION_SECONDARY_TEXT, SC_ELEMENT_SELECTION_INACTIVE_TEXT};
    for (int element : elements) {
        if (theme.selectionForeground.isValid())
            view->send(SCI_SETELEMENTCOLOUR, element, rgba(theme.selectionForeground));
        else
            view->send(SCI_RESETELEMENTCOLOUR, element);
    }
}

void applyTextChrome(ScintillaEditBase *view, const Theme &theme)
{
    view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, rgba(theme.foreground));
    // A user theme file may leave the selection out: keep Scintilla's own.
    if (theme.selectionBackground.isValid()) {
        view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_BACK, rgba(theme.selectionBackground));
        view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_ADDITIONAL_BACK, rgba(theme.selectionBackground));
        // Drawn whenever this editor does not own the X11 PRIMARY selection
        // (another application took it, or the selection is over the SC7
        // cap); Scintilla's default is an opaque grey that hides text on a
        // dark theme.
        view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_SECONDARY_BACK, rgba(theme.selectionBackground));
        const QColor inactive = mix(theme.selectionBackground, theme.background, 0.5);
        view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_INACTIVE_BACK, rgba(inactive));
    }
    applySelectionText(view, theme);
    view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_WHITE_SPACE, rgba(theme.whitespaceColor));
    view->send(SCI_STYLESETFORE, STYLE_INDENTGUIDE, bgr(theme.indentGuideColor));
    view->send(SCI_STYLESETBACK, STYLE_INDENTGUIDE, bgr(theme.background));
    view->send(SCI_STYLESETBACK, STYLE_BRACELIGHT, bgr(theme.bracketMatchBackground));
    view->send(SCI_STYLESETBOLD, STYLE_BRACELIGHT, 1);
    view->send(SCI_STYLESETBACK, STYLE_BRACEBAD, bgr(theme.bracketErrorBackground));
    view->send(SCI_INDICSETFORE, IND_FIND_MARK, bgr(theme.markHighlightColor));
    view->send(SCI_INDICSETFORE, IND_DIAG_ERROR, bgr(theme.errorForeground));
    view->send(SCI_INDICSETFORE, IND_DIAG_WARNING, bgr(theme.warningForeground));
    view->send(SCI_INDICSETFORE, IND_DIAG_INFO, bgr(theme.infoForeground));
    view->send(SCI_INDICSETFORE, IND_DIAG_HINT, bgr(theme.hintForeground));
}

// Gutter: line numbers on the theme's gutter colours, a solid fold margin
// (no checkerboard), and thin fold marks in a muted tone of the line-number
// colour; the fold block holding the caret is drawn in the accent colour.
void applyGutterChrome(ScintillaEditBase *view, const Theme &theme)
{
    view->send(SCI_STYLESETFORE, STYLE_LINENUMBER, bgr(theme.lineNumberForeground));
    view->send(SCI_STYLESETBACK, STYLE_LINENUMBER, bgr(theme.lineNumberBackground));
    view->send(SCI_SETFOLDMARGINCOLOUR, 1, bgr(theme.foldMarginBackground));
    view->send(SCI_SETFOLDMARGINHICOLOUR, 1, bgr(theme.foldMarginBackground));
    const QColor mark = mix(theme.lineNumberForeground, theme.foldMarginBackground, 0.3);
    for (int m = SC_MARKNUM_FOLDEREND; m <= SC_MARKNUM_FOLDEROPEN; ++m) {
        view->send(SCI_MARKERSETFORE, m, bgr(mark));
        view->send(SCI_MARKERSETBACK, m, bgr(mark));
        view->send(SCI_MARKERSETBACKSELECTED, m, bgr(theme.accentPrimary));
    }
    view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_FOLD_LINE, rgba(mark));
    view->send(SCI_MARKERSETFORE, MARK_BOOKMARK, bgr(theme.accentPrimary));
    view->send(SCI_MARKERSETBACK, MARK_BOOKMARK, bgr(theme.accentPrimary));
    // The caret line's number: a translucent band of the text colour over
    // the gutter, so the number reads as emphasised on light and dark themes.
    view->send(SCI_MARKERDEFINE, MARK_CURRENT_LINE, SC_MARK_FULLRECT);
    view->send(SCI_MARKERSETBACKTRANSLUCENT, MARK_CURRENT_LINE, rgba(theme.foreground, 0x24));
    view->send(SCI_SETMARGINMASKN, MARGIN_LINE_NUMBERS, 1 << MARK_CURRENT_LINE);
}

// Keeps the caret-line band and the current-line-number mark in step with the
// caret and with Settings::highlightCurrentLine. One per view, owned by it.
class CaretLineMark : public QObject
{
public:
    explicit CaretLineMark(ScintillaEditBase *view) : QObject(view), m_view(view)
    {
        setObjectName(QStringLiteral("primeedit-caret-line-mark"));
        connect(view, &ScintillaEditBase::notify, this, [this](Scintilla::NotificationData *scn) {
            if (static_cast<int>(scn->nmhdr.code) == SCN_UPDATEUI)
                follow();
        });
        connect(&Settings::instance(), &Settings::highlightCurrentLineChanged, this,
                [this]() { refresh(ThemeManager::instance().currentTheme()); });
    }

    void refresh(const Theme &theme)
    {
        if (Settings::instance().highlightCurrentLine()) {
            m_view->send(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, rgba(theme.currentLineBackground));
            m_view->send(SCI_SETCARETLINEVISIBLEALWAYS, 1);
        } else {
            m_view->send(SCI_RESETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK);
        }
        follow();
    }

private:
    // Moves the mark to the caret line. MARKERDELETEALL walks every line, so
    // it runs only when the remembered line no longer holds the mark (lines
    // were inserted or removed above it, or the view changed document).
    void follow()
    {
        const bool on = Settings::instance().highlightCurrentLine();
        const sptr_t line = on ? m_view->send(SCI_LINEFROMPOSITION, m_view->send(SCI_GETCURRENTPOS)) : -1;
        const bool held = m_line >= 0 && (m_view->send(SCI_MARKERGET, m_line) & (1 << MARK_CURRENT_LINE));
        if (line == m_line && (held || line < 0))
            return;
        if (held)
            m_view->send(SCI_MARKERDELETE, m_line, MARK_CURRENT_LINE);
        else
            m_view->send(SCI_MARKERDELETEALL, MARK_CURRENT_LINE);
        if (line >= 0)
            m_view->send(SCI_MARKERADD, line, MARK_CURRENT_LINE);
        m_line = line;
    }

    QPointer<ScintillaEditBase> m_view;
    sptr_t m_line = -1;
};

CaretLineMark *caretLineMark(ScintillaEditBase *view)
{
    // CaretLineMark has no Q_OBJECT (no signals of its own), so it is found by
    // name; nothing else uses that name.
    QObject *mark = view->findChild<QObject *>(QStringLiteral("primeedit-caret-line-mark"), Qt::FindDirectChildrenOnly);
    return mark ? static_cast<CaretLineMark *>(mark) : new CaretLineMark(view);
}

} // namespace

namespace ThemeStyleMap {

void apply(ScintillaEditBase *view, const Theme &theme, const QFont &font)
{
    if (!view)
        return;
    applyDefaultStyle(view, theme, font);
    applyLexerStyles(view, theme);
    applyTextChrome(view, theme);
    applyGutterChrome(view, theme);
    caretLineMark(view)->refresh(theme);
}

} // namespace ThemeStyleMap
