// Session's draft cache (sessions/unsaved/): writing every unsaved buffer as
// one JSON entry, recovering an interrupted write, and restoring the drafts
// at startup. Split from session.cpp, which keeps session.json, to keep each
// file under 500 lines.
#include "session.h"
#include "ui/mainwindow.h"
#include "ui/editor.h"
#include "core/document.h"
#include "core/textcodec.h"
#include "utils/fileutils.h"
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QFileInfo>
#include <QScopeGuard>

namespace {

QString lineEndingName(Document::LineEnding ending)
{
    switch (ending) {
    case Document::Windows: return QStringLiteral("CRLF");
    case Document::ClassicMac: return QStringLiteral("CR");
    case Document::Unix: break;
    }
    return QStringLiteral("LF");
}

Document::LineEnding lineEndingFromName(const QString &name)
{
    if (name == QLatin1String("CRLF")) return Document::Windows;
    if (name == QLatin1String("CR")) return Document::ClassicMac;
    return Document::Unix;
}

// The editor's own text, not the Document's buffer, holds what the user typed:
// the Document is only synced on save. Reading it lost untitled drafts.
bool needsCaching(Editor *editor)
{
    Document *doc = editor->document();
    if (!doc) {
        return false;
    }
    const bool hasContent = !editor->isEmpty();
    return doc->isModified() || (doc->isUntitled() && hasContent);
}

bool moveTree(const QString &from, const QString &to)
{
    return QDir().rename(from, to);
}

} // namespace

QString Session::unsavedCacheDir() const
{
    return FileUtils::unsavedCacheBase();
}

// Spec 3 D4 recovery table. Each state is a point where a cache write or a
// v1.0.0 swap was interrupted; every branch keeps the most complete set.
void Session::recoverCacheDirectories()
{
    const QString base = unsavedCacheDir();
    const QString fresh = base + ".new";
    const QString old = base + ".old";
    const QString legacy = base + "_tmp";
    FileUtils::ensurePrivateDir(QFileInfo(base).absolutePath());

    QDir(fresh).removeRecursively();  // incomplete write: the old set is whole
    if (QDir(old).exists()) {
        if (QDir(base).exists()) {
            QDir(old).removeRecursively();  // the final delete did not finish
        } else {
            moveTree(old, base);  // crash between the two renames
        }
    }
    if (QDir(legacy).exists()) {
        if (!QDir(base).exists()) {
            moveTree(legacy, base);
        } else {
            bool copied = true;
            for (const QString &name : QDir(legacy).entryList(QDir::Files)) {
                if (!QFile::exists(base + "/" + name)) {
                    copied = QFile::copy(legacy + "/" + name, base + "/" + name) && copied;
                }
            }
            if (copied) {
                QDir(legacy).removeRecursively();
            }
        }
    }
    FileUtils::fsyncDirectory(QFileInfo(base).absolutePath());
}

void Session::moveToCorruptDir(const QString &path) const
{
    const QString dir = unsavedCacheDir() + ".corrupt";
    FileUtils::ensurePrivateDir(dir);
    QString target = dir + "/" + QFileInfo(path).fileName();
    if (QFile::exists(target)) {
        target += "." + QUuid::createUuid().toString(QUuid::Id128);
    }
    if (!QFile::rename(path, target) && QFile::copy(path, target)) {
        QFile::remove(path);
    }
}

// Parsed entries of the cached set, skipping names in `skip`. An entry that
// does not parse is moved aside and kept, never dropped.
QList<QJsonObject> Session::readCacheEntries(const QSet<QString> &skip)
{
    QList<QJsonObject> entries;
    QDir dir(unsavedCacheDir());
    for (const QString &name : dir.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        if (skip.contains(name)) {
            continue;
        }
        m_seenEntries.insert(name);
        QFile file(dir.absoluteFilePath(name));
        const QJsonDocument doc = file.open(QIODevice::ReadOnly)
            ? QJsonDocument::fromJson(FileUtils::prepareJsonForParse(file.readAll()))
            : QJsonDocument();
        file.close();
        if (!doc.isObject()) {
            moveToCorruptDir(dir.absoluteFilePath(name));
            continue;
        }
        entries.append(doc.object());
    }
    return entries;
}

void Session::restoreDrafts(MainWindow *window)
{
    m_restoringDrafts = true;
    const auto endRestore = qScopeGuard([this]() { m_restoringDrafts = false; });
    recoverCacheDirectories();
    m_unplacedDrafts.clear();
    QSet<Editor *> placed;
    for (const QJsonObject &draft : readCacheEntries({})) {
        // No text to restore: never present empty text as the draft. The
        // file opens from disk and the entry is kept as it is.
        if (!draft["text"].isString()) {
            m_unplacedDrafts.append(draft);
            QString error;
            const QString original = draft["originalFilePath"].toString();
            if (!original.isEmpty() && QFileInfo(original).isReadable()) {
                window->openFileQuietly(original, &error, window->tabWidget());
            }
            continue;
        }
        if (!placeDraft(window, draft, &placed)) {
            m_unplacedDrafts.append(draft);
        }
    }
}

// A new untitled tab for a draft whose file cannot take it. It keeps the path
// as the "originalFilePath" property (Save As default, and re-cached). A draft
// of an untitled document keeps its cached "Untitled N" while that is free.
Editor *Session::untitledEditorFor(MainWindow *window, const QJsonObject &draft,
                                   const QString &notice)
{
    const QString original = draft["originalFilePath"].toString();
    Editor *editor = window->untitledTabForDraft(
        original.isEmpty() ? draft["title"].toString() : QString());
    if (!editor || !editor->document()) {
        return nullptr;
    }
    if (!original.isEmpty()) {
        editor->document()->setProperty("originalFilePath", original);
        window->showNotification(notice.arg(original));
    }
    return editor;
}

void Session::restoreUnsavedDocuments(MainWindow *window)
{
    restoreDrafts(window);
}

// The cached text goes only into the editor whose document is the original
// file. If it cannot be opened, or opens read-only, a new untitled tab takes the
// text and keeps the path as the "originalFilePath" property (Save As default,
// and re-cached).
bool Session::placeDraft(MainWindow *window, const QJsonObject &draft, QSet<Editor *> *placed)
{
    const QString original = draft["originalFilePath"].toString();
    Editor *editor = nullptr;
    QString notice =
        QObject::tr("%1 could not be opened. Its unsaved text was restored in a new tab.");
    if (!original.isEmpty() && QFileInfo(original).isReadable()) {
        Editor *opened = window->openFile(original);
        // openFile returns the existing editor for an open path. If that editor
        // already holds a draft from this restore (two cached drafts of one
        // file), never overwrite it.
        if (opened && placed->contains(opened)) {
            notice = QObject::tr("%1 had more than one unsaved draft. "
                                 "This one was restored in a new tab.");
        } else if (opened && opened->document()
                   && (opened->document()->isReadOnly() || opened->document()->isPartialView())) {
            // The draft can't be placed in a read-only tab; restore it in an editable one.
            notice = QObject::tr("%1 opened read-only. Its unsaved text was restored in a new tab.");
        } else if (opened && opened->document() && opened->document()->filePath() == original) {
            editor = opened;
        }
    }
    if (!editor) {
        editor = untitledEditorFor(window, draft, notice);
        if (!editor) {
            return false;
        }
    }
    placed->insert(editor);
    Document *doc = editor->document();
    // An unknown name (a hand-edited or old cache entry) would make every save
    // fail, so the document then keeps the encoding it opened with.
    const QString encoding = TextCodec::canonicalName(draft["encoding"].toString());
    if (!encoding.isEmpty()) {
        doc->setEncoding(encoding);
    }
    if (draft.contains("lineEnding")) {
        doc->setLineEnding(lineEndingFromName(draft["lineEnding"].toString()));
    }
    const QString text = draft["text"].toString();
    // The draft is the undo baseline: undo cannot discard it or make it look saved.
    editor->runSyncedEdit(SyncTarget::Modified, [editor, &text]() {
        editor->document()->restoreUnsavedText(text);
        editor->syncFromDocument();
    });
    return true;
}

QJsonObject Session::draftEntry(Editor *editor) const
{
    Document *doc = editor->document();
    QJsonObject obj;
    obj["text"] = editor->rawText();  // keeps U+00A0 and U+2028 (spec D11)
    obj["cursorPosition"] = editor->cursorPosition();
    obj["scrollPosition"] = editor->firstVisibleLine();  // 0-based
    // The document's own name ("Untitled 3", not the tab's "Untitled 3 *"):
    // restore gives an untitled draft this name back.
    obj["title"] = doc->displayName();
    obj["originalFilePath"] = doc->isUntitled()
        ? doc->property("originalFilePath").toString() : doc->filePath();
    obj["encoding"] = doc->encoding();
    obj["language"] = doc->language();
    obj["lineEnding"] = lineEndingName(doc->lineEnding());
    return obj;
}

bool Session::saveUnsavedDocuments(MainWindow *window)
{
    if (m_restoringDrafts) {
        return true;  // the on-disk set is complete and untouched
    }
    // Entries on disk this process never wrote or restored were never placed
    // (restore has not run): keep them rather than replace them.
    m_unplacedDrafts += readCacheEntries(m_seenEntries);

    QList<QJsonObject> entries;
    for (Editor *editor : window->allEditors()) {
        if (needsCaching(editor)) {
            entries.append(draftEntry(editor));
        }
    }
    entries += m_unplacedDrafts;
    // With nothing to store, a failed replace leaves the previous set on disk:
    // stale drafts may come back, but nothing is lost (spec P1.11 R1-2).
    return replaceCacheSet(entries) || entries.isEmpty();
}

// Write unsaved.new/, then swap it in by two renames. Any failure before the
// second rename leaves the previous set as unsaved/ (see the recovery table).
bool Session::replaceCacheSet(const QList<QJsonObject> &entries)
{
    const QString base = unsavedCacheDir();
    const QString fresh = base + ".new";
    const QString old = base + ".old";
    QDir(fresh).removeRecursively();
    // The parent (sessions/) too, not only at startup: the set is renamed in it.
    FileUtils::ensurePrivateDir(QFileInfo(base).absolutePath());
    if (!FileUtils::ensurePrivateDir(fresh)) {
        return false;
    }
    QSet<QString> written;
    for (int i = 0; i < entries.size(); ++i) {
        const QJsonObject &obj = entries.at(i);
        // The ordinal prefix keeps tab order: readCacheEntries reads by name.
        // Entry contents are unchanged, and any *.json name is still read.
        const QString name = QStringLiteral("%1-%2.json")
                                 .arg(i, 6, 10, QLatin1Char('0'))
                                 .arg(QUuid::createUuid().toString(QUuid::Id128));
        // U+FEFF stored escaped: Qt 6.2 drops a raw one at a string's start.
        const QByteArray bytes = FileUtils::escapeRawFeff(QJsonDocument(obj).toJson());
        if (!FileUtils::writeFileAtomic(fresh + "/" + name, bytes)) {
            QDir(fresh).removeRecursively();
            return false;
        }
        written.insert(name);
    }
    FileUtils::fsyncDirectory(fresh);
    QDir(old).removeRecursively();
    if (QDir(base).exists() && !moveTree(base, old)) {
        QDir(fresh).removeRecursively();
        return false;
    }
    if (!moveTree(fresh, base)) {
        moveTree(old, base);
        return false;
    }
    FileUtils::fsyncDirectory(QFileInfo(base).absolutePath());
    QDir(old).removeRecursively();
    m_seenEntries = written;
    return true;
}

void Session::clearUnsavedCache()
{
    QDir dir(unsavedCacheDir());
    dir.removeRecursively();
    FileUtils::ensurePrivateDir(dir.path());
}
