
#include <QtTest/QtTest>

#include <QHash>
#include <QJsonObject>
#include <QStringEncoder>
#include <QTimeZone>

#include <optional>

#include "src/notes/notes_key.h"
#include "src/notes/notes_tree.h"

namespace {

namespace notes = haoma::desktop::notes;
using notes::Encoding;
using notes::Item;
using notes::ItemKind;
using notes::Snapshot;
using notes::Step;
using notes::StepKind;

constexpr QLatin1StringView kNote{"notes/20261012-221430-a3f9.md"};
constexpr QLatin1StringView kNoteDir{"notes/20261012-221430-a3f9"};
constexpr QLatin1StringView kFolder{"notes/20261012-221501-b7c1"};
constexpr quint16 kRandom = 0xa3f9;
constexpr int kYear = 2026;
constexpr int kMonth = 10;
constexpr int kDay = 12;
constexpr int kHour = 22;
constexpr int kMinute = 14;
constexpr int kSecond = 30;
constexpr qint64 kTime = 1760000000000;

QDateTime When() { return {QDate(kYear, kMonth, kDay), QTime(kHour, kMinute, kSecond), QTimeZone::UTC}; }

struct Tree {
    Snapshot snapshot;
    QHash<QString, QByteArray> files;

    void File(const QString& path, const QByteArray& bytes) {
        snapshot.entries.insert(path, notes::Entry{false, bytes.size(), kTime});
        files.insert(path, bytes);
    }
    void Dir(const QString& path) { snapshot.entries.insert(path, notes::Entry{true, 0, 0}); }

    [[nodiscard]] QList<Item> Items() const {
        return notes::Classify(snapshot, [this](const notes::ReadArgs& args) -> std::optional<QByteArray> {
            const auto found = files.constFind(args.path);
            if (found == files.cend()) {
                return std::nullopt;
            }
            return found->left(args.maxBytes);
        });
    }
};

Item Find(const QList<Item>& items, const QString& path) {
    for (const Item& item : items) {
        if (item.path == path) {
            return item;
        }
    }
    return {};
}

bool Missing(const QList<Item>& items, const QString& path) { return Find(items, path).path.isEmpty(); }

Step S(StepKind kind, const QString& from, const QString& to) { return Step{kind, from, to, QString()}; }

QByteArray Utf16Le(const QString& text) {
    QStringEncoder encoder(QStringConverter::Utf16LE, QStringConverter::Flag::WriteBom);
    return encoder.encode(text);
}

QByteArray Utf16Be(const QString& text) {
    QStringEncoder encoder(QStringConverter::Utf16BE, QStringConverter::Flag::WriteBom);
    return encoder.encode(text);
}

}  

class NotesTreeTest : public QObject {
    Q_OBJECT

   private slots:
    void Ids();
    void TimeWords();
    void IniKeepsWhatItDoesNotKnow();
    void BrokenIni();
    void EncodingsRoundTrip();
    void ReadOnlyEncodings();
    void Titles();
    void TitleFromTheFirstFourKiB();
    void LinksOfACopy();
    void Drafts();
    void DraftFieldsRoundTrip();
    void DraftReaderCrlf();
    void SnapshotDiff();
    void ClassifiesATree();
    void TrashedTimes();
    void NewNoteKeys();
    void LostMarkerAndBrokenMeta();
    void SafePaths();
    void PlanMoveNote();
    void PlanMoveFolder();
    void PlanTrashNoteMakesItsParents();
    void PlanTrashIntoAFolderPartlyInTheTrash();
    void ForeignDirectoryStays();
    void PlanRestore();
    void PlanRestoreToATakenPath();
    void PlanDeleteForever();
};

void NotesTreeTest::Ids() {
    QVERIFY(notes::IsId(QStringLiteral("20261012-221430-a3f9")));
    for (const QString& bad : {QStringLiteral("20261012-221430-A3F9"), QStringLiteral("20261012-221430-a3f"),
                               QStringLiteral("20261012_221430-a3f9"), QStringLiteral("2026101x-221430-a3f9"),
                               QStringLiteral("20261012-221430-a3fg"), QStringLiteral("shopping")}) {
        QVERIFY2(!notes::IsId(bad), qPrintable(bad));
    }
    QCOMPARE(notes::MakeId(When(), kRandom), QStringLiteral("20261012-221430-a3f9"));
    QCOMPARE(notes::MakeId(When(), 1), QStringLiteral("20261012-221430-0001"));
    QCOMPARE(notes::IdTime(QStringLiteral("20261012-221430-a3f9")).value_or(QDateTime()), When());
    QVERIFY(!notes::IdTime(QStringLiteral("20010229-131547-0000")));
}

void NotesTreeTest::TimeWords() {
    QCOMPARE(notes::TimeWord(When()), QStringLiteral("20261012-221430"));
    QCOMPARE(notes::ParseTimeWord(u"20261012-221430").value_or(QDateTime()), When());
    QVERIFY(!notes::ParseTimeWord(u"20010229-131547"));
    QVERIFY(!notes::ParseTimeWord(u"20261012-251430"));
    QVERIFY(!notes::ParseTimeWord(u"20261012221430"));
}

void NotesTreeTest::IniKeepsWhatItDoesNotKnow() {
    notes::Ini ini = notes::Ini::Parse("# kept\nname=Groceries\ncolour=blue\n\nsortby=size\n");
    QVERIFY(!ini.Broken());
    QCOMPARE(ini.Value(notes::kKeyName), QStringLiteral("Groceries"));
    QCOMPARE(ini.Value(notes::kKeySortBy), QStringLiteral("size"));
    QVERIFY(!ini.Has(notes::kKeyOrder));
    ini.Set(notes::kKeyName, QStringLiteral("Food\nand drink"));
    ini.Set(notes::kKeyOrder, QStringLiteral("asc"));
    ini.Remove(notes::kKeySortBy);
    QCOMPARE(ini.Write(), QByteArray("# kept\nname=Food and drink\ncolour=blue\n\norder=asc\n"));
    QCOMPARE(notes::Ini::Parse("name=a=b\n").Value(notes::kKeyName), QStringLiteral("a=b"));
    QCOMPARE(notes::Ini::Parse("created=20261012-221430\r\n").Value(notes::kKeyCreated),
             QStringLiteral("20261012-221430"));
}

void NotesTreeTest::BrokenIni() {
    QVERIFY(notes::Ini::Parse(QByteArray::fromHex("6e616d653d6100620a")).Broken());
    QVERIFY(notes::Ini::Parse("name=\xE9t\xE9\n").Broken());
    QVERIFY(notes::Ini::Parse("this is not ini\n").Broken());
    QVERIFY(notes::Ini::Parse(QByteArray(notes::kIniBytes + 1, 'a')).Broken());
    QVERIFY(!notes::Ini::Parse("").Broken());
}

void NotesTreeTest::EncodingsRoundTrip() {
    const QString text = QStringLiteral("# Plän\nline two\n");
    struct Case {
        QByteArray bytes;
        Encoding encoding;
        bool crlf;
    };
    QByteArray crlf = text.toUtf8();
    crlf.replace("\n", "\r\n");
    const QList<Case> cases{
        {text.toUtf8(), Encoding::Utf8, false},
        {QByteArray("\xEF\xBB\xBF") + text.toUtf8(), Encoding::Utf8Bom, false},
        {Utf16Le(text), Encoding::Utf16Le, false},
        {Utf16Be(text), Encoding::Utf16Be, false},
        {crlf, Encoding::Utf8, true},
        {QByteArray("\xEF\xBB\xBF\xEF\xBB\xBF") + text.toUtf8(), Encoding::Utf8Bom, false},
    };
    for (const Case& c : cases) {
        const notes::Decoded decoded = notes::Decode(c.bytes);
        QVERIFY(decoded.encoding.has_value());
        QCOMPARE(decoded.encoding.value_or(Encoding::Utf8), c.encoding);
        QCOMPARE(decoded.crlf, c.crlf);
        QVERIFY(decoded.text.endsWith(QStringLiteral("line two\n")));
        QCOMPARE(notes::Encode(decoded.text, c.encoding, decoded.crlf), c.bytes);
    }
    const QByteArray mixed("a\r\nb\nc\r\n");
    const notes::Decoded decoded = notes::Decode(mixed);
    QVERIFY(!decoded.crlf);
    QCOMPARE(notes::Encode(decoded.text, Encoding::Utf8, false), mixed);
    QCOMPARE(notes::Encode(QStringLiteral("x\ny\n"), Encoding::Utf8, true), QByteArray("x\r\ny\r\n"));
    const QByteArray stray("a\r\r\nb\r\n");
    const notes::Decoded strayDecoded = notes::Decode(stray);
    QVERIFY(strayDecoded.crlf);
    QCOMPARE(strayDecoded.text, QStringLiteral("a\r\nb\n"));
    QCOMPARE(notes::Encode(strayDecoded.text, Encoding::Utf8, true), stray);
}

void NotesTreeTest::ReadOnlyEncodings() {
    for (const QByteArray& bytes : {QByteArray("caf\xE9 au lait\n"),              
                                    QByteArray::fromHex("6100620a"),              
                                    QByteArray::fromHex("fffe000061000000"),      
                                    QByteArray::fromHex("0000feff00000061"),      
                                    QByteArray("\xC3\x28\n"),                     
                                    QByteArray::fromHex("fffe61"),                
                                    QByteArray::fromHex("fffe00d86100"),          
                                    QByteArray::fromHex("efbbbf6100620a")}) {     
        const notes::Decoded decoded = notes::Decode(bytes);
        QVERIFY2(!decoded.encoding.has_value(), bytes.toHex().constData());
    }
}

void NotesTreeTest::Titles() {
    QCOMPARE(notes::TitleOf("# Untitled\n"), QStringLiteral("Untitled"));
    QCOMPARE(notes::TitleOf("\n \t\n## Groceries  \nmilk\n"), QStringLiteral("Groceries"));
    QCOMPARE(notes::TitleOf("###\n# \nreal\n"), QStringLiteral("real"));
    QCOMPARE(notes::TitleOf("---\ntitle: \"My note\"\ntags: x\n---\n# Heading\n"), QStringLiteral("My note"));
    QCOMPARE(notes::TitleOf("---\ntags: x\n---\n\n# Heading\n"), QStringLiteral("Heading"));
    QCOMPARE(notes::TitleOf("---\ntitle:\n---\nBody\n"), QStringLiteral("Body"));
    QCOMPARE(notes::TitleOf("---\nno end\n"), QStringLiteral("---"));
    QCOMPARE(notes::TitleOf(""), QStringLiteral("Untitled"));
    QCOMPARE(notes::TitleOf("\f\r\n"), QStringLiteral("Untitled"));
    QCOMPARE(notes::TitleOf(Utf16Le(QStringLiteral("# Wide\n"))), QStringLiteral("Wide"));
    QCOMPARE(notes::TitleOf("\xEF\xBB\xBF# Bom\n"), QStringLiteral("Bom"));
    QCOMPARE(notes::TitleOf(QByteArray(notes::kTitleChars * 2, 'x')).size(), notes::kTitleChars);
}

void NotesTreeTest::TitleFromTheFirstFourKiB() {
    Tree tree;
    QByteArray late(notes::kTitleBytes, '\n');
    late.append("# Too late\n");
    tree.File(kNote, late);
    QByteArray early(notes::kTitleBytes - QByteArray("# Just in\n").size(), '\n');
    early.append("# Just in\n");
    tree.File(QStringLiteral("notes/20261012-221430-0001.md"), early);
    const QList<Item> items = tree.Items();
    QCOMPARE(Find(items, kNote).title, QStringLiteral("Untitled"));
    QCOMPARE(Find(items, QStringLiteral("notes/20261012-221430-0001.md")).title, QStringLiteral("Just in"));
}

void NotesTreeTest::LinksOfACopy() {
    const QString text = QStringLiteral(
        "![](20261012-221430-a3f9/photo.jpg) [v](./20261012-221430-a3f9/voice.mp3) "
        "![x](<20261012-221430-a3f9/a b.png>) [web](https://x/20261012-221430-a3f9/y) 20261012-221430-a3f9/plain");
    QCOMPARE(notes::RewriteLinks(text, {QStringLiteral("20261012-221430-a3f9"), QStringLiteral("20261013-130000-d00d")}),
             QStringLiteral("![](20261013-130000-d00d/photo.jpg) [v](./20261013-130000-d00d/voice.mp3) "
                            "![x](<20261013-130000-d00d/a b.png>) [web](https://x/20261012-221430-a3f9/y) "
                            "20261012-221430-a3f9/plain"));
}

void NotesTreeTest::Drafts() {
    constexpr qint64 kRevision = 7;
    const QByteArray bytes = notes::WriteDraft({kRevision, {}, {}, QStringLiteral("# Plän\n")});
    QCOMPARE(bytes, QByteArray("revision=7\nhash=\ntime=\n\n# Pl\xC3\xA4n\n"));
    const notes::Draft draft = notes::ReadDraft(bytes);
    QCOMPARE(draft.revision, kRevision);
    QCOMPARE(draft.text, QStringLiteral("# Plän\n"));
    QCOMPARE(notes::ReadDraft("no header").text, QStringLiteral("no header"));
}

void NotesTreeTest::DraftFieldsRoundTrip() {
    constexpr qint64 kRevision = 9;
    const notes::Draft full{kRevision, QStringLiteral("abc123"), When(), QStringLiteral("# Plän\n")};
    const QByteArray fullBytes = notes::WriteDraft(full);
    QCOMPARE(fullBytes, QByteArray("revision=9\nhash=abc123\ntime=20261012-221430\n\n# Pl\xC3\xA4n\n"));
    const notes::Draft fullBack = notes::ReadDraft(fullBytes);
    QCOMPARE(fullBack.revision, kRevision);
    QCOMPARE(fullBack.hash, QStringLiteral("abc123"));
    QCOMPARE(fullBack.time.value_or(QDateTime()), When());
    QCOMPARE(fullBack.text, QStringLiteral("# Plän\n"));

    const notes::Draft noHash =
        notes::ReadDraft(QByteArray("revision=9\ntime=20261012-221430\n\nbody\n"));
    QVERIFY(noHash.hash.isEmpty());
    QCOMPARE(noHash.time.value_or(QDateTime()), When());
    QCOMPARE(noHash.text, QStringLiteral("body\n"));

    const notes::Draft noTime = notes::ReadDraft(QByteArray("revision=9\nhash=abc123\n\nbody\n"));
    QCOMPARE(noTime.hash, QStringLiteral("abc123"));
    QVERIFY(!noTime.time);
    QCOMPARE(noTime.text, QStringLiteral("body\n"));

    const notes::Draft oddStart{kRevision, {}, {}, QStringLiteral("hash=fake\nbody\n")};
    QCOMPARE(notes::ReadDraft(notes::WriteDraft(oddStart)).text, QStringLiteral("hash=fake\nbody\n"));
    const notes::Draft oddBlank{kRevision, {}, {}, QStringLiteral("first\n\nsecond\n")};
    QCOMPARE(notes::ReadDraft(notes::WriteDraft(oddBlank)).text, QStringLiteral("first\n\nsecond\n"));
}

void NotesTreeTest::DraftReaderCrlf() {
    const notes::Draft withCrlf =
        notes::ReadDraft(QByteArray("revision=9\r\nhash=abc123\r\ntime=20261012-221430\r\n\r\nbody\n"));
    QCOMPARE(withCrlf.revision, static_cast<qint64>(9));
    QCOMPARE(withCrlf.hash, QStringLiteral("abc123"));
    QCOMPARE(withCrlf.time.value_or(QDateTime()), When());
    QCOMPARE(withCrlf.text, QStringLiteral("body\n"));

    const notes::Draft lfText =
        notes::ReadDraft(QByteArray("revision=9\r\n\r\nfirst\nsecond\n"));
    QCOMPARE(lfText.text, QStringLiteral("first\nsecond\n"));
    const notes::Draft crlfText =
        notes::ReadDraft(QByteArray("revision=9\r\n\r\nfirst\r\nsecond\r\n"));
    QCOMPARE(crlfText.text, QStringLiteral("first\r\nsecond\r\n"));

    const notes::Draft crBlank =
        notes::ReadDraft(QByteArray("revision=9\r\n\r\ntext\n"));
    QCOMPARE(crBlank.revision, static_cast<qint64>(9));
    QCOMPARE(crBlank.text, QStringLiteral("text\n"));

    const notes::Draft emptyFirstLine =
        notes::ReadDraft(QByteArray("revision=9\r\n\r\n\nsecond\n"));
    QCOMPARE(emptyFirstLine.text, QStringLiteral("\nsecond\n"));
}

void NotesTreeTest::SnapshotDiff() {
    Snapshot before;
    before.entries.insert(QStringLiteral("notes/a.md"), {false, 1, 1});
    before.entries.insert(QStringLiteral("notes/b.md"), {false, 1, 1});
    Snapshot after = before;
    QVERIFY(notes::Diff(before, after).Empty());
    after.entries.remove(QStringLiteral("notes/a.md"));
    after.entries.insert(QStringLiteral("notes/b.md"), {false, 2, 1});
    after.entries.insert(QStringLiteral("notes/c.md"), {false, 1, 1});
    const notes::SnapshotDiff diff = notes::Diff(before, after);
    QCOMPARE(diff.added, QStringList{QStringLiteral("notes/c.md")});
    QCOMPARE(diff.removed, QStringList{QStringLiteral("notes/a.md")});
    QCOMPARE(diff.changed, QStringList{QStringLiteral("notes/b.md")});
    after.garbage.insert(QStringLiteral("notes/.DS_Store"), notes::Garbage::Hidden);
    after.garbage.insert(QStringLiteral("notes/link"), notes::Garbage::Symlink);
    const QJsonObject counts = notes::GarbageCounts(after);
    QCOMPARE(counts.value(QStringLiteral("hidden")).toInteger(), 1);
    QCOMPARE(counts.value(QStringLiteral("symlink")).toInteger(), 1);
    QCOMPARE(counts.value(QStringLiteral("other")).toInteger(), 0);
}

void NotesTreeTest::ClassifiesATree() {
    Tree tree;
    tree.File(QStringLiteral("notes/.haoma-notes-folder"), "sortby=name\norder=asc\n");
    tree.File(kNote, "# First\n");
    tree.Dir(kNoteDir);
    tree.File(kNoteDir + QStringLiteral("/.note-meta"), "created=20261001-080000\n");
    tree.File(kNoteDir + QStringLiteral("/photo.jpg"), "jpg");
    tree.File(kNoteDir + QStringLiteral("/.draft"), "revision=2\n# Changed\n");
    tree.File(kNoteDir + QStringLiteral("/inner.md"), "# Inner\n");
    tree.Dir(kFolder);
    tree.File(kFolder + QStringLiteral("/.haoma-notes-folder"), "name=Groceries\nsortby=colour\n");
    tree.File(kFolder + QStringLiteral("/20261013-080102-0c4e.md"), "# In folder\n");
    tree.File(QStringLiteral("notes/shopping.md"), "milk\n");
    tree.File(QStringLiteral("notes/manual.pdf"), "pdf");
    tree.Dir(QStringLiteral("notes/Obsidian"));
    tree.File(QStringLiteral("notes/Obsidian/20261012-221430-0001.md"), "# Vault note\n");
    tree.File(QStringLiteral("trash/20261011-120000-9e01.md"), "# Gone soon\n");
    const QList<Item> items = tree.Items();

    QCOMPARE(items.front().path, QStringLiteral("notes"));
    QCOMPARE(items.front().sortBy, QStringLiteral("name"));
    QCOMPARE(items.front().order, QStringLiteral("asc"));
    const Item note = Find(items, kNote);
    QCOMPARE(note.kind, ItemKind::Note);
    QCOMPARE(note.id, QStringLiteral("20261012-221430-a3f9"));
    QCOMPARE(note.title, QStringLiteral("First"));
    QVERIFY(note.dir);
    QVERIFY(note.draft);
    QCOMPARE(note.created, QStringLiteral("20261001-080000"));
    QVERIFY(Missing(items, kNoteDir));
    QVERIFY(Missing(items, kNoteDir + QStringLiteral("/photo.jpg")));
    QCOMPARE(Find(items, kNoteDir + QStringLiteral("/inner.md")).kind, ItemKind::Imported);
    const Item folder = Find(items, kFolder);
    QCOMPARE(folder.kind, ItemKind::Folder);
    QCOMPARE(folder.name, QStringLiteral("Groceries"));
    QCOMPARE(folder.sortBy, QStringLiteral("modified"));
    QCOMPARE(folder.order, QStringLiteral("desc"));
    const Item inFolder = Find(items, kFolder + QStringLiteral("/20261013-080102-0c4e.md"));
    QCOMPARE(inFolder.kind, ItemKind::Note);
    QVERIFY(!inFolder.dir);
    QCOMPARE(inFolder.created, QStringLiteral("20261013-080102"));
    QCOMPARE(Find(items, QStringLiteral("notes/shopping.md")).kind, ItemKind::Imported);
    QCOMPARE(Find(items, QStringLiteral("notes/shopping.md")).title, QStringLiteral("milk"));
    QCOMPARE(Find(items, QStringLiteral("notes/manual.pdf")).kind, ItemKind::Imported);
    QCOMPARE(Find(items, QStringLiteral("notes/Obsidian")).kind, ItemKind::Imported);
    QVERIFY(Find(items, QStringLiteral("notes/Obsidian")).container);
    QVERIFY(Find(items, kFolder).container);
    QVERIFY(Find(items, QStringLiteral("notes")).container);
    QVERIFY(!Find(items, QStringLiteral("notes/manual.pdf")).container);
    QVERIFY(!Find(items, kNote).container);
    QCOMPARE(Find(items, QStringLiteral("notes/Obsidian/20261012-221430-0001.md")).kind, ItemKind::Imported);
    QCOMPARE(Find(items, QStringLiteral("trash/20261011-120000-9e01.md")).kind, ItemKind::Note);
    QCOMPARE(Find(items, QStringLiteral("notes/shopping.md")).name, QStringLiteral("shopping.md"));
    QCOMPARE(Find(items, QStringLiteral("notes/manual.pdf")).name, QStringLiteral("manual.pdf"));
    QCOMPARE(Find(items, QStringLiteral("notes/Obsidian")).name, QStringLiteral("Obsidian"));
    QCOMPARE(Find(items, QStringLiteral("notes/Obsidian/20261012-221430-0001.md")).name,
             QStringLiteral("20261012-221430-0001.md"));
    QCOMPARE(Find(items, kNoteDir + QStringLiteral("/inner.md")).name, QStringLiteral("inner.md"));
    QVERIFY(Find(items, kNote).name.isEmpty());
    QVERIFY(!Find(items, QStringLiteral("notes/manual.pdf")).opens);
    QVERIFY(!Find(items, QStringLiteral("notes/Obsidian")).opens);
    QVERIFY(Find(items, QStringLiteral("notes/shopping.md")).opens);
    QVERIFY(Find(items, QStringLiteral("notes/Obsidian/20261012-221430-0001.md")).opens);
    QVERIFY(Find(items, kNote).opens);
    QCOMPARE(Find(items, QStringLiteral("trash")).kind, ItemKind::Folder);
    QVERIFY(Find(items, QStringLiteral("trash")).parent.isEmpty());
    QVERIFY(items.front().parent.isEmpty());
    QVERIFY(Missing(items, QStringLiteral("notes/.haoma-notes-folder")));
    QCOMPARE(note.parent, QStringLiteral("notes"));
    QCOMPARE(inFolder.parent, QString(kFolder));
    QCOMPARE(Find(items, kNoteDir + QStringLiteral("/inner.md")).parent, QStringLiteral("notes"));
    QCOMPARE(Find(items, QStringLiteral("notes/Obsidian/20261012-221430-0001.md")).parent, QStringLiteral("notes/Obsidian"));
    QCOMPARE(Find(items, QStringLiteral("trash/20261011-120000-9e01.md")).parent, QStringLiteral("trash"));

    const QJsonArray json = notes::ItemsJson(items);
    QCOMPARE(json.size(), items.size());
    QCOMPARE(json.at(0).toObject().value(QStringLiteral("key")).toString(), QStringLiteral("notes"));
    QCOMPARE(json.at(0).toObject().value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
    QVERIFY(!json.at(0).toObject().contains(QStringLiteral("parent")));
}

void NotesTreeTest::TrashedTimes() {
    Tree tree;
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1"));
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/.haoma-notes-folder"), "name=A\ntrashed=20261013-090000\n");
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e.md"), "# In\n");
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e"));
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e/.note-meta"), "trashed=20261013-100000\n");
    tree.File(QStringLiteral("trash/20261011-120000-9e01.md"), "# Bad\n");
    tree.Dir(QStringLiteral("trash/20261011-120000-9e01"));
    tree.File(QStringLiteral("trash/20261011-120000-9e01/.note-meta"), "trashed=20010229-131547\n");
    tree.File(kNote, "# Kept\n");
    tree.Dir(kNoteDir);
    tree.File(kNoteDir + QStringLiteral("/.note-meta"), "trashed=20261013-100000\n");
    const QList<Item> items = tree.Items();
    QCOMPARE(Find(items, QStringLiteral("trash/20261012-221501-b7c1")).trashed, QStringLiteral("20261013-090000"));
    QCOMPARE(Find(items, QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e.md")).trashed,
             QStringLiteral("20261013-100000"));
    QCOMPARE(Find(items, QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e.md")).parent,
             QStringLiteral("trash/20261012-221501-b7c1"));
    QVERIFY(Find(items, QStringLiteral("trash/20261011-120000-9e01.md")).trashed.isEmpty());
    QVERIFY(Find(items, kNote).trashed.isEmpty());
}

void NotesTreeTest::NewNoteKeys() {
    quint16 digits = 0;
    const notes::KeySource source{When, [&digits]() -> quint16 { return ++digits; }};
    const haoma::desktop::NoteKey first = notes::NewNoteKey(QStringLiteral("notes"), {}, source);
    QCOMPARE(first.key, QStringLiteral("notes/20261012-221430-0001.md"));
    QCOMPARE(first.id, QStringLiteral("20261012-221430-0001"));
    QCOMPARE(notes::NewNoteKey(QString(kFolder), {QStringLiteral("20261012-221430-0002")}, source).key,
             kFolder + QStringLiteral("/20261012-221430-0003.md"));
    constexpr int kTries = 16;
    QSet<QString> all;
    for (int n = 1; n <= kTries; ++n) {
        all.insert(notes::MakeId(When(), static_cast<quint16>(digits + n)));
    }
    QCOMPARE(notes::NewNoteKey(QStringLiteral("notes"), all, source).key, QString());
}

void NotesTreeTest::LostMarkerAndBrokenMeta() {
    Tree tree;
    tree.Dir(kFolder);
    tree.File(kFolder + QStringLiteral("/20261013-080102-0c4e.md"), "# Kept\n");
    tree.Dir(kFolder + QStringLiteral("/20261013-080102-0c4e"));
    tree.File(kFolder + QStringLiteral("/20261013-080102-0c4e/.note-meta"), "created=20261013-080102\n");
    tree.Dir(QStringLiteral("notes/20261014-000000-0000"));
    tree.File(QStringLiteral("notes/20261014-000000-0000/file.txt"), "x");
    tree.File(kNote, "# Broken meta\n");
    tree.Dir(kNoteDir);
    tree.File(kNoteDir + QStringLiteral("/.note-meta"), "not ini at all\n");
    const QList<Item> items = tree.Items();
    QCOMPARE(Find(items, kFolder).kind, ItemKind::Folder);
    QCOMPARE(Find(items, kFolder).name, QString());
    QVERIFY(Find(items, kFolder + QStringLiteral("/20261013-080102-0c4e.md")).dir);
    QCOMPARE(Find(items, QStringLiteral("notes/20261014-000000-0000")).kind, ItemKind::Imported);
    QVERIFY(Find(items, kNote).dir);
    QVERIFY(Missing(items, kNoteDir));
}

void NotesTreeTest::SafePaths() {
    QVERIFY(notes::SafePath(QStringLiteral("notes")));
    QVERIFY(notes::SafePath(kNote));
    QVERIFY(notes::SafePath(QStringLiteral("trash/a/b.md")));
    for (const QString& bad : {QStringLiteral("trash"), QStringLiteral("notes/../x"), QStringLiteral("notes//x"),
                               QStringLiteral("/notes/x"), QStringLiteral("other/x"), QStringLiteral("notes/./x"),
                               QStringLiteral("notes/a\\b"), QStringLiteral("notes/.obsidian/x.md"),
                               QStringLiteral("notes/20261012-221430-a3f9/.note-meta")}) {
        QVERIFY2(!notes::SafePath(bad), qPrintable(bad));
    }
}

void NotesTreeTest::PlanMoveNote() {
    Tree tree;
    tree.File(kNote, "# A\n");
    tree.Dir(kNoteDir);
    tree.File(kNoteDir + QStringLiteral("/.note-meta"), "");
    tree.Dir(kFolder);
    const notes::Plan plan = notes::PlanMove(tree.snapshot, {kNote, kFolder});
    QVERIFY(plan.error.isEmpty());
    QCOMPARE(plan.steps, (QList<Step>{S(StepKind::Rename, kNote, kFolder + QStringLiteral("/20261012-221430-a3f9.md")),
                                      S(StepKind::Rename, kNoteDir, kFolder + QStringLiteral("/20261012-221430-a3f9"))}));
    QVERIFY(notes::PlanMove(tree.snapshot, {kNote, QStringLiteral("notes")}).steps.isEmpty());
    tree.File(kFolder + QStringLiteral("/20261012-221430-a3f9.md"), "# B\n");
    QCOMPARE(notes::PlanMove(tree.snapshot, {kNote, kFolder}).error, QStringLiteral("taken"));
    QCOMPARE(notes::PlanMove(tree.snapshot, {kNote, QStringLiteral("notes/nothing")}).error, QStringLiteral("not_found"));
}

void NotesTreeTest::PlanMoveFolder() {
    Tree tree;
    tree.Dir(kFolder);
    tree.Dir(QStringLiteral("notes/20261013-120000-ab12"));
    const notes::Plan plan = notes::PlanMove(tree.snapshot, {kFolder, QStringLiteral("notes/20261013-120000-ab12")});
    QCOMPARE(plan.steps, QList<Step>{S(StepKind::Rename, kFolder,
                                       QStringLiteral("notes/20261013-120000-ab12/20261012-221501-b7c1"))});
    QCOMPARE(notes::PlanMove(tree.snapshot, {kFolder, kFolder}).error, QStringLiteral("not_found"));
    tree.Dir(kFolder + QStringLiteral("/20261013-000000-0001"));
    QCOMPARE(notes::PlanMove(tree.snapshot, {kFolder, kFolder + QStringLiteral("/20261013-000000-0001")}).error,
             QStringLiteral("not_found"));
}

void NotesTreeTest::PlanTrashNoteMakesItsParents() {
    Tree tree;
    const QString inner = kFolder + QStringLiteral("/20261013-000000-0001");
    tree.Dir(kFolder);
    tree.File(kFolder + QStringLiteral("/.haoma-notes-folder"), "name=A\n");
    tree.Dir(inner);
    const QString note = inner + QStringLiteral("/20261013-080102-0c4e.md");
    tree.File(note, "# N\n");
    tree.Dir(inner + QStringLiteral("/20261013-080102-0c4e"));
    tree.File(inner + QStringLiteral("/20261013-080102-0c4e/.note-meta"), "");
    const notes::Plan plan = notes::PlanTrash(tree.snapshot, note, When());
    QVERIFY(plan.error.isEmpty());
    Step trashed{StepKind::SetTrashed, QString(),
                 QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0001/20261013-080102-0c4e/.note-meta"),
                 QStringLiteral("20261012-221430")};
    QCOMPARE(plan.steps,
             (QList<Step>{
                 S(StepKind::MakeFolder, kFolder + QStringLiteral("/.haoma-notes-folder"),
                   QStringLiteral("trash/20261012-221501-b7c1")),
                 S(StepKind::MakeFolder, QString(), QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0001")),
                 S(StepKind::Rename, note,
                   QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0001/20261013-080102-0c4e.md")),
                 S(StepKind::Rename, inner + QStringLiteral("/20261013-080102-0c4e"),
                   QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0001/20261013-080102-0c4e")),
                 trashed,
             }));
}

void NotesTreeTest::PlanTrashIntoAFolderPartlyInTheTrash() {
    Tree tree;
    tree.Dir(kFolder);
    tree.File(kFolder + QStringLiteral("/.haoma-notes-folder"), "name=A\n");
    tree.File(kFolder + QStringLiteral("/20261013-000000-0002.md"), "# Two\n");
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1"));
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/.haoma-notes-folder"), "name=A\n");
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0001.md"), "# One\n");
    const notes::Plan plan = notes::PlanTrash(tree.snapshot, kFolder, When());
    QVERIFY(plan.error.isEmpty());
    Step trashed{StepKind::SetTrashed, kFolder + QStringLiteral("/.haoma-notes-folder"),
                 QStringLiteral("trash/20261012-221501-b7c1/.haoma-notes-folder"), QStringLiteral("20261012-221430")};
    QCOMPARE(plan.steps, (QList<Step>{
                             S(StepKind::Rename, kFolder + QStringLiteral("/20261013-000000-0002.md"),
                               QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0002.md")),
                             trashed,
                             S(StepKind::RemoveEmptyFolder, QString(), kFolder),
                         }));
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/20261013-000000-0002.md"), "# Two again\n");
    const notes::Plan copied = notes::PlanTrash(tree.snapshot, kFolder, When());
    QVERIFY(copied.error.isEmpty());
    QCOMPARE(copied.steps.at(0), (Step{StepKind::CopyUnderNewId, kFolder + QStringLiteral("/20261013-000000-0002.md"),
                                       QStringLiteral("trash/20261012-221501-b7c1"), QStringLiteral("20261012-221430")}));
    QCOMPARE(copied.steps.at(1), S(StepKind::RemoveTree, QString(), kFolder + QStringLiteral("/20261013-000000-0002.md")));
}

void NotesTreeTest::ForeignDirectoryStays() {
    Tree tree;
    tree.File(QStringLiteral("notes/x.md"), "# Imported\n");
    tree.Dir(QStringLiteral("notes/x"));
    tree.File(QStringLiteral("notes/x/y.md"), "# Inside\n");
    tree.File(kNote, "# Note\n");
    tree.Dir(kNoteDir);
    tree.File(kNoteDir + QStringLiteral("/other.md"), "# Not its own\n");
    tree.File(QStringLiteral("notes/20261012-221430-0001.md"), "# With attachments\n");
    tree.Dir(QStringLiteral("notes/20261012-221430-0001"));
    tree.File(QStringLiteral("notes/20261012-221430-0001/photo.jpg"), "jpg");
    tree.Dir(kFolder);
    QVERIFY(!notes::DirGoesWithNote(tree.snapshot, QStringLiteral("notes/x.md")));
    QVERIFY(!notes::DirGoesWithNote(tree.snapshot, kNote));
    QVERIFY(notes::DirGoesWithNote(tree.snapshot, QStringLiteral("notes/20261012-221430-0001.md")));
    QCOMPARE(notes::PlanTrash(tree.snapshot, QStringLiteral("notes/x.md"), When()).steps,
             QList<Step>{S(StepKind::Rename, QStringLiteral("notes/x.md"), QStringLiteral("trash/x.md"))});
    QCOMPARE(notes::PlanTrash(tree.snapshot, kNote, When()).steps,
             QList<Step>{S(StepKind::Rename, kNote, QStringLiteral("trash/20261012-221430-a3f9.md"))});
    QCOMPARE(notes::PlanMove(tree.snapshot, {kNote, kFolder}).steps,
             QList<Step>{S(StepKind::Rename, kNote, kFolder + QStringLiteral("/20261012-221430-a3f9.md"))});
    QCOMPARE(notes::PlanMove(tree.snapshot, {QStringLiteral("notes/20261012-221430-0001.md"), kFolder}).steps.size(),
             qsizetype{2});
    tree.File(QStringLiteral("trash/z.md"), "# Trashed\n");
    tree.Dir(QStringLiteral("trash/z"));
    tree.File(QStringLiteral("trash/z/w.md"), "# Beside it\n");
    QCOMPARE(notes::PlanDeleteForever(tree.snapshot, QStringLiteral("trash/z.md")).steps,
             QList<Step>{S(StepKind::Delete, QString(), QStringLiteral("trash/z.md"))});

    const QString deep = QStringLiteral("notes/20261012-221430-0002.md");
    tree.File(deep, "# Deep\n");
    tree.Dir(QStringLiteral("notes/20261012-221430-0002"));
    tree.Dir(QStringLiteral("notes/20261012-221430-0002/sub"));
    tree.File(QStringLiteral("notes/20261012-221430-0002/sub/y.md"), "# Further in\n");
    QVERIFY(!notes::DirGoesWithNote(tree.snapshot, deep));
    const QList<Item> items = tree.Items();
    QVERIFY(!Find(items, deep).dir);
    QCOMPARE(Find(items, QStringLiteral("notes/20261012-221430-0002")).kind, ItemKind::Imported);
    QCOMPARE(notes::PlanTrash(tree.snapshot, deep, When()).steps,
             QList<Step>{S(StepKind::Rename, deep, QStringLiteral("trash/20261012-221430-0002.md"))});
    tree.File(QStringLiteral("trash/q.md"), "# Trashed\n");
    tree.Dir(QStringLiteral("trash/q"));
    tree.Dir(QStringLiteral("trash/q/sub"));
    tree.File(QStringLiteral("trash/q/sub/r.md"), "# Further in\n");
    QCOMPARE(notes::PlanDeleteForever(tree.snapshot, QStringLiteral("trash/q.md")).steps,
             QList<Step>{S(StepKind::Delete, QString(), QStringLiteral("trash/q.md"))});

    Tree back;
    back.File(QStringLiteral("trash/x.md"), "# Trashed\n");
    back.Dir(QStringLiteral("notes/x"));
    back.File(QStringLiteral("notes/x/y.md"), "# Inside\n");
    QCOMPARE(notes::PlanRestore(back.snapshot, QStringLiteral("trash/x.md")).steps,
             QList<Step>{S(StepKind::Rename, QStringLiteral("trash/x.md"), QStringLiteral("notes/x.md"))});
}

void NotesTreeTest::PlanRestore() {
    Tree tree;
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1"));
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/.haoma-notes-folder"), "name=A\n");
    const QString note = QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e.md");
    tree.File(note, "# N\n");
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e"));
    tree.File(QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e/.note-meta"), "trashed=x\n");
    const notes::Plan plan = notes::PlanRestore(tree.snapshot, note);
    QVERIFY(plan.error.isEmpty());
    QCOMPARE(plan.steps,
             (QList<Step>{
                 S(StepKind::MakeFolder, QStringLiteral("trash/20261012-221501-b7c1/.haoma-notes-folder"), kFolder),
                 S(StepKind::Rename, note, kFolder + QStringLiteral("/20261013-080102-0c4e.md")),
                 S(StepKind::Rename, QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e"),
                   kFolder + QStringLiteral("/20261013-080102-0c4e")),
                 S(StepKind::ClearTrashed, QString(), kFolder + QStringLiteral("/20261013-080102-0c4e/.note-meta")),
                 S(StepKind::PruneEmptyParent, QString(), QStringLiteral("trash/20261012-221501-b7c1")),
             }));
}

void NotesTreeTest::PlanRestoreToATakenPath() {
    Tree tree;
    tree.File(QStringLiteral("trash/20261012-221430-a3f9.md"), "# Old\n");
    tree.Dir(QStringLiteral("trash/20261012-221430-a3f9"));
    tree.File(kNote, "# New\n");
    const notes::Plan plan = notes::PlanRestore(tree.snapshot, QStringLiteral("trash/20261012-221430-a3f9.md"));
    QCOMPARE(plan.steps, (QList<Step>{
                             S(StepKind::CopyUnderNewId, QStringLiteral("trash/20261012-221430-a3f9.md"),
                               QStringLiteral("notes")),
                             S(StepKind::RemoveTree, QString(), QStringLiteral("trash/20261012-221430-a3f9.md")),
                             S(StepKind::RemoveTree, QString(), QStringLiteral("trash/20261012-221430-a3f9")),
                         }));
}

void NotesTreeTest::PlanDeleteForever() {
    Tree tree;
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1"));
    const QString note = QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e.md");
    tree.File(note, "# N\n");
    tree.Dir(QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e"));
    const notes::Plan plan = notes::PlanDeleteForever(tree.snapshot, note);
    QCOMPARE(plan.steps, (QList<Step>{
                             S(StepKind::Delete, QString(), note),
                             S(StepKind::Delete, QString(), QStringLiteral("trash/20261012-221501-b7c1/20261013-080102-0c4e")),
                             S(StepKind::PruneEmptyParent, QString(), QStringLiteral("trash/20261012-221501-b7c1")),
                         }));
    QCOMPARE(notes::PlanDeleteForever(tree.snapshot, kNote).error, QStringLiteral("not_found"));
}

QTEST_GUILESS_MAIN(NotesTreeTest)
#include "notes_tree_test.moc"
