// LLM block evaluation: Tools > Evaluate Selection and Configure Endpoint.
#include "mainwindow.h"
#include "ui/untrustedtext.h"
#include "editor.h"
#include "evalresultwidget.h"
#include "endpointconfigdialog.h"
#include "core/llmevaluator.h"

#include <QMessageBox>
#include <QStatusBar>
#include <QUrl>

namespace {

// C4: nothing is sent to an endpoint the URL rules refuse, and the first send
// to an endpoint asks the user, naming the host the text goes to.
bool approveEvaluationTarget(QWidget *parent, const EvalEndpoint &endpoint)
{
    const QString urlError = LLMEvaluator::endpointUrlError(endpoint.url);
    if (!urlError.isEmpty()) {
        QMessageBox::warning(parent, MainWindow::tr("Evaluate Selection"), UntrustedText::richText(urlError));
        return false;
    }
    if (LLMEvaluator::isEndpointConfirmed(endpoint)) return true;
    const QString question = MainWindow::tr(
        "The selected text will be sent to %1 (%2) for evaluation.\n\n"
        "Send it? You will not be asked again for this endpoint.")
        .arg(QUrl(endpoint.url).host(), endpoint.url);
    if (QMessageBox::question(parent, MainWindow::tr("Send Selection?"), UntrustedText::richText(question),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes) {
        return false;
    }
    LLMEvaluator::setEndpointConfirmed(endpoint);
    return true;
}

} // namespace

void MainWindow::evaluateSelection()
{
    Editor *e = currentEditor();
    if (!e) return;

    // Only one stream selection is evaluated: its range is where the result
    // goes, and a column or multiple selection has no single range.
    const bool single = !e->isColumnSelectionActive() && !e->hasMultipleCursors();
    QString selectedText = single ? e->selectedText() : QString();
    if (selectedText.isEmpty()) {
        statusBar()->showMessage(single ? tr("No text selected for evaluation")
                                        : tr("Evaluate Selection needs a single selection"), 5000);
        return;
    }
    const EvalEndpoint endpoint = LLMEvaluator::loadEndpoint();
    if (!approveEvaluationTarget(this, endpoint)) return;

    m_eval.originalText = selectedText;
    m_eval.range = e->selectionRange();
    m_eval.rangeText = e->textInRange(m_eval.range.first, m_eval.range.second);
    // QWidget emits destroyed() before QPointer clears, so the handler
    // must not read m_eval.editor; one connection, to the current target.
    m_eval.editor = e;
    disconnect(m_eval.editorClosed);
    m_eval.editorClosed = connect(e, &QObject::destroyed, this, [this]() {
        m_eval.editor = nullptr;
        m_evaluator->cancel();
    });

    if (!m_eval.result) {
        m_eval.result = new EvalResultWidget(e);
        connect(m_eval.result, &EvalResultWidget::accepted,
                this, &MainWindow::onEvalAccepted);
        connect(m_eval.result, &EvalResultWidget::rejected,
                this, &MainWindow::onEvalRejected);
    } else {
        m_eval.result->setParent(e);
    }

    const QRect selRect = e->caretRect();
    m_eval.result->move(selRect.left(), selRect.bottom() + 10);
    m_eval.result->resize(e->width() - selRect.left() - 20, 250);
    m_eval.result->showLoading();
    m_evaluator->evaluate(selectedText, endpoint);
}

void MainWindow::onEvalResult(const QString &result)
{
    // The evaluated editor closed: the result belongs to no open tab.
    if (!m_eval.editor || !m_eval.result) return;
    m_eval.result->showResult(m_eval.originalText, result);
}

// The result replaces the evaluated range in the evaluated editor, wherever
// its caret is and whichever tab is current by now. If that text was edited
// meanwhile, the result is not applied.
void MainWindow::onEvalAccepted(const QString &result)
{
    Editor *e = m_eval.editor;
    const auto [start, end] = m_eval.range;
    if (e && e->textInRange(start, end) == m_eval.rangeText)
        e->replaceRange(start, end, result, false);
    else if (e)
        statusBar()->showMessage(tr("The evaluated text changed; result not applied"), 5000);
    m_eval.editor = nullptr;
    if (m_eval.result) m_eval.result->hide();
}

void MainWindow::onEvalRejected()
{
    m_eval.editor = nullptr;
    if (m_eval.result) m_eval.result->hide();
    m_evaluator->cancel();
}

void MainWindow::configureEndpoint()
{
    EndpointConfigDialog dialog(this);
    dialog.setEndpoint(LLMEvaluator::loadEndpoint());
    if (dialog.exec() != QDialog::Accepted) return;
    const QString urlError = LLMEvaluator::endpointUrlError(dialog.endpoint().url);
    if (!urlError.isEmpty()) {
        QMessageBox::warning(this, tr("Endpoint Not Saved"), UntrustedText::richText(urlError));
        return;
    }
    LLMEvaluator::saveEndpoint(dialog.endpoint());
    statusBar()->showMessage(tr("Endpoint configuration saved"), 3000);
}
