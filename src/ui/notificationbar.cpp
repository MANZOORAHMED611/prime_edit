#include "notificationbar.h"
#include "ui/untrustedtext.h"
#include <QHBoxLayout>
#include <QResizeEvent>
#include <QTimer>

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

    m_messageLabel = UntrustedText::plainLabel(QString(), this);  // notices name files
    m_messageLabel->setWordWrap(true);  // a long notice grows the bar, not the window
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
        hideAndShowWaiting();
    });
    connect(m_noButton, &QPushButton::clicked, this, [this]() {
        emit rejected();
        hideAndShowWaiting();
    });
    // Dismissing an informational message answers no question, so it emits
    // neither accepted() nor rejected(): a pending reload must not be triggered.
    connect(m_dismissButton, &QPushButton::clicked, this, &NotificationBar::hideAndShowWaiting);
    connect(m_actionButton, &QPushButton::clicked, this, [this]() {
        hideAndShowWaiting();
        emit actionTriggered();
    });

    setQuestionMode(true);
    hide();
}

// A word-wrapped QLabel's own size hint wraps at a guessed width, so a short
// notice was hinted as two lines on a wide window. The layout's height for
// the width the bar is given is the number of lines actually drawn.
QSize NotificationBar::sizeHint() const
{
    QSize hint = QWidget::sizeHint();
    const int w = placedWidth();
    if (w > 0 && layout() && layout()->hasHeightForWidth())
        hint.setHeight(layout()->totalHeightForWidth(w));
    return hint;
}

// The bar spans its parent's layout, so the parent's width inside that
// layout's margins is the bar's. Its own width() is not used: hidden at
// construction, the bar keeps Qt's default 100 px until a layout places it,
// and a hint for 100 px is many lines tall, which the Fixed policy turned into
// a taller window. 0 while the parent is not shown (its width is not laid out
// yet either), and then the label's own guess stands.
int NotificationBar::placedWidth() const
{
    const QWidget *parent = parentWidget();
    if (!parent || !parent->isVisible() || !parent->layout())
        return 0;
    const QMargins margins = parent->layout()->contentsMargins();
    return parent->contentsRect().width() - margins.left() - margins.right();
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

void NotificationBar::showInfoWhenFree(const QString &message)
{
    if (isAsking())
        m_waiting.append(message);
    else
        showInfo(message);
}

bool NotificationBar::isAsking() const
{
    return !isHidden() && (m_yesButton->isVisibleTo(this) || m_actionButton->isVisibleTo(this));
}

QString NotificationBar::message() const
{
    return m_messageLabel->text();
}

// After the user answers or dismisses: the next waiting message, on the next
// turn of the event loop, so a notice the answer's own handler shows (and
// the hide that follows it) comes first.
void NotificationBar::hideAndShowWaiting()
{
    hide();
    if (m_waiting.isEmpty())
        return;
    QTimer::singleShot(0, this, [this]() {
        if (!m_waiting.isEmpty() && !isAsking())
            showInfo(m_waiting.takeFirst());
    });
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
