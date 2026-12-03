// ColorButton, the Style Configurator's colour swatch button (split from
// themeeditor.cpp, 500-line limit).
#include "themeeditor.h"

#include <QColorDialog>
#include <QPainter>

ColorButton::ColorButton(QWidget *parent)
    : QPushButton(parent)
    , m_color(Qt::white)
{
    setMinimumSize(80, 30);
    setMaximumHeight(30);
}

void ColorButton::setColor(const QColor &color)
{
    if (m_color != color) {
        m_color = color;
        update();
        emit colorChanged(color);
    }
}

void ColorButton::paintEvent(QPaintEvent *event)
{
    QPushButton::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Draw color swatch
    QRect colorRect = rect().adjusted(4, 4, -4, -4);
    painter.fillRect(colorRect, m_color);
    painter.setPen(Qt::black);
    painter.drawRect(colorRect);

    // Draw color name
    painter.setPen(Qt::white);
    painter.drawText(colorRect, Qt::AlignCenter, m_color.name());
}

void ColorButton::mouseReleaseEvent(QMouseEvent *event)
{
    QPushButton::mouseReleaseEvent(event);

    QColor newColor = QColorDialog::getColor(m_color, this, "Select Color");
    if (newColor.isValid()) {
        setColor(newColor);
    }
}
