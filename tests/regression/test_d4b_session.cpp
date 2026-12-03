// D4b characterization: the exact bytes of session.json, of a named session
// and of every cached draft entry, and what a restore rebuilds from them, as
// master produced them before the D4 refactor moved the draft code of
// session.cpp into its own file. The scratch folder's path is the only part
// replaced ("$ROOT"), with each draft file's random UUID ("$UUID").
#include "test_d4b.h"

#include "core/document.h"
#include "core/session.h"
#include "editor_driver.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QDir>
#include <QHashSeed>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>

namespace {

QString dataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

QString draftDir()
{
    return dataDir() + "/sessions/unsaved";
}

void resetProfile()
{
    QFile::remove(dataDir() + "/session.json");
    QDir(dataDir() + "/sessions").removeRecursively();
}

QString normalised(const QByteArray &bytes, const QString &root)
{
    return QString::fromUtf8(bytes).replace(root, QStringLiteral("$ROOT"));
}

QString linesOf(const QSet<int> &set)
{
    QList<int> sorted = set.values();
    std::sort(sorted.begin(), sorted.end());
    QStringList parts;
    for (int line : sorted)
        parts << QString::number(line);
    return parts.join(QLatin1Char(','));
}

// Draft files in name order (the order restore reads them), UUID masked.
QString draftsDump(const QString &root)
{
    QString out;
    const QDir dir(draftDir());
    static const QRegularExpression uuid(QStringLiteral("-[0-9a-f]{32}\\.json$"));
    for (const QString &name : dir.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        out += "-- " + QString(name).replace(uuid, QStringLiteral("-$UUID.json")) + "\n";
        out += normalised(regression::readBytes(dir.filePath(name)), root);
    }
    return out;
}

QString windowDump(MainWindow &window, const QString &root)
{
    QString out = QStringLiteral("activeTab %1\n").arg(window.currentTabIndex());
    for (Editor *editor : window.allEditors()) {
        Document *doc = editor->document();
        QList<int> folds = editor->foldedRegions();
        std::sort(folds.begin(), folds.end());
        QStringList foldText;
        for (int line : folds)
            foldText << QString::number(line);
        out += QStringLiteral("editor %1 | %2 | modified=%3 | bookmarks=%4 | folds=%5 | text=%6\n")
                   .arg(doc->displayName(), QString(doc->filePath()).replace(root, QStringLiteral("$ROOT")))
                   .arg(doc->isModified())
                   .arg(linesOf(editor->bookmarks()), foldText.join(QLatin1Char(',')),
                        QString(editor->rawText()).replace(QLatin1Char('\n'), QLatin1String("\\n")));
    }
    return out;
}

const QString kCpp = QStringLiteral("int foo() {\n  foo();\n}\nint bar() {\n  bar();\n}\n");

} // namespace

class TestD4bSession : public QObject
{
    Q_OBJECT

private slots:
    // Bookmarks are a QSet, written in its iteration order: a fixed hash seed
    // makes that order, and so the bytes of session.json, the same every run.
    void initTestCase() { QHashSeed::setDeterministicGlobalSeed(); }
    void init() { resetProfile(); }
    void cleanupTestCase() { resetProfile(); }

    void sessionAndDraftsMatchSnapshot()
    {
        regression::TempDir dir;
        const QString root = dir.path();
        QVERIFY(regression::writeBytes(dir.filePath("a.cpp"), kCpp.toUtf8()));
        QVERIFY(regression::writeBytes(dir.filePath("b.txt"), "one\ntwo\nthree\n"));
        QString dump;
        {
            MainWindow window;
            window.setGeometry(100, 120, 900, 700);
            window.show();
            Editor *a = window.openFile(dir.filePath("a.cpp"));
            Editor *b = window.openFile(dir.filePath("b.txt"));
            QVERIFY(a && b);
            a->setBookmarks({2, 5});
            a->foldAt(3);
            b->setBookmarks({1});
            moveTo(b, int(b->rawText().size()));
            typeText(b, QStringLiteral("four"));
            window.newFile();
            Editor *scratch = window.allEditors().constLast();
            typeText(scratch, QStringLiteral("scratch "));
            scratch->insertText(QStringLiteral("ال   end"));
            window.setFolderRoot(root, true);
            window.setCurrentTabIndex(1);

            Session::instance().save(&window);
            QVERIFY(Session::instance().saveUnsavedDocuments(&window));
            Session::instance().saveSession(QStringLiteral("d4b"), &window);
            dump += "== session.json\n" + normalised(regression::readBytes(dataDir() + "/session.json"), root);
            dump += "== sessions/d4b.json\n"
                    + normalised(regression::readBytes(dataDir() + "/sessions/d4b.json"), root);
            dump += "== drafts\n" + draftsDump(root);
        }
        MainWindow restored;
        restored.show();
        Session::instance().restore(&restored);
        dump += "== restored\n" + windowDump(restored, root);
        Session::instance().saveSession(QStringLiteral("again"), &restored);
        dump += "== sessions/again.json\n"
                + normalised(regression::readBytes(dataDir() + "/sessions/again.json"), root);
        D4B_COMPARE_SNAPSHOT(dump, QStringLiteral("session.txt"));
    }
};

PRIMEEDIT_REGRESSION_MAIN(TestD4bSession)
#include "test_d4b_session.moc"
