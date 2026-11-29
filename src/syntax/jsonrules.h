#ifndef JSONRULES_H
#define JSONRULES_H

#include <QByteArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QVector>

// The highlighting rules of one resources/syntax/<name>.json definition,
// ported from the old SyntaxHighlighter::loadFromDefinition/highlightBlock
// (highlighter.cpp at ce5d206). Rules run in definition order and a later
// match overrides an earlier one, as setFormat did; block comments run last.
// Styles are the semantic classes of EditorIds::STYLE_JSON_*.
class JsonRules
{
public:
    // False when the definition does not exist or is not a JSON object.
    bool load(const QString &definition);

    // One style per UTF-16 unit of `line` (no line break). `inComment` says
    // whether the line starts inside a block comment; the return value of
    // `endsInComment` whether the next one does.
    QByteArray styleLine(const QString &line, bool inComment, bool *endsInComment) const;

    bool hasBlockComments() const { return !m_blockStart.isEmpty() && !m_blockEnd.isEmpty(); }

private:
    struct Rule {
        QRegularExpression pattern;
        char style;
    };
    void addRule(const QString &pattern, int style,
                 QRegularExpression::PatternOptions options = QRegularExpression::NoPatternOption);
    void addWordList(const QJsonObject &obj, const char *key, int style,
                     QRegularExpression::PatternOptions options);
    void addPatternRules(const QJsonObject &obj);
    void addCustomRules(const QJsonObject &obj);
    void styleBlockComments(const QString &line, bool inComment, QByteArray &styles, bool *endsInComment) const;

    QVector<Rule> m_rules;
    QString m_blockStart;
    QString m_blockEnd;
};

#endif // JSONRULES_H
