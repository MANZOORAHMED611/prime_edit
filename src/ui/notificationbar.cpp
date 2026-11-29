#include "notificationbar.h"
#include <QHBoxLayout>
#include <QResizeEvent>

NotificationBar::NotificationBar(QWidget *parent)
    : QWidget(parent)
{
    setStyleSheet(
        "background-color: #FFF3CD; "
        "border: 1px solid #FFE69C; "
        "padding: 4px;");

    // The bar sits in a QVBoxLayout above a horizontal QSplitter, whose
    // vertical policy is Preferred like a plain QWidget's. Two Preferred items
    // share the free height, so the bar took half the window. Fixed keeps it
    // at its content's height and leaves the rest to the editor.
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);

    m_messageLabel = new QLabel(this);
    // Unwrapped, a long one-line notice set the label's minimum width and
    // widened the whole window (1380 px to 2660 px). Wrapped, it grows the
    // Fixed-height bar instead.
    m_messageLabel->setWordWrap(true);
    m_yesButton = new QPushButton(tr("Yes"), this);
    m_noButton = new QPushButton(tr("No"), this);
    m_dismissButton = new QPushButton(tr("Dismiss"), this);
    m_actionButton = new QPushButton(this);

    layout->addWidget(m_messageLabel, 1);
    layout->addWidget(m_yesButton);
    layout->addWidget(m_noButton);
    layout->addWidget(m_actionButton);
    layout->addWidget(m_dismissButton);

    connect(m_yesButton, &QPushButton::clicked, this, [this]() {
        emit accepted();
        hide();
    });
    connect(m_noButton, &QPushButton::clicked, this, [this]() {
        emit rejected();
        hide();
    });
    // Dismissing an informational message answers no question, so it emits
    // neither accepted() nor rejected(): a pending reload must not be triggered.
    connect(m_dismissButton, &QPushButton::clicked, this, &QWidget::hide);
    connect(m_actionButton, &QPushButton::clicked, this, [this]() {
        hide();
        emit actionTriggered();
    });

    setQuestionMode(true);
    hide();
}

// A word-wrapped QLabel's own size hint wraps at a guessed width, so a short
// notice was hinted as two lines on a wide window. The layout's height for
// the bar's real width is the number of lines actually drawn.
QSize NotificationBar::sizeHint() const
{
    QSize hint = QWidget::sizeHint();
    if (width() > 0 && layout() && layout()->hasHeightForWidth())
        hint.setHeight(layout()->totalHeightForWidth(width()));
    return hint;
}

void NotificationBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    // A new width changes how many lines the message wraps to; a new height
    // alone does not, so only a width change asks for a new layout pass.
    if (event->size().width() != event->oldSize().width())
        updateGeometry();
}

void NotificationBar::showMessage(const QString &message)
{
    showChoice(message, tr("Yes"), tr("No"));
}

void NotificationBar::showChoice(const QString &message, const QString &acceptLabel,
                                 const QString &rejectLabel)
{
    setQuestionMode(true);
    m_yesButton->setText(acceptLabel);
    m_noButton->setText(rejectLabel);
    m_messageLabel->setText(message);
    show();
}

void NotificationBar::showInfo(const QString &message)
{
    setQuestionMode(false);
    m_messageLabel->setText(message);
    show();
}

void NotificationBar::showAction(const QString &message, const QString &actionLabel)
{
    setActionMode();
    m_actionButton->setText(actionLabel);
    m_messageLabel->setText(message);
    show();
}

void NotificationBar::setQuestionMode(bool question)
{
    m_yesButton->setVisible(question);
    m_noButton->setVisible(question);
    m_dismissButton->setVisible(!question);
    m_actionButton->setVisible(false);
}

void NotificationBar::setActionMode()
{
    setQuestionMode(false);
    m_actionButton->setVisible(true);
}
