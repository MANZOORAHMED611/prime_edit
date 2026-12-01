// Printing through SCI_FORMATRANGEFULL (spec 4.2, 12). Scintilla lays the
// text out on the printer's own surface, so line heights and the page height
// are both in printer pixels: the old one-page high-resolution bug, where
// pages were measured in device pixels and lines in screen points, cannot
// happen. The header (file name, date) and the footer (page n of m) are
// drawn here around the text rectangle; the line numbers are Scintilla's.
#include "editor.h"
#include "core/document.h"

#include <QCoreApplication>
#include <QDate>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPrinter>

namespace {

QString trMainWindow(const char *text)
{
    return QCoreApplication::translate("MainWindow", text);
}

struct PrintFrame {
    QFont headerFont;
    QFont footerFont;
    QRect page;   // the printable area, painter coordinates
    QRect text;   // what Scintilla fills
    QString fileName;
    QString date;
};

PrintFrame makeFrame(QPrinter *printer, const QFont &font, const QString &fileName)
{
    const double margin = 0.75 * 72.0;  // 0.75 inches in points
    printer->setPageMargins(QMarginsF(margin, margin, margin, margin), QPageLayout::Point);
    PrintFrame frame;
    frame.footerFont = font;
    frame.footerFont.setPointSize(10);
    frame.headerFont = frame.footerFont;
    frame.headerFont.setBold(true);
    const QRectF pageRect = printer->pageRect(QPrinter::DevicePixel);
    frame.page = QRect(0, 0, int(pageRect.width()), int(pageRect.height()));
    const int header = int(QFontMetricsF(frame.headerFont, printer).height() * 2.0);
    const int footer = int(QFontMetricsF(frame.footerFont, printer).height() * 2.0);
    frame.text = frame.page.adjusted(0, header, 0, -footer);
    frame.fileName = fileName.isEmpty() ? trMainWindow("Untitled") : fileName;
    frame.date = QDate::currentDate().toString(QLocale().dateFormat(QLocale::LongFormat));
    return frame;
}

void paintFrame(QPainter &painter, const PrintFrame &frame, int page, int pages)
{
    const QFontMetricsF headerFm(frame.headerFont, painter.device());
    const QFontMetricsF footerFm(frame.footerFont, painter.device());
    painter.setPen(Qt::black);
    painter.setFont(frame.headerFont);
    const QRectF headerRect(0, 0, frame.page.width(), headerFm.height());
    painter.drawText(headerRect, Qt::AlignLeft | Qt::AlignVCenter, frame.fileName);
    painter.drawText(headerRect, Qt::AlignRight | Qt::AlignVCenter, frame.date);
    painter.drawLine(QPointF(0, headerFm.height() + 4), QPointF(frame.page.width(), headerFm.height() + 4));
    painter.setFont(frame.footerFont);
    const QString footer = trMainWindow("Page %1 of %2").arg(page + 1).arg(pages);
    const QRectF footerRect(0, frame.page.height() - footerFm.height(), frame.page.width(), footerFm.height());
    painter.drawText(footerRect, Qt::AlignCenter, footer);
    const double lineY = frame.text.bottom() + 4;
    painter.drawLine(QPointF(0, lineY), QPointF(frame.page.width(), lineY));
}

} // namespace

void Editor::printPages(QPrinter *printer) const
{
    if (!printer)
        return;
    const PrintFrame frame = makeFrame(printer, font(), m_document ? m_document->displayName() : QString());
    QPainter painter;
    if (!painter.begin(printer))
        return;
    send(SCI_SETPRINTCOLOURMODE, SC_PRINT_COLOURONWHITE);
    Sci_RangeToFormatFull range{};
    range.hdc = printer;
    range.hdcTarget = printer;
    range.rc = {frame.text.left(), frame.text.top(), frame.text.right(), frame.text.bottom()};
    range.rcPage = {frame.page.left(), frame.page.top(), frame.page.right(), frame.page.bottom()};
    const sptr_t length = send(SCI_GETLENGTH);
    // A measuring pass first, for the page count the footers show.
    int pages = 0;
    for (sptr_t pos = 0; pages == 0 || pos < length; ++pages) {
        range.chrg = {pos, length};
        const sptr_t next = send(SCI_FORMATRANGEFULL, false, reinterpret_cast<sptr_t>(&range));
        pos = next > pos ? next : length;  // never loop on a page that fits nothing
    }
    int page = 0;
    sptr_t pos = 0;
    do {
        if (page > 0)
            printer->newPage();
        paintFrame(painter, frame, page, pages);
        range.chrg = {pos, length};
        const sptr_t next = send(SCI_FORMATRANGEFULL, true, reinterpret_cast<sptr_t>(&range));
        pos = next > pos ? next : length;
        ++page;
    } while (pos < length);
    painter.end();
}
