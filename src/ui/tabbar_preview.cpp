// TabBar's preview tabs (spec 2026-12-02-folder-pane.md §3.3.1): a folder
// pane preview tab's title is drawn in italics. The rest of TabBar is in
// tabwidget.cpp.
#include "tabwidget.h"
#include "editor.h"

#include <QApplication>
#include <QMouseEvent>
#include <QStylePainter>
#include <QToolButton>

bool TabBar::isTabItalic(int index) const
{
    const auto *tabs = qobject_cast<const QTabWidget *>(parentWidget());
    const auto *editor = tabs ? qobject_cast<const Editor *>(tabs->widget(index)) : nullptr;
    return editor && editor->isPreviewTab();
}

bool TabBar::hasItalicTab() const
{
    for (int i = 0; i < count(); ++i) {
        if (isTabItalic(i)) return true;
    }
    return false;
}

// setTabText always re-lays the bar out (QTabBar::setTabText calls refresh,
// Qt 6.2), so the tab takes the width of its new font.
void TabBar::refreshTab(int index)
{
    if (index < 0 || index >= count()) return;
    setTabText(index, tabText(index));
    update();
}

// A left press on a tab that moves past the drag distance starts Qt's tab
// drag (QTabBar::mouseMoveEvent, the same test).
void TabBar::noteTabGesture(QMouseEvent *event)
{
    if (m_tabGesture || m_pressIndex < 0 || !(event->buttons() & Qt::LeftButton)) return;
    if ((event->pos() - m_pressPos).manhattanLength() > QApplication::startDragDistance())
        m_tabGesture = true;
}

// QTabBar has no font per tab. With a preview tab present the tabs are drawn
// here as QTabBar::paintEvent draws them (Qt 6.2.4), with the painter's font
// set per tab; QStyleSheetStyle honours that font (F3 spike: a grab() of the
// italic tab differs, and this loop without italics matches Qt's pixel for
// pixel). While a tab is dragged or settling, only Qt knows its offset and
// positions the moving tab, so Qt paints alone and the title is upright for
// that moment. Vertical bars are not used here and are left to Qt as well.
void TabBar::paintEvent(QPaintEvent *event)
{
    const bool vertical = shape() == RoundedWest || shape() == RoundedEast
                          || shape() == TriangularWest || shape() == TriangularEast;
    if (m_tabGesture || m_tabSettling || vertical || !hasItalicTab()) {
        QTabBar::paintEvent(event);
        return;
    }
    paintTabs();
}

QStyleOptionTab TabBar::tabOption(int index) const
{
    QStyleOptionTab option;
    initStyleOption(&option, index);
    if (isTabItalic(index)) {  // elided with the font it is drawn in
        QFont italic = font();
        italic.setItalic(true);
        const QRect textRect = style()->subElementRect(QStyle::SE_TabBarTabText, &option, this);
        option.text = QFontMetrics(italic).elidedText(tabText(index), elideMode(), textRect.width(),
                                                      Qt::TextShowMnemonic);
    }
    if (!(option.state & QStyle::State_Enabled))
        option.palette.setCurrentColorGroup(QPalette::Disabled);
    return option;
}

// Qt tests which tabs are cut off in left-to-right coordinates, whatever the
// layout direction; tabRect is mirrored in a right-to-left bar.
QRect TabBar::logicalTabRect(int index) const
{
    return QStyle::visualRect(layoutDirection(), rect(), tabRect(index));
}

// QTabBarPrivate::normalizedScrollRect for a horizontal bar: the part of the
// bar not covered by the scroll buttons or the tear indicators, in
// left-to-right coordinates.
QRect TabBar::scrollArea() const
{
    QStyleOptionTab option = tabOption(currentIndex());
    option.rect = rect();
    const auto sub = [&](QStyle::SubElement element) {
        return QStyle::visualRect(layoutDirection(), rect(), style()->subElementRect(element, &option, this));
    };
    const QRect left = sub(QStyle::SE_TabBarScrollLeftButton), right = sub(QStyle::SE_TabBarScrollRightButton);
    const QRect tearLeft = sub(QStyle::SE_TabBarTearIndicatorLeft);
    const QRect tearRight = sub(QStyle::SE_TabBarTearIndicatorRight);
    const bool leftOnLeft = left.x() < width() / 2, rightOnLeft = right.x() < width() / 2;
    int leftEdge = leftOnLeft && rightOnLeft ? right.right() + 1 : (leftOnLeft ? left.right() + 1 : 0);
    int rightEdge = leftOnLeft && rightOnLeft ? width() : (leftOnLeft ? right.left() : left.left());
    // In scrolled coordinates: Qt's "-scrollOffset" is the first tab's left.
    if (count() > 0 && leftEdge != logicalTabRect(0).left() && !tearLeft.isNull())
        leftEdge = tearLeft.right() + 1;
    if (count() > 0 && rightEdge != logicalTabRect(count() - 1).right() + 1 && !tearRight.isNull())
        rightEdge = tearRight.left();
    return QRect(leftEdge, 0, rightEdge - leftEdge, height());
}

void TabBar::paintTabs()
{
    QStylePainter painter(this);
    QRegion buttons;  // QTBUG-50866: no tab shines through a scroll button
    for (QToolButton *button : findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (button->isVisible()) buttons |= button->geometry();
    }
    if (!buttons.isEmpty()) painter.setClipRegion(QRegion(rect()) - buttons);
    const QRect area = buttons.isEmpty() ? rect() : scrollArea();
    int cutLeft = -1, cutRight = -1;
    const auto paintTab = [&](int i) {
        QFont tabFont = font();
        tabFont.setItalic(isTabItalic(i));
        painter.setFont(tabFont);
        painter.drawControl(QStyle::CE_TabBarTab, tabOption(i));
    };
    for (int i = 0; i < count(); ++i) {
        if (!isTabVisible(i)) continue;
        const QRect logical = logicalTabRect(i), r = tabRect(i);
        if (logical.left() < area.left()) cutLeft = i;
        else if (logical.right() > area.right()) cutRight = i;
        if (r.right() < 0 || r.left() > width() || i == currentIndex()) continue;
        paintTab(i);
    }
    if (currentIndex() >= 0) paintTab(currentIndex());  // on top
    const auto tear = [&](int index, QStyle::SubElement element, QStyle::PrimitiveElement primitive) {
        QStyleOptionTab option = tabOption(index);
        option.rect = rect();
        option.rect = style()->subElementRect(element, &option, this);
        painter.drawPrimitive(primitive, option);
    };
    if (!buttons.isEmpty() && cutLeft >= 0)
        tear(cutLeft, QStyle::SE_TabBarTearIndicatorLeft, QStyle::PE_IndicatorTabTearLeft);
    if (!buttons.isEmpty() && cutRight >= 0)
        tear(cutRight, QStyle::SE_TabBarTearIndicatorRight, QStyle::PE_IndicatorTabTearRight);
}
