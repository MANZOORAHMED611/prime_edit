#include "tabwidget.h"
#include "ui/untrustedtext.h"
#include "editor.h"
#include "core/document.h"
#include <QMouseEvent>
#include <QPushButton>
#include <QContextMenuEvent>
#include <QMenu>
#include <QFileInfo>
#include <QPixmap>
#include <QPainter>
#include <QFont>
#include <QUrl>
#include <QDir>
#include <QAbstractButton>
#include <QHelpEvent>
#include <QToolTip>
#include <QTimer>
#include "theme.h"

// Qt's own close buttons are off: each tab gets a TabCloseButton instead
// (tabInserted), drawn only on the active and the hovered tab.
TabBar::TabBar(QWidget *parent)
    : QTabBar(parent)
{
    setTabsClosable(false);
    setMovable(true);
    setDocumentMode(true);
    setDrawBase(false);
    setExpanding(false);
    setElideMode(Qt::ElideMiddle);
    setUsesScrollButtons(true);
    setMouseTracking(true);
    connect(this, &QTabBar::currentChanged, this, &TabBar::refreshCloseButtons);
    connect(this, &QTabBar::tabMoved, this, &TabBar::refreshCloseButtons);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, &TabBar::applyStyle);
    applyStyle();
}

QIcon TabBar::iconForFile(const QString &filePath)
{
    QString ext;
    if (!filePath.isEmpty()) {
        ext = QFileInfo(filePath).suffix().toLower();
    }

    QColor color;
    if (ext == "cpp" || ext == "h" || ext == "c" || ext == "hpp") {
        color = QColor("#4285f4");
    } else if (ext == "py") {
        color = QColor("#4caf50");
    } else if (ext == "js" || ext == "ts") {
        color = QColor("#ffc107");
    } else if (ext == "html" || ext == "css") {
        color = QColor("#ff5722");
    } else if (ext == "json" || ext == "xml" ||
               ext == "yaml" || ext == "yml") {
        color = QColor("#9c27b0");
    } else if (ext == "md" || ext == "txt") {
        color = QColor("#9e9e9e");
    } else {
        color = QColor("#607d8b");
    }

    QString label = ext.left(3).toUpper();
    if (label.isEmpty()) {
        label = "NEW";
    }
    return badgeIcon(color, label);
}

// One pixmap per device scale, painted in logical 16px coordinates, so a
// scaled (HiDPI) screen gets real pixels instead of an upscaled 16x16 image.
QIcon TabBar::badgeIcon(const QColor &color, const QString &label)
{
    QIcon icon;
    for (int scale = 1; scale <= 3; ++scale) {
        QPixmap pixmap(16 * scale, 16 * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(color);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::TextAntialiasing);
        QFont font = painter.font();
        font.setPixelSize(7);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(QRectF(0, 0, 16, 16), Qt::AlignCenter, label);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

void TabBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (tabAt(event->pos()) < 0) {
        emit newTabRequested();
    } else {
        QTabBar::mouseDoubleClickEvent(event);
    }
}

void TabBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton) {
        int index = tabAt(event->pos());
        if (index >= 0) {
            emit tabCloseRequested(index);
            return;
        }
    }
    if (event->button() == Qt::LeftButton) {
        m_pressIndex = tabAt(event->pos());
        m_pressPos = event->pos();
    }
    QTabBar::mousePressEvent(event);
}

// The end of a tab drag: Qt slides the tab into place for up to 250 ms
// (ANIMATION_DURATION, qtabbar_p.h, Qt 6.2) and paints alone until then.
void TabBar::mouseReleaseEvent(QMouseEvent *event)
{
    QTabBar::mouseReleaseEvent(event);
    if (event->button() != Qt::LeftButton) return;
    m_pressIndex = -1;
    if (!m_tabGesture) return;
    m_tabGesture = false;
    m_tabSettling = true;
    QTimer::singleShot(300, this, [this]() {
        m_tabSettling = false;
        update();
    });
}

void TabBar::contextMenuEvent(QContextMenuEvent *event)
{
    int index = tabAt(event->pos());
    if (index < 0) {
        return;
    }

    QMenu menu(this);
    QAction *closeAction = menu.addAction(tr("Close"));
    QAction *closeOthersAction = menu.addAction(tr("Close Others"));
    QAction *closeRightAction = menu.addAction(tr("Close to the Right"));
    QAction *closeLeftAction = menu.addAction(tr("Close to the Left"));
    menu.addSeparator();
    QAction *closeAllAction = menu.addAction(tr("Close All"));

    closeOthersAction->setEnabled(count() > 1);
    closeRightAction->setEnabled(index < count() - 1);
    closeLeftAction->setEnabled(index > 0);

    QAction *selected = menu.exec(event->globalPos());

    if (selected == closeAction) {
        emit tabCloseRequested(index);
    } else if (selected == closeOthersAction) {
        emit closeOthersRequested(index);
    } else if (selected == closeRightAction) {
        emit closeToRightRequested(index);
    } else if (selected == closeLeftAction) {
        emit closeToLeftRequested(index);
    } else if (selected == closeAllAction) {
        emit closeAllRequested();
    }
}

TabWidget::TabWidget(QWidget *parent)
    : QTabWidget(parent)
{
    m_tabBar = new TabBar(this);
    setTabBar(m_tabBar);
    // QTabWidget forwards close requests only from a tabsClosable() bar, and
    // TabBar draws its own close buttons with that flag off.
    connect(m_tabBar, &QTabBar::tabCloseRequested, this, &QTabWidget::tabCloseRequested);

    connect(m_tabBar, &TabBar::newTabRequested, this, &TabWidget::newTabRequested);
    connect(m_tabBar, &TabBar::closeOthersRequested, this, &TabWidget::closeOthersRequested);
    connect(m_tabBar, &TabBar::closeToRightRequested, this, &TabWidget::closeToRightRequested);
    connect(m_tabBar, &TabBar::closeToLeftRequested, this, &TabWidget::closeToLeftRequested);
    connect(m_tabBar, &TabBar::closeAllRequested, this, &TabWidget::closeAllRequested);
}

// ---- Flat tab look (owner's direction, 2026-11-28/29) ----

namespace {

constexpr int kMaxTabWidth = 220;  // logical px; longer names elide in the middle
constexpr int kCloseSize = 16;

// A thin cross, painted only while revealed; hidden, it lets clicks through to
// the tab, so it never steals a click meant to select the tab.
class TabCloseButton : public QAbstractButton
{
public:
    explicit TabCloseButton(QWidget *parent) : QAbstractButton(parent)
    {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
        setFixedSize(kCloseSize, kCloseSize);
        setAccessibleName(TabBar::tr("Close tab"));
        setRevealed(false);
    }

    void setRevealed(bool revealed)
    {
        m_revealed = revealed;
        setAttribute(Qt::WA_TransparentForMouseEvents, !revealed);
        update();
    }

protected:
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

    void paintEvent(QPaintEvent *) override
    {
        if (!m_revealed)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor fg = palette().color(QPalette::WindowText);
        if (underMouse()) {
            QColor hover = fg;
            hover.setAlpha(isDown() ? 70 : 38);
            p.setPen(Qt::NoPen);
            p.setBrush(hover);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        }
        QPen pen(fg, 1.3);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        const QRectF cross = QRectF(rect()).adjusted(4.5, 4.5, -4.5, -4.5);
        p.drawLine(cross.topLeft(), cross.bottomRight());
        p.drawLine(cross.topRight(), cross.bottomLeft());
    }

private:
    bool m_revealed = false;
};

QColor orFallback(const QColor &color, const QColor &fallback)
{
    return color.isValid() ? color : fallback;
}

QString rgba(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

} // namespace

// Flat tabs: the bar takes the theme's inactive colour; the active tab takes
// the editor's background, so it reads as part of the page, with an accent
// line on top. Inactive names are dimmed; hover lifts them slightly.
void TabBar::applyStyle()
{
    const Theme theme = ThemeManager::instance().currentTheme();
    const QPalette pal = palette();
    const QColor bar = orFallback(theme.tabInactiveBackground, pal.color(QPalette::Window));
    const QColor active = orFallback(theme.background, pal.color(QPalette::Base));
    const QColor text = orFallback(theme.tabForeground, pal.color(QPalette::WindowText));
    const QColor accent = orFallback(theme.accentPrimary, pal.color(QPalette::Highlight));
    const QColor edge = orFallback(theme.borderColor, pal.color(QPalette::Mid));
    setStyleSheet(QStringLiteral(
        "QTabBar { background: %1; }"
        "QTabBar::tab { background: transparent; color: %2; border: none;"
        " border-top: 2px solid transparent; border-right: 1px solid %3;"
        " padding: 5px 4px 5px 10px; min-width: 40px; }"
        "QTabBar::tab:hover { background: %4; color: %5; }"
        "QTabBar::tab:selected { background: %6; color: %5; border-top: 2px solid %7; }")
                      .arg(bar.name(), rgba(text, 170), rgba(edge, 120), rgba(text, 22), text.name(),
                           active.name(), accent.name()));
}

void TabBar::tabInserted(int index)
{
    QTabBar::tabInserted(index);
    auto *button = new TabCloseButton(this);
    connect(button, &QAbstractButton::clicked, this, [this, button]() { closeTabOfButton(button); });
    setTabButton(index, QTabBar::RightSide, button);
    refreshCloseButtons();
}

void TabBar::tabRemoved(int index)
{
    QTabBar::tabRemoved(index);
    m_hoverIndex = -1;
    refreshCloseButtons();
}

void TabBar::closeTabOfButton(QWidget *button)
{
    for (int i = 0; i < count(); ++i) {
        if (tabButton(i, QTabBar::RightSide) == button) {
            emit tabCloseRequested(i);
            return;
        }
    }
}

void TabBar::refreshCloseButtons()
{
    for (int i = 0; i < count(); ++i) {
        if (auto *button = dynamic_cast<TabCloseButton *>(tabButton(i, QTabBar::RightSide)))
            button->setRevealed(i == currentIndex() || i == m_hoverIndex);
    }
}

void TabBar::mouseMoveEvent(QMouseEvent *event)
{
    noteTabGesture(event);
    const int index = tabAt(event->position().toPoint());
    if (index != m_hoverIndex) {
        m_hoverIndex = index;
        refreshCloseButtons();
    }
    QTabBar::mouseMoveEvent(event);
}

void TabBar::leaveEvent(QEvent *event)
{
    m_hoverIndex = -1;
    refreshCloseButtons();
    QTabBar::leaveEvent(event);
}

// A preview tab is measured with the italic font it is drawn in.
QSize TabBar::tabSizeHint(int index) const
{
    QSize size = QTabBar::tabSizeHint(index);
    if (isTabItalic(index)) {
        QFont italic = font();
        italic.setItalic(true);
        const QString text = tabText(index);
        size.rwidth() += QFontMetrics(italic).horizontalAdvance(text) - fontMetrics().horizontalAdvance(text);
    }
    size.setWidth(qMin(size.width(), kMaxTabWidth));
    return size;
}

// The full name (elided names lose their middle) and, for a file, its path.
QString TabBar::tabToolTipText(int index) const
{
    const auto *tabs = qobject_cast<const QTabWidget *>(parentWidget());
    const auto *editor = tabs ? qobject_cast<const Editor *>(tabs->widget(index)) : nullptr;
    const QString path = editor && editor->document() ? editor->document()->filePath() : QString();
    const QString text = path.isEmpty() ? tabText(index) : QDir::toNativeSeparators(path);
    return isTabItalic(index) ? text + tr(" (preview)") : text;
}

bool TabBar::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const int index = tabAt(help->pos());
        if (index >= 0) {
            QToolTip::showText(help->globalPos(), UntrustedText::toolTip(tabToolTipText(index)), this);
            return true;
        }
    }
    return QTabBar::event(event);
}

