
#include <QtTest/QtTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/notices.h"
#include "src/core/secret_text.h"
#include "src/core/store.h"
#include "src/core/timeline.h"

namespace {

namespace em = haoma::desktop;
namespace keeper = haoma::desktop::keeper;
namespace wire = haoma::wire;
namespace notices = haoma::desktop::notices;
using em::Kind;
using em::Part;
using em::Source;
using em::View;

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr double kScale = 1.25;
constexpr double kOtherScale = 1.5;
constexpr int kDaySec = 86400;
constexpr int kMinuteSec = 60;
constexpr int kWidth = 80;    
constexpr int kBadWidth = 90;  

QJsonObject Parse(const QByteArray& bytes) { return QJsonDocument::fromJson(bytes).object(); }

QByteArray Json(const QJsonObject& obj) { return QJsonDocument(obj).toJson(QJsonDocument::Compact); }

QByteArray Frame(std::string_view type, const QString& id = {}, const QJsonObject& payload = {}) {
    QJsonObject frame{{QStringLiteral("type"), ToQString(type)}};
    if (!id.isEmpty()) {
        frame.insert(QStringLiteral("id"), id);
    }
    if (!payload.isEmpty()) {
        frame.insert(QStringLiteral("payload"), payload);
    }
    return Json(frame);
}

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(Parse(frame)); }
    void ToKeeper(const QByteArray& line) override {
        rawKeeper.append(QByteArray(line.constData(), line.size()));
        keeper.append(Parse(rawKeeper.last()));
        if (onKeeper) {
            onKeeper();
        }
    }
    void ToDisk(const QJsonObject& request) override { disk.append(request); }

    [[nodiscard]] QStringList HaomaTypes() const {
        QStringList types;
        for (const QJsonObject& frame : haoma) {
            types.append(frame.value(QStringLiteral("type")).toString());
        }
        return types;
    }

    QList<QJsonObject> haoma;
    QList<QJsonObject> keeper;
    QList<QJsonObject> disk;
    QList<QByteArray> rawKeeper;
    std::function<void()> onKeeper;
};

struct Heard {
    em::PartSet parts;
    em::ViewSet views;
};

struct Rig {
    Rig() {
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet views) { heard.append({parts, views}); });
    }

    void Keeper(const QJsonObject& line) { dispatcher.OnKeeperLine(Json(line)); }
    void Haoma(std::string_view type, const QString& id = {}, const QJsonObject& payload = {}) {
        dispatcher.OnHaomaFrame(Frame(type, id, payload));
    }
    void Mode(std::string_view mode, const QString& reason = QStringLiteral("idle")) {
        Keeper({{QStringLiteral("event"), ToQString(keeper::kModeChanged)},
                {QStringLiteral("mode"), ToQString(mode)},
                {QStringLiteral("reason"), reason}});
    }
    void Connect() { dispatcher.OnAction(Source::System, em::system_events::kHaomaConnectionMade); }
    [[nodiscard]] QString LastKeeperId() const { return outbox.keeper.last().value(QStringLiteral("id")).toString(); }
    [[nodiscard]] QString LastHaomaId() const { return outbox.haoma.last().value(QStringLiteral("id")).toString(); }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    QList<Heard> heard;
};

QString RequestSecretString(Rig& rig, std::string_view verb, const QString& text) {
    em::SecretText secret(verb == keeper::kCheckPin ? em::SecretText::kPinBytes : em::SecretText::kPassphraseBytes);
    const bool fit = secret.Append(text);
    Q_ASSERT(fit);
    return rig.dispatcher.RequestSecret(verb, secret);
}

QJsonObject Ok(const QString& id, const QJsonObject& fields = {}) {
    QJsonObject line = fields;
    line.insert(QStringLiteral("id"), id);
    line.insert(QStringLiteral("ok"), true);
    return line;
}

QJsonObject Refused(const QString& id, std::string_view code) {
    return {{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), ToQString(code)}};
}

struct ItemSpec {
    QString key{};
    QString parent{};
    QString id{};
    QJsonObject more{};
};

QJsonObject ItemOf(const ItemSpec& spec, const QString& kind) {
    QJsonObject item = spec.more;
    item.insert(QStringLiteral("key"), spec.key);
    if (!spec.parent.isEmpty()) {
        item.insert(QStringLiteral("parent"), spec.parent);
    }
    if (!spec.id.isEmpty()) {
        item.insert(QStringLiteral("id"), spec.id);
    }
    item.insert(QStringLiteral("kind"), kind);
    return item;
}

QJsonObject Note(const ItemSpec& spec) { return ItemOf(spec, QStringLiteral("note")); }

QJsonObject Folder(const ItemSpec& spec) {
    QJsonObject folder = ItemOf(spec, QStringLiteral("folder"));
    folder.insert(QStringLiteral("container"), true);
    return folder;
}

QJsonArray WithRoots(const QJsonArray& items) {
    QJsonArray all{Folder({QStringLiteral("notes")}), Folder({QStringLiteral("trash")})};
    for (const QJsonValue& item : items) {
        all.append(item);
    }
    return all;
}

QJsonObject Move(const em::NoteMove& move) {
    return {{QStringLiteral("from"), move.from}, {QStringLiteral("to"), move.to}};
}

struct NotesRig {
    NotesRig() {
        rig.dispatcher.SetNoteKeyRule([this](const QString& folder, const QSet<QString>& ids) {
            idsSeen = ids;
            ++keys;
            return em::NoteKey{folder + QStringLiteral("/new-%1").arg(keys), QStringLiteral("new-id-%1").arg(keys)};
        });
        rig.dispatcher.SetNotesSink(
            {.opened = [this](const QJsonObject& note) {
                 texts.append(note.value(QStringLiteral("key")).toString());
                 lastText = note.value(QStringLiteral("text")).toString();
                 lastNote = note;
             },
             .saved = [this](const QJsonObject& reply) { savedReplies.append(reply); },
             .refused = [this](const QJsonObject& reply) { refusedReplies.append(reply); },
             .reloadRefused = [this](const QJsonObject& reply) { lastReloadRefused = reply; },
             .draft = [this](const QJsonObject& reply) { draftReplies.append(reply); },
             .read = [this](const QJsonObject& reply) { readReplies.append(reply); },
             .restored = [this](const QJsonObject& reply) { restoredReplies.append(reply); },
             .search = [this](const QJsonObject& reply) { searchReplies.append(reply); },
             .attached = [this](const QJsonObject& reply) { attachedReplies.append(reply); },
             .foundAttachment = [this](const QJsonObject& reply) { foundAttachmentReplies.append(reply); }});
    }

    void Start(const QJsonArray& items) {
        rig.dispatcher.OnAction(Source::System, em::system_events::kNotesStart);
        Reply(LastDiskId(), {{QStringLiteral("changed"), true}, {QStringLiteral("items"), WithRoots(items)}});
    }
    void Act(std::string_view name, const QJsonObject& args = {}) {
        rig.dispatcher.OnAction(Source::Person, name, args);
        CheckOpenOrder();
    }
    void System(std::string_view name, const QJsonObject& args = {}) {
        rig.dispatcher.OnAction(Source::System, name, args);
        CheckOpenOrder();
    }
    [[nodiscard]] QString LastDiskId() const { return rig.outbox.disk.last().value(QStringLiteral("id")).toString(); }
    [[nodiscard]] QString LastDiskVerb() const { return rig.outbox.disk.last().value(QStringLiteral("verb")).toString(); }
    void Reply(const QString& id, const QJsonObject& fields = {}) {
        rig.dispatcher.OnDiskReply(Ok(id, fields));
        CheckOpenOrder();
    }
    void Refuse(const QString& id, std::string_view code, const QJsonObject& fields = {}) {
        QJsonObject reply = fields;
        reply.insert(QStringLiteral("id"), id);
        reply.insert(QStringLiteral("ok"), false);
        reply.insert(QStringLiteral("error"), ToQString(code));
        rig.dispatcher.OnDiskReply(reply);
        CheckOpenOrder();
    }
    void CheckOpenOrder() {
        const QStringList& order = Notes().openOrder;
        const QSet<QString> asSet(order.cbegin(), order.cend());
        QCOMPARE(asSet.size(), order.size());
        QCOMPARE(asSet, QSet<QString>(Notes().openNotes.keyBegin(), Notes().openNotes.keyEnd()));
    }
    void Open(const QString& key) {
        Act(em::person_actions::kEditNote, {{QStringLiteral("key"), key}});
        Reply(LastDiskId(), {{QStringLiteral("key"), key}, {QStringLiteral("text"), QStringLiteral("t")}});
    }
    [[nodiscard]] em::NotesPart& Notes() { return rig.store.coverNotes; }
    [[nodiscard]] QStringList OpenKeys() { return Notes().openNotes.keys(); }

    Rig rig;
    int keys = 0;
    QSet<QString> idsSeen;
    QStringList texts;
    QString lastText;
    QJsonObject lastNote;
    QJsonObject lastReloadRefused;
    QList<QJsonObject> draftReplies;
    QList<QJsonObject> readReplies;
    QList<QJsonObject> restoredReplies;
    QList<QJsonObject> searchReplies;
    QList<QJsonObject> attachedReplies;
    QList<QJsonObject> foundAttachmentReplies;
    QList<QJsonObject> savedReplies;
    QList<QJsonObject> refusedReplies;
};

constexpr QLatin1StringView kChat{"c1"};

QJsonObject WireEvent(const QString& msgId, int recvSeq) {
    return {{QStringLiteral("recv_seq"), recvSeq},
            {QStringLiteral("chat_id"), kChat},
            {QStringLiteral("direction"), QStringLiteral("out")},
            {QStringLiteral("kind"), QStringLiteral("text")},
            {QStringLiteral("display_ts"), 1},
            {QStringLiteral("msg_id"), msgId},
            {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")}}}};
}

QJsonObject Pushed(const QJsonObject& event) { return {{QStringLiteral("event"), event}}; }

void AskPage(Rig& rig) {
    em::ChatEntry chat;
    chat.chatId = QString(kChat);
    chat.peerId = QStringLiteral("p");
    rig.store.chats.rows.append(chat);
    rig.dispatcher.Request(Source::Haoma, wire::kListTimeline, {{QStringLiteral("peer_id"), QStringLiteral("p")}});
    em::ChatPaging& paging = rig.store.timeline.paging[QString(kChat)];
    paging.out = em::ChatPaging::Out::Head;
    paging.requestId = rig.LastHaomaId();
}

const QList<em::TimelineRow>& Rows(const em::Store& store) {
    static const QList<em::TimelineRow> none;
    const auto chat = store.timeline.chats.constFind(kChat);
    return chat == store.timeline.chats.cend() ? none : chat->rows;
}

}  

class DispatcherTest : public QObject {
    Q_OBJECT

   private slots:
    void HandlersCoverSessionLockAndSettings();

    void StartedFillsLock();
    void ModeChangedBeforeTheReply();
    void ReplyWithNoModeChanged();
    void ReplyBeforeModeChanged();
    void SafeLockAndHardLockForgetHaoma();
    void UnlockReplyTakesTheAddress();
    void RefusedVerbIsKept();
    void SettingsReadWriteAndRefusal();
    void WriteSettingsBeforeAReadSendsNothing();
    void DaemonDied();
    void KeeperGoneDropsItsRequests();
    void KeeperLineHasItsNewline();
    void KeeperUnknownIdIsDropped();

    void WelcomeFillsStateAndSendsTheReads();
    void ClientLockStateFollowsTheMode();
    void ConfirmOnlyReplyChangesNothing();
    void ReplyToAnotherRequestIsDropped();
    void ErrorReplyEndsTheRequest();
    void UnlinkReadsTheListAgain();
    void ShownPeerProbes();
    void PeerReachPushesAndLock();
    void PushWithoutHandlerSendsNoThen();
    void PingGetsPong();
    void DaemonStorePushes();
    void DestroyDevice();
    void NothingGoesToHaomaWhileDown();
    void ConnectionLostDropsHaomaRequests();
    void BadFramesAreDropped();

    void NickIsReplyAndPush();
    void ReconnectDropsOldRequests();

    void TimelineRowsHaveHandlers();
    void TimelineEventMergesAndIsHeard();
    void InvitationMarkerSendsInvitationsList();
    void TimelinePageMergesEveryRow();
    void Section5PageBringsNoTombstoneBack();
    void Section4DeliveryPushThroughTheDispatcher();
    void Section4RetentionPushRemovesTheRow();
    void Section8TextSentFindsItsPendingText();
    void Section8PageDropsSentPendingTexts();
    void SafeLockAndHardLockDropTheTimeline();

    void SameAnswerTwiceIsHeardTwice();
    void NoSecretInTheLog();

    void HardLockPathThroughTheDispatcher();
    void SoftLockPathThroughTheDispatcher();
    void RefusedCheckPinOpensNothing();
    void WrongPassphrasesAreCounted();
    void PassphraseTimeoutIsHeard();
    void ClosePassphraseIsHeard();
    void CloseAndSecondLaunch();
    void PanicDrawsTheCoverFirst();
    void KeeperGoneCannotBeArmed();
    void LateUnlockAfterPanic();
    void LatePinMatchAfterSecondLaunch();
    void IdleDrawsTheCoverAtOnce();
    void LocksOutUntilTheirReply();
    void LocksGoOutOnlyAsActionLinks();
    void ReadSettingsAfterTheMessengerOpens();
    void OldAnswerBeforeANewPin();
    void OldUnlockBeforeANewPin();

    void ActionsSendTheirRequests();
    void ThemeAndZoom();
    void NoteWidth();
    void NoteFont();
    void LocalSettingsRead();
    void UnknownActionIsDropped();

    void CoverNotesRowsHaveHandlers();
    void DiskRequestsOnlyWhileTheNotesRun();
    void ScannedFlipsOnAnOkScanOnly();
    void CloseGoesToTheNextKeyElseTheOneBefore();
    void OpenNotesFollowMoves();
    void LoadingNoteFollowsAMoveBeforeItsReply();
    void RefusedOpenOfAMovedNote();
    void RestoreReplyGoesToTheScreenByKey();
    void RestoreRefusedReplyGoesToTheScreenByKey();
    void OnlyAClosedNoteMakesItsOpenStale();
    void TextGoesToTheSinkNeverIntoTheStore();
    void NewNoteKeyComesFromTheRuleWithTheStoresIds();
    void TreeRevRisesOncePerChangeOfTheItems();
    void TrashAgeLimits();
    void OpenCarriesTheDraftExceptOnAReload();
    void WriteDraftReplyGoesToTheSink();
    void OpenedCarriesTheReloadsOwnCheck();
    void ReloadRefusedCarriesItsOwnCheck();
    void ReadNoteReplyGoesToTheSinkElseIsDropped();
    void SearchNotesReplyGoesToTheSink();
    void AttachFileReplyGoesToTheSink();
    void AttachFileRefusalLeavesRefusedStateAlone();
    void FindAttachmentReplyGoesToTheSink();
    void FindAttachmentLeavesTheStoreAlone();
    void FindAttachmentAfterTheMessengerOpenedIsDropped();
    void WriteBackIsSentOnlyForAnOpenGoneNote();
    void WriteBackReplyGoesToTheSinkAsASave();

    void RequestSecretWritesTheLine();
    void RequestSecretUnlockUsesPassphrase();
    void RequestRefusesSecretVerbs();
    void RequestSecretKeeperGone();
    void RequestSecretChangeWritesTheLine();
    void SecurityActionAnswers();
    void CheckPinMatchClearsRefusal();

    void UnlockReplySetsPassphraseIsDefault();
    void ReadSettingsReplyFillsNoticeFields();
    void SnoozeNoticesSendsWriteNoticeSnooze();
    void SnoozeNoticesSendsNothingWhenLockedOrWithNoLiveNotice();
    void SnoozeReplyAndRefusal();
    void NoticesDroppedByLockKind();
};

void DispatcherTest::HandlersCoverSessionLockAndSettings() {
    QStringList missing;
    for (const em::Row& row : em::kEventsMap) {
        const bool taken =
            row.state.Has(Part::Session) || row.state.Has(Part::Settings) || row.state.Has(Part::Lock);
        if (taken && !em::HasHandler(row.source, row.kind, row.name)) {
            missing.append(ToQString(row.name));
        }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
}

void DispatcherTest::StartedFillsLock() {
    Rig rig;
    rig.Keeper({{QStringLiteral("event"), QStringLiteral("started")},
                {QStringLiteral("first_run"), true},
                {QStringLiteral("vault_exists"), false},
                {QStringLiteral("mode"), QStringLiteral("hard-lock")},
                {QStringLiteral("arm_keys"), QStringLiteral("Ctrl+Alt+K")}});
    QVERIFY(rig.store.lock.started);
    QVERIFY(rig.store.lock.firstRun);
    QVERIFY(!rig.store.lock.vaultExists);
    QCOMPARE(rig.store.lock.mode, QStringLiteral("hard-lock"));
    QCOMPARE(rig.store.lock.armKeys, QStringLiteral("Ctrl+Alt+K"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Lock));
    QVERIFY(rig.heard[0].views.Has(View::Cover));
    QVERIFY(rig.heard[0].views.Has(View::PassphraseWindow));
}

void DispatcherTest::ModeChangedBeforeTheReply() {
    Rig rig;
    rig.store.lock.mode = QStringLiteral("unlocked");
    rig.dispatcher.OnAction(Source::System, em::system_events::kIdleTimer);
    QCOMPARE(rig.outbox.keeper.size(), 1);
    QCOMPARE(rig.outbox.keeper[0],
             QJsonObject({{QStringLiteral("id"), QStringLiteral("k-1")}, {QStringLiteral("verb"), QStringLiteral("idle")}}));
    QCOMPARE(rig.dispatcher.PendingCount(), 1);

    rig.Mode(keeper::kModeSoftLock);
    QCOMPARE(rig.store.lock.mode, QStringLiteral("soft-lock"));
    QCOMPARE(rig.store.lock.reason, QStringLiteral("idle"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Lock));
    QVERIFY(rig.heard[0].views.Has(View::Timeline));

    rig.Keeper(Ok(QStringLiteral("k-1"), {{QStringLiteral("mode"), QStringLiteral("soft-lock")}}));
    QCOMPARE(rig.store.lock.mode, QStringLiteral("soft-lock"));
    QCOMPARE(rig.heard.size(), 1);  
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

void DispatcherTest::ReplyWithNoModeChanged() {
    Rig rig;
    rig.store.lock.mode = QStringLiteral("soft-lock");
    rig.dispatcher.OnAction(Source::System, em::system_events::kScreensaver);
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("mode"), QStringLiteral("soft-lock")}}));
    QCOMPARE(rig.store.lock.mode, QStringLiteral("soft-lock"));
    QVERIFY(rig.heard.isEmpty());
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

void DispatcherTest::ReplyBeforeModeChanged() {
    Rig rig;
    rig.store.lock.mode = QStringLiteral("unlocked");
    rig.dispatcher.OnAction(Source::System, em::system_events::kSuspend);
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("mode"), QStringLiteral("safe-lock")}}));
    QCOMPARE(rig.store.lock.mode, QStringLiteral("safe-lock"));
    QCOMPARE(rig.heard.size(), 1);
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.store.lock.mode, QStringLiteral("safe-lock"));
    QCOMPARE(rig.store.lock.reason, QStringLiteral("idle"));
    QCOMPARE(rig.heard.size(), 2);  
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.heard.size(), 2);  
}

void DispatcherTest::SafeLockAndHardLockForgetHaoma() {
    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig rig;
        rig.store.session.apiAddr = QStringLiteral("127.0.0.1:4000");
        rig.store.session.certPath = QStringLiteral("/c");
        rig.store.session.tokenPath = QStringLiteral("/t");
        rig.Mode(keeper::kModeSoftLock);
        QCOMPARE(rig.store.session.apiAddr, QStringLiteral("127.0.0.1:4000"));
        rig.Mode(mode);
        QVERIFY(rig.store.session.apiAddr.isEmpty());
        QVERIFY(rig.store.session.certPath.isEmpty());
        QVERIFY(rig.store.session.tokenPath.isEmpty());
    }
    Rig rig;
    rig.store.lock.mode = QStringLiteral("unlocked");
    rig.Mode("asleep");
    QCOMPARE(rig.store.lock.mode, QStringLiteral("unlocked"));
}

void DispatcherTest::UnlockReplyTakesTheAddress() {
    Rig rig;
    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    QCOMPARE(rig.outbox.keeper.size(), 1);
    QCOMPARE(rig.outbox.keeper[0].value(QStringLiteral("verb")).toString(), QStringLiteral("unlock"));
    QCOMPARE(rig.outbox.keeper[0].value(QStringLiteral("args")).toObject().value(QStringLiteral("passphrase")).toString(),
             QStringLiteral("p"));
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:4000")},
                                       {QStringLiteral("cert_path"), QStringLiteral("/c")},
                                       {QStringLiteral("token_path"), QStringLiteral("/t")}}));
    QCOMPARE(rig.store.session.apiAddr, QStringLiteral("127.0.0.1:4000"));
    QCOMPARE(rig.store.session.certPath, QStringLiteral("/c"));
    QCOMPARE(rig.store.session.tokenPath, QStringLiteral("/t"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Session));

    rig.store.session.selfPresence = QStringLiteral("busy");
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kResetTor);
    QVERIFY(!rig.outbox.keeper.last().contains(QStringLiteral("args")));
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:4001")},
                                       {QStringLiteral("cert_path"), QStringLiteral("/c")},
                                       {QStringLiteral("token_path"), QStringLiteral("/t")}}));
    QCOMPARE(rig.store.session.apiAddr, QStringLiteral("127.0.0.1:4001"));
    QVERIFY(rig.store.session.selfPresence.isEmpty());
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

void DispatcherTest::RefusedVerbIsKept() {
    Rig rig;
    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    rig.Keeper(Refused(rig.LastKeeperId(), keeper::kCodeWrongPassphrase));
    QCOMPARE(rig.store.lock.refusedVerb, QStringLiteral("unlock"));
    QCOMPARE(rig.store.lock.refusedCode, QStringLiteral("wrong_passphrase"));
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
    QVERIFY(rig.store.settings.readRefusedCode.isEmpty());

    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("api_addr"), QStringLiteral("a")}}));
    QVERIFY(rig.store.lock.refusedVerb.isEmpty());
    QVERIFY(rig.store.lock.refusedCode.isEmpty());
}

void DispatcherTest::SettingsReadWriteAndRefusal() {
    Rig rig;
    rig.dispatcher.Request(Source::Keeper, keeper::kReadSettings);
    rig.Keeper(Refused(rig.LastKeeperId(), keeper::kCodeLocked));
    QCOMPARE(rig.store.settings.readRefusedCode, QStringLiteral("locked"));
    QVERIFY(rig.store.lock.refusedVerb.isEmpty());

    const QJsonObject fields{{QStringLiteral("idle_action"), QStringLiteral("soft-lock")}};
    rig.dispatcher.Request(Source::Keeper, keeper::kReadSettings);
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("fields"), fields}, {QStringLiteral("pin_set"), true}}));
    QCOMPARE(rig.store.settings.vaultFields, fields);
    QVERIFY(rig.store.settings.pinSet);
    QVERIFY(rig.store.settings.vaultFieldsRead);
    QVERIFY(rig.store.settings.readRefusedCode.isEmpty());

    const QJsonObject bad{{QStringLiteral("idle_action"), ToQString(keeper::kBadFieldInvalidValue)}};
    rig.dispatcher.Request(Source::Keeper, keeper::kWriteSettings, {{QStringLiteral("fields"), fields}});
    QJsonObject refused = Refused(rig.LastKeeperId(), keeper::kCodeInvalidValue);
    refused.insert(QStringLiteral("bad_fields"), bad);
    rig.Keeper(refused);
    QVERIFY(rig.store.settings.readRefusedCode.isEmpty());
    QVERIFY(rig.store.drafts.settings.refused.isEmpty());

    const QJsonObject saved{{QStringLiteral("idle_action"), QStringLiteral("safe-lock")}};
    rig.dispatcher.Request(Source::Keeper, keeper::kWriteSettings, {{QStringLiteral("fields"), saved}});
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("fields"), saved}}));
    QCOMPARE(rig.store.settings.vaultFields, saved);
}

void DispatcherTest::WriteSettingsBeforeAReadSendsNothing() {
    Rig rig;
    rig.Connect();
    rig.outbox.haoma.clear();
    rig.dispatcher.Request(Source::Keeper, keeper::kWriteSettings, {{QStringLiteral("fields"), QJsonObject()}});
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("fields"), QJsonObject()}}));
    QVERIFY(rig.outbox.haoma.isEmpty());
}

void DispatcherTest::DaemonDied() {
    Rig rig;
    rig.Keeper({{QStringLiteral("event"), QStringLiteral("daemon_died")}, {QStringLiteral("name"), QStringLiteral("haoma")}});
    QCOMPARE(rig.store.session.daemonDied, QStringLiteral("haoma"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].views.Has(View::StatusLight));
}

void DispatcherTest::KeeperGoneDropsItsRequests() {
    Rig rig;
    rig.store.lock.mode = QStringLiteral("unlocked");
    rig.store.session.apiAddr = QStringLiteral("a");
    rig.dispatcher.OnAction(Source::System, em::system_events::kIdleTimer);
    const QString id = rig.LastKeeperId();
    QCOMPARE(rig.dispatcher.PendingCount(), 1);
    rig.dispatcher.OnAction(Source::System, em::system_events::kKeeperGone);
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
    QVERIFY(rig.store.session.keeperGone);
    QVERIFY(rig.store.session.apiAddr.isEmpty());
    QVERIFY(rig.store.lock.mode.isEmpty());
    rig.heard.clear();
    rig.Keeper(Ok(id, {{QStringLiteral("mode"), QStringLiteral("soft-lock")}}));
    QVERIFY(rig.store.lock.mode.isEmpty());
    QVERIFY(rig.heard.isEmpty());
    const qsizetype sent = rig.outbox.keeper.size();
    rig.dispatcher.OnAction(Source::System, em::system_events::kIdleTimer);
    rig.dispatcher.Request(Source::Keeper, keeper::kReadSettings);
    QCOMPARE(rig.outbox.keeper.size(), sent);
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

void DispatcherTest::KeeperLineHasItsNewline() {
    Rig rig;
    rig.dispatcher.OnAction(Source::System, em::system_events::kIdleTimer);
    QCOMPARE(rig.outbox.rawKeeper.size(), 1);
    QVERIFY(rig.outbox.rawKeeper[0].endsWith('\n'));
    QCOMPARE(rig.outbox.rawKeeper[0].count('\n'), 1);
}

void DispatcherTest::KeeperUnknownIdIsDropped() {
    Rig rig;
    rig.Keeper(Ok(QStringLiteral("k-9"), {{QStringLiteral("mode"), QStringLiteral("soft-lock")}}));
    rig.Keeper({{QStringLiteral("ok"), true}});
    rig.Keeper({{QStringLiteral("event"), QStringLiteral("no_such_event")}});
    QVERIFY(rig.store.lock.mode.isEmpty());
    QVERIFY(rig.heard.isEmpty());
}

void DispatcherTest::WelcomeFillsStateAndSendsTheReads() {
    Rig rig;
    rig.Connect();
    QCOMPARE(rig.outbox.haoma.size(), 1);
    const QJsonObject hello = rig.outbox.haoma[0];
    QCOMPARE(hello.value(QStringLiteral("type")).toString(), QStringLiteral("hello"));
    QCOMPARE(hello.value(QStringLiteral("payload")).toObject().value(QStringLiteral("client_name")).toString(),
             QStringLiteral("haoma-notes"));
    const QString id = rig.LastHaomaId();
    QVERIFY(!id.isEmpty());
    rig.outbox.haoma.clear();
    rig.heard.clear();

    rig.Haoma(wire::kWelcome, id,
              {{QStringLiteral("daemon_version"), QStringLiteral("1.2.3")},
               {QStringLiteral("protocol_version"), wire::kProtocolVersion},
               {QStringLiteral("self_nick"), QStringLiteral("me")},
               {QStringLiteral("self_nick_is_default"), true},
               {QStringLiteral("chat_font_scale"), kScale},
               {QStringLiteral("default_retention_sec"), kDaySec},
               {QStringLiteral("default_send_receipts"), true}});
    QCOMPARE(rig.store.session.daemonVersion, QStringLiteral("1.2.3"));
    QCOMPARE(rig.store.session.protocolVersion, wire::kProtocolVersion);
    QCOMPARE(rig.store.settings.selfNick, QStringLiteral("me"));
    QVERIFY(rig.store.settings.selfNickIsDefault);
    QCOMPARE(rig.store.settings.chatFontScale, kScale);
    QCOMPARE(rig.store.settings.defaultRetentionSec, std::uint64_t{kDaySec});
    QVERIFY(rig.store.settings.defaultSendReceipts);
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Session));
    QVERIFY(rig.heard[0].parts.Has(Part::Settings));

    const QStringList want{
        QStringLiteral("subscribe"),     QStringLiteral("list_peers"),
        QStringLiteral("list_chats"),
        QStringLiteral("system_info"),   QStringLiteral("list_inherited_contacts"),
        QStringLiteral("invitations_list"), QStringLiteral("external_probe_burst"),
        QStringLiteral("devicelinks_list"), QStringLiteral("get_destroy_pin"),
        QStringLiteral("client_focus"),
    };
    QCOMPARE(rig.outbox.HaomaTypes(), want);
    for (const QJsonObject& frame : rig.outbox.haoma.mid(0, want.size() - 1)) {
        QVERIFY(frame.value(QStringLiteral("id")).toString().startsWith(QStringLiteral("h-")));
        QVERIFY(!frame.contains(QStringLiteral("payload")));
    }
    QCOMPARE(rig.outbox.haoma.last(),
             QJsonObject({{QStringLiteral("type"), QStringLiteral("client_focus")},
                          {QStringLiteral("payload"), QJsonObject({{QStringLiteral("chat_id"), QString()},
                                                                   {QStringLiteral("scroll_position"), 0}})}}));
    QCOMPARE(rig.dispatcher.PendingCount(), want.size() - 1);

    QString peersId;
    for (const QJsonObject& frame : rig.outbox.haoma) {
        if (frame.value(QStringLiteral("type")).toString() == QStringLiteral("list_peers")) {
            peersId = frame.value(QStringLiteral("id")).toString();
        }
    }
    rig.outbox.haoma.clear();
    rig.Haoma(wire::kPeersListed, peersId,
              {{QStringLiteral("peers"), QJsonArray{QJsonObject{{QStringLiteral("id"), QStringLiteral("p-bob")},
                                                                {QStringLiteral("nick"), QStringLiteral("bob")}}}}});
    QCOMPARE(rig.outbox.HaomaTypes(), QStringList({QStringLiteral("peer_self_probe")}));
    QCOMPARE(rig.outbox.haoma.last().value(QStringLiteral("payload")).toObject(),
             QJsonObject({{QStringLiteral("peer_id"), QStringLiteral("p-bob")}}));

    Rig withMode;
    withMode.store.lock.mode = QStringLiteral("unlocked");
    withMode.Connect();
    const QString helloId = withMode.LastHaomaId();
    withMode.outbox.haoma.clear();
    withMode.Haoma(wire::kWelcome, helloId, {{QStringLiteral("daemon_version"), QStringLiteral("1")}});
    QCOMPARE(withMode.outbox.HaomaTypes().mid(0, 2),
             QStringList({QStringLiteral("subscribe"), QStringLiteral("client_lock_state")}));
}

void DispatcherTest::ClientLockStateFollowsTheMode() {
    Rig rig;
    rig.store.lock.mode = QStringLiteral("unlocked");
    rig.Connect();
    rig.outbox.haoma.clear();

    rig.Mode(keeper::kModeSoftLock);
    QCOMPARE(rig.outbox.HaomaTypes(),
             QStringList({QStringLiteral("client_focus"), QStringLiteral("client_lock_state")}));
    QCOMPARE(rig.outbox.haoma[1],
             QJsonObject({{QStringLiteral("type"), QStringLiteral("client_lock_state")},
                          {QStringLiteral("payload"), QJsonObject({{QStringLiteral("soft_locked"), true}})}}));
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.outbox.haoma.size(), 3);
    QCOMPARE(rig.outbox.haoma[2].value(QStringLiteral("payload")).toObject().value(QStringLiteral("soft_locked")),
             QJsonValue(false));
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.outbox.haoma.size(), 3);
    QCOMPARE(rig.dispatcher.PendingCount(), 1);  
}

void DispatcherTest::ConfirmOnlyReplyChangesNothing() {
    Rig rig;
    rig.Connect();
    rig.dispatcher.Request(Source::Haoma, wire::kSendDelete, {{QStringLiteral("target_msg_id"), QStringLiteral("x")}});
    const QString id = rig.LastHaomaId();
    QCOMPARE(rig.outbox.haoma.last()
                 .value(QStringLiteral("payload"))
                 .toObject()
                 .value(QStringLiteral("target_msg_id"))
                 .toString(),
             QStringLiteral("x"));
    rig.heard.clear();
    rig.Haoma(wire::kDeleteSent, id);
    QVERIFY(rig.heard.isEmpty());
    QCOMPARE(rig.dispatcher.PendingCount(), 1);  
}

void DispatcherTest::ReplyToAnotherRequestIsDropped() {
    Rig rig;
    rig.Connect();
    rig.Haoma(wire::kTextSent, rig.LastHaomaId());  
    QVERIFY(rig.store.session.daemonVersion.isEmpty());
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

void DispatcherTest::ErrorReplyEndsTheRequest() {
    Rig rig;
    rig.Connect();
    rig.heard.clear();
    rig.Haoma(wire::kError, rig.LastHaomaId(),
              {{QStringLiteral("code"), QStringLiteral("unauthorized")}, {QStringLiteral("message"), QStringLiteral("m")}});
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
    QVERIFY(rig.heard.isEmpty());
    rig.Haoma(wire::kError, {}, {{QStringLiteral("code"), QStringLiteral("x")}});
    QVERIFY(rig.heard.isEmpty());
}

void DispatcherTest::ShownPeerProbes() {
    Rig rig;
    rig.Connect();
    rig.outbox.haoma.clear();
    const auto shown = [&rig](const QString& peerId) {
        rig.dispatcher.OnAction(Source::Person, em::person_actions::kShownPeer, {{QStringLiteral("peer_id"), peerId}});
    };
    const auto probedPeer = [&rig] {
        return rig.outbox.haoma.first().value(QStringLiteral("payload")).toObject().value(QStringLiteral("peer_id"));
    };

    em::PeerEntry gone;
    gone.id = QStringLiteral("gone");
    gone.retiredAt = 1;
    rig.store.contacts.rows = QList<em::PeerEntry>{gone};
    shown(QStringLiteral("x"));
    rig.outbox.haoma.clear();
    shown({});
    QCOMPARE(rig.outbox.HaomaTypes(), QStringList({QStringLiteral("external_probe_burst")}));

    em::PeerEntry live;
    live.id = QStringLiteral("live");
    rig.store.contacts.rows = QList<em::PeerEntry>{live};
    rig.store.status.externalReach = em::ReachState{.ok = true, .at = QDateTime::currentSecsSinceEpoch()};
    rig.outbox.haoma.clear();
    shown(QStringLiteral("p"));
    QCOMPARE(rig.store.status.shownPeer, QStringLiteral("p"));
    QCOMPARE(rig.outbox.HaomaTypes(), QStringList({QStringLiteral("peer_self_probe")}));
    QCOMPARE(probedPeer(), QJsonValue(QStringLiteral("p")));

    constexpr qint64 kOld = 31;
    rig.store.status.externalReach.at -= kOld;
    rig.outbox.haoma.clear();
    shown({});
    QCOMPARE(rig.outbox.HaomaTypes(),
             QStringList({QStringLiteral("peer_self_probe"), QStringLiteral("external_probe_burst")}));
    QCOMPARE(probedPeer(), QJsonValue(QStringLiteral("live")));
}

void DispatcherTest::PeerReachPushesAndLock() {
    Rig rig;
    rig.Connect();
    constexpr qint64 kSelfAt = 100;
    constexpr qint64 kExternalAt = 200;
    constexpr qint64 kProbedAt = 999;
    constexpr qint64 kAfterLockAt = 300;

    rig.Haoma(wire::kPeerSelfReachChanged, {},
              {{QStringLiteral("peer_id"), QStringLiteral("p")}, {QStringLiteral("ok"), true}, {QStringLiteral("at"), kSelfAt}});
    QCOMPARE(rig.store.status.selfReach.value(QStringLiteral("p")).ok, true);
    QCOMPARE(rig.store.status.selfReach.value(QStringLiteral("p")).at, qint64(100));
    QVERIFY(!rig.heard.isEmpty());
    QVERIFY(rig.heard.last().parts.Has(Part::Status));

    rig.Haoma(wire::kExternalReachChanged, {}, {{QStringLiteral("ok"), false}, {QStringLiteral("at"), kExternalAt}});
    QCOMPARE(rig.store.status.externalReach.ok, false);
    QCOMPARE(rig.store.status.externalReach.at, qint64(200));

    rig.dispatcher.OnAction(Source::Person, em::person_actions::kShownPeer, {{QStringLiteral("peer_id"), QStringLiteral("p")}});
    QString probeId;
    for (const QJsonObject& frame : rig.outbox.haoma) {
        if (frame.value(QStringLiteral("type")).toString() == QStringLiteral("peer_self_probe")) {
            probeId = frame.value(QStringLiteral("id")).toString();
        }
    }
    QVERIFY(!probeId.isEmpty());
    rig.heard.clear();
    rig.Haoma(wire::kPeerSelfProbed, probeId,
              {{QStringLiteral("peer_id"), QStringLiteral("p")}, {QStringLiteral("ok"), false}, {QStringLiteral("at"), kProbedAt}});
    QVERIFY(rig.heard.isEmpty());
    QCOMPARE(rig.store.status.selfReach.value(QStringLiteral("p")).at, qint64(100));

    rig.Mode("safe-lock");
    QVERIFY(rig.store.status.selfReach.isEmpty());
    QCOMPARE(rig.store.status.externalReach.ok, false);
    QCOMPARE(rig.store.status.externalReach.at, qint64(0));

    rig.Haoma(wire::kExternalReachChanged, {}, {{QStringLiteral("ok"), true}, {QStringLiteral("at"), kAfterLockAt}});
    QCOMPARE(rig.store.status.externalReach.ok, true);
    QCOMPARE(rig.store.status.externalReach.at, qint64(300));
}

void DispatcherTest::UnlinkReadsTheListAgain() {
    Rig rig;
    rig.Connect();
    rig.store.linkedDevices.devices = QList<em::LinkedDevice>{{.peerId = QStringLiteral("p"), .linkedAt = 1}};
    rig.outbox.haoma.clear();
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kUnlink, {{QStringLiteral("peer_id"), QStringLiteral("p")}});
    QCOMPARE(rig.outbox.HaomaTypes(), QStringList({QStringLiteral("unlink_device")}));
    const QString id = rig.LastHaomaId();
    rig.outbox.haoma.clear();
    rig.Haoma(wire::kDeviceUnlinked, id, {{QStringLiteral("unlinked"), true}});
    QCOMPARE(rig.outbox.HaomaTypes(),
             QStringList({QStringLiteral("devicelinks_list"), QStringLiteral("get_destroy_pin")}));
    rig.outbox.haoma.clear();
    rig.Haoma(wire::kDeviceUnlinked, QStringLiteral("not-mine"), {{QStringLiteral("unlinked"), true}});
    QVERIFY(rig.outbox.HaomaTypes().isEmpty());
}

void DispatcherTest::PushWithoutHandlerSendsNoThen() {
    const auto* row = std::ranges::find_if(em::kEventsMap, [](const em::Row& r) {
        return r.source == Source::Haoma && r.kind == Kind::Push && !r.state.Empty() && !r.then.Empty() &&
               !em::HasHandler(r.source, r.kind, r.name);
    });
    if (row == em::kEventsMap.end()) {
        QSKIP("every push with requests after it has a handler");
    }
    Rig rig;
    rig.Connect();
    rig.outbox.haoma.clear();
    rig.Haoma(row->name);
    QVERIFY(rig.outbox.haoma.isEmpty());
    QVERIFY(rig.heard.size() == 1);  
}

void DispatcherTest::PingGetsPong() {
    Rig rig;
    rig.Connect();
    rig.outbox.haoma.clear();
    const qsizetype pending = rig.dispatcher.PendingCount();
    rig.Haoma(wire::kPing);
    QCOMPARE(rig.outbox.haoma.size(), 1);
    QCOMPARE(rig.outbox.haoma[0], QJsonObject({{QStringLiteral("type"), QStringLiteral("pong")}}));
    QCOMPARE(rig.dispatcher.PendingCount(), pending);
}

void DispatcherTest::DaemonStorePushes() {
    Rig rig;
    rig.Haoma(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("ann")}});
    QCOMPARE(rig.store.settings.selfNick, QStringLiteral("ann"));
    QVERIFY(!rig.store.settings.selfNickIsDefault);
    rig.Haoma(wire::kChatFontScale, {}, {{QStringLiteral("scale"), kOtherScale}});
    QCOMPARE(rig.store.settings.chatFontScale, kOtherScale);
    rig.Haoma(wire::kChatDefaultsChanged, {},
              {{QStringLiteral("retention_sec"), kMinuteSec},{QStringLiteral("send_receipts"), true}});
    QCOMPARE(rig.store.settings.defaultRetentionSec, std::uint64_t{kMinuteSec});
    QVERIFY(rig.store.settings.defaultSendReceipts);
    const em::Store before = rig.store;
    const QJsonObject snapshot{{QStringLiteral("notifications_on_lock"), true}};
    rig.Haoma(wire::kSettingsChanged, {}, {{QStringLiteral("settings"), snapshot}});
    QVERIFY(rig.store == before);
    QCOMPARE(rig.heard.size(), 3);
    for (const Heard& heard : rig.heard) {
        QVERIFY(heard.parts.Has(Part::Settings));
    }
    QVERIFY(rig.heard.at(0).views.Has(View::Settings));
    QVERIFY(rig.heard.at(1).views.Empty());
    QVERIFY(rig.heard.at(2).views.Has(View::Settings));
    rig.Haoma(wire::kChatFontScale, {}, {{QStringLiteral("scale"), kOtherScale}});
    QCOMPARE(rig.heard.size(), 3);
}

void DispatcherTest::DestroyDevice() {
    Rig rig;
    rig.Haoma(wire::kDestroyDevice);
    QVERIFY(rig.store.session.beingDestroyed);
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].views.Has(View::Cover));
}

void DispatcherTest::NothingGoesToHaomaWhileDown() {
    Rig rig;
    rig.dispatcher.Request(Source::Haoma, wire::kListPeers);
    rig.Haoma(wire::kPing);
    QVERIFY(rig.outbox.haoma.isEmpty());
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

void DispatcherTest::ConnectionLostDropsHaomaRequests() {
    Rig rig;
    rig.Connect();
    rig.dispatcher.OnAction(Source::System, em::system_events::kIdleTimer);
    QCOMPARE(rig.dispatcher.PendingCount(), 2);  
    const QString helloId = rig.LastHaomaId();
    rig.dispatcher.OnAction(Source::System, em::system_events::kHaomaConnectionLost);
    QVERIFY(!rig.store.session.haomaConnected);
    QCOMPARE(rig.dispatcher.PendingCount(), 1);  
    rig.Haoma(wire::kWelcome, helloId, {{QStringLiteral("daemon_version"), QStringLiteral("1")}});
    QVERIFY(rig.store.session.daemonVersion.isEmpty());
}

void DispatcherTest::BadFramesAreDropped() {
    Rig rig;
    rig.dispatcher.OnHaomaFrame(QByteArrayLiteral("not json"));
    rig.dispatcher.OnHaomaFrame(QByteArrayLiteral("[1,2]"));
    rig.dispatcher.OnHaomaFrame(Frame("no_such_frame"));
    rig.dispatcher.OnHaomaFrame(Frame(wire::kWelcome, QStringLiteral("h-77")));
    rig.dispatcher.OnKeeperLine(QByteArrayLiteral("{"));
    rig.dispatcher.Request(Source::Haoma, "no_such_request");
    rig.dispatcher.Request(Source::Person, em::person_actions::kSend);
    QVERIFY(rig.heard.isEmpty());
    QVERIFY(rig.outbox.haoma.isEmpty());
    QVERIFY(rig.outbox.keeper.isEmpty());
}

void DispatcherTest::NickIsReplyAndPush() {
    Rig rig;
    rig.Connect();
    rig.store.settings.selfNick = QStringLiteral("old");
    rig.dispatcher.Request(Source::Haoma, wire::kSetNick, {{QStringLiteral("nick"), QStringLiteral("new")}});
    const QString id = rig.LastHaomaId();
    const qsizetype pending = rig.dispatcher.PendingCount();
    rig.heard.clear();
    rig.Haoma(wire::kNick, id, {{QStringLiteral("nick"), QStringLiteral("new")}});
    QCOMPARE(rig.store.settings.selfNick, QStringLiteral("new"));
    QCOMPARE(rig.heard.size(), 1);
    QCOMPARE(rig.dispatcher.PendingCount(), pending - 1);
    rig.Haoma(wire::kNick, {}, {{QStringLiteral("nick"), QStringLiteral("new")}});
    QCOMPARE(rig.store.settings.selfNick, QStringLiteral("new"));
    QCOMPARE(rig.heard.size(), 1);
}

void DispatcherTest::ReconnectDropsOldRequests() {
    Rig rig;
    rig.Connect();
    const QString oldHello = rig.LastHaomaId();
    rig.Connect();
    QCOMPARE(rig.dispatcher.PendingCount(), 1);  
    QVERIFY(rig.LastHaomaId() != oldHello);
    rig.Haoma(wire::kWelcome, oldHello, {{QStringLiteral("daemon_version"), QStringLiteral("1")}});
    QVERIFY(rig.store.session.daemonVersion.isEmpty());
}

void DispatcherTest::TimelineRowsHaveHandlers() {
    struct Target {
        Source source;
        Kind kind;
        std::string_view name;
    };
    const auto targets = std::to_array<Target>({
        {Source::Haoma, Kind::Reply, wire::kTextSent},
        {Source::Haoma, Kind::Push, wire::kTimelineEvent},
        {Source::Haoma, Kind::Push, wire::kDeliveryStatus},
        {Source::Haoma, Kind::Reply, wire::kTimelinePage},
        {Source::Haoma, Kind::Push, wire::kTimelineEventDeleted},
        {Source::Haoma, Kind::Push, wire::kChatCleared},
        {Source::Haoma, Kind::Reply, wire::kChatSearched},
    });
    QStringList missing;
    for (const Target& target : targets) {
        if (!em::HasHandler(target.source, target.kind, target.name)) {
            missing.append(ToQString(target.name));
        }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
}

void DispatcherTest::TimelineEventMergesAndIsHeard() {
    Rig rig;
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    QCOMPARE(Rows(rig.store).size(), 1);
    QCOMPARE(Rows(rig.store).at(0).msgId, QStringLiteral("m"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Timeline));
    QVERIFY(rig.heard[0].views.Has(View::Timeline));
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    QJsonObject noChat = WireEvent(QStringLiteral("n"), 2);
    noChat.remove(QStringLiteral("chat_id"));
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(noChat));
    QCOMPARE(rig.heard.size(), 1);
    QCOMPARE(rig.store.timeline.chats.size(), 1);
}

void DispatcherTest::InvitationMarkerSendsInvitationsList() {
    Rig rig;
    rig.Connect();
    rig.outbox.haoma.clear();
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    QVERIFY(rig.outbox.haoma.isEmpty());

    QJsonObject marker = WireEvent(QStringLiteral("i"), 2);
    marker.insert(QStringLiteral("direction"), QStringLiteral("in"));
    marker.insert(QStringLiteral("kind"), QStringLiteral("invitation"));
    marker.insert(QStringLiteral("body"), QJsonObject{{QStringLiteral("expires_at"), 1},
                                                      {QStringLiteral("state"), QStringLiteral("live")}});
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(marker));
    QCOMPARE(rig.outbox.HaomaTypes(), QStringList({QStringLiteral("invitations_list")}));
    QVERIFY(!rig.outbox.haoma.last().contains(QStringLiteral("payload")));

    marker.remove(QStringLiteral("chat_id"));
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(marker));
    QCOMPARE(rig.outbox.HaomaTypes().size(), 2);
}

void DispatcherTest::TimelinePageMergesEveryRow() {
    Rig rig;
    rig.Connect();
    AskPage(rig);
    const QString id = rig.LastHaomaId();
    em::AddPendingText(rig.store.timeline,
                       em::PendingText{QStringLiteral("h-x"), kChat, QStringLiteral("t"), 1, QStringLiteral("m2"), {}});
    rig.heard.clear();
    rig.Haoma(wire::kTimelinePage, id,
              {{QStringLiteral("peer_id"), QStringLiteral("p")},
               {QStringLiteral("events"), QJsonArray{WireEvent(QStringLiteral("m2"), 2), WireEvent(QStringLiteral("m1"), 1)}},
               {QStringLiteral("has_more"), false}});
    QCOMPARE(Rows(rig.store).size(), 2);
    QCOMPARE(Rows(rig.store).at(0).msgId, QStringLiteral("m1"));
    QVERIFY(rig.store.timeline.chats.value(kChat).pending.isEmpty());
    QCOMPARE(rig.heard.size(), 1);
}

void DispatcherTest::Section5PageBringsNoTombstoneBack() {
    Rig rig;
    rig.Connect();
    QJsonObject tombstone = WireEvent(QStringLiteral("m"), 1);
    tombstone.remove(QStringLiteral("body"));
    tombstone.insert(QStringLiteral("deleted_at"), 3);
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(tombstone));

    QJsonObject edited = WireEvent(QStringLiteral("m"), 1);
    edited.insert(QStringLiteral("edited_at"), 4);
    rig.dispatcher.Request(Source::Haoma, wire::kListTimeline, {{QStringLiteral("peer_id"), QStringLiteral("p")}});
    rig.Haoma(wire::kTimelinePage, rig.LastHaomaId(), {{QStringLiteral("events"), QJsonArray{edited}}});
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(edited));
    QCOMPARE(Rows(rig.store).size(), 1);
    QVERIFY(Rows(rig.store).at(0).body.isEmpty());
    QCOMPARE(Rows(rig.store).at(0).editedAt, std::int64_t{0});
    QCOMPARE(Rows(rig.store).at(0).deletedAt, std::int64_t{3});
}

void DispatcherTest::Section4DeliveryPushThroughTheDispatcher() {
    Rig rig;
    QJsonObject event = WireEvent(QStringLiteral("m"), 1);
    event.insert(QStringLiteral("envelope_id"), QStringLiteral("e"));
    event.insert(QStringLiteral("delivery_state"), QStringLiteral("sent"));
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(event));
    rig.heard.clear();
    rig.Haoma(wire::kDeliveryStatus, {},
              {{QStringLiteral("envelope_id"), QStringLiteral("e")}, {QStringLiteral("state"), QStringLiteral("read")}});
    QCOMPARE(Rows(rig.store).at(0).deliveryState, QStringLiteral("read"));
    QCOMPARE(rig.heard.size(), 1);
    rig.Haoma(wire::kDeliveryStatus, {},
              {{QStringLiteral("envelope_id"), QStringLiteral("e")}, {QStringLiteral("state"), QStringLiteral("sent")}});
    QCOMPARE(Rows(rig.store).at(0).deliveryState, QStringLiteral("read"));
    QCOMPARE(rig.heard.size(), 1);
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(event));
    QCOMPARE(Rows(rig.store).at(0).deliveryState, QStringLiteral("read"));
}

void DispatcherTest::Section4RetentionPushRemovesTheRow() {
    Rig rig;
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    rig.heard.clear();
    const QJsonObject swept{{QStringLiteral("chat_id"), kChat}, {QStringLiteral("recv_seq"), 1}};
    rig.Haoma(wire::kTimelineEventDeleted, {}, swept);
    QVERIFY(Rows(rig.store).isEmpty());
    QCOMPARE(rig.heard.size(), 1);
    rig.Haoma(wire::kTimelineEventDeleted, {}, swept);
    QCOMPARE(rig.heard.size(), 1);
}

void DispatcherTest::Section8TextSentFindsItsPendingText() {
    Rig rig;
    rig.Connect();
    rig.dispatcher.Request(Source::Haoma, wire::kSendText,
                           {{QStringLiteral("peer_id"), QStringLiteral("p")}, {QStringLiteral("text"), QStringLiteral("t")}});
    const QString id = rig.LastHaomaId();
    em::AddPendingText(rig.store.timeline, em::PendingText{id, kChat, QStringLiteral("t"), 1, {}, {}});
    rig.heard.clear();
    rig.Haoma(wire::kTextSent, id,
              {{QStringLiteral("msg_id"), QStringLiteral("m")}, {QStringLiteral("envelope_id"), QStringLiteral("e")}});
    QCOMPARE(rig.store.timeline.chats.value(kChat).pending.at(0).msgId, QStringLiteral("m"));
    QCOMPARE(rig.heard.size(), 1);
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    QVERIFY(rig.store.timeline.chats.value(kChat).pending.isEmpty());
    QCOMPARE(rig.heard.size(), 2);
}

void DispatcherTest::SafeLockAndHardLockDropTheTimeline() {
    Rig rig;
    rig.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    rig.Mode(keeper::kModeSoftLock);
    QCOMPARE(Rows(rig.store).size(), 1);
    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig locked;
        locked.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
        em::AddPendingText(locked.store.timeline, em::PendingText{QStringLiteral("h-1"), kChat, QStringLiteral("t"), 1, {}, {}});
        locked.heard.clear();
        locked.Mode(mode);
        QVERIFY(locked.store.timeline.chats.isEmpty());
        QCOMPARE(locked.heard.size(), 1);
        QVERIFY(locked.heard[0].parts.Has(Part::Timeline));
    }
    Rig replyFirst;
    replyFirst.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
    replyFirst.store.lock.mode = QStringLiteral("safe-lock");
    replyFirst.store.lock.reason = QStringLiteral("idle");
    replyFirst.heard.clear();
    replyFirst.Mode(keeper::kModeSafeLock);
    QVERIFY(replyFirst.store.timeline.chats.isEmpty());
    QCOMPARE(replyFirst.heard.size(), 1);

    for (const std::string_view mode : {keeper::kModeSafeLock, keeper::kModeHardLock}) {
        Rig late;
        late.Connect();
        late.Mode(mode);
        late.heard.clear();
        late.Haoma(wire::kTimelineEvent, {}, Pushed(WireEvent(QStringLiteral("m"), 1)));
        late.dispatcher.Request(Source::Haoma, wire::kListTimeline, {{QStringLiteral("peer_id"), QStringLiteral("p")}});
        late.Haoma(wire::kTimelinePage, late.LastHaomaId(),
                   {{QStringLiteral("events"), QJsonArray{WireEvent(QStringLiteral("n"), 2)}}});
        QVERIFY(late.store.timeline.chats.isEmpty());
        QVERIFY(late.heard.isEmpty());
    }
}

void DispatcherTest::Section8PageDropsSentPendingTexts() {
    Rig rig;
    rig.Connect();
    em::AddPendingText(rig.store.timeline, em::PendingText{QStringLiteral("h-1"), kChat, QStringLiteral("t"), 1,
                                                           QStringLiteral("gone"), {}});
    em::AddPendingText(rig.store.timeline,
                       em::PendingText{QStringLiteral("h-2"), kChat, QStringLiteral("u"), 2, {}, {}});
    AskPage(rig);
    rig.Haoma(wire::kTimelinePage, rig.LastHaomaId(),
              {{QStringLiteral("peer_id"), QStringLiteral("p")},
               {QStringLiteral("events"), QJsonArray{WireEvent(QStringLiteral("m"), 1)}}});
    const QList<em::PendingText> pending = rig.store.timeline.chats.value(kChat).pending;
    QCOMPARE(pending.size(), 1);
    QCOMPARE(pending.at(0).requestId, QStringLiteral("h-2"));
}

void DispatcherTest::SameAnswerTwiceIsHeardTwice() {
    Rig rig;
    for (int i = 0; i < 2; ++i) {
        RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
        rig.Keeper(Refused(rig.LastKeeperId(), keeper::kCodeWrongPassphrase));
    }
    QCOMPARE(rig.heard.size(), 2);
    QCOMPARE(rig.store.lock.refusedCount, std::uint64_t{2});

    rig.heard.clear();
    for (int i = 0; i < 2; ++i) {
        rig.dispatcher.Request(Source::Keeper, keeper::kReadSettings);
        rig.Keeper(Refused(rig.LastKeeperId(), keeper::kCodeLocked));
    }
    QCOMPARE(rig.heard.size(), 2);
    QCOMPARE(rig.store.settings.refusedCount, std::uint64_t{2});

    rig.heard.clear();
    const QJsonObject fields{{QStringLiteral("idle_action"), QStringLiteral("soft-lock")}};
    for (int i = 0; i < 2; ++i) {
        rig.dispatcher.Request(Source::Keeper, keeper::kWriteSettings, {{QStringLiteral("fields"), fields}});
        rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("fields"), fields}}));
    }
    QCOMPARE(rig.heard.size(), 2);
    QCOMPARE(rig.store.settings.savedCount, std::uint64_t{2});

    rig.heard.clear();
    for (int i = 0; i < 2; ++i) {
        rig.Keeper({{QStringLiteral("event"), QStringLiteral("daemon_died")}, {QStringLiteral("name"), QStringLiteral("haoma")}});
    }
    QCOMPARE(rig.heard.size(), 2);
    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("api_addr"), QStringLiteral("a")}}));
    QVERIFY(rig.store.session.daemonDied.isEmpty());
}

namespace {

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
    ~LogCapture() { qInstallMessageHandler(previous); }

    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.dispatch.debug=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

constexpr QLatin1StringView kSecretBody{"body-3e8a"};
constexpr QLatin1StringView kSecretFile{"file-71c2"};
constexpr QLatin1StringView kSecretPeer{"peer-4d90"};
constexpr QLatin1StringView kSecretError{"error-onion-a1b7"};
constexpr QLatin1StringView kSecretPending{"pending-5f2e"};

void TimelineSecrets(Rig& rig) {
    QJsonObject text = WireEvent(QStringLiteral("m1"), 1);
    text.insert(QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), kSecretBody}});
    text.insert(QStringLiteral("envelope_id"), QStringLiteral("e1"));
    QJsonObject file = WireEvent(QStringLiteral("m2"), 2);
    file.insert(QStringLiteral("direction"), QStringLiteral("in"));
    file.insert(QStringLiteral("kind"), QStringLiteral("file"));
    file.insert(QStringLiteral("sender_peer_id"), kSecretPeer);
    file.insert(QStringLiteral("body"), QJsonObject{{QStringLiteral("name"), kSecretFile}});
    QJsonObject timer = WireEvent(QStringLiteral("m3"), 3);
    timer.insert(QStringLiteral("kind"), QStringLiteral("timer_change"));
    timer.insert(QStringLiteral("body"), QJsonObject{{QStringLiteral("changed_by"), kSecretPeer}});
    QJsonObject reaction = WireEvent(QStringLiteral("m4"), 4);
    reaction.insert(QStringLiteral("kind"), QStringLiteral("reaction"));
    reaction.insert(QStringLiteral("sender_peer_id"), kSecretPeer);
    reaction.insert(QStringLiteral("body"), QJsonObject{{QStringLiteral("target_msg_id"), QStringLiteral("m1")},
                                                        {QStringLiteral("emoji"), QStringLiteral("+")}});
    for (const QJsonObject& event : {text, file, timer, reaction}) {
        rig.Haoma(wire::kTimelineEvent, {}, Pushed(event));
    }
    QJsonObject deleted = text;
    deleted.insert(QStringLiteral("deleted_at"), 1);
    rig.dispatcher.Request(Source::Haoma, wire::kListTimeline, {{QStringLiteral("peer_id"), kSecretPeer}});
    rig.Haoma(wire::kTimelinePage, rig.LastHaomaId(),
              {{QStringLiteral("peer_id"), kSecretPeer}, {QStringLiteral("events"), QJsonArray{deleted, text, file}}});
    rig.Haoma(wire::kDeliveryStatus, {},
              {{QStringLiteral("envelope_id"), QStringLiteral("e1")},
               {QStringLiteral("state"), QStringLiteral("read")},
               {QStringLiteral("last_error"), kSecretError}});

    rig.dispatcher.Request(Source::Haoma, wire::kSendText,
                           {{QStringLiteral("peer_id"), kSecretPeer}, {QStringLiteral("text"), kSecretPending}});
    const QString id = rig.LastHaomaId();
    em::AddPendingText(rig.store.timeline, em::PendingText{id, kChat, kSecretPending, 1, {}, {}});
    rig.Haoma(wire::kTextSent, id, {{QStringLiteral("msg_id"), QStringLiteral("m5")}});
    rig.Haoma(wire::kTimelineEventDeleted, {}, {{QStringLiteral("chat_id"), kChat}, {QStringLiteral("recv_seq"), 1}});
    QVERIFY(Rows(rig.store).size() == 3);
    em::ChatEntry chat;
    chat.chatId = QString(kChat);
    chat.peerId = kSecretPeer;
    rig.store.chats.rows.append(chat);
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kDeleteMessage,
                            {{QStringLiteral("chat_id"), kChat}, {QStringLiteral("msg_id"), QStringLiteral("m1")}});
}

}  

void DispatcherTest::NoSecretInTheLog() {
    const QString passphrase = QStringLiteral("passphrase-7f3a");
    const QString pin = QStringLiteral("pin-5521");
    const QString message = QStringLiteral("message-onion-9c1d");
    const QString value = QStringLiteral("value-0b4e");
    const QString nick = QStringLiteral("nick-2a6f");
    {
        const LogCapture capture;
        Rig rig;
        rig.Connect();
        RequestSecretString(rig, keeper::kUnlock, passphrase);
        rig.Keeper(Refused(rig.LastKeeperId(), keeper::kCodeWrongPassphrase));
        RequestSecretString(rig, keeper::kCheckPin, pin);
        rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("match"), false}}));
        {
            em::SecretText current(em::SecretText::kPassphraseBytes);
            em::SecretText next(em::SecretText::kPassphraseBytes);
            QVERIFY(current.Append(passphrase));
            QVERIFY(next.Append(pin));
            rig.dispatcher.RequestSecretChange(keeper::kChangePassphrase, current, next);
            rig.Keeper(Refused(rig.LastKeeperId(), keeper::kCodeWrongPassphrase));
            rig.dispatcher.RequestSecretChange(keeper::kChangePin, current, next);
            rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("vault_copy"), true}}));
        }
        rig.Keeper({{QStringLiteral("event"), ToQString(keeper::kStarted)}, {QStringLiteral("arm_keys"), value}});
        rig.dispatcher.Request(Source::Keeper, keeper::kWriteUnlockKeys, {{QStringLiteral("arm_keys"), value}});
        rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("arm_keys"), value}}));
        rig.dispatcher.Request(Source::Keeper, keeper::kWriteSettings,
                               {{QStringLiteral("fields"), QJsonObject({{QStringLiteral("idle_action"), value}})}});
        rig.Keeper(Ok(rig.LastKeeperId(),
                      {{QStringLiteral("fields"), QJsonObject({{QStringLiteral("idle_action"), value}})}}));
        rig.Haoma(wire::kNick, {}, {{QStringLiteral("nick"), nick}});
        rig.Haoma(wire::kError, rig.LastHaomaId(),
                  {{QStringLiteral("code"), QStringLiteral("bad_frame")}, {QStringLiteral("message"), message}});
        TimelineSecrets(rig);
    }
    QLoggingCategory::setFilterRules(QString());
    const QString log = CapturedLog().join(QLatin1Char('\n'));
    QVERIFY(!CapturedLog().isEmpty());
    QVERIFY(log.contains(QStringLiteral("timeline row")));
    QVERIFY(log.contains(QStringLiteral("text_sent id")));
    QVERIFY(log.contains(QStringLiteral("delivery envelope_id")));
    QVERIFY(log.contains(QStringLiteral("retention recv_seq")));
    QVERIFY(log.contains(QStringLiteral("timeline page id")));
    QVERIFY(log.contains(QStringLiteral(" for msg m1")));
    for (const QString& secret : std::initializer_list<QString>{passphrase, pin, message, value, nick, kSecretBody,
                                                                 kSecretFile, kSecretPeer, kSecretError,
                                                                 kSecretPending}) {
        QVERIFY2(!log.contains(secret), qPrintable(secret));
    }
}

namespace {

using em::screens::Screen;

void Started(Rig& rig, std::string_view mode) {
    rig.Keeper({{QStringLiteral("event"), ToQString(keeper::kStarted)},
                {QStringLiteral("first_run"), false},
                {QStringLiteral("vault_exists"), true},
                {QStringLiteral("mode"), ToQString(mode)}});
}

void System(Rig& rig, std::string_view name) { rig.dispatcher.OnAction(Source::System, name); }

void Person(Rig& rig, std::string_view name) { rig.dispatcher.OnAction(Source::Person, name); }

QString TrySubmitPin(Rig& rig) {
    System(rig, em::system_events::kArmKeys);
    if (rig.store.lock.screen != Screen::Armed) {
        return {};
    }
    Person(rig, em::person_actions::kSubmitUnlockPin);
    RequestSecretString(rig, keeper::kCheckPin, QStringLiteral("0000"));
    return rig.LastKeeperId();
}

QString SubmitPin(Rig& rig) {
    QString id = TrySubmitPin(rig);
    if (id.isEmpty()) {
        QTest::qFail("the field did not arm; no check_pin went out", __FILE__, __LINE__);
    }
    return id;
}

QString SubmitPassphrase(Rig& rig) {
    Person(rig, em::person_actions::kSubmitPassphrase);
    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    return rig.LastKeeperId();
}

QJsonObject Match(const QString& id, bool match) { return Ok(id, {{QStringLiteral("match"), match}}); }

}  

void DispatcherTest::HardLockPathThroughTheDispatcher() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);

    System(rig, em::system_events::kArmKeys);
    QCOMPARE(rig.store.lock.screen, Screen::Armed);
    QCOMPARE(rig.heard.size(), 2);
    QVERIFY(rig.heard.last().views.Has(View::Cover));

    Person(rig, em::person_actions::kSubmitUnlockPin);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    RequestSecretString(rig, keeper::kCheckPin, QStringLiteral("0000"));
    rig.Keeper(Match(rig.LastKeeperId(), true));
    QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
    QVERIFY(rig.heard.last().views.Has(View::PassphraseWindow));

    const QString unlock = SubmitPassphrase(rig);
    QCOMPARE(rig.store.lock.screen, Screen::Unlocking);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.screen, Screen::Messenger);
    rig.Keeper(Ok(unlock, {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:1")}}));
    QCOMPARE(rig.store.lock.screen, Screen::Messenger);

    System(rig, em::system_events::kIdleTimer);
    const QString idle = rig.LastKeeperId();
    rig.Mode(keeper::kModeSafeLock);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Keeper(Ok(idle, {{QStringLiteral("mode"), QStringLiteral("safe-lock")}}));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
}

void DispatcherTest::SoftLockPathThroughTheDispatcher() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Mode(keeper::kModeSoftLock);
    const QString check = SubmitPin(rig);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.screen, Screen::Messenger);
    rig.Keeper(Match(check, true));
    QCOMPARE(rig.store.lock.screen, Screen::Messenger);
}

void DispatcherTest::RefusedCheckPinOpensNothing() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Refused(SubmitPin(rig), keeper::kCodeVaultFailed));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Keeper(Match(SubmitPin(rig), false));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
}

void DispatcherTest::WrongPassphrasesAreCounted() {
    Rig rig;
    Started(rig, keeper::kModeSafeLock);
    rig.Keeper(Match(SubmitPin(rig), true));
    rig.Keeper(Refused(SubmitPassphrase(rig), keeper::kCodeWrongPassphrase));
    QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
    QCOMPARE(rig.store.lock.passphraseStrikes, 1);
    rig.Keeper(Refused(SubmitPassphrase(rig), keeper::kCodeVaultLocked));
    QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
    QCOMPARE(rig.store.lock.passphraseStrikes, 1);
    QCOMPARE(rig.store.lock.refusedCode, QStringLiteral("vault_locked"));
    rig.Keeper(Refused(SubmitPassphrase(rig), keeper::kCodeWrongPassphrase));
    rig.Keeper(Refused(SubmitPassphrase(rig), keeper::kCodeWrongPassphrase));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    QCOMPARE(rig.store.lock.passphraseStrikes, 0);
    QVERIFY(rig.heard.last().views.Has(View::Cover));
    QCOMPARE(rig.store.lock.mode, QStringLiteral("safe-lock"));
}

void DispatcherTest::PassphraseTimeoutIsHeard() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Match(SubmitPin(rig), true));
    const qsizetype before = rig.heard.size();
    System(rig, em::system_events::kPassphraseTimeout);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    QCOMPARE(rig.heard.size(), before + 1);
    QCOMPARE(rig.outbox.keeper.size(), 1);  
}

void DispatcherTest::ClosePassphraseIsHeard() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Match(SubmitPin(rig), true));
    QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
    const qsizetype before = rig.heard.size();
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kClosePassphrase);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    QCOMPARE(rig.heard.size(), before + 1);
    QCOMPARE(rig.outbox.keeper.size(), 1);  
}

void DispatcherTest::CloseAndSecondLaunch() {
    Rig rig;
    Started(rig, keeper::kModeSoftLock);
    System(rig, em::system_events::kCloseWindow);
    QVERIFY(!rig.store.lock.windowShown);
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("idle"));
    System(rig, em::system_events::kArmKeys);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    System(rig, em::system_events::kSecondLaunch);
    QVERIFY(rig.store.lock.windowShown);
    System(rig, em::system_events::kCloseWindow);
    QVERIFY(!rig.store.lock.windowShown);
}

void DispatcherTest::PanicDrawsTheCoverFirst() {
    Rig rig;
    Started(rig, keeper::kModeSoftLock);
    SubmitPin(rig);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.screen, Screen::Messenger);
    QList<Screen> seen;
    rig.outbox.onKeeper = [&] { seen.append(rig.store.lock.screen); };
    System(rig, em::system_events::kTripleEscape);
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("panic"));
    QCOMPARE(seen, QList<Screen>{Screen::Cover});
}

void DispatcherTest::KeeperGoneCannotBeArmed() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    System(rig, em::system_events::kArmKeys);
    System(rig, em::system_events::kKeeperGone);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    System(rig, em::system_events::kArmKeys);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.mode, QString());
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
}

void DispatcherTest::LateUnlockAfterPanic() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Match(SubmitPin(rig), true));
    const QString unlock = SubmitPassphrase(rig);
    System(rig, em::system_events::kTripleEscape);
    const QString panic = rig.LastKeeperId();
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Keeper(Ok(unlock, {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:1")}}));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Mode(keeper::kModeHardLock, QStringLiteral("panic"));
    rig.Keeper(Ok(panic, {{QStringLiteral("mode"), QStringLiteral("hard-lock")}}));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
}

void DispatcherTest::LatePinMatchAfterSecondLaunch() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    const QString check = SubmitPin(rig);
    System(rig, em::system_events::kCloseWindow);
    System(rig, em::system_events::kSecondLaunch);
    rig.Keeper(Match(check, true));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
}

namespace {

QJsonObject ModeReply(const QString& id, std::string_view mode) {
    return Ok(id, {{QStringLiteral("mode"), ToQString(mode)}});
}

void SoftLocked(Rig& rig) {
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Match(SubmitPin(rig), true));
    const QString unlock = SubmitPassphrase(rig);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    const QString read = rig.LastKeeperId();
    rig.Keeper(Ok(unlock, {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:1")}}));
    rig.Keeper(Ok(read, {{QStringLiteral("fields"), QJsonObject()}}));
    System(rig, em::system_events::kIdleTimer);
    const QString idle = rig.LastKeeperId();
    rig.Mode(keeper::kModeSoftLock, QStringLiteral("idle"));
    rig.Keeper(ModeReply(idle, keeper::kModeSoftLock));
    QCOMPARE(rig.store.lock.mode, QStringLiteral("soft-lock"));
    QCOMPARE(rig.dispatcher.PendingCount(), 0);
}

}  

void DispatcherTest::OldAnswerBeforeANewPin() {
    {
        Rig rig;
        SoftLocked(rig);
        const QString old = SubmitPin(rig);
        System(rig, em::system_events::kTripleEscape);
        const QString panic = rig.LastKeeperId();
        QCOMPARE(TrySubmitPin(rig), QString());
        rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
        QCOMPARE(rig.store.lock.screen, Screen::Cover);
        rig.Keeper(Match(old, true));
        QCOMPARE(rig.store.lock.screen, Screen::Cover);
        rig.Mode(keeper::kModeSafeLock, QStringLiteral("panic"));
        rig.Keeper(ModeReply(panic, keeper::kModeSafeLock));
        QCOMPARE(rig.store.lock.pinChecks, 0);
        const QString fresh = SubmitPin(rig);
        QVERIFY(!fresh.isEmpty());
        rig.Keeper(Match(fresh, false));
        QCOMPARE(rig.store.lock.screen, Screen::Cover);
        QCOMPARE(rig.dispatcher.PendingCount(), 0);
    }
    {
        Rig rig;
        SoftLocked(rig);
        const QString old = SubmitPin(rig);
        System(rig, em::system_events::kTripleEscape);
        const QString panic = rig.LastKeeperId();
        rig.Keeper(Match(old, false));
        rig.Mode(keeper::kModeSafeLock, QStringLiteral("panic"));
        rig.Keeper(ModeReply(panic, keeper::kModeSafeLock));
        QCOMPARE(rig.store.lock.pinChecks, 0);
        const QString fresh = SubmitPin(rig);
        rig.Keeper(Match(fresh, true));
        QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
        QCOMPARE(rig.dispatcher.PendingCount(), 0);
    }
    {
        Rig rig;
        Started(rig, keeper::kModeHardLock);
        const QString old = SubmitPin(rig);
        System(rig, em::system_events::kTripleEscape);
        const QString panic = rig.LastKeeperId();
        rig.Keeper(Match(old, true));
        QCOMPARE(rig.store.lock.screen, Screen::Cover);
        rig.Keeper(ModeReply(panic, keeper::kModeHardLock));
        const QString fresh = SubmitPin(rig);
        rig.Keeper(Match(fresh, false));
        QCOMPARE(rig.store.lock.screen, Screen::Cover);
        QCOMPARE(rig.dispatcher.PendingCount(), 0);
    }
    {
        Rig rig;
        Started(rig, keeper::kModeHardLock);
        const QString old = SubmitPin(rig);
        System(rig, em::system_events::kCloseWindow);
        const QString idle = rig.LastKeeperId();
        System(rig, em::system_events::kSecondLaunch);
        QCOMPARE(TrySubmitPin(rig), QString());
        rig.Keeper(Match(old, false));
        rig.Keeper(ModeReply(idle, keeper::kModeHardLock));
        const QString fresh = SubmitPin(rig);
        rig.Keeper(Match(fresh, true));
        QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
        QCOMPARE(rig.dispatcher.PendingCount(), 0);
    }
}

void DispatcherTest::OldUnlockBeforeANewPin() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Match(SubmitPin(rig), true));
    const QString unlock = SubmitPassphrase(rig);
    System(rig, em::system_events::kTripleEscape);
    const QString panic = rig.LastKeeperId();
    QCOMPARE(TrySubmitPin(rig), QString());
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Keeper(Ok(unlock, {{QStringLiteral("api_addr"), QStringLiteral("127.0.0.1:1")}}));
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    QCOMPARE(TrySubmitPin(rig), QString());
    rig.Mode(keeper::kModeSafeLock, QStringLiteral("panic"));
    rig.Keeper(ModeReply(panic, keeper::kModeSafeLock));
    QCOMPARE(rig.store.lock.pinChecks, 0);
    const QString fresh = SubmitPin(rig);
    rig.Keeper(Match(fresh, true));
    QCOMPARE(rig.store.lock.screen, Screen::PassphraseWindow);
    QCOMPARE(rig.dispatcher.PendingCount(), 0);

    Rig other;
    Started(other, keeper::kModeHardLock);
    other.Keeper(Match(SubmitPin(other), true));
    const QString wrong = SubmitPassphrase(other);
    System(other, em::system_events::kTripleEscape);
    const QString otherPanic = other.LastKeeperId();
    other.Keeper(Refused(wrong, keeper::kCodeWrongPassphrase));
    QCOMPARE(other.store.lock.refusedCode, QString());
    QCOMPARE(other.store.lock.refusedCount, std::uint64_t{0});
    other.Keeper(ModeReply(otherPanic, keeper::kModeHardLock));
    other.Keeper(Match(SubmitPin(other), true));
    QCOMPARE(other.store.lock.screen, Screen::PassphraseWindow);
    QCOMPARE(other.store.lock.passphraseStrikes, 0);
    QCOMPARE(other.dispatcher.PendingCount(), 0);
}

void DispatcherTest::IdleDrawsTheCoverAtOnce() {
    for (const std::string_view event :
         {em::system_events::kIdleTimer, em::system_events::kScreensaver, em::system_events::kScreenLock,
          em::system_events::kLidClosed, em::system_events::kSessionEnding, em::system_events::kSuspend}) {
        Rig rig;
        Started(rig, keeper::kModeSoftLock);
        const QString check = SubmitPin(rig);
        rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
        rig.Keeper(Match(check, true));
        QCOMPARE(rig.store.lock.screen, Screen::Messenger);
        System(rig, event);
        QCOMPARE(rig.store.lock.screen, Screen::Cover);
        QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("idle"));
        QCOMPARE(rig.store.lock.locksOut, 1);
    }
}

void DispatcherTest::LocksOutUntilTheirReply() {
    Rig rig;
    Started(rig, keeper::kModeSoftLock);
    System(rig, em::system_events::kTripleEscape);
    const QString panic = rig.LastKeeperId();
    System(rig, em::system_events::kCloseWindow);
    const QString idle = rig.LastKeeperId();
    QCOMPARE(rig.store.lock.locksOut, 2);
    System(rig, em::system_events::kSecondLaunch);
    System(rig, em::system_events::kArmKeys);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Keeper(Refused(panic, keeper::kCodeBadRequest));
    QCOMPARE(rig.store.lock.locksOut, 1);
    System(rig, em::system_events::kArmKeys);
    QCOMPARE(rig.store.lock.screen, Screen::Cover);
    rig.Keeper(ModeReply(idle, keeper::kModeSoftLock));
    QCOMPARE(rig.store.lock.locksOut, 0);
    System(rig, em::system_events::kArmKeys);
    QCOMPARE(rig.store.lock.screen, Screen::Armed);

    Rig gone;
    Started(gone, keeper::kModeSoftLock);
    System(gone, em::system_events::kIdleTimer);
    QCOMPARE(gone.store.lock.locksOut, 1);
    System(gone, em::system_events::kKeeperGone);
    QCOMPARE(gone.store.lock.locksOut, 0);
}

void DispatcherTest::LocksGoOutOnlyAsActionLinks() {
    int locking = 0;
    for (const em::Row& row : em::kEventsMap) {
        if (row.kind != Kind::Action) {
            continue;
        }
        const bool locks = std::ranges::any_of(row.links.Items(), [](const em::Link& link) {
            return link.source == Source::Keeper &&
                   (link.name == keeper::kIdle || link.name == keeper::kLock || link.name == keeper::kPanic);
        });
        if (!locks) {
            continue;
        }
        ++locking;
        QVERIFY2(em::HasHandler(row.source, row.kind, row.name), qPrintable(ToQString(row.name)));
        Rig rig;
        Started(rig, keeper::kModeSoftLock);
        const QString check = SubmitPin(rig);
        rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
        rig.Keeper(Match(check, true));
        QCOMPARE(rig.store.lock.screen, Screen::Messenger);
        const qsizetype heard = rig.heard.size();
        rig.dispatcher.OnAction(row.source, row.name);
        QVERIFY2(rig.store.lock.screen == Screen::Cover && rig.heard.size() > heard,
                 qPrintable(ToQString(row.name)));
    }
    QVERIFY(locking >= 4);

    Rig rig;
    Started(rig, keeper::kModeSoftLock);
    for (const std::string_view verb : {keeper::kIdle, keeper::kLock, keeper::kPanic}) {
        QCOMPARE(rig.dispatcher.Request(Source::Keeper, verb), QString());
    }
    QCOMPARE(rig.store.lock.locksOut, 0);
}

void DispatcherTest::ReadSettingsAfterTheMessengerOpens() {
    Rig rig;
    Started(rig, keeper::kModeSoftLock);
    SubmitPin(rig);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(rig.store.lock.screen, Screen::Messenger);
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("read_settings"));

    Rig late;
    Started(late, keeper::kModeSoftLock);
    SubmitPin(late);
    System(late, em::system_events::kTripleEscape);
    const qsizetype sent = late.outbox.keeper.size();
    late.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QCOMPARE(late.store.lock.screen, Screen::Cover);
    QCOMPARE(late.outbox.keeper.size(), sent);
}

void DispatcherTest::ActionsSendTheirRequests() {
    Rig rig;
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kFileQuit);
    QCOMPARE(rig.outbox.keeper.size(), 1);
    QCOMPARE(rig.outbox.keeper[0].value(QStringLiteral("verb")).toString(), QStringLiteral("lock"));
    QCOMPARE(rig.outbox.keeper[0].value(QStringLiteral("args")).toObject(),
             QJsonObject({{QStringLiteral("mode"), QStringLiteral("hard-lock")}}));
    rig.dispatcher.OnAction(Source::System, em::system_events::kTripleEscape);
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("panic"));
    rig.dispatcher.OnAction(Source::System, em::system_events::kCloseWindow);
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("idle"));
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("id")).toString(), QStringLiteral("k-3"));
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kSubmitUnlockPin);
    QCOMPARE(rig.outbox.keeper.size(), 3);
    QVERIFY(!em::HasBuilder(Source::Keeper, keeper::kCheckPin));
    QVERIFY(!em::HasBuilder(Source::Keeper, keeper::kUnlock));
    QVERIFY(em::HasBuilder(Source::Keeper, keeper::kWriteSettings));
}

void DispatcherTest::ThemeAndZoom() {
    Rig rig;
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kChooseTheme,
                            {{QStringLiteral("theme"), QStringLiteral("dark")}});
    QCOMPARE(rig.store.settings.theme, QStringLiteral("dark"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].views.Has(View::Cover));
    QVERIFY(rig.heard[0].views.Has(View::Timeline));
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeZoom, {{QStringLiteral("zoom"), kOtherScale}});
    QCOMPARE(rig.store.settings.zoom, kOtherScale);
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeZoom, {{QStringLiteral("zoom"), 0}});
    QCOMPARE(rig.store.settings.zoom, kOtherScale);
    QCOMPARE(rig.heard.size(), 2);
    for (const double bad : {0.49, 3.01, std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity()}) {
        rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeZoom, {{QStringLiteral("zoom"), bad}});
        QCOMPARE(rig.store.settings.zoom, kOtherScale);
    }
    QCOMPARE(rig.heard.size(), 2);
    for (const double edge : {0.5, 3.0}) {
        rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeZoom, {{QStringLiteral("zoom"), edge}});
        QCOMPARE(rig.store.settings.zoom, edge);
    }
    QVERIFY(rig.outbox.keeper.isEmpty() && rig.outbox.haoma.isEmpty());
}

void DispatcherTest::NoteWidth() {
    Rig rig;
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeNoteWidth, {{QStringLiteral("width"), kWidth}});
    QCOMPARE(rig.store.settings.noteMaxWidth, kWidth);
    QCOMPARE(rig.heard.size(), 1);
    for (const int bad : {1, 79, kBadWidth, -1}) {
        rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeNoteWidth, {{QStringLiteral("width"), bad}});
        QCOMPARE(rig.store.settings.noteMaxWidth, kWidth);
    }
    QCOMPARE(rig.heard.size(), 1);
    for (const int width : haoma::desktop::SettingsPart::kNoteWidths) {
        rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeNoteWidth, {{QStringLiteral("width"), width}});
        QCOMPARE(rig.store.settings.noteMaxWidth, width);
    }
    QVERIFY(rig.outbox.keeper.isEmpty() && rig.outbox.haoma.isEmpty());
}

void DispatcherTest::NoteFont() {
    Rig rig;
    const auto change = [&rig](const QString& font) {
        rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeNoteFont, {{QStringLiteral("font"), font}});
    };
    change(QStringLiteral("  DejaVu Sans  "));
    QCOMPARE(rig.store.settings.noteFont, QStringLiteral("DejaVu Sans"));
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Settings));
    change(QStringLiteral("DejaVu Sans"));
    QCOMPARE(rig.heard.size(), 1);
    const qsizetype cap = haoma::desktop::SettingsPart::kMaxNoteFontLength;
    change(QString(cap + 1, QLatin1Char('a')));
    QCOMPARE(rig.store.settings.noteFont, QStringLiteral("DejaVu Sans"));
    QCOMPARE(rig.heard.size(), 1);
    change(QString(cap, QLatin1Char('a')));
    QCOMPARE(rig.store.settings.noteFont, QString(cap, QLatin1Char('a')));
    for (const QString& bad : {QStringLiteral("A\"B"), QStringLiteral("A\\B")}) {
        change(bad);
        QCOMPARE(rig.store.settings.noteFont, QString(cap, QLatin1Char('a')));
    }
    change(QString());
    QCOMPARE(rig.store.settings.noteFont, QString());
    change(QStringLiteral("Mono"));
    rig.dispatcher.OnAction(Source::Person, em::person_actions::kChangeNoteFont, {{QStringLiteral("font"), 1}});
    QCOMPARE(rig.store.settings.noteFont, QString());
    QVERIFY(rig.outbox.keeper.isEmpty() && rig.outbox.haoma.isEmpty());
}

void DispatcherTest::LocalSettingsRead() {
    Rig rig;
    const auto read = [&rig](const QJsonObject& args) {
        rig.dispatcher.OnAction(Source::System, em::system_events::kLocalSettingsRead, args);
    };
    read({});
    QCOMPARE(rig.store.settings.theme, QString());
    QCOMPARE(rig.store.settings.zoom, 1.0);
    QCOMPARE(rig.heard.size(), 0);
    read({{QStringLiteral("theme"), QStringLiteral("light_grey")}, {QStringLiteral("zoom"), kOtherScale}});
    QCOMPARE(rig.store.settings.theme, QStringLiteral("light_grey"));
    QCOMPARE(rig.store.settings.zoom, kOtherScale);
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Settings));
    QVERIFY(rig.heard[0].views.Has(View::Cover));
    constexpr double kTooLarge = 9.0;
    read({{QStringLiteral("theme"), QStringLiteral("gruvbox")}, {QStringLiteral("zoom"), kTooLarge}});
    QCOMPARE(rig.store.settings.theme, QStringLiteral("gruvbox"));
    QCOMPARE(rig.store.settings.zoom, kOtherScale);
    read({{QStringLiteral("zoom"), 1.0}});
    QCOMPARE(rig.store.settings.theme, QStringLiteral("gruvbox"));
    QCOMPARE(rig.store.settings.zoom, 1.0);
    read({{QStringLiteral("font"), QStringLiteral(" Mono ")}});
    QCOMPARE(rig.store.settings.noteFont, QStringLiteral("Mono"));
    read({{QStringLiteral("font"),
           QString(haoma::desktop::SettingsPart::kMaxNoteFontLength + 1, QLatin1Char('a'))}});
    QCOMPARE(rig.store.settings.noteFont, QStringLiteral("Mono"));
    read({{QStringLiteral("zoom"), 1.0}});
    QCOMPARE(rig.store.settings.noteFont, QStringLiteral("Mono"));
    read({{QStringLiteral("width"), kWidth}});
    QCOMPARE(rig.store.settings.noteMaxWidth, kWidth);
    read({{QStringLiteral("width"), kBadWidth}});
    QCOMPARE(rig.store.settings.noteMaxWidth, kWidth);
    QVERIFY(rig.outbox.keeper.isEmpty() && rig.outbox.haoma.isEmpty());
}

void DispatcherTest::UnknownActionIsDropped() {
    Rig rig;
    rig.dispatcher.OnAction(Source::Person, "no_such_action");
    rig.dispatcher.OnAction(Source::Haoma, wire::kPing);
    rig.dispatcher.OnAction(Source::System, em::person_actions::kSend);
    QVERIFY(rig.heard.isEmpty());
    QVERIFY(rig.outbox.keeper.isEmpty());
}

void DispatcherTest::CoverNotesRowsHaveHandlers() {
    QStringList missing;
    for (const em::Row& row : em::kEventsMap) {
        if (row.state.Has(Part::CoverNotes) && !em::HasHandler(row.source, row.kind, row.name)) {
            missing.append(ToQString(row.name));
        }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
}

void DispatcherTest::DiskRequestsOnlyWhileTheNotesRun() {
    Rig rig;
    const QJsonObject draft{{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("text"), QStringLiteral("t")}};
    rig.dispatcher.OnAction(Source::System, em::system_events::kNotesScanTimer);
    rig.dispatcher.Request(Source::Disk, em::disk::kWriteDraft, draft);
    QVERIFY(rig.outbox.disk.isEmpty());
    rig.dispatcher.OnAction(Source::System, em::system_events::kNotesStart);
    QCOMPARE(rig.outbox.disk.size(), 1);
    QCOMPARE(rig.outbox.disk[0].value(QStringLiteral("verb")).toString(), QStringLiteral("scan"));
    QCOMPARE(rig.outbox.disk[0].value(QStringLiteral("id")).toString(), QStringLiteral("d1"));
    QVERIFY(rig.heard.last().parts.Has(Part::CoverNotes));
    rig.dispatcher.Request(Source::Disk, em::disk::kTrash, {{QStringLiteral("key"), QStringLiteral("notes")}});
    rig.dispatcher.Request(Source::Disk, em::disk::kScan);
    QCOMPARE(rig.outbox.disk.size(), 1);
    rig.dispatcher.Request(Source::Disk, em::disk::kWriteDraft, draft);
    QCOMPARE(rig.outbox.disk.size(), 2);
    QCOMPARE(rig.outbox.disk[1].value(QStringLiteral("args")).toObject(), draft);
}

void DispatcherTest::ScannedFlipsOnAnOkScanOnly() {
    Rig rig;
    QVERIFY(!rig.store.coverNotes.scanned);
    rig.dispatcher.OnAction(Source::System, em::system_events::kNotesStart);
    QVERIFY(!rig.store.coverNotes.scanned);
    const QString scanId = rig.outbox.disk.last().value(QStringLiteral("id")).toString();
    rig.dispatcher.OnDiskReply(Refused(scanId, em::disk::kCodeIo));
    QVERIFY(!rig.store.coverNotes.scanned);
    rig.dispatcher.OnAction(Source::System, em::system_events::kNotesScanTimer);
    const QString scanId2 = rig.outbox.disk.last().value(QStringLiteral("id")).toString();
    rig.dispatcher.OnDiskReply(Ok(scanId2, {{QStringLiteral("changed"), false}}));
    QVERIFY(rig.store.coverNotes.scanned);
    rig.dispatcher.OnAction(Source::System, em::system_events::kNotesTrashAge);
    rig.store.coverNotes.running = false;
    rig.dispatcher.OnAction(Source::System, em::system_events::kNotesStart);
    QVERIFY(!rig.store.coverNotes.scanned);
}

void DispatcherTest::CloseGoesToTheNextKeyElseTheOneBefore() {
    NotesRig notes;
    const QString a = QStringLiteral("k/a");
    const QString b = QStringLiteral("k/b");
    const QString c = QStringLiteral("k/c");
    notes.Start({Note({a, QStringLiteral("notes"), QStringLiteral("i1")}), Note({b, QStringLiteral("notes"), QStringLiteral("i2")}),
                 Note({c, QStringLiteral("notes"), QStringLiteral("i3")})});
    notes.Open(a);
    notes.Open(b);
    notes.Open(c);
    const qsizetype sent = notes.rig.outbox.disk.size();
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), b}});
    QCOMPARE(notes.Notes().active, b);
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), b}});
    QCOMPARE(notes.Notes().active, c);
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), c}});
    QCOMPARE(notes.Notes().active, a);
    notes.Open(b);
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), a}});
    QCOMPARE(notes.Notes().active, b);
    QCOMPARE(notes.OpenKeys(), QStringList{b});
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), b}});
    QVERIFY(notes.Notes().active.isEmpty());
    QVERIFY(notes.Notes().openNotes.isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), sent + 1);
}

void DispatcherTest::OpenNotesFollowMoves() {
    NotesRig notes;
    const QString f = QStringLiteral("f1");
    const QString g = QStringLiteral("g1");
    const QString inF = QStringLiteral("f1/n1");
    const QString lookalike = QStringLiteral("f1/n2");
    notes.Start({Folder({f, QStringLiteral("notes")}), Folder({g, QStringLiteral("notes")}),
                 Note({inF, f, QStringLiteral("i1")}), Note({lookalike, g, QStringLiteral("i2")})});
    notes.Open(lookalike);
    notes.Open(inF);
    notes.Act(em::person_actions::kMove, {{QStringLiteral("key"), f}, {QStringLiteral("to"), g}});
    QCOMPARE(notes.LastDiskVerb(), QStringLiteral("move"));
    const QString tf = QStringLiteral("t9");
    const QString tInF = QStringLiteral("t9/m1");
    notes.Reply(notes.LastDiskId(),
                {{QStringLiteral("key"), tf},
                 {QStringLiteral("moved"), QJsonArray{Move({f, tf}), Move({inF, tInF})}},
                 {QStringLiteral("items"), WithRoots({Folder({g, QStringLiteral("notes")}), Note({lookalike, g, QStringLiteral("i2")}),
                                                      Folder({tf, g}), Note({tInF, tf, QStringLiteral("i1")})})}});
    QCOMPARE(notes.OpenKeys(), (QStringList{lookalike, tInF}));
    QCOMPARE(notes.Notes().active, tInF);
    QCOMPARE(notes.Notes().moved.size(), qsizetype{2});
    notes.System(em::system_events::kNotesScanTimer);
    const QString byHand = QStringLiteral("x/y");
    notes.Reply(notes.LastDiskId(),
                {{QStringLiteral("changed"), true},
                 {QStringLiteral("items"), WithRoots({Folder({g, QStringLiteral("notes")}), Note({lookalike, g, QStringLiteral("i2")}),
                                                      Folder({tf, g}), Note({byHand, g, QStringLiteral("i1")})})}});
    QCOMPARE(notes.OpenKeys(), (QStringList{lookalike, byHand}));
    QCOMPARE(notes.Notes().active, byHand);
    QCOMPARE(notes.Notes().moved, (QList<em::NoteMove>{{tInF, byHand}}));
    notes.Act(em::person_actions::kDuplicate, {{QStringLiteral("key"), lookalike}});
    const QJsonObject duplicate = notes.rig.outbox.disk.at(notes.rig.outbox.disk.size() - 2);
    QCOMPARE(duplicate.value(QStringLiteral("verb")).toString(), QStringLiteral("duplicate"));
    notes.Refuse(duplicate.value(QStringLiteral("id")).toString(), em::disk::kCodeIo,
                 {{QStringLiteral("items"), WithRoots({Folder({g, QStringLiteral("notes")}), Folder({tf, g}),
                                                       Note({byHand, g, QStringLiteral("i1")})})}});
    QCOMPARE(notes.OpenKeys(), QStringList{byHand});
    notes.Act(em::person_actions::kTrash, {{QStringLiteral("key"), byHand}});
    const QString trashed = QStringLiteral("notes/looks-open");
    notes.Reply(notes.LastDiskId(),
                {{QStringLiteral("key"), trashed},
                 {QStringLiteral("moved"), QJsonArray{Move({byHand, trashed})}},
                 {QStringLiteral("items"), WithRoots({Folder({g, QStringLiteral("notes")}), Folder({tf, g}),
                                                      Note({trashed, QStringLiteral("trash"), QStringLiteral("i1")})})}});
    QVERIFY(notes.OpenKeys().isEmpty());
    QVERIFY(notes.Notes().active.isEmpty());
}

void DispatcherTest::LoadingNoteFollowsAMoveBeforeItsReply() {
    NotesRig notes;
    const QString a = QStringLiteral("a1");
    const QString f = QStringLiteral("f1");
    const QString moved = QStringLiteral("z1");
    notes.Start({Folder({f, QStringLiteral("notes")}), Note({a, QStringLiteral("notes"), QStringLiteral("i1")})});
    notes.Act(em::person_actions::kMove, {{QStringLiteral("key"), a}, {QStringLiteral("to"), f}});
    const QString moveId = notes.LastDiskId();
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
    const QString openId = notes.LastDiskId();
    notes.Reply(moveId, {{QStringLiteral("key"), moved},
                         {QStringLiteral("moved"), QJsonArray{Move({a, moved})}},
                         {QStringLiteral("items"), WithRoots({Folder({f, QStringLiteral("notes")}), Note({moved, f, QStringLiteral("i1")})})}});
    QCOMPARE(notes.OpenKeys(), QStringList{moved});
    QVERIFY(notes.Notes().openNotes.value(moved).loading);
    QVERIFY(!notes.rig.dispatcher.IsStale(openId));
    const std::uint64_t refusals = notes.Notes().refusedCount;
    notes.Refuse(openId, em::disk::kCodeNotFound);
    QCOMPARE(notes.LastDiskVerb(), QStringLiteral("open_note"));
    QCOMPARE(notes.rig.outbox.disk.last().value(QStringLiteral("args")).toObject().value(QStringLiteral("key")).toString(),
             moved);
    const QString againId = notes.LastDiskId();
    QVERIFY(againId != openId);
    QVERIFY(notes.Notes().openNotes.value(moved).loading);
    QVERIFY(notes.Notes().diskError.isEmpty());
    QCOMPARE(notes.Notes().refusedCount, refusals);
    notes.Reply(againId, {{QStringLiteral("key"), moved}, {QStringLiteral("text"), QStringLiteral("t")}});
    QVERIFY(!notes.Notes().openNotes.value(moved).loading);
    QCOMPARE(notes.texts, QStringList{moved});

    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), moved}});
    notes.Act(em::person_actions::kMove, {{QStringLiteral("key"), moved}, {QStringLiteral("to"), QStringLiteral("notes")}});
    const QString backId = notes.LastDiskId();
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), moved}});
    const QString oldKeyOpen = notes.LastDiskId();
    notes.Reply(backId, {{QStringLiteral("key"), a},
                         {QStringLiteral("moved"), QJsonArray{Move({moved, a})}},
                         {QStringLiteral("items"), WithRoots({Folder({f, QStringLiteral("notes")}), Note({a, QStringLiteral("notes"), QStringLiteral("i1")})})}});
    notes.Refuse(oldKeyOpen, em::disk::kCodeNotFound);
    QCOMPARE(notes.OpenKeys(), QStringList{a});
    notes.Refuse(notes.LastDiskId(), em::disk::kCodeNotFound);
    QVERIFY(notes.Notes().openNotes.isEmpty());
    QVERIFY(notes.Notes().active.isEmpty());
    QCOMPARE(notes.Notes().diskError, ToQString(em::disk::kCodeNotFound));

    notes.Act(em::person_actions::kMove, {{QStringLiteral("key"), a}, {QStringLiteral("to"), f}});
    const QString thirdMove = notes.LastDiskId();
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
    const QString thirdOpen = notes.LastDiskId();
    notes.Reply(thirdMove, {{QStringLiteral("key"), moved},
                            {QStringLiteral("moved"), QJsonArray{Move({a, moved})}},
                            {QStringLiteral("items"), WithRoots({Folder({f, QStringLiteral("notes")}), Note({moved, f, QStringLiteral("i1")})})}});
    notes.Refuse(thirdOpen, em::disk::kCodeNotFound);
    const QString resent = notes.LastDiskId();
    QVERIFY(resent != thirdOpen);
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), moved}});
    QVERIFY(notes.rig.dispatcher.IsStale(resent));
    notes.Reply(resent, {{QStringLiteral("key"), moved}, {QStringLiteral("text"), QStringLiteral("t")}});
    QVERIFY(notes.Notes().openNotes.isEmpty());
    QCOMPARE(notes.texts, QStringList{moved});
}

void DispatcherTest::RefusedOpenOfAMovedNote() {
    const QString a = QStringLiteral("a1");
    const QString f = QStringLiteral("f1");
    const QString moved = QStringLiteral("z1");
    const QString inTrash = QStringLiteral("t1");
    const auto start = [&](NotesRig& notes, bool intoTrash) {
        const QString to = intoTrash ? inTrash : moved;
        const QString parent = intoTrash ? QStringLiteral("trash") : f;
        notes.Start({Folder({f, QStringLiteral("notes")}), Note({a, QStringLiteral("notes"), QStringLiteral("i1")})});
        notes.Act(em::person_actions::kMove, {{QStringLiteral("key"), a}, {QStringLiteral("to"), f}});
        const QString moveId = notes.LastDiskId();
        notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
        const QString openId = notes.LastDiskId();
        notes.Reply(moveId, {{QStringLiteral("key"), to},
                             {QStringLiteral("moved"), QJsonArray{Move({a, to})}},
                             {QStringLiteral("items"), WithRoots({Folder({f, QStringLiteral("notes")}), Note({to, parent, QStringLiteral("i1")})})}});
        return openId;
    };

    NotesRig io;
    const QString ioOpen = start(io, false);
    const qsizetype ioSent = io.rig.outbox.disk.size();
    const std::uint64_t ioRefusals = io.Notes().refusedCount;
    io.Refuse(ioOpen, em::disk::kCodeIo);
    QCOMPARE(io.rig.outbox.disk.size(), ioSent);
    QVERIFY(io.Notes().openNotes.isEmpty());
    QCOMPARE(io.Notes().diskError, ToQString(em::disk::kCodeIo));
    QCOMPARE(io.Notes().refusedCount, ioRefusals + 1);

    NotesRig trash;
    const QString trashOpen = start(trash, true);
    QVERIFY(!trash.Notes().openNotes.isEmpty());
    QCOMPARE(trash.Notes().active, inTrash);
    QVERIFY(!trash.rig.dispatcher.IsStale(trashOpen));
    const qsizetype trashSent = trash.rig.outbox.disk.size();
    const std::uint64_t trashRefusals = trash.Notes().refusedCount;
    trash.Refuse(trashOpen, em::disk::kCodeNotFound);
    QCOMPARE(trash.rig.outbox.disk.size(), trashSent);
    QVERIFY(trash.Notes().openNotes.isEmpty());
    QVERIFY(trash.Notes().active.isEmpty());
    QVERIFY(trash.Notes().diskError.isEmpty());
    QCOMPARE(trash.Notes().refusedCount, trashRefusals);
}

void DispatcherTest::RestoreReplyGoesToTheScreenByKey() {
    NotesRig notes;
    const QString key = QStringLiteral("trash/a1");
    notes.Start({Note({key, QStringLiteral("trash"), QStringLiteral("i1")})});
    notes.Act(em::person_actions::kRestore, {{QStringLiteral("key"), key}});
    const QString id = notes.LastDiskId();
    QCOMPARE(notes.restoredReplies.size(), qsizetype{0});
    notes.Reply(id, {{QStringLiteral("key"), QStringLiteral("notes/a1")},
                     {QStringLiteral("items"),
                      WithRoots({Note({QStringLiteral("notes/a1"), QStringLiteral("notes"), QStringLiteral("i1")})})}});
    QCOMPARE(notes.restoredReplies.size(), qsizetype{1});
    QCOMPARE(notes.restoredReplies[0].value(QStringLiteral("key")).toString(), key);
    QVERIFY(notes.restoredReplies[0].value(QStringLiteral("ok")).toBool());
    QVERIFY(!notes.restoredReplies[0].contains(QStringLiteral("code")));
}

void DispatcherTest::RestoreRefusedReplyGoesToTheScreenByKey() {
    NotesRig notes;
    const QString key = QStringLiteral("trash/a1");
    notes.Start({Note({key, QStringLiteral("trash"), QStringLiteral("i1")})});
    notes.Act(em::person_actions::kRestore, {{QStringLiteral("key"), key}});
    const QString id = notes.LastDiskId();
    notes.Refuse(id, em::disk::kCodeNotFound);
    QCOMPARE(notes.restoredReplies.size(), qsizetype{1});
    QCOMPARE(notes.restoredReplies[0].value(QStringLiteral("key")).toString(), key);
    QVERIFY(!notes.restoredReplies[0].value(QStringLiteral("ok")).toBool());
    QCOMPARE(notes.restoredReplies[0].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeNotFound));
}

void DispatcherTest::OnlyAClosedNoteMakesItsOpenStale() {
    NotesRig notes;
    const QString a = QStringLiteral("a1");
    const QString b = QStringLiteral("b1");
    notes.Start({Note({a, QStringLiteral("notes"), QStringLiteral("i1")}), Note({b, QStringLiteral("notes"), QStringLiteral("i2")})});
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
    const QString first = notes.LastDiskId();
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), b}});
    const QString second = notes.LastDiskId();
    QVERIFY(!notes.rig.dispatcher.IsStale(first));
    QVERIFY(!notes.rig.dispatcher.IsStale(second));
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), b}});
    QVERIFY(notes.rig.dispatcher.IsStale(second));
    QVERIFY(!notes.rig.dispatcher.IsStale(first));
    notes.Reply(first, {{QStringLiteral("key"), a}});
    notes.Reply(second, {{QStringLiteral("key"), b}});
    QCOMPARE(notes.OpenKeys(), QStringList{a});
    QVERIFY(!notes.Notes().openNotes.value(a).loading);
    QCOMPARE(notes.Notes().active, a);
}

void DispatcherTest::TextGoesToTheSinkNeverIntoTheStore() {
    NotesRig notes;
    const QString a = QStringLiteral("a1");
    const QString text = QStringLiteral("only for the screen");
    notes.Start({Note({a, QStringLiteral("notes"), QStringLiteral("i1")})});
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("key"), a}, {QStringLiteral("text"), text}});
    QCOMPARE(notes.texts, QStringList{a});
    QCOMPARE(notes.lastText, text);
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), a}});
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
    const QString stale = notes.LastDiskId();
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), a}});
    notes.Reply(stale, {{QStringLiteral("key"), a}, {QStringLiteral("text"), text}});
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), a}});
    notes.Refuse(notes.LastDiskId(), em::disk::kCodeNotFound);
    QCOMPARE(notes.texts, QStringList{a});
}

void DispatcherTest::NewNoteKeyComesFromTheRuleWithTheStoresIds() {
    NotesRig notes;
    const QString f = QStringLiteral("f1");
    notes.Start({Folder({f, QStringLiteral("notes"), QStringLiteral("i0")}),
                 Note({QStringLiteral("t1"), QStringLiteral("trash"), QStringLiteral("i1")})});
    const qsizetype before = notes.rig.outbox.disk.size();
    notes.Act(em::person_actions::kNewNote, {{QStringLiteral("folder"), f}});
    QCOMPARE(notes.idsSeen, (QSet<QString>{QStringLiteral("i0"), QStringLiteral("i1")}));
    const QString key = f + QStringLiteral("/new-1");
    QCOMPARE(notes.rig.outbox.disk.size(), before + 2);
    const QJsonObject create = notes.rig.outbox.disk.at(before);
    const QJsonObject open = notes.rig.outbox.disk.at(before + 1);
    QCOMPARE(create.value(QStringLiteral("verb")).toString(), QStringLiteral("create_note"));
    QCOMPARE(create.value(QStringLiteral("args")).toObject().value(QStringLiteral("key")).toString(), key);
    QCOMPARE(open.value(QStringLiteral("verb")).toString(), QStringLiteral("open_note"));
    QCOMPARE(open.value(QStringLiteral("args")).toObject().value(QStringLiteral("key")).toString(), key);
    QCOMPARE(notes.OpenKeys(), QStringList{key});
    QCOMPARE(notes.Notes().active, key);
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), key}});
    QCOMPARE(notes.rig.outbox.disk.size(), before + 2);
    notes.Act(em::person_actions::kNewNote);
    QCOMPARE(notes.OpenKeys().last(), QStringLiteral("notes/new-2"));
    QCOMPARE(notes.idsSeen, (QSet<QString>{QStringLiteral("i0"), QStringLiteral("i1"), QStringLiteral("new-id-1")}));
    notes.Act(em::person_actions::kNewNote, {{QStringLiteral("folder"), QStringLiteral("trash")}});
    notes.Act(em::person_actions::kNewNote, {{QStringLiteral("folder"), QStringLiteral("t1")}});
    QCOMPARE(notes.keys, 2);
    QCOMPARE(notes.rig.outbox.disk.size(), before + 4);
    const QString createId = notes.rig.outbox.disk.at(before).value(QStringLiteral("id")).toString();
    const QString openId = notes.rig.outbox.disk.at(before + 1).value(QStringLiteral("id")).toString();
    const std::uint64_t refusals = notes.Notes().refusedCount;
    notes.Refuse(createId, em::disk::kCodeTaken);
    QVERIFY(!notes.Notes().openNotes.contains(key));
    QVERIFY(notes.rig.dispatcher.IsStale(openId));
    notes.Reply(openId, {{QStringLiteral("key"), key}, {QStringLiteral("text"), QStringLiteral("someone else's")}});
    QVERIFY(!notes.Notes().openNotes.contains(key));
    QCOMPARE(notes.Notes().diskError, ToQString(em::disk::kCodeTaken));
    QCOMPARE(notes.Notes().refusedCount, refusals + 1);
    QVERIFY(notes.texts.isEmpty());
    const QString secondCreate = notes.rig.outbox.disk.at(before + 2).value(QStringLiteral("id")).toString();
    const QString secondOpen = notes.rig.outbox.disk.at(before + 3).value(QStringLiteral("id")).toString();
    notes.Refuse(secondCreate, em::disk::kCodeIo);
    notes.Refuse(secondOpen, em::disk::kCodeNotFound);
    QCOMPARE(notes.Notes().diskError, ToQString(em::disk::kCodeIo));
    QCOMPARE(notes.Notes().refusedCount, refusals + 2);
    QVERIFY(notes.Notes().openNotes.isEmpty());
}

void DispatcherTest::TreeRevRisesOncePerChangeOfTheItems() {
    NotesRig notes;
    const QString a = QStringLiteral("a1");
    const QString other = QStringLiteral("c1");
    notes.Start({Note({a, QStringLiteral("notes"), QStringLiteral("i1")})});
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{1});
    notes.Open(a);
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{1});
    notes.rig.dispatcher.Request(Source::Disk, em::disk::kSaveNote, {{QStringLiteral("key"), a}});
    notes.Refuse(notes.LastDiskId(), em::disk::kCodeIo,
                 {{QStringLiteral("items"), WithRoots({Note({a, QStringLiteral("notes"), QStringLiteral("i1")}),
                                                       Note({other, QStringLiteral("notes"), QStringLiteral("i2")})})}});
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{2});
    notes.rig.dispatcher.Request(Source::Disk, em::disk::kSaveNote, {{QStringLiteral("key"), a}});
    notes.Refuse(notes.LastDiskId(), em::disk::kCodeChanged);
    notes.System(em::system_events::kNotesTrashAge,
                 {{QStringLiteral("now"), QStringLiteral("20261014-120000")}, {QStringLiteral("ttl_days"), 1}});
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{2});
    notes.Open(other);
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{2});
    notes.Act(em::person_actions::kCloseNote, {{QStringLiteral("key"), other}});
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{2});
    notes.rig.store.lock.screen = em::screens::Screen::Messenger;
    notes.System(em::system_events::kNotesTrashAge,
                 {{QStringLiteral("now"), QStringLiteral("20261014-130000")}, {QStringLiteral("ttl_days"), 1}});
    QVERIFY(!notes.Notes().running);
    QVERIFY(notes.Notes().items.isEmpty());
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{3});
    notes.rig.store.lock.screen = em::screens::Screen::Cover;
    notes.System(em::system_events::kNotesStart);
    QCOMPARE(notes.Notes().treeRev, std::uint64_t{3});
}

void DispatcherTest::TrashAgeLimits() {
    constexpr int kTtl = 30;
    NotesRig notes;
    const auto age = [&notes](const QString& now, const QJsonValue& ttl) {
        notes.System(em::system_events::kNotesTrashAge, {{QStringLiteral("now"), now}, {QStringLiteral("ttl_days"), ttl}});
        return notes.Notes().trashOld;
    };
    QVERIFY(!age(QStringLiteral("20261014-120000"), kTtl));
    QCOMPARE(notes.Notes().trashTtlDays, 0);
    const QString trashedFolder = QStringLiteral("h1");
    const QString inner = QStringLiteral("h2");
    notes.Start({Folder({trashedFolder, QStringLiteral("trash"), {}, {{QStringLiteral("trashed"), QStringLiteral("20261010-000000")}}}),
                 Folder({inner, trashedFolder}),
                 Note({QStringLiteral("n1"), inner, QStringLiteral("i1"), {{QStringLiteral("modified"), QStringLiteral("20200101-000000")}}}),
                 Folder({QStringLiteral("e1"), QStringLiteral("trash")}),
                 Note({QStringLiteral("x1"), QStringLiteral("trash"), QStringLiteral("i2"), {{QStringLiteral("trashed"), QStringLiteral("20260914-120000")}}}),
                 Note({QStringLiteral("old"), QStringLiteral("notes"), QStringLiteral("i3"), {{QStringLiteral("modified"), QStringLiteral("19000101-000000")}}})});
    QVERIFY(!age(QStringLiteral("20261014-120000"), kTtl));
    QVERIFY(age(QStringLiteral("20261014-120001"), kTtl));
    for (const QJsonValue& off : {QJsonValue(0), QJsonValue(-1), QJsonValue(QStringLiteral("30")), QJsonValue()}) {
        QVERIFY(!age(QStringLiteral("20261014-120001"), off));
    }
    notes.System(em::system_events::kNotesScanTimer);
    notes.Reply(notes.LastDiskId(),
                {{QStringLiteral("changed"), true},
                 {QStringLiteral("items"), WithRoots({Note({QStringLiteral("y1"), QStringLiteral("trash"), QStringLiteral("i4"),
                                                            {{QStringLiteral("trashed"), QStringLiteral("19000101-000000")}}})})}});
    constexpr int kLonger = 99999;
    QVERIFY(age(QStringLiteral("20261014-120001"), kLonger));
    QCOMPARE(notes.Notes().trashTtlDays, em::disk::kTrashTtlDaysMax);
    notes.System(em::system_events::kNotesScanTimer);
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("changed"), true}, {QStringLiteral("items"), WithRoots({})}});
    QVERIFY(!notes.Notes().trashOld);
}

void DispatcherTest::OpenCarriesTheDraftExceptOnAReload() {
    NotesRig notes;
    const QString key = QStringLiteral("notes/a.md");
    notes.Start({Note({key, QStringLiteral("notes"), QStringLiteral("i1")})});
    const QJsonObject draftFields{{QStringLiteral("text"), QStringLiteral("# Unsaved\n")},
                                  {QStringLiteral("revision"), 2},
                                  {QStringLiteral("hash"), QStringLiteral("h1")},
                                  {QStringLiteral("time"), QStringLiteral("20261012-221430")}};
    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), key}});
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("key"), key},
                                     {QStringLiteral("text"), QStringLiteral("t")},
                                     {QStringLiteral("draft"), draftFields}});
    QCOMPARE(notes.lastNote.value(QStringLiteral("draft")).toObject(), draftFields);

    notes.Act(em::person_actions::kReloadNote, {{QStringLiteral("key"), key}});
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("key"), key},
                                     {QStringLiteral("text"), QStringLiteral("t2")},
                                     {QStringLiteral("draft"), draftFields}});
    QVERIFY(!notes.lastNote.contains(QStringLiteral("draft")));
}

void DispatcherTest::WriteDraftReplyGoesToTheSink() {
    NotesRig notes;
    notes.Start({});
    const QString id = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kWriteDraft, {{QStringLiteral("key"), QStringLiteral("notes/a.md")}});
    notes.Reply(id);
    QCOMPARE(notes.draftReplies.size(), qsizetype{1});
    QCOMPARE(notes.draftReplies[0].value(QStringLiteral("id")).toString(), id);
    QVERIFY(notes.draftReplies[0].value(QStringLiteral("ok")).toBool());
    QVERIFY(!notes.draftReplies[0].contains(QStringLiteral("code")));

    const QString id2 = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kWriteDraft, {{QStringLiteral("key"), QStringLiteral("notes/a.md")}});
    notes.Refuse(id2, em::disk::kCodeIo);
    QCOMPARE(notes.draftReplies.size(), qsizetype{2});
    QCOMPARE(notes.draftReplies[1].value(QStringLiteral("id")).toString(), id2);
    QVERIFY(!notes.draftReplies[1].value(QStringLiteral("ok")).toBool());
    QCOMPARE(notes.draftReplies[1].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeIo));
}

void DispatcherTest::OpenedCarriesTheReloadsOwnCheck() {
    NotesRig notes;
    const QString key = QStringLiteral("notes/a.md");
    notes.Start({Note({key, QStringLiteral("notes"), QStringLiteral("i1")})});
    notes.Open(key);
    QVERIFY(!notes.lastNote.value(QStringLiteral("check")).toBool());

    notes.Act(em::person_actions::kReloadNote, {{QStringLiteral("key"), key}, {QStringLiteral("check"), true}});
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("key"), key}, {QStringLiteral("text"), QStringLiteral("t2")}});
    QVERIFY(notes.lastNote.value(QStringLiteral("check")).toBool());

    notes.Act(em::person_actions::kReloadNote, {{QStringLiteral("key"), key}});
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("key"), key}, {QStringLiteral("text"), QStringLiteral("t3")}});
    QVERIFY(!notes.lastNote.value(QStringLiteral("check")).toBool());
}

void DispatcherTest::ReloadRefusedCarriesItsOwnCheck() {
    NotesRig notes;
    const QString key = QStringLiteral("notes/a.md");
    notes.Start({Note({key, QStringLiteral("notes"), QStringLiteral("i1")})});
    notes.Open(key);

    notes.Act(em::person_actions::kReloadNote, {{QStringLiteral("key"), key}, {QStringLiteral("check"), true}});
    notes.Refuse(notes.LastDiskId(), em::disk::kCodeIo);
    QCOMPARE(notes.lastReloadRefused.value(QStringLiteral("key")).toString(), key);
    QVERIFY(notes.lastReloadRefused.value(QStringLiteral("check")).toBool());

    notes.Act(em::person_actions::kReloadNote, {{QStringLiteral("key"), key}});
    notes.Refuse(notes.LastDiskId(), em::disk::kCodeIo);
    QVERIFY(!notes.lastReloadRefused.value(QStringLiteral("check")).toBool());
}

void DispatcherTest::ReadNoteReplyGoesToTheSinkElseIsDropped() {
    NotesRig notes;
    const QString key = QStringLiteral("notes/a.md");
    notes.Start({Note({key, QStringLiteral("notes"), QStringLiteral("i1")})});

    const QString id =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kReadNote, {{QStringLiteral("key"), key}});
    QVERIFY(!id.isEmpty());
    notes.Reply(id, {{QStringLiteral("hash"), QStringLiteral("h1")},
                     {QStringLiteral("modified"), QStringLiteral("20261012-221430")},
                     {QStringLiteral("text"), QStringLiteral("t")}});
    QCOMPARE(notes.readReplies.size(), qsizetype{1});
    const QJsonObject& ok = notes.readReplies[0];
    QCOMPARE(ok.value(QStringLiteral("id")).toString(), id);
    QVERIFY(ok.value(QStringLiteral("ok")).toBool());
    QCOMPARE(ok.value(QStringLiteral("key")).toString(), key);
    QCOMPARE(ok.value(QStringLiteral("hash")).toString(), QStringLiteral("h1"));
    QCOMPARE(ok.value(QStringLiteral("modified")).toString(), QStringLiteral("20261012-221430"));
    QCOMPARE(ok.value(QStringLiteral("text")).toString(), QStringLiteral("t"));

    const QString id2 =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kReadNote, {{QStringLiteral("key"), key}});
    notes.Refuse(id2, em::disk::kCodeIo);
    QCOMPARE(notes.readReplies.size(), qsizetype{2});
    QVERIFY(!notes.readReplies[1].value(QStringLiteral("ok")).toBool());
    QCOMPARE(notes.readReplies[1].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeIo));

    const QString id3 =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kReadNote, {{QStringLiteral("key"), key}});
    notes.rig.store.lock.screen = em::screens::Screen::Messenger;
    notes.System(em::system_events::kNotesTrashAge,
                 {{QStringLiteral("now"), QStringLiteral("20261014-130000")}, {QStringLiteral("ttl_days"), 1}});
    notes.Reply(id3, {{QStringLiteral("hash"), QStringLiteral("h2")}, {QStringLiteral("text"), QStringLiteral("t2")}});
    QCOMPARE(notes.readReplies.size(), qsizetype{2});
}

void DispatcherTest::SearchNotesReplyGoesToTheSink() {
    NotesRig notes;
    notes.Start({});

    const QString id =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("plain")}});
    QVERIFY(!id.isEmpty());
    notes.Reply(id, {{QStringLiteral("keys"), QJsonArray{QStringLiteral("notes/a.md")}}});
    QCOMPARE(notes.searchReplies.size(), qsizetype{1});
    const QJsonObject& ok = notes.searchReplies[0];
    QCOMPARE(ok.value(QStringLiteral("id")).toString(), id);
    QVERIFY(ok.value(QStringLiteral("ok")).toBool());
    QCOMPARE(ok.value(QStringLiteral("keys")).toArray(), (QJsonArray{QStringLiteral("notes/a.md")}));

    const std::uint64_t refusals = notes.Notes().refusedCount;
    const QString id2 =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kSearchNotes, {{QStringLiteral("query"), QStringLiteral("plain")}});
    notes.Refuse(id2, em::disk::kCodeIo);
    QCOMPARE(notes.searchReplies.size(), qsizetype{2});
    QVERIFY(!notes.searchReplies[1].value(QStringLiteral("ok")).toBool());
    QCOMPARE(notes.searchReplies[1].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeIo));
    QVERIFY(notes.Notes().diskError.isEmpty());
    QCOMPARE(notes.Notes().refusedCount, refusals);
}

void DispatcherTest::AttachFileReplyGoesToTheSink() {
    NotesRig notes;
    notes.Start({});

    const QString id = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kAttachFile,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("source"), QStringLiteral("/tmp/photo.jpg")},
         {QStringLiteral("mode"), QStringLiteral("picture")}});
    QVERIFY(!id.isEmpty());
    notes.Reply(id, {{QStringLiteral("path"), QStringLiteral("notes/a/photo.jpg")},
                      {QStringLiteral("link"), QStringLiteral("a/photo.jpg")},
                      {QStringLiteral("label"), QStringLiteral("photo")},
                      {QStringLiteral("image"), true}});
    QCOMPARE(notes.attachedReplies.size(), qsizetype{1});
    const QJsonObject& ok = notes.attachedReplies[0];
    QCOMPARE(ok.value(QStringLiteral("id")).toString(), id);
    QVERIFY(ok.value(QStringLiteral("ok")).toBool());
    QCOMPARE(ok.value(QStringLiteral("path")).toString(), QStringLiteral("notes/a/photo.jpg"));
    QCOMPARE(ok.value(QStringLiteral("link")).toString(), QStringLiteral("a/photo.jpg"));
    QCOMPARE(ok.value(QStringLiteral("label")).toString(), QStringLiteral("photo"));
    QVERIFY(ok.value(QStringLiteral("image")).toBool());

    const QString id2 = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kAttachFile,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("source"), QStringLiteral("/tmp/x.md")},
         {QStringLiteral("mode"), QStringLiteral("file")}});
    notes.Refuse(id2, em::disk::kCodeNotSupported);
    QCOMPARE(notes.attachedReplies.size(), qsizetype{2});
    QVERIFY(!notes.attachedReplies[1].value(QStringLiteral("ok")).toBool());
    QCOMPARE(notes.attachedReplies[1].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeNotSupported));
}

void DispatcherTest::AttachFileRefusalLeavesRefusedStateAlone() {
    NotesRig notes;
    notes.Start({});
    const QString diskErrorBefore = notes.Notes().diskError;
    const QString refusedRequestBefore = notes.Notes().refusedRequest;
    const std::uint64_t refusedCountBefore = notes.Notes().refusedCount;

    const QString id = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kAttachFile,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("source"), QStringLiteral("/tmp/x.md")},
         {QStringLiteral("mode"), QStringLiteral("file")}});
    notes.Refuse(id, em::disk::kCodeNotSupported);

    QCOMPARE(notes.Notes().diskError, diskErrorBefore);
    QCOMPARE(notes.Notes().refusedRequest, refusedRequestBefore);
    QCOMPARE(notes.Notes().refusedCount, refusedCountBefore);
}

void DispatcherTest::FindAttachmentReplyGoesToTheSink() {
    NotesRig notes;
    notes.Start({});

    const QString id = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kFindAttachment,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("url"), QStringLiteral("a/photo.jpg")}});
    QVERIFY(!id.isEmpty());
    notes.Reply(id, {{QStringLiteral("open"), QStringLiteral("file:///notes/a/photo.jpg")}});
    QCOMPARE(notes.foundAttachmentReplies.size(), qsizetype{1});
    const QJsonObject& ok = notes.foundAttachmentReplies[0];
    QCOMPARE(ok.value(QStringLiteral("id")).toString(), id);
    QVERIFY(ok.value(QStringLiteral("ok")).toBool());
    QCOMPARE(ok.value(QStringLiteral("open")).toString(), QStringLiteral("file:///notes/a/photo.jpg"));

    const QString id2 = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kFindAttachment,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("url"), QStringLiteral("../b.md")}});
    notes.Refuse(id2, em::disk::kCodeNotSupported);
    QCOMPARE(notes.foundAttachmentReplies.size(), qsizetype{2});
    QVERIFY(!notes.foundAttachmentReplies[1].value(QStringLiteral("ok")).toBool());
    QCOMPARE(notes.foundAttachmentReplies[1].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeNotSupported));
}

void DispatcherTest::FindAttachmentLeavesTheStoreAlone() {
    NotesRig notes;
    notes.Start({});
    const QString diskErrorBefore = notes.Notes().diskError;
    const QString refusedRequestBefore = notes.Notes().refusedRequest;
    const std::uint64_t refusedCountBefore = notes.Notes().refusedCount;
    const QMap<QString, em::NoteItem> itemsBefore = notes.Notes().items;

    const QString id = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kFindAttachment,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("url"), QStringLiteral("a/photo.jpg")}});
    notes.Reply(id, {{QStringLiteral("open"), QStringLiteral("file:///notes/a/photo.jpg")}});
    QCOMPARE(notes.Notes().items, itemsBefore);
    QCOMPARE(notes.Notes().diskError, diskErrorBefore);
    QCOMPARE(notes.Notes().refusedRequest, refusedRequestBefore);
    QCOMPARE(notes.Notes().refusedCount, refusedCountBefore);

    const QString id2 = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kFindAttachment,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("url"), QStringLiteral("../b.md")}});
    notes.Refuse(id2, em::disk::kCodeNotSupported);
    QCOMPARE(notes.Notes().items, itemsBefore);
    QCOMPARE(notes.Notes().diskError, diskErrorBefore);
    QCOMPARE(notes.Notes().refusedRequest, refusedRequestBefore);
    QCOMPARE(notes.Notes().refusedCount, refusedCountBefore);
}

void DispatcherTest::FindAttachmentAfterTheMessengerOpenedIsDropped() {
    NotesRig notes;
    notes.Start({});

    const QString id = notes.rig.dispatcher.Request(
        Source::Disk, em::disk::kFindAttachment,
        {{QStringLiteral("key"), QStringLiteral("notes/a.md")}, {QStringLiteral("url"), QStringLiteral("a/photo.jpg")}});
    QVERIFY(!id.isEmpty());
    notes.rig.store.lock.screen = em::screens::Screen::Messenger;
    notes.System(em::system_events::kNotesTrashAge,
                 {{QStringLiteral("now"), QStringLiteral("20261014-130000")}, {QStringLiteral("ttl_days"), 1}});
    notes.Reply(id, {{QStringLiteral("open"), QStringLiteral("file:///notes/a/photo.jpg")}});
    QCOMPARE(notes.foundAttachmentReplies.size(), qsizetype{0});
}

void DispatcherTest::WriteBackIsSentOnlyForAnOpenGoneNote() {
    NotesRig notes;
    const QString key = QStringLiteral("notes/a.md");
    const QString trashKey = QStringLiteral("trash/b.md");
    notes.Start({Note({key, QStringLiteral("notes"), QStringLiteral("i1")}),
                 Note({trashKey, QStringLiteral("trash"), QStringLiteral("i2")})});

    const qsizetype before = notes.rig.outbox.disk.size();
    QVERIFY(notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}})
                .isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), before);

    notes.Act(em::person_actions::kEditNote, {{QStringLiteral("key"), key}});
    QVERIFY(notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}})
                .isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), before + 1);
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("key"), key}, {QStringLiteral("text"), QStringLiteral("t")}});

    QVERIFY(notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}})
                .isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), before + 1);

    notes.System(em::system_events::kNotesScanTimer);
    notes.Reply(notes.LastDiskId(),
                {{QStringLiteral("changed"), true},
                 {QStringLiteral("items"), WithRoots({Note({trashKey, QStringLiteral("trash"), QStringLiteral("i2")})})}});
    QCOMPARE(notes.Notes().items.value(key).state, em::NoteState::Gone);

    const QString id =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}});
    QVERIFY(!id.isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), before + 3);

    notes.Notes().openNotes[key].readOnly = true;
    QVERIFY(notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}})
                .isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), before + 3);
    notes.Notes().openNotes[key].readOnly = false;

    notes.Open(trashKey);
    notes.System(em::system_events::kNotesScanTimer);
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("changed"), true}, {QStringLiteral("items"), WithRoots({})}});
    QCOMPARE(notes.Notes().items.value(trashKey).state, em::NoteState::Gone);
    const qsizetype beforeTrash = notes.rig.outbox.disk.size();
    QVERIFY(notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), trashKey}})
                .isEmpty());
    QCOMPARE(notes.rig.outbox.disk.size(), beforeTrash);
}

void DispatcherTest::WriteBackReplyGoesToTheSinkAsASave() {
    NotesRig notes;
    const QString key = QStringLiteral("notes/a.md");
    notes.Start({Note({key, QStringLiteral("notes"), QStringLiteral("i1")})});
    notes.Open(key);
    notes.System(em::system_events::kNotesScanTimer);
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("changed"), true}, {QStringLiteral("items"), WithRoots({})}});
    QCOMPARE(notes.Notes().items.value(key).state, em::NoteState::Gone);

    const QString id =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}});
    QVERIFY(!id.isEmpty());
    notes.Reply(id, {{QStringLiteral("revision"), 3},
                     {QStringLiteral("hash"), QStringLiteral("h2")},
                     {QStringLiteral("modified"), QStringLiteral("20261019-120000")},
                     {QStringLiteral("items"), WithRoots({Note({key, QStringLiteral("notes"), QStringLiteral("i1")})})}});
    QCOMPARE(notes.savedReplies.size(), qsizetype{1});
    QCOMPARE(notes.savedReplies[0].value(QStringLiteral("id")).toString(), id);
    QCOMPARE(notes.savedReplies[0].value(QStringLiteral("revision")).toInt(), 3);
    QCOMPARE(notes.savedReplies[0].value(QStringLiteral("hash")).toString(), QStringLiteral("h2"));
    QCOMPARE(notes.savedReplies[0].value(QStringLiteral("modified")).toString(),
             QStringLiteral("20261019-120000"));
    QCOMPARE(notes.Notes().items.value(key).state, em::NoteState::Normal);

    const QString id2 =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}});
    QVERIFY(id2.isEmpty());
    notes.System(em::system_events::kNotesScanTimer);
    notes.Reply(notes.LastDiskId(), {{QStringLiteral("changed"), true}, {QStringLiteral("items"), WithRoots({})}});
    const QString id3 =
        notes.rig.dispatcher.Request(Source::Disk, em::disk::kWriteBack, {{QStringLiteral("key"), key}});
    QVERIFY(!id3.isEmpty());
    notes.Refuse(id3, em::disk::kCodeTaken);
    QCOMPARE(notes.refusedReplies.size(), qsizetype{1});
    QCOMPARE(notes.refusedReplies[0].value(QStringLiteral("id")).toString(), id3);
    QCOMPARE(notes.refusedReplies[0].value(QStringLiteral("code")).toString(), ToQString(em::disk::kCodeTaken));
}

void DispatcherTest::RequestSecretWritesTheLine() {
    Rig rig;
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("a\"b\\c\né")));
    const QString id = rig.dispatcher.RequestSecret(keeper::kCheckPin, secret);
    QVERIFY(!id.isEmpty());
    QCOMPARE(rig.outbox.rawKeeper.size(), 1);
    QByteArray expected;
    expected += "{\"id\":\"";
    expected += id.toUtf8();
    expected += "\",\"verb\":\"check_pin\",\"args\":{\"pin\":\"";
    expected += "a\\\"b\\\\c\\u000a";
    expected += QByteArray("\xc3\xa9");  
    expected += "\"}}\n";
    QCOMPARE(rig.outbox.rawKeeper.last(), expected);
}

void DispatcherTest::RequestSecretUnlockUsesPassphrase() {
    Rig rig;
    em::SecretText secret(em::SecretText::kPassphraseBytes);
    QVERIFY(secret.Append(QStringLiteral("p")));
    const QString id = rig.dispatcher.RequestSecret(keeper::kUnlock, secret);
    QVERIFY(!id.isEmpty());
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("unlock"));
    QCOMPARE(
        rig.outbox.keeper.last().value(QStringLiteral("args")).toObject().value(QStringLiteral("passphrase")).toString(),
        QStringLiteral("p"));
}

void DispatcherTest::RequestRefusesSecretVerbs() {
    Rig rig;
    QVERIFY(
        rig.dispatcher.Request(Source::Keeper, keeper::kCheckPin, {{QStringLiteral("pin"), QStringLiteral("0000")}})
            .isEmpty());
    QVERIFY(rig.dispatcher
                .Request(Source::Keeper, keeper::kUnlock, {{QStringLiteral("passphrase"), QStringLiteral("p")}})
                .isEmpty());
    for (const std::string_view verb : {keeper::kChangePin, keeper::kChangePassphrase}) {
        QVERIFY(rig.dispatcher
                    .Request(Source::Keeper, verb,
                             {{QStringLiteral("old"), QStringLiteral("a")}, {QStringLiteral("new"), QStringLiteral("b")}})
                    .isEmpty());
    }
    QCOMPARE(rig.outbox.keeper.size(), 0);
}

void DispatcherTest::RequestSecretChangeWritesTheLine() {
    Rig rig;
    em::SecretText current(em::SecretText::kPassphraseBytes);
    em::SecretText next(em::SecretText::kPassphraseBytes);
    QVERIFY(current.Append(QStringLiteral("a\"b")));
    QVERIFY(next.Append(QStringLiteral("c\\d\t")));
    const QString id = rig.dispatcher.RequestSecretChange(keeper::kChangePassphrase, current, next);
    QVERIFY(!id.isEmpty());
    QByteArray expected;
    expected += "{\"id\":\"";
    expected += id.toUtf8();
    expected += "\",\"verb\":\"change_passphrase\",\"args\":{\"old\":\"a\\\"b\",\"new\":\"c\\\\d\\u0009\"}}\n";
    QCOMPARE(rig.outbox.rawKeeper.last(), expected);
    QCOMPARE(rig.dispatcher.PendingName(id), QStringLiteral("change_passphrase"));
    QVERIFY(!rig.dispatcher.RequestSecretChange(keeper::kChangePin, current, next).isEmpty());
    QCOMPARE(rig.outbox.keeper.last().value(QStringLiteral("verb")).toString(), QStringLiteral("change_pin"));
    QVERIFY(rig.dispatcher.RequestSecretChange(keeper::kUnlock, current, next).isEmpty());
    QVERIFY(rig.dispatcher.RequestSecret(keeper::kChangePin, current).isEmpty());
    QCOMPARE(rig.outbox.keeper.size(), 2);
}

void DispatcherTest::SecurityActionAnswers() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    const Screen screen = rig.store.lock.screen;
    em::SecretText current(em::SecretText::kPinBytes);
    em::SecretText next(em::SecretText::kPinBytes);
    QVERIFY(current.Append(QStringLiteral("1234")));
    QVERIFY(next.Append(QStringLiteral("5678")));

    const QString pinId = rig.dispatcher.RequestSecretChange(keeper::kChangePin, current, next);
    rig.heard.clear();
    rig.Keeper(Ok(pinId, {{QStringLiteral("vault_copy"), false}}));
    QCOMPARE(rig.store.settings.actionAnswerId, pinId);
    QVERIFY(rig.store.settings.actionAnswerCode.isEmpty());
    QVERIFY(!rig.store.settings.actionAnswerVaultCopy);
    QCOMPARE(rig.heard.size(), 1);
    QVERIFY(rig.heard[0].parts.Has(Part::Settings));
    QVERIFY(rig.heard[0].views.Has(View::Settings));

    const QString passId = rig.dispatcher.RequestSecretChange(keeper::kChangePassphrase, current, next);
    rig.Keeper(Refused(passId, keeper::kCodeWrongPassphrase));
    QCOMPARE(rig.store.settings.actionAnswerId, passId);
    QCOMPARE(rig.store.settings.actionAnswerCode, ToQString(keeper::kCodeWrongPassphrase));
    QVERIFY(rig.store.settings.actionAnswerVaultCopy);
    QCOMPARE(rig.store.lock.screen, screen);
    QVERIFY(rig.store.lock.refusedVerb.isEmpty());
    QCOMPARE(rig.store.lock.passphraseStrikes, 0);

    const QString keysId = rig.dispatcher.Request(Source::Keeper, keeper::kWriteUnlockKeys,
                                                  {{QStringLiteral("arm_keys"), QStringLiteral("Alt+U")}});
    QVERIFY(!keysId.isEmpty());
    rig.heard.clear();
    rig.Keeper(Ok(keysId, {{QStringLiteral("arm_keys"), QStringLiteral("Alt+U")}}));
    QCOMPARE(rig.store.lock.armKeys, QStringLiteral("Alt+U"));
    QCOMPARE(rig.store.settings.actionAnswerId, keysId);
    QVERIFY(rig.store.settings.actionAnswerCode.isEmpty());
    QVERIFY(rig.heard[0].parts.Has(Part::Lock));
    QVERIFY(rig.heard[0].views.Has(View::Cover));

    const QString refusedId = rig.dispatcher.Request(Source::Keeper, keeper::kWriteUnlockKeys,
                                                     {{QStringLiteral("arm_keys"), QStringLiteral("X")}});
    rig.Keeper(Refused(refusedId, keeper::kCodeLocked));
    QCOMPARE(rig.store.settings.actionAnswerCode, ToQString(keeper::kCodeLocked));
    QCOMPARE(rig.store.lock.armKeys, QStringLiteral("Alt+U"));
}

void DispatcherTest::RequestSecretKeeperGone() {
    Rig rig;
    rig.dispatcher.OnAction(Source::System, em::system_events::kKeeperGone);
    em::SecretText secret(em::SecretText::kPinBytes);
    QVERIFY(secret.Append(QStringLiteral("0000")));
    QVERIFY(rig.dispatcher.RequestSecret(keeper::kCheckPin, secret).isEmpty());
    QCOMPARE(rig.outbox.keeper.size(), 0);
}

void DispatcherTest::CheckPinMatchClearsRefusal() {
    Rig rig;
    Started(rig, keeper::kModeHardLock);
    rig.Keeper(Refused(SubmitPin(rig), keeper::kCodeVaultFailed));
    QCOMPARE(rig.store.lock.refusedVerb, QStringLiteral("check_pin"));
    QVERIFY(!rig.store.lock.refusedCode.isEmpty());
    rig.Keeper(Match(SubmitPin(rig), true));
    QVERIFY(rig.store.lock.refusedVerb.isEmpty());
    QVERIFY(rig.store.lock.refusedCode.isEmpty());
}

void DispatcherTest::UnlockReplySetsPassphraseIsDefault() {
    Rig rig;
    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("passphrase_is_default"), true}}));
    QVERIFY(rig.store.status.passphraseIsDefault);

    RequestSecretString(rig, keeper::kUnlock, QStringLiteral("p"));
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("passphrase_is_default"), false}}));
    QVERIFY(!rig.store.status.passphraseIsDefault);
}

void DispatcherTest::ReadSettingsReplyFillsNoticeFields() {
    Rig rig;
    rig.dispatcher.Request(Source::Keeper, keeper::kReadSettings);
    const QJsonObject snooze{{notices::kDestroyAttempts,
                              QJsonObject{{QStringLiteral("until"), 1000}, {QStringLiteral("step"), 2}}}};
    const QJsonObject fields{{QStringLiteral("say_passphrase_is_default"), false}};
    rig.Keeper(Ok(rig.LastKeeperId(), {{QStringLiteral("fields"), fields}, {QStringLiteral("notice_snooze"), snooze}}));
    QVERIFY(rig.store.status.noticeSnoozeRead);
    QVERIFY(!rig.store.status.saysPassphraseIsDefault);
    QCOMPARE(rig.store.status.noticeSnooze.size(), 1);
    QCOMPARE(rig.store.status.noticeSnooze.value(notices::kDestroyAttempts),
             (em::NoticeSnooze{.until = 1000, .step = 2}));
}

void DispatcherTest::SnoozeNoticesSendsWriteNoticeSnooze() {
    Rig rig;
    Started(rig, keeper::kModeUnlocked);
    rig.store.status.noticeSnoozeRead = true;
    rig.store.status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    rig.outbox.keeper.clear();
    Person(rig, em::person_actions::kSnoozeNotices);
    QCOMPARE(rig.outbox.keeper.size(), 1);
    const QJsonObject request = rig.outbox.keeper.last();
    QCOMPARE(request.value(QStringLiteral("verb")).toString(), QStringLiteral("write_notice_snooze"));
    const QJsonObject args = request.value(QStringLiteral("args")).toObject();
    QCOMPARE(args.value(QStringLiteral("notices")).toArray(), QJsonArray{notices::kDestroyAttempts});
    QCOMPARE(args.value(QStringLiteral("step")).toInt(), 0);
    QVERIFY(args.value(QStringLiteral("until")).toInteger() > 0);

    Person(rig, em::person_actions::kSnoozeNotices);
    QCOMPARE(rig.outbox.keeper.size(), 1);
}

void DispatcherTest::SnoozeNoticesSendsNothingWhenLockedOrWithNoLiveNotice() {
    Rig rig;
    Started(rig, keeper::kModeSoftLock);
    rig.store.status.noticeSnoozeRead = true;
    rig.store.status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    rig.outbox.keeper.clear();
    Person(rig, em::person_actions::kSnoozeNotices);
    QVERIFY(rig.outbox.keeper.isEmpty());

    Started(rig, keeper::kModeUnlocked);
    rig.store.status.destroyAttempts.reset();
    rig.outbox.keeper.clear();
    Person(rig, em::person_actions::kSnoozeNotices);
    QVERIFY(rig.outbox.keeper.isEmpty());
}

void DispatcherTest::SnoozeReplyAndRefusal() {
    Rig rig;
    Started(rig, keeper::kModeUnlocked);
    rig.store.status.noticeSnoozeRead = true;
    rig.store.status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    rig.outbox.keeper.clear();
    Person(rig, em::person_actions::kSnoozeNotices);
    const QString id = rig.LastKeeperId();
    QCOMPARE(rig.store.status.snoozeId, id);

    const QJsonObject saved{{notices::kDestroyAttempts,
                             QJsonObject{{QStringLiteral("until"), 5000}, {QStringLiteral("step"), 1}}}};
    rig.Keeper(Ok(id, {{QStringLiteral("notice_snooze"), saved}}));
    QVERIFY(rig.store.status.snoozeId.isEmpty());
    QCOMPARE(rig.store.status.noticeSnooze.size(), 1);
    QCOMPARE(rig.store.status.noticeSnooze.value(notices::kDestroyAttempts),
             (em::NoticeSnooze{.until = 5000, .step = 1}));

    rig.outbox.keeper.clear();
    Person(rig, em::person_actions::kSnoozeNotices);
    const QString secondId = rig.LastKeeperId();
    rig.Keeper(Refused(secondId, keeper::kCodeLocked));
    QVERIFY(rig.store.status.snoozeId.isEmpty());
    QCOMPARE(rig.store.status.noticeSnooze.size(), 1);
    QCOMPARE(rig.store.status.noticeSnooze.value(notices::kDestroyAttempts),
             (em::NoticeSnooze{.until = 5000, .step = 1}));
}

void DispatcherTest::NoticesDroppedByLockKind() {
    struct Row {
        std::string_view mode;
        bool dropsFlags;
        bool dropsDestroyAttempts;
    };
    for (const Row& row :
         {Row{keeper::kModeSoftLock, false, false}, Row{keeper::kModeSafeLock, true, false},
          Row{keeper::kModeHardLock, true, true}}) {
        Rig rig;
        Started(rig, keeper::kModeUnlocked);
        rig.store.status.passphraseIsDefault = true;
        rig.store.status.saysPassphraseIsDefault = false;
        rig.store.status.noticeSnoozeRead = true;
        rig.store.status.noticeSnooze.insert(notices::kDestroyAttempts, em::NoticeSnooze{.until = 1, .step = 1});
        rig.store.status.snoozeId = QStringLiteral("k-out");
        rig.store.status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
        rig.Mode(row.mode);
        QCOMPARE(rig.store.status.passphraseIsDefault, !row.dropsFlags);
        QCOMPARE(rig.store.status.saysPassphraseIsDefault, row.dropsFlags);
        QCOMPARE(rig.store.status.noticeSnoozeRead, !row.dropsFlags);
        QCOMPARE(rig.store.status.noticeSnooze.isEmpty(), row.dropsFlags);
        QCOMPARE(rig.store.status.snoozeId.isEmpty(), row.dropsFlags);
        QCOMPARE(rig.store.status.destroyAttempts.has_value(), !row.dropsDestroyAttempts);
    }
}

QTEST_MAIN(DispatcherTest)
#include "dispatcher_test.moc"
