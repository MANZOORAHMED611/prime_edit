#include "functionlist.h"
#include "editor.h"
#include "core/document.h"
#include "syntax/lexercatalog.h"

#include <QVBoxLayout>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

FunctionListPanel::FunctionListPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("Functions")});

    m_treeView = new QTreeView(this);
    m_treeView->setModel(m_model);
    m_treeView->setHeaderHidden(false);
    m_treeView->setRootIsDecorated(false);
    m_treeView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_treeView);

    connect(m_treeView, &QTreeView::doubleClicked,
            this, &FunctionListPanel::onDoubleClicked);

    m_debounceTimer.setSingleShot(true);
    m_debounceTimer.setInterval(1000);
    connect(&m_debounceTimer, &QTimer::timeout,
            this, &FunctionListPanel::refresh);
}

void FunctionListPanel::setEditor(Editor *editor)
{
    if (m_editor) {
        disconnect(m_editor.data(), nullptr, &m_debounceTimer, nullptr);
    }

    m_editor = editor;

    if (m_editor) {
        connect(m_editor.data(), &Editor::textChanged,
                &m_debounceTimer, qOverload<>(&QTimer::start));
    }

    refresh();
}

namespace {

// The definition's functionRegex for a language given as an id ("cpp") or a
// display name ("C++"); resolved like the lexer, so "C++" finds cpp.json.
// The C, C++ and Java patterns scan at most 500 characters from a parameter
// list's '(' to its body's '{', atomically, so matching stays linear on long
// runs without ';' '{' '}'. A signature longer than that is not listed.
QRegularExpression functionRegex(const QString &language)
{
    const QString name = LexerCatalog::definitionName(language);
    QFile file(QStringLiteral(":/syntax/%1.json").arg(name));
    if (name.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return QRegularExpression();
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QString pattern = doc.object().value(QStringLiteral("functionRegex")).toString();
    if (pattern.isEmpty()) {
        return QRegularExpression();
    }
    return QRegularExpression(pattern, QRegularExpression::MultilineOption);
}

} // namespace

// Lists the functions of the current editor. Never for a LargeFile view, whose
// text would be a QString of up to twice the file (spec 3.8.8).
void FunctionListPanel::refresh()
{
    m_model->removeRows(0, m_model->rowCount());
    if (!m_editor || !m_editor->document() || m_editor->document()->isPartialView()) {
        return;
    }
    const QRegularExpression regex = functionRegex(m_editor->language());
    if (regex.pattern().isEmpty() || !regex.isValid()) {
        return;
    }

    const QString text = m_editor->toPlainText();
    QRegularExpressionMatchIterator it = regex.globalMatch(text);
    int lineNumber = 1;
    int counted = 0;  // line breaks before this offset are in lineNumber
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        // The first non-empty capture group is the name (patterns use
        // alternation). Its line, not the match's, is the entry's line: a
        // match can start at a return type on the line above.
        QString funcName;
        int offset = 0;
        for (int g = 1; g <= match.lastCapturedIndex() && funcName.isEmpty(); ++g) {
            funcName = match.captured(g).trimmed();
            offset = int(match.capturedStart(g));
        }
        if (funcName.isEmpty()) {
            continue;
        }
        lineNumber += int(QStringView(text).mid(counted, offset - counted).count(QLatin1Char('\n')));
        counted = offset;

        auto *item = new QStandardItem(funcName);
        item->setData(lineNumber, Qt::UserRole);
        item->setToolTip(tr("Line %1").arg(lineNumber));
        m_model->appendRow(item);
    }
}

void FunctionListPanel::onDoubleClicked(const QModelIndex &index)
{
    if (!index.isValid()) {
        return;
    }

    QStandardItem *item = m_model->itemFromIndex(index);
    if (!item) {
        return;
    }

    int line = item->data(Qt::UserRole).toInt();
    emit functionActivated(line);
}
