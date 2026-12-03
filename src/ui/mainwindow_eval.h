#ifndef MAINWINDOW_EVAL_H
#define MAINWINDOW_EVAL_H

#include <QMetaObject>
#include <QPair>
#include <QPointer>
#include <QString>

class Editor;
class EvalResultWidget;

// Tools > Evaluate Selection's request in flight (mainwindow_eval.cpp).
// MainWindow holds one by value.
struct MainWindowEvaluation {
    // A child of the evaluated editor, so it dies with that tab: guarded.
    QPointer<EvalResultWidget> result;
    // The editor whose selection is being evaluated. A result is shown and
    // accepted only there; it is null once that editor closes.
    QPointer<Editor> editor;
    // Cancels the pending request when editor is destroyed.
    QMetaObject::Connection editorClosed;
    QString originalText;
    // The evaluated range [start, end) and its text, as textInRange gave it:
    // an accepted result replaces that range only while it is unchanged.
    QPair<int, int> range;
    QString rangeText;
};

#endif // MAINWINDOW_EVAL_H
