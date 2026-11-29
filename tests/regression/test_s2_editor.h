// Shared by test_s2_editor.cpp and test_s2_editor_rows.cpp, the two halves
// of the S2 editor suite (split to keep each file under 500 lines).
#pragma once

#include "support.h"

#include "core/document.h"
#include "core/macrorecorder.h"
#include "editor_driver.h"
#include "ui/completionpopup.h"
#include "ui/editor.h"
#include "ui/editorids.h"
#include "ui/mainwindow.h"

#include <ScintillaEdit.h>

#include <QClipboard>
#include <QElapsedTimer>
#include <QMimeData>
#include <QPrinter>
#include <QPrinterInfo>
#include <QProcess>

namespace s2 {

inline constexpr qint64 kMiB = 1024 * 1024;

inline ScintillaEditBase *sci(Editor *e) { return qobject_cast<ScintillaEditBase *>(static_cast<QObject *>(e)); }

// -1 when the editor is not a ScintillaEdit, so every check below fails there.
inline sptr_t msg(Editor *e, unsigned int m, uptr_t w = 0, sptr_t l = 0)
{
    ScintillaEditBase *s = sci(e);
    return s ? s->send(m, w, l) : -1;
}

// A shown editor on a fresh, clean document.
struct Fixture {
    Document doc;
    Editor *editor = nullptr;
    explicit Fixture(const QString &text, const QString &language = QString())
    {
        doc.setText(text);
        if (!language.isEmpty()) doc.setLanguage(language);
        doc.setModified(false);
        editor = new Editor(&doc);
        editor->resize(800, 600);
        editor->show();
    }
    ~Fixture() { delete editor; }
};

inline QByteArray numberedLine(qint64 n)
{
    QByteArray line = "line " + QByteArray::number(n).rightJustified(10, '0') + ' ';
    line += QByteArray(79 - line.size(), 'x');
    return line + '\n';
}

inline QPoint pointAt(Editor *e, int pos)
{
    const int x = int(msg(e, SCI_POINTXFROMPOSITION, 0, pos));
    const int y = int(msg(e, SCI_POINTYFROMPOSITION, 0, pos) + msg(e, SCI_TEXTHEIGHT, 0) / 2);
    return QPoint(x + 1, y);
}

// False on a non-Scintilla editor, whose msg() is -1 (all bits set).
inline bool hasBits(Editor *e, unsigned int m, uptr_t w, sptr_t bits) { return sci(e) && (msg(e, m, w) & bits); }
inline bool hasMarker(Editor *e, int line1, int marker) { return hasBits(e, SCI_MARKERGET, line1 - 1, 1 << marker); }
inline bool hasIndicator(Editor *e, int pos, int ind) { return hasBits(e, SCI_INDICATORALLONFOR, pos, 1 << ind); }

inline void timingCheck(const char *what, qint64 ms, qint64 targetMs)
{
    qInfo("%s: %lld ms (target %lld ms)", what, ms, targetMs);
#ifdef PRIMEEDIT_TIMING_ASSERTS
    QVERIFY2(ms <= 2 * targetMs, qPrintable(QString("%1 took %2 ms").arg(what).arg(ms)));
#endif
}

// Sees the first paint of any Editor's viewport, wherever it happens.
class PaintWatch : public QObject
{
public:
    bool painted = false;
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (event->type() == QEvent::Paint && obj->parent() && qobject_cast<Editor *>(obj->parent()))
            painted = true;
        return false;
    }
};

inline void dropMime(Editor *e, QMimeData *mime, const QPoint &at)
{
    QDragEnterEvent enter(at, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(e->viewport(), &enter);
    QDropEvent drop(at, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(e->viewport(), &drop);
}

} // namespace s2

class TestS2Editor : public QObject
{
    Q_OBJECT

private slots:
    void ctrlEndReachesEndOfLargeFile();
    void longLineJsonEndReachable();
    void typingUndoRedoPaste();
    void lineNumberMargin();
    void bookmarksAreMarkers();
    void gitGutterMarksAddedLine();
    void lexerFolding();
    void wrapAndTabs();
    void wordWrapLeavesLargeViewUnwrapped();
    void zoom();
    void goToLineAndColumn();
    void findWrapsBothWays();
    void markAllAndSelectedText();
    void columnSelectionAndEditor();
    void multiCursor();
    void diagnosticsAndCompletion();
    void ctrlClickMovesCaret();
    void lineOperationsAndTransforms();
    void whitespaceEolIndentGuides();
    void bracketsAndIndent();
    void snippetExpandsOnTab();
    void macroPlayback();
    void readOnlyNavigates();
    void dropFileAndText();
    void nppMembers();
    void facadePositions();
    void printSmokeToPdf();
};
