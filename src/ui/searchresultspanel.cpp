#include "searchresultspanel.h"
#include "ui/untrustedtext.h"
#include "core/document.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>

SearchResultsPanel::SearchResultsPanel(QWidget *parent)
    : QWidget(parent)
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(2);

    // Header row
    QHBoxLayout *headerLayout = new QHBoxLayout();
    m_headerLabel = UntrustedText::plainLabel(tr("Search Results"), this);  // holds the pattern
    m_headerLabel->setStyleSheet("font-weight: bold;");
    headerLayout->addWidget(m_headerLabel);
    headerLayout->addStretch();

    m_clearButton = new QPushButton(tr("Clear"), this);
    m_clearButton->setFixedHeight(24);
    headerLayout->addWidget(m_clearButton);
    layout->addLayout(headerLayout);

    // Tree view
    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("File / Line"), tr("Text")});

    m_treeView = new QTreeView(this);
    m_treeView->setModel(m_model);
    m_treeView->setAlternatingRowColors(true);
    m_treeView->setRootIsDecorated(true);
    m_treeView->header()->setStretchLastSection(true);
    m_treeView->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    layout->addWidget(m_treeView);

    connect(m_treeView, &QTreeView::doubleClicked, this, &SearchResultsPanel::onDoubleClicked);
    connect(m_clearButton, &QPushButton::clicked, this, &SearchResultsPanel::clear);
}

namespace {
constexpr int kLineRole = Qt::UserRole;
constexpr int kPathRole = Qt::UserRole + 1;
constexpr int kDocumentRole = Qt::UserRole + 2;
} // namespace

QStandardItem *SearchResultsPanel::groupItem(const QString &key, const QString &label)
{
    QStandardItem *fileItem = m_fileItems.value(key, nullptr);
    if (!fileItem) {
        fileItem = new QStandardItem(label);
        fileItem->setEditable(false);
        QFont f = fileItem->font();
        f.setBold(true);
        fileItem->setFont(f);
        m_model->appendRow(fileItem);
        m_fileItems[key] = fileItem;
    }
    return fileItem;
}

void SearchResultsPanel::appendResult(QStandardItem *group, const SearchResult &result, int documentIndex,
                                      const QString &label)
{
    QStandardItem *lineItem = new QStandardItem(
        label.isEmpty() ? tr("Line %1, Col %2").arg(result.line).arg(result.column) : label);
    lineItem->setEditable(false);
    lineItem->setData(result.line, kLineRole);
    lineItem->setData(result.filePath, kPathRole);
    if (documentIndex >= 0)
        lineItem->setData(documentIndex, kDocumentRole);

    QStandardItem *textItem = new QStandardItem(result.lineText.trimmed());
    textItem->setEditable(false);

    group->appendRow({lineItem, textItem});
}

void SearchResultsPanel::addResult(const SearchResult &result)
{
    const QString fileKey = result.filePath.isEmpty() ? tr("(Current Document)") : result.filePath;
    appendResult(groupItem(fileKey, fileKey), result, -1);
}

void SearchResultsPanel::addDocumentResult(const SearchResult &result, Document *document, const QString &label)
{
    int index = -1;
    for (int i = 0; i < m_documents.size() && index < 0; ++i) {
        if (m_documents.at(i) == document)
            index = i;
    }
    if (index < 0) {
        index = int(m_documents.size());
        m_documents.append(document);
    }
    const QString key = QStringLiteral("document:%1").arg(index);
    appendResult(groupItem(key, label), result, index);
}

void SearchResultsPanel::addReferenceResult(const QString &group, const SearchResult &result,
                                            const QString &nonFileUri)
{
    QStandardItem *parent = groupItem(QStringLiteral("references:") + group, group);
    const QString where = nonFileUri.isEmpty() ? result.filePath : nonFileUri;
    appendResult(parent, result, -1, QStringLiteral("%1:%2").arg(where).arg(result.line));
    if (!nonFileUri.isEmpty())  // no line role: onDoubleClicked ignores the row
        parent->child(parent->rowCount() - 1, 0)->setData(QVariant(), kLineRole);
}

void SearchResultsPanel::setHeaderText(const QString &text)
{
    m_headerLabel->setText(text);
}

void SearchResultsPanel::setHeader(const QString &pattern, int hits, int files)
{
    m_headerLabel->setText(tr("Search \"%1\" — %2 hits in %3 file(s)")
                           .arg(pattern).arg(hits).arg(files));
}

void SearchResultsPanel::clear()
{
    m_model->removeRows(0, m_model->rowCount());
    m_fileItems.clear();
    m_documents.clear();
    m_headerLabel->setText(tr("Search Results"));
}

void SearchResultsPanel::onDoubleClicked(const QModelIndex &index)
{
    if (!index.isValid()) return;

    QStandardItem *item = m_model->itemFromIndex(index.siblingAtColumn(0));
    if (!item) return;

    const QVariant lineData = item->data(kLineRole);
    if (!lineData.isValid())
        return;
    const QString filePath = item->data(kPathRole).toString();
    const QVariant documentIndex = item->data(kDocumentRole);
    if (documentIndex.isValid())
        emit documentResultActivated(m_documents.value(documentIndex.toInt()).data(), filePath, lineData.toInt());
    else
        emit resultActivated(filePath, lineData.toInt());
}
