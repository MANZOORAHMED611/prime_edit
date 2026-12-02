#ifndef NOTIFICATIONBAR_H
#define NOTIFICATIONBAR_H

#include <QWidget>
#include <QLabel>
#include <QPushButton>
#include <QStringList>

class NotificationBar : public QWidget
{
    Q_OBJECT

public:
    explicit NotificationBar(QWidget *parent = nullptr);

    void showMessage(const QString &message);
    void showInfo(const QString &message);
    // A message with one action button. Clicking it emits actionTriggered(),
    // never accepted(), so it cannot answer a pending reload question.
    void showAction(const QString &message, const QString &actionLabel);
    // A question with custom labels: acceptLabel emits accepted(),
    // rejectLabel emits rejected().
    void showChoice(const QString &message, const QString &acceptLabel, const QString &rejectLabel);
    // An informational message that never replaces a question or action
    // still waiting for the user: it waits, and is shown once that notice is
    // answered or dismissed.
    void showInfoWhenFree(const QString &message);
    // Showing a question (Yes/No or custom labels) or an action button.
    bool isAsking() const;
    // The message on the bar now, shown or not.
    QString message() const;

    // The wrapped message's height at the bar's current width, so the Fixed
    // vertical policy holds the bar at exactly the lines the text needs.
    QSize sizeHint() const override;

signals:
    void accepted();
    void rejected();
    void actionTriggered();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void setQuestionMode(bool question);
    void setActionMode();
    int placedWidth() const;
    void hideAndShowWaiting();

    QStringList m_waiting;  // showInfoWhenFree messages behind a question

    QLabel *m_messageLabel;
    QPushButton *m_yesButton;
    QPushButton *m_noButton;
    QPushButton *m_dismissButton;
    QPushButton *m_actionButton;
};

#endif // NOTIFICATIONBAR_H
