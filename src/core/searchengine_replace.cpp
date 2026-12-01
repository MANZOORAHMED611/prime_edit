// Replace All, match by match. The editor replaces each match where it is
// instead of rewriting the whole text, so bookmarks, folds and the caret on
// untouched lines survive (B2). The replacement text follows
// QString::replace(QRegularExpression, QString) exactly, so the result is the
// same text replaceInText gives.
#include "searchengine.h"

namespace {

struct BackReference {
    int pos = 0;     // in the replacement string
    int length = 0;  // "\N" or "\NN"
    int number = 0;
};

// As QString::replace: "\1".."\99" up to the pattern's capture count, a
// second digit only when the two-digit number is still a capture. Any other
// backslash is literal.
QVector<BackReference> backReferences(const QString &replacement, int captureCount)
{
    QVector<BackReference> refs;
    for (int i = 0; i < replacement.size() - 1; ++i) {
        if (replacement.at(i) != QLatin1Char('\\'))
            continue;
        const int number = replacement.at(i + 1).digitValue();
        if (number <= 0 || number > captureCount)
            continue;
        BackReference ref{i, 2, number};
        if (i < replacement.size() - 2) {
            const int second = replacement.at(i + 2).digitValue();
            if (second != -1 && number * 10 + second <= captureCount) {
                ref.number = number * 10 + second;
                ref.length = 3;
            }
        }
        refs.append(ref);
    }
    return refs;
}

QString expand(const QString &replacement, const QVector<BackReference> &refs,
               const QRegularExpressionMatch &match)
{
    if (refs.isEmpty())
        return replacement;
    QString out;
    int copied = 0;
    for (const BackReference &ref : refs) {
        out += replacement.mid(copied, ref.pos - copied);
        out += match.captured(ref.number);
        copied = ref.pos + ref.length;
    }
    return out + replacement.mid(copied);
}

} // namespace

QVector<SearchEngine::Replacement> SearchEngine::replacements(
    const QString &text, const QString &pattern, const QString &replacement, const Options &opts) const
{
    QVector<Replacement> out;
    if (pattern.isEmpty())
        return out;
    const QRegularExpression regex = buildRegex(pattern, opts);
    if (!regex.isValid())
        return out;
    const QString rep = opts.mode == Extended ? expandEscapes(replacement) : replacement;
    const QVector<BackReference> refs = backReferences(rep, regex.captureCount());
    QRegularExpressionMatchIterator it = regex.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        out.append({int(match.capturedStart()), int(match.capturedLength()), expand(rep, refs, match)});
    }
    return out;
}
