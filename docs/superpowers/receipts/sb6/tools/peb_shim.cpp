// SB6 measurement shim (LD_PRELOAD). Runs inside any PrimeEdit binary built on
// the system Qt 6 (1.0.2 and 1.1.0 alike), offscreen, and executes the steps
// in PEB_SCRIPT (";"-separated "op:arg"), writing one JSON line per result to
// PEB_OUT. Times are ms since PEB_T0_NS (CLOCK_REALTIME at launch).
//
// A paint is "done" at the end of the top-level UpdateRequest/Expose delivery
// that painted an editor viewport (a widget whose parent inherits "Editor"),
// so it includes the backing-store flush.
#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPlainTextEdit>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextDocument>
#include <QTimer>
#include <QWindow>
#include <functional>
#include <memory>
#include <time.h>
#include <unistd.h>

namespace {

double nowMs()
{
    static const qint64 t0 = qgetenv("PEB_T0_NS").toLongLong();
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return double(qint64(ts.tv_sec) * 1000000000LL + ts.tv_nsec - t0) / 1e6;
}

QJsonObject procStatus()
{
    QFile f(QStringLiteral("/proc/self/status"));
    QJsonObject o;
    if (!f.open(QIODevice::ReadOnly)) return o;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (line.startsWith("VmRSS:") || line.startsWith("VmHWM:")) {
            o[QString::fromLatin1(line.left(5))] =
                line.mid(6).trimmed().split(' ').first().toLongLong();
        }
    }
    return o;
}

void emitLine(QJsonObject o)
{
    o["t_ms"] = qRound(nowMs() * 10) / 10.0;
    QFile f(QString::fromLocal8Bit(qgetenv("PEB_OUT")));
    if (f.open(QIODevice::Append)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
    }
}

bool isEditorViewport(QObject *obj)
{
    QWidget *w = qobject_cast<QWidget *>(obj);
    if (!w || !w->parentWidget() || !w->parentWidget()->inherits("Editor")) return false;
    auto *area = qobject_cast<QAbstractScrollArea *>(w->parentWidget());
    return area && area->viewport() == w;
}

bool isTopLevel(QObject *obj)
{
    return obj->isWindowType()
        || (obj->isWidgetType() && static_cast<QWidget *>(obj)->isWindow());
}

class Runner : public QObject
{
public:
    QStringList steps;
    int index = 0;
    double lastPaint = -1;
    double firstPaint = -1;
    int paints = 0;
    bool painted = false;
    int depth = 0;

    bool eventFilter(QObject *obj, QEvent *e) override
    {
        if (e->type() == QEvent::Paint && isEditorViewport(obj)) {
            painted = true;
            return false;
        }
        const bool wrap = (e->type() == QEvent::UpdateRequest || e->type() == QEvent::Expose)
            && isTopLevel(obj);
        if (!wrap || depth > 0) return false;
        ++depth;
        painted = false;
        obj->event(e);
        --depth;
        if (painted) {
            lastPaint = nowMs();
            if (firstPaint < 0) {
                firstPaint = lastPaint;
                emitLine({{"event", "first_editor_paint"}, {"ms", firstPaint},
                          {"status", procStatus()}});
            }
            ++paints;
        }
        return true;
    }

    QWidget *editor() const
    {
        QWidget *focus = QApplication::focusWidget();
        while (focus && !focus->inherits("Editor")) focus = focus->parentWidget();
        if (focus) return focus;
        for (QWidget *w : QApplication::allWidgets()) {
            if (w->inherits("Editor") && w->isVisible()) return w;
        }
        return nullptr;
    }

    void next(int delayMs = 0) { QTimer::singleShot(delayMs, this, [this] { runStep(); }); }

    static void sendKey(QWidget *target, const QKeySequence &seq, const QString &text = {})
    {
        if (!target) return;
        const QKeyCombination combo = seq[0];
        QKeyEvent press(QEvent::KeyPress, combo.key(), combo.keyboardModifiers(), text);
        QKeyEvent release(QEvent::KeyRelease, combo.key(), combo.keyboardModifiers(), text);
        QCoreApplication::sendEvent(target, &press);
        QCoreApplication::sendEvent(target, &release);
    }

    void settle(int quietMs, double start, int timeoutMs)
    {
        const double ref = qMax(lastPaint, start);
        if (nowMs() - ref >= quietMs || nowMs() - start >= timeoutMs) {
            emitLine({{"event", "settled"}, {"first_paint_ms", firstPaint},
                      {"settled_ms", lastPaint}, {"paints", paints},
                      {"timed_out", nowMs() - start >= timeoutMs}, {"status", procStatus()}});
            next();
            return;
        }
        QTimer::singleShot(20, this, [=] { settle(quietMs, start, timeoutMs); });
    }

    // keys:N,SEQ,TEXT  - N keystrokes, each timed from send to paint done.
    void measureKeys(const QString &arg)
    {
        const QStringList parts = arg.split(',');
        const int count = parts.value(0).toInt();
        const QKeySequence seq(parts.value(1));
        const QString text = parts.value(2);
        auto results = std::make_shared<QJsonArray>();
        auto one = std::make_shared<std::function<void(int)>>();
        *one = [=](int k) {
            if (k == count) {
                emitLine({{"event", "keys"}, {"key", seq.toString()}, {"ms", *results},
                          {"status", procStatus()}});
                next(200);
                return;
            }
            const int before = paints;
            const double t0 = nowMs();
            sendKey(editor(), seq, text);
            pollPaint(before, t0, [=](double ms) {
                results->append(ms < 0 ? QJsonValue() : QJsonValue(qRound(ms * 100) / 100.0));
                QTimer::singleShot(100, this, [=] { (*one)(k + 1); });
            });
        };
        (*one)(0);
    }

    void pollPaint(int before, double t0, std::function<void(double)> done)
    {
        if (paints > before) {
            done(lastPaint - t0);
        } else if (nowMs() - t0 > 30000) {
            done(-1);
        } else {
            QTimer::singleShot(0, this, [=] { pollPaint(before, t0, done); });
        }
    }

    // open:PATH - MainWindow::openFile (a public slot in both builds), timed
    // from the call to the first editor paint done after it.
    void openTimed(const QString &path)
    {
        QWidget *window = nullptr;
        for (QWidget *w : QApplication::topLevelWidgets()) {
            if (w->inherits("MainWindow")) window = w;
        }
        const int before = paints;
        const double t0 = nowMs();
        const bool ok = window && QMetaObject::invokeMethod(window, "openFile", Qt::DirectConnection,
                                                             Q_ARG(QString, path));
        const double callMs = nowMs() - t0;
        pollPaint(before, t0, [=](double ms) {
            emitLine({{"event", "open"}, {"path", path}, {"ok", ok}, {"call_ms", callMs},
                      {"first_paint_ms", ms}, {"status", procStatus()}});
            next();
        });
    }

    static QString editorText(QWidget *ed)
    {
        if (auto *pte = qobject_cast<QPlainTextEdit *>(ed)) {  // 1.0.2
            QString t = pte->document()->toRawText();
            t.replace(QChar(0x2029), QLatin1Char('\n'));
            return t;
        }
        QApplication::clipboard()->clear();
        sendKey(ed, QKeySequence(QStringLiteral("Ctrl+A")));
        sendKey(ed, QKeySequence(QStringLiteral("Ctrl+C")));
        return QApplication::clipboard()->text();
    }

    static QStringList statusTexts()
    {
        QStringList out;
        for (QWidget *w : QApplication::allWidgets()) {
            auto *sb = qobject_cast<QStatusBar *>(w);
            if (!sb) continue;
            for (QLabel *l : sb->findChildren<QLabel *>()) {
                if (l->isVisible() && !l->text().isEmpty()) out << l->text();
            }
        }
        return out;
    }

    static QWidget *editorIn(QWidget *page)
    {
        if (!page) return nullptr;
        if (page->inherits("Editor")) return page;
        for (QWidget *c : page->findChildren<QWidget *>()) {
            if (c->inherits("Editor")) return c;
        }
        return nullptr;
    }

    void dumpTab(QTabWidget *tw, int i, int pane)
    {
        tw->setCurrentIndex(i);
        QCoreApplication::processEvents();
        QWidget *ed = editorIn(tw->widget(i));
        const QString text = ed ? editorText(ed) : QString();
        const QByteArray utf8 = text.toUtf8();
        emitLine({{"event", "tab"}, {"pane", pane}, {"index", i}, {"title", tw->tabText(i)},
                  {"tooltip", tw->tabToolTip(i)}, {"utf8_bytes", utf8.size()},
                  {"sha256", QString::fromLatin1(
                       QCryptographicHash::hash(utf8, QCryptographicHash::Sha256).toHex())},
                  {"head", text.left(120)},
                  {"status_bar", QJsonArray::fromStringList(statusTexts())}});
    }

    void dump()
    {
        int pane = 0;
        for (QWidget *w : QApplication::allWidgets()) {
            auto *tw = qobject_cast<QTabWidget *>(w);
            if (!tw || tw->count() == 0 || !editorIn(tw->widget(0))) continue;
            for (int i = 0; i < tw->count(); ++i) dumpTab(tw, i, pane);
            ++pane;
        }
        next(100);
    }

    static bool triggerAction(const QString &name)
    {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            for (QAction *a : w->findChildren<QAction *>()) {
                if (QString(a->text()).remove(QLatin1Char('&')) == name && a->isEnabled()) {
                    a->trigger();
                    return true;
                }
            }
        }
        return false;
    }

    void runStep()
    {
        if (index >= steps.size()) return;
        const QString step = steps.at(index++);
        const int colon = step.indexOf(QLatin1Char(':'));
        const QString op = colon < 0 ? step : step.left(colon);
        const QString arg = colon < 0 ? QString() : step.mid(colon + 1);
        if (op == QLatin1String("settle")) {
            const QStringList p = arg.split(',');
            settle(p.value(0, "2000").toInt(), nowMs(), p.value(1, "120000").toInt());
        } else if (op == QLatin1String("keys")) {
            measureKeys(arg);
        } else if (op == QLatin1String("measure")) {
            measureKeys(QStringLiteral("1,") + arg);
        } else if (op == QLatin1String("dump")) {
            dump();
        } else if (op == QLatin1String("wait")) {
            next(arg.toInt());
        } else if (op == QLatin1String("open")) {
            openTimed(arg);
        } else {
            simpleStep(op, arg);
            next(50);
        }
    }

    void simpleStep(const QString &op, const QString &arg)
    {
        if (op == QLatin1String("rss")) {
            emitLine({{"event", "rss"}, {"label", arg}, {"status", procStatus()}});
        } else if (op == QLatin1String("tab")) {
            for (QWidget *w : QApplication::allWidgets()) {
                auto *tw = qobject_cast<QTabWidget *>(w);
                if (tw && tw->count() > 0 && editorIn(tw->widget(0)) && tw->isVisible()) {
                    tw->setCurrentIndex(arg.toInt());
                    if (QWidget *ed = editorIn(tw->currentWidget())) ed->setFocus();
                    break;
                }
            }
        } else if (op == QLatin1String("sb")) {
            emitLine({{"event", "status_bar"}, {"texts", QJsonArray::fromStringList(statusTexts())}});
        } else if (op == QLatin1String("key")) {
            sendKey(editor(), QKeySequence(arg));
        } else if (op == QLatin1String("type")) {
            for (const QChar c : arg) sendKey(editor(), QKeySequence(Qt::Key_X), QString(c));
        } else if (op == QLatin1String("action")) {
            emitLine({{"event", "action"}, {"name", arg}, {"ok", triggerAction(arg)}});
        } else if (op == QLatin1String("paste")) {
            QFile f(arg);
            const bool ok = f.open(QIODevice::ReadOnly);
            QApplication::clipboard()->setText(QString::fromUtf8(f.readAll()));
            sendKey(editor(), QKeySequence(QStringLiteral("Ctrl+V")));
            emitLine({{"event", "pasted"}, {"file", arg}, {"ok", ok}});
        } else if (op == QLatin1String("close")) {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (w->inherits("MainWindow")) w->close();
            }
        } else if (op == QLatin1String("exit")) {
            emitLine({{"event", "exit"}, {"status", procStatus()}});
            ::_exit(0);
        }
    }
};

void start()
{
    auto *runner = new Runner;
    runner->steps = QString::fromLocal8Bit(qgetenv("PEB_SCRIPT"))
                        .split(QLatin1Char(';'), Qt::SkipEmptyParts);
    qApp->installEventFilter(runner);
    emitLine({{"event", "app_constructed"}, {"status", procStatus()}});
    runner->next();
}

}  // namespace

Q_COREAPP_STARTUP_FUNCTION(start)
