// Restored text is the undo baseline (spec 2026-11-28-scintilla-migration
// §3.3, I2: "draft restore stays modified after type plus undo"; "undo past
// the save point never reads clean"). 1.1.0 restored a cached draft with an
// ordinary undoable edit, so one Ctrl+Z after restart put back the empty or
// on-disk text while the tab still showed "*", and the next quit cached that
// text in place of the draft. 1.0.2 behaviour, restored here: undo right after
// a restore does nothing, and the document stays modified.
#include "support.h"

#include "core/document.h"
#include "core/documentmanager.h"
#include "core/session.h"
#include "core/textbuffer.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace {

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + "/sessions/unsaved";
}

void resetCache()
{
    for (const QString &suffix : {"", ".new", ".old", "_tmp", ".corrupt"})
        QDir(cacheDir() + suffix).removeRecursively();
    QDir().mkpath(cacheDir());
}

void writeDraft(const QString &name, const QString &text, const QString &original)
{
    QJsonObject obj;
    obj["text"] = text;
    obj["originalFilePath"] = original;
    obj["encoding"] = "UTF-8";
    obj["title"] = "draft";
    QVERIFY(regression::writeBytes(cacheDir() + "/" + name, QJsonDocument(obj).toJson()));
}

QStringList cachedTexts()
{
    QStringList texts;
    QDir dir(cacheDir());
    for (const QString &name : dir.entryList({"*.json"}, QDir::Files)) {
        const QJsonDocument doc = QJsonDocument::fromJson(regression::readBytes(dir.filePath(name)));
        texts.append(doc.object()["text"].toString());
    }
    texts.sort();
    return texts;
}

Editor *editorWithText(const MainWindow &window, const QString &text)
{
    for (Editor *editor : window.allEditors()) {
        if (editor->toPlainText() == text)
            return editor;
    }
    return nullptr;
}

QString tabTitle(const MainWindow &window, Editor *editor)
{
    TabWidget *tabs = window.tabWidget();
    return tabs->tabText(tabs->indexOf(editor));
}

// The tab's "*", the Document and the view all say modified.
void verifyModifiedEverywhere(const MainWindow &window, Editor *editor)
{
    QVERIFY2(editor->document()->isModified(), "document reads clean");
    QVERIFY2(contentModified(editor), "view reads clean (buffer at its save point)");
    QVERIFY2(tabTitle(window, editor).endsWith(" *"), qPrintable(tabTitle(window, editor)));
    // contentModified also reads the draft flag; this guards the buffer itself.
    QVERIFY2(!editor->document()->buffer()->isSavePoint(), "buffer reads saved");
}

void quit(MainWindow &window)
{
    QCloseEvent event;
    QApplication::sendEvent(&window, &event);
}

const QString kDiskText = QStringLiteral("on disk\n");
const QString kFileDraft = QStringLiteral("on disk\nunsaved");
const QString kUntitledDraft = QStringLiteral("draft");

} // namespace

class TestRestoreUndo : public QObject
{
    Q_OBJECT

private slots:
    void init() { resetCache(); }
    void cleanupTestCase() { resetCache(); }
    void undoAfterRestoreKeepsDraftsAndRoundTrips();
    void undoActionDisabledAfterRestore();
    void typeThenUndoTwiceStaysOnRestoredText();
    void loadRecoveryIsUndoBaseline();
    void recoverDocumentsIsUndoBaseline();
    void reloadFromDiskIsUndoBaseline();
};

// The differential's x04/x06: (a) untitled draft, (b) modified existing file.
void TestRestoreUndo::undoAfterRestoreKeepsDraftsAndRoundTrips()
{
    regression::TempDir dir;
    const QString path = dir.filePath("text.txt");
    QVERIFY(regression::writeBytes(path, kDiskText.toUtf8()));
    writeDraft("file.json", kFileDraft, path);
    writeDraft("untitled.json", kUntitledDraft, QString());
    {
        MainWindow window;
        Session::instance().restoreUnsavedDocuments(&window);
        Editor *file = editorWithText(window, kFileDraft);
        Editor *untitled = editorWithText(window, kUntitledDraft);
        QVERIFY(file && untitled);
        QCOMPARE(file->document()->filePath(), path);

        for (Editor *editor : {file, untitled})
            undo(editor);
        QCOMPARE(file->toPlainText(), kFileDraft);
        QCOMPARE(untitled->toPlainText(), kUntitledDraft);
        for (Editor *editor : {file, untitled}) {
            QVERIFY2(!editor->canUndo(), "restored text is undoable");
            verifyModifiedEverywhere(window, editor);
        }
        quit(window);
    }
    QCOMPARE(cachedTexts(), (QStringList{kUntitledDraft, kFileDraft}));

    MainWindow next;
    Session::instance().restoreUnsavedDocuments(&next);
    QVERIFY(editorWithText(next, kFileDraft));
    QVERIFY(editorWithText(next, kUntitledDraft));
}

// As in 1.0.2, Edit > Undo is disabled on a freshly restored tab.
void TestRestoreUndo::undoActionDisabledAfterRestore()
{
    writeDraft("untitled.json", kUntitledDraft, QString());
    MainWindow window;
    Session::instance().restoreUnsavedDocuments(&window);
    Editor *editor = window.currentEditor();
    QVERIFY(editor);
    QCOMPARE(editor->toPlainText(), kUntitledDraft);
    QAction *undoAction = nullptr;
    for (QAction *action : window.findChildren<QAction *>()) {
        if (action->text() == QStringLiteral("&Undo"))
            undoAction = action;
    }
    QVERIFY(undoAction);
    QVERIFY2(!undoAction->isEnabled(), "Undo is offered on a restored tab");
    QVERIFY(!editor->canUndo());
}

// Type after restore, then undo past the typing: back to the restored text,
// still modified, and a further undo changes nothing.
void TestRestoreUndo::typeThenUndoTwiceStaysOnRestoredText()
{
    writeDraft("untitled.json", kUntitledDraft, QString());
    MainWindow window;
    Session::instance().restoreUnsavedDocuments(&window);
    Editor *editor = editorWithText(window, kUntitledDraft);
    QVERIFY(editor);

    moveTo(editor, editor->textLength());
    keyChord(editor, Qt::Key_X);
    QCOMPARE(editor->toPlainText(), kUntitledDraft + "x");
    undo(editor);
    undo(editor);
    QCOMPARE(editor->toPlainText(), kUntitledDraft);
    verifyModifiedEverywhere(window, editor);
}

void TestRestoreUndo::loadRecoveryIsUndoBaseline()
{
    Document doc;
    doc.setText("recovered text");
    doc.saveRecovery();
    doc.setText("older text");
    doc.setModified(false);

    QVERIFY(doc.loadRecovery());
    doc.undo();
    QCOMPARE(doc.text(), QString("recovered text"));
    QVERIFY(doc.isModified());
    QVERIFY(!doc.buffer()->isSavePoint());
    doc.clearRecovery();
}

void TestRestoreUndo::recoverDocumentsIsUndoBaseline()
{
    regression::TempDir dir;
    const QString path = dir.filePath("lost.recovery");
    QVERIFY(regression::writeBytes(path, "recovered text"));
    DocumentManager &manager = DocumentManager::instance();

    manager.recoverDocuments({path});
    Document *doc = manager.documents().last();
    QCOMPARE(doc->text(), QString("recovered text"));
    doc->undo();
    QCOMPARE(doc->text(), QString("recovered text"));
    QVERIFY(doc->isModified());
    QVERIFY(!doc->buffer()->isSavePoint());
    manager.closeDocument(doc);
}

// Reload builds a new buffer, so undo cannot bring back the text the file
// had before the reload, and the reloaded text reads clean.
void TestRestoreUndo::reloadFromDiskIsUndoBaseline()
{
    regression::TempDir dir;
    const QString path = dir.filePath("reload.txt");
    QVERIFY(regression::writeBytes(path, kDiskText.toUtf8()));
    MainWindow window;
    Editor *editor = window.openFile(path);
    QVERIFY(editor);
    QVERIFY(regression::writeBytes(path, "changed on disk\n"));
    window.reloadFromDisk();  // unmodified: no prompt
    QCOMPARE(editor->toPlainText(), QString("changed on disk\n"));

    undo(editor);
    QCOMPARE(editor->toPlainText(), QString("changed on disk\n"));
    QVERIFY(!editor->document()->isModified());
    QVERIFY(!contentModified(editor));
}

PRIMEEDIT_REGRESSION_MAIN(TestRestoreUndo)

#include "test_restore_undo.moc"
