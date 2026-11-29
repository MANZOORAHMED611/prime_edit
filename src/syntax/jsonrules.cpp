#include "syntax/jsonrules.h"

#include "ui/editorids.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <iterator>

using namespace EditorIds;

namespace {

struct FieldStyle {
    const char *key;
    int style;
};

// Single-pattern fields, in the order loadFromDefinition added them. The tag
// pattern also adds "/?>" right after it (see addPatternRules). boldPattern
// and italicPattern only changed the weight, which a Scintilla style cannot
// add on top of another one; none of the JSON-rule languages uses them.
const FieldStyle kPatternFields[] = {
    {"attributePattern", STYLE_JSON_ATTRIBUTE}, {"selectorPattern", STYLE_JSON_TAG},
    {"propertyPattern", STYLE_JSON_ATTRIBUTE}, {"keyPattern", STYLE_JSON_ATTRIBUTE},
    {"sectionPattern", STYLE_JSON_TAG}, {"variablePattern", STYLE_JSON_VARIABLE},
    {"macroPattern", STYLE_JSON_PREPROCESSOR}, {"commandPattern", STYLE_JSON_KEYWORD},
    {"directivePattern", STYLE_JSON_KEYWORD}, {"rolePattern", STYLE_JSON_TYPE},
    {"headerPattern", STYLE_JSON_KEYWORD}, {"codePattern", STYLE_JSON_STRING},
    {"linkPattern", STYLE_JSON_ATTRIBUTE}, {"listPattern", STYLE_JSON_KEYWORD},
    {"shebangPattern", STYLE_JSON_PREPROCESSOR}, {"functionPattern", STYLE_JSON_FUNCTION},
};

// customRules "format" names.
const FieldStyle kFormatNames[] = {
    {"keyword", STYLE_JSON_KEYWORD}, {"type", STYLE_JSON_TYPE}, {"function", STYLE_JSON_FUNCTION},
    {"string", STYLE_JSON_STRING}, {"number", STYLE_JSON_NUMBER}, {"comment", STYLE_JSON_COMMENT},
    {"preprocessor", STYLE_JSON_PREPROCESSOR}, {"operator", STYLE_JSON_OPERATOR},
    {"tag", STYLE_JSON_TAG}, {"attribute", STYLE_JSON_ATTRIBUTE}, {"variable", STYLE_JSON_VARIABLE},
};

QString str(const QJsonObject &obj, const char *key)
{
    return obj.value(QLatin1String(key)).toString();
}

bool insideStringOrComment(const QByteArray &styles, int pos)
{
    return styles[pos] == STYLE_JSON_STRING || styles[pos] == STYLE_JSON_COMMENT;
}

} // namespace

bool JsonRules::load(const QString &definition)
{
    QFile file(QStringLiteral(":/syntax/") + definition + QStringLiteral(".json"));
    if (definition.isEmpty() || !file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;
    const QJsonObject obj = doc.object();
    const auto opts = obj.value(QStringLiteral("caseInsensitiveKeywords")).toBool(false)
                          ? QRegularExpression::CaseInsensitiveOption
                          : QRegularExpression::NoPatternOption;
    addWordList(obj, "keywords", STYLE_JSON_KEYWORD, opts);
    addWordList(obj, "types", STYLE_JSON_TYPE, opts);
    addWordList(obj, "builtins", STYLE_JSON_TYPE, QRegularExpression::NoPatternOption);
    addRule(str(obj, "numberPattern"), STYLE_JSON_NUMBER);
    for (const QJsonValue &d : obj.value(QStringLiteral("stringDelimiters")).toArray()) {
        const QString delim = QRegularExpression::escape(d.toString());
        addRule(delim + "(?:[^" + delim + "\\\\\\n]|\\\\.)*" + delim, STYLE_JSON_STRING);
    }
    addPatternRules(obj);
    const QString lineComment = str(obj, "singleLineComment");
    if (!lineComment.isEmpty())
        addRule(QRegularExpression::escape(lineComment) + "[^\n]*", STYLE_JSON_COMMENT);
    const QString prefix = str(obj, "preprocessorPrefix");
    if (!prefix.isEmpty())
        addRule("^\\s*" + QRegularExpression::escape(prefix) + "[^\n]*", STYLE_JSON_PREPROCESSOR);
    addCustomRules(obj);
    m_blockStart = str(obj, "multiLineCommentStart");
    m_blockEnd = str(obj, "multiLineCommentEnd");
    return true;
}

void JsonRules::addRule(const QString &pattern, int style, QRegularExpression::PatternOptions options)
{
    if (pattern.isEmpty())
        return;
    QRegularExpression re(pattern, options);
    if (!re.isValid())
        return;
    re.optimize();
    m_rules.append({re, char(style)});
}

// One alternation per list. It colours exactly the whole words the old
// one-rule-per-word list did, in one pass instead of one per word.
void JsonRules::addWordList(const QJsonObject &obj, const char *key, int style,
                            QRegularExpression::PatternOptions options)
{
    QStringList words;
    for (const QJsonValue &w : obj.value(QLatin1String(key)).toArray()) {
        if (!w.toString().isEmpty())
            words << QRegularExpression::escape(w.toString());
    }
    if (words.isEmpty())
        return;
    std::sort(words.begin(), words.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    addRule("\\b(?:" + words.join(QLatin1Char('|')) + ")\\b", style, options);
}

void JsonRules::addPatternRules(const QJsonObject &obj)
{
    const QString tag = str(obj, "tagPattern");
    if (!tag.isEmpty()) {
        addRule(tag, STYLE_JSON_TAG);
        addRule(QStringLiteral("/?>"), STYLE_JSON_TAG);
    }
    for (const FieldStyle &field : kPatternFields)
        addRule(str(obj, field.key), field.style);
}

void JsonRules::addCustomRules(const QJsonObject &obj)
{
    for (const QJsonValue &value : obj.value(QStringLiteral("customRules")).toArray()) {
        const QJsonObject rule = value.toObject();
        const QString format = str(rule, "format");
        const auto it = std::find_if(std::begin(kFormatNames), std::end(kFormatNames),
                                     [&](const FieldStyle &f) { return format == QLatin1String(f.key); });
        if (it != std::end(kFormatNames))
            addRule(str(rule, "pattern"), it->style);
    }
}

QByteArray JsonRules::styleLine(const QString &line, bool inComment, bool *endsInComment) const
{
    QByteArray styles(line.size(), char(STYLE_JSON_DEFAULT));
    for (const Rule &rule : m_rules) {
        QRegularExpressionMatchIterator it = rule.pattern.globalMatch(line);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            std::fill_n(styles.begin() + m.capturedStart(), m.capturedLength(), rule.style);
        }
    }
    styleBlockComments(line, inComment, styles, endsInComment);
    return styles;
}

// The old highlightBlock pass, with two corrections: a comment continued from
// the line above may end at column 0 (the old code searched from column 2),
// and a start delimiter inside a string or line comment opens nothing.
void JsonRules::styleBlockComments(const QString &line, bool inComment, QByteArray &styles,
                                   bool *endsInComment) const
{
    *endsInComment = false;
    if (!hasBlockComments())
        return;
    auto nextStart = [&](int from) {
        int pos = line.indexOf(m_blockStart, from);
        while (pos >= 0 && insideStringOrComment(styles, pos))
            pos = line.indexOf(m_blockStart, pos + 1);
        return pos;
    };
    int start = inComment ? 0 : nextStart(0);
    bool continued = inComment;
    while (start >= 0) {
        const int end = line.indexOf(m_blockEnd, continued ? start : start + int(m_blockStart.size()));
        const int length = end < 0 ? int(line.size()) - start : end - start + int(m_blockEnd.size());
        std::fill_n(styles.begin() + start, length, char(STYLE_JSON_COMMENT));
        if (end < 0) {
            *endsInComment = true;
            return;
        }
        continued = false;
        start = nextStart(start + length);
    }
}
