
#include <QtTest/QtTest>

#include <QBuffer>
#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>
#include <QTemporaryDir>

#include <algorithm>
#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/files.h"
#include "src/core/files_list.h"
#include "src/core/store.h"
#include "src/core/timeline.h"

namespace {

namespace em = haoma::desktop;
namespace files = haoma::desktop::files;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
using em::Source;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QString Alice() { return QStringLiteral("c-alice"); }
QString Bob() { return QStringLiteral("c-bob"); }
QString SenderName() { return QStringLiteral("Zebra-Quartz-report.pdf"); }
QString Caption() { return QStringLiteral("Quokka-caption"); }
QString HaomaName() { return QStringLiteral("haoma-7f3a9c11d2e4b5a6.pdf"); }
QString PickedName() { return QStringLiteral("Wombat-picked.pdf"); }

constexpr int kFileSize = 1234;

QJsonObject Chat(const QString& chatId, const QString& peerId) {
    return {{QStringLiteral("chat_id"), chatId},
            {QStringLiteral("peer_id"), peerId},
            {QStringLiteral("kind"), QStringLiteral("direct")},
            {QStringLiteral("label"), QStringLiteral("Name")},
            {QStringLiteral("retention_ttl"), 0},
            {QStringLiteral("created_at"), 1}};
}

struct FileOf {
    QString msgId;
    QString state;
    QString direction;
};

em::TimelineRow FileRow(const FileOf& file) {
    em::TimelineRow row;
    row.chatId = Alice();
    row.kind = QStringLiteral("file");
    row.msgId = file.msgId;
    row.direction = file.direction;
    row.body = {{QStringLiteral("name"), SenderName()},
                {QStringLiteral("size"), kFileSize},
                {QStringLiteral("mime"), QStringLiteral("application/pdf")},
                {QStringLiteral("state"), file.state},
                {QStringLiteral("caption"), Caption()}};
    return row;
}

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray&  ) override {}
    void ToDisk(const QJsonObject&  ) override {}

    QList<QJsonObject> haoma;
};

struct Rig {
    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    }
    [[nodiscard]] QList<QJsonObject> Out(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame);
            }
        }
        return found;
    }
    [[nodiscard]] QString LastId(std::string_view type) const {
        const QList<QJsonObject> found = Out(type);
        return found.isEmpty() ? QString() : found.last().value(QStringLiteral("id")).toString();
    }
    [[nodiscard]] QStringList Wipes() const {
        QStringList ids;
        for (const QJsonObject& frame : Out(wire::kWipeOpenTransient)) {
            ids.append(frame.value(QStringLiteral("payload")).toObject().value(QStringLiteral("msg_id")).toString());
        }
        return ids;
    }
    void System(std::string_view event) { dispatcher.OnAction(Source::System, event); }
    void Mode(std::string_view mode) {
        const QJsonObject line{{QStringLiteral("event"), Word(keeper::kModeChanged)},
                               {QStringLiteral("mode"), Word(mode)},
                               {QStringLiteral("reason"), QStringLiteral("idle")}};
        dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
    }
    void Select(const QString& chatId) {
        dispatcher.OnAction(Source::Person, person::kSelectChat, {{QStringLiteral("chat_id"), chatId}});
    }
    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        Frame(wire::kChatsListed, LastId(wire::kListChats),
              {{QStringLiteral("chats"), QJsonArray{Chat(Alice(), QStringLiteral("p-alice")),
                                                    Chat(Bob(), QStringLiteral("p-bob"))}}});
        Select(Alice());
        store.timeline.chats[Alice()].rows = {
            FileRow({.msgId = QStringLiteral("m-ready"), .state = QStringLiteral("ready"), .direction = QStringLiteral("in")}),
            FileRow({.msgId = QStringLiteral("m-two"), .state = QStringLiteral("ready"), .direction = QStringLiteral("in")}),
            FileRow({.msgId = QStringLiteral("m-mine"), .state = QStringLiteral("ready"), .direction = QStringLiteral("out")}),
            FileRow({.msgId = QStringLiteral("m-failed"),
                     .state = QStringLiteral("failed_transient"),
                     .direction = QStringLiteral("in")})};
        outbox.haoma.clear();
    }
    void Open(const QString& msgId) {
        dispatcher.OnAction(Source::Person, person::kOpenFile,
                            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), msgId}});
    }
    void Ready(const QString& id, bool matches) {
        Frame(wire::kFileOpenReady, id,
              {{QStringLiteral("full_path"), QStringLiteral("/data/files/open/r4nd0m.pdf")},
               {QStringLiteral("sniffed_mime"), QStringLiteral("application/pdf")},
               {QStringLiteral("mime_matches"), matches}});
    }
    void Save(const QString& dir, const QString& name) {
        dispatcher.OnAction(Source::Person, person::kSaveFile,
                            {{QStringLiteral("chat_id"), Alice()},
                             {QStringLiteral("msg_id"), QStringLiteral("m-ready")},
                             {QStringLiteral("dest_dir"), dir},
                             {QStringLiteral("name"), name}});
    }
    void Pictures() {
        Messenger();
        for (const char* msgId : {"m-p1", "m-p2", "m-p3"}) {
            em::TimelineRow row = FileRow(
                {.msgId = QString::fromLatin1(msgId), .state = QStringLiteral("ready"), .direction = QStringLiteral("in")});
            row.body.insert(QStringLiteral("mime"), QStringLiteral("image/png"));
            store.timeline.chats[Alice()].rows.append(row);
        }
    }
    void InView(const QStringList& msgIds) {
        dispatcher.OnAction(Source::Person, person::kTimelineInView,
                            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_ids"), QJsonArray::fromStringList(msgIds)}});
    }
    [[nodiscard]] QStringList Asked() const {
        QStringList ids;
        for (const QJsonObject& frame : Out(wire::kImageStream)) {
            ids.append(frame.value(QStringLiteral("payload")).toObject().value(QStringLiteral("msg_id")).toString());
        }
        return ids;
    }
    void Picture(const QString& id, const QByteArray& bytes, bool matches = true) {
        Frame(wire::kImageStreamReady, id,
              {{QStringLiteral("bytes_b64"), QString::fromLatin1(bytes.toBase64())},
               {QStringLiteral("sniffed_mime"), QStringLiteral("image/png")},
               {QStringLiteral("mime_matches"), matches}});
    }
    void Refuse(const QString& id, const char* code) {
        Frame(wire::kError, id, {{QStringLiteral("code"), QString::fromLatin1(code)}});
    }
    void View(const QString& msgId) {
        constexpr int kScreenSide = 1920;
        dispatcher.OnAction(Source::Person, person::kViewImage,
                            {{QStringLiteral("chat_id"), Alice()},
                             {QStringLiteral("msg_id"), msgId},
                             {QStringLiteral("max_side"), kScreenSide}});
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
};

QByteArray Png() {
    constexpr int kSide = 8;
    constexpr QRgb kFill = 0xff3366ccU;
    QImage image(kSide, kSide, QImage::Format_RGB32);
    image.fill(kFill);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter(&buffer, "png").write(image);
    return bytes;
}

QString P1() { return QStringLiteral("m-p1"); }
QString P2() { return QStringLiteral("m-p2"); }
QString P3() { return QStringLiteral("m-p3"); }

void CopyOf(Rig& rig, const QString& msgId) {
    rig.dispatcher.OnAction(Source::Person, person::kCopyImage,
                            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), msgId}});
}

void Answer(Rig& rig, const char* sniffed, const QByteArray& bytes) {
    rig.Frame(wire::kImageStreamReady, rig.LastId(wire::kImageStream),
              {{QStringLiteral("bytes_b64"), QString::fromLatin1(bytes.toBase64())},
               {QStringLiteral("sniffed_mime"), QString::fromLatin1(sniffed)},
               {QStringLiteral("mime_matches"), true}});
}

QByteArray Encoded(const QImage& image, const char* format) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter(&buffer, format).write(image);
    return bytes;
}

QImage Tagged() {
    constexpr int kSide = 8;
    constexpr QRgb kFill = 0xff3366ccU;
    QImage image(kSide, kSide, QImage::Format_RGB32);
    image.fill(kFill);
    image.setText(QStringLiteral("GPS"), QStringLiteral("48.8584,2.2945"));
    image.setColorSpace(QColorSpace(QColorSpace::AdobeRgb));
    return image;
}

QByteArray TaggedJpeg() {
    const QByteArray tiff = QByteArrayLiteral(
        "II\x2a\x00\x08\x00\x00\x00"                         
        "\x01\x00"                                          
        "\x25\x88\x04\x00\x01\x00\x00\x00\x1a\x00\x00\x00"  
        "\x00\x00\x00\x00"                                  
        "\x01\x00"                                          
        "\x01\x00\x02\x00\x02\x00\x00\x00N\x00\x00\x00"     
        "\x00\x00\x00\x00");
    constexpr int kExifHeader = 8;  
    const auto length = static_cast<int>(tiff.size()) + kExifHeader;
    QByteArray app1 = QByteArrayLiteral("\xff\xe1");
    constexpr int kByteBits = 8;
    constexpr int kLowByte = 0xff;
    app1.append(static_cast<char>(length >> kByteBits));
    app1.append(static_cast<char>(length & kLowByte));
    app1.append(QByteArrayLiteral("Exif\x00\x00"));
    app1.append(tiff);
    QByteArray jpeg = Encoded(Tagged(), "jpeg");
    jpeg.insert(2, app1);
    return jpeg;
}

QString NotCopied() { return QStringLiteral("The picture could not be copied."); }

QString Old() { return QStringLiteral("m-old"); }
QString OldPdf() { return QStringLiteral("m-old-pdf"); }
QString OldDl() { return QStringLiteral("m-old-dl"); }
QString PngMime() { return QStringLiteral("image/png"); }
QString PdfMime() { return QStringLiteral("application/pdf"); }

constexpr qint64 kListedSize = 4321;
constexpr qint64 kListedTs = 1765000000;
constexpr qsizetype kListedRows = 4;

struct ListedOf {
    QString msgId;
    QString mime;
    QString state;
    QString direction;
};

QJsonObject ListedFile(const ListedOf& of) {
    return {{QStringLiteral("msg_id"), of.msgId},
            {QStringLiteral("direction"), of.direction},
            {QStringLiteral("original_name"), SenderName()},
            {QStringLiteral("mime"), of.mime},
            {QStringLiteral("size"), kListedSize},
            {QStringLiteral("display_ts"), kListedTs},
            {QStringLiteral("state"), of.state},
            {QStringLiteral("delivery_state"), QStringLiteral("delivered")},
            {QStringLiteral("deletable"), of.direction == QStringLiteral("out")}};
}

QJsonArray ListedFiles() {
    const QString ready = QStringLiteral("ready");
    return {ListedFile({.msgId = Old(), .mime = PngMime(), .state = ready, .direction = QStringLiteral("in")}),
            ListedFile({.msgId = OldPdf(), .mime = PdfMime(), .state = ready, .direction = QStringLiteral("out")}),
            ListedFile({.msgId = OldDl(),
                        .mime = PngMime(),
                        .state = QStringLiteral("downloading"),
                        .direction = QStringLiteral("in")}),
            ListedFile({.msgId = QStringLiteral("m-ready"),
                        .mime = PdfMime(),
                        .state = ready,
                        .direction = QStringLiteral("in")})};
}

void ViewFiles(Rig& rig, const QString& chatId) {
    rig.dispatcher.OnAction(Source::Person, person::kViewFiles, {{QStringLiteral("chat_id"), chatId}});
}

void AnswerList(Rig& rig, const QString& id, const QString& chatId) {
    rig.Frame(wire::kFilesList, id, {{QStringLiteral("chat_id"), chatId}, {QStringLiteral("files"), ListedFiles()}});
}

void ListOpen(Rig& rig) {
    rig.Messenger();
    ViewFiles(rig, Alice());
    AnswerList(rig, rig.LastId(wire::kListFiles), Alice());
    rig.outbox.haoma.clear();
}

void SaveOf(Rig& rig, const QString& msgId) {
    rig.dispatcher.OnAction(Source::Person, person::kSaveFile,
                            {{QStringLiteral("chat_id"), Alice()},
                             {QStringLiteral("msg_id"), msgId},
                             {QStringLiteral("dest_dir"), QStringLiteral("/tmp")},
                             {QStringLiteral("name"), PickedName()}});
}

void Tombstone(Rig& rig, const QString& msgId) {
    rig.Frame(wire::kTimelineEvent, QString(),
              {{QStringLiteral("event"), QJsonObject{{QStringLiteral("chat_id"), Alice()},
                                                     {QStringLiteral("msg_id"), msgId},
                                                     {QStringLiteral("kind"), QStringLiteral("file")},
                                                     {QStringLiteral("direction"), QStringLiteral("in")},
                                                     {QStringLiteral("deleted_at"), 1}}}});
}

[[nodiscard]] bool IsListed(const Rig& rig, const QString& msgId) {
    return std::ranges::any_of(rig.store.files.list.rows, [&msgId](const em::FileEntry& row) { return row.msgId == msgId; });
}

bool WriteHaomaFile(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("haoma bytes") > 0;
}

QByteArray ReadAll(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
    CapturedLog().append(message);
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

}  

class FilesTest : public QObject {
    Q_OBJECT

   private slots:
    void GatesFollowStateDirectionAndRow();
    void SafeNameKeepsAPlainBaseName();
    void ActionsSendTheWireShapes();
    void ActionsCheckAgainAtTheClick();
    void OpenReadyGoesToTheView();
    void LateOpenReadyAfterSelectChatAsksTheWipe();
    void LateOpenReadyAfterALockAsksTheWipe();
    void LateOpenReadyAfterComingBackAsksTheWipe();
    void LateOpenReadyAfterALockAloneAsksTheWipe();
    void DeletedOrClearedChatsOpenCopiesGo();
    void DeletedRowsOpenCopyGoes();
    void CancelOpenAsksTheWipe();
    void ReplacedOpenAsksNoWipe();
    void SelectChatAsksEachWipeOnce();
    void WipesNotWrittenGoAtTheNextWelcome();
    void ConnectionLostMovesTheOpensToTheWipes();
    void EveryLockMovesTheOpenCopies();
    void KeeperGoneMovesTheOpenCopies();
    void FileSavedRenamesToThePickedName();
    void FileSavedReplacesAnExistingFile();
    void FailedRenameKeepsHaomasFile();
    void NoRenameAfterALock();
    void RefusalWordsForEachCode();
    void NoNameCaptionOrPathInTheLog();
    void WantsImageFollowsStateMimeAndHeld();
    void OneOutNewestFirstTheNextOnEachAnswer();
    void OnlyRowsInViewAreAsked();
    void ARowTurningReadyInViewIsAsked();
    void SelectChatDropsThePicturesOfAnotherChatOnly();
    void EveryLockDropsThePictures();
    void ConnectionLostEndsTheImageStreams();
    void HeldPicturesAreCapped();
    void KeeperGoneDropsThePictures();
    void TombstoneAndRemovalDropThePicture();
    void LateReplyMatchesNothing();
    void CorruptOrMismatchedGoesToNoImage();
    void ViewerAsksItsOwnPicture();
    void NoNameOrCaptionInThePicturesLog();
    void CopyImagePutsPixelsOnly_data();
    void CopyImagePutsPixelsOnly();
    void CopyImageLateReplyIsDropped();
    void CopyImageRefusedPutsNothing();
    void CopyImageNotWrittenSaysSoNow();
    void ListRowsKeepEveryField();
    void ListTakesOnlyTheReplyToTheOneOut();
    void ListOfAnotherChatIsDropped();
    void ListRefusedNotWrittenOrLostFails();
    void ListGoesAtChatChangeAndEveryLock();
    void ListGoesAtChatClearedAndDeleted();
    void DeletedRowLeavesTheList();
    void ListedRowPassesTheGates();
    void ListedRowRefusedByTheGates();
    void SentReadyRowSavesAs();
    void ListedWhenTodayOrAnotherDay();
};

void FilesTest::GatesFollowStateDirectionAndRow() {
    const auto row = [](const QString& state, const QString& direction) {
        return FileRow({.msgId = QStringLiteral("m"), .state = state, .direction = direction});
    };
    const QString in = QStringLiteral("in");
    const QString out = QStringLiteral("out");
    QVERIFY(files::CanOpen(row(QStringLiteral("ready"), in)));
    QVERIFY(files::CanOpen(row(QStringLiteral("ready"), out)));
    QVERIFY(files::CanSaveAs(row(QStringLiteral("ready"), in)));
    QVERIFY(files::CanSaveAs(row(QStringLiteral("ready"), out)));
    QVERIFY(!files::CanRetry(row(QStringLiteral("ready"), in)));
    for (const char* state : {"pending", "downloading", "awaiting_key", "failed_transient", "failed_permanent",
                              "expired", ""}) {
        QVERIFY2(!files::CanOpen(row(QString::fromLatin1(state), in)), state);
        QVERIFY2(!files::CanSaveAs(row(QString::fromLatin1(state), in)), state);
        QCOMPARE(files::CanRetry(row(QString::fromLatin1(state), in)), QByteArray(state) == "failed_transient");
    }
    em::TimelineRow deleted = row(QStringLiteral("ready"), in);
    deleted.deletedAt = 1;
    QVERIFY(!files::CanOpen(deleted) && !files::CanSaveAs(deleted));
    em::TimelineRow deletedFailed = row(QStringLiteral("failed_transient"), in);
    deletedFailed.deletedAt = 1;
    QVERIFY(!files::CanRetry(deletedFailed));
    em::TimelineRow unreadable = row(QStringLiteral("ready"), in);
    unreadable.decryptFailed = true;
    QVERIFY(!files::CanOpen(unreadable) && !files::CanSaveAs(unreadable));
    em::TimelineRow text = row(QStringLiteral("ready"), in);
    text.kind = QStringLiteral("text");
    QVERIFY(!files::CanOpen(text) && !files::CanSaveAs(text));
    em::TimelineRow textFailed = row(QStringLiteral("failed_transient"), in);
    textFailed.kind = QStringLiteral("text");
    QVERIFY(!files::CanRetry(textFailed));
}

void FilesTest::SafeNameKeepsAPlainBaseName() {
    QCOMPARE(files::SafeName(QStringLiteral("report.pdf")), QStringLiteral("report.pdf"));
    QCOMPARE(files::SafeName(QStringLiteral("../../etc/passwd")), QStringLiteral("passwd"));
    QCOMPARE(files::SafeName(QStringLiteral("C:\\Users\\x\\photo.jpg")), QStringLiteral("photo.jpg"));
    QCOMPARE(files::SafeName(QStringLiteral("a\tb\nc.txt")), QStringLiteral("abc.txt"));
    QCOMPARE(files::SafeName(QStringLiteral("doc\u202Efdp.exe")), QStringLiteral("docfdp.exe"));
    QCOMPARE(files::SafeName(QStringLiteral("\u2066x.txt")), QStringLiteral("x.txt"));
    QCOMPARE(files::SafeName(QStringLiteral("a\U000E0001b\U000E0041c.txt")), QStringLiteral("abc.txt"));
    QCOMPARE(files::SafeName(QStringLiteral(".bashrc")), QStringLiteral("bashrc"));
    QCOMPARE(files::SafeName(QStringLiteral("..")), QStringLiteral("attachment"));
    QCOMPARE(files::SafeName(QStringLiteral("dir/")), QStringLiteral("attachment"));
    QCOMPARE(files::SafeName(QString()), QStringLiteral("attachment"));
}

void FilesTest::ActionsSendTheWireShapes() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    QCOMPARE(rig.Out(wire::kOpenFile).size(), 1);
    QCOMPARE(rig.Out(wire::kOpenFile).at(0).value(QStringLiteral("payload")).toObject(),
             (QJsonObject{{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), QStringLiteral("m-ready")}}));
    QCOMPARE(rig.store.files.opens.value(QStringLiteral("m-ready")).requestId, rig.LastId(wire::kOpenFile));

    rig.Save(QStringLiteral("/home/x/Downloads"), PickedName());
    QCOMPARE(rig.Out(wire::kSaveFile).size(), 1);
    QCOMPARE(rig.Out(wire::kSaveFile).at(0).value(QStringLiteral("payload")).toObject(),
             (QJsonObject{{QStringLiteral("chat_id"), Alice()},
                          {QStringLiteral("msg_id"), QStringLiteral("m-ready")},
                          {QStringLiteral("dest_dir"), QStringLiteral("/home/x/Downloads")}}));
    QCOMPARE(rig.store.files.saves.value(rig.LastId(wire::kSaveFile)).wantedName, PickedName());

    rig.dispatcher.OnAction(Source::Person, person::kRetryDownload,
                            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), QStringLiteral("m-failed")}});
    QCOMPARE(rig.Out(wire::kRetryFiles).size(), 1);
    QCOMPARE(rig.Out(wire::kRetryFiles).at(0).value(QStringLiteral("payload")).toObject(), QJsonObject{});
}

void FilesTest::ActionsCheckAgainAtTheClick() {
    Rig rig;
    rig.Messenger();
    rig.dispatcher.OnAction(Source::Person, person::kSaveFile,
                            {{QStringLiteral("chat_id"), Alice()},
                             {QStringLiteral("msg_id"), QStringLiteral("m-failed")},
                             {QStringLiteral("dest_dir"), QStringLiteral("/tmp")},
                             {QStringLiteral("name"), PickedName()}});
    rig.dispatcher.OnAction(Source::Person, person::kRetryDownload,
                            {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("msg_id"), QStringLiteral("m-ready")}});
    rig.Open(QStringLiteral("m-failed"));
    rig.Open(QStringLiteral("m-gone"));
    rig.Save(QStringLiteral("/tmp"), QStringLiteral("../x.pdf"));
    rig.Save(QString(), PickedName());
    rig.Select(Bob());
    rig.Open(QStringLiteral("m-ready"));
    rig.Select(Alice());
    rig.store.lock.mode = Word(keeper::kModeSoftLock);
    rig.Open(QStringLiteral("m-ready"));
    QVERIFY(rig.Out(wire::kOpenFile).isEmpty());
    QVERIFY(rig.Out(wire::kSaveFile).isEmpty());
    QVERIFY(rig.Out(wire::kRetryFiles).isEmpty());
    QVERIFY(rig.store.files.opens.isEmpty());
}

void FilesTest::OpenReadyGoesToTheView() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), false);
    const em::OpenReady& ready = rig.store.files.ready;
    QCOMPARE(ready.count, std::uint64_t{1});
    QCOMPARE(ready.chatId, Alice());
    QCOMPARE(ready.msgId, QStringLiteral("m-ready"));
    QCOMPARE(ready.path, QStringLiteral("/data/files/open/r4nd0m.pdf"));
    QCOMPARE(ready.declaredMime, QStringLiteral("application/pdf"));
    QCOMPARE(ready.sniffedMime, QStringLiteral("application/pdf"));
    QVERIFY(!ready.mimeMatches);
    QCOMPARE(rig.store.files.transients, QStringList{QStringLiteral("m-ready")});
    QVERIFY(rig.store.files.opens.isEmpty());
    QVERIFY(rig.Wipes().isEmpty());
}

void FilesTest::LateOpenReadyAfterSelectChatAsksTheWipe() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    const QString id = rig.LastId(wire::kOpenFile);
    rig.Select(Bob());
    rig.Ready(id, true);
    QCOMPARE(rig.store.files.ready.count, std::uint64_t{0});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
    QVERIFY(rig.store.files.wipeAsk.isEmpty());
    QVERIFY(rig.store.files.transients.isEmpty());
    rig.Select(Alice());
    rig.Select(Bob());
    QCOMPARE(rig.Wipes().size(), 1);
}

void FilesTest::LateOpenReadyAfterComingBackAsksTheWipe() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    const QString id = rig.LastId(wire::kOpenFile);
    rig.Select(Bob());
    rig.Select(Alice());
    rig.Ready(id, true);
    QCOMPARE(rig.store.files.ready.count, std::uint64_t{0});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
}

void FilesTest::LateOpenReadyAfterALockAloneAsksTheWipe() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    const QString id = rig.LastId(wire::kOpenFile);
    QVERIFY(!files::TakeLock(rig.store, false));
    QCOMPARE(rig.store.timeline.openChat, Alice());
    rig.Ready(id, true);
    QCOMPARE(rig.store.files.ready.count, std::uint64_t{0});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
}

void FilesTest::DeletedOrClearedChatsOpenCopiesGo() {
    for (const std::string_view type : {wire::kChatDeleted, wire::kChatCleared}) {
        Rig rig;
        rig.Messenger();
        rig.Open(QStringLiteral("m-ready"));
        rig.Ready(rig.LastId(wire::kOpenFile), true);
        rig.Frame(type, QString(), {{QStringLiteral("chat_id"), Alice()}});
        const QByteArray name(type.data(), static_cast<qsizetype>(type.size()));
        QVERIFY2(rig.Wipes() == QStringList{QStringLiteral("m-ready")}, name.constData());
        QVERIFY2(rig.store.files.transients.isEmpty(), name.constData());
    }
}

void FilesTest::DeletedRowsOpenCopyGoes() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.Open(QStringLiteral("m-two"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.Frame(wire::kTimelineEvent, QString(),
              {{QStringLiteral("event"), QJsonObject{{QStringLiteral("chat_id"), Alice()},
                                                     {QStringLiteral("msg_id"), QStringLiteral("m-ready")},
                                                     {QStringLiteral("kind"), QStringLiteral("file")},
                                                     {QStringLiteral("direction"), QStringLiteral("in")},
                                                     {QStringLiteral("deleted_at"), 1}}}});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
    constexpr int kRecvSeq = 7;
    for (em::TimelineRow& row : rig.store.timeline.chats[Alice()].rows) {
        if (row.msgId == QStringLiteral("m-two")) {
            row.recvSeq = kRecvSeq;
        }
    }
    rig.Frame(wire::kTimelineEventDeleted, QString(),
              {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvSeq}});
    QCOMPARE(rig.Wipes(), (QStringList{QStringLiteral("m-ready"), QStringLiteral("m-two")}));
    QVERIFY(rig.store.files.transients.isEmpty());
}

void FilesTest::CancelOpenAsksTheWipe() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.dispatcher.OnAction(Source::Person, person::kCancelOpen, {{QStringLiteral("msg_id"), QStringLiteral("m-ready")}});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
    QVERIFY(rig.store.files.transients.isEmpty());
    rig.dispatcher.OnAction(Source::Person, person::kCancelOpen, {{QStringLiteral("msg_id"), QStringLiteral("m-ready")}});
    QCOMPARE(rig.Wipes().size(), 1);
}

void FilesTest::LateOpenReadyAfterALockAsksTheWipe() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    const QString id = rig.LastId(wire::kOpenFile);
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(rig.Wipes().isEmpty());
    rig.Ready(id, true);
    QCOMPARE(rig.store.files.ready.count, std::uint64_t{0});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
}

void FilesTest::ReplacedOpenAsksNoWipe() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    const QString first = rig.LastId(wire::kOpenFile);
    rig.Open(QStringLiteral("m-ready"));
    const QString second = rig.LastId(wire::kOpenFile);
    QVERIFY(first != second);
    rig.Ready(first, true);
    QVERIFY(rig.Wipes().isEmpty());
    QCOMPARE(rig.store.files.ready.count, std::uint64_t{0});
    rig.Ready(second, true);
    QCOMPARE(rig.store.files.ready.count, std::uint64_t{1});
    QVERIFY(rig.Wipes().isEmpty());
}

void FilesTest::SelectChatAsksEachWipeOnce() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.Open(QStringLiteral("m-two"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.Select(Alice());
    QVERIFY(rig.Wipes().isEmpty());
    rig.Select(Bob());
    QCOMPARE(rig.Wipes(), (QStringList{QStringLiteral("m-ready"), QStringLiteral("m-two")}));
    QVERIFY(rig.store.files.transients.isEmpty());
    QVERIFY(rig.store.files.wipeAsk.isEmpty());
    rig.Select(Alice());
    rig.Select(Bob());
    QCOMPARE(rig.Wipes().size(), 2);
}

void FilesTest::WipesNotWrittenGoAtTheNextWelcome() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.Open(QStringLiteral("m-two"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.System(system_events::kHaomaConnectionLost);
    rig.Select(Bob());
    QVERIFY(rig.Wipes().isEmpty());
    QCOMPARE(rig.store.files.wipeAsk, (QStringList{QStringLiteral("m-ready"), QStringLiteral("m-two")}));
    rig.System(system_events::kHaomaConnectionMade);
    rig.Frame(wire::kWelcome, rig.LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    QCOMPARE(rig.Wipes(), (QStringList{QStringLiteral("m-ready"), QStringLiteral("m-two")}));
    QVERIFY(rig.store.files.wipeAsk.isEmpty());
}

void FilesTest::ConnectionLostMovesTheOpensToTheWipes() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Save(QStringLiteral("/tmp"), PickedName());
    QVERIFY(!rig.store.files.opens.isEmpty());
    QVERIFY(!rig.store.files.saves.isEmpty());
    rig.System(system_events::kHaomaConnectionLost);
    QVERIFY(rig.store.files.opens.isEmpty());
    QVERIFY(rig.store.files.saves.isEmpty());
    QCOMPARE(rig.store.files.wipeAsk, QStringList{QStringLiteral("m-ready")});
    rig.System(system_events::kHaomaConnectionMade);
    rig.Frame(wire::kWelcome, rig.LastId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
}

void FilesTest::EveryLockMovesTheOpenCopies() {
    for (const std::string_view mode : {keeper::kModeSoftLock, keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Messenger();
        rig.Open(QStringLiteral("m-ready"));
        rig.Ready(rig.LastId(wire::kOpenFile), true);
        rig.Save(QStringLiteral("/tmp"), PickedName());
        rig.Mode(mode);
        const QByteArray name(mode.data(), static_cast<qsizetype>(mode.size()));
        QVERIFY2(rig.store.files.transients.isEmpty(), name.constData());
        QVERIFY2(rig.store.files.saves.isEmpty(), name.constData());
        QVERIFY2(rig.store.files.ready.path.isEmpty(), name.constData());
        QCOMPARE(rig.store.files.ready.count, std::uint64_t{1});
        if (mode == keeper::kModeSoftLock) {
            QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
            QVERIFY(rig.store.files.wipeAsk.isEmpty());
        }
    }
}

void FilesTest::KeeperGoneMovesTheOpenCopies() {
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), true);
    rig.Save(QStringLiteral("/tmp"), PickedName());
    rig.System(system_events::kKeeperGone);
    QCOMPARE(rig.Wipes(), QStringList{QStringLiteral("m-ready")});
    QVERIFY(rig.store.files.transients.isEmpty());
    QVERIFY(rig.store.files.saves.isEmpty());
}

void FilesTest::FileSavedRenamesToThePickedName() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Rig rig;
    rig.Messenger();
    rig.Save(dir.path(), PickedName());
    const QString haomaPath = dir.filePath(HaomaName());
    QVERIFY(WriteHaomaFile(haomaPath));
    rig.Frame(wire::kFileSaved, rig.LastId(wire::kSaveFile), {{QStringLiteral("full_path"), haomaPath}});
    QVERIFY(!QFile::exists(haomaPath));
    QCOMPARE(ReadAll(dir.filePath(PickedName())), QByteArray("haoma bytes"));
    QCOMPARE(rig.store.files.words, QStringLiteral("Saved."));
    QCOMPARE(rig.store.files.wordsCount, std::uint64_t{1});
    QVERIFY(rig.store.files.saves.isEmpty());
}

void FilesTest::FileSavedReplacesAnExistingFile() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        QFile old(dir.filePath(PickedName()));
        QVERIFY(old.open(QIODevice::WriteOnly) && old.write("old") > 0);
    }
    Rig rig;
    rig.Messenger();
    rig.Save(dir.path(), PickedName());
    const QString haomaPath = dir.filePath(HaomaName());
    QVERIFY(WriteHaomaFile(haomaPath));
    rig.Frame(wire::kFileSaved, rig.LastId(wire::kSaveFile), {{QStringLiteral("full_path"), haomaPath}});
    QVERIFY(!QFile::exists(haomaPath));
    QCOMPARE(ReadAll(dir.filePath(PickedName())), QByteArray("haoma bytes"));
    QCOMPARE(rig.store.files.words, QStringLiteral("Saved."));
}

void FilesTest::FailedRenameKeepsHaomasFile() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(PickedName() + QStringLiteral("/inside")));
    Rig rig;
    rig.Messenger();
    rig.Save(dir.path(), PickedName());
    const QString haomaPath = dir.filePath(HaomaName());
    QVERIFY(WriteHaomaFile(haomaPath));
    rig.Frame(wire::kFileSaved, rig.LastId(wire::kSaveFile), {{QStringLiteral("full_path"), haomaPath}});
    QCOMPARE(ReadAll(haomaPath), QByteArray("haoma bytes"));
    QCOMPARE(rig.store.files.words, QStringLiteral("Saved as %1.").arg(HaomaName()));
}

void FilesTest::NoRenameAfterALock() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Rig rig;
    rig.Messenger();
    rig.Save(dir.path(), PickedName());
    const QString id = rig.LastId(wire::kSaveFile);
    rig.Mode(keeper::kModeSoftLock);
    const QString haomaPath = dir.filePath(HaomaName());
    QVERIFY(WriteHaomaFile(haomaPath));
    rig.Frame(wire::kFileSaved, id, {{QStringLiteral("full_path"), haomaPath}});
    QVERIFY(QFile::exists(haomaPath));
    QVERIFY(!QFile::exists(dir.filePath(PickedName())));
    QVERIFY(rig.store.files.words.isEmpty());
}

void FilesTest::RefusalWordsForEachCode() {
    const QList<std::pair<QString, QString>> words{
        {QStringLiteral("not_ready"), QStringLiteral("The file is not ready.")},
        {QStringLiteral("unknown_msg"), QStringLiteral("The file is gone.")},
        {QStringLiteral("dest_missing"), QStringLiteral("That folder is gone.")},
        {QStringLiteral("dest_not_dir"), QStringLiteral("That folder is gone.")},
        {QStringLiteral("write_failed"), QStringLiteral("The file could not be written.")},
        {QStringLiteral("unseal_failed"), QStringLiteral("The file could not be read.")},
        {QStringLiteral("dest_stat_failed"), QStringLiteral("That folder is gone.")},
        {QStringLiteral("internal"), QStringLiteral("Something went wrong.")},
        {QStringLiteral("wrong_chat"), QStringLiteral("the message is in another chat")},
        {QStringLiteral("name_failed"), QStringLiteral("could not name the file")},
        {QStringLiteral("stage_failed"), QStringLiteral("could not prepare the file")},
        {QStringLiteral("build_failed"), QStringLiteral("could not build the message")},
        {QStringLiteral("storage_error"), QStringLiteral("could not store the file")}};
    Rig rig;
    rig.Messenger();
    for (const auto& [code, expected] : words) {
        rig.Save(QStringLiteral("/tmp"), PickedName());
        rig.Frame(wire::kError, rig.LastId(wire::kSaveFile),
                  {{QStringLiteral("code"), code}, {QStringLiteral("message"), QStringLiteral("stat /tmp/secret")}});
        QCOMPARE(rig.store.files.words, expected);
    }
    QVERIFY(rig.store.files.saves.isEmpty());
    rig.Open(QStringLiteral("m-ready"));
    rig.Frame(wire::kError, rig.LastId(wire::kOpenFile), {{QStringLiteral("code"), QStringLiteral("not_ready")}});
    QCOMPARE(rig.store.files.words, QStringLiteral("The file is not ready."));
    QVERIFY(rig.store.files.opens.isEmpty());
}

void FilesTest::NoNameCaptionOrPathInTheLog() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const LogCapture capture;
    Rig rig;
    rig.Messenger();
    rig.Open(QStringLiteral("m-ready"));
    rig.Ready(rig.LastId(wire::kOpenFile), false);
    rig.Save(dir.path(), PickedName());
    const QString haomaPath = dir.filePath(HaomaName());
    QVERIFY(WriteHaomaFile(haomaPath));
    rig.Frame(wire::kFileSaved, rig.LastId(wire::kSaveFile), {{QStringLiteral("full_path"), haomaPath}});
    rig.Save(dir.path(), PickedName());
    rig.Frame(wire::kError, rig.LastId(wire::kSaveFile),
              {{QStringLiteral("code"), QStringLiteral("write_failed")},
               {QStringLiteral("message"), QStringLiteral("write ") + dir.path()}});
    rig.Select(Bob());
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        for (const QString& secret : {SenderName(), Caption(), HaomaName(), PickedName(), dir.path(),
                                      QStringLiteral("r4nd0m"), QStringLiteral("/data/files")}) {
            QVERIFY2(!line.contains(secret), qPrintable(line));
        }
    }
}

void FilesTest::WantsImageFollowsStateMimeAndHeld() {
    Rig rig;
    rig.Pictures();
    const auto wants = [&rig](const QString& msgId) {
        for (const em::TimelineRow& row : rig.store.timeline.chats[Alice()].rows) {
            if (row.msgId == msgId) {
                return files::WantsImage(rig.store, row);
            }
        }
        return false;
    };
    QVERIFY(wants(P1()));
    QVERIFY(!wants(QStringLiteral("m-ready")));
    constexpr qsizetype kP2Row = 5;
    em::TimelineRow& p2 = rig.store.timeline.chats[Alice()].rows[kP2Row];
    QCOMPARE(p2.msgId, P2());
    p2.body.insert(QStringLiteral("state"), QStringLiteral("downloading"));
    QVERIFY(!wants(P2()));
    p2.body.insert(QStringLiteral("state"), QStringLiteral("ready"));
    p2.body.insert(QStringLiteral("mime"), QStringLiteral("image/svg+xml"));
    QVERIFY(!wants(P2()));
    p2.body.insert(QStringLiteral("mime"), QStringLiteral("image/webp"));
    QVERIFY(wants(P2()));
    p2.deletedAt = 1;
    QVERIFY(!wants(P2()));
    rig.store.files.images.insert(P1(), QImage(1, 1, QImage::Format_RGB32));
    QVERIFY(!wants(P1()));
    rig.store.files.noImage.insert(P3());
    QVERIFY(!wants(P3()));
}

void FilesTest::OneOutNewestFirstTheNextOnEachAnswer() {
    Rig rig;
    rig.Pictures();
    rig.InView({P1(), P2(), P3()});
    QCOMPARE(rig.Asked(), QStringList{P3()});
    rig.InView({P1(), P2(), P3(), QStringLiteral("m-ready")});
    QCOMPARE(rig.Asked(), QStringList{P3()});
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    QVERIFY(rig.store.files.images.contains(P3()));
    QCOMPARE(rig.Asked(), (QStringList{P3(), P2()}));
    rig.Refuse(rig.LastId(wire::kImageStream), "not_ready");
    QVERIFY(rig.store.files.noImage.contains(P2()));
    QCOMPARE(rig.Asked(), (QStringList{P3(), P2(), P1()}));
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.InView({P1(), P2(), P3()});
    QCOMPARE(rig.Asked().size(), 3);
    QVERIFY(rig.store.files.imageOut.requestId.isEmpty());
}

void FilesTest::OnlyRowsInViewAreAsked() {
    Rig rig;
    rig.Pictures();
    rig.InView({});
    QVERIFY(rig.Asked().isEmpty());
    rig.InView({P1(), QStringLiteral("m-ready")});
    QCOMPARE(rig.Asked(), QStringList{P1()});
    rig.dispatcher.OnAction(Source::Person, person::kTimelineInView,
                            {{QStringLiteral("chat_id"), Bob()}, {QStringLiteral("msg_ids"), QJsonArray{P3()}}});
    QCOMPARE(rig.store.files.inView, (QStringList{P1(), QStringLiteral("m-ready")}));
}

void FilesTest::ARowTurningReadyInViewIsAsked() {
    Rig rig;
    rig.Pictures();
    em::TimelineRow& p3 = rig.store.timeline.chats[Alice()].rows.last();
    p3.body.insert(QStringLiteral("state"), QStringLiteral("downloading"));
    rig.InView({P3()});
    QVERIFY(rig.Asked().isEmpty());
    QJsonObject body = p3.body;
    body.insert(QStringLiteral("state"), QStringLiteral("ready"));
    rig.Frame(wire::kTimelineEvent, QString(),
              {{QStringLiteral("event"), QJsonObject{{QStringLiteral("chat_id"), Alice()},
                                                     {QStringLiteral("msg_id"), P3()},
                                                     {QStringLiteral("kind"), QStringLiteral("file")},
                                                     {QStringLiteral("direction"), QStringLiteral("in")},
                                                     {QStringLiteral("body"), body}}}});
    QCOMPARE(rig.Asked(), QStringList{P3()});
}

void FilesTest::SelectChatDropsThePicturesOfAnotherChatOnly() {
    Rig rig;
    rig.Pictures();
    rig.InView({P2(), P3()});
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.Refuse(rig.LastId(wire::kImageStream), "not_an_image");
    QVERIFY(rig.store.files.images.contains(P3()));
    rig.Select(Alice());
    QVERIFY(rig.store.files.images.contains(P3()));
    QVERIFY(rig.store.files.noImage.contains(P2()));
    QCOMPARE(rig.store.files.inView, (QStringList{P2(), P3()}));
    rig.Select(Bob());
    QVERIFY(rig.store.files.images.isEmpty());
    QVERIFY(rig.store.files.noImage.isEmpty());
    QVERIFY(rig.store.files.inView.isEmpty());
}

void FilesTest::EveryLockDropsThePictures() {
    for (const std::string_view mode : {keeper::kModeSoftLock, keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.Pictures();
        rig.InView({P2(), P3()});
        rig.Picture(rig.LastId(wire::kImageStream), Png());
        rig.View(P3());
        const std::uint64_t count = rig.store.files.imagesCount;
        rig.Mode(mode);
        const QByteArray name(mode.data(), static_cast<qsizetype>(mode.size()));
        QVERIFY2(rig.store.files.images.isEmpty(), name.constData());
        QVERIFY2(rig.store.files.imageOut.requestId.isEmpty(), name.constData());
        QVERIFY2(rig.store.files.view.msgId.isEmpty(), name.constData());
        QVERIFY2(rig.store.files.imagesCount > count, name.constData());
        QVERIFY2(rig.store.files.inView.isEmpty(), name.constData());
        if (mode == keeper::kModeSoftLock) {
            const qsizetype before = rig.Asked().size();
            rig.Mode(keeper::kModeUnlocked);
            rig.Select(Alice());
            rig.InView({P2(), P3()});
            QCOMPARE(rig.Asked().size(), before + 1);
            QCOMPARE(rig.Asked().last(), P3());
        }
    }
}

void FilesTest::ConnectionLostEndsTheImageStreams() {
    Rig rig;
    rig.Pictures();
    rig.InView({P3()});
    rig.View(P1());
    const QString viewer = rig.LastId(wire::kImageStream);
    QVERIFY(!rig.store.files.imageOut.requestId.isEmpty());
    rig.System(system_events::kHaomaConnectionLost);
    QVERIFY(rig.store.files.imageOut.requestId.isEmpty());
    QVERIFY(rig.store.files.view.requestId.isEmpty());
    QVERIFY(rig.store.files.view.failed);
    QCOMPARE(rig.store.files.view.msgId, P1());
    rig.Picture(viewer, Png());
    QVERIFY(rig.store.files.view.image.isNull());
}

void FilesTest::HeldPicturesAreCapped() {
    Rig rig;
    rig.Pictures();
    QStringList ids;
    for (int i = 0; i < files::kMaxHeldImages + 2; ++i) {
        const QString msgId = QStringLiteral("m-c%1").arg(i);
        em::TimelineRow row = FileRow({.msgId = msgId, .state = QStringLiteral("ready"), .direction = QStringLiteral("in")});
        row.body.insert(QStringLiteral("mime"), QStringLiteral("image/png"));
        rig.store.timeline.chats[Alice()].rows.append(row);
        ids.append(msgId);
    }
    rig.InView(ids.mid(0, files::kMaxHeldImages));
    for (int i = 0; i < files::kMaxHeldImages; ++i) {
        rig.Picture(rig.LastId(wire::kImageStream), Png());
    }
    QCOMPARE(rig.store.files.images.size(), files::kMaxHeldImages);
    const QString oldest = ids.at(files::kMaxHeldImages - 1);
    const QString next = ids.at(files::kMaxHeldImages - 2);
    rig.InView(ids.mid(files::kMaxHeldImages));
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    QCOMPARE(rig.store.files.images.size(), files::kMaxHeldImages);
    QVERIFY(!rig.store.files.images.contains(oldest));
    QVERIFY(!rig.store.files.images.contains(next));
    QVERIFY(rig.store.files.images.contains(ids.first()));
    QVERIFY(rig.store.files.images.contains(ids.last()));
    rig.InView({oldest});
    QCOMPARE(rig.Asked().last(), oldest);
}

void FilesTest::KeeperGoneDropsThePictures() {
    Rig rig;
    rig.Pictures();
    rig.InView({P3()});
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.View(P3());
    rig.System(system_events::kKeeperGone);
    QVERIFY(rig.store.files.images.isEmpty());
    QVERIFY(rig.store.files.view.msgId.isEmpty());
}

void FilesTest::TombstoneAndRemovalDropThePicture() {
    Rig rig;
    rig.Pictures();
    rig.InView({P2(), P3()});
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    QCOMPARE(rig.store.files.images.size(), 2);
    rig.View(P3());
    rig.Frame(wire::kTimelineEvent, QString(),
              {{QStringLiteral("event"), QJsonObject{{QStringLiteral("chat_id"), Alice()},
                                                     {QStringLiteral("msg_id"), P3()},
                                                     {QStringLiteral("kind"), QStringLiteral("file")},
                                                     {QStringLiteral("direction"), QStringLiteral("in")},
                                                     {QStringLiteral("deleted_at"), 1}}}});
    QVERIFY(!rig.store.files.images.contains(P3()));
    QVERIFY(rig.store.files.view.msgId.isEmpty());
    constexpr int kRecvSeq = 9;
    for (em::TimelineRow& row : rig.store.timeline.chats[Alice()].rows) {
        if (row.msgId == P2()) {
            row.recvSeq = kRecvSeq;
        }
    }
    rig.Frame(wire::kTimelineEventDeleted, QString(),
              {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvSeq}});
    QVERIFY(rig.store.files.images.isEmpty());
}

void FilesTest::LateReplyMatchesNothing() {
    Rig rig;
    rig.Pictures();
    rig.InView({P3()});
    const QString late = rig.LastId(wire::kImageStream);
    rig.Select(Bob());
    rig.Select(Alice());
    rig.Picture(late, Png());
    QVERIFY(rig.store.files.images.isEmpty());
    rig.InView({P3()});
    const QString beforeLock = rig.LastId(wire::kImageStream);
    QVERIFY(beforeLock != late);
    rig.Mode(keeper::kModeSoftLock);
    rig.Mode(keeper::kModeUnlocked);
    rig.Select(Alice());
    rig.InView({P3()});
    rig.Picture(beforeLock, Png());
    QVERIFY(rig.store.files.images.isEmpty());
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    QVERIFY(rig.store.files.images.contains(P3()));
}

void FilesTest::CorruptOrMismatchedGoesToNoImage() {
    Rig rig;
    rig.Pictures();
    rig.InView({P2(), P3()});
    rig.Frame(wire::kImageStreamReady, rig.LastId(wire::kImageStream),
              {{QStringLiteral("bytes_b64"), QString::fromLatin1(QByteArrayLiteral("\xff\xd8 not a jpeg").toBase64())},
               {QStringLiteral("sniffed_mime"), QStringLiteral("image/jpeg")},
               {QStringLiteral("mime_matches"), true}});
    QVERIFY(rig.store.files.noImage.contains(P3()));
    rig.Picture(rig.LastId(wire::kImageStream), Png(), false);
    QVERIFY(rig.store.files.noImage.contains(P2()));
    QVERIFY(rig.store.files.images.isEmpty());
    rig.InView({P3(), P2()});
    QCOMPARE(rig.Asked(), (QStringList{P3(), P2()}));
}

void FilesTest::ViewerAsksItsOwnPicture() {
    Rig rig;
    rig.Pictures();
    rig.InView({P3()});
    const QString inline3 = rig.LastId(wire::kImageStream);
    rig.View(P1());
    QCOMPARE(rig.Asked(), (QStringList{P3(), P1()}));
    const QString viewer = rig.LastId(wire::kImageStream);
    QVERIFY(viewer != inline3);
    QCOMPARE(rig.store.files.view.requestId, viewer);
    QCOMPARE(rig.store.files.imageOut.requestId, inline3);
    rig.Picture(viewer, Png());
    QVERIFY(!rig.store.files.view.image.isNull());
    QVERIFY(!rig.store.files.images.contains(P1()));
    rig.dispatcher.OnAction(Source::Person, person::kCloseImage, {});
    QVERIFY(rig.store.files.view.msgId.isEmpty());
    rig.View(P2());
    rig.Refuse(rig.LastId(wire::kImageStream), "not_ready");
    QVERIFY(rig.store.files.view.failed);
    QVERIFY(rig.store.files.view.image.isNull());
    rig.dispatcher.OnAction(Source::Person, person::kCloseImage, {});
    rig.View(P2());
    const QString late = rig.LastId(wire::kImageStream);
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(rig.store.files.view.msgId.isEmpty());
    rig.Picture(late, Png());
    QVERIFY(rig.store.files.view.image.isNull());
}

void FilesTest::NoNameOrCaptionInThePicturesLog() {
    const LogCapture capture;
    Rig rig;
    rig.Pictures();
    rig.InView({P1(), P2(), P3()});
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.Refuse(rig.LastId(wire::kImageStream), "not_an_image");
    rig.Picture(rig.LastId(wire::kImageStream), Png(), false);
    rig.View(P3());
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    rig.dispatcher.OnAction(Source::Person, person::kCloseImage, {});
    CopyOf(rig, P1());
    rig.Picture(rig.LastId(wire::kImageStream), Png());
    CopyOf(rig, P2());
    rig.Refuse(rig.LastId(wire::kImageStream), "not_ready");
    rig.Select(Bob());
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        for (const QString& secret : {SenderName(), Caption()}) {
            QVERIFY2(!line.contains(secret), qPrintable(line));
        }
    }
}

void FilesTest::CopyImagePutsPixelsOnly_data() {
    QTest::addColumn<QByteArray>("sniffed");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<bool>("tagged");
    QTest::addColumn<QRgb>("pixel");
    QImage plain(Tagged().size(), QImage::Format_RGB32);
    plain.fill(Tagged().pixel(0, 0));
    QImage alpha(Tagged().size(), QImage::Format_ARGB32);
    constexpr QRgb kHalfFill = 0x803366ccU;
    alpha.fill(kHalfFill);
    QTest::newRow("png") << QByteArray("image/png") << Encoded(Tagged(), "png") << true << QRgb{0};
    QTest::newRow("jpeg") << QByteArray("image/jpeg") << TaggedJpeg() << true << QRgb{0};
    QTest::newRow("png plain") << QByteArray("image/png") << Encoded(plain, "png") << false << plain.pixel(0, 0);
    QTest::newRow("png alpha") << QByteArray("image/png") << Encoded(alpha, "png") << false << alpha.pixel(0, 0);
}

void FilesTest::CopyImagePutsPixelsOnly() {
    QFETCH(QByteArray, sniffed);
    QFETCH(QByteArray, bytes);
    QFETCH(bool, tagged);
    QFETCH(QRgb, pixel);
    if (tagged) {
        const QImage in = QImage::fromData(bytes);
        QVERIFY(in.textKeys().contains(QStringLiteral("GPS")));
        QVERIFY(in.colorSpace().isValid());
    }
    Rig rig;
    rig.Pictures();
    CopyOf(rig, P1());
    QCOMPARE(rig.Asked(), QStringList{P1()});
    Answer(rig, sniffed.constData(), bytes);
    const QImage& put = rig.store.clipboard.image;
    QVERIFY(!put.isNull());
    QCOMPARE(rig.store.clipboard.copies, std::uint64_t{1});
    QVERIFY(rig.store.clipboard.text.isEmpty());
    QCOMPARE(put.size(), Tagged().size());
    QVERIFY(put.textKeys().isEmpty());
    QVERIFY(!put.colorSpace().isValid());
    QCOMPARE(put.dotsPerMeterX(), 3780);
    QCOMPARE(put.dotsPerMeterY(), 3780);
    if (pixel != 0) {
        QCOMPARE(put.pixel(0, 0), pixel);
    }
    const QByteArray png = Encoded(put, "png");
    for (const char* chunk : {"tEXt", "iTXt", "zTXt", "eXIf", "iCCP", "Exif", "GPS"}) {
        QVERIFY2(!png.contains(chunk), chunk);
    }
    const QByteArray jpeg = Encoded(put, "jpeg");
    for (const char* mark : {"GPS", "ICC_PROFILE", "Exif"}) {
        QVERIFY2(!jpeg.contains(mark), mark);
    }
    QVERIFY(rig.store.files.copy.msgId.isEmpty());
    QVERIFY(!rig.store.files.images.contains(P1()));
    rig.Mode(keeper::kModeSoftLock);
    QVERIFY(rig.store.clipboard.image.isNull());
    QCOMPARE(rig.store.clipboard.clears, std::uint64_t{1});
}

void FilesTest::CopyImageLateReplyIsDropped() {
    Rig rig;
    rig.Pictures();
    CopyOf(rig, P1());
    const QString afterLock = rig.LastId(wire::kImageStream);
    rig.Mode(keeper::kModeSoftLock);
    rig.Mode(keeper::kModeUnlocked);
    rig.Select(Alice());
    rig.Picture(afterLock, Png());
    QVERIFY(rig.store.clipboard.image.isNull());
    CopyOf(rig, P1());
    const QString afterSelect = rig.LastId(wire::kImageStream);
    QVERIFY(afterSelect != afterLock);
    rig.Select(Bob());
    rig.Select(Alice());
    rig.Picture(afterSelect, Png());
    QVERIFY(rig.store.clipboard.image.isNull());
    CopyOf(rig, P1());
    const QString older = rig.LastId(wire::kImageStream);
    CopyOf(rig, P2());
    const QString newer = rig.LastId(wire::kImageStream);
    QVERIFY(newer != older);
    rig.Picture(older, Png());
    QVERIFY(rig.store.clipboard.image.isNull());
    QCOMPARE(rig.store.clipboard.copies, std::uint64_t{0});
    rig.Picture(newer, Png());
    QVERIFY(!rig.store.clipboard.image.isNull());
    rig.Mode(keeper::kModeSoftLock);
    rig.Mode(keeper::kModeUnlocked);
    rig.Select(Alice());
    CopyOf(rig, P1());
    const QString beforeRemoval = rig.LastId(wire::kImageStream);
    rig.Frame(wire::kTimelineEvent, QString(),
              {{QStringLiteral("event"), QJsonObject{{QStringLiteral("chat_id"), Alice()},
                                                     {QStringLiteral("msg_id"), P1()},
                                                     {QStringLiteral("kind"), QStringLiteral("file")},
                                                     {QStringLiteral("direction"), QStringLiteral("in")},
                                                     {QStringLiteral("deleted_at"), 1}}}});
    rig.Picture(beforeRemoval, Png());
    QVERIFY(rig.store.clipboard.image.isNull());
    CopyOf(rig, P2());
    const QString beforeLoss = rig.LastId(wire::kImageStream);
    QVERIFY(beforeLoss != beforeRemoval);
    rig.System(system_events::kHaomaConnectionLost);
    rig.Picture(beforeLoss, Png());
    QVERIFY(rig.store.clipboard.image.isNull());
}

void FilesTest::CopyImageNotWrittenSaysSoNow() {
    Rig rig;
    rig.Pictures();
    rig.System(system_events::kHaomaConnectionLost);
    QStringList heard;
    rig.dispatcher.SetListener([&](em::PartSet  , em::ViewSet  ) { heard.append(rig.store.files.words); });
    CopyOf(rig, P1());
    QCOMPARE(rig.store.files.words, NotCopied());
    QVERIFY(!heard.isEmpty());
    QCOMPARE(heard.last(), NotCopied());
}

void FilesTest::CopyImageRefusedPutsNothing() {
    Rig rig;
    rig.Pictures();
    CopyOf(rig, P1());
    rig.Refuse(rig.LastId(wire::kImageStream), "not_ready");
    QVERIFY(rig.store.clipboard.image.isNull());
    QCOMPARE(rig.store.files.words, NotCopied());
    const std::uint64_t words = rig.store.files.wordsCount;
    CopyOf(rig, P2());
    Answer(rig, "image/jpeg", QByteArrayLiteral("\xff\xd8 not a jpeg"));
    QVERIFY(rig.store.clipboard.image.isNull());
    QCOMPARE(rig.store.files.wordsCount, words + 1);
    QCOMPARE(rig.store.clipboard.copies, std::uint64_t{0});
    CopyOf(rig, QStringLiteral("m-ready"));
    QCOMPARE(rig.Asked(), (QStringList{P1(), P2()}));
}

void FilesTest::ListRowsKeepEveryField() {
    Rig rig;
    rig.Messenger();
    ViewFiles(rig, Alice());
    QCOMPARE(rig.Out(wire::kListFiles).size(), 1);
    QCOMPARE(rig.Out(wire::kListFiles).at(0).value(QStringLiteral("payload")).toObject(),
             (QJsonObject{{QStringLiteral("chat_id"), Alice()}}));
    const em::FilesList& list = rig.store.files.list;
    QVERIFY(list.asked);
    QVERIFY(!list.loaded);
    QCOMPARE(list.requestId, rig.LastId(wire::kListFiles));
    AnswerList(rig, rig.LastId(wire::kListFiles), Alice());
    QVERIFY(list.loaded);
    QVERIFY(!list.failed);
    QVERIFY(list.requestId.isEmpty());
    QCOMPARE(list.rows.size(), kListedRows);
    const em::FileEntry first{.msgId = Old(),
                              .direction = QStringLiteral("in"),
                              .originalName = SenderName(),
                              .mime = PngMime(),
                              .size = kListedSize,
                              .displayTs = kListedTs,
                              .state = QStringLiteral("ready"),
                              .deliveryState = QStringLiteral("delivered"),
                              .deletable = false};
    QCOMPARE(list.rows.at(0), first);
    QVERIFY(list.rows.at(1).deletable);
    QCOMPARE(list.rows.at(1).msgId, OldPdf());
}

void FilesTest::ListTakesOnlyTheReplyToTheOneOut() {
    Rig rig;
    rig.Messenger();
    ViewFiles(rig, Alice());
    const QString first = rig.LastId(wire::kListFiles);
    ViewFiles(rig, Alice());
    const QString second = rig.LastId(wire::kListFiles);
    QVERIFY(first != second);
    AnswerList(rig, first, Alice());
    QVERIFY(!rig.store.files.list.loaded);
    QVERIFY(rig.store.files.list.rows.isEmpty());
    QCOMPARE(rig.store.files.list.requestId, second);
    AnswerList(rig, second, Alice());
    QVERIFY(rig.store.files.list.loaded);
    QCOMPARE(rig.store.files.list.rows.size(), kListedRows);
}

void FilesTest::ListOfAnotherChatIsDropped() {
    Rig rig;
    rig.Messenger();
    ViewFiles(rig, Alice());
    AnswerList(rig, rig.LastId(wire::kListFiles), Bob());
    QVERIFY(!rig.store.files.list.loaded);
    QVERIFY(rig.store.files.list.rows.isEmpty());
}

void FilesTest::ListRefusedNotWrittenOrLostFails() {
    {
        Rig rig;
        rig.Messenger();
        ViewFiles(rig, Alice());
        rig.Refuse(rig.LastId(wire::kListFiles), "storage_error");
        QVERIFY(rig.store.files.list.failed);
        QVERIFY(!rig.store.files.list.loaded);
        QVERIFY(rig.store.files.list.requestId.isEmpty());
    }
    {
        Rig rig;
        rig.Messenger();
        rig.System(system_events::kHaomaConnectionLost);
        ViewFiles(rig, Alice());
        QVERIFY(rig.store.files.list.asked);
        QVERIFY(rig.store.files.list.failed);
    }
    {
        Rig rig;
        rig.Messenger();
        ViewFiles(rig, Alice());
        QVERIFY(!rig.store.files.list.failed);
        rig.System(system_events::kHaomaConnectionLost);
        QVERIFY(rig.store.files.list.failed);
        QVERIFY(rig.store.files.list.requestId.isEmpty());
    }
}

void FilesTest::ListGoesAtChatChangeAndEveryLock() {
    {
        Rig rig;
        ListOpen(rig);
        QVERIFY(rig.store.files.list.loaded);
        rig.Select(Bob());
        QCOMPARE(rig.store.files.list, em::FilesList{});
    }
    for (const std::string_view mode : {keeper::kModeSoftLock, keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        ListOpen(rig);
        rig.Mode(mode);
        const QByteArray name(mode.data(), static_cast<qsizetype>(mode.size()));
        QVERIFY2(rig.store.files.list == em::FilesList{}, name.constData());
    }
}

void FilesTest::ListGoesAtChatClearedAndDeleted() {
    {
        Rig rig;
        ListOpen(rig);
        rig.Frame(wire::kChatCleared, QString(), {{QStringLiteral("chat_id"), Bob()}});
        QCOMPARE(rig.store.files.list.rows.size(), kListedRows);
        rig.Frame(wire::kChatCleared, QString(), {{QStringLiteral("chat_id"), Alice()}});
        QCOMPARE(rig.store.files.list, em::FilesList{});
    }
    {
        Rig rig;
        ListOpen(rig);
        rig.Frame(wire::kChatDeleted, QString(), {{QStringLiteral("chat_id"), Alice()}});
        QCOMPARE(rig.store.files.list, em::FilesList{});
    }
}

void FilesTest::DeletedRowLeavesTheList() {
    Rig rig;
    ListOpen(rig);
    Tombstone(rig, Old());
    QVERIFY(!IsListed(rig, Old()));
    QCOMPARE(rig.store.files.list.rows.size(), kListedRows - 1);
    constexpr int kRecvSeq = 9;
    for (em::TimelineRow& row : rig.store.timeline.chats[Alice()].rows) {
        if (row.msgId == QStringLiteral("m-ready")) {
            row.recvSeq = kRecvSeq;
        }
    }
    rig.Frame(wire::kTimelineEventDeleted, QString(),
              {{QStringLiteral("chat_id"), Alice()}, {QStringLiteral("recv_seq"), kRecvSeq}});
    QVERIFY(!IsListed(rig, QStringLiteral("m-ready")));
    QVERIFY(IsListed(rig, OldPdf()));
}

void FilesTest::ListedRowPassesTheGates() {
    Rig rig;
    ListOpen(rig);
    rig.Open(Old());
    QCOMPARE(rig.Out(wire::kOpenFile).size(), 1);
    rig.Ready(rig.LastId(wire::kOpenFile), false);
    QCOMPARE(rig.store.files.ready.msgId, Old());
    QCOMPARE(rig.store.files.ready.declaredMime, PngMime());
    SaveOf(rig, OldPdf());
    QCOMPARE(rig.Out(wire::kSaveFile).size(), 1);
    rig.View(Old());
    QCOMPARE(rig.store.files.view.msgId, Old());
}

void FilesTest::ListedRowRefusedByTheGates() {
    Rig rig;
    ListOpen(rig);
    rig.Open(OldDl());
    SaveOf(rig, OldDl());
    rig.View(OldDl());
    rig.View(OldPdf());
    rig.Open(QStringLiteral("m-nope"));
    SaveOf(rig, QStringLiteral("m-nope"));
    rig.View(QStringLiteral("m-nope"));
    rig.store.timeline.openChat = Bob();
    rig.Open(Old());
    SaveOf(rig, OldPdf());
    rig.View(Old());
    rig.store.timeline.openChat = Alice();
    rig.store.lock.mode = Word(keeper::kModeSoftLock);
    rig.Open(Old());
    SaveOf(rig, OldPdf());
    rig.View(Old());
    QCOMPARE(rig.store.files.list.rows.size(), kListedRows);
    QVERIFY(rig.Out(wire::kOpenFile).isEmpty());
    QVERIFY(rig.Out(wire::kSaveFile).isEmpty());
    QVERIFY(rig.store.files.opens.isEmpty());
    QVERIFY(rig.store.files.view.msgId.isEmpty());
}

void FilesTest::SentReadyRowSavesAs() {
    Rig rig;
    rig.Messenger();
    SaveOf(rig, QStringLiteral("m-mine"));
    QCOMPARE(rig.Out(wire::kSaveFile).size(), 1);
}

void FilesTest::ListedWhenTodayOrAnotherDay() {
    constexpr int kYear = 2026;
    constexpr int kMonth = 12;
    constexpr int kToday = 10;
    constexpr int kYesterday = 9;
    constexpr int kNowHour = 15;
    constexpr int kHour = 9;
    constexpr int kMinute = 5;
    const QDateTime now(QDate(kYear, kMonth, kToday), QTime(kNowHour, 0));
    const QDateTime today(QDate(kYear, kMonth, kToday), QTime(kHour, kMinute));
    const QDateTime before(QDate(kYear, kMonth, kYesterday), QTime(kHour, kMinute));
    QCOMPARE(files::ListedWhen(today.toSecsSinceEpoch(), now), QStringLiteral("09:05"));
    QCOMPARE(files::ListedWhen(before.toSecsSinceEpoch(), now), QStringLiteral("2026-12-09 09:05"));
    QVERIFY(files::ListedWhen(0, now).isEmpty());
}

QTEST_GUILESS_MAIN(FilesTest)
#include "files_test.moc"
