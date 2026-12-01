// C1: tab and interface bugs (QA on 1.1.1). Every case drives a real
// MainWindow.
// 1. An untitled tab lost its number once edited ("Untitled 2" became
//    "Untitled *", then "Untitled" after undo), in the tab, the close prompt,
//    the Window menu, the title bar and the cached draft.
#include "support.h"

#include "core/document.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"
#include "ui/tabwidget.h"

#include <QAbstractButton>
#include <QAction>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

namespace {

// Answers every QMessageBox opened while it is alive with one button and
// keeps each prompt's text, so a test can count prompts and read them.
class PromptAnswerer
{
public:
    explicit PromptAnswerer(QMessageBox::StandardButton answer)
    {
        QObject::connect(&m_timer, &QTimer::timeout, [this, answer]() {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || !box->button(answer))
                return;
            m_texts.append(box->text());
            box->button(answer)->click();
        });
        m_timer.start(20);
    }
    int answered() const { return int(m_texts.size()); }
    QStringList texts() const { return m_texts; }

private:
    QTimer m_timer;
    QStringList m_texts;
};

bool showActive(MainWindow &mw)
{
    mw.show();
    mw.activateWindow();
    return QTest::qWaitForWindowActive(&mw);
}

TabWidget *secondPane(MainWindow &mw)
{
    for (TabWidget *tw : mw.findChildren<TabWidget *>()) {
        if (tw != mw.tabWidget())
            return tw;
    }
    return nullptr;
}

bool moveCurrentToOtherView(MainWindow &mw)
{
    return QMetaObject::invokeMethod(&mw, "moveToOtherView", Qt::DirectConnection);
}

QString tabTextOf(TabWidget *tw, Editor *editor)
{
    return tw->tabText(tw->indexOf(editor));
}

QStringList windowMenuTitles(MainWindow &mw)
{
    for (QAction *top : mw.menuBar()->actions()) {
        if (top->text().remove(QLatin1Char('&')) != QLatin1String("Window") || !top->menu())
            continue;
        emit top->menu()->aboutToShow();
        QStringList titles;
        for (QAction *a : top->menu()->actions())
            titles << a->text();
        return titles;
    }
    return {};
}

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + "/sessions/unsaved";
}

void resetCache()
{
    for (const QString &suffix : {"", ".new", ".old", "_tmp", ".corrupt"})
        QDir(cacheDir() + suffix).removeRecursively();
    QDir().mkpath(cacheDir());
}

bool writeUntitledDraft(const QString &name, const QString &text, const QString &title)
{
    QJsonObject obj;
    obj["text"] = text;
    obj["originalFilePath"] = QString();
    obj["encoding"] = "UTF-8";
    obj["title"] = title;
    return regression::writeBytes(cacheDir() + "/" + name, QJsonDocument(obj).toJson());
}

Editor *editorWithText(const MainWindow &mw, const QString &text)
{
    for (Editor *editor : mw.allEditors()) {
        if (editor->toPlainText() == text)
            return editor;
    }
    return nullptr;
}

} // namespace

class TestC1TabsUi : public QObject
{
    Q_OBJECT

private slots:
    void init() { resetCache(); }
    void cleanupTestCase() { resetCache(); }

    // Bug 1
    void untitledNumberSurvivesEditAndUndo();
    void editedUntitledTabsKeepDistinctNamesEverywhere();
    void untitledNameSurvivesMoveToOtherView();
    void restoredUntitledDraftsKeepUniqueNumbers();
};

// Bug 1: New gave "Untitled 2"; one typed character made it "Untitled *" and
// undo made it "Untitled". The title bar followed the same wrong name.
void TestC1TabsUi::untitledNumberSurvivesEditAndUndo()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(editor);
    TabWidget *tabs = mw.tabWidget();
    QCOMPARE(tabTextOf(tabs, editor), QStringLiteral("Untitled 2"));

    typeText(editor, QStringLiteral("x"));
    QCOMPARE(tabTextOf(tabs, editor), QStringLiteral("Untitled 2 *"));
    QVERIFY2(mw.windowTitle().startsWith(QStringLiteral("Untitled 2 *")), qPrintable(mw.windowTitle()));
    QCOMPARE(editor->document()->displayName(), QStringLiteral("Untitled 2"));

    undo(editor);
    QCOMPARE(tabTextOf(tabs, editor), QStringLiteral("Untitled 2"));
    QVERIFY2(mw.windowTitle().startsWith(QStringLiteral("Untitled 2 -")), qPrintable(mw.windowTitle()));
}

// Bug 1: two edited new documents both read "Untitled *", the close prompt
// asked about "Untitled" and the Window menu listed "Untitled 1 | Untitled |
// Untitled 3".
void TestC1TabsUi::editedUntitledTabsKeepDistinctNamesEverywhere()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *second = mw.currentEditor();
    typeText(second, QStringLiteral("a"));
    mw.newFile();
    Editor *third = mw.currentEditor();
    typeText(third, QStringLiteral("b"));
    undo(third);  // back to its save point: no "*", but still "Untitled 3"

    TabWidget *tabs = mw.tabWidget();
    QCOMPARE(tabTextOf(tabs, second), QStringLiteral("Untitled 2 *"));
    QCOMPARE(tabTextOf(tabs, third), QStringLiteral("Untitled 3"));
    QCOMPARE(windowMenuTitles(mw),
             (QStringList{"Untitled 1", "Untitled 2 *", "Untitled 3"}));

    PromptAnswerer cancel(QMessageBox::Cancel);
    QVERIFY(!mw.closeFile(tabs->indexOf(second)));
    QCOMPARE(cancel.answered(), 1);
    QVERIFY2(cancel.texts().first().contains(QStringLiteral("'Untitled 2'")),
             qPrintable(cancel.texts().first()));
}

// Bug 1: the name is the document's, so it stays when the tab moves to the
// other view and is edited and undone there.
void TestC1TabsUi::untitledNameSurvivesMoveToOtherView()
{
    MainWindow mw;
    QVERIFY(showActive(mw));
    mw.newFile();
    Editor *editor = mw.currentEditor();
    QVERIFY(moveCurrentToOtherView(mw));
    TabWidget *pane2 = secondPane(mw);
    QVERIFY(pane2);
    QCOMPARE(tabTextOf(pane2, editor), QStringLiteral("Untitled 2"));
    typeText(editor, QStringLiteral("x"));
    QCOMPARE(tabTextOf(pane2, editor), QStringLiteral("Untitled 2 *"));
    undo(editor);
    QCOMPARE(tabTextOf(pane2, editor), QStringLiteral("Untitled 2"));
}

// Bug 1: restored untitled drafts came back as fresh "Untitled N" tabs, which
// then lost their numbers like any other. A draft keeps the number it was
// cached with unless that name is taken; the names stay unique.
void TestC1TabsUi::restoredUntitledDraftsKeepUniqueNumbers()
{
    QVERIFY(writeUntitledDraft("a.json", "first draft", "Untitled 7"));
    QVERIFY(writeUntitledDraft("b.json", "second draft", "Untitled 7"));
    MainWindow mw;
    Session::instance().restoreDrafts(&mw);
    Editor *first = editorWithText(mw, "first draft");
    Editor *second = editorWithText(mw, "second draft");
    QVERIFY(first && second);
    const QString firstName = first->document()->displayName();
    const QString secondName = second->document()->displayName();
    QCOMPARE(firstName, QStringLiteral("Untitled 7"));
    QVERIFY2(secondName.startsWith(QStringLiteral("Untitled ")) && secondName != firstName,
             qPrintable(secondName));
    QCOMPARE(tabTextOf(mw.tabWidget(), first), QStringLiteral("Untitled 7 *"));

    // The draft is cached again under its own name, not the tab's "*" text.
    QVERIFY(Session::instance().saveUnsavedDocuments(&mw));
    QSet<QString> titles;
    QDir dir(cacheDir());
    for (const QString &name : dir.entryList({"*.json"}, QDir::Files))
        titles.insert(QJsonDocument::fromJson(regression::readBytes(dir.filePath(name)))
                          .object()["title"].toString());
    QVERIFY2(titles.contains(QStringLiteral("Untitled 7")), qPrintable(QStringList(titles.values()).join(", ")));
}

PRIMEEDIT_REGRESSION_MAIN(TestC1TabsUi)
#include "test_c1_tabs_ui.moc"
