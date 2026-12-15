
#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QSet>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "src/core/devicelink.h"
#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/inherited.h"
#include "src/core/store.h"

#ifndef HAOMA_WIRE_CORPUS_DIR
#error "CMake passes the wire corpus dir as HAOMA_WIRE_CORPUS_DIR"
#endif

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace devicelink = haoma::desktop::devicelink;
using em::Kind;
using em::Source;

constexpr auto kIndex = em::MakeIndex(em::kEventsMap);

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::string_view View(const QByteArray& utf8) {
    return {utf8.constData(), static_cast<std::size_t>(utf8.size())};
}

QByteArray Json(const QJsonObject& obj) { return QJsonDocument(obj).toJson(QJsonDocument::Compact); }

constexpr auto kHandled = std::to_array<std::string_view>({
    wire::kWelcome,
    wire::kDestroyDevice,
    wire::kTimelineEvent,
    wire::kDeliveryStatus,
    wire::kTimelineEventDeleted,
    wire::kTimelinePage,
    wire::kChatsListed,
    wire::kChatPresenceChanged,
    wire::kPeersListed,
    wire::kPresenceChanged,
    wire::kDeviceSyncFinished,
    wire::kDeviceSyncSent,
    wire::kInheritedContactsChanged,
    wire::kInheritedContactsListed,
    wire::kInvitationOffered,
    wire::kInvitationsListed,
    wire::kDestroyPINListed,
    wire::kDestroyPINSet,
    wire::kDestroyPINVerified,
    wire::kDeviceLinkCompleted,
    wire::kDeviceLinkFailed,
    wire::kDeviceLinkProbe,
    wire::kDeviceLinkAccepted,
    wire::kDeviceLinkStarted,
    wire::kDeviceLinksListed,
    wire::kDeviceUnlinked,
    wire::kDestroyAttemptsSeen,
});

constexpr std::array<std::string_view, 0> kNoHandlerYet{};

constexpr auto kNeverHandled = std::to_array<std::string_view>({
    wire::kReadSent,
});

template <std::size_t N>
bool In(const std::array<std::string_view, N>& list, const QString& type) {
    const QByteArray utf8 = type.toUtf8();
    return std::ranges::find(list, View(utf8)) != list.end();
}

struct Fixture {
    QString name;
    QString file;
    QString type;
    QJsonObject frame;
};

constexpr auto kOtherFiles = std::to_array<QLatin1StringView>({
    QLatin1StringView("manifest.json"),
    QLatin1StringView("delivery-ladder.json"),
    QLatin1StringView("README"),
});

QJsonObject ReadObject(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray&  ) override { ++keeperLines; }
    void ToDisk(const QJsonObject&  ) override { ++diskRequests; }

    QList<QJsonObject> haoma;
    int keeperLines = 0;
    int diskRequests = 0;
};

struct Rig {
    Rig() {
        dispatcher.SetListener([this](em::PartSet  , em::ViewSet  ) { ++heard; });
    }

    void Push(const QJsonObject& frame) { dispatcher.OnHaomaFrame(Json(frame)); }
    [[nodiscard]] QString LastHaomaId() const { return outbox.haoma.last().value(QStringLiteral("id")).toString(); }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    int heard = 0;
};

const em::Row* RowOf(Source source, Kind kind, const QString& name) {
    const QByteArray utf8 = name.toUtf8();
    const std::optional<std::size_t> place = em::PlaceOf(kIndex, source, kind, View(utf8));
    return place ? &em::kEventsMap.at(*place) : nullptr;
}

QStringList RequestsFor(const QString& type) {
    QStringList requests;
    for (const em::Row& row : em::kEventsMap) {
        if (row.source != Source::Haoma || row.kind != Kind::Request) {
            continue;
        }
        for (const em::Link& link : row.links.Items()) {
            if (link.source == Source::Haoma && ToQString(link.name) == type) {
                requests.append(ToQString(row.name));
            }
        }
    }
    return requests;
}

QJsonObject EventOf(const QJsonObject& frame) {
    return frame.value(QStringLiteral("payload")).toObject().value(QStringLiteral("event")).toObject();
}

const em::TimelineRow* FindRow(const em::Store& store, const QString& chatId, std::int64_t recvSeq) {
    const auto chat = store.timeline.chats.constFind(chatId);
    if (chat == store.timeline.chats.cend()) {
        return nullptr;
    }
    const auto found = std::ranges::find_if(
        chat->rows, [&](const em::TimelineRow& row) { return row.recvSeq == static_cast<std::uint64_t>(recvSeq); });
    return found == chat->rows.cend() ? nullptr : &*found;
}

void CheckEventIsARow(const em::Store& store, const QJsonObject& event) {
    const QString chatId = event.value(QStringLiteral("chat_id")).toString();
    const std::int64_t recvSeq = event.value(QStringLiteral("recv_seq")).toInteger();
    QVERIFY2(!chatId.isEmpty() && recvSeq > 0, "the event has no chat_id or recv_seq: the check reads nothing");
    const em::TimelineRow* row = FindRow(store, chatId, recvSeq);
    QVERIFY2(row != nullptr, qPrintable(QStringLiteral("no row with recv_seq %1").arg(recvSeq)));
    QCOMPARE(row->msgId, event.value(QStringLiteral("msg_id")).toString());
}

}  

class CorpusTest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase();
    void EveryFileIsAFrameOrKnown();
    void EveryTypeHasARow();
    void EveryTypeIsInOneList();
    void Replay_data();
    void Replay();

   private:
    void Prepare(Rig& rig, const Fixture& fixture);
    void Check(const Rig& rig, const Fixture& fixture);
    static void PrepareLinkRun(Rig& rig, const QString& type, const QJsonObject& payload);
    static void CheckLinkRun(const em::Store& store, const QString& name, const QJsonObject& payload);
    [[nodiscard]] const Fixture* FindEvent(const std::function<bool(const QJsonObject&)>& match) const;

    QList<Fixture> frames_;
    QStringList files_;
};

void CorpusTest::initTestCase() {
    const QDir dir(QString::fromUtf8(HAOMA_WIRE_CORPUS_DIR));
    QVERIFY2(dir.exists(), qPrintable(QStringLiteral("no corpus dir at %1").arg(dir.path())));
    files_ = dir.entryList(QDir::Files | QDir::Hidden);
    QVERIFY2(!files_.isEmpty(), "the corpus dir is empty");

    const QJsonObject manifest = ReadObject(dir.filePath(QStringLiteral("manifest.json")));
    const QJsonArray frames = manifest.value(QStringLiteral("frames")).toArray();
    QVERIFY2(!frames.isEmpty(), "the manifest lists no frame");
    for (const QJsonValue& entry : frames) {
        Fixture fixture;
        fixture.name = entry.toObject().value(QStringLiteral("name")).toString();
        fixture.file = entry.toObject().value(QStringLiteral("file")).toString();
        fixture.type = entry.toObject().value(QStringLiteral("type")).toString();
        QVERIFY2(!fixture.name.isEmpty() && !fixture.file.isEmpty() && !fixture.type.isEmpty(),
                 "a manifest entry has no name, file or type");
        fixture.frame = ReadObject(dir.filePath(fixture.file));
        QVERIFY2(!fixture.frame.isEmpty(), qPrintable(QStringLiteral("%1 is missing or not a JSON object").arg(fixture.file)));
        QCOMPARE(fixture.frame.value(QStringLiteral("type")).toString(), fixture.type);
        frames_.append(fixture);
    }
}

void CorpusTest::EveryFileIsAFrameOrKnown() {
    QSet<QString> known;
    for (const Fixture& fixture : std::as_const(frames_)) {
        known.insert(fixture.file);
    }
    for (const QLatin1StringView other : kOtherFiles) {
        known.insert(other);
    }
    QStringList strangers;
    for (const QString& file : std::as_const(files_)) {
        if (!known.contains(file)) {
            strangers.append(file);
        }
    }
    QVERIFY2(strangers.isEmpty(), qPrintable(QStringLiteral("not in the manifest: ") + strangers.join(QStringLiteral(", "))));
    QVERIFY(files_.contains(QStringLiteral("manifest.json")));
}

void CorpusTest::EveryTypeHasARow() {
    QStringList missing;
    for (const Fixture& fixture : std::as_const(frames_)) {
        const Kind kind = fixture.frame.contains(QStringLiteral("id")) ? Kind::Reply : Kind::Push;
        if (RowOf(Source::Haoma, kind, fixture.type) == nullptr) {
            missing.append(fixture.name);
        }
    }
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("no row: ") + missing.join(QStringLiteral(", "))));
}

void CorpusTest::EveryTypeIsInOneList() {
    QStringList wrong;
    for (const Fixture& fixture : std::as_const(frames_)) {
        const int lists = int{In(kHandled, fixture.type)} + int{In(kNoHandlerYet, fixture.type)} +
                          int{In(kNeverHandled, fixture.type)};
        if (lists != 1) {
            wrong.append(QStringLiteral("%1 is in %2 lists").arg(fixture.type).arg(lists));
            continue;
        }
        const Kind kind = fixture.frame.contains(QStringLiteral("id")) ? Kind::Reply : Kind::Push;
        const em::Row* row = RowOf(Source::Haoma, kind, fixture.type);
        if (row == nullptr) {
            continue;  
        }
        const bool handler = em::HasHandler(Source::Haoma, kind, row->name);
        if (In(kHandled, fixture.type) && !handler) {
            wrong.append(fixture.type + QStringLiteral(" is handled but has no handler"));
        }
        if (In(kNoHandlerYet, fixture.type) && (handler || row->state.Empty())) {
            wrong.append(fixture.type + QStringLiteral(" has a handler or no state"));
        }
        if (In(kNeverHandled, fixture.type) && !row->state.Empty()) {
            wrong.append(fixture.type + QStringLiteral(" has state"));
        }
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(QStringLiteral("; "))));
}

void CorpusTest::Replay_data() {
    QTest::addColumn<int>("index");
    for (qsizetype i = 0; i < frames_.size(); ++i) {
        QTest::newRow(qPrintable(frames_.at(i).name)) << static_cast<int>(i);
    }
}

const Fixture* CorpusTest::FindEvent(const std::function<bool(const QJsonObject&)>& match) const {
    for (const Fixture& fixture : frames_) {
        if (fixture.type == ToQString(wire::kTimelineEvent) && match(EventOf(fixture.frame))) {
            return &fixture;
        }
    }
    return nullptr;
}

void CorpusTest::Prepare(Rig& rig, const Fixture& fixture) {
    const QJsonObject payload = fixture.frame.value(QStringLiteral("payload")).toObject();
    if (fixture.type == ToQString(wire::kDeliveryStatus)) {
        const QString envelope = payload.value(QStringLiteral("envelope_id")).toString();
        const Fixture* source = FindEvent([&](const QJsonObject& event) {
            return event.value(QStringLiteral("envelope_id")).toString() == envelope &&
                   event.value(QStringLiteral("direction")).toString() == QStringLiteral("out");
        });
        QVERIFY2(source != nullptr, "no outbound timeline event of the corpus has this envelope_id");
        QJsonObject frame = source->frame;
        QJsonObject event = EventOf(frame);
        event.insert(QStringLiteral("delivery_state"), QStringLiteral("pending"));
        frame.insert(QStringLiteral("payload"), QJsonObject{{QStringLiteral("event"), event}});
        rig.Push(frame);
        const em::TimelineRow* row = FindRow(rig.store, event.value(QStringLiteral("chat_id")).toString(),
                                             event.value(QStringLiteral("recv_seq")).toInteger());
        QVERIFY(row != nullptr);
        QCOMPARE(row->deliveryState, QStringLiteral("pending"));
    } else if (fixture.type == ToQString(wire::kTimelineEventDeleted)) {
        const QString chatId = payload.value(QStringLiteral("chat_id")).toString();
        const std::int64_t recvSeq = payload.value(QStringLiteral("recv_seq")).toInteger();
        const Fixture* source = FindEvent([&](const QJsonObject& event) {
            return event.value(QStringLiteral("chat_id")).toString() == chatId &&
                   event.value(QStringLiteral("recv_seq")).toInteger() == recvSeq;
        });
        QVERIFY2(source != nullptr, "no timeline event of the corpus has this chat_id and recv_seq");
        rig.Push(source->frame);
        QVERIFY(FindRow(rig.store, chatId, recvSeq) != nullptr);
    } else if (fixture.type == ToQString(wire::kTimelinePage)) {
        const QJsonArray events = payload.value(QStringLiteral("events")).toArray();
        QVERIFY2(!events.isEmpty(), "the page has no event: the check reads nothing");
        em::ChatEntry chat;
        chat.chatId = events.at(0).toObject().value(QStringLiteral("chat_id")).toString();
        chat.peerId = payload.value(QStringLiteral("peer_id")).toString();
        QVERIFY(!chat.chatId.isEmpty() && !chat.peerId.isEmpty());
        rig.store.chats.rows.append(chat);
        rig.store.timeline.paging[chat.chatId].out = em::ChatPaging::Out::Head;
    } else if (fixture.type == ToQString(wire::kChatPresenceChanged)) {
        em::ChatEntry chat;
        chat.chatId = payload.value(QStringLiteral("chat_id")).toString();
        QVERIFY(!chat.chatId.isEmpty());
        rig.store.chats.rows.append(chat);
    } else if (fixture.type == ToQString(wire::kPresenceChanged)) {
        em::PeerEntry peer;
        peer.id = payload.value(QStringLiteral("peer_id")).toString();
        QVERIFY(!peer.id.isEmpty());
        rig.store.contacts.rows.append(peer);
    } else if (fixture.type == ToQString(wire::kInvitationOffered)) {
        em::InheritedContact contact;
        contact.fingerprint = QStringLiteral("fp-corpus");
        rig.store.contacts.inherited.rows.append(contact);
        rig.store.contacts.inherited.wantOffer = em::PairingTurn{.fingerprint = contact.fingerprint, .openOnly = false};
    } else if (fixture.type == ToQString(wire::kDeviceSyncSent)) {
        rig.store.linkedDevices.wantSync = false;
    } else if (fixture.type == ToQString(wire::kDeviceSyncFinished)) {
        rig.store.linkedDevices.syncWait = em::SyncWait{.full = false, .sentAt = QDateTime::currentSecsSinceEpoch()};
    } else if (fixture.type.startsWith(QLatin1StringView("devicelink")) ||
               fixture.type.startsWith(QLatin1StringView("destroy_pin"))) {
        PrepareLinkRun(rig, fixture.type, payload);
    } else if (fixture.type == ToQString(wire::kDeviceUnlinked)) {
        const QString peerId = QStringLiteral("5b2e94a07c1d43f8ae60b3d519f78c24");
        rig.store.linkedDevices.devices = QList<em::LinkedDevice>{{.peerId = peerId, .linkedAt = 1}};
        rig.store.linkedDevices.action.kind = em::LinkedActionKind::Destroy;
        rig.store.linkedDevices.action.peerId = peerId;
        rig.store.linkedDevices.action.pin = QStringLiteral("5678");
        rig.store.linkedDevices.action.want = true;
    }
}

void CorpusTest::PrepareLinkRun(Rig& rig, const QString& type, const QJsonObject& payload) {
    if (type == ToQString(wire::kDeviceLinksListed)) {
        return;
    }
    em::LinkRun run;
    run.id = 1;
    run.phase = em::LinkPhase::Working;
    run.busy = true;
    run.myPin = QStringLiteral("1234");
    run.otherPin = QStringLiteral("5678");
    run.handleId = QStringLiteral("8e40c7b12df9463a05e8b1c73fa0d629");
    run.log.append({.text = QStringLiteral("a step")});
    const QString peerId = QStringLiteral("5b2e94a07c1d43f8ae60b3d519f78c24");
    if (type == ToQString(wire::kDeviceLinkStarted)) {
        run.handleId.clear();
        run.want = em::LinkStep::Offer;
    } else if (type == ToQString(wire::kDeviceLinkAccepted)) {
        run.mode = em::LinkMode::Joining;
        run.handleId.clear();
        run.words = QStringList{QStringLiteral("acid"), QStringLiteral("acorn")};
        run.want = em::LinkStep::Join;
    } else if (type == ToQString(wire::kDestroyPINSet)) {
        run.peerId = peerId;
        run.guardStepsStarted = true;
        run.want = em::LinkStep::SetPin;
    } else if (type == ToQString(wire::kDestroyPINListed)) {
        run.peerId = peerId;
        run.guardStepsStarted = true;
        run.saltSinceMs = QDateTime::currentMSecsSinceEpoch();
        run.want = em::LinkStep::SaltRead;
    } else if (type == ToQString(wire::kDestroyPINVerified)) {
        run.peerId = peerId;
        run.guardStepsStarted = true;
        run.want = em::LinkStep::Check;
    }
    rig.store.linkedDevices.run = run;
    QVERIFY(!payload.isEmpty());
}

void CorpusTest::CheckLinkRun(const em::Store& store, const QString& name, const QJsonObject& payload) {
    const em::LinkedDevicesPart& part = store.linkedDevices;
    const auto logHas = [&part](const char* text) {
        return std::ranges::any_of(part.run->log,
                                   [text](const em::LinkLogLine& line) { return line.text == QString::fromUtf8(text); });
    };
    if (name == QStringLiteral("devicelinks-listed")) {
        const QJsonObject device = payload.value(QStringLiteral("devices")).toArray().at(0).toObject();
        QVERIFY(part.devices.has_value());
        const QList<em::LinkedDevice> devices = part.devices.value_or(QList<em::LinkedDevice>{});
        QCOMPARE(devices.size(), 1);
        QCOMPARE(devices.first().peerId, device.value(QStringLiteral("peer_id")).toString());
        QCOMPARE(devices.first().linkedAt, device.value(QStringLiteral("linked_at")).toInteger());
        return;
    }
    QVERIFY(part.run.has_value());
    const em::LinkRun run = part.run.value_or(em::LinkRun{});
    if (name == QStringLiteral("devicelink-started")) {
        QCOMPARE(run.handleId, payload.value(QStringLiteral("handle_id")).toString());
        QCOMPARE(run.words.size(), 7);
        QCOMPARE(run.expiresAt, payload.value(QStringLiteral("expires_at")).toInteger());
        QVERIFY(!run.wordsReleased);
    } else if (name == QStringLiteral("devicelink-accepted")) {
        QCOMPARE(run.peerId, payload.value(QStringLiteral("peer_id")).toString());
        QCOMPARE(run.adoptedFingerprint, payload.value(QStringLiteral("adopted_fingerprint")).toString());
        QVERIFY(run.contactsCleared);
        QVERIFY(logHas(devicelink::kContactsCleared));
        QCOMPARE(run.ask.step, em::LinkStep::SetPin);
    } else if (name == QStringLiteral("devicelink-completed")) {
        QCOMPARE(run.peerId, payload.value(QStringLiteral("peer_id")).toString());
        QCOMPARE(run.ask.step, em::LinkStep::SetPin);
    } else if (name == QStringLiteral("devicelink-failed")) {
        QVERIFY(run.failed);
        QCOMPARE(run.phase, em::LinkPhase::Done);
        QVERIFY(std::ranges::none_of(run.log, [](const em::LinkLogLine& line) {
            return line.text.contains(QStringLiteral("2 contacts"));
        }));
    } else if (name == QStringLiteral("devicelink-probe.waiting")) {
        QVERIFY(!run.wordsReleased);
        QCOMPARE(run.log.last().text, devicelink::ProbeStillWaiting(2));
    } else if (name == QStringLiteral("devicelink-probe.ready-unverified")) {
        QVERIFY(run.wordsReleased);
        QVERIFY(logHas(devicelink::kProbeUnconfirmed));
    } else if (name == QStringLiteral("destroy-pin-set.accepted")) {
        QVERIFY(logHas(devicelink::kGuardWaiting));
        QCOMPARE(run.ask.step, em::LinkStep::SaltRead);
    } else if (name == QStringLiteral("destroy-pin-set.refused")) {
        QVERIFY(run.retryable);
        QVERIFY(logHas(devicelink::kGuardNotTaken));
    } else if (name == QStringLiteral("destroy-pin-listed")) {
        QVERIFY(part.guard.has_value());
        const em::DestroyGuard guard = part.guard.value_or(em::DestroyGuard{});
        QVERIFY(guard.set);
        QVERIFY(guard.saltHeld.contains(run.peerId));
        QCOMPARE(run.ask.step, em::LinkStep::Check);
    } else if (name == QStringLiteral("destroy-pin-verified.answered")) {
        QCOMPARE(run.phase, em::LinkPhase::Done);
        QVERIFY(!run.failed);
        QCOMPARE(run.log.last().text, QString::fromUtf8(devicelink::kCeremonyDone));
    } else if (name == QStringLiteral("destroy-pin-verified.refused")) {
        QVERIFY(run.failed);
        QVERIFY(logHas(devicelink::kVerifyRefused));
    } else if (name == QStringLiteral("destroy-pin-verified.no-salt")) {
        QVERIFY(run.failed);
        QVERIFY(logHas(devicelink::kVerifyNoDetails));
    } else {
        QFAIL(qPrintable(name + QStringLiteral(" is a link frame with no check here")));
    }
}

void CorpusTest::Check(const Rig& rig, const Fixture& fixture) {
    const QJsonObject payload = fixture.frame.value(QStringLiteral("payload")).toObject();
    const em::Store& store = rig.store;
    if (fixture.type == ToQString(wire::kWelcome)) {
        for (const char* key : {"daemon_version", "protocol_version", "self_nick", "self_nick_is_default",
                                "chat_font_scale", "default_retention_sec", "default_send_receipts"}) {
            QVERIFY2(payload.contains(QLatin1StringView(key)), key);
        }
        QCOMPARE(store.session.daemonVersion, payload.value(QStringLiteral("daemon_version")).toString());
        QCOMPARE(store.session.protocolVersion, payload.value(QStringLiteral("protocol_version")).toInt());
        QCOMPARE(store.settings.selfNick, payload.value(QStringLiteral("self_nick")).toString());
        QCOMPARE(store.settings.selfNickIsDefault, payload.value(QStringLiteral("self_nick_is_default")).toBool());
        QCOMPARE(store.settings.chatFontScale, payload.value(QStringLiteral("chat_font_scale")).toDouble());
        QCOMPARE(store.settings.defaultRetentionSec,
                 static_cast<std::uint64_t>(payload.value(QStringLiteral("default_retention_sec")).toInteger()));
        QCOMPARE(store.settings.defaultSendReceipts, payload.value(QStringLiteral("default_send_receipts")).toBool());
    } else if (fixture.type == ToQString(wire::kDestroyDevice)) {
        QVERIFY(store.session.beingDestroyed);
        QVERIFY(store.session.destroySentence.startsWith(QStringLiteral("This device is being erased: ")));
    } else if (fixture.type == ToQString(wire::kTimelineEvent)) {
        CheckEventIsARow(store, EventOf(fixture.frame));
    } else if (fixture.type == ToQString(wire::kTimelinePage)) {
        const QJsonArray events = payload.value(QStringLiteral("events")).toArray();
        QVERIFY2(!events.isEmpty(), "the page has no event: the check reads nothing");
        for (const QJsonValue& event : events) {
            CheckEventIsARow(store, event.toObject());
            if (QTest::currentTestFailed()) {
                return;
            }
        }
    } else if (fixture.type == ToQString(wire::kDeliveryStatus)) {
        const QString envelope = payload.value(QStringLiteral("envelope_id")).toString();
        const QString state = payload.value(QStringLiteral("state")).toString();
        QVERIFY(!state.isEmpty());
        bool found = false;
        for (const em::ChatTimeline& chat : store.timeline.chats) {
            for (const em::TimelineRow& row : chat.rows) {
                if (row.envelopeId == envelope) {
                    QCOMPARE(row.deliveryState, state);
                    found = true;
                }
            }
        }
        QVERIFY(found);
    } else if (fixture.type == ToQString(wire::kTimelineEventDeleted)) {
        QVERIFY(FindRow(store, payload.value(QStringLiteral("chat_id")).toString(),
                        payload.value(QStringLiteral("recv_seq")).toInteger()) == nullptr);
    } else if (fixture.type == ToQString(wire::kChatsListed)) {
        const QJsonArray chats = payload.value(QStringLiteral("chats")).toArray();
        QVERIFY2(!chats.isEmpty(), "the list has no chat: the check reads nothing");
        QCOMPARE(store.chats.rows.size(), chats.size());
        for (qsizetype i = 0; i < chats.size(); ++i) {
            const QJsonObject chat = chats.at(i).toObject();
            const em::ChatEntry& row = store.chats.rows.at(i);
            QCOMPARE(row.chatId, chat.value(QStringLiteral("chat_id")).toString());
            QCOMPARE(row.peerId, chat.value(QStringLiteral("peer_id")).toString());
            QCOMPARE(row.label, chat.value(QStringLiteral("label")).toString());
            QCOMPARE(row.lastActivityAt, chat.value(QStringLiteral("last_activity_at")).toInteger());
            QCOMPARE(row.unreadCount, chat.value(QStringLiteral("unread_count")).toInteger());
        }
    } else if (fixture.type == ToQString(wire::kChatPresenceChanged)) {
        QCOMPARE(store.chats.rows.size(), 1);
        const em::ChatEntry& row = store.chats.rows.at(0);
        QCOMPARE(row.accepting, payload.value(QStringLiteral("accepting")).toBool());
        QCOMPARE(row.sending, payload.value(QStringLiteral("sending")).toBool());
        QCOMPARE(row.chatty, payload.value(QStringLiteral("chatty")).toString());
    } else if (fixture.type == ToQString(wire::kPeersListed)) {
        const QJsonArray peers = payload.value(QStringLiteral("peers")).toArray();
        QVERIFY2(!peers.isEmpty(), "the list has no peer: the check reads nothing");
        QCOMPARE(store.contacts.rows.size(), peers.size());
        for (qsizetype i = 0; i < peers.size(); ++i) {
            const QJsonObject peer = peers.at(i).toObject();
            const em::PeerEntry& row = store.contacts.rows.at(i);
            QCOMPARE(row.id, peer.value(QStringLiteral("id")).toString());
            QCOMPARE(row.nick, peer.value(QStringLiteral("nick")).toString());
            QCOMPARE(row.alias, peer.value(QStringLiteral("alias")).toString());
            QCOMPARE(row.label, peer.value(QStringLiteral("label")).toString());
            QCOMPARE(row.sibling, peer.value(QStringLiteral("sibling")).toBool());
        }
    } else if (fixture.type == ToQString(wire::kPresenceChanged)) {
        QCOMPARE(store.contacts.rows.size(), 1);
        const em::PeerEntry& row = store.contacts.rows.at(0);
        QCOMPARE(row.accepting, payload.value(QStringLiteral("accepting")).toBool());
        QCOMPARE(row.sending, payload.value(QStringLiteral("sending")).toBool());
        QCOMPARE(row.chatty, payload.value(QStringLiteral("chatty")).toString());
        QCOMPARE(row.effective, payload.value(QStringLiteral("effective")).toString());
    } else if (fixture.type == ToQString(wire::kInheritedContactsListed) ||
               fixture.type == ToQString(wire::kInheritedContactsChanged)) {
        const QJsonArray contacts = payload.value(QStringLiteral("contacts")).toArray();
        const em::InheritedPairing& pairing = store.contacts.inherited;
        QCOMPARE(pairing.linked, payload.value(QStringLiteral("linked")).toBool());
        QCOMPARE(pairing.rows.size(), contacts.size());
        for (qsizetype i = 0; i < contacts.size(); ++i) {
            const QJsonObject entry = contacts.at(i).toObject();
            const em::InheritedContact& row = pairing.rows.at(i);
            QCOMPARE(row.fingerprint, entry.value(QStringLiteral("fingerprint")).toString());
            QCOMPARE(row.nick, entry.value(QStringLiteral("nick")).toString());
            QCOMPARE(row.alias, entry.value(QStringLiteral("alias")).toString());
            QCOMPARE(row.label, entry.value(QStringLiteral("label")).toString());
            QCOMPARE(row.devices, entry.value(QStringLiteral("devices")).toInt());
            QCOMPARE(row.paired, entry.value(QStringLiteral("paired")).toInt());
            QCOMPARE(row.offers, entry.value(QStringLiteral("offers")).toInt());
            QCOMPARE(row.open, entry.value(QStringLiteral("open")).toInt());
            QCOMPARE(row.waiting, entry.value(QStringLiteral("waiting")).toBool());
            QCOMPARE(row.invited, entry.value(QStringLiteral("invited")).toBool());
        }
    } else if (fixture.type == ToQString(wire::kInvitationOffered)) {
        const em::InheritedPairing& pairing = store.contacts.inherited;
        QCOMPARE(pairing.states.value(QStringLiteral("fp-corpus")), em::PairState::Offered);
        QCOMPARE(pairing.offeredUntil.value(QStringLiteral("fp-corpus")),
                 payload.value(QStringLiteral("expires_at")).toInteger());
        QCOMPARE(pairing.details.value(QStringLiteral("fp-corpus")),
                 QStringList{QStringLiteral("handed to %1 of your devices to pass on")
                                 .arg(payload.value(QStringLiteral("siblings")).toInt())});
    } else if (fixture.type == ToQString(wire::kInvitationsListed)) {
        QHash<QString, qint64> want;
        for (const QJsonValue& value : payload.value(QStringLiteral("invitations")).toArray()) {
            const QJsonObject entry = value.toObject();
            const QString fingerprint = entry.value(QStringLiteral("fingerprint")).toString();
            const qint64 expiresAt = entry.value(QStringLiteral("expires_at")).toInteger();
            if (entry.value(QStringLiteral("direction")).toString() == QStringLiteral("out") &&
                entry.value(QStringLiteral("state")).toString() == QStringLiteral("live") && !fingerprint.isEmpty() &&
                expiresAt > 0) {
                want.insert(fingerprint, std::max(want.value(fingerprint), expiresAt));
            }
        }
        QCOMPARE(store.contacts.inherited.standingOut, want);
        QCOMPARE(store.contacts.inherited.appliedListSeq, store.invites.listSeq);
    } else if (fixture.type == ToQString(wire::kDeviceSyncSent)) {
        QVERIFY(!store.linkedDevices.syncWords.isEmpty());
        QVERIFY(store.linkedDevices.sync.id.isEmpty());
    } else if (fixture.type == ToQString(wire::kDeviceSyncFinished)) {
        QCOMPARE(store.linkedDevices.syncWords, em::inherited::FinishedWords(payload));
        QVERIFY(!store.linkedDevices.syncWait.has_value());
    } else if (fixture.type.startsWith(QLatin1StringView("devicelink")) ||
               fixture.type.startsWith(QLatin1StringView("destroy_pin"))) {
        CheckLinkRun(store, fixture.name, payload);
    } else if (fixture.type == ToQString(wire::kDeviceUnlinked)) {
        const em::LinkedAction& action = store.linkedDevices.action;
        QCOMPARE(action.kind, em::LinkedActionKind::None);
        QCOMPARE(action.noteKind, em::LinkedActionKind::Destroy);
        QCOMPARE(action.note, QString::fromUtf8(devicelink::kDestroyAnswered));
        QVERIFY(action.pin.isEmpty());
    } else if (fixture.type == ToQString(wire::kDestroyAttemptsSeen)) {
        QVERIFY(store.status.destroyAttempts.has_value());
        const em::DestroyAttempts attempts = store.status.destroyAttempts.value_or(em::DestroyAttempts{});
        QCOMPARE(attempts.count, payload.value(QStringLiteral("count")).toInt());
        QCOMPARE(attempts.lastAt, payload.value(QStringLiteral("last_at")).toInteger());
    } else {
        QFAIL(qPrintable(fixture.type + QStringLiteral(" is handled but has no check here")));
    }
}

void CorpusTest::Replay() {
    QFETCH(int, index);
    const Fixture& fixture = frames_.at(index);
    Rig rig;
    rig.dispatcher.OnAction(Source::System, em::system_events::kHaomaConnectionMade);

    const bool handled = In(kHandled, fixture.type);
    if (handled) {
        Prepare(rig, fixture);
        if (QTest::currentTestFailed()) {
            return;
        }
    }

    QJsonObject frame = fixture.frame;
    const bool reply = frame.contains(QStringLiteral("id"));
    const em::Row* row = RowOf(Source::Haoma, reply ? Kind::Reply : Kind::Push, fixture.type);
    QVERIFY(row != nullptr);
    QString id;
    if (reply) {
        const QStringList requests = RequestsFor(fixture.type);
        QCOMPARE(requests.size(), 1);
        const QByteArray request = requests.at(0).toUtf8();
        rig.dispatcher.Request(Source::Haoma, View(request));
        id = rig.LastHaomaId();
        for (em::ChatPaging& paging : rig.store.timeline.paging) {
            if (paging.out != em::ChatPaging::Out::None) {
                paging.requestId = id;
            }
        }
        QVERIFY(rig.dispatcher.IsPending(id));
        QCOMPARE(rig.dispatcher.PendingName(id), requests.at(0));
        frame.insert(QStringLiteral("id"), id);
    }

    const em::Store before = rig.store;
    const qsizetype sentBefore = rig.outbox.haoma.size();
    rig.heard = 0;
    rig.Push(frame);
    if (reply) {
        QVERIFY2(!rig.dispatcher.IsPending(id), "the reply did not end its request");
    }
    QCOMPARE(rig.outbox.keeperLines, fixture.type == ToQString(wire::kDestroyDevice) ? 1 : 0);

    if (handled) {
        QCOMPARE(rig.heard, 1);
        Check(rig, fixture);
        return;
    }
    QVERIFY2(rig.store == before, "a frame with no handler changed the store");
    QCOMPARE(rig.heard, 0);
    QStringList sent;
    for (qsizetype i = sentBefore; i < rig.outbox.haoma.size(); ++i) {
        sent.append(rig.outbox.haoma.at(i).value(QStringLiteral("type")).toString());
    }
    QStringList want;
    if (In(kNeverHandled, fixture.type)) {
        for (const em::Link& link : row->then.Items()) {
            if (link.source == Source::Haoma && em::HasBuilder(link.source, link.name)) {
                want.append(ToQString(link.name));
            }
        }
    }
    QCOMPARE(sent, want);
}

QTEST_MAIN(CorpusTest)
#include "corpus_test.moc"
