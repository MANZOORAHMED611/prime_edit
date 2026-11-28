// Printing, moved here from MainWindow::printDocument unchanged in output, so
// MainWindow no longer reads the QTextDocument. The highlighted text comes
// from each block's layout formats; the Scintilla port (SB2) replaces
// paintPrintLine with the buffer's styles.
#include "editor.h"
#include "core/document.h"

#include <QCoreApplication>
#include <QDate>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPrinter>
#include <QTextBlock>
#include <QTextLayout>

namespace {

struct PrintLayout {
    QFont textFont;
    QFont headerFont;
    QFont lineNumFont;
    double pageWidth = 0;
    double pageHeight = 0;
    double lineHeight = 0;
    double headerHeight = 0;
    double footerHeight = 0;
    double lineNumWidth = 0;
    double textStartX = 0;
    int linesPerPage = 0;
    int totalPages = 1;
};

// Strings keep MainWindow's translation context, where they were written.
QString trMainWindow(const char *text)
{
    return QCoreApplication::translate("MainWindow", text);
}

PrintLayout makePrintLayout(QPrinter *printer, const QFont &editorFont, int totalLines)
{
    const double margin = 0.75 * 72.0;  // 0.75 inches in points
    printer->setPageMargins(QMarginsF(margin, margin, margin, margin), QPageLayout::Point);
    const QRectF pageRect = printer->pageRect(QPrinter::DevicePixel);

    PrintLayout layout;
    layout.pageWidth = pageRect.width();
    layout.pageHeight = pageRect.height();
    layout.textFont = editorFont;
    layout.textFont.setPointSize(10);
    layout.headerFont = layout.textFont;
    layout.headerFont.setBold(true);
    layout.lineNumFont = layout.textFont;
    layout.lineNumFont.setPointSize(9);

    const QFontMetricsF textFm(layout.textFont);
    const QFontMetricsF headerFm(layout.headerFont);
    layout.lineHeight = textFm.height();
    layout.headerHeight = headerFm.height() * 2.0;
    layout.footerHeight = textFm.height() * 2.0;
    const double contentHeight = layout.pageHeight - layout.headerHeight - layout.footerHeight;
    layout.linesPerPage = static_cast<int>(contentHeight / layout.lineHeight);

    const QFontMetricsF lineNumFm(layout.lineNumFont);
    layout.lineNumWidth = lineNumFm.horizontalAdvance(QString::number(totalLines)) + 20;
    layout.textStartX = layout.lineNumWidth + 10;
    layout.totalPages = (totalLines + layout.linesPerPage - 1) / layout.linesPerPage;
    if (layout.totalPages < 1) layout.totalPages = 1;
    return layout;
}

// Header: file name left, date right. Footer: page number centred.
void paintPrintFrame(QPainter &painter, const PrintLayout &layout, const QString &fileName,
                     const QString &dateStr, int page)
{
    const QFontMetricsF headerFm(layout.headerFont);
    const QFontMetricsF textFm(layout.textFont);
    painter.setFont(layout.headerFont);
    painter.setPen(Qt::black);
    const QRectF headerRect(0, 0, layout.pageWidth, headerFm.height());
    painter.drawText(headerRect, Qt::AlignLeft | Qt::AlignVCenter, fileName);
    painter.drawText(headerRect, Qt::AlignRight | Qt::AlignVCenter, dateStr);
    const double headerLineY = headerFm.height() + 4;
    painter.drawLine(QPointF(0, headerLineY), QPointF(layout.pageWidth, headerLineY));

    painter.setFont(layout.textFont);
    painter.setPen(Qt::black);
    const QString footerText = trMainWindow("Page %1 of %2").arg(page + 1).arg(layout.totalPages);
    const QRectF footerRect(0, layout.pageHeight - textFm.height(), layout.pageWidth, textFm.height());
    painter.drawText(footerRect, Qt::AlignCenter, footerText);
    const double footerLineY = layout.pageHeight - layout.footerHeight + 4;
    painter.drawLine(QPointF(0, footerLineY), QPointF(layout.pageWidth, footerLineY));
}

void paintFormattedLine(QPainter &painter, const PrintLayout &layout, const QString &lineText,
                        const QList<QTextLayout::FormatRange> &formats, double baseline)
{
    const QFontMetricsF textFm(layout.textFont);
    double x = layout.textStartX;
    int pos = 0;
    for (const QTextLayout::FormatRange &fmt : formats) {
        if (fmt.start > pos) {
            painter.setFont(layout.textFont);
            painter.setPen(Qt::black);
            const QString seg = lineText.mid(pos, fmt.start - pos);
            painter.drawText(QPointF(x, baseline), seg);
            x += textFm.horizontalAdvance(seg);
        }

        QFont segFont = layout.textFont;
        if (fmt.format.fontWeight() > QFont::Normal)
            segFont.setBold(true);
        if (fmt.format.fontItalic())
            segFont.setItalic(true);
        painter.setFont(segFont);

        QColor fg = fmt.format.foreground().color();
        if (!fg.isValid()) fg = Qt::black;
        painter.setPen(fg);

        const int end = qMin(fmt.start + fmt.length, static_cast<int>(lineText.length()));
        const QString seg = lineText.mid(fmt.start, end - fmt.start);
        painter.drawText(QPointF(x, baseline), seg);
        x += QFontMetricsF(segFont).horizontalAdvance(seg);
        pos = end;
    }
    if (pos < lineText.length()) {
        painter.setFont(layout.textFont);
        painter.setPen(Qt::black);
        painter.drawText(QPointF(x, baseline), lineText.mid(pos));
    }
}

// The line number right-aligned in grey, then the text in its highlight formats.
void paintPrintLine(QPainter &painter, const PrintLayout &layout, const QTextBlock &block,
                    int lineNum, double y)
{
    painter.setFont(layout.lineNumFont);
    painter.setPen(Qt::gray);
    const QRectF lineNumRect(0, y, layout.lineNumWidth, layout.lineHeight);
    painter.drawText(lineNumRect, Qt::AlignRight | Qt::AlignVCenter, QString::number(lineNum));

    const QTextLayout *textLayout = block.layout();
    const QString lineText = block.text();
    const double baseline = y + QFontMetricsF(layout.textFont).ascent();
    if (!textLayout || textLayout->formats().isEmpty()) {
        painter.setFont(layout.textFont);
        painter.setPen(Qt::black);
        painter.drawText(QPointF(layout.textStartX, baseline), lineText);
        return;
    }
    paintFormattedLine(painter, layout, lineText, textLayout->formats(), baseline);
}

} // namespace

void Editor::printPages(QPrinter *printer) const
{
    if (!printer) return;

    const QTextDocument *doc = QPlainTextEdit::document();
    const PrintLayout layout = makePrintLayout(printer, font(), doc->blockCount());
    QString fileName = m_document->fileName();
    if (fileName.isEmpty()) fileName = trMainWindow("Untitled");
    const QString dateStr = QDate::currentDate().toString(QLocale().dateFormat(QLocale::LongFormat));

    QPainter painter;
    if (!painter.begin(printer)) return;

    QTextBlock block = doc->begin();
    for (int page = 0; page < layout.totalPages; ++page) {
        if (page > 0) printer->newPage();
        paintPrintFrame(painter, layout, fileName, dateStr, page);
        double y = layout.headerHeight;
        for (int i = 0; i < layout.linesPerPage && block.isValid(); ++i, block = block.next()) {
            paintPrintLine(painter, layout, block, page * layout.linesPerPage + i + 1, y);
            y += layout.lineHeight;
        }
    }

    painter.end();
}
