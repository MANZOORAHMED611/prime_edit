#include "test_d4c_dump.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QButtonGroup>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMetaProperty>
#include <QPushButton>
#include <QScrollArea>
#include <QSizeGrip>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>

namespace d4c {

namespace {

// Properties recorded for every widget that has them, in this order.
const char *const kProperties[] = {
    "windowTitle", "modal", "windowModality", "title", "text", "plainText",
    "placeholderText", "toolTip", "statusTip", "whatsThis", "shortcut",
    "checkable", "checked", "enabled", "readOnly", "echoMode", "editable",
    "currentIndex", "currentText", "minimum", "maximum", "value", "singleStep",
    "prefix", "suffix", "orientation", "flat", "default", "autoDefault",
    "frameShape", "frameShadow", "wordWrap", "textFormat", "alignment",
    "widgetResizable", "horizontalScrollBarPolicy", "verticalScrollBarPolicy",
    "undoRedoEnabled", "lineWrapMode", "rootIsDecorated", "selectionMode",
    "headerHidden", "columnCount", "fontFilters", "duplicatesEnabled",
    "insertPolicy", "maxCount", "tabPosition", "documentMode", "tabsClosable",
    "movable", "toolButtonStyle", "popupMode", "autoRaise", "sizeGripEnabled",
    "childrenCollapsible", "focusPolicy", "contextMenuPolicy", "minimumSize",
    "maximumSize", "sizePolicy", "styleSheet",
};

// Class names whose own children are Qt's internals, never walked into.
const char *const kLeafClasses[] = {
    "QAbstractButton", "QAbstractScrollArea", "QComboBox", "QAbstractSpinBox",
    "QAbstractSlider", "QLineEdit", "QLabel", "QTabBar", "QMenu", "QToolBar",
    "QProgressBar", "QSizeGrip", "QSplitterHandle",
};

QString enumText(const QMetaProperty &prop, const QVariant &value)
{
    const QMetaEnum e = prop.enumerator();
    const int raw = value.toInt();
    const QByteArray key = e.isFlag() ? e.valueToKeys(raw) : QByteArray(e.valueToKey(raw));
    return key.isEmpty() ? QString::number(raw) : QString::fromLatin1(key);
}

QString sizePolicyText(const QSizePolicy &p)
{
    const QMetaEnum e = QMetaEnum::fromType<QSizePolicy::Policy>();
    return QStringLiteral("%1/%2 stretch %3/%4")
        .arg(QString::fromLatin1(e.valueToKey(p.horizontalPolicy())),
             QString::fromLatin1(e.valueToKey(p.verticalPolicy())))
        .arg(p.horizontalStretch())
        .arg(p.verticalStretch());
}

QString valueText(const QMetaProperty &prop, const QVariant &value)
{
    if (prop.isEnumType())
        return enumText(prop, value);
    switch (value.metaType().id()) {
    case QMetaType::QString:
        return quoted(value.toString());
    case QMetaType::Bool:
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case QMetaType::QSize: {
        const QSize s = value.toSize();
        return QStringLiteral("%1x%2").arg(s.width()).arg(s.height());
    }
    case QMetaType::QKeySequence:
        return quoted(value.value<QKeySequence>().toString(QKeySequence::PortableText));
    case QMetaType::QSizePolicy:
        return sizePolicyText(value.value<QSizePolicy>());
    default:
        return value.toString();
    }
}

bool isLeaf(const QWidget *w)
{
    for (const char *cls : kLeafClasses) {
        if (w->inherits(cls) && !qobject_cast<const QScrollArea *>(w))
            return true;
    }
    return false;
}

QString spacerText(QSpacerItem *spacer)
{
    const QSize hint = spacer->sizeHint();
    const QSizePolicy p = spacer->sizePolicy();
    return QStringLiteral("spacer %1x%2 %3").arg(hint.width()).arg(hint.height())
        .arg(sizePolicyText(p));
}

QString marginsText(const QLayout *layout)
{
    const QMargins m = layout->contentsMargins();
    return QStringLiteral("margins %1,%2,%3,%4").arg(m.left()).arg(m.top()).arg(m.right())
        .arg(m.bottom());
}

QString spacingText(const QLayout *layout)
{
    if (auto *grid = qobject_cast<const QGridLayout *>(layout))
        return QStringLiteral("spacing %1/%2").arg(grid->horizontalSpacing())
            .arg(grid->verticalSpacing());
    if (auto *form = qobject_cast<const QFormLayout *>(layout))
        return QStringLiteral("spacing %1/%2").arg(form->horizontalSpacing())
            .arg(form->verticalSpacing());
    return QStringLiteral("spacing %1").arg(layout->spacing());
}

// Where item i sits in its layout: grid cell, form row and role, or stretch.
QString positionText(QLayout *layout, int i)
{
    if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
        int row = 0, col = 0, rowSpan = 0, colSpan = 0;
        grid->getItemPosition(i, &row, &col, &rowSpan, &colSpan);
        return QStringLiteral("cell %1,%2 span %3x%4 ").arg(row).arg(col).arg(rowSpan)
            .arg(colSpan);
    }
    if (auto *form = qobject_cast<QFormLayout *>(layout)) {
        int row = 0;
        QFormLayout::ItemRole role = QFormLayout::LabelRole;
        form->getItemPosition(i, &row, &role);
        return QStringLiteral("row %1 role %2 ").arg(row).arg(int(role));
    }
    if (auto *box = qobject_cast<QBoxLayout *>(layout))
        return QStringLiteral("stretch %1 ").arg(box->stretch(i));
    return QString();
}

QStringList itemViewLines(QWidget *w, const QString &pad)
{
    QStringList out;
    auto *tree = qobject_cast<QTreeView *>(w);
    if (tree && tree->header()) {
        QHeaderView *h = tree->header();
        out << pad + QStringLiteral("stretchLastSection: %1").arg(h->stretchLastSection());
        // Only widths the code set: the default width follows the font.
        for (int c = 0; c < h->count(); ++c) {
            if (h->sectionSize(c) != h->defaultSectionSize())
                out << pad + QStringLiteral("columnWidth %1: %2").arg(c).arg(h->sectionSize(c));
        }
    }
    if (auto *treeWidget = qobject_cast<QTreeWidget *>(w)) {
        QTreeWidgetItem *header = treeWidget->headerItem();
        for (int c = 0; c < header->columnCount(); ++c)
            out << pad + QStringLiteral("header %1: %2").arg(c).arg(quoted(header->text(c)));
        for (int i = 0; i < treeWidget->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = treeWidget->topLevelItem(i);
            for (int c = 0; c < item->columnCount(); ++c) {
                const QVariant check = item->data(c, Qt::CheckStateRole);
                out << pad + QStringLiteral("item %1.%2: %3 user=%4 check=%5").arg(i).arg(c)
                    .arg(quoted(item->text(c)), item->data(c, Qt::UserRole).toString(),
                         check.isValid() ? QString::number(check.toInt()) : QStringLiteral("-"));
            }
        }
    }
    if (auto *list = qobject_cast<QListWidget *>(w)) {
        for (int i = 0; i < list->count(); ++i)
            out << pad + QStringLiteral("item %1: %2").arg(i).arg(quoted(list->item(i)->text()));
    }
    return out;
}

QStringList containerLines(QWidget *w, const QString &pad)
{
    QStringList out;
    if (auto *combo = qobject_cast<QComboBox *>(w)) {
        if (qobject_cast<QFontComboBox *>(w))
            return {pad + QStringLiteral("items: (system fonts, not recorded)")};
        for (int i = 0; i < combo->count(); ++i)
            out << pad + QStringLiteral("item %1: %2 data=%3").arg(i)
                .arg(quoted(combo->itemText(i)), combo->itemData(i).toString());
    }
    if (auto *tabs = qobject_cast<QTabWidget *>(w)) {
        for (int i = 0; i < tabs->count(); ++i)
            out << pad + QStringLiteral("tab %1: %2 tip=%3 enabled=%4").arg(i)
                .arg(quoted(tabs->tabText(i)), quoted(tabs->tabToolTip(i)))
                .arg(tabs->isTabEnabled(i));
    }
    if (auto *splitter = qobject_cast<QSplitter *>(w)) {
        QStringList sizes;
        for (int s : splitter->sizes())
            sizes << QString::number(s);
        out << pad + QStringLiteral("sizes: ") + sizes.join(QLatin1Char(','));
    }
    QMenu *menu = nullptr;
    if (auto *push = qobject_cast<QPushButton *>(w))
        menu = push->menu();
    else if (auto *tool = qobject_cast<QToolButton *>(w))
        menu = tool->menu();
    if (menu)
        out << pad + QStringLiteral("menu:") << menuLines(menu, pad + QStringLiteral("  "));
    return out;
}

} // namespace

QString quoted(const QString &s)
{
    QString e = s;
    e.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    e.replace(QLatin1Char('"'), QLatin1String("\\\""));
    e.replace(QLatin1Char('\n'), QLatin1String("\\n"));
    e.replace(QLatin1Char('\t'), QLatin1String("\\t"));
    return QLatin1Char('"') + e + QLatin1Char('"');
}

QList<QWidget *> childWidgets(QWidget *w)
{
    QList<QWidget *> out;
    if (auto *tabs = qobject_cast<QTabWidget *>(w)) {
        for (int i = 0; i < tabs->count(); ++i) out << tabs->widget(i);
    } else if (auto *stack = qobject_cast<QStackedWidget *>(w)) {
        for (int i = 0; i < stack->count(); ++i) out << stack->widget(i);
    } else if (auto *splitter = qobject_cast<QSplitter *>(w)) {
        for (int i = 0; i < splitter->count(); ++i) out << splitter->widget(i);
    } else if (auto *scroll = qobject_cast<QScrollArea *>(w)) {
        if (scroll->widget()) out << scroll->widget();
    } else if (auto *box = qobject_cast<QDialogButtonBox *>(w)) {
        for (QAbstractButton *b : box->buttons()) out << b;
    } else if (!isLeaf(w)) {
        for (QObject *child : w->children()) {
            auto *cw = qobject_cast<QWidget *>(child);
            if (!cw || cw->isWindow() || cw->objectName().startsWith(QLatin1String("qt_"))
                || qobject_cast<QSizeGrip *>(cw))
                continue;
            out << cw;
        }
    }
    return out;
}

QStringList signalReceivers(const QObject *obj)
{
    // receivers() is protected; a pointer to it through a public using-
    // declaration is a pointer to QObject's member, callable on any QObject.
    struct Peek : QObject { using QObject::receivers; };
    using ReceiversFn = int (QObject::*)(const char *) const;
    const ReceiversFn receivers = &Peek::receivers;

    QStringList out;
    const QMetaObject *mo = obj->metaObject();
    for (int i = QObject::staticMetaObject.methodCount(); i < mo->methodCount(); ++i) {
        const QMetaMethod m = mo->method(i);
        if (m.methodType() != QMetaMethod::Signal)
            continue;
        const QByteArray sig = QByteArray::number(QSIGNAL_CODE) + m.methodSignature();
        const int n = (obj->*receivers)(sig.constData());
        if (n > 0)
            out << QString::fromLatin1(m.methodSignature()) + QLatin1Char('=') + QString::number(n);
    }
    return out;
}

QStringList actionLines(QAction *action, const QString &pad)
{
    if (action->isSeparator())
        return {pad + QStringLiteral("----")};
    QStringList out;
    out << pad + QStringLiteral("action %1 shortcut=%2 tip=%3 checkable=%4 checked=%5 enabled=%6")
        .arg(quoted(action->text()),
             quoted(action->shortcut().toString(QKeySequence::PortableText)),
             quoted(action->toolTip()))
        .arg(action->isCheckable()).arg(action->isChecked()).arg(action->isEnabled());
    const QStringList receivers = signalReceivers(action);
    if (!receivers.isEmpty())
        out << pad + QStringLiteral("  receivers: ") + receivers.join(QLatin1Char(' '));
    if (action->menu())
        out << menuLines(action->menu(), pad + QStringLiteral("  "));
    return out;
}

QStringList menuLines(QMenu *menu, const QString &pad)
{
    QStringList out;
    out << pad + QStringLiteral("menu %1").arg(quoted(menu->title()));
    for (QAction *a : menu->actions())
        out << actionLines(a, pad + QStringLiteral("  "));
    return out;
}

QString WidgetDumper::dump(QWidget *top)
{
    m_ids.clear();
    m_order.clear();
    m_lines.clear();
    assignIds(top);
    m_lines << QStringLiteral("size: %1x%2").arg(top->width()).arg(top->height());
    dumpWidget(top, top, 0);
    dumpFocusChain(top);
    return m_lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void WidgetDumper::assignIds(QWidget *w)
{
    m_ids.insert(w, m_order.size());
    m_order << w;
    for (QWidget *child : childWidgets(w))
        assignIds(child);
}

QString WidgetDumper::widgetRef(const QWidget *w) const
{
    if (!w)
        return QStringLiteral("null");
    const auto it = m_ids.constFind(w);
    if (it == m_ids.constEnd())
        return QStringLiteral("internal ") + QString::fromLatin1(w->metaObject()->className());
    return QLatin1Char('#') + QString::number(*it);
}

void WidgetDumper::dumpWidget(QWidget *w, QWidget *top, int depth)
{
    const QString pad(depth * 2, QLatin1Char(' '));
    const QString inner = pad + QStringLiteral("  ");
    m_lines << pad + QStringLiteral("%1 %2 %3").arg(widgetRef(w),
        QString::fromLatin1(w->metaObject()->className()), quoted(w->objectName()));
    m_lines << inner + QStringLiteral("hidden=%1 visibleToTop=%2")
        .arg(w->isHidden()).arg(w == top || w->isVisibleTo(top));
    dumpProperties(w, inner);
    dumpItems(w, inner);
    for (QAction *a : w->actions())
        m_lines << actionLines(a, inner);
    const QStringList receivers = signalReceivers(w);
    if (!receivers.isEmpty())
        m_lines << inner + QStringLiteral("receivers: ") + receivers.join(QLatin1Char(' '));
    dumpObjectChildren(w, inner);
    if (m_extra)
        for (const QString &line : m_extra(w)) m_lines << inner + line;
    if (w->layout())
        dumpLayout(w->layout(), inner, inner);
    for (QWidget *child : childWidgets(w))
        dumpWidget(child, top, depth + 1);
}

void WidgetDumper::dumpProperties(const QWidget *w, const QString &pad)
{
    const QMetaObject *mo = w->metaObject();
    const bool fontCombo = qobject_cast<const QFontComboBox *>(w) != nullptr;
    for (const char *name : kProperties) {
        const int index = mo->indexOfProperty(name);
        if (index < 0)
            continue;
        if (fontCombo && (qstrcmp(name, "currentText") == 0 || qstrcmp(name, "currentIndex") == 0))
            continue;  // the system's fonts decide them
        const QMetaProperty prop = mo->property(index);
        m_lines << pad + QString::fromLatin1(name) + QStringLiteral(": ")
            + valueText(prop, prop.read(w));
    }
    if (w->testAttribute(Qt::WA_SetFont)) {
        const QFont f = w->font();
        m_lines << pad + QStringLiteral("font: family=%1 pointSize=%2 styleHint=%3 weight=%4")
            .arg(quoted(f.family())).arg(f.pointSize()).arg(int(f.styleHint())).arg(f.weight());
    }
}

void WidgetDumper::dumpItems(QWidget *w, const QString &pad)
{
    m_lines << itemViewLines(w, pad);
    m_lines << containerLines(w, pad);
}

void WidgetDumper::dumpObjectChildren(const QWidget *w, const QString &pad)
{
    for (QObject *child : w->children()) {
        auto *group = qobject_cast<QButtonGroup *>(child);
        if (!group)
            continue;
        QStringList members;
        for (QAbstractButton *b : group->buttons())
            members << widgetRef(b) + QLatin1Char('=') + QString::number(group->id(b));
        m_lines << pad + QStringLiteral("buttonGroup exclusive=%1: %2")
            .arg(group->exclusive()).arg(members.join(QLatin1Char(' ')));
    }
}

// head prefixes the layout's own line (its position in a parent layout);
// pad indents its items.
void WidgetDumper::dumpLayout(QLayout *layout, const QString &head, const QString &pad)
{
    m_lines << head + QStringLiteral("layout %1 %2 %3 constraint=%4")
        .arg(QString::fromLatin1(layout->metaObject()->className()), marginsText(layout),
             spacingText(layout))
        .arg(int(layout->sizeConstraint()));
    if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
        QStringList stretches;
        for (int r = 0; r < grid->rowCount(); ++r) stretches << QString::number(grid->rowStretch(r));
        stretches << QStringLiteral("|");
        for (int c = 0; c < grid->columnCount(); ++c)
            stretches << QString::number(grid->columnStretch(c));
        m_lines << pad + QStringLiteral("  stretches: ") + stretches.join(QLatin1Char(' '));
    }
    dumpLayoutItems(layout, pad + QStringLiteral("  "));
}

void WidgetDumper::dumpLayoutItems(QLayout *layout, const QString &pad)
{
    for (int i = 0; i < layout->count(); ++i) {
        QLayoutItem *item = layout->itemAt(i);
        const QString where = pad + positionText(layout, i)
            + QStringLiteral("align %1 ").arg(int(item->alignment()));
        if (QWidget *w = item->widget())
            m_lines << where + QStringLiteral("widget ") + widgetRef(w);
        else if (QLayout *sub = item->layout())
            dumpLayout(sub, where, pad);
        else if (QSpacerItem *spacer = item->spacerItem())
            m_lines << where + spacerText(spacer);
    }
}

void WidgetDumper::dumpFocusChain(QWidget *top)
{
    QStringList chain;
    for (QWidget *w = top->nextInFocusChain(); w && w != top; w = w->nextInFocusChain()) {
        if (m_ids.contains(w) && w->focusPolicy() != Qt::NoFocus)
            chain << widgetRef(w);
    }
    m_lines << QStringLiteral("focus chain: ") + chain.join(QLatin1Char(' '));
}

bool matchesSnapshot(const QString &name, const QString &actual, QString *why)
{
    const QString path = QStringLiteral(PRIMEEDIT_SOURCE_DIR "/tests/regression/data/d4/") + name;
    QFile file(path);
    if (qEnvironmentVariableIntValue("D4C_WRITE_SNAPSHOTS") == 1) {
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return (*why = QStringLiteral("cannot write ") + path), false;
        file.write(actual.toUtf8());
        return true;
    }
    if (!file.open(QIODevice::ReadOnly))
        return (*why = QStringLiteral("missing snapshot ") + path), false;
    const QString expected = QString::fromUtf8(file.readAll());
    if (expected == actual)
        return true;
    QFile out(QDir::tempPath() + QLatin1Char('/') + name + QStringLiteral(".actual"));
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        out.write(actual.toUtf8());
    const QStringList e = expected.split(QLatin1Char('\n'));
    const QStringList a = actual.split(QLatin1Char('\n'));
    int line = 0;
    while (line < e.size() && line < a.size() && e.at(line) == a.at(line)) ++line;
    *why = QStringLiteral("%1 differs at line %2:\n  expected: %3\n  actual:   %4\n  (full dump: %5)")
        .arg(name).arg(line + 1).arg(e.value(line), a.value(line), out.fileName());
    return false;
}

} // namespace d4c
