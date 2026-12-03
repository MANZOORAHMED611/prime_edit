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

    m_evalOriginalText = selectedText;
    m_evalRange = e->selectionRange();
    m_evalRangeText = e->textInRange(m_evalRange.first, m_evalRange.second);
    // QWidget emits destroyed() before QPointer clears, so the handler
    // must not read m_evalEditor; one connection, to the current target.
    m_evalEditor = e;
    disconnect(m_evalEditorClosed);
    m_evalEditorClosed = connect(e, &QObject::destroyed, this, [this]() {
        m_evalEditor = nullptr;
        m_evaluator->cancel();
    });

    if (!m_evalResult) {
        m_evalResult = new EvalResultWidget(e);
        connect(m_evalResult, &EvalResultWidget::accepted,
                this, &MainWindow::onEvalAccepted);
        connect(m_evalResult, &EvalResultWidget::rejected,
                this, &MainWindow::onEvalRejected);
    } else {
        m_evalResult->setParent(e);
    }

    const QRect selRect = e->caretRect();
    m_evalResult->move(selRect.left(), selRect.bottom() + 10);
    m_evalResult->resize(e->width() - selRect.left() - 20, 250);
    m_evalResult->showLoading();
    m_evaluator->evaluate(selectedText, endpoint);
}

void MainWindow::onEvalResult(const QString &result)
{
    // The evaluated editor closed: the result belongs to no open tab.
    if (!m_evalEditor || !m_evalResult) return;
    m_evalResult->showResult(m_evalOriginalText, result);
}

// The result replaces the evaluated range in the evaluated editor, wherever
// its caret is and whichever tab is current by now. If that text was edited
// meanwhile, the result is not applied.
void MainWindow::onEvalAccepted(const QString &result)
{
    Editor *e = m_evalEditor;
    const auto [start, end] = m_evalRange;
    if (e && e->textInRange(start, end) == m_evalRangeText)
        e->replaceRange(start, end, result, false);
    else if (e)
        statusBar()->showMessage(tr("The evaluated text changed; result not applied"), 5000);
    m_evalEditor = nullptr;
    if (m_evalResult) m_evalResult->hide();
}

void MainWindow::onEvalRejected()
{
    m_evalEditor = nullptr;
    if (m_evalResult) m_evalResult->hide();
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
