
#include "test/notes_disk_rig.h"

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QMimeDatabase>
#include <QRandomGenerator>
#include <QSize>

#include "test/picture_fixtures.h"

namespace notes_disk_rig {
namespace {

constexpr int kChannelValues = 256;

QString SaveNoisePng(const QTemporaryDir& dir, const QString& name, QSize size) {
    QImage image(size, QImage::Format_RGB32);
    QRandomGenerator rng(1);
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            image.setPixel(x, y, qRgb(rng.bounded(kChannelValues), rng.bounded(kChannelValues), rng.bounded(kChannelValues)));
        }
    }
    const QString path = dir.filePath(name);
    const bool ok = image.save(path, "PNG");
    Q_ASSERT(ok);
    return path;
}

QByteArray TinyPng() {
    return QByteArray::fromHex(
        "89504e470d0a1a0a0000000d49484452"
        "00000001000000010802000000907753"
        "de0000000c49444154789c6360606000"
        "0000040001f61738550000000049454e"
        "44ae426082");
}

QByteArray Elf64Header() {
    return QByteArray::fromHex(
        "7f454c46020101000000000000000000"
        "02003e00010000000000000000000000"
        "00000000000000000000000000000000"
        "00000000400000000000000000000000");
}

}  

void NotesDiskTest::AttachFileCopiesAFileIntoTheNoteDirectory() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("inbox/doc.pdf"), "pdf bytes");
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/doc.pdf"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QCOMPARE(reply.value(QStringLiteral("path")).toString(),
             QStringLiteral("notes/20261001-080000-a3f9/doc.pdf"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/doc.pdf")), QByteArray("pdf bytes"));
}

void NotesDiskTest::AttachFileStripsExecuteBits() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("inbox/run.sh"), "#!/bin/sh\necho hi\n");
    QVERIFY(QFile::setPermissions(rig.Abs(QStringLiteral("inbox/run.sh")),
                                   QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                       QFileDevice::ExeUser | QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                                       QFileDevice::ReadOther | QFileDevice::ExeOther));
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/run.sh"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    const QFileDevice::Permissions perms = QFileInfo(rig.Abs(QStringLiteral("notes/20261001-080000-a3f9/run.sh"))).permissions();
    QVERIFY(!(perms & (QFileDevice::ExeOwner | QFileDevice::ExeUser | QFileDevice::ExeGroup | QFileDevice::ExeOther)));
}

void NotesDiskTest::AttachFileAvoidsANameCollision() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("inbox/photo.jpg"), "new photo bytes");
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/photo.jpg"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QCOMPARE(reply.value(QStringLiteral("path")).toString(),
             QStringLiteral("notes/20261001-080000-a3f9/photo-1.jpg"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/photo-1.jpg")), QByteArray("new photo bytes"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/photo.jpg")), QByteArray("photo bytes"));
}

void NotesDiskTest::AttachFileRejectsAMarkdownSource() {
    Rig rig;
    rig.Put(kNote, "# Solo\n");
    rig.Put(QStringLiteral("inbox/evil.md"), "# hi");
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/evil.md"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QCOMPARE(Error(reply), Word(disk::kCodeNotSupported));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/.note-meta")));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/evil.md")));
}

void NotesDiskTest::AttachFileRefusesAMissingSource() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QJsonObject reply =
        rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                   {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/nothing.bin"))},
                                   {QStringLiteral("mode"), QStringLiteral("file")}});
    QCOMPARE(Error(reply), Word(disk::kCodeNotFound));
}

void NotesDiskTest::AttachFileRefusesANoteInTrash() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    rig.Put(QStringLiteral("inbox/doc.pdf"), "pdf bytes");
    const QString trashed = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), trashed},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/doc.pdf"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QCOMPARE(Error(reply), Word(disk::kCodeNotFound));
    QVERIFY(!rig.Has(QStringLiteral("trash/20261001-080000-a3f9/doc.pdf")));
}

void NotesDiskTest::AttachFileRejectsADotfileSource() {
    Rig rig;
    rig.Put(kNote, "# Solo\n");
    rig.Put(QStringLiteral("inbox/.env"), "SECRET=1");
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/.env"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QCOMPARE(Error(reply), Word(disk::kCodeNotSupported));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/.note-meta")));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/.env")));
}

void NotesDiskTest::AttachFileRefusesASymlinkSource() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("outside/real.txt"), "real bytes");
    const QString linkPath = rig.Abs(QStringLiteral("outside/link.txt"));
    QVERIFY(QFile::link(rig.Abs(QStringLiteral("outside/real.txt")), linkPath));
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(
        disk::kAttachFile, {{QStringLiteral("key"), kNote}, {QStringLiteral("source"), linkPath}, {QStringLiteral("mode"), QStringLiteral("file")}});
    QCOMPARE(Error(reply), Word(disk::kCodeNotFound));
}

void NotesDiskTest::AttachFileRefusesATooLargeSource() {
    Rig rig(Rig::AttachCap{4});
    rig.Put(kNote, "# Solo\n");
    rig.Put(QStringLiteral("inbox/big.bin"), "much too big");
    rig.Do(disk::kScan);
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/big.bin"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QCOMPARE(Error(reply), Word(disk::kCodeTooLarge));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/.note-meta")));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/big.bin")));
}

void NotesDiskTest::AttachFileAllowsASecondCollision() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("inbox/photo.jpg"), "second photo bytes");
    rig.Put(QStringLiteral("other/photo.jpg"), "third photo bytes");
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                          {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/photo.jpg"))},
                                          {QStringLiteral("mode"), QStringLiteral("file")}})));
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("other/photo.jpg"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QCOMPARE(reply.value(QStringLiteral("path")).toString(),
             QStringLiteral("notes/20261001-080000-a3f9/photo-2.jpg"));
}

void NotesDiskTest::AttachFileWorksOnAnImportedNote() {
    Rig rig;
    rig.Put(QStringLiteral("notes/shopping.md"), "# Shopping\nmilk\n");
    rig.Do(disk::kScan);
    rig.Put(QStringLiteral("inbox/list.txt"), "milk\n");
    const QJsonObject reply =
        rig.Do(disk::kAttachFile, {{QStringLiteral("key"), QStringLiteral("notes/shopping.md")},
                                   {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/list.txt"))},
                                   {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QVERIFY(rig.Has(QStringLiteral("notes/shopping/.note-meta")));
}

void NotesDiskTest::FindAttachmentOpensALinkAndAPicture() {
    Rig rig;
    rig.Put(kNote, "# Solo\n");
    rig.Do(disk::kScan);
    rig.Put(QStringLiteral("inbox/doc.pdf"), "pdf bytes");
    const QJsonObject file = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/doc.pdf"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(file), qPrintable(Error(file)));
    const QJsonObject foundFile = rig.Do(
        disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), file.value(QStringLiteral("link"))}});
    QVERIFY2(Ok(foundFile), qPrintable(Error(foundFile)));
    QCOMPARE(foundFile.value(QStringLiteral("open")).toString(),
             QUrl::fromLocalFile(rig.Abs(file.value(QStringLiteral("path")).toString())).toString(QUrl::FullyEncoded));

    rig.Put(QStringLiteral("inbox/photo.png"), TinyPng());
    const QJsonObject picture = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                            {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/photo.png"))},
                                                            {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(picture), qPrintable(Error(picture)));
    QVERIFY(picture.value(QStringLiteral("image")).toBool());
    const QJsonObject foundPicture = rig.Do(
        disk::kFindAttachment,
        {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), picture.value(QStringLiteral("link"))}});
    QVERIFY2(Ok(foundPicture), qPrintable(Error(foundPicture)));
    QCOMPARE(
        foundPicture.value(QStringLiteral("open")).toString(),
        QUrl::fromLocalFile(rig.Abs(picture.value(QStringLiteral("path")).toString())).toString(QUrl::FullyEncoded));
}

void NotesDiskTest::FindAttachmentOpensANameWithASpaceRawAndEncoded() {
    Rig rig;
    rig.Put(kNote, "# Solo\n");
    rig.Do(disk::kScan);
    rig.Put(QStringLiteral("inbox/my doc.txt"), "space bytes");
    const QJsonObject file = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/my doc.txt"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(file), qPrintable(Error(file)));
    const QString link = file.value(QStringLiteral("link")).toString();
    const QJsonObject raw = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), link}});
    QVERIFY2(Ok(raw), qPrintable(Error(raw)));
    const QString encodedLink = QString(link).replace(QLatin1Char(' '), QStringLiteral("%20"));
    const QJsonObject encoded =
        rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), encodedLink}});
    QVERIFY2(Ok(encoded), qPrintable(Error(encoded)));
    QCOMPARE(encoded.value(QStringLiteral("open")).toString(), raw.value(QStringLiteral("open")).toString());
}

void NotesDiskTest::FindAttachmentPrefersTheAsWrittenName() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    rig.Put(kNoteDir + QStringLiteral("/a%20b.pdf"), "percent name");
    rig.Put(kNoteDir + QStringLiteral("/a b.pdf"), "space name");
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/a%20b.pdf");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QVERIFY2(Ok(found), qPrintable(Error(found)));
    QCOMPARE(found.value(QStringLiteral("open")).toString(),
             QUrl::fromLocalFile(rig.Abs(kNoteDir + QStringLiteral("/a%20b.pdf"))).toString(QUrl::FullyEncoded));
}

void NotesDiskTest::FindAttachmentOpensInATrashedNote() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QVERIFY(Ok(rig.Do(disk::kTrash, Path(kNote))));
    const QString trashedKey = QStringLiteral("trash/20261001-080000-a3f9.md");
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/photo.jpg");
    const QJsonObject found =
        rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), trashedKey}, {QStringLiteral("url"), url}});
    QVERIFY2(Ok(found), qPrintable(Error(found)));
}

void NotesDiskTest::FindAttachmentOpensInAReadOnlyNote() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNote, QByteArray(notes::kEditableBytes + 1, 'a'));
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/photo.jpg");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QVERIFY2(Ok(found), qPrintable(Error(found)));
}

void NotesDiskTest::FindAttachmentRefusesAMissingFile() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    const QJsonObject found = rig.Do(
        disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), QStringLiteral("gone.txt")}});
    QCOMPARE(Error(found), Word(disk::kCodeNotFound));
}

void NotesDiskTest::FindAttachmentRefusesAGoneNote() {
    Rig rig;
    rig.Do(disk::kScan);
    const QJsonObject found = rig.Do(
        disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), QStringLiteral("photo.jpg")}});
    QCOMPARE(Error(found), Word(disk::kCodeNotFound));
}

void NotesDiskTest::FindAttachmentRefusesEscapingTheNoteDirectory() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("escaped.txt"), "nope");
    rig.Do(disk::kScan);
    const QJsonObject found = rig.Do(
        disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), QStringLiteral("../escaped.txt")}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesASiblingNoteDirectory() {
    Rig rig;
    rig.PutFolder(kFolder, "F");
    rig.PutNote(kFolder);
    const QString siblingDir = kFolder + QStringLiteral("/20261001-080000-b7c2");
    rig.Put(kFolder + QStringLiteral("/20261001-080000-b7c2.md"), "# Sibling\n");
    rig.Put(siblingDir + QStringLiteral("/secret.txt"), "secret bytes");
    rig.Do(disk::kScan);
    const QString key = kFolder + QStringLiteral("/20261001-080000-a3f9.md");
    const QString url = QStringLiteral("../") + notes::NameOf(kFolder) + QStringLiteral("/20261001-080000-b7c2/secret.txt");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), key}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesASymlinkToAFile() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    QVERIFY(QFile::link(rig.Abs(kNoteDir + QStringLiteral("/photo.jpg")), rig.Abs(kNoteDir + QStringLiteral("/link.jpg"))));
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/link.jpg");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesASymlinkToADirectoryOnTheWay() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/real/inside.txt"), "inside bytes");
    QVERIFY(
        QFile::link(rig.Abs(kNoteDir + QStringLiteral("/real")), rig.Abs(kNoteDir + QStringLiteral("/alias"))));
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/alias/inside.txt");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesADirectory() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.MakeDir(kNoteDir + QStringLiteral("/sub"));
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/sub");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesAnExecuteBit() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/run.sh"), "echo hi\n");
    QVERIFY(QFile::setPermissions(rig.Abs(kNoteDir + QStringLiteral("/run.sh")),
                                   QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/run.sh");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesADesktopFileWithoutExecuteBit() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/app.desktop"), "[Desktop Entry]\nType=Application\nExec=/bin/true\n");
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/app.desktop");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesAShellScriptByContent() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/note.txt"), "#!/bin/sh\necho hi\n");
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/note.txt");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesAnElfByContent() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/image.pdf"), Elf64Header());
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/image.pdf");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesAShByName() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/script.sh"), "just text\n");
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/script.sh");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentRefusesWindowsAndJavaTypesByName() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    for (const QString& name : {QStringLiteral("run.bat"), QStringLiteral("setup.msi"), QStringLiteral("app.lnk"),
                                QStringLiteral("site.url"), QStringLiteral("tool.exe"), QStringLiteral("tool.jar")}) {
        rig.Put(kNoteDir + QLatin1Char('/') + name, "just text\n");
    }
    rig.Do(disk::kScan);
    for (const QString& name : {QStringLiteral("run.bat"), QStringLiteral("setup.msi"), QStringLiteral("app.lnk"),
                                QStringLiteral("site.url"), QStringLiteral("tool.exe"), QStringLiteral("tool.jar")}) {
        const QString url = notes::NameOf(kNoteDir) + QLatin1Char('/') + name;
        const QJsonObject found =
            rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
        QVERIFY2(Error(found) == Word(disk::kCodeNotSupported), qPrintable(name));
    }
}

void NotesDiskTest::FindAttachmentRefusesAHiddenFile() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(kNoteDir + QStringLiteral("/.cache/inside.txt"), "inside bytes");
    rig.Do(disk::kScan);
    for (const QString& tail : {QStringLiteral("/.note-meta"), QStringLiteral("/.cache/inside.txt")}) {
        const QString url = notes::NameOf(kNoteDir) + tail;
        const QJsonObject found =
            rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
        QVERIFY2(Error(found) == Word(disk::kCodeNotSupported), qPrintable(tail));
    }
}

void NotesDiskTest::FindAttachmentRefusesANoteDirectoryThatIsASymlink() {
    Rig rig;
    rig.Put(kNote, "# Note\n");
    rig.Put(QStringLiteral("elsewhere/photo.jpg"), "photo bytes");
    QVERIFY(QFile::link(rig.Abs(QStringLiteral("elsewhere")), rig.Abs(kNoteDir)));
    rig.Do(disk::kScan);
    const QString url = notes::NameOf(kNoteDir) + QStringLiteral("/photo.jpg");
    const QJsonObject found = rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), url}});
    QCOMPARE(Error(found), Word(disk::kCodeNotSupported));
}

void NotesDiskTest::FindAttachmentNeverLogsTheUrlOrAPath() {
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    Captured().clear();
    const QtMessageHandler previous = qInstallMessageHandler(Capture);
    {
        Rig rig;
        rig.PutNote(QStringLiteral("notes"));
        rig.Put(kNoteDir + QStringLiteral("/photo.jpg"), "not really a picture\n");
        QVERIFY(QFile::link(rig.Abs(kNoteDir + QStringLiteral("/photo.jpg")),
                             rig.Abs(kNoteDir + QStringLiteral("/MarkerLinkXq7.jpg"))));
        rig.Do(disk::kScan);
        Captured().clear();
        const QString okUrl = notes::NameOf(kNoteDir) + QStringLiteral("/photo.jpg");
        const QString symlinkUrl = notes::NameOf(kNoteDir) + QStringLiteral("/MarkerLinkXq7.jpg");
        const QString missingUrl = QStringLiteral("MarkerGoneXq7.txt");
        const QString outsideUrl = QStringLiteral("../MarkerOutsideXq7.txt");
        QVERIFY(rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), okUrl}})
                    .contains(QStringLiteral("open")));
        rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), symlinkUrl}});
        rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), missingUrl}});
        rig.Do(disk::kFindAttachment, {{QStringLiteral("key"), kNote}, {QStringLiteral("url"), outsideUrl}});
    }
    qInstallMessageHandler(previous);
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.notes.debug=false"));
    for (const Logged& line : Captured()) {
        QVERIFY2(!line.text.contains(QStringLiteral("Xq7")), qPrintable(line.text));
        QVERIFY2(!line.text.contains(QStringLiteral("photo.jpg")), qPrintable(line.text));
    }
}

void NotesDiskTest::AttachFileMakesTheDirectoryWhenMissing() {
    Rig rig;
    rig.Put(QStringLiteral("notes/20261001-080000-a3f9.md"), "# Solo\n");
    rig.Do(disk::kScan);
    rig.Put(QStringLiteral("inbox/x.txt"), "x");
    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/x.txt"))},
                                                         {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QVERIFY(rig.Has(QStringLiteral("notes/20261001-080000-a3f9/.note-meta")));
    QCOMPARE(reply.value(QStringLiteral("path")).toString(), QStringLiteral("notes/20261001-080000-a3f9/x.txt"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/x.txt")), QByteArray("x"));
}

void NotesDiskTest::AttachFileReplyCarriesLinkAndImage() {
    const QByteArray png(
        "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52"
        "\x00\x00\x00\x01\x00\x00\x00\x01\x08\x02\x00\x00\x00\x90\x77\x53"
        "\xde\x00\x00\x00\x0c\x49\x44\x41\x54\x78\x9c\x63\x60\x60\x60\x00"
        "\x00\x00\x04\x00\x01\xf6\x17\x38\x55\x00\x00\x00\x00\x49\x45\x4e"
        "\x44\xae\x42\x60\x82",
        69);

    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("inbox/photo.png"), png);
    rig.Do(disk::kScan);
    const QJsonObject picture = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                            {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/photo.png"))},
                                                            {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(picture), qPrintable(Error(picture)));
    QCOMPARE(picture.value(QStringLiteral("link")).toString(), QStringLiteral("20261001-080000-a3f9/photo-1.jpg"));
    QCOMPARE(picture.value(QStringLiteral("label")).toString(), QStringLiteral("photo-1"));
    QVERIFY(picture.value(QStringLiteral("image")).toBool());

    const QJsonObject asFile = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                          {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/photo.png"))},
                                                          {QStringLiteral("mode"), QStringLiteral("file")}});
    QVERIFY2(Ok(asFile), qPrintable(Error(asFile)));
    QVERIFY(!asFile.value(QStringLiteral("image")).toBool());
    QCOMPARE(asFile.value(QStringLiteral("label")).toString(), QStringLiteral("photo.png"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/photo.png")), png);

    rig.Put(QStringLiteral("inbox/x.png"), "plain text, not a picture");
    const QJsonObject fakePicture = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                               {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/x.png"))},
                                                               {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(fakePicture), qPrintable(Error(fakePicture)));
    QVERIFY(!fakePicture.value(QStringLiteral("image")).toBool());
}

void NotesDiskTest::AttachFilePictureBecomesAJpegWithNoExif() {
    Rig rig;
    rig.Put(QStringLiteral("notes/20261001-080000-a3f9.md"), "# Solo\n");
    rig.Do(disk::kScan);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = notes::fixtures::MakeExifJpeg(dir, QStringLiteral("photo.jpeg"));

    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), source},
                                                         {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QCOMPARE(reply.value(QStringLiteral("link")).toString(), QStringLiteral("20261001-080000-a3f9/photo.jpg"));
    QVERIFY(reply.value(QStringLiteral("image")).toBool());

    const QByteArray jpeg = rig.Get(QStringLiteral("notes/20261001-080000-a3f9/photo.jpg"));
    QVERIFY(!jpeg.contains("Exif"));

    QBuffer buffer;
    buffer.setData(jpeg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    QCOMPARE(QString::fromLatin1(reader.format()), QStringLiteral("jpeg"));
    const QImage decoded = reader.read();
    QCOMPARE(decoded.size(), QSize(20, 40));
}

void NotesDiskTest::AttachFilePictureNameCollisionUsesTheJpgName() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);
    QVERIFY(rig.Has(kNoteDir + QStringLiteral("/photo.jpg")));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage image(1, 1, QImage::Format_RGB32);
    image.fill(Qt::white);
    const QString source = dir.filePath(QStringLiteral("photo.png"));
    QVERIFY(image.save(source, "PNG"));

    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), source},
                                                         {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QCOMPARE(reply.value(QStringLiteral("link")).toString(), QStringLiteral("20261001-080000-a3f9/photo-1.jpg"));
    QVERIFY(reply.value(QStringLiteral("image")).toBool());
}

void NotesDiskTest::AttachFileKeepsGifAndSvgAsTheyAre() {
    const QByteArray gif(
        "\x47\x49\x46\x38\x39\x61\x01\x00\x01\x00\x80\x00\x00\xff\xff\xff"
        "\x00\x00\x00\x21\xf9\x04\x00\x00\x00\x00\x00\x2c\x00\x00\x00\x00"
        "\x01\x00\x01\x00\x00\x02\x02\x44\x01\x00\x3b",
        43);
    const QByteArray svg =
        "<?xml version=\"1.0\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1\" height=\"1\"/>\n";

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString gifPath = dir.filePath(QStringLiteral("dot.gif"));
    QFile gifFile(gifPath);
    QVERIFY(gifFile.open(QIODevice::WriteOnly));
    gifFile.write(gif);
    gifFile.close();
    const QString svgPath = dir.filePath(QStringLiteral("dot.svg"));
    QFile svgFile(svgPath);
    QVERIFY(svgFile.open(QIODevice::WriteOnly));
    svgFile.write(svg);
    svgFile.close();

    QMimeDatabase mime;
    QCOMPARE(mime.mimeTypeForFile(gifPath, QMimeDatabase::MatchContent).name(), QStringLiteral("image/gif"));
    QCOMPARE(mime.mimeTypeForFile(svgPath, QMimeDatabase::MatchContent).name(), QStringLiteral("image/svg+xml"));

    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);

    const QJsonObject gifReply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                            {QStringLiteral("source"), gifPath},
                                                            {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(gifReply), qPrintable(Error(gifReply)));
    QCOMPARE(gifReply.value(QStringLiteral("link")).toString(), QStringLiteral("20261001-080000-a3f9/dot.gif"));
    QVERIFY(gifReply.value(QStringLiteral("image")).toBool());
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/dot.gif")), gif);

    const QJsonObject svgReply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                            {QStringLiteral("source"), svgPath},
                                                            {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(svgReply), qPrintable(Error(svgReply)));
    QCOMPARE(svgReply.value(QStringLiteral("link")).toString(), QStringLiteral("20261001-080000-a3f9/dot.svg"));
    QVERIFY(svgReply.value(QStringLiteral("image")).toBool());
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/dot.svg")), svg);
}

void NotesDiskTest::AttachFilePictureThatDoesNotDecodeGoesInAsAFile() {
    const QByteArray broken = QByteArray::fromHex("89504E470D0A1A0A") + "not a real png";

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("broken.png"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(broken);
    file.close();

    QCOMPARE(QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchContent).name(), QStringLiteral("image/png"));

    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);

    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), path},
                                                         {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QVERIFY(!reply.value(QStringLiteral("image")).toBool());
    QCOMPARE(reply.value(QStringLiteral("label")).toString(), QStringLiteral("broken.png"));
    QCOMPARE(rig.Get(QStringLiteral("notes/20261001-080000-a3f9/broken.png")), broken);
}

void NotesDiskTest::AttachFilePictureOverTheGoalIsStillKept() {
    Rig rig(Rig::PictureGoal{1});
    rig.PutNote(QStringLiteral("notes"));
    rig.Do(disk::kScan);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString source = SaveNoisePng(dir, QStringLiteral("big.png"), QSize(1500, 1000));

    const QJsonObject reply = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                         {QStringLiteral("source"), source},
                                                         {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY2(Ok(reply), qPrintable(Error(reply)));
    QVERIFY(reply.value(QStringLiteral("image")).toBool());
    QCOMPARE(reply.value(QStringLiteral("link")).toString(), QStringLiteral("20261001-080000-a3f9/big.jpg"));

    const QByteArray jpeg = rig.Get(QStringLiteral("notes/20261001-080000-a3f9/big.jpg"));
    QBuffer buffer;
    buffer.setData(jpeg);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "jpeg");
    const QImage decoded = reader.read();
    QCOMPARE(qMax(decoded.width(), decoded.height()), 1024);
}

void NotesDiskTest::AttachFileRefusesAMissingOrUnknownMode() {
    Rig rig;
    rig.PutNote(QStringLiteral("notes"));
    rig.Put(QStringLiteral("inbox/doc.pdf"), "pdf bytes");
    rig.Do(disk::kScan);

    const QJsonObject noMode = rig.Do(
        disk::kAttachFile, {{QStringLiteral("key"), kNote}, {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/doc.pdf"))}});
    QCOMPARE(Error(noMode), Word(disk::kCodeNotSupported));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/doc.pdf")));

    const QJsonObject badMode = rig.Do(disk::kAttachFile, {{QStringLiteral("key"), kNote},
                                                            {QStringLiteral("source"), rig.Abs(QStringLiteral("inbox/doc.pdf"))},
                                                            {QStringLiteral("mode"), QStringLiteral("foo")}});
    QCOMPARE(Error(badMode), Word(disk::kCodeNotSupported));
    QVERIFY(!rig.Has(QStringLiteral("notes/20261001-080000-a3f9/doc.pdf")));
}

}  
