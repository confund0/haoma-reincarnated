
#include "test/notes_disk_rig.h"

#include <unistd.h>

#include "src/core/store.h"

namespace notes_disk_rig {

void NotesDiskTest::PrepareMakesBothFolders() {
    Rig rig;
    QVERIFY(QFileInfo(rig.Abs(QStringLiteral("notes"))).isDir());
    QVERIFY(QFileInfo(rig.Abs(QStringLiteral("trash"))).isDir());
    const QJsonObject reply = rig.Do(disk::kScan);
    QVERIFY(Ok(reply));
    QVERIFY(reply.value(QStringLiteral("changed")).toBool());
    QCOMPARE(ItemAt(reply, QStringLiteral("notes")).value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
    QVERIFY(!rig.Do(disk::kScan).value(QStringLiteral("changed")).toBool());
}

void NotesDiskTest::ScanNeverWrites() {
    Rig rig;
    rig.Put(kNote, "# No directory\n");
    rig.Put(QStringLiteral("notes/shopping.md"), "milk\n");
    rig.MakeDir(kFolder);
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001.md"), "# In a folder with no marker\n");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001/.note-meta"), "");
    const QMap<QString, QByteArray> before = rig.Listing();
    const QJsonObject reply = rig.Do(disk::kScan);
    QVERIFY(Ok(reply));
    QCOMPARE(rig.Listing(), before);
    QVERIFY(!ItemAt(reply, kNote).value(QStringLiteral("dir")).toBool());
}

void NotesDiskTest::BrokenTrees() {
    Rig rig;
    rig.Put(QStringLiteral("notes/.DS_Store"), "x");
    rig.MakeDir(QStringLiteral("notes/.obsidian"));
    rig.Put(QStringLiteral("notes/.obsidian/app.json"), "{}");
    QVERIFY(QFile::link(rig.Abs(QStringLiteral("notes/shopping.md")), rig.Abs(QStringLiteral("notes/link.md"))));
    rig.Put(QStringLiteral("notes/manual.pdf"), "pdf");
    rig.Put(QStringLiteral("notes/shopping.md"), "milk\n");
    rig.Put(QStringLiteral("notes/shopping/shopping.md"), "# Folder note\n");
    const QJsonObject scan = rig.Do(disk::kScan);
    const QJsonObject garbage = scan.value(QStringLiteral("garbage")).toObject();
    QCOMPARE(garbage.value(QStringLiteral("hidden")).toInteger(), 2);
    QCOMPARE(garbage.value(QStringLiteral("symlink")).toInteger(), 1);
    QVERIFY(ItemAt(scan, QStringLiteral("notes/.DS_Store")).isEmpty());
    QVERIFY(ItemAt(scan, QStringLiteral("notes/link.md")).isEmpty());
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/manual.pdf")).value(QStringLiteral("kind")).toString(),
             QStringLiteral("imported"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/shopping")).value(QStringLiteral("kind")).toString(),
             QStringLiteral("imported"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/shopping/shopping.md")).value(QStringLiteral("kind")).toString(),
             QStringLiteral("imported"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/manual.pdf")).value(QStringLiteral("name")).toString(),
             QStringLiteral("manual.pdf"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/shopping")).value(QStringLiteral("name")).toString(),
             QStringLiteral("shopping"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/shopping.md")).value(QStringLiteral("name")).toString(),
             QStringLiteral("shopping.md"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/shopping.md")).value(QStringLiteral("title")).toString(),
             QStringLiteral("milk"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/manual.pdf")).value(QStringLiteral("opens")), QJsonValue(false));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/shopping")).value(QStringLiteral("opens")), QJsonValue(false));
    QVERIFY(!ItemAt(scan, QStringLiteral("notes/shopping.md")).contains(QStringLiteral("opens")));
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(QStringLiteral("notes/shopping.md")));
    QVERIFY(Ok(open));
    QVERIFY(!open.contains(QStringLiteral("items")));
    QVERIFY(!rig.Has(QStringLiteral("notes/shopping/.note-meta")));
    QCOMPARE(Error(rig.Do(disk::kOpenNote, Path(QStringLiteral("notes/manual.pdf")))), Word(disk::kCodeReadOnly));
}

void NotesDiskTest::LostMarker() {
    Rig rig;
    rig.MakeDir(kFolder);
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001.md"), "# Kept\n");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001/.note-meta"), "");
    rig.MakeDir(kOther);
    rig.Put(kOther + QStringLiteral("/readme.txt"), "x");
    const QJsonObject scan = rig.Do(disk::kScan);
    QCOMPARE(ItemAt(scan, kFolder).value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
    QCOMPARE(ItemAt(scan, kOther).value(QStringLiteral("kind")).toString(), QStringLiteral("imported"));
    QVERIFY(Ok(rig.Do(disk::kRenameFolder, {{QStringLiteral("key"), kFolder}, {QStringLiteral("name"), QStringLiteral("Found")}})));
    QCOMPARE(rig.Get(kFolder + QStringLiteral("/.haoma-notes-folder")), QByteArray("name=Found\n"));
}

void NotesDiskTest::LostNoteDirectory() {
    Rig rig;
    rig.Put(kNote, "# Lost\n");
    QVERIFY(!ItemAt(rig.Do(disk::kScan), kNote).value(QStringLiteral("dir")).toBool());
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QVERIFY(!open.value(QStringLiteral("read_only")).toBool());
    QVERIFY(ItemAt(open, kNote).value(QStringLiteral("dir")).toBool());
    QCOMPARE(rig.Get(kNoteDir + QStringLiteral("/.note-meta")), QByteArray("created=20261001-080000\n"));
    QVERIFY(!rig.Do(disk::kOpenNote, Path(kNote)).contains(QStringLiteral("items")));
    QVERIFY(QFile::remove(rig.Abs(kNoteDir + QStringLiteral("/.note-meta"))));
    QVERIFY(rig.Do(disk::kScan).value(QStringLiteral("changed")).toBool());
    QVERIFY(rig.Do(disk::kOpenNote, Path(kNote)).contains(QStringLiteral("items")));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/.note-meta")));
}

void NotesDiskTest::ImportedNoteGetsItsDirectoryWhenOpened() {
    Rig rig;
    rig.Put(QStringLiteral("notes/shopping.md"), "milk\n");
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(QStringLiteral("notes/shopping.md")));
    QVERIFY(Ok(open));
    const QJsonObject item = ItemAt(open, QStringLiteral("notes/shopping.md"));
    QCOMPARE(item.value(QStringLiteral("kind")).toString(), QStringLiteral("imported"));
    QVERIFY(item.value(QStringLiteral("dir")).toBool());
    QVERIFY(notes::ParseTimeWord(notes::Ini::Parse(rig.Get(QStringLiteral("notes/shopping/.note-meta")))
                                     .Value(notes::kKeyCreated))
                .has_value());
}

void NotesDiskTest::SameIdInTwoPlaces() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.PutFolder(kFolder, "Copy");
    rig.PutNote(kFolder);
    const QJsonObject scan = rig.Do(disk::kScan);
    QCOMPARE(ItemAt(scan, kNote).value(QStringLiteral("kind")).toString(), QStringLiteral("note"));
    QCOMPARE(ItemAt(scan, kFolder + QStringLiteral("/20261001-080000-a3f9.md")).value(QStringLiteral("kind")).toString(),
             QStringLiteral("note"));
    QVERIFY(ItemAt(scan, kFolder + QStringLiteral("/20261001-080000-a3f9.md")).value(QStringLiteral("dir")).toBool());
}

void NotesDiskTest::EncodingsAreKept() {
    const QString text = QStringLiteral("# Plän\nline\n");
    QByteArray crlf = text.toUtf8();
    crlf.replace("\n", "\r\n");
    struct Case {
        QByteArray bytes;
        notes::Encoding encoding;
        bool crlf;
    };
    const QList<Case> cases{
        {text.toUtf8(), notes::Encoding::Utf8, false},
        {QByteArray("\xEF\xBB\xBF") + text.toUtf8(), notes::Encoding::Utf8Bom, false},
        {notes::Encode(text, notes::Encoding::Utf16Le, false), notes::Encoding::Utf16Le, false},
        {notes::Encode(text, notes::Encoding::Utf16Be, false), notes::Encoding::Utf16Be, false},
        {crlf, notes::Encoding::Utf8, true},
    };
    for (const Case& c : cases) {
        Rig rig;
        rig.Put(kNote, c.bytes);
        rig.Do(disk::kScan);
        const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
        QVERIFY(!open.value(QStringLiteral("read_only")).toBool());
        QCOMPARE(Text(open), text);
        const QString saved = QStringLiteral("# Plän\nline\nmore\n");
        const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote},
                                                          {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                          {QStringLiteral("revision"), 1},
                                                          {QStringLiteral("text"), saved}});
        QVERIFY2(Ok(save), qPrintable(Error(save)));
        QCOMPARE(save.value(QStringLiteral("revision")).toInt(), 1);
        QCOMPARE(rig.Get(kNote), notes::Encode(saved, c.encoding, c.crlf));
    }
}

void NotesDiskTest::ReadOnlyIsNeverWritten() {
    for (const QByteArray& bytes : {QByteArray("caf\xE9 au lait\n"), QByteArray::fromHex("6100620a"),
                                    QByteArray::fromHex("fffe000061000000"), QByteArray("\xC3\x28\n")}) {
        Rig rig;
        rig.Put(kNote, bytes);
        rig.Do(disk::kScan);
        const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
        QVERIFY(Ok(open));
        QVERIFY(open.value(QStringLiteral("read_only")).toBool());
        QCOMPARE(open.value(QStringLiteral("reason")).toString(), Word(disk::kReasonEncoding));
        QVERIFY(!rig.Has(kNoteDir));
        const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote},
                                                          {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                          {QStringLiteral("text"), QStringLiteral("x")}});
        QCOMPARE(Error(save), Word(disk::kCodeReadOnly));
        QCOMPARE(rig.Get(kNote), bytes);
    }
}

void NotesDiskTest::FourMiBCapAtItsEdge() {
    Rig rig;
    QByteArray edge(notes::kEditableBytes, 'a');
    rig.Put(kNote, edge);
    rig.Put(QStringLiteral("notes/20261001-080000-0002.md"), edge + 'a');
    rig.Do(disk::kScan);
    QVERIFY(!rig.Do(disk::kOpenNote, Path(kNote)).value(QStringLiteral("read_only")).toBool());
    const QJsonObject over = rig.Do(disk::kOpenNote, Path(QStringLiteral("notes/20261001-080000-0002.md")));
    QVERIFY(over.value(QStringLiteral("read_only")).toBool());
    QCOMPARE(over.value(QStringLiteral("reason")).toString(), Word(disk::kReasonTooLarge));
}

void NotesDiskTest::TitleFromTheFirstFourKiB() {
    Rig rig;
    QByteArray late(notes::kTitleBytes, ' ');
    late.append("\n# Too late\n");
    rig.Put(kNote, late);
    rig.Put(QStringLiteral("notes/20261001-080000-0002.md"), "\n\n# Early\n");
    const QJsonObject scan = rig.Do(disk::kScan);
    QCOMPARE(ItemAt(scan, kNote).value(QStringLiteral("title")).toString(), QStringLiteral("Untitled"));
    QCOMPARE(ItemAt(scan, QStringLiteral("notes/20261001-080000-0002.md")).value(QStringLiteral("title")).toString(),
             QStringLiteral("Early"));
}

void NotesDiskTest::SaveAfterAMove() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.PutFolder(kFolder, "Target");
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(rig.Do(disk::kMove, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), kFolder}})));
    const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote},
                                                      {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                      {QStringLiteral("text"), QStringLiteral("# Lost save\n")}});
    QCOMPARE(Error(save), Word(disk::kCodeNotFound));
    QVERIFY(!rig.Has(kNote));
    QVERIFY(rig.Has(kFolder + QStringLiteral("/20261001-080000-a3f9/photo.jpg")));
}

void NotesDiskTest::SaveOverAChangeOnDisk() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote},
                                          {QStringLiteral("revision"), 1},
                                          {QStringLiteral("text"), QStringLiteral("# Mine\n")}})));
    rig.Put(kNote, "# Changed by hand\n");
    const QJsonObject save =
        rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote},
                                 {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                 {QStringLiteral("revision"), 2},
                                 {QStringLiteral("text"), QStringLiteral("# Mine\n![](20261001-080000-a3f9/photo.jpg)\n")}});
    QVERIFY(!Ok(save));
    QCOMPARE(Error(save), Word(disk::kCodeChanged));
    QVERIFY(!save.contains(QStringLiteral("copy")));
    QCOMPARE(rig.Get(kNote), QByteArray("# Changed by hand\n"));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261012-221430-0001.md")));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/.draft")));
}

void NotesDiskTest::DraftThatDiffersFromAnOlderNote() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QJsonObject draft = rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("revision"), 3},
                                                         {QStringLiteral("text"), QStringLiteral("# Unsaved\n")}});
    QVERIFY(ItemAt(draft, kNote).value(QStringLiteral("draft")).toBool());
    QCOMPARE(notes::ReadDraft(rig.Get(kNoteDir + QStringLiteral("/.draft"))).revision, qint64{3});
    rig.Put(kNote, "# Newer by hand\n");
    QFile note(rig.Abs(kNote));
    QVERIFY(note.open(QIODevice::ReadWrite));
    QVERIFY(note.setFileTime(When().addSecs(kLater), QFileDevice::FileModificationTime));
    note.close();
    QVERIFY(ItemAt(rig.Do(disk::kScan), kNote).value(QStringLiteral("draft")).toBool());
    rig.Put(kNoteDir + QStringLiteral("/.draft"), "revision=4\nhash=\ntime=\n\n# Newer by hand\n");
    QVERIFY(!ItemAt(rig.Do(disk::kScan), kNote).value(QStringLiteral("draft")).toBool());
    QVERIFY(Ok(rig.Do(disk::kDiscardDraft, Path(kNote))));
    QVERIFY(!rig.Has(kNoteDir + QStringLiteral("/.draft")));
}

void NotesDiskTest::WriteDraftWritesTheHeaderLines() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote},
                                          {QStringLiteral("revision"), 5},
                                          {QStringLiteral("hash"), QStringLiteral("abc123")},
                                          {QStringLiteral("text"), QStringLiteral("# Unsaved\n")}})));
    const notes::Draft draft = notes::ReadDraft(rig.Get(kNoteDir + QStringLiteral("/.draft")));
    QCOMPARE(draft.revision, qint64{5});
    QCOMPARE(draft.hash, QStringLiteral("abc123"));
    QCOMPARE(draft.time.value_or(QDateTime()), rig.now);
    QCOMPARE(draft.text, QStringLiteral("# Unsaved\n"));
}

void NotesDiskTest::WriteDraftOfTheNotesOwnTextWritesNothing() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QString ownText = QStringLiteral("# Crash me\n![](20261001-080000-a3f9/photo.jpg)\n");
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote},
                                          {QStringLiteral("revision"), 1},
                                          {QStringLiteral("text"), QStringLiteral("# Unsaved\n")}})));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/.draft")));
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote},
                                          {QStringLiteral("revision"), 2},
                                          {QStringLiteral("text"), ownText}})));
    QVERIFY(!rig.Has(kNoteDir + QStringLiteral("/.draft")));
}

void NotesDiskTest::WriteDraftUnderTrashWrites() {
    Rig rig;
    rig.PutNote(QStringLiteral("trash"));
    rig.Do(disk::kScan);
    const QString trashNote = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QString trashNoteDir = QStringLiteral("trash/20261001-080000-a3f9");
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), trashNote},
                                          {QStringLiteral("revision"), 1},
                                          {QStringLiteral("hash"), QStringLiteral("abc123")},
                                          {QStringLiteral("text"), QStringLiteral("# Unsaved\n")}})));
    const notes::Draft draft = notes::ReadDraft(rig.Get(trashNoteDir + QStringLiteral("/.draft")));
    QCOMPARE(draft.text, QStringLiteral("# Unsaved\n"));
}

void NotesDiskTest::DiscardDraftUnderTrashDeletes() {
    Rig rig;
    rig.PutNote(QStringLiteral("trash"));
    rig.Do(disk::kScan);
    const QString trashNote = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QString trashNoteDir = QStringLiteral("trash/20261001-080000-a3f9");
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), trashNote},
                                          {QStringLiteral("revision"), 1},
                                          {QStringLiteral("text"), QStringLiteral("# Unsaved\n")}})));
    QVERIFY(rig.Has(trashNoteDir + QStringLiteral("/.draft")));
    QVERIFY(Ok(rig.Do(disk::kDiscardDraft, Path(trashNote))));
    QVERIFY(!rig.Has(trashNoteDir + QStringLiteral("/.draft")));
}

void NotesDiskTest::OpenDeletesAnEqualDraft() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QString ownText = QStringLiteral("# Crash me\n![](20261001-080000-a3f9/photo.jpg)\n");
    rig.Put(kNoteDir + QStringLiteral("/.draft"), notes::WriteDraft({1, QStringLiteral("x"), {}, ownText}));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/.draft")));
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QVERIFY(!open.contains(QStringLiteral("draft")));
    QVERIFY(!rig.Has(kNoteDir + QStringLiteral("/.draft")));
}

void NotesDiskTest::OpenCarriesADifferingDraft() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    rig.Put(kNoteDir + QStringLiteral("/.draft"),
            notes::WriteDraft({2, QStringLiteral("draft-hash"), When().addSecs(kLater), QStringLiteral("# Unsaved\n")}));
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    const QJsonObject draft = open.value(QStringLiteral("draft")).toObject();
    QCOMPARE(draft.value(QStringLiteral("text")).toString(), QStringLiteral("# Unsaved\n"));
    QCOMPARE(draft.value(QStringLiteral("revision")).toInteger(), qint64{2});
    QCOMPARE(draft.value(QStringLiteral("hash")).toString(), QStringLiteral("draft-hash"));
    QCOMPARE(draft.value(QStringLiteral("time")).toString(), When().addSecs(kLater).toUTC().toString(Qt::ISODate));

    Rig rig2;
    rig2.PutNote(QStringLiteral("notes"));
    rig2.Do(disk::kScan);
    rig2.Put(kNoteDir + QStringLiteral("/.draft"), notes::WriteDraft({3, {}, {}, QStringLiteral("# No hash\n")}));
    QFile draftFile(rig2.Abs(kNoteDir + QStringLiteral("/.draft")));
    QVERIFY(draftFile.open(QIODevice::ReadWrite));
    QVERIFY(draftFile.setFileTime(When().addSecs(kLater), QFileDevice::FileModificationTime));
    draftFile.close();
    const QJsonObject open2 = rig2.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open2));
    const QJsonObject draft2 = open2.value(QStringLiteral("draft")).toObject();
    QCOMPARE(draft2.value(QStringLiteral("hash")).toString(), open2.value(QStringLiteral("hash")).toString());
    QCOMPARE(draft2.value(QStringLiteral("time")).toString(), When().addSecs(kLater).toUTC().toString(Qt::ISODate));
}

void NotesDiskTest::OpenWithAFileAtTheNoteDirectory() {
    Rig rig;
    rig.Put(kNote, "# No directory\n");
    rig.Put(kNoteDir, "a file, not a directory");
    rig.Do(disk::kScan);
    const QMap<QString, QByteArray> before = rig.Listing();
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QVERIFY(open.value(QStringLiteral("read_only")).toBool());
    QCOMPARE(open.value(QStringLiteral("reason")).toString(), Word(disk::kReasonNoDirectory));
    QCOMPARE(rig.Listing(), before);
}

void NotesDiskTest::OpenWithADirectoryHoldingAnMdFile() {
    Rig rig;
    rig.Put(kNote, "# No directory\n");
    rig.Put(kNoteDir + QStringLiteral("/other.md"), "# Someone else's note\n");
    rig.Do(disk::kScan);
    const QMap<QString, QByteArray> before = rig.Listing();
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QVERIFY(open.value(QStringLiteral("read_only")).toBool());
    QCOMPARE(open.value(QStringLiteral("reason")).toString(), Word(disk::kReasonNoDirectory));
    QCOMPARE(rig.Listing(), before);
}

void NotesDiskTest::TooLargeNoteWithADraftCarriesNoDraft() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/.draft"), notes::WriteDraft({1, {}, {}, QStringLiteral("# Unsaved\n")}));
    rig.Put(kNote, QByteArray(notes::kEditableBytes + 1, 'a'));
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QVERIFY(open.value(QStringLiteral("read_only")).toBool());
    QCOMPARE(open.value(QStringLiteral("reason")).toString(), Word(disk::kReasonTooLarge));
    QVERIFY(!open.contains(QStringLiteral("draft")));
}

void NotesDiskTest::OpenNoteCarriesModifiedTime() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    rig.Do(disk::kScan);
    const QDateTime wantPlain = QFileInfo(rig.Abs(kNote)).lastModified(QTimeZone::UTC);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QCOMPARE(open.value(QStringLiteral("modified")).toString(), wantPlain.toUTC().toString(Qt::ISODate));

    rig.Put(kNote, QByteArray(notes::kEditableBytes + 1, 'a'));
    rig.Do(disk::kScan);
    const QDateTime wantLarge = QFileInfo(rig.Abs(kNote)).lastModified(QTimeZone::UTC);
    const QJsonObject readOnlyOpen = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(readOnlyOpen));
    QVERIFY(readOnlyOpen.value(QStringLiteral("read_only")).toBool());
    QCOMPARE(readOnlyOpen.value(QStringLiteral("modified")).toString(), wantLarge.toUTC().toString(Qt::ISODate));
}

void NotesDiskTest::SaveReplyCarriesModified() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    QFile stale(rig.Abs(kNote));
    QVERIFY(stale.open(QIODevice::ReadOnly));
    QVERIFY(stale.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-3600), QFileDevice::FileModificationTime));
    stale.close();
    const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), QString(kNote)},
                                                       {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                       {QStringLiteral("text"), QStringLiteral("# Edited\n")}});
    QVERIFY2(Ok(save), qPrintable(Error(save)));
    const QDateTime want = QFileInfo(rig.Abs(kNote)).lastModified(QTimeZone::UTC);
    const QDateTime got = QDateTime::fromString(save.value(QStringLiteral("modified")).toString(), Qt::ISODate);
    QVERIFY(got.isValid());
    QCOMPARE(got.toUTC().toString(Qt::ISODate), want.toUTC().toString(Qt::ISODate));
    QVERIFY(got.toUTC().secsTo(QDateTime::currentDateTimeUtc()) < 10);
}

void NotesDiskTest::ReadNoteMatchesAnOpen() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    const QJsonObject read = rig.Do(disk::kReadNote, Path(kNote));
    QVERIFY(Ok(read));
    QCOMPARE(read.value(QStringLiteral("key")).toString(), open.value(QStringLiteral("key")).toString());
    QCOMPARE(read.value(QStringLiteral("hash")).toString(), open.value(QStringLiteral("hash")).toString());
    QCOMPARE(read.value(QStringLiteral("modified")).toString(), open.value(QStringLiteral("modified")).toString());
    QCOMPARE(read.value(QStringLiteral("text")).toString(), open.value(QStringLiteral("text")).toString());
    QVERIFY(!read.contains(QStringLiteral("items")));
}

void NotesDiskTest::ReadNoteNeverMakesTheDirectory() {
    Rig rig;
    rig.Put(kNote, "# No directory\n");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kReadNote, Path(kNote))));
    QVERIFY(!rig.Has(kNoteDir));

    Rig rig2;
    rig2.PutNote(QStringLiteral("notes"));
    rig2.Do(disk::kScan);
    rig2.Put(kNoteDir + QStringLiteral("/.draft"),
             notes::WriteDraft({1, QStringLiteral("x"), {}, QStringLiteral("# Unsaved\n")}));
    const QByteArray before = rig2.Get(kNoteDir + QStringLiteral("/.draft"));
    QVERIFY(Ok(rig2.Do(disk::kReadNote, Path(kNote))));
    QCOMPARE(rig2.Get(kNoteDir + QStringLiteral("/.draft")), before);
}

void NotesDiskTest::ReadNoteOfAMissingKeyIsNotFound() {
    Rig rig;
    rig.Do(disk::kScan);
    QCOMPARE(Error(rig.Do(disk::kReadNote, Path(kNote))), Word(disk::kCodeNotFound));
}

void NotesDiskTest::ReadNoteOverTheCapIsTooLarge() {
    constexpr qint64 kSmallCap = 8;
    Rig rig(kSmallCap);
    rig.Put(kNote, "# Too much text for the cap\n");
    rig.Do(disk::kScan);
    QCOMPARE(Error(rig.Do(disk::kReadNote, Path(kNote))), Word(disk::kCodeTooLarge));
}

void NotesDiskTest::ReadNoteReadsFromTrash() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    const QString trashed = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QJsonObject read = rig.Do(disk::kReadNote, Path(trashed));
    QVERIFY2(Ok(read), qPrintable(Error(read)));
    QCOMPARE(read.value(QStringLiteral("text")).toString(),
             QStringLiteral("# Crash me\n![](20261001-080000-a3f9/photo.jpg)\n"));
}

void NotesDiskTest::SearchNotesMatchesTheTitle() {
    Rig rig;
    rig.Put(kNote, "# Meeting notes\nagenda\n");
    rig.Put(kOther, "# Shopping list\nmilk\n");
    rig.Do(disk::kScan);
    const QJsonObject search = rig.Do(disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("meet")}});
    QVERIFY2(Ok(search), qPrintable(Error(search)));
    const QJsonArray keys = search.value(QStringLiteral("keys")).toArray();
    QCOMPARE(keys.size(), 1);
    QCOMPARE(keys[0].toString(), QString(kNote));
}

void NotesDiskTest::SearchNotesMatchesTheBody() {
    Rig rig;
    rig.Put(kNote, "# Plain\nthe quarterly Roadmap\n");
    rig.Put(kOther, "# Other\nnothing in common\n");
    rig.Do(disk::kScan);
    const QJsonObject search = rig.Do(disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("ROADmap")}});
    QVERIFY2(Ok(search), qPrintable(Error(search)));
    const QJsonArray keys = search.value(QStringLiteral("keys")).toArray();
    QCOMPARE(keys.size(), 1);
    QCOMPARE(keys[0].toString(), QString(kNote));
}

void NotesDiskTest::SearchNotesNeverMatchesTheTrash() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QJsonObject before = rig.Do(disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("crash")}});
    QVERIFY2(Ok(before), qPrintable(Error(before)));
    QCOMPARE(before.value(QStringLiteral("keys")).toArray().size(), 1);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    const QJsonObject search = rig.Do(disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("crash")}});
    QVERIFY2(Ok(search), qPrintable(Error(search)));
    QVERIFY(search.value(QStringLiteral("keys")).toArray().isEmpty());
}

void NotesDiskTest::SearchNotesSkipsAnImportedFileThatDoesNotOpen() {
    Rig rig;
    rig.Put(QStringLiteral("notes/photo.pdf"), "%PDF-1.4\nnot text\n");
    rig.Do(disk::kScan);
    const QJsonObject search = rig.Do(disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("pdf")}});
    QVERIFY2(Ok(search), qPrintable(Error(search)));
    QVERIFY(search.value(QStringLiteral("keys")).toArray().isEmpty());
}

void NotesDiskTest::SearchNotesEmptyQueryMatchesNothing() {
    Rig rig;
    rig.Put(kNote, "# Plain\ntext\n");
    rig.Do(disk::kScan);
    const QJsonObject search = rig.Do(disk::kSearchNotes, {{QStringLiteral("query"), QString()}});
    QVERIFY2(Ok(search), qPrintable(Error(search)));
    QVERIFY(search.value(QStringLiteral("keys")).toArray().isEmpty());
}

void NotesDiskTest::ScanCarriesEditedForAChangeOutside() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    const QJsonObject first = rig.Do(disk::kScan);
    QVERIFY(Ok(first));
    QVERIFY(first.value(QStringLiteral("edited")).toArray().isEmpty());

    rig.Put(kNote, "# Changed by hand, a different size\n");
    rig.Put(kOther, "# A new note\n");
    const QJsonObject scan = rig.Do(disk::kScan);
    QVERIFY(Ok(scan));
    QVERIFY(scan.value(QStringLiteral("changed")).toBool());
    const QJsonArray edited = scan.value(QStringLiteral("edited")).toArray();
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited.at(0).toString(), QString(kNote));
}

void NotesDiskTest::ScanOmitsEditedForTheAppsOwnSave() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY(Ok(open));
    const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), QString(kNote)},
                                                       {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                       {QStringLiteral("text"), QStringLiteral("# Saved by the app\n")}});
    QVERIFY2(Ok(save), qPrintable(Error(save)));
    const QJsonObject scan = rig.Do(disk::kScan);
    if (scan.value(QStringLiteral("changed")).toBool()) {
        const QJsonArray edited = scan.value(QStringLiteral("edited")).toArray();
        QVERIFY(!edited.toVariantList().contains(QVariant(QString(kNote))));
    }
}

void NotesDiskTest::MoveCarriesEditedForAChangeOutsideBeforeTheMove() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    rig.PutFolder(kFolder, "Target");
    QVERIFY(Ok(rig.Do(disk::kScan)));
    rig.Put(kNote, "# Changed by hand, a different size\n");
    QVERIFY(Ok(rig.Do(disk::kMove, {{QStringLiteral("key"), QString(kNote)}, {QStringLiteral("to"), QString(kFolder)}})));
    const QString moved = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    const QJsonObject scan = rig.Do(disk::kScan);
    QVERIFY(Ok(scan));
    const QJsonArray edited = scan.value(QStringLiteral("edited")).toArray();
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited.at(0).toString(), moved);
}

void NotesDiskTest::MoveCarriesEditedForAFolderMovedWithAChangedNoteInside() {
    Rig rig;
    const QString inner = kFolder + QStringLiteral("/20261002-000000-0001.md");
    const QString dest = QStringLiteral("notes/20261001-110000-0d5f");
    rig.PutFolder(kFolder, "Groceries");
    rig.Put(inner, "# One\n");
    rig.PutFolder(dest, "Target");
    QVERIFY(Ok(rig.Do(disk::kScan)));
    rig.Put(inner, "# One, changed outside, a different size\n");
    QVERIFY(Ok(rig.Do(disk::kMove, {{QStringLiteral("key"), QString(kFolder)}, {QStringLiteral("to"), dest}})));
    const QString moved = dest + QStringLiteral("/20261001-090000-b7c1/20261002-000000-0001.md");
    const QJsonObject scan = rig.Do(disk::kScan);
    QVERIFY(Ok(scan));
    const QJsonArray edited = scan.value(QStringLiteral("edited")).toArray();
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited.at(0).toString(), moved);
}

void NotesDiskTest::TrashCarriesEditedForAChangeOutsideBeforeTheTrash() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    QVERIFY(Ok(rig.Do(disk::kScan)));
    rig.Put(kNote, "# Changed by hand, a different size\n");
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    const QString trashed = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QJsonObject scan = rig.Do(disk::kScan);
    QVERIFY(Ok(scan));
    const QJsonArray edited = scan.value(QStringLiteral("edited")).toArray();
    QCOMPARE(edited.size(), 1);
    QCOMPARE(edited.at(0).toString(), trashed);
}

void NotesDiskTest::MoveOmitsEditedForANoteNotChangedOutside() {
    Rig rig;
    rig.Put(kNote, "# Plain\n");
    rig.PutFolder(kFolder, "Target");
    QVERIFY(Ok(rig.Do(disk::kScan)));
    QVERIFY(Ok(rig.Do(disk::kMove, {{QStringLiteral("key"), QString(kNote)}, {QStringLiteral("to"), QString(kFolder)}})));
    const QString moved = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    const QJsonObject scan = rig.Do(disk::kScan);
    QVERIFY(Ok(scan));
    if (scan.value(QStringLiteral("changed")).toBool()) {
        const QJsonArray edited = scan.value(QStringLiteral("edited")).toArray();
        QVERIFY(!edited.toVariantList().contains(QVariant(moved)));
    }
}

void NotesDiskTest::RestoreToATakenPath() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    QVERIFY(rig.Has(QStringLiteral("trash/20261001-080000-a3f9/photo.jpg")));
    rig.Put(kNote, "# Someone else\n");
    rig.Do(disk::kScan);
    const QJsonObject restore = rig.Do(disk::kRestore, Path(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QVERIFY2(Ok(restore), qPrintable(Error(restore)));
    const QString copy = QStringLiteral("notes/20261012-221430-0001.md");
    QCOMPARE(rig.Get(copy), QByteArray("# Crash me\n![](20261012-221430-0001/photo.jpg)\n"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261012-221430-0001/photo.jpg")), QByteArray("photo bytes"));
    const notes::Ini meta = notes::Ini::Parse(rig.Get(QStringLiteral("notes/20261012-221430-0001/.note-meta")));
    QCOMPARE(meta.Value(notes::kKeyCreated), QStringLiteral("20261001-080000"));
    QVERIFY(!meta.Has(notes::kKeyTrashed));
    QCOMPARE(rig.Get(kNote), QByteArray("# Someone else\n"));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-080000-a3f9")));
    QCOMPARE(ItemAt(restore, copy).value(QStringLiteral("kind")).toString(), QStringLiteral("note"));
}

void NotesDiskTest::TrashIntoAFolderPartlyInTheTrash() {
    Rig rig;
    rig.PutFolder(kFolder, "Groceries");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001.md"), "# One\n");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001/.note-meta"), "");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0002.md"), "# Two\n");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0002/.note-meta"), "");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kFolder + QStringLiteral("/20261002-000000-0001.md")))));
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    QCOMPARE(rig.Get(trashFolder + QStringLiteral("/.haoma-notes-folder")), QByteArray("name=Groceries\n"));
    QCOMPARE(notes::Ini::Parse(rig.Get(trashFolder + QStringLiteral("/20261002-000000-0001/.note-meta")))
                 .Value(notes::kKeyTrashed),
             QStringLiteral("20261012-221430"));
    rig.now = When().addSecs(kLater);
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kFolder));
    QVERIFY2(Ok(trash), qPrintable(Error(trash)));
    QVERIFY(!rig.Has(kFolder));
    QCOMPARE(rig.Get(trashFolder + QStringLiteral("/20261002-000000-0002.md")), QByteArray("# Two\n"));
    QCOMPARE(notes::Ini::Parse(rig.Get(trashFolder + QStringLiteral("/.haoma-notes-folder"))).Value(notes::kKeyTrashed),
             QStringLiteral("20261012-231430"));
    QCOMPARE(notes::Ini::Parse(rig.Get(trashFolder + QStringLiteral("/20261002-000000-0001/.note-meta")))
                 .Value(notes::kKeyTrashed),
             QStringLiteral("20261012-221430"));
    QCOMPARE(ItemAt(trash, trashFolder).value(QStringLiteral("name")).toString(), QStringLiteral("Groceries"));
}

void NotesDiskTest::MoveUndoesTheFirstRenameWhenTheSecondFails() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.PutFolder(kFolder, "Target");
    rig.Do(disk::kScan);
    rig.Put(kFolder + QStringLiteral("/20261001-080000-a3f9/other.txt"), "in the way");
    const QJsonObject move = rig.Do(disk::kMove, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), kFolder}});
    QCOMPARE(Error(move), Word(disk::kCodeIo));
    QVERIFY(rig.Has(kNote));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/photo.jpg")));
    QVERIFY(!rig.Has(kFolder + QStringLiteral("/20261001-080000-a3f9.md")));
    QCOMPARE(rig.Get(kFolder + QStringLiteral("/20261001-080000-a3f9/other.txt")), QByteArray("in the way"));
}

void NotesDiskTest::FoldersRenameAndSort() {
    Rig rig;
    rig.Do(disk::kScan);
    const QJsonObject made = rig.Do(disk::kCreateFolder, {{QStringLiteral("parent"), QStringLiteral("notes")},
                                                          {QStringLiteral("name"), QStringLiteral("Groceries")}});
    QVERIFY(Ok(made));
    QVERIFY(!made.contains(QStringLiteral("key")));
    const QString folder = QStringLiteral("notes/20261012-221430-0001");
    QCOMPARE(ItemAt(made, folder).value(QStringLiteral("name")).toString(), QStringLiteral("Groceries"));
    rig.Put(folder + QStringLiteral("/.haoma-notes-folder"), "name=Groceries\ncolour=green\n");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kRenameFolder, {{QStringLiteral("key"), folder}, {QStringLiteral("name"), QStringLiteral("Food")}})));
    QVERIFY(Ok(rig.Do(disk::kSortFolder, {{QStringLiteral("key"), folder},
                                          {QStringLiteral("sortby"), QStringLiteral("size")},
                                          {QStringLiteral("order"), QStringLiteral("asc")}})));
    QCOMPARE(rig.Get(folder + QStringLiteral("/.haoma-notes-folder")),
             QByteArray("name=Food\ncolour=green\nsortby=size\norder=asc\n"));
    const QJsonObject root = rig.Do(disk::kSortFolder, {{QStringLiteral("key"), QStringLiteral("notes")},
                                                        {QStringLiteral("sortby"), QStringLiteral("name")},
                                                        {QStringLiteral("order"), QStringLiteral("desc")}});
    QCOMPARE(ItemAt(root, QStringLiteral("notes")).value(QStringLiteral("sortby")).toString(), QStringLiteral("name"));
    QCOMPARE(Error(rig.Do(disk::kRenameFolder, {{QStringLiteral("key"), QStringLiteral("notes")},
                                                {QStringLiteral("name"), QStringLiteral("x")}})),
             Word(disk::kCodeNotFound));
    const QJsonObject note = rig.Do(disk::kCreateNote, Path(folder + QStringLiteral("/20261012-221430-0002.md")));
    QVERIFY2(Ok(note), qPrintable(Error(note)));
    QCOMPARE(rig.Get(folder + QStringLiteral("/20261012-221430-0002.md")), QByteArray("# Untitled\n"));
    QCOMPARE(rig.Get(folder + QStringLiteral("/20261012-221430-0002/.note-meta")), QByteArray("created=20261012-221430\n"));
}

void NotesDiskTest::DuplicateRewritesLinks() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/.draft"), "revision=1\n# Unsaved\n");
    rig.Do(disk::kScan);
    const QString copy = QStringLiteral("notes/20261012-221430-0001.md");
    const auto duplicate = [&rig](const QString& to) {
        return rig.Do(disk::kDuplicate, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), to}});
    };
    QCOMPARE(Error(duplicate(kFolder + QStringLiteral("/20261012-221430-0009.md"))), Word(disk::kCodeNotFound));
    QCOMPARE(Error(duplicate(QStringLiteral("notes/copy.md"))), Word(disk::kCodeNotFound));
    QCOMPARE(Error(duplicate(QString(kNote))), Word(disk::kCodeTaken));
    rig.MakeDir(QStringLiteral("trash/20261012-221430-0007"));
    rig.Do(disk::kScan);
    QCOMPARE(Error(duplicate(QStringLiteral("notes/20261012-221430-0007.md"))), Word(disk::kCodeTaken));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261012-221430-0007.md")));
    const QJsonObject dup = duplicate(copy);
    QVERIFY(Ok(dup));
    QVERIFY(!dup.contains(QStringLiteral("key")));
    QCOMPARE(rig.Get(copy), QByteArray("# Crash me\n![](20261012-221430-0001/photo.jpg)\n"));
    QVERIFY(rig.Has(QStringLiteral("notes/20261012-221430-0001/photo.jpg")));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261012-221430-0001/.draft")));
    QCOMPARE(ItemAt(dup, copy).value(QStringLiteral("created")).toString(), QStringLiteral("20261001-080000"));
}

void NotesDiskTest::DuplicateRefusesADotPartOrTrash() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const auto duplicate = [&rig](const QString& to) {
        return rig.Do(disk::kDuplicate, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), to}});
    };
    const QString dotFolder = QStringLiteral("notes/.x/20261012-221430-0009.md");
    QCOMPARE(Error(duplicate(dotFolder)), Word(disk::kCodeNotFound));
    QVERIFY(!rig.Has(dotFolder));
    const QString dotId = QStringLiteral("notes/.20261012-221430-0009.md");
    QCOMPARE(Error(duplicate(dotId)), Word(disk::kCodeNotFound));
    QVERIFY(!rig.Has(dotId));
    const QString underTrash = QStringLiteral("trash/20261012-221430-0009.md");
    QCOMPARE(Error(duplicate(underTrash)), Word(disk::kCodeNotFound));
    QVERIFY(!rig.Has(underTrash));
    QCOMPARE(rig.Get(QString(kNote)), QByteArray("# Crash me\n![](20261001-080000-a3f9/photo.jpg)\n"));
}

void NotesDiskTest::DeleteForeverAndEmptyTrash() {
    Rig rig;
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    rig.Put(QStringLiteral("notes/20261003-000000-0001.md"), "# Other\n");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kFolder + QStringLiteral("/20261001-080000-a3f9.md")))));
    const QJsonObject gone = rig.Do(disk::kDeleteForever,
                                    Path(QStringLiteral("trash/20261001-090000-b7c1/20261001-080000-a3f9.md")));
    QVERIFY(Ok(gone));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-090000-b7c1")));
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(QStringLiteral("notes/20261003-000000-0001.md")))));
    rig.Put(QStringLiteral("trash/.DS_Store"), "x");
    QVERIFY(Ok(rig.Do(disk::kEmptyTrash)));
    QVERIFY(QDir(rig.Abs(QStringLiteral("trash"))).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    QCOMPARE(Error(rig.Do(disk::kDeleteForever, Path(kFolder))), Word(disk::kCodeNotFound));
}

void NotesDiskTest::WriteBack() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QCOMPARE(Error(rig.Do(disk::kWriteBack, {{QStringLiteral("key"), kNote},
                                             {QStringLiteral("text"), QStringLiteral("x")},
                                             {QStringLiteral("folders"), QJsonArray{}}})),
             Word(disk::kCodeTaken));
    QVERIFY(QFile::remove(rig.Abs(kNote)));
    rig.Do(disk::kScan);
    const QJsonObject back = rig.Do(disk::kWriteBack, {{QStringLiteral("key"), kNote},
                                                       {QStringLiteral("text"), QStringLiteral("# Back\n")},
                                                       {QStringLiteral("folders"), QJsonArray{}}});
    QVERIFY(Ok(back));
    QCOMPARE(rig.Get(kNote), QByteArray("# Back\n"));
    QVERIFY(ItemAt(back, kNote).value(QStringLiteral("dir")).toBool());
    QCOMPARE(Error(rig.Do(disk::kWriteBack, {{QStringLiteral("key"), QStringLiteral("notes/20261009-000000-0000/x.md")},
                                             {QStringLiteral("text"), QStringLiteral("x")},
                                             {QStringLiteral("folders"), QJsonArray{}}})),
             Word(disk::kCodeNotFound));
}

void NotesDiskTest::WriteBackMakesTheMissingFolderChain() {
    Rig rig;
    const QString folder1 = QStringLiteral("notes/20261001-050000-1111");
    const QString folder2 = folder1 + QStringLiteral("/20261001-060000-2222");
    rig.PutFolder(folder1, "F1");
    rig.PutFolder(folder2, "F2");
    rig.PutNote(folder2);
    rig.Do(disk::kScan);
    const QString note = folder2 + QStringLiteral("/20261001-080000-a3f9.md");
    QVERIFY(QDir(rig.Abs(folder1)).removeRecursively());
    rig.Do(disk::kScan);
    const QJsonArray folders{
        FolderEntry(folder1, QStringLiteral("20261001-050000-1111"), QStringLiteral("F1"), QStringLiteral("name"),
                    QStringLiteral("asc")),
        FolderEntry(folder2, QStringLiteral("20261001-060000-2222"), QStringLiteral("F2"), QStringLiteral("created"),
                    QStringLiteral("desc"))};
    const QJsonObject back = rig.Do(disk::kWriteBack, {{QStringLiteral("key"), note},
                                                       {QStringLiteral("text"), QStringLiteral("# Back\n")},
                                                       {QStringLiteral("folders"), folders}});
    QVERIFY2(Ok(back), qPrintable(Error(back)));
    QCOMPARE(rig.Get(note), QByteArray("# Back\n"));
    QVERIFY(rig.Has(folder1 + QStringLiteral("/.haoma-notes-folder")));
    QVERIFY(rig.Has(folder2 + QStringLiteral("/.haoma-notes-folder")));
    QVERIFY(rig.Has(folder2 + QStringLiteral("/20261001-080000-a3f9/.note-meta")));
    const QJsonObject read = rig.Do(disk::kReadNote, Path(note));
    QCOMPARE(back.value(QStringLiteral("hash")).toString(), read.value(QStringLiteral("hash")).toString());
    QCOMPARE(back.value(QStringLiteral("modified")).toString(), read.value(QStringLiteral("modified")).toString());
    QVERIFY(!rig.Do(disk::kScan).value(QStringLiteral("changed")).toBool());
}

void NotesDiskTest::WriteBackUsesAFolderThereAndNeverWritesItsMarker() {
    Rig rig;
    const QString folder = QStringLiteral("notes/20261001-050000-1111");
    rig.PutFolder(folder, "OnDisk");
    rig.PutNote(folder);
    rig.Do(disk::kScan);
    const QString note = folder + QStringLiteral("/20261001-080000-a3f9.md");
    QVERIFY(QFile::remove(rig.Abs(note)));
    QVERIFY(QDir(rig.Abs(folder + QStringLiteral("/20261001-080000-a3f9"))).removeRecursively());
    rig.Do(disk::kScan);
    const QByteArray markerBefore = rig.Get(folder + QStringLiteral("/.haoma-notes-folder"));
    const QJsonArray folders{FolderEntry(folder, QStringLiteral("20261001-050000-1111"), QStringLiteral("Different"))};
    const QJsonObject back = rig.Do(disk::kWriteBack, {{QStringLiteral("key"), note},
                                                       {QStringLiteral("text"), QStringLiteral("# Back\n")},
                                                       {QStringLiteral("folders"), folders}});
    QVERIFY2(Ok(back), qPrintable(Error(back)));
    QCOMPARE(rig.Get(folder + QStringLiteral("/.haoma-notes-folder")), markerBefore);
}

void NotesDiskTest::WriteBackReusesTheNotesDirectory() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/.draft"), "draft bytes");
    rig.Do(disk::kScan);
    QVERIFY(QFile::remove(rig.Abs(kNote)));
    rig.Do(disk::kScan);
    const QByteArray metaBefore = rig.Get(kNoteDir + QStringLiteral("/.note-meta"));
    const QByteArray draftBefore = rig.Get(kNoteDir + QStringLiteral("/.draft"));
    const QJsonObject back = rig.Do(disk::kWriteBack, {{QStringLiteral("key"), kNote},
                                                       {QStringLiteral("text"), QStringLiteral("# Back\n")},
                                                       {QStringLiteral("folders"), QJsonArray{}}});
    QVERIFY2(Ok(back), qPrintable(Error(back)));
    QCOMPARE(rig.Get(kNoteDir + QStringLiteral("/.note-meta")), metaBefore);
    QCOMPARE(rig.Get(kNoteDir + QStringLiteral("/.draft")), draftBefore);
}

void NotesDiskTest::WriteBackRefusesTaken() {
    {
        Rig rig;
        const QString folder1 = QStringLiteral("notes/20261001-050000-1111");
        const QString folder2 = folder1 + QStringLiteral("/20261001-060000-2222");
        const QString note = folder2 + QStringLiteral("/20261001-080000-a3f9.md");
        rig.Put(folder1, "not a folder");
        rig.Do(disk::kScan);
        const QJsonArray folders{FolderEntry(folder1, QStringLiteral("20261001-050000-1111"), QStringLiteral("F1")),
                                  FolderEntry(folder2, QStringLiteral("20261001-060000-2222"), QStringLiteral("F2"))};
        QCOMPARE(Error(rig.Do(disk::kWriteBack, {{QStringLiteral("key"), note},
                                                 {QStringLiteral("text"), QStringLiteral("x")},
                                                 {QStringLiteral("folders"), folders}})),
                 Word(disk::kCodeTaken));
        QVERIFY(!rig.Has(folder2));
    }
    {
        Rig rig;
        const QString folder = QStringLiteral("notes/20261001-050000-1111");
        const QString moved = kFolder + QStringLiteral("/20261001-050000-1111");
        rig.PutFolder(moved, "F1");
        rig.Do(disk::kScan);
        const QString note = folder + QStringLiteral("/20261001-080000-a3f9.md");
        const QJsonArray folders{FolderEntry(folder, QStringLiteral("20261001-050000-1111"), QStringLiteral("F1"))};
        QCOMPARE(Error(rig.Do(disk::kWriteBack, {{QStringLiteral("key"), note},
                                                 {QStringLiteral("text"), QStringLiteral("x")},
                                                 {QStringLiteral("folders"), folders}})),
                 Word(disk::kCodeTaken));
        QVERIFY(!rig.Has(folder));
    }
    {
        Rig rig;
        rig.PutNote(QStringLiteral("trash/20261001-090000-b7c1"));
        rig.Do(disk::kScan);
        QCOMPARE(Error(rig.Do(disk::kWriteBack, {{QStringLiteral("key"), kNote},
                                                 {QStringLiteral("text"), QStringLiteral("x")},
                                                 {QStringLiteral("folders"), QJsonArray{}}})),
                 Word(disk::kCodeTaken));
        QVERIFY(!rig.Has(kNote));
    }
}

void NotesDiskTest::WriteBackRefusesABadChain() {
    Rig rig;
    const QString folder1 = QStringLiteral("notes/20261001-050000-1111");
    const QString folder2 = folder1 + QStringLiteral("/20261001-060000-2222");
    const QString note = folder2 + QStringLiteral("/20261001-080000-a3f9.md");
    rig.Do(disk::kScan);
    const auto tryFolders = [&](const QJsonArray& folders) {
        return rig.Do(disk::kWriteBack, {{QStringLiteral("key"), note},
                                         {QStringLiteral("text"), QStringLiteral("x")},
                                         {QStringLiteral("folders"), folders}});
    };
    QCOMPARE(Error(tryFolders({FolderEntry(folder2, QStringLiteral("20261001-060000-2222"), QStringLiteral("F2")),
                              FolderEntry(folder1, QStringLiteral("20261001-050000-1111"), QStringLiteral("F1"))})),
             Word(disk::kCodeNotFound));
    QCOMPARE(Error(tryFolders({FolderEntry(folder2, QStringLiteral("20261001-060000-2222"), QStringLiteral("F2"))})),
             Word(disk::kCodeNotFound));
    QCOMPARE(Error(tryFolders({FolderEntry(folder1, QStringLiteral("not-the-id"), QStringLiteral("F1")),
                              FolderEntry(folder2, QStringLiteral("20261001-060000-2222"), QStringLiteral("F2"))})),
             Word(disk::kCodeNotFound));
    QVERIFY(!rig.Has(folder1));
    QVERIFY(!rig.Has(note));
}

void NotesDiskTest::WriteBackRefusesTooLargeBeforeMakingFolders() {
    constexpr qint64 kSmallCap = 16;
    Rig rig(kSmallCap);
    const QString folder1 = QStringLiteral("notes/20261001-050000-1111");
    const QString folder2 = folder1 + QStringLiteral("/20261001-060000-2222");
    const QString note = folder2 + QStringLiteral("/20261001-080000-a3f9.md");
    rig.Do(disk::kScan);
    const QJsonArray folders{
        FolderEntry(folder1, QStringLiteral("20261001-050000-1111"), QStringLiteral("F1")),
        FolderEntry(folder2, QStringLiteral("20261001-060000-2222"), QStringLiteral("F2"))};
    const QMap<QString, QByteArray> before = rig.Listing();
    QCOMPARE(Error(rig.Do(disk::kWriteBack,
                          {{QStringLiteral("key"), note},
                           {QStringLiteral("text"), QStringLiteral("more than sixteen bytes of text")},
                           {QStringLiteral("folders"), folders}})),
             Word(disk::kCodeTooLarge));
    QCOMPARE(rig.Listing(), before);
    QVERIFY(!rig.Has(folder1));
    QVERIFY(!rig.Has(folder2));
    QVERIFY(!rig.Has(note));
}

void NotesDiskTest::WriteBackRefusesAFailedDirectory() {
    if (::geteuid() == 0) {
        QSKIP("permissions do not hold for root");
    }
    Rig rig;
    rig.MakeDir(kNoteDir);
    rig.Do(disk::kScan);
    QVERIFY(QFile::setPermissions(rig.Abs(kNoteDir), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const QJsonObject back = rig.Do(disk::kWriteBack, {{QStringLiteral("key"), kNote},
                                                       {QStringLiteral("text"), QStringLiteral("# Back\n")},
                                                       {QStringLiteral("folders"), QJsonArray{}}});
    QVERIFY(QFile::setPermissions(rig.Abs(kNoteDir),
                                  QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    QCOMPARE(Error(back), Word(disk::kCodeIo));
    QVERIFY(!rig.Has(kNote));
    QVERIFY(!rig.Has(kNoteDir + QStringLiteral("/.note-meta")));
}

void NotesDiskTest::OwnWritesAreNotNews() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.PutFolder(kFolder, "A");
    rig.Do(disk::kScan);
    const auto quiet = [&rig](const char* what) {
        const QJsonObject scan = rig.Do(disk::kScan);
        QVERIFY2(Ok(scan) && !scan.value(QStringLiteral("changed")).toBool(), what);
    };
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote}, {QStringLiteral("revision"), 1}, {QStringLiteral("text"), QStringLiteral("d")}});
    quiet("write_draft");
    rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote}, {QStringLiteral("hash"), open.value(QStringLiteral("hash"))}, {QStringLiteral("text"), QStringLiteral("# S\n")}});
    quiet("save_note");
    rig.Do(disk::kCreateNote, Path(kFolder + QStringLiteral("/20261014-120000-0001.md")));
    quiet("create_note");
    rig.Do(disk::kCreateFolder, {{QStringLiteral("parent"), kFolder}, {QStringLiteral("name"), QStringLiteral("B")}});
    quiet("create_folder");
    rig.Do(disk::kSortFolder, {{QStringLiteral("key"), kFolder}, {QStringLiteral("sortby"), QStringLiteral("name")}, {QStringLiteral("order"), QStringLiteral("asc")}});
    quiet("sort_folder");
    rig.Do(disk::kMove, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), kFolder}});
    quiet("move");
    const QString moved = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    rig.Do(disk::kDuplicate, {{QStringLiteral("key"), moved}, {QStringLiteral("to"), kFolder + QStringLiteral("/20261014-130000-0001.md")}});
    quiet("duplicate");
    rig.Put(QStringLiteral("inbox/report.pdf"), "pdf bytes");
    rig.Do(disk::kAttachFile,
           {{QStringLiteral("key"), moved}, {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/report.pdf"))}, {QStringLiteral("mode"), QStringLiteral("file")}});
    quiet("attach_file");
    rig.Do(disk::kTrash, Path(kFolder));
    quiet("trash");
    rig.Do(disk::kRestore, Path(QStringLiteral("trash/20261001-090000-b7c1")));
    quiet("restore");
    QVERIFY(rig.Has(moved));
    rig.Do(disk::kTrash, Path(moved));
    quiet("trash a note");
    rig.Do(disk::kDeleteForever, Path(QStringLiteral("trash/20261001-090000-b7c1/20261001-080000-a3f9.md")));
    quiet("delete_forever");
    rig.Do(disk::kWriteBack,
           {{QStringLiteral("key"), moved},
            {QStringLiteral("text"), QStringLiteral("# Back\n")},
            {QStringLiteral("folders"), QJsonArray{QJsonObject{{QStringLiteral("key"), kFolder},
                                                               {QStringLiteral("id"), QStringLiteral("20261001-090000-b7c1")},
                                                               {QStringLiteral("name"), QStringLiteral("A")},
                                                               {QStringLiteral("sortby"), QStringLiteral("name")},
                                                               {QStringLiteral("order"), QStringLiteral("asc")}}}}});
    quiet("write_back");
    rig.Do(disk::kEmptyTrash);
    quiet("empty_trash");
}

void NotesDiskTest::EditKeepingSizeAndTimeIsNotSeen() {
    Rig rig;
    rig.Put(kNote, "# Same size A\n");
    const QDateTime time = QFileInfo(rig.Abs(kNote)).lastModified(QTimeZone::UTC);
    rig.Do(disk::kScan);
    rig.Put(kNote, "# Same size B\n");
    QFile note(rig.Abs(kNote));
    QVERIFY(note.open(QIODevice::ReadWrite));
    QVERIFY(note.setFileTime(time, QFileDevice::FileModificationTime));
    note.close();
    QVERIFY(!rig.Do(disk::kScan).value(QStringLiteral("changed")).toBool());
}

void NotesDiskTest::BadRequestsAreRefused() {
    Rig rig;
    rig.Do(disk::kScan);
    QCOMPARE(Error(rig.Do(disk::kOpenNote, Path(QStringLiteral("notes/../outside.md")))), Word(disk::kCodeNotFound));
    QCOMPARE(Error(rig.Do(disk::kCreateNote, Path(QStringLiteral("trash/20261014-120000-0001.md")))),
             Word(disk::kCodeNotFound));
    QCOMPARE(Error(rig.Do("frobnicate")), Word(disk::kCodeNotFound));
    const QJsonObject reply = rig.Do(disk::kTrash, Path(QStringLiteral("notes")));
    QCOMPARE(Error(reply), Word(disk::kCodeNotFound));
    QCOMPARE(reply.value(QStringLiteral("id")).toString(), QStringLiteral("d5"));
    const QMap<QString, QByteArray> before = rig.Listing();
    QCOMPARE(Error(rig.Do(disk::kSortFolder, {{QStringLiteral("key"), QStringLiteral("notes")},
                                              {QStringLiteral("sortby"), QStringLiteral("colour")},
                                              {QStringLiteral("order"), QStringLiteral("asc")}})),
             Word(disk::kCodeNotFound));
    QCOMPARE(Error(rig.Do(disk::kSortFolder, {{QStringLiteral("key"), QStringLiteral("notes")},
                                              {QStringLiteral("sortby"), QStringLiteral("name")},
                                              {QStringLiteral("order"), QStringLiteral("sideways")}})),
             Word(disk::kCodeNotFound));
    QCOMPARE(rig.Listing(), before);
}

void NotesDiskTest::CrashAfterEachStep() {
    const QByteArray noteStart("# Crash me\n");
    struct Case {
        const char* name;
        std::function<void(Rig&)> build;
        std::function<notes::Plan(const Rig&)> plan;
    };
    const QString nested = kFolder + QStringLiteral("/20261001-091000-0001");
    const QList<Case> cases{
        {"move", [&](Rig& rig) { rig.PutNote(QStringLiteral("notes")); rig.PutFolder(kFolder, "T"); },
         [&](const Rig& rig) { return notes::PlanMove(rig.disk.snapshot(), {kNote, kFolder}); }},
        {"trash", [&](Rig& rig) { rig.PutFolder(kFolder, "A"); rig.PutFolder(nested, "B"); rig.PutNote(nested); },
         [&](const Rig& rig) {
             return notes::PlanTrash(rig.disk.snapshot(), nested + QStringLiteral("/20261001-080000-a3f9.md"), When());
         }},
        {"trash a folder partly in the trash",
         [&](Rig& rig) {
             rig.PutFolder(kFolder, "A");
             rig.PutNote(kFolder);
             rig.PutFolder(QStringLiteral("trash/20261001-090000-b7c1"), "A");
             rig.Put(QStringLiteral("trash/20261001-090000-b7c1/20261002-000000-0002.md"), "# Earlier\n");
         },
         [&](const Rig& rig) { return notes::PlanTrash(rig.disk.snapshot(), kFolder, When()); }},
        {"restore into a folder that is gone",
         [&](Rig& rig) {
             rig.PutFolder(QStringLiteral("trash/20261001-090000-b7c1"), "A");
             rig.PutNote(QStringLiteral("trash/20261001-090000-b7c1"));
         },
         [&](const Rig& rig) {
             return notes::PlanRestore(rig.disk.snapshot(),
                                       QStringLiteral("trash/20261001-090000-b7c1/20261001-080000-a3f9.md"));
         }},
        {"restore to a taken path",
         [&](Rig& rig) {
             rig.PutNote(QStringLiteral("trash"));
             rig.Put(kNote, "# Taken\n");
             rig.Put(kNoteDir + QStringLiteral("/.note-meta"), "");
         },
         [&](const Rig& rig) { return notes::PlanRestore(rig.disk.snapshot(), QStringLiteral("trash/20261001-080000-a3f9.md")); }},
    };
    for (const Case& c : cases) {
        qsizetype steps = 0;
        {
            Rig rig;
            c.build(rig);
            rig.Do(disk::kScan);
            const notes::Plan plan = c.plan(rig);
            QVERIFY2(plan.error.isEmpty(), c.name);
            steps = plan.steps.size();
            QVERIFY2(steps > 0, c.name);
        }
        for (qsizetype done = 0; done <= steps; ++done) {
            const QString what = QStringLiteral("%1, crash after step %2").arg(QLatin1StringView(c.name)).arg(done);
            Rig rig;
            c.build(rig);
            rig.Do(disk::kScan);
            const notes::Plan plan = c.plan(rig);
            for (qsizetype i = 0; i < done; ++i) {
                QVERIFY2(rig.disk.RunStep(plan.steps.at(i)), qPrintable(what));
            }
            QVERIFY2(Ok(rig.Do(disk::kScan)), qPrintable(what));
            const QStringList copies = rig.Holding(noteStart);
            QVERIFY2(!copies.isEmpty(), qPrintable(what));
            QVERIFY2(!rig.Holding("photo bytes").isEmpty(), qPrintable(what));
            for (const QString& note : copies) {
                const QJsonObject reply =
                    notes::InTrash(note) ? rig.Do(disk::kRestore, Path(note))
                                         : rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), note},
                                                                      {QStringLiteral("revision"), 1},
                                                                      {QStringLiteral("text"), QStringLiteral("d")}});
                QVERIFY2(Ok(reply), qPrintable(what + QStringLiteral(": ") + note + QLatin1Char(' ') + Error(reply)));
            }
            for (const QString& note : rig.Holding(noteStart)) {
                if (notes::InNotes(note)) {
                    QVERIFY2(rig.Has(notes::NoteDir(note) + QStringLiteral("/photo.jpg")),
                             qPrintable(what + QLatin1Char(' ') + note));
                }
            }
        }
    }
}

void NotesDiskTest::UndoKeepsAFolderThatHoldsMore() {
    Rig rig;
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    rig.Do(disk::kScan);
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    rig.failStep = [&rig, trashFolder](const notes::Step& step) {
        if (step.kind == notes::StepKind::Rename && step.from.endsWith(notes::kNoteSuffix)) {
            rig.Put(trashFolder + QStringLiteral("/theirs.txt"), "someone else's");
            return true;
        }
        return false;
    };
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kFolder + QStringLiteral("/20261001-080000-a3f9.md")));
    QCOMPARE(Error(trash), Word(disk::kCodeIo));
    QCOMPARE(rig.Get(trashFolder + QStringLiteral("/theirs.txt")), QByteArray("someone else's"));
    QVERIFY(rig.Has(kFolder + QStringLiteral("/20261001-080000-a3f9.md")));
    QVERIFY(rig.Has(kFolder + QStringLiteral("/20261001-080000-a3f9/photo.jpg")));
    QVERIFY(trash.contains(QStringLiteral("items")));
}

void NotesDiskTest::UndoRemovesTheFoldersItMade() {
    Rig rig;
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    rig.Do(disk::kScan);
    rig.failStep = [](const notes::Step& step) {
        return step.kind == notes::StepKind::Rename && step.from.endsWith(notes::kNoteSuffix);
    };
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kFolder + QStringLiteral("/20261001-080000-a3f9.md")));
    QCOMPARE(Error(trash), Word(disk::kCodeIo));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-090000-b7c1")));
    QVERIFY(!trash.contains(QStringLiteral("items")));
}

void NotesDiskTest::CleanupWaitsForEveryWorkStep() {
    Rig rig;
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    rig.PutFolder(kFolder, "A");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001.md"), "# Live\n");
    rig.PutFolder(trashFolder, "A");
    rig.Put(trashFolder + QStringLiteral("/20261002-000000-0001.md"), "# Trashed one\n");
    rig.Put(trashFolder + QStringLiteral("/20261002-000000-0001/.note-meta"), "");
    rig.Put(trashFolder + QStringLiteral("/20261002-000000-0002.md"), "# Other\n");
    rig.Do(disk::kScan);
    rig.failStep = [](const notes::Step& step) {
        return step.kind == notes::StepKind::Rename && step.from.endsWith(QStringLiteral("0002.md"));
    };
    const QJsonObject restore = rig.Do(disk::kRestore, Path(trashFolder));
    QCOMPARE(Error(restore), Word(disk::kCodeIo));
    QCOMPARE(rig.Get(trashFolder + QStringLiteral("/20261002-000000-0001.md")), QByteArray("# Trashed one\n"));
    QCOMPARE(rig.Holding("# Trashed one").size(), qsizetype{1});
    QVERIFY(rig.Has(trashFolder + QStringLiteral("/20261002-000000-0002.md")));
    QCOMPARE(rig.Get(kFolder + QStringLiteral("/20261002-000000-0001.md")), QByteArray("# Live\n"));
}

void NotesDiskTest::FailedUndoCarriesTheTree() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.PutFolder(kFolder, "T");
    rig.Do(disk::kScan);
    rig.failStep = [](const notes::Step& step) {
        return step.kind == notes::StepKind::Rename && !step.from.endsWith(notes::kNoteSuffix);
    };
    rig.failUndo = [](const notes::Step& step) { return step.kind == notes::StepKind::Rename; };
    const QJsonObject move = rig.Do(disk::kMove, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), kFolder}});
    QCOMPARE(Error(move), Word(disk::kCodeIo));
    QVERIFY(move.contains(QStringLiteral("items")));
    const QString moved = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    QVERIFY(rig.Has(moved));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/photo.jpg")));
    QCOMPARE(ItemAt(move, moved).value(QStringLiteral("kind")).toString(), QStringLiteral("note"));
    QVERIFY(!move.contains(QStringLiteral("key")));
    QCOMPARE(move.value(QStringLiteral("moved")).toArray(),
             (QJsonArray{QJsonObject{{QStringLiteral("from"), kNote}, {QStringLiteral("to"), moved}}}));
}

void NotesDiskTest::DeleteForeverStoppedHalfWayCarriesTheTree() {
    Rig rig;
    rig.PutNote(QStringLiteral("trash"));
    rig.Do(disk::kScan);
    rig.failStep = [](const notes::Step& step) {
        return step.kind == notes::StepKind::Delete && !step.to.endsWith(notes::kNoteSuffix);
    };
    const QJsonObject gone = rig.Do(disk::kDeleteForever, Path(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QCOMPARE(Error(gone), Word(disk::kCodeIo));
    QVERIFY(gone.contains(QStringLiteral("items")));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QVERIFY(rig.Has(QStringLiteral("trash/20261001-080000-a3f9/photo.jpg")));
    QVERIFY(ItemAt(gone, QStringLiteral("trash/20261001-080000-a3f9.md")).isEmpty());
    QCOMPARE(ItemAt(gone, QStringLiteral("trash/20261001-080000-a3f9")).value(QStringLiteral("kind")).toString(),
             QStringLiteral("imported"));
}

void NotesDiskTest::EmptyTrashStoppedHalfWayCarriesTheTree() {
    if (::geteuid() == 0) {
        QSKIP("permissions do not hold for root");
    }
    Rig rig;
    rig.Put(QStringLiteral("trash/20261003-000000-0001.md"), "# Goes\n");
    rig.Put(QStringLiteral("trash/20261003-000000-0002/stays.txt"), "x");
    rig.Do(disk::kScan);
    const QString locked = rig.Abs(QStringLiteral("trash/20261003-000000-0002"));
    QVERIFY(QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
    const QJsonObject empty = rig.Do(disk::kEmptyTrash);
    QVERIFY(QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    QCOMPARE(Error(empty), Word(disk::kCodeIo));
    QVERIFY(empty.contains(QStringLiteral("items")));
    QVERIFY(ItemAt(empty, QStringLiteral("trash/20261003-000000-0001.md")).isEmpty());
    QVERIFY(!ItemAt(empty, QStringLiteral("trash/20261003-000000-0002/stays.txt")).isEmpty());
}

void NotesDiskTest::ForeignDirectoryStaysWithItsFolder() {
    Rig rig;
    rig.Put(QStringLiteral("notes/x.md"), "# Imported\n");
    rig.Put(QStringLiteral("notes/x/y.md"), "# Inside\n");
    rig.Put(kNote, "# Note\n");
    rig.Put(kNoteDir + QStringLiteral("/other.md"), "# Not its own\n");
    rig.Put(QStringLiteral("trash/z.md"), "# Trashed\n");
    rig.Put(QStringLiteral("trash/z/w.md"), "# Beside it\n");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(QStringLiteral("notes/x.md")))));
    QVERIFY(rig.Has(QStringLiteral("trash/x.md")));
    QCOMPARE(rig.Get(QStringLiteral("notes/x/y.md")), QByteArray("# Inside\n"));
    QVERIFY(!rig.Has(QStringLiteral("trash/x")));
    QVERIFY(Ok(rig.Do(disk::kDeleteForever, Path(QStringLiteral("trash/x.md")))));
    QCOMPARE(rig.Get(QStringLiteral("notes/x/y.md")), QByteArray("# Inside\n"));
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    QCOMPARE(rig.Get(kNoteDir + QStringLiteral("/other.md")), QByteArray("# Not its own\n"));
    QVERIFY(!rig.Has(kNoteDir + QStringLiteral("/.note-meta")));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-080000-a3f9")));
    QVERIFY(Ok(rig.Do(disk::kDeleteForever, Path(QStringLiteral("trash/z.md")))));
    QCOMPARE(rig.Get(QStringLiteral("trash/z/w.md")), QByteArray("# Beside it\n"));

    const QString deep = QStringLiteral("notes/20261002-000000-0005.md");
    const QString deepFile = QStringLiteral("notes/20261002-000000-0005/sub/y.md");
    rig.Put(deep, "# Note\n");
    rig.Put(deepFile, "# Further in\n");
    rig.Do(disk::kScan);
    const QJsonObject draft = rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), deep},
                                                         {QStringLiteral("revision"), 1},
                                                         {QStringLiteral("text"), QStringLiteral("d")}});
    QCOMPARE(Error(draft), Word(disk::kCodeIo));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261002-000000-0005/.note-meta")));
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(deep))));
    QVERIFY(rig.Has(QStringLiteral("trash/20261002-000000-0005.md")));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261002-000000-0005")));
    QVERIFY(Ok(rig.Do(disk::kDeleteForever, Path(QStringLiteral("trash/20261002-000000-0005.md")))));
    QCOMPARE(rig.Get(deepFile), QByteArray("# Further in\n"));
    rig.Put(QStringLiteral("trash/q.md"), "# Trashed\n");
    rig.Put(QStringLiteral("trash/q/sub/r.md"), "# Further in\n");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kDeleteForever, Path(QStringLiteral("trash/q.md")))));
    QCOMPARE(rig.Get(QStringLiteral("trash/q/sub/r.md")), QByteArray("# Further in\n"));

    rig.Put(QStringLiteral("trash/v.md"), "# Trashed v\n");
    rig.Put(QStringLiteral("notes/v/w.md"), "# Inside v\n");
    rig.Do(disk::kScan);
    const QJsonObject restore = rig.Do(disk::kRestore, Path(QStringLiteral("trash/v.md")));
    QVERIFY2(Ok(restore), qPrintable(Error(restore)));
    QCOMPARE(restore.value(QStringLiteral("key")).toString(), QStringLiteral("notes/v.md"));
    QCOMPARE(rig.Get(QStringLiteral("notes/v.md")), QByteArray("# Trashed v\n"));
    QCOMPARE(rig.Get(QStringLiteral("notes/v/w.md")), QByteArray("# Inside v\n"));
    QVERIFY(!rig.Has(QStringLiteral("trash/v.md")));
    QCOMPARE(rig.Holding("# Trashed v").size(), qsizetype{1});
}

void NotesDiskTest::RestoreToATakenPathKeepsTheDraft() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/.draft"), "revision=1\n# Unsaved\n");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    rig.Put(kNote, "# Someone else\n");
    rig.Do(disk::kScan);
    const QJsonObject restore = rig.Do(disk::kRestore, Path(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QVERIFY2(Ok(restore), qPrintable(Error(restore)));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261012-221430-0001/.draft")), QByteArray("revision=1\n# Unsaved\n"));
    QVERIFY(ItemAt(restore, QStringLiteral("notes/20261012-221430-0001.md")).value(QStringLiteral("draft")).toBool());
}

void NotesDiskTest::TrashOntoATakenNoteCopies() {
    Rig rig;
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    rig.PutFolder(trashFolder, "A");
    rig.Put(trashFolder + QStringLiteral("/20261001-080000-a3f9.md"), "# Earlier\n");
    rig.Do(disk::kScan);
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kFolder));
    QVERIFY2(Ok(trash), qPrintable(Error(trash)));
    QVERIFY(!rig.Has(kFolder));
    QCOMPARE(rig.Get(trashFolder + QStringLiteral("/20261001-080000-a3f9.md")), QByteArray("# Earlier\n"));
    const QString copy = trashFolder + QStringLiteral("/20261012-221430-0001");
    QCOMPARE(rig.Get(copy + QStringLiteral(".md")), QByteArray("# Crash me\n![](20261012-221430-0001/photo.jpg)\n"));
    QCOMPARE(rig.Get(copy + QStringLiteral("/photo.jpg")), QByteArray("photo bytes"));
    QCOMPARE(notes::Ini::Parse(rig.Get(copy + QStringLiteral("/.note-meta"))).Value(notes::kKeyTrashed),
             QStringLiteral("20261012-221430"));
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("trash/20261001-080000-a3f9.md"), "# Taken in the trash\n");
    rig.Do(disk::kScan);
    const QJsonObject one = rig.Do(disk::kTrash, Path(kNote));
    QVERIFY2(Ok(one), qPrintable(Error(one)));
    QVERIFY(!rig.Has(kNote));
    QCOMPARE(one.value(QStringLiteral("key")).toString(), QStringLiteral("trash/20261012-221430-0002.md"));
}

void NotesDiskTest::CopyOverTheCapIsRefused() {
    constexpr qint64 kSmallCap = 16;
    Rig rig(kSmallCap);
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QMap<QString, QByteArray> before = rig.Listing();
    QCOMPARE(Error(rig.Do(disk::kDuplicate, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), QStringLiteral("notes/20261012-221430-0001.md")}})),
             Word(disk::kCodeTooLarge));
    QCOMPARE(rig.Listing(), before);
    QCOMPARE(Error(rig.Do(disk::kOpenNote, Path(kNote))), Word(disk::kCodeTooLarge));
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    rig.Put(kNote, "# Taken\n");
    rig.Do(disk::kScan);
    const QJsonObject restore = rig.Do(disk::kRestore, Path(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QCOMPARE(Error(restore), Word(disk::kCodeTooLarge));
    QVERIFY(rig.Has(QStringLiteral("trash/20261001-080000-a3f9.md")));
    QVERIFY(!restore.contains(QStringLiteral("items")));
}

void NotesDiskTest::SaveOverAChangeToAReadOnlyText() {
    for (const QByteArray& changed : {QByteArray("caf\xE9 au lait\n"), QByteArray(notes::kEditableBytes + 1, 'a')}) {
        Rig rig;
        rig.PutNote(QStringLiteral("notes"));
        rig.Do(disk::kScan);
        const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
        rig.Put(kNote, changed);
        const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote},
                                                          {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                          {QStringLiteral("text"), QStringLiteral("# Mine\n")}});
        QCOMPARE(Error(save), Word(disk::kCodeChanged));
        QCOMPARE(rig.Get(kNote), changed);
        QVERIFY(!save.contains(QStringLiteral("copy")));
    }
}

void NotesDiskTest::MovedItemsNameTheirNewPath() {
    const auto move = [](const QString& from, const QString& to) {
        return QJsonObject{{QStringLiteral("from"), from}, {QStringLiteral("to"), to}};
    };
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.PutFolder(kFolder, "T");
    rig.Do(disk::kScan);
    const QString moved = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    const QJsonObject moveReply = rig.Do(disk::kMove, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), kFolder}});
    QCOMPARE(moveReply.value(QStringLiteral("key")).toString(), moved);
    QCOMPARE(moveReply.value(QStringLiteral("moved")).toArray(), (QJsonArray{move(kNote, moved)}));
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    const QString trashNote = trashFolder + QStringLiteral("/20261001-080000-a3f9.md");
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kFolder));
    QCOMPARE(trash.value(QStringLiteral("key")).toString(), trashFolder);
    QCOMPARE(trash.value(QStringLiteral("moved")).toArray(), (QJsonArray{move(kFolder, trashFolder), move(moved, trashNote)}));
    const QJsonObject back = rig.Do(disk::kRestore, Path(trashFolder));
    QCOMPARE(back.value(QStringLiteral("key")).toString(), QString(kFolder));
    QCOMPARE(back.value(QStringLiteral("moved")).toArray(), (QJsonArray{move(trashFolder, kFolder), move(trashNote, moved)}));
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(moved))));
    rig.Put(moved, "# Taken\n");
    rig.Do(disk::kScan);
    const QJsonObject restore = rig.Do(disk::kRestore, Path(trashNote));
    const QString copy = kFolder + QStringLiteral("/20261012-221430-0001.md");
    QCOMPARE(restore.value(QStringLiteral("key")).toString(), copy);
    QCOMPARE(restore.value(QStringLiteral("moved")).toArray(), (QJsonArray{move(trashNote, copy)}));
}

void NotesDiskTest::MovedListsTheImportedItemsOfANotesDirectory() {
    const auto move = [](const QString& from, const QString& to) {
        return QJsonObject{{QStringLiteral("from"), from}, {QStringLiteral("to"), to}};
    };
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    const QString inside = kNoteDir + QStringLiteral("/inside.md");
    rig.Put(inside, "# Inside\n");
    const QJsonObject scan = rig.Do(disk::kScan);
    QCOMPARE(ItemAt(scan, inside).value(QStringLiteral("kind")).toString(), QStringLiteral("imported"));
    const QString trashNote = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QString trashInside = QStringLiteral("trash/20261001-080000-a3f9/inside.md");
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kNote));
    QVERIFY2(Ok(trash), qPrintable(Error(trash)));
    QCOMPARE(trash.value(QStringLiteral("moved")).toArray(),
             (QJsonArray{move(kNote, trashNote), move(inside, trashInside)}));
    rig.Put(kNote, "# Someone else\n");
    rig.Do(disk::kScan);
    const QJsonObject restore = rig.Do(disk::kRestore, Path(trashNote));
    QVERIFY2(Ok(restore), qPrintable(Error(restore)));
    const QString copy = QStringLiteral("notes/20261012-221430-0001.md");
    QCOMPARE(restore.value(QStringLiteral("moved")).toArray(),
             (QJsonArray{move(trashNote, copy), move(trashInside, QStringLiteral("notes/20261012-221430-0001/inside.md"))}));
}

void NotesDiskTest::MergeMovesANotesDirectoryIntoItsCopy() {
    const auto move = [](const QString& from, const QString& to) {
        return QJsonObject{{QStringLiteral("from"), from}, {QStringLiteral("to"), to}};
    };
    Rig rig;
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    const QString note = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    const QString inside = kFolder + QStringLiteral("/20261001-080000-a3f9/inside.md");
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    rig.Put(inside, "# Inside\n");
    rig.PutFolder(trashFolder, "A");
    rig.Put(trashFolder + QStringLiteral("/20261001-080000-a3f9.md"), "# Earlier\n");
    const QJsonObject scan = rig.Do(disk::kScan);
    QCOMPARE(ItemAt(scan, inside).value(QStringLiteral("kind")).toString(), QStringLiteral("imported"));
    const QJsonObject trash = rig.Do(disk::kTrash, Path(kFolder));
    QVERIFY2(Ok(trash), qPrintable(Error(trash)));
    const QString copy = trashFolder + QStringLiteral("/20261012-221430-0001");
    QCOMPARE(rig.Get(copy + QStringLiteral("/inside.md")), QByteArray("# Inside\n"));
    QCOMPARE(trash.value(QStringLiteral("moved")).toArray(),
             (QJsonArray{move(kFolder, trashFolder), move(note, copy + QStringLiteral(".md")),
                         move(inside, copy + QStringLiteral("/inside.md"))}));
}

void NotesDiskTest::ItemsNameTheirParentAndTrashTime() {
    Rig rig;
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    rig.Put(kFolder + QStringLiteral("/20261001-080000-a3f9/inside.md"), "# Inside\n");
    rig.PutFolder(QStringLiteral("trash/20261001-090000-b7c1"), "A");
    rig.Put(QStringLiteral("trash/20261001-090000-b7c1/.haoma-notes-folder"), "name=A\ntrashed=20261013-090000\n");
    rig.Put(QStringLiteral("trash/20261003-000000-0001.md"), "# Gone\n");
    rig.Put(QStringLiteral("trash/20261003-000000-0001/.note-meta"), "trashed=20261013-100000\n");
    rig.Put(QStringLiteral("trash/20261003-000000-0002.md"), "# Bad time\n");
    rig.Put(QStringLiteral("trash/20261003-000000-0002/.note-meta"), "trashed=20010229-131547\n");
    const QJsonObject scan = rig.Do(disk::kScan);
    for (const QString& root : {QStringLiteral("notes"), QStringLiteral("trash")}) {
        QCOMPARE(ItemAt(scan, root).value(QStringLiteral("kind")).toString(), QStringLiteral("folder"));
        QVERIFY(!ItemAt(scan, root).contains(QStringLiteral("parent")));
    }
    QCOMPARE(ItemAt(scan, kFolder).value(QStringLiteral("parent")).toString(), QStringLiteral("notes"));
    QCOMPARE(ItemAt(scan, kFolder + QStringLiteral("/20261001-080000-a3f9.md")).value(QStringLiteral("parent")).toString(),
             QString(kFolder));
    QCOMPARE(ItemAt(scan, kFolder + QStringLiteral("/20261001-080000-a3f9/inside.md")).value(QStringLiteral("parent")).toString(),
             QString(kFolder));
    QCOMPARE(ItemAt(scan, QStringLiteral("trash/20261001-090000-b7c1")).value(QStringLiteral("trashed")).toString(),
             QStringLiteral("20261013-090000"));
    QCOMPARE(ItemAt(scan, QStringLiteral("trash/20261003-000000-0001.md")).value(QStringLiteral("parent")).toString(),
             QStringLiteral("trash"));
    QCOMPARE(ItemAt(scan, QStringLiteral("trash/20261003-000000-0001.md")).value(QStringLiteral("trashed")).toString(),
             QStringLiteral("20261013-100000"));
    QVERIFY(!ItemAt(scan, QStringLiteral("trash/20261003-000000-0002.md")).contains(QStringLiteral("trashed")));
    QVERIFY(!ItemAt(scan, kFolder).contains(QStringLiteral("trashed")));
}

void NotesDiskTest::CreateNoteTakesTheKey() {
    Rig rig;
    rig.PutFolder(kFolder, "A");
    rig.Do(disk::kScan);
    const QString key = kFolder + QStringLiteral("/20261014-120000-0001.md");
    const QJsonObject made = rig.Do(disk::kCreateNote, Path(key));
    QVERIFY2(Ok(made), qPrintable(Error(made)));
    QVERIFY(!made.contains(QStringLiteral("key")));
    QCOMPARE(ItemAt(made, key).value(QStringLiteral("parent")).toString(), QString(kFolder));
    QCOMPARE(rig.Get(key), QByteArray("# Untitled\n"));
    QCOMPARE(rig.Get(kFolder + QStringLiteral("/20261014-120000-0001/.note-meta")), QByteArray("created=20261014-120000\n"));
    rig.Put(key, "# Mine now\n");
    QCOMPARE(Error(rig.Do(disk::kCreateNote, Path(key))), Word(disk::kCodeTaken));
    QCOMPARE(rig.Get(key), QByteArray("# Mine now\n"));
    rig.MakeDir(QStringLiteral("notes/20261014-120000-0002"));
    QCOMPARE(Error(rig.Do(disk::kCreateNote, Path(QStringLiteral("notes/20261014-120000-0002.md")))), Word(disk::kCodeTaken));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261014-120000-0002.md")));
    rig.Put(QStringLiteral("trash/20261014-120000-0004.md"), "# Trashed\n");
    rig.PutFolder(QStringLiteral("notes/20261014-120000-0005"), "B");
    rig.Do(disk::kScan);
    QCOMPARE(Error(rig.Do(disk::kCreateNote, Path(QStringLiteral("notes/20261014-120000-0004.md")))), Word(disk::kCodeTaken));
    QCOMPARE(Error(rig.Do(disk::kCreateNote, Path(kFolder + QStringLiteral("/20261014-120000-0005.md")))),
             Word(disk::kCodeTaken));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261014-120000-0004.md")));
    QVERIFY(!rig.Has(kFolder + QStringLiteral("/20261014-120000-0005.md")));
    for (const QString& bad : {QStringLiteral("notes/shopping.md"), QStringLiteral("trash/20261014-120000-0003.md"),
                               QStringLiteral("notes/20261009-000000-0000/20261014-120000-0003.md"),
                               QStringLiteral("notes/20261014-120000-0003"), QStringLiteral("notes/../20261014-120000-0003.md")}) {
        QCOMPARE(Error(rig.Do(disk::kCreateNote, Path(bad))), Word(disk::kCodeNotFound));
    }
    QVERIFY(!rig.Has(QStringLiteral("notes/shopping.md")));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261014-120000-0003.md")));
}

void NotesDiskTest::UnreadableFolderIsNotGone() {
    if (::geteuid() == 0) {
        QSKIP("permissions do not hold for root");
    }
    Rig rig;
    rig.PutFolder(kFolder, "A");
    rig.PutNote(kFolder);
    QVERIFY(Ok(rig.Do(disk::kScan)));
    QVERIFY(QFile::setPermissions(rig.Abs(kFolder), QFileDevice::WriteOwner));
    const QJsonObject scan = rig.Do(disk::kScan);
    QVERIFY(QFile::setPermissions(rig.Abs(kFolder), QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                                        QFileDevice::ExeOwner));
    QVERIFY(Ok(scan));
    QVERIFY(!scan.value(QStringLiteral("changed")).toBool());
    QVERIFY(!rig.Do(disk::kScan).value(QStringLiteral("changed")).toBool());
}

void NotesDiskTest::TitlesAndTextNeverReachTheLog() {
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    Captured().clear();
    const QtMessageHandler previous = qInstallMessageHandler(Capture);
    {
        Rig rig;
        rig.Put(kNote, "# Sekrit Titel Xq7\nBody Zp9\n");
        rig.Put(kNoteDir + QStringLiteral("/.note-meta"), "");
        em::Store store;
        DiskOutbox outbox;
        outbox.disk = &rig.disk;
        em::Dispatcher dispatcher(&store, &outbox);
        dispatcher.OnAction(em::Source::System, em::system_events::kNotesStart);
        outbox.Flush(dispatcher);
        dispatcher.OnAction(em::Source::Person, em::person_actions::kEditNote, Path(kNote));
        const QString hash = outbox.replies.value(0).value(QStringLiteral("hash")).toString();
        outbox.Flush(dispatcher);
        QVERIFY(store.coverNotes.openNotes.contains(kNote));
        QVERIFY(!store.coverNotes.openNotes.value(kNote).loading);
        const QString text = QStringLiteral("# Sekrit Titel Xq7\nBody Zp9 more\n");
        dispatcher.Request(em::Source::Disk, disk::kSaveNote,
                           {{QStringLiteral("key"), kNote}, {QStringLiteral("hash"), hash},
                            {QStringLiteral("revision"), 1}, {QStringLiteral("text"), text}});
        outbox.Flush(dispatcher);
        rig.Put(kNote, "# Sekrit Titel Xq7\nchanged by hand Zp9\n");
        dispatcher.Request(em::Source::Disk, disk::kSaveNote,
                           {{QStringLiteral("key"), kNote}, {QStringLiteral("hash"), hash},
                            {QStringLiteral("revision"), 2}, {QStringLiteral("text"), text}});
        outbox.Flush(dispatcher);
        QCOMPARE(store.coverNotes.diskError, Word(disk::kCodeChanged));
    }
    qInstallMessageHandler(previous);
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.notes.debug=false"));
    bool pathsLogged = false;
    for (const Logged& line : Captured()) {
        QVERIFY2(!line.text.contains(QStringLiteral("Sekrit")) && !line.text.contains(QStringLiteral("Zp9")),
                 qPrintable(line.text));
        if (line.text.contains(QStringLiteral("notes/"))) {
            pathsLogged = true;
            QVERIFY2(line.type == QtDebugMsg, qPrintable(line.text));
        }
    }
    QVERIFY(pathsLogged);
}

void NotesDiskTest::SaveOverANoteGrownPastTheCap() {
    constexpr qint64 kSmallCap = 128;
    constexpr qsizetype kGrowth = 200;
    Rig rig(kSmallCap);
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QJsonObject open = rig.Do(disk::kOpenNote, Path(kNote));
    QVERIFY2(Ok(open), qPrintable(Error(open)));
    QVERIFY(Ok(rig.Do(disk::kWriteDraft, {{QStringLiteral("key"), kNote},
                                          {QStringLiteral("revision"), 1},
                                          {QStringLiteral("text"), QStringLiteral("# Mine\n")}})));
    const QByteArray grown = QByteArray::fromHex("efbbbf") + "# Grown\r\n" + QByteArray(kGrowth, 'a') + "\r\n";
    rig.Put(kNote, grown);
    const QJsonObject save = rig.Do(disk::kSaveNote, {{QStringLiteral("key"), kNote},
                                                      {QStringLiteral("hash"), open.value(QStringLiteral("hash"))},
                                                      {QStringLiteral("revision"), 2},
                                                      {QStringLiteral("text"), QStringLiteral("# Mine\n")}});
    QCOMPARE(Error(save), Word(disk::kCodeChanged));
    QVERIFY(!save.contains(QStringLiteral("copy")));
    QCOMPARE(rig.Get(kNote), grown);
    QVERIFY(!rig.Has(QStringLiteral("notes/20261012-221430-0001.md")));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/.draft")));
}

void NotesDiskTest::JoinedDirectoryCountsAsAChange() {
    Rig rig;
    rig.Put(kNote, "# Note\n");
    rig.Put(QStringLiteral("trash/20261001-080000-a3f9/.note-meta"), "created=20261001-080000\n");
    rig.Put(QStringLiteral("trash/20261001-080000-a3f9/photo.jpg"), "photo bytes");
    rig.PutFolder(kFolder, "T");
    rig.Do(disk::kScan);
    rig.failStep = [](const notes::Step& step) {
        return step.kind == notes::StepKind::Rename && step.from == kNote;
    };
    const QJsonObject move = rig.Do(disk::kMove, {{QStringLiteral("key"), kNote}, {QStringLiteral("to"), kFolder}});
    QCOMPARE(Error(move), Word(disk::kCodeIo));
    QVERIFY(move.contains(QStringLiteral("items")));
    QVERIFY(!move.contains(QStringLiteral("key")));
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/photo.jpg")));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-080000-a3f9")));
    QVERIFY(ItemAt(move, kNote).value(QStringLiteral("dir")).toBool());
}

void NotesDiskTest::RestoreRemakesTheFolderAndPrunesOnlyEmptyParents() {
    Rig rig;
    const QString note = kFolder + QStringLiteral("/20261002-000000-0001.md");
    const QString trashFolder = QStringLiteral("trash/20261001-090000-b7c1");
    const QString trashNote = trashFolder + QStringLiteral("/20261002-000000-0001.md");
    rig.PutFolder(kFolder, "Groceries");
    rig.Put(note, "# One\n");
    rig.Put(kFolder + QStringLiteral("/20261002-000000-0001/.note-meta"), "");
    rig.Do(disk::kScan);

    QVERIFY(Ok(rig.Do(disk::kTrash, Path(note))));
    QVERIFY(!notes::Ini::Parse(rig.Get(trashFolder + QStringLiteral("/.haoma-notes-folder"))).Has(notes::kKeyTrashed));
    QVERIFY(Ok(rig.Do(disk::kRestore, Path(trashNote))));
    QVERIFY(rig.Has(note));
    QVERIFY(!rig.Has(trashFolder));

    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kFolder))));
    QVERIFY(!rig.Has(kFolder));
    QVERIFY(notes::Ini::Parse(rig.Get(trashFolder + QStringLiteral("/.haoma-notes-folder"))).Has(notes::kKeyTrashed));
    const QJsonObject restore = rig.Do(disk::kRestore, Path(trashNote));
    QVERIFY2(Ok(restore), qPrintable(Error(restore)));
    QVERIFY(rig.Has(note));
    const notes::Ini remade = notes::Ini::Parse(rig.Get(kFolder + QStringLiteral("/.haoma-notes-folder")));
    QCOMPARE(remade.Value(notes::kKeyName), QStringLiteral("Groceries"));
    QVERIFY(!remade.Has(notes::kKeyTrashed));
    QVERIFY(rig.Has(trashFolder));
    QVERIFY(notes::Ini::Parse(rig.Get(trashFolder + QStringLiteral("/.haoma-notes-folder"))).Has(notes::kKeyTrashed));
}

void NotesDiskTest::NewIdSkipsAnIdInTheTrash() {
    Rig rig;
    rig.Put(QStringLiteral("trash/20261012-221430-0001.md"), "# Trashed\n");
    rig.Do(disk::kScan);
    const QJsonObject made = rig.Do(disk::kCreateFolder, {{QStringLiteral("parent"), QStringLiteral("notes")},
                                                          {QStringLiteral("name"), QStringLiteral("New")}});
    QVERIFY2(Ok(made), qPrintable(Error(made)));
    QVERIFY(ItemAt(made, QStringLiteral("notes/20261012-221430-0001")).isEmpty());
    QCOMPARE(ItemAt(made, QStringLiteral("notes/20261012-221430-0002")).value(QStringLiteral("name")).toString(),
             QStringLiteral("New"));
}

void NotesDiskTest::DeleteNewRemovesTheUntouchedNote() {
    Rig rig;
    rig.Do(disk::kScan);
    const QString key = QStringLiteral("notes/20261014-120000-0001.md");
    QVERIFY2(Ok(rig.Do(disk::kCreateNote, Path(key))), "create_note");
    const QJsonObject done = rig.Do(disk::kDeleteNew, Path(key));
    QVERIFY2(Ok(done), qPrintable(Error(done)));
    QVERIFY(!rig.Has(key));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261014-120000-0001")));
}

void NotesDiskTest::DeleteNewKeepsAnEditedNote() {
    Rig rig;
    rig.Do(disk::kScan);
    const QString key = QStringLiteral("notes/20261014-120000-0001.md");
    QVERIFY2(Ok(rig.Do(disk::kCreateNote, Path(key))), "create_note");
    rig.Put(key, "# Mine now\n");
    const QJsonObject kept = rig.Do(disk::kDeleteNew, Path(key));
    QVERIFY2(Ok(kept), qPrintable(Error(kept)));
    QVERIFY(!kept.contains(QStringLiteral("items")));
    QVERIFY(rig.Has(key));
    QCOMPARE(rig.Get(key), QByteArray("# Mine now\n"));
}

void NotesDiskTest::DeleteNewKeepsANoteWithAnAttachment() {
    Rig rig;
    rig.Do(disk::kScan);
    const QString key = QStringLiteral("notes/20261014-120000-0001.md");
    QVERIFY2(Ok(rig.Do(disk::kCreateNote, Path(key))), "create_note");
    rig.Put(QStringLiteral("notes/20261014-120000-0001/photo.jpg"), "photo bytes");
    const QJsonObject kept = rig.Do(disk::kDeleteNew, Path(key));
    QVERIFY2(Ok(kept), qPrintable(Error(kept)));
    QVERIFY(!kept.contains(QStringLiteral("items")));
    QVERIFY(rig.Has(key));
    QVERIFY(rig.Has(QStringLiteral("notes/20261014-120000-0001/photo.jpg")));
}

void NotesDiskTest::DeleteNewOnANoteNotUnderNotesIsNotFound() {
    Rig rig;
    rig.Put(QStringLiteral("trash/20261014-120000-0001.md"), "# Untitled\n");
    rig.Do(disk::kScan);
    QCOMPARE(Error(rig.Do(disk::kDeleteNew, Path(QStringLiteral("trash/20261014-120000-0001.md")))),
             Word(disk::kCodeNotFound));
}

}  

QTEST_GUILESS_MAIN(notes_disk_rig::NotesDiskTest)
