#ifndef EDITORIDS_H
#define EDITORIDS_H

// Scintilla margin, marker, indicator and style numbers shared by the Editor
// (SB2), the theme style map (SB3) and the views (SB5). Spec
// 2026-11-28-scintilla-migration.md, section 4.4. Changing a number here
// changes what every one of them paints, so each is fixed in one place.
namespace EditorIds {

// Margins, left to right. Base widths in logical pixels (Qt scales them on
// HiDPI); the Editor widens the bookmark and fold margins to the line height
// when the font is larger than they are.
constexpr int MARGIN_LINE_NUMBERS = 0;
constexpr int MARGIN_BOOKMARKS = 1;
constexpr int MARGIN_GIT = 2;
constexpr int MARGIN_FOLD = 3;

constexpr int BOOKMARK_MARGIN_WIDTH = 16;
constexpr int GIT_MARGIN_WIDTH = 3;
constexpr int FOLD_MARGIN_WIDTH = 16;

// Markers. 25-31 are Scintilla's own fold markers (SC_MARKNUM_FOLDEREND ..
// SC_MARKNUM_FOLDEROPEN), used as Scintilla defines them.
constexpr int MARK_GIT_ADDED = 0;
constexpr int MARK_GIT_MODIFIED = 1;
constexpr int MARK_GIT_DELETED = 2;
constexpr int MARK_BOOKMARK = 3;
// The caret line's number in the line-number margin (ThemeStyleMap, SB3).
constexpr int MARK_CURRENT_LINE = 4;

constexpr int MASK_GIT = (1 << MARK_GIT_ADDED) | (1 << MARK_GIT_MODIFIED) | (1 << MARK_GIT_DELETED);
constexpr int MASK_BOOKMARK = 1 << MARK_BOOKMARK;

// Indicators. 0-7 are left to lexers (Scintilla's convention); 13-31 are
// reserved: 13 smart highlight (F3), 14-18 mark styles (F4).
constexpr int IND_FIND_MARK = 8;
constexpr int IND_DIAG_ERROR = 9;
constexpr int IND_DIAG_WARNING = 10;
constexpr int IND_DIAG_INFO = 11;
constexpr int IND_DIAG_HINT = 12;
constexpr int IND_SMART_HIGHLIGHT = 13;
constexpr int IND_MARK_STYLE_FIRST = 14;
constexpr int IND_MARK_STYLE_LAST = 18;

// JsonRuleLexer styles: the 11 semantic classes of the JSON definitions.
constexpr int STYLE_JSON_DEFAULT = 0;
constexpr int STYLE_JSON_KEYWORD = 1;
constexpr int STYLE_JSON_TYPE = 2;
constexpr int STYLE_JSON_FUNCTION = 3;
constexpr int STYLE_JSON_STRING = 4;
constexpr int STYLE_JSON_NUMBER = 5;
constexpr int STYLE_JSON_COMMENT = 6;
constexpr int STYLE_JSON_PREPROCESSOR = 7;
constexpr int STYLE_JSON_OPERATOR = 8;
constexpr int STYLE_JSON_TAG = 9;
constexpr int STYLE_JSON_ATTRIBUTE = 10;
constexpr int STYLE_JSON_VARIABLE = 11;

} // namespace EditorIds

#endif // EDITORIDS_H
