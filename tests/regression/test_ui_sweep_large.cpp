// UI sweep suite, second half: whole-text commands on LargeFile views, paste
// with an empty clipboard, the Find dialog's captions and the read-only
// wording (sweep bugs B2, B3, B13, B14, B19).
#include "test_ui_sweep.h"

#include "ui/searchdialog.h"

#include <QContextMenuEvent>
#include <QGroupBox>
#include <QTabWidget>
#include <QToolBar>

using namespace sweep;

namespace {

// A LargeView of 400 short lines: the size thresholds are lowered, so the
// view kind is the one a 60 MiB file gets without the cost.
Editor *openLargeView(MainWindow &mw, const regression::TempDir &dir, qint64 lines = 400)
{
    const QString path = dir.filePath("big.log");
    if (!regression::writeBytes(path, numberedLines(lines))) return nullptr;
    Document::setSizeThresholdsForTest(1024, 4096);
    Editor *editor = mw.openFile(path);
    return editor && editor->document()->viewKind() == ViewKind::LargeView ? editor : nullptr;
}

// A LongLineView: one line over the (lowered) long-line threshold.
Editor *openLongLineView(MainWindow &mw, const regression::TempDir &dir)
{
    const QString path = dir.filePath("long.json");
    if (!regression::writeBytes(path, QByteArray(5000, 'a') + "\nshort\n")) return nullptr;
    Document::setLongLineThresholdForTest(1024);
    Editor *editor = mw.openFile(path);
    return editor && editor->document()->viewKind() == ViewKind::LongLineView ? editor : nullptr;
}

QAction *toolbarAction(MainWindow &mw, const QString &text)
{
    auto *bar = mw.findChild<QToolBar *>(QStringLiteral("MainToolBar"));
    for (QAction *a : bar ? bar->actions() : QList<QAction *>()) {
        if (a->text() == text) return a;
    }
    return nullptr;
}

// A right-click in the editor's text area, choosing `item` from its menu.
// Returns whether the item was there and enabled.
bool chooseFromEditorMenu(Editor *editor, const QString &item, bool *enabled)
{
    QWidget *area = editor->viewport();
    const QPoint pos(area->width() / 2, 5);
    PopupChooser chooser(item);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, area->mapToGlobal(pos));
    QApplication::sendEvent(area, &event);
    *enabled = chooser.itemEnabled();
    return chooser.sawItem();
}

// Captions narrower than they need: each visible button or group box whose
// width is below what its text needs, unless its width is fixed on purpose.
QStringList clippedCaptions(QWidget *dialog)
{
    QStringList clipped;
    for (QWidget *w : dialog->findChildren<QWidget *>()) {
        auto *button = qobject_cast<QAbstractButton *>(w);
        auto *group = qobject_cast<QGroupBox *>(w);
        if ((!button && !group) || !w->isVisible() || w->minimumWidth() == w->maximumWidth()) continue;
        const int needs = button ? button->sizeHint().width() : group->minimumSizeHint().width();
        if (w->width() < needs)
            clipped << QString("'%1' %2/%3").arg(button ? button->text() : group->title()).arg(w->width()).arg(needs);
    }
    return clipped;
}

} // namespace

// B2: Print on a LargeView (60 MiB) or LongLineView (2 MiB line) laid out the
// whole text for the preview and froze for minutes. Print is a whole-text
// consumer (spec 3.8.8): off for LargeFile views, with a notice if reached.
void TestUiSweep::printIsOffForLargeFileViews()
{
    HookGuard guard;
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QAction *print = menuAction(mw, QStringLiteral("File"), QStringLiteral("Print..."));
    QVERIFY(print);
    QVERIFY2(print->isEnabled(), "control: Print is off for the startup Untitled tab");

    QVERIFY(openLargeView(mw, dir));
    QVERIFY2(!print->isEnabled(), "Print is enabled for a LargeView");
    ModalCatcher catcher;
    QVERIFY(QMetaObject::invokeMethod(&mw, "printFile", Qt::DirectConnection));
    QVERIFY2(catcher.seen().isEmpty(), qPrintable(catcher.seen().join(" | ")));
    QVERIFY2(notificationText(mw).contains(QStringLiteral("large-file")), qPrintable(notificationText(mw)));

    QVERIFY(openLongLineView(mw, dir));
    QVERIFY2(!print->isEnabled(), "Print is enabled for a LongLineView");
}

// B3: View > Summary on a LargeView built the whole text and split it into
// words: ~9.5 s and a multiple of the file in memory for 60 MiB. Lines and
// characters come from the buffer; words are not counted for such a view.
void TestUiSweep::summaryOfLargeViewBuildsNoWholeText()
{
    HookGuard guard;
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = openLargeView(mw, dir, 16 * kMiB / 80);
    QVERIFY(editor);
    QVERIFY(resetPeakRss());
    const qint64 before = peakRssKiB();
    ModalCatcher catcher;
    QVERIFY(QMetaObject::invokeMethod(&mw, "showSummary", Qt::DirectConnection));
    const qint64 grewKiB = peakRssKiB() - before;
    qInfo("Summary of a 16 MiB LargeView: peak RSS +%lld KiB", grewKiB);
    QCOMPARE(catcher.seen().size(), 1);
    const QString shown = catcher.seen().first();
    QVERIFY2(shown.contains(QStringLiteral("Lines: %1").arg(editor->lineCount())), qPrintable(shown));
    QVERIFY2(shown.contains(QStringLiteral("Characters: %1").arg(editor->textLength())), qPrintable(shown));
    // The text alone is 32 MiB as a QString.
    QVERIFY2(grewKiB < 12 * 1024, qPrintable(QString("peak RSS +%1 KiB").arg(grewKiB)));
}

// B13: with nothing on the clipboard (QClipboard::mimeData() null, as on the
// offscreen platform or after a clipboard owner exits), every Paste reached
// Scintilla's IsRectangularInMime(nullptr) and crashed. Paste is a no-op and
// is offered disabled.
void TestUiSweep::pasteWithEmptyClipboardDoesNothing()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    editor->insertText(QStringLiteral("kept"));
    QApplication::clipboard()->clear();
    QVERIFY2(!QApplication::clipboard()->mimeData(), "the platform keeps clipboard data after clear()");

    QAction *toolbarPaste = toolbarAction(mw, QStringLiteral("Paste"));
    QVERIFY(toolbarPaste);
    QVERIFY2(!toolbarPaste->isEnabled(), "toolbar Paste is enabled with an empty clipboard");
    bool enabled = true;
    QVERIFY(chooseFromEditorMenu(editor, QStringLiteral("Paste"), &enabled));
    QVERIFY2(!enabled, "the editor menu's Paste is enabled with an empty clipboard");

    QVERIFY(QMetaObject::invokeMethod(&mw, "paste", Qt::DirectConnection));
    editor->setFocus();
    QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(editor->rawText(), QStringLiteral("kept"));

    QApplication::clipboard()->setText(QStringLiteral(" more"));
    QTRY_VERIFY2(toolbarPaste->isEnabled(), "control: toolbar Paste stays off with text to paste");
    QVERIFY(chooseFromEditorMenu(editor, QStringLiteral("Paste"), &enabled));
    QVERIFY2(enabled, "control: the editor menu's Paste is off with text to paste");
    QCOMPARE(editor->rawText(), QStringLiteral("kept more"));
}

// B14: the Find dialog opened 520 px wide against a 637 px layout minimum, so
// "Find All in Current...", "Find Previous" and "Regular expression" were cut.
void TestUiSweep::findDialogShowsEveryCaptionWhole()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(QMetaObject::invokeMethod(&mw, "find", Qt::DirectConnection));
    auto *dialog = mw.findChild<SearchDialog *>();
    QVERIFY(dialog);
    QVERIFY(QTest::qWaitForWindowExposed(dialog));
    auto *tabs = dialog->findChild<QTabWidget *>();
    QVERIFY(tabs);
    for (int i = 0; i < tabs->count(); ++i) {
        tabs->setCurrentIndex(i);
        QApplication::processEvents();
        const QStringList clipped = clippedCaptions(dialog);
        QVERIFY2(clipped.isEmpty(), qPrintable(tabs->tabText(i) + ": " + clipped.join(", ")));
        QVERIFY2(dialog->width() >= dialog->minimumSizeHint().width(),
                 qPrintable(QString("%1 < %2").arg(dialog->width()).arg(dialog->minimumSizeHint().width())));
    }
}

// B19: the conversion refusal read "'big.log' is large, so it is open
// read-only, so its encoding...", and Reopen with Encoding said it "needs a
// saved file that is fully loaded" for a LargeView that is shown whole.
void TestUiSweep::largeViewRefusalsReadCleanly()
{
    HookGuard guard;
    regression::TempDir dir;
    MainWindow mw;
    QVERIFY(showActive(mw));
    QVERIFY(openLargeView(mw, dir));

    QVERIFY(QMetaObject::invokeMethod(&mw, "convertToUTF8BOM", Qt::DirectConnection));
    const QString refusal = notificationText(mw);
    QVERIFY2(refusal.contains(QStringLiteral("read-only")), qPrintable(refusal));
    QVERIFY2(refusal.count(QStringLiteral(", so ")) == 1, qPrintable(refusal));

    QVERIFY(QMetaObject::invokeMethod(&mw, "reopenWithEncoding", Qt::DirectConnection));
    const QString reopen = notificationText(mw);
    QVERIFY2(!reopen.contains(QStringLiteral("fully loaded")), qPrintable(reopen));
    QVERIFY2(reopen.contains(QStringLiteral("large-file")), qPrintable(reopen));
}

// B13 follow-up (Umar note 3): the editor's paste interception took any chord
// with Ctrl and V, so Ctrl+Alt+V and Ctrl+Meta+V pasted too.
void TestUiSweep::onlyPlainPasteChordsPaste()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    QApplication::clipboard()->setText(QStringLiteral("x"));
    editor->setFocus();
    QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier | Qt::AltModifier);
    QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier | Qt::MetaModifier);
    QTest::keyClick(editor, Qt::Key_Insert, Qt::ShiftModifier | Qt::AltModifier);
    // QTest gives these chords the text "v", which Scintilla may type; only
    // the clipboard's "x" would mean a paste.
    QVERIFY2(!editor->rawText().contains(QLatin1Char('x')), qPrintable(editor->rawText()));
    editor->setPlainText(QString());
    QTest::keyClick(editor, Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(editor->rawText(), QStringLiteral("x"));
}

// B13 follow-up (Umar note 2): a middle click pastes the X11 PRIMARY
// selection through the same unchecked Scintilla path. Offscreen has no
// PRIMARY (supportsSelection() is false), so a null selection cannot be
// produced here: the guard's predicate is tested directly, and the click
// itself is driven to show it never pastes offscreen.
void TestUiSweep::middleClickPasteNeedsSelectionData()
{
    QMimeData text;
    text.setText(QStringLiteral("p"));
    QVERIFY(!Editor::selectionPasteAllowed(true, nullptr));
    QVERIFY(!Editor::selectionPasteAllowed(false, &text));
    QVERIFY(Editor::selectionPasteAllowed(true, &text));

    MainWindow mw;
    QVERIFY(showActive(mw));
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    QTest::mouseClick(editor->viewport(), Qt::MiddleButton, Qt::NoModifier, QPoint(20, 5));
    QCOMPARE(editor->rawText(), QString());
}
