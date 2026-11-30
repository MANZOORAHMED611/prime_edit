// S1 buffer suite (spec 2026-11-28-scintilla-migration.md, sections 3.2-3.4 and
// 5.5): the TextBuffer built without a view, the zero-copy save, the byte-level
// UTF-8 and line-ending passes against the QString code they replace, the B2
// save ordering, and modified tracking (I2) on the Scintilla save point.
#include "support.h"
#include "s1_support.h"

#include "core/document.h"
#include "core/textbuffer.h"
#include "core/textcodec.h"
#include "core/utf8scan.h"
#include "utils/settings.h"

#include <ScintillaEdit.h>

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QSignalSpy>

#include <algorithm>

namespace {

constexpr qint64 kChunk = 16 * 1024 * 1024;

QByteArray bufferBytes(TextBuffer *buffer)
{
    return QByteArray(buffer->bufferPointer(), buffer->length());
}

QString loadedDocText(Document &doc, const QString &path, const QByteArray &bytes)
{
    if (!regression::writeBytes(path, bytes) || !doc.load(path))
        return QStringLiteral("<load failed>");
    return doc.text();
}

} // namespace

class TestS1Buffer : public QObject
{
    Q_OBJECT

private slots:
    void bufferBuiltWithoutViewAttachesToView();
    void bufferEditsUndoAndReadOnly();
    void bufferUtf16Positions();
    void saveFastPathWritesBufferBytesWithoutCopy();
    void bomSaveCopiesTextOnce();
    void strictValidationMatchesLosslessDecode();
    void byteEolPassesMatchQStringPath();
    void byteEolPassesMatchDocumentLoad();
    void saveConversionsMatchTodaysEncode();
    void slotEditingDuringSaveSignalsCannotDangle();
    void modifiedTracksSavePointAcrossUndo();
    void programmaticSetTextOnReadOnlySucceeds();
    void setTextThenUndoReadsClean();
    void replaceContentKeepsCleanDocumentClean();
    void eolLineFeedCountMatchesStdCount();
};

// Case 1 (3.2 [UNVERIFIED]): a document built and loaded with no view, over a
// 16 MiB chunk edge, then attached to a ScintillaEdit; the view keeps it alive.
void TestS1Buffer::bufferBuiltWithoutViewAttachesToView()
{
    QByteArray bytes(kChunk + 5, 'a');
    bytes[kChunk - 1] = '\n';
    bytes[kChunk] = 'Z';
    std::unique_ptr<TextBuffer> buffer = TextBuffer::fromUtf8(bytes, BufferOptions::Styled);
    QVERIFY(buffer);
    QCOMPARE(buffer->length(), bytes.size());
    QVERIFY(bufferBytes(buffer.get()) == bytes);
    QVERIFY(buffer->isSavePoint() && !buffer->canUndo());
    QCOMPARE(buffer->lineFromPosition(kChunk), 1);
    QCOMPARE(buffer->lineStart(1), kChunk);
    QVERIFY(TextBuffer::fromUtf8("x", BufferOptions::StylesNone));

    std::unique_ptr<TextBuffer> small = TextBuffer::fromUtf8("alpha\nbeta\n", BufferOptions::Styled);
    QVERIFY(small);
    ScintillaEdit view;
    view.send(SCI_SETDOCPOINTER, 0, reinterpret_cast<sptr_t>(small->docPointer()));
    QCOMPARE(view.send(SCI_GETLENGTH), sptr_t(11));
    small.reset();
    QCOMPARE(view.send(SCI_GETLENGTH), sptr_t(11));
    QCOMPARE(view.send(SCI_GETLINECOUNT), sptr_t(3));
}

// Case 1: edits, save point notifications, change notifications, read-only.
void TestS1Buffer::bufferEditsUndoAndReadOnly()
{
    std::unique_ptr<TextBuffer> buffer = TextBuffer::fromUtf8("alpha\nbeta\n", BufferOptions::Styled);
    QVERIFY(buffer);
    QSignalSpy savePoint(buffer.get(), &TextBuffer::savePointChanged);
    QSignalSpy changes(buffer.get(), &TextBuffer::changed);
    const quint64 countBefore = buffer->changeCount();

    buffer->insertUtf8(5, "X");
    QCOMPARE(bufferBytes(buffer.get()), QByteArray("alphaX\nbeta\n"));
    QVERIFY(!buffer->isSavePoint());
    QCOMPARE(savePoint.count(), 1);
    QCOMPARE(savePoint.last().at(0).toBool(), false);
    QCOMPARE(changes.count(), 1);
    const BufferChange inserted = changes.last().at(0).value<BufferChange>();
    QCOMPARE(inserted.kind, BufferChange::Inserted);
    QCOMPARE(inserted.position, 5);
    QCOMPARE(inserted.text, QByteArray("X"));
    QVERIFY(buffer->changeCount() > countBefore);

    buffer->deleteRange(0, 6);
    QCOMPARE(changes.count(), 3);
    QCOMPARE(changes.at(1).at(0).value<BufferChange>().kind, BufferChange::BeforeDelete);
    QCOMPARE(changes.at(2).at(0).value<BufferChange>().kind, BufferChange::Deleted);
    QVERIFY(buffer->undo());
    QVERIFY(buffer->undo());
    QVERIFY(buffer->isSavePoint());
    QCOMPARE(savePoint.last().at(0).toBool(), true);
    QVERIFY(buffer->canRedo());
    QVERIFY(buffer->redo());
    QVERIFY(!buffer->isSavePoint());

    buffer->replaceAll("one\ntwo\n");
    QCOMPARE(bufferBytes(buffer.get()), QByteArray("one\ntwo\n"));
    QVERIFY(buffer->undo());
    QCOMPARE(bufferBytes(buffer.get()), QByteArray("alphaX\nbeta\n"));

    buffer->setReadOnly(true);
    QVERIFY(buffer->isReadOnly());
    buffer->insertUtf8(0, "blocked");
    QCOMPARE(bufferBytes(buffer.get()), QByteArray("alphaX\nbeta\n"));
    buffer->setReadOnly(false);
    buffer->setSavePoint();
    QVERIFY(buffer->isSavePoint());
}

// Case 1 / 4.1: UTF-16 conversions through the line-character index.
void TestS1Buffer::bufferUtf16Positions()
{
    // a(1) e-acute(2) U+1F600(4) b(1) LF z: 'b' is byte 7, UTF-16 unit 4.
    const QByteArray bytes = QString::fromUtf8("a\xC3\xA9\xF0\x9F\x98\x80" "b\nz").toUtf8();
    std::unique_ptr<TextBuffer> buffer = TextBuffer::fromUtf8(bytes, BufferOptions::Styled);
    QVERIFY(buffer);
    QCOMPARE(buffer->utf16Length(), 7);
    QCOMPARE(buffer->countUtf16(0, 7), 4);
    QCOMPARE(buffer->utf16FromPosition(7), 4);
    QCOMPARE(buffer->positionFromUtf16(4), 7);
    QCOMPARE(buffer->utf16FromPosition(9), 6);
    QCOMPARE(buffer->positionFromUtf16(6), 9);
    QCOMPARE(buffer->positionFromUtf16(7), bytes.size());
    buffer->insertUtf8(0, QString::fromUtf8("\xD8\xB9").toUtf8());
    QCOMPARE(buffer->utf16Length(), 8);
    QCOMPARE(buffer->utf16FromPosition(11), 7);
}

// Case 2: UTF-8/LF saves the buffer's own bytes, and the save's peak RSS grows
// by less than 1 MiB on 40 MiB (spike 6b): no copy of the text is made.
void TestS1Buffer::saveFastPathWritesBufferBytesWithoutCopy()
{
    regression::TempDir dir;
    Document doc;
    doc.setText(QString::fromUtf8("first \xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A line\n\xF0\x9F\x98\x80 second\n"));
    const QString small = dir.filePath("small.txt");
    QCOMPARE(doc.saveAs(small), SaveResult::Ok);
    QVERIFY(doc.buffer());
    QCOMPARE(regression::readBytes(small), bufferBytes(doc.buffer()));

    fillFortyMiB(doc);
    QCOMPARE(doc.saveAs(dir.filePath("warm.txt")), SaveResult::Ok);
    const qint64 peakDelta = savePeakKiB(doc, dir.filePath("big.txt"));
    qInfo("40 MiB save: peak RSS delta %lld KiB", peakDelta);
    QVERIFY2(peakDelta >= 0 && peakDelta < 1024, qPrintable(QString("peak delta %1 KiB").arg(peakDelta)));
    QCOMPARE(QFileInfo(dir.filePath("big.txt")).size(), doc.buffer()->length());
}

// Case 2, spec 3.4 step 2: a UTF-8-BOM save copies the text once, with LF
// (BOM + view) and with CRLF (the BOM written into the converted bytes). The
// limit is 1.5x: one copy plus ASan shadow memory fits, two copies (2x) do not.
void TestS1Buffer::bomSaveCopiesTextOnce()
{
    regression::TempDir dir;
    Document doc;
    fillFortyMiB(doc);
    doc.setEncoding(QStringLiteral("UTF-8-BOM"));
    const qint64 n = doc.buffer()->length();
    const qint64 lfs = std::count(doc.buffer()->bufferPointer(), doc.buffer()->bufferPointer() + n, '\n');
    const qint64 limitKiB = n * 3 / 2 / 1024;
    const QString path = dir.filePath("bom.txt");
    for (Document::LineEnding ending : {Document::Unix, Document::Windows}) {
        doc.setLineEnding(ending);
        QCOMPARE(doc.saveAs(path), SaveResult::Ok);
        const qint64 peakDelta = savePeakKiB(doc, path);
        qInfo("40 MiB UTF-8-BOM save, ending %d: peak RSS delta %lld KiB (limit %lld)", int(ending), peakDelta, limitKiB);
        QVERIFY2(peakDelta >= 0 && peakDelta < limitKiB, qPrintable(QString("peak delta %1 KiB").arg(peakDelta)));
        QCOMPARE(QFileInfo(path).size(), 3 + n + (ending == Document::Windows ? lfs : 0));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.read(4), QByteArray("\xEF\xBB\xBF" "0"));
    }
}

// Case 3: strict validation equals the lossless verdict of TextCodec's UTF-8
// decode, on its own and at a 16 MiB chunk edge.
void TestS1Buffer::strictValidationMatchesLosslessDecode()
{
    const QList<QPair<QByteArray, bool>> corpus = {
        {"plain ascii", true},
        {"\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A", true},
        {"\xF0\x9F\x98\x80", true},
        {"\xEF\xBF\xBE\xEF\xBF\xBF", true},  // U+FFFE U+FFFF
        {"\xF4\x8F\xBF\xBF", true},          // U+10FFFF
        {"\xC0\xAF", false},                 // overlong '/'
        {"\xE0\x80\xAF", false},
        {"\xF0\x80\x80\xAF", false},
        {"\xED\xA0\x80", false},             // surrogate U+D800
        {"\xED\xBF\xBF", false},
        {"\xF4\x90\x80\x80", false},         // above U+10FFFF
        {"\xF5\x80\x80\x80", false},
        {"\xE2\x82", false},                 // truncated
        {"\xF0\x9F\x98", false},
        {"\x80", false},                     // stray continuation
        {"\xFF", false},
    };
    for (const auto &[sample, expected] : corpus) {
        for (qint64 prefix : {qint64(0), kChunk - 1}) {
            const QByteArray bytes = QByteArray(prefix, 'p') + sample + "tail";
            const Utf8Scan::Validation v = Utf8Scan::validate(bytes.constData(), bytes.size());
            const DecodeResult decoded = TextCodec::decode(bytes, QStringLiteral("UTF-8"));
            const QString label = QString::fromLatin1(sample.toHex()) + " @" + QString::number(prefix);
            QVERIFY2(v.valid == expected, qPrintable(label));
            QVERIFY2(v.valid == decoded.lossless, qPrintable(label));
            if (v.valid)
                QVERIFY2(v.utf16Length == decoded.text.size(), qPrintable(label));
        }
    }
}

// Case 4: line-ending counts, the resulting ending and the LF normalisation
// equal the QString reference on every shape, and the NUL check is byte-exact.
void TestS1Buffer::byteEolPassesMatchQStringPath()
{
    const QList<QByteArray> inputs = {
        "a\nb\n", "a\r\nb\r\n", "a\rb\r", "a\r\nb\nc\rd", "a\nb\r", "\r\n\r\r\n\n",
        "", "no break at all", "\xD8\xB9\r\n\xF0\x9F\x98\x80\r",
    };
    for (const QByteArray &input : inputs) {
        const QString text = QString::fromUtf8(input);
        const RefCounts ref = referenceCounts(text);
        QByteArray bytes = input;
        const Utf8Scan::EolCounts counts = Utf8Scan::normaliseEols(bytes);
        const QString label = QString::fromLatin1(input.toHex());
        QVERIFY2(counts.crlf == ref.crlf && counts.lf == ref.lf && counts.cr == ref.cr, qPrintable(label));
        QVERIFY2(bytes == referenceNormalize(text, Document::Unix).toUtf8(), qPrintable(label));
        QVERIFY2(!Utf8Scan::hasNulBesideLineBreak(input.constData(), input.size()), qPrintable(label));
        for (Document::LineEnding target : {Document::Windows, Document::ClassicMac, Document::Unix}) {
            const QByteArray converted = Utf8Scan::convertEols(input.constData(), input.size(),
                referenceNormalize(QStringLiteral("\n"), target).toUtf8());
            QVERIFY2(converted == referenceNormalize(text, target).toUtf8(), qPrintable(label));
        }
    }
    for (const QByteArray &nul : {QByteArray("a\0\nb", 4), QByteArray("a\r\0b", 4), QByteArray("\0\n", 2)})
        QVERIFY(Utf8Scan::hasNulBesideLineBreak(nul.constData(), nul.size()));
    QVERIFY(!Utf8Scan::hasNulBesideLineBreak("a\0b\n", 4));
}

// Case 4 at Document level: load records the reference ending and mixed flag,
// holds LF-only text, applies D9 to empty and no-break files, and keeps the
// T1.8 NUL text unnormalised and read-only.
void TestS1Buffer::byteEolPassesMatchDocumentLoad()
{
    regression::TempDir dir;
    Settings::instance().setDefaultLineEnding(QStringLiteral("CRLF"));
    const QList<QByteArray> inputs = {"a\nb\n", "a\r\nb\r\n", "a\rb\r", "a\r\nb\nc\rd", "a\nb\r",
                                      "", "no break at all"};
    for (const QByteArray &input : inputs) {
        const QString text = QString::fromUtf8(input);
        const RefCounts ref = referenceCounts(text);
        Document doc;
        const QString label = QString::fromLatin1(input.toHex());
        QVERIFY2(loadedDocText(doc, dir.filePath("eol.txt"), input) == referenceNormalize(text, Document::Unix),
                 qPrintable(label));
        QVERIFY2(doc.lineEnding() == referenceEnding(ref, Document::Windows), qPrintable(label));
        QVERIFY2(doc.hadMixedLineEndings() == ((ref.crlf > 0) + (ref.lf > 0) + (ref.cr > 0) > 1), qPrintable(label));
        QVERIFY2(!doc.isReadOnly() && !doc.isModified(), qPrintable(label));
        QVERIFY2(doc.buffer() && doc.isEmpty() == input.isEmpty(), qPrintable(label));
    }
    // Odd length, so the detector's BOM-less UTF-16 check cannot claim it.
    Document nulDoc;
    const QByteArray nul("ab\0\r\ncd", 7);
    QCOMPARE(loadedDocText(nulDoc, dir.filePath("nul.txt"), nul), QString::fromUtf8(nul));
    QVERIFY(nulDoc.isReadOnly());
    QCOMPARE(nulDoc.lineEnding(), Document::Windows);
    Settings::instance().setDefaultLineEnding(QStringLiteral("LF"));
}

// Case 5: every non-fast-path save equals today's normalizeLineEndings plus
// TextCodec::encode, including a stray CR in an LF buffer.
void TestS1Buffer::saveConversionsMatchTodaysEncode()
{
    regression::TempDir dir;
    const QString latin = QString::fromUtf8("line1\nl\xC3\xAD" "ne2\n\xF0\x9F\x98\x80\n");
    const QString arabic = QString::fromUtf8("\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7\nabc\n");
    struct Row { QString text; QString encoding; Document::LineEnding ending; };
    const QList<Row> rows = {
        {latin, "UTF-8", Document::Windows},
        {latin, "UTF-8", Document::ClassicMac},
        {latin, "UTF-8-BOM", Document::Unix},
        {latin, "UTF-8-BOM", Document::Windows},
        {QStringLiteral("a\rb\nc\r\n"), "UTF-8", Document::Unix},
        {arabic, "windows-1256", Document::Windows},
        {arabic, "windows-1256", Document::Unix},
    };
    for (const Row &row : rows) {
        Document doc;
        doc.setText(row.text);
        doc.setEncoding(row.encoding);
        doc.setLineEnding(row.ending);
        const QString path = dir.filePath("out.txt");
        QCOMPARE(doc.saveAs(path), SaveResult::Ok);
        const EncodeResult expected = TextCodec::encode(referenceNormalize(row.text, row.ending), row.encoding);
        QVERIFY(expected.unmappable.isEmpty());
        QVERIFY2(regression::readBytes(path) == expected.bytes, qPrintable(row.encoding));
    }
}

// Case 6 (B2, R1-1, R2-2): a slot that edits during modifiedChanged and saved
// cannot reach the view; the file and the reported hash are the pre-save text,
// and the slot's edit leaves the document modified.
void TestS1Buffer::slotEditingDuringSaveSignalsCannotDangle()
{
    regression::TempDir dir;
    const QString path = dir.filePath("b2.txt");
    const QByteArray before("pre-save text\nsecond line\n");
    Document doc;
    doc.setText(QString::fromUtf8(before));
    bool edited = false;
    const auto editOnce = [&doc, &edited]() {
        if (!edited) {
            edited = true;
            doc.setText(QStringLiteral("changed"));
        }
    };
    QByteArray savedSha1;
    qint64 savedSize = -1;
    QObject::connect(&doc, &Document::modifiedChanged, &doc, editOnce);
    QObject::connect(&doc, &Document::saved, &doc,
                     [&](const QString &, const QByteArray &sha1, qint64 size) {
                         savedSha1 = sha1;
                         savedSize = size;
                         editOnce();
                     });
    QCOMPARE(doc.saveAs(path), SaveResult::Ok);
    QVERIFY(edited);
    QCOMPARE(regression::readBytes(path), before);
    QCOMPARE(savedSha1, QCryptographicHash::hash(before, QCryptographicHash::Sha1));
    QCOMPARE(savedSize, before.size());
    QCOMPARE(doc.text(), QStringLiteral("changed"));
    QVERIFY(doc.isModified());
}

// Case 7 (I2): undo reaches clean only at the save point, and never through a
// draft restore, a pending conversion or a detached history.
void TestS1Buffer::modifiedTracksSavePointAcrossUndo()
{
    regression::TempDir dir;
    const QString path = dir.filePath("i2.txt");
    QVERIFY(regression::writeBytes(path, "abc\n"));
    Document typed;
    QVERIFY(typed.load(path));
    typed.insert(3, QStringLiteral("X"));
    QVERIFY(typed.isModified());
    typed.undo();
    QCOMPARE(typed.text(), QStringLiteral("abc\n"));
    QVERIFY2(!typed.isModified(), "undo to the save point did not read clean");

    Document draft;
    QVERIFY(draft.load(path));
    draft.setModified(true);
    draft.insert(0, QStringLiteral("d"));
    draft.undo();
    QVERIFY2(draft.isModified(), "a restored draft read clean after type and undo");

    Document converted;
    QVERIFY(converted.load(path));
    converted.setEncoding(QStringLiteral("UTF-16LE"));
    converted.insert(0, QStringLiteral("c"));
    converted.undo();
    QVERIFY2(converted.isModified(), "a pending conversion read clean after undo");

    Document detached;
    QVERIFY(detached.load(path));
    detached.insert(3, QStringLiteral("X"));
    QCOMPARE(detached.save(), SaveResult::Ok);
    QVERIFY(!detached.isModified());
    detached.undo();
    QVERIFY(detached.isModified());
    detached.insert(3, QStringLiteral("Y"));
    detached.undo();
    QCOMPARE(detached.text(), QStringLiteral("abc\n"));
    QVERIFY2(detached.isModified(), "undo past the save point plus an edit read clean");
}

// Case 10 (3.2): programmatic edits ignore read-only, as today.
void TestS1Buffer::programmaticSetTextOnReadOnlySucceeds()
{
    regression::TempDir dir;
    const QString path = dir.filePath("ro.txt");
    QVERIFY(regression::writeBytes(path, "text\n"));
    Document doc;
    QVERIFY(doc.load(path));
    doc.setReadOnly(true);
    doc.setText(QStringLiteral("new\n"));
    QCOMPARE(doc.text(), QStringLiteral("new\n"));
    QVERIFY(doc.isModified() && doc.isReadOnly());
    QVERIFY(doc.buffer() && doc.buffer()->isReadOnly());
}

// Case 18 (R1-17b): setText is one undoable action; undoing it on a clean
// document returns to the save point.
void TestS1Buffer::setTextThenUndoReadsClean()
{
    regression::TempDir dir;
    const QString path = dir.filePath("undo.txt");
    QVERIFY(regression::writeBytes(path, "abc\n"));
    Document doc;
    QVERIFY(doc.load(path));
    doc.setText(QStringLiteral("xyz\n"));
    QVERIFY(doc.isModified() && doc.canUndo());
    doc.undo();
    QCOMPARE(doc.text(), QStringLiteral("abc\n"));
    QVERIFY2(!doc.isModified(), "setText then undo did not read clean");
}

// Case 19 (R1-17a): the bridge copy never changes isModified() or signals it.
void TestS1Buffer::replaceContentKeepsCleanDocumentClean()
{
    regression::TempDir dir;
    const QString path = dir.filePath("bridge.txt");
    QVERIFY(regression::writeBytes(path, "abc\n"));
    Document doc;
    QVERIFY(doc.load(path));
    QSignalSpy modified(&doc, &Document::modifiedChanged);
    doc.replaceContent(QStringLiteral("other\n"));
    QCOMPARE(doc.text(), QStringLiteral("other\n"));
    QVERIFY(!doc.isModified() && doc.buffer() && doc.buffer()->isSavePoint());
    QCOMPARE(modified.count(), 0);
    doc.setModified(true);
    modified.clear();
    doc.replaceContent(QStringLiteral("third\n"));
    QVERIFY(doc.isModified());
    QCOMPARE(modified.count(), 0);
}

// The LF count in normaliseEols (Utf8Scan's block counter) equals std::count
// on seeded random buffers, through both its paths: no CR (the whole buffer is
// counted) and one lone CR (the prefix before it is counted). The lengths
// straddle the counter's 64 KiB blocks.
void TestS1Buffer::eolLineFeedCountMatchesStdCount()
{
    QRandomGenerator rng(20261129);
    const QList<qint64> sizes = {0, 1, 7, 65535, 65536, 65537, 3 * 65536 + 17, 300001};
    const char pool[] = {'\n', 'a', 'z', '\0', char(0xC3), char(0xA9), ' '};
    for (const qint64 size : sizes) {
        QByteArray input(size, Qt::Uninitialized);
        for (char &c : input)
            c = pool[rng.bounded(int(sizeof pool))];
        const qint64 expected = std::count(input.cbegin(), input.cend(), '\n');
        QByteArray noCr = input;
        QCOMPARE(Utf8Scan::normaliseEols(noCr).lf, expected);
        if (size < 2)
            continue;
        QByteArray withCr = input;
        const qint64 at = rng.bounded(int(size - 1));
        withCr[at] = '\r';
        if (withCr.at(at + 1) == '\n')
            withCr[at + 1] = 'a';  // keep the CR lone
        const qint64 lf = std::count(withCr.cbegin(), withCr.cend(), '\n');
        const Utf8Scan::EolCounts counts = Utf8Scan::normaliseEols(withCr);
        QVERIFY2(counts.lf == lf && counts.cr == 1 && counts.crlf == 0,
                 qPrintable(QString("size %1, CR at %2").arg(size).arg(at)));
    }
}

PRIMEEDIT_REGRESSION_MAIN(TestS1Buffer)

#include "test_s1_buffer.moc"
