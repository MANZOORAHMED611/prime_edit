#pragma once

// D4c characterization dumps (D4 code-standards refactor, workstream D4c).
// A text dump of what a dialog or widget shows and wires up after
// construction, compared against data committed before the refactor, so a
// refactor of the setup functions cannot change any of it unnoticed.
//
// The dump has to read the same on Qt 6.2 (developer machines) and Qt 6.4
// (CI, ubuntu-24.04), so it records only what the application sets: widgets
// Qt creates inside a composite widget (a spin box's line edit, a scroll
// area's scroll bars, objects named "qt_*") are never walked into, and the
// signal receiver counts leave out QObject's own signals.

#include <QHash>
#include <QString>
#include <QStringList>

#include <functional>

class QAction;
class QLayout;
class QMenu;
class QObject;
class QWidget;

namespace d4c {

// Extra lines for one widget, for state no Qt property exposes (a colour
// button's colour). Return an empty list for widgets it does not know.
using ExtraDump = std::function<QStringList(const QWidget *)>;

class WidgetDumper
{
public:
    explicit WidgetDumper(ExtraDump extra = ExtraDump()) : m_extra(std::move(extra)) {}

    // The full dump of top and every application widget under it.
    QString dump(QWidget *top);

private:
    void assignIds(QWidget *w);
    void dumpWidget(QWidget *w, QWidget *top, int depth);
    void dumpProperties(const QWidget *w, const QString &pad);
    void dumpItems(QWidget *w, const QString &pad);
    void dumpObjectChildren(const QWidget *w, const QString &pad);
    void dumpLayout(QLayout *layout, const QString &head, const QString &pad);
    void dumpLayoutItems(QLayout *layout, const QString &pad);
    void dumpFocusChain(QWidget *top);
    QString widgetRef(const QWidget *w) const;

    ExtraDump m_extra;
    QHash<const QWidget *, int> m_ids;
    QList<QWidget *> m_order;
    QStringList m_lines;
};

// The widgets a dump walks into below w, in order: tab pages, splitter
// panes, a scroll area's content, or w's own non-internal child widgets.
QList<QWidget *> childWidgets(QWidget *w);

// Non-zero receiver counts of obj's signals, QObject's own left out, as
// "signal(args)=N" lines.
QStringList signalReceivers(const QObject *obj);

// One action: text, shortcut, tooltip, flags, receivers, and its menu.
QStringList actionLines(QAction *action, const QString &pad);

// Every action of a menu, separators included, nested menus indented.
QStringList menuLines(QMenu *menu, const QString &pad);

// A string with newlines and quotes escaped, in quotes.
QString quoted(const QString &s);

// Compares actual against tests/regression/data/d4/<name>. With
// D4C_WRITE_SNAPSHOTS=1 in the environment it writes the file instead
// (only ever before the refactor starts). On a mismatch the actual dump is
// written to $TMPDIR/<name>.actual and the first differing line is named.
bool matchesSnapshot(const QString &name, const QString &actual, QString *why);

} // namespace d4c
