#ifndef UNTRUSTEDTEXT_H
#define UNTRUSTEDTEXT_H

#include <QLabel>
#include <QString>

// File names, paths, branch names, server replies and tool output are not
// ours: a file can be named "<img src=&#47;dev&#47;zero>notes.txt" (the
// entities stand in for '/'). QMessageBox text, QInputDialog labels and
// tooltips guess the format with Qt::mightBeRichText, so such a name was
// rendered as HTML and Qt loaded the image path: a hang on a FIFO, a memory
// blow-up on /dev/zero. A QLabel we own takes setTextFormat(Qt::PlainText)
// instead; these helpers are for the sinks that only take a string.
//
// The whole message goes through the helper, not only the untrusted part:
// escaped text that is not recognisably rich would show "&lt;" literally.
namespace UntrustedText {

// Plain text as rich text that renders to exactly that text, wrapping as a
// plain message box label does (newlines and spaces kept).
inline QString richText(const QString &plain)
{
    return QStringLiteral("<p style=\"white-space:pre-wrap\">") + plain.toHtmlEscaped()
           + QStringLiteral("</p>");
}

// The same for a tooltip: no wrapping, as a plain tooltip shows it.
inline QString toolTip(const QString &plain)
{
    return QStringLiteral("<p style=\"white-space:pre\">") + plain.toHtmlEscaped()
           + QStringLiteral("</p>");
}

// A label for text that names files, paths, branches or patterns: plain
// text, never markup.
inline QLabel *plainLabel(const QString &text = QString(), QWidget *parent = nullptr)
{
    auto *label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    return label;
}

} // namespace UntrustedText

#endif // UNTRUSTEDTEXT_H
