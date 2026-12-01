// D2 suite, second half: files and git markers.
#include "test_d2_session_files.h"

using namespace d2;

// Item 4: File > Reload and the external-change reload re-detected the
// encoding, dropping the user's Reopen with Encoding choice. Notepad++ keeps
// the buffer's encoding across Reload from Disk.
void TestD2SessionFiles::reloadKeepsReopenWithEncodingChoice()
{
    regression::TempDir dir;
    const QString path = dir.filePath("latin.txt");
    QVERIFY(regression::writeBytes(path, "caf\xc3\xa9\n"));
    MainWindow window;
    window.show();
    Editor *editor = window.openFile(path);
    QVERIFY(editor);
    Document *doc = editor->document();
    QCOMPARE(doc->encoding(), QStringLiteral("UTF-8"));
    QVERIFY(doc->reloadWithEncoding(QStringLiteral("ISO-8859-1")));
    QCOMPARE(doc->encoding(), QStringLiteral("ISO-8859-1"));

    window.reloadFromDisk();  // File > Reload
    QCOMPARE(doc->encoding(), QStringLiteral("ISO-8859-1"));
    QCOMPARE(editor->toPlainText(), QString::fromUtf8("caf\xc3\x83\xc2\xa9\n"));

    // The external-change reload (reloadEditor) is the same Document::load.
    QVERIFY(regression::writeBytes(path, "na\xc3\xafve\n"));
    QVERIFY(doc->load(path));
    QCOMPARE(doc->encoding(), QStringLiteral("ISO-8859-1"));
}

// A conversion (Encoding > Convert to ...) is not a claim about how the bytes
// on disk decode, so a reload after it detects again, as before.
void TestD2SessionFiles::reloadAfterConversionDetectsAgain()
{
    regression::TempDir dir;
    const QString path = dir.filePath("utf8.txt");
    QVERIFY(regression::writeBytes(path, "caf\xc3\xa9\n"));
    Document doc;
    QVERIFY(doc.load(path));
    QVERIFY(doc.reloadWithEncoding(QStringLiteral("ISO-8859-1")));
    doc.setEncoding(QStringLiteral("UTF-16LE"));
    QVERIFY(doc.load(path));
    QCOMPARE(doc.encoding(), QStringLiteral("UTF-8"));
}
