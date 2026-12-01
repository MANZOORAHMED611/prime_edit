#ifndef SEARCHRESULTSPANEL_H
#define SEARCHRESULTSPANEL_H

#include <QWidget>
#include <QTreeView>
#include <QStandardItemModel>
#include <QPushButton>
#include <QLabel>
#include <QMap>
#include <QPointer>
#include <QVector>
#include "core/searchengine.h"

class Document;

class SearchResultsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit SearchResultsPanel(QWidget *parent = nullptr);

    void addResult(const SearchResult &result);
    // A result in an open document (Find All in Current / All Opened
    // Documents). It is grouped and activated by its Document, never by a tab's
    // name; label heads the group (the path, or an untitled document's name).
    void addDocumentResult(const SearchResult &result, Document *document, const QString &label);
    void setHeader(const QString &pattern, int hits, int files);
    void clear();

signals:
    void resultActivated(const QString &filePath, int line);
    // document is null when it was closed after the search; filePath is then
    // the path it had (empty for an untitled document).
    void documentResultActivated(Document *document, const QString &filePath, int line);

private slots:
    void onDoubleClicked(const QModelIndex &index);

private:
    QStandardItem *groupItem(const QString &key, const QString &label);
    void appendResult(QStandardItem *group, const SearchResult &result, int documentIndex);

    QTreeView *m_treeView;
    QStandardItemModel *m_model;
    QLabel *m_headerLabel;
    QPushButton *m_clearButton;

    QMap<QString, QStandardItem*> m_fileItems;
    QVector<QPointer<Document>> m_documents;  // UserRole + 2 indexes this
};

#endif
