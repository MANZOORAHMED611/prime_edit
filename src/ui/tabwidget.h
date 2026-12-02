#ifndef TABWIDGET_H
#define TABWIDGET_H

#include <QTabWidget>
#include <QTabBar>
#include <QStyleOptionTab>
#include <QIcon>
#include <QDesktopServices>
#include <QApplication>
#include <QClipboard>

class TabBar : public QTabBar
{
    Q_OBJECT

public:
    explicit TabBar(QWidget *parent = nullptr);

    static QIcon iconForFile(const QString &filePath);
    static QIcon badgeIcon(const QColor &color, const QString &label);

    // Folder pane preview tab (spec 2026-12-02-folder-pane.md §3.3.1): true
    // while the editor at index is a preview tab (Editor::isPreviewTab). Its
    // title is drawn in italics and its tooltip ends in " (preview)".
    bool isTabItalic(int index) const;
    // Lays the tabs out again and repaints: a tab's width follows its font.
    void refreshTab(int index);

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

signals:
    void newTabRequested();
    void closeOthersRequested(int index);
    void closeToRightRequested(int index);
    void closeToLeftRequested(int index);
    void closeAllRequested();

    // The flat look (owner's direction, 2026-11-28/29): a clear active tab, a
    // small close cross shown only on the active and the hovered tab, long
    // names elided in the middle so the extension stays readable.
protected:
    bool event(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void tabInserted(int index) override;
    void tabRemoved(int index) override;
    QSize tabSizeHint(int index) const override;

private:
    void applyStyle();
    void refreshCloseButtons();
    void closeTabOfButton(QWidget *button);
    QString tabToolTipText(int index) const;
    // The italic title (tabwidget.cpp, "Preview tabs")
    bool hasItalicTab() const;
    void paintTabs();
    QStyleOptionTab tabOption(int index) const;
    QRect scrollArea() const;
    QRect logicalTabRect(int index) const;
    void noteTabGesture(QMouseEvent *event);

    int m_hoverIndex = -1;
    // A press on a tab that then moved: Qt is dragging the tab, and paints
    // alone until it has settled (paintEvent).
    int m_pressIndex = -1;
    QPoint m_pressPos;
    bool m_tabGesture = false;
    bool m_tabSettling = false;
};

class TabWidget : public QTabWidget
{
    Q_OBJECT

public:
    explicit TabWidget(QWidget *parent = nullptr);

signals:
    void newTabRequested();
    // The tab menu's bulk closes, forwarded whole so the window can stop at
    // the first Cancel (one tabCloseRequested per tab could not).
    void closeOthersRequested(int index);
    void closeToRightRequested(int index);
    void closeToLeftRequested(int index);
    void closeAllRequested();

private:
    TabBar *m_tabBar;
};

#endif // TABWIDGET_H
