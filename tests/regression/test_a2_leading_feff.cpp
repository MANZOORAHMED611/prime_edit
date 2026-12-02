// A2: a U+FEFF at the start of the text is content, not a BOM. The buffer
// holds UTF-8, and QString::fromUtf8 silently drops a leading EF BB BF, so
// every buffer-to-QString conversion that used it deleted the character: an
// unedited UTF-16/32 save lost it, as did drafts (Editor::rawText), Replace
// All, encoding conversion, recovery files and LSP sync. File-level BOMs must
// still behave: a UTF-8-BOM file keeps exactly one BOM, and a UTF-16 BOM
// never becomes a character of the text.
#include "support.h"

#include "core/codectransforms.h"
#include "core/document.h"
#include "core/encoding.h"
#include "core/lspchangetracker.h"
#include "core/session.h"
#include "core/textbuffer.h"
#include "core/textcodec.h"
#include "ui/editor.h"
#include "ui/mainwindow.h"

#include <QClipboard>
#include <QRandomGenerator>

namespace {

const QChar kFeff(0xFEFF);

QByteArray bytes(const char *data, int size) { return QByteArray(data, size); }

// Loads path, forcing encoding when detection picked another name (a BOM-less
// file whose text starts with U+FEFF reads as BOM + text unless forced).
bool loadAs(Document &doc, const QString &path, const QString &encoding)
{
    if (!doc.load(path))
        return false;
    return doc.encoding() == encoding || doc.reloadWithEncoding(encoding);
}

// Load, save to a second path without editing, return the saved bytes.
QByteArray resaved(const regression::TempDir &dir, const QByteArray &input, const QString &encoding,
                   QString *text = nullptr)
{
    const QString in = dir.filePath(QStringLiteral("in.txt"));
    const QString out = dir.filePath(QStringLiteral("out.txt"));
    QFile::remove(out);
    if (!regression::writeBytes(in, input))
        return QByteArray();
    Document doc;
    if (!loadAs(doc, in, encoding) || doc.saveAs(out) != SaveResult::Ok)
        return QByteArray();
    if (text)
        *text = doc.text();
    return regression::readBytes(out);
}

struct FuzzTally {
    int cases = 0;
    int byteMismatches = 0;
    int textMismatches = 0;
    QStringList firstFailures;
};

QString randomText(QRandomGenerator &rng)
{
    static const QString alphabet = QString(kFeff) + QStringLiteral("Az \né") + QChar(0x4E2D);
    const QString astral = QString::fromUcs4(U"\U0001F600");
    QString text;
    if (rng.bounded(2))
        text += kFeff;
    const int length = int(rng.bounded(10));
    for (int i = 0; i < length; ++i) {
        const int pick = int(rng.bounded(alphabet.size() + 1));
        text += pick == alphabet.size() ? astral : QString(alphabet.at(pick));
    }
    return text;
}

} // namespace

class TestA2LeadingFeff : public QObject
{
    Q_OBJECT

private slots:
    void utf16And32KeepLeadingFeffOnSave_data();
    void utf16And32KeepLeadingFeffOnSave();
    void utf8BomFileWithLeadingFeffRoundTrips();
    void plainUtf8FilesUnchanged();
    void documentTextKeepsLeadingFeff();
    void editorTextPathsKeepLeadingFeff();
    void recoveryFileKeepsLeadingFeff();
    void draftKeepsLeadingFeff();
    void copyKeepsLeadingFeff_data();
    void copyKeepsLeadingFeff();
    void cutPasteKeepsLeadingFeff();
    void lspInsertKeepsLeadingFeff();
    void decodedTransformKeepsLeadingFeff();
    void legacyDecodeStripsOnlyTheFileBom();
    void loadSaveDifferentialFuzz();
};

void TestA2LeadingFeff::utf16And32KeepLeadingFeffOnSave_data()
{
    QTest::addColumn<QByteArray>("file");
    QTest::addColumn<QString>("encoding");
    QTest::addColumn<int>("leading");  // U+FEFF characters the text starts with
    // File BOM + U+FEFF + "A\n".
    QTest::newRow("utf16le-bom") << bytes("\xFF\xFE\xFF\xFE" "A\0\n\0", 8) << "UTF-16LE-BOM" << 1;
    QTest::newRow("utf16be-bom") << bytes("\xFE\xFF\xFE\xFF" "\0A\0\n", 8) << "UTF-16BE-BOM" << 1;
    QTest::newRow("utf32le-bom") << bytes("\xFF\xFE\0\0\xFF\xFE\0\0" "A\0\0\0\n\0\0\0", 16) << "UTF-32LE-BOM" << 1;
    QTest::newRow("utf32be-bom") << bytes("\0\0\xFE\xFF\0\0\xFE\xFF" "\0\0\0A\0\0\0\n", 16) << "UTF-32BE-BOM" << 1;
    // Two leading U+FEFF: fromUtf8 on the rest after one peeled BOM drops the second.
    QTest::newRow("utf16le-bom-two") << bytes("\xFF\xFE\xFF\xFE\xFF\xFE" "A\0\n\0", 10) << "UTF-16LE-BOM" << 2;
    // No file BOM: the text itself starts with U+FEFF (opened with that encoding).
    QTest::newRow("utf16le") << bytes("\xFF\xFE" "A\0\n\0", 6) << "UTF-16LE" << 1;
    QTest::newRow("utf16be") << bytes("\xFE\xFF" "\0A\0\n", 6) << "UTF-16BE" << 1;
    QTest::newRow("utf32le") << bytes("\xFF\xFE\0\0" "A\0\0\0\n\0\0\0", 12) << "UTF-32LE" << 1;
    QTest::newRow("utf32be") << bytes("\0\0\xFE\xFF" "\0\0\0A\0\0\0\n", 12) << "UTF-32BE" << 1;
}

void TestA2LeadingFeff::utf16And32KeepLeadingFeffOnSave()
{
    QFETCH(QByteArray, file);
    QFETCH(QString, encoding);
    QFETCH(int, leading);
    regression::TempDir dir;
    QString text;
    QCOMPARE(resaved(dir, file, encoding, &text), file);
    QCOMPARE(text, QString(leading, kFeff) + QStringLiteral("A\n"));
}

void TestA2LeadingFeff::utf8BomFileWithLeadingFeffRoundTrips()
{
    regression::TempDir dir;
    const QByteArray file("\xEF\xBB\xBF\xEF\xBB\xBF" "A", 7);
    QString text;
    QCOMPARE(resaved(dir, file, QStringLiteral("UTF-8-BOM"), &text), file);
    QCOMPARE(text, QString(kFeff) + QStringLiteral("A"));
}

void TestA2LeadingFeff::plainUtf8FilesUnchanged()
{
    regression::TempDir dir;
    QString text;
    QCOMPARE(resaved(dir, "A\nb\n", QStringLiteral("UTF-8"), &text), QByteArray("A\nb\n"));
    QCOMPARE(text, QStringLiteral("A\nb\n"));
    const QByteArray bom("\xEF\xBB\xBF" "A\n", 5);
    QCOMPARE(resaved(dir, bom, QStringLiteral("UTF-8-BOM"), &text), bom);
    QCOMPARE(text, QStringLiteral("A\n"));  // the file BOM is not text
    const QByteArray utf16Bom("\xFF\xFE" "A\0", 4);
    QCOMPARE(resaved(dir, utf16Bom, QStringLiteral("UTF-16LE-BOM"), &text), utf16Bom);
    QCOMPARE(text, QStringLiteral("A"));
}

void TestA2LeadingFeff::documentTextKeepsLeadingFeff()
{
    Document doc;
    doc.setText(QString(kFeff) + QStringLiteral("x"));
    QCOMPARE(doc.text(), QString(kFeff) + QStringLiteral("x"));
}

// rawText feeds drafts (Session::draftEntry), document Replace All and
// encoding conversion; textInRange feeds the transforms.
void TestA2LeadingFeff::editorTextPathsKeepLeadingFeff()
{
    Document doc;
    doc.setText(QString(kFeff) + QStringLiteral("A\nb"));
    Editor editor(&doc);
    const QString expected = QString(kFeff) + QStringLiteral("A\nb");
    QCOMPARE(editor.rawText(), expected);
    QCOMPARE(editor.toPlainText(), expected);
    QCOMPARE(editor.textLength(), expected.size());
    QCOMPARE(editor.textInRange(0, 2), QString(kFeff) + QStringLiteral("A"));
    QCOMPARE(editor.lineText(1), QString(kFeff) + QStringLiteral("A"));
    editor.select(0, editor.textLength());
    QCOMPARE(editor.selectedText(), expected);
    QCOMPARE(TextCodec::encode(editor.rawText(), QStringLiteral("UTF-16LE")).bytes,
             bytes("\xFF\xFE" "A\0\n\0b\0", 8));
}

// Scintilla's Qt layer (ScintillaQt.cpp StringFromSelectedText, used by copy,
// cut and drag) decoded the selection with fromUtf8 (patch 0005).
void TestA2LeadingFeff::copyKeepsLeadingFeff_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("start");
    QTest::addColumn<QByteArray>("clipboardUtf8");
    QTest::newRow("file start") << QString(kFeff) + QStringLiteral("AB") << 0 << QByteArray("\xEF\xBB\xBF" "A");
    QTest::newRow("mid file") << QStringLiteral("x\n") + kFeff + QStringLiteral("AB") << 2
                              << QByteArray("\xEF\xBB\xBF" "A");
}

void TestA2LeadingFeff::copyKeepsLeadingFeff()
{
    QFETCH(QString, text);
    QFETCH(int, start);
    QFETCH(QByteArray, clipboardUtf8);
    Document doc;
    doc.setText(text);
    Editor editor(&doc);
    QApplication::clipboard()->clear();
    editor.select(start, start + 2);
    editor.copy();
    QCOMPARE(QApplication::clipboard()->text().toUtf8().toHex(), clipboardUtf8.toHex());
}

void TestA2LeadingFeff::cutPasteKeepsLeadingFeff()
{
    Document doc;
    doc.setText(QString(kFeff) + QStringLiteral("AB"));
    Editor editor(&doc);
    editor.select(0, 2);
    editor.cut();
    QCOMPARE(editor.rawText(), QStringLiteral("B"));
    editor.setCursorPosition(0);
    editor.paste();
    QCOMPARE(editor.rawText().toUtf8().toHex(), QByteArray("\xEF\xBB\xBF" "AB").toHex());
}

void TestA2LeadingFeff::recoveryFileKeepsLeadingFeff()
{
    regression::TempDir dir;
    const QString path = dir.filePath(QStringLiteral("r.txt"));
    QVERIFY(regression::writeBytes(path, "old"));
    Document doc;
    QVERIFY(doc.load(path));
    doc.setText(QString(kFeff) + QStringLiteral("new"));
    doc.saveRecovery();
    Document restored;
    QVERIFY(restored.load(path));
    QVERIFY(restored.loadRecovery());
    restored.clearRecovery();
    QCOMPARE(restored.text(), QString(kFeff) + QStringLiteral("new"));
}

// Drafts (sessions/unsaved) are the store for unsaved text: a draft written
// from an editor and restored into a new window should keep its leading
// U+FEFF. Known bug, recorded by the recovery-file retirement (spec
// 2026-12-01-retire-recovery-files.md): the draft file holds the character
// (raw EF BB BF at the start of "text"), but Qt 6.2's QJsonDocument::fromJson
// drops it there; an escaped \ufeff or a U+FEFF later in the string survives.
// Fixing it changes the draft write path, which needs its own spec. When the
// fix lands this check passes unexpectedly (XPASS fails the suite): remove
// the QEXPECT_FAIL then.
void TestA2LeadingFeff::draftKeepsLeadingFeff()
{
    const QString text = QString(kFeff) + QStringLiteral("draft");
    Session::instance().clearUnsavedCache();
    {
        MainWindow window;
        Editor *editor = window.currentEditor();
        QVERIFY(editor);
        editor->setPlainText(text);  // an untitled tab with text is cached
        QVERIFY(Session::instance().saveUnsavedDocuments(&window));
    }
    MainWindow window;
    Session::instance().restoreDrafts(&window);
    Session::instance().clearUnsavedCache();
    QStringList texts;
    for (Editor *editor : window.allEditors())
        texts << QString::fromLatin1(editor->rawText().toUtf8().toHex());
    QEXPECT_FAIL("", "drafts drop a leading U+FEFF on restore (Qt 6.2 JSON parse)", Abort);
    QVERIFY2(texts.contains(QString::fromLatin1(text.toUtf8().toHex())), qPrintable(texts.join(' ')));
}

void TestA2LeadingFeff::lspInsertKeepsLeadingFeff()
{
    Document doc;
    TextBuffer *buffer = doc.buffer();
    LspChangeTracker tracker(buffer);
    buffer->insertUtf8(0, QByteArray("\xEF\xBB\xBF" "x", 4));
    const QVector<LspContentChange> changes = tracker.takePending();
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.first().text, QString(kFeff) + QStringLiteral("x"));
}

void TestA2LeadingFeff::decodedTransformKeepsLeadingFeff()
{
    // EF BB BF 41 in Base64, URL and hex form.
    const QString expected = QString(kFeff) + QStringLiteral("A");
    QCOMPARE(CodecTransforms::base64Decode(QStringLiteral("77u/QQ==")).value_or(QString()), expected);
    QCOMPARE(CodecTransforms::urlDecode(QStringLiteral("%EF%BB%BFA")).value_or(QString()), expected);
    QCOMPARE(CodecTransforms::hexToAscii(QStringLiteral("EFBBBF41")).value_or(QString()), expected);
}

// The legacy Encoding::decode strips the file BOM itself; the U+FEFF after it
// is text and must not be stripped a second time.
void TestA2LeadingFeff::legacyDecodeStripsOnlyTheFileBom()
{
    const QByteArray twoBoms("\xEF\xBB\xBF\xEF\xBB\xBF" "A", 7);
    QCOMPARE(Encoding::decode(twoBoms, QStringLiteral("UTF-8-BOM")), QString(kFeff) + QStringLiteral("A"));
    QCOMPARE(Encoding::decode(QByteArray("\xEF\xBB\xBF" "A", 4), QStringLiteral("UTF-8")), QStringLiteral("A"));
}

// Port of the QA load/save differential fuzzer: random text (often starting
// with U+FEFF) in every Unicode encoding, with and without a BOM, must load to
// the same text and save to the same bytes without any edit.
void TestA2LeadingFeff::loadSaveDifferentialFuzz()
{
    const QStringList encodings = {"UTF-8", "UTF-8-BOM", "UTF-16LE", "UTF-16LE-BOM", "UTF-16BE",
                                   "UTF-16BE-BOM", "UTF-32LE", "UTF-32LE-BOM", "UTF-32BE", "UTF-32BE-BOM"};
    QRandomGenerator rng(0xA2FEFF);
    regression::TempDir dir;
    FuzzTally tally;
    for (int i = 0; i < 300; ++i) {
        const QString text = randomText(rng);
        const QString encoding = encodings.at(int(rng.bounded(encodings.size())));
        const QByteArray file = TextCodec::encode(text, encoding).bytes;
        QString loaded;
        const QByteArray saved = resaved(dir, file, encoding, &loaded);
        ++tally.cases;
        tally.byteMismatches += saved != file;
        tally.textMismatches += loaded != text;
        if ((saved != file || loaded != text) && tally.firstFailures.size() < 5)
            tally.firstFailures << encoding + ": " + file.toHex(' ') + " -> " + saved.toHex(' ');
    }
    qInfo("fuzz: %d cases, %d byte mismatches, %d text mismatches", tally.cases, tally.byteMismatches,
          tally.textMismatches);
    QVERIFY2(tally.byteMismatches == 0 && tally.textMismatches == 0,
             qPrintable(tally.firstFailures.join(QStringLiteral("; "))));
}

PRIMEEDIT_REGRESSION_MAIN(TestA2LeadingFeff)
#include "test_a2_leading_feff.moc"
