#pragma once

// Helpers for test_s1_buffer (spec 2026-11-28-scintilla-migration.md 5.5):
// reference copies of the QString line-ending code the byte passes replace,
// and peak-RSS measurement for the save-copy cases.

#include "core/document.h"

#include <QFile>
#include <QString>

#include <algorithm>

namespace {

// Reference copies of Document::detectLineEnding and normalizeLineEndings at
// the task base (document.cpp:695-753 on a92dcec), the QString code the byte
// passes replace.
struct RefCounts {
    qint64 crlf = 0, lf = 0, cr = 0;
};

RefCounts referenceCounts(const QString &text)
{
    RefCounts c;
    for (qint64 i = 0; i < text.length(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.length() && text[i + 1] == '\n') {
                ++c.crlf;
                ++i;
            } else {
                ++c.cr;
            }
        } else if (text[i] == '\n') {
            ++c.lf;
        }
    }
    return c;
}

Document::LineEnding referenceEnding(const RefCounts &c, Document::LineEnding fallback)
{
    if (c.crlf + c.lf + c.cr == 0) return fallback;
    if (c.crlf >= c.lf && c.crlf >= c.cr) return Document::Windows;
    if (c.cr > c.lf) return Document::ClassicMac;
    return Document::Unix;
}

QString referenceNormalize(const QString &text, Document::LineEnding target)
{
    const QString ending = target == Document::Windows ? "\r\n"
                         : target == Document::ClassicMac ? "\r" : "\n";
    QString result;
    for (qint64 i = 0; i < text.length(); ++i) {
        if (text[i] == '\r') {
            result.append(ending);
            if (i + 1 < text.length() && text[i + 1] == '\n')
                ++i;
        } else if (text[i] == '\n') {
            result.append(ending);
        } else {
            result.append(text[i]);
        }
    }
    return result;
}

// /proc/self/clear_refs "5" resets VmHWM to the current RSS, so VmHWM read
// afterwards is the peak of what ran in between, freed allocations included.
qint64 peakRssKiB()
{
    QFile status(QStringLiteral("/proc/self/status"));
    const QByteArray all = status.open(QIODevice::ReadOnly) ? status.readAll() : QByteArray();
    const qsizetype at = all.indexOf("VmHWM:");
    return at < 0 ? -1 : all.mid(at + 6, all.indexOf('\n', at) - at - 6).trimmed().split(' ').first().toLongLong();
}

bool resetPeakRss()
{
    QFile refs(QStringLiteral("/proc/self/clear_refs"));
    return refs.open(QIODevice::WriteOnly) && refs.write("5") == 1;
}

// About 40 MiB of ASCII lines, LF.
void fillFortyMiB(Document &doc)
{
    QString text;
    const QString line = QStringLiteral("0123456789 the quick brown fox jumps over it\n");
    text.reserve(40 * 1024 * 1024 + line.size());
    while (text.size() < 40 * 1024 * 1024)
        text += line;
    doc.setText(text);
}

// Peak RSS growth of one save in KiB; -1 if the peak cannot be reset or the save fails.
qint64 savePeakKiB(Document &doc, const QString &path)
{
    if (!resetPeakRss())
        return -1;
    const qint64 before = peakRssKiB();
    return doc.saveAs(path) == SaveResult::Ok ? peakRssKiB() - before : -1;
}

} // namespace
