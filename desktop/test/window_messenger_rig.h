
#pragma once

#include <QAction>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QList>
#include <QListView>
#include <QMenu>

#include <cstdint>
#include <string_view>
#include <utility>

#include "src/core/store.h"
#include "src/ui/messenger/chat_header.h"
#include "src/ui/messenger/messenger_page.h"
#include "test/window_rig.h"

namespace window_rig {

inline void Keeper(NotesWindow& r, const QJsonObject& line) {
    r.core.dispatcher.OnKeeperLine(QJsonDocument(line).toJson(QJsonDocument::Compact));
}

inline bool Activate(NotesWindow& r) {
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

inline em::MessengerPage* Messenger(NotesWindow& r) { return r.window.findChild<em::MessengerPage*>(); }

inline void OpenMessenger(NotesWindow& r) {
    r.core.dispatcher.OnKeeperLine(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"soft-lock"})");
    auto& search = *r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QTest::keyClick(&search, Qt::Key_L, Qt::ControlModifier | Qt::ShiftModifier);
    QTest::keyClicks(&search, QStringLiteral("1"));
    QTest::keyClick(&search, Qt::Key_Return);
    const QString id = QJsonDocument::fromJson(r.core.outbox.keeper.last()).object().value(QStringLiteral("id")).toString();
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("unlocked")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    Keeper(r, {{QStringLiteral("id"), id}, {QStringLiteral("ok"), true}, {QStringLiteral("match"), true}});
}

inline bool PickTheme(NotesWindow& r, const QString& id) {
    for (QAction* action : r.window.ThemeGroup()->actions()) {
        if (action->data().toString() == id) {
            action->trigger();
            return true;
        }
    }
    return false;
}

struct StubChat {
    const char* chatId;
    em::ChatKind kind;
    const char* peerId;
    const char* label;
    const char* groupAlias;
    qint64 ago;
    qint64 unread;
    bool muted;
    bool accepting;
    bool sending;
    const char* chatty;
};

inline QList<em::ChatEntry> StubChats() {
    constexpr qint64 kMinute = 60;
    constexpr qint64 kHour = 60 * kMinute;
    constexpr qint64 kDay = 24 * kHour;
    const auto direct = em::ChatKind::Direct;
    const auto group = em::ChatKind::Group;
    // NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    const QList<StubChat> stubs = {
        {"c-carol", direct, "p-carol", "Carol", "", 2 * kDay, 0, true, true, false, "busy"},
        {"c-alice", direct, "p-alice", "Alice", "", 2 * kMinute, 3, false, true, true, "available"},
        {"c-k3f9", direct, "k3f9a2c7e15b", "", "", -1, 0, false, false, false, ""},
        {"c-club", group, "", "", "Book club", 5 * kDay, 12, true, false, false, ""},
        {"c-bob", direct, "p-bob", "Bob", "", 3 * kHour, 0, false, true, false, "away"},
        {"c-dave", direct, "p-dave", "Dave", "", 40 * kMinute, 1, false, false, true, ""},
        {"c-long", direct, "p-long", "Maximiliana Konstantinopoulou-Abernathy", "", 37 * kDay, 0, false, false, false,
         ""},
        {"g-7d2e44b0a1", group, "", "", "", 800 * kDay, 0, false, false, false, ""},
        {"c-erin", direct, "p-erin", "Erin", "", 20, 0, false, true, true, ""},
    };
    // NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QList<em::ChatEntry> rows;
    for (const StubChat& stub : stubs) {
        em::ChatEntry chat;
        chat.chatId = QString::fromUtf8(stub.chatId);
        chat.kind = stub.kind;
        chat.peerId = QString::fromUtf8(stub.peerId);
        chat.label = QString::fromUtf8(stub.label);
        chat.groupAlias = QString::fromUtf8(stub.groupAlias);
        chat.lastActivityAt = stub.ago < 0 ? 0 : now - stub.ago;
        chat.unreadCount = stub.unread;
        chat.notificationsMuted = stub.muted;
        chat.accepting = stub.accepting;
        chat.sending = stub.sending;
        chat.chatty = QString::fromUtf8(stub.chatty);
        rows.append(chat);
    }
    return rows;
}

inline const QString kStubChatId = QStringLiteral("c-alice");
inline const QString kStubChatName = QStringLiteral("Alice");
inline constexpr qint64 kStubRetention = 3600;
inline const QString kStubPeerNick = QStringLiteral("ally");
inline const QString kStubOwnNick = QStringLiteral("BadAssBoy");
inline constexpr qint64 kStubDefaultRetention = 28LL * 24 * 3600;

struct StubPeer {
    const char* id;
    const char* nick;
    const char* alias;
    qint64 activeAgo;
    qint64 passiveAgo;
    bool accepting;
    bool sending;
    const char* chatty;
    bool unreachable;
    bool retired;
    bool sibling;
};

inline QList<em::PeerEntry> StubPeers() {
    constexpr qint64 kMinute = 60;
    constexpr qint64 kHour = 60 * kMinute;
    constexpr qint64 kDay = 24 * kHour;
    // NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    const QList<StubPeer> stubs = {
        {"p-alice", "ally", "Alice", 2 * kMinute, 20, true, true, "available", false, false, false},
        {"p-carol", "carol", "Carol", 2 * kDay, 3 * kHour, true, false, "busy", false, false, false},
        {"p-bob", "bob", "", 3 * kHour, 40 * kMinute, false, true, "away", false, false, false},
        {"k3f9a2c7e15b", "", "", -1, -1, false, false, "", false, false, false},
        {"p-dave", "dave", "Dave", 12 * kDay, 9 * kDay, false, false, "", true, false, false},
        {"p-frank", "frank", "Frank", 40 * kDay, 40 * kDay, false, false, "", false, true, false},
        {"p-long", "", "Maximiliana Konstantinopoulou-Abernathy", 37 * kDay, 400 * kDay, false, false, "", false, false,
         false},
        {"p-laptop", "my laptop", "", 30, 30, true, true, "", false, false, true},
    };
    // NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QList<em::PeerEntry> rows;
    for (const StubPeer& stub : stubs) {
        em::PeerEntry peer;
        peer.id = QString::fromUtf8(stub.id);
        peer.nick = QString::fromUtf8(stub.nick);
        peer.alias = QString::fromUtf8(stub.alias);
        peer.label = !peer.alias.isEmpty() ? peer.alias : peer.nick;
        peer.lastActiveAt = stub.activeAgo < 0 ? 0 : now - stub.activeAgo;
        peer.lastPassiveAt = stub.passiveAgo < 0 ? 0 : now - stub.passiveAgo;
        peer.accepting = stub.accepting;
        peer.sending = stub.sending;
        peer.chatty = QString::fromUtf8(stub.chatty);
        peer.unreachable = stub.unreachable;
        peer.retiredAt = stub.retired ? now - kDay : 0;
        peer.sibling = stub.sibling;
        rows.append(peer);
    }
    rows.first().chatId = kStubChatId;
    return rows;
}

inline em::TimelineRow StubRow(const char* kind, const char* direction, qint64 minutesAgo, const char* msgId,
                               const char* state, const QJsonObject& body) {
    static std::uint64_t seq = 0;
    constexpr qint64 kMinute = 60;
    em::TimelineRow row;
    row.recvSeq = ++seq;
    row.chatId = kStubChatId;
    row.kind = QString::fromUtf8(kind);
    row.direction = QString::fromUtf8(direction);
    row.displayTs = QDateTime::currentSecsSinceEpoch() - (minutesAgo * kMinute);
    row.msgId = QString::fromUtf8(msgId);
    row.deliveryState = QString::fromUtf8(state);
    row.body = body;
    return row;
}

inline QJsonObject Says(const char* text) { return {{QStringLiteral("text"), QString::fromUtf8(text)}}; }

inline em::ChatTimeline StubTimeline() {
    // NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    em::ChatTimeline chat;
    const auto add = [&chat](em::TimelineRow row) { chat.rows.append(std::move(row)); };
    add(StubRow("timer_change", "out", 300, "", "", {{QStringLiteral("to"), 86400}}));
    add(StubRow("text", "in", 290, "m1", "", Says("Hi! Are we still on for *Thursday*?")));
    add(StubRow("text", "out", 288, "m2", "read", Says("Yes. 7 pm at the ~old~ _usual_ place.")));
    add(StubRow("text", "in", 280, "m3", "",
                Says("Good. I will bring the __minutes__ from last time, and the list of books we talked about: "
                     "https://example.org/books. If you have the notes from the other meeting, bring them "
                     "too.\nSee you then.")));
    em::TimelineRow mirrored = StubRow("text", "out", 270, "m4", "read", Says("Sent from my laptop."));
    mirrored.mirroredFromSibling = true;
    add(mirrored);
    add(StubRow("file", "in", 260, "m5", "",
                {{QStringLiteral("name"), QStringLiteral("minutes.pdf")},
                 {QStringLiteral("size"), 245760},
                 {QStringLiteral("mime"), QStringLiteral("application/pdf")},
                 {QStringLiteral("state"), QStringLiteral("ready")}}));
    add(StubRow("file", "in", 250, "m6", "",
                {{QStringLiteral("name"), QStringLiteral("photo.jpg")},
                 {QStringLiteral("size"), 2400000},
                 {QStringLiteral("mime"), QStringLiteral("image/jpeg")},
                 {QStringLiteral("state"), QStringLiteral("downloading")},
                 {QStringLiteral("bytes_received"), 960000},
                 {QStringLiteral("caption"), QStringLiteral("From Saturday")}}));
    add(StubRow("file", "out", 240, "m7", "sent",
                {{QStringLiteral("name"), QStringLiteral("plan.odt")},
                 {QStringLiteral("size"), 18432},
                 {QStringLiteral("mime"), QStringLiteral("application/vnd.oasis.opendocument.text")}}));
    em::TimelineRow edited = StubRow("text", "in", 200, "m8", "", Says("Thursday works, 7 pm."));
    edited.editedAt = edited.displayTs + 60;
    add(edited);
    em::TimelineRow deleted = StubRow("text", "in", 190, "m9", "", {});
    deleted.deletedAt = deleted.displayTs + 30;
    add(deleted);
    em::TimelineRow failed = StubRow("text", "in", 180, "m10", "", {});
    failed.decryptFailed = true;
    add(failed);
    em::TimelineRow old = StubRow("text", "in", 170, "m11", "", {});
    old.decryptFailed = true;
    old.failReason = QStringLiteral("version_mismatch");
    add(old);
    add(StubRow("call_summary", "in", 160, "", "",
                {{QStringLiteral("direction"), QStringLiteral("in")}, {QStringLiteral("outcome"), QStringLiteral("missed")}}));
    add(StubRow("call_summary", "out", 150, "", "",
                {{QStringLiteral("direction"), QStringLiteral("out")},
                 {QStringLiteral("outcome"), QStringLiteral("completed")},
                 {QStringLiteral("duration_seconds"), 754}}));
    add(StubRow("onion_rotation", "out", 140, "", "", {{QStringLiteral("stage"), QStringLiteral("succeeded")}}));
    add(StubRow("text", "out", 30, "m12", "delivered", Says("Can you bring the projector?")));
    add(StubRow("text", "in", 20, "m13", "", Says("Sure 👍")));
    add(StubRow("text", "in", 15, "m16", "", Says("🎉🎉")));
    add(StubRow("text", "out", 10, "m14", "enqueued", Says("Great.")));
    add(StubRow("text", "out", 8, "m15", "failed", Says("And chairs?")));
    chat.reactions[QStringLiteral("m12")].insert(QStringLiteral("p-alice"), em::Reaction{QStringLiteral("👍"), 1});
    chat.reactions[QStringLiteral("m12")].insert(QString(), em::Reaction{QStringLiteral("👍"), 2});
    chat.reactions[QStringLiteral("m12")].insert(QStringLiteral("p-x"), em::Reaction{QStringLiteral("❤"), 3});
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    chat.pending.append(
        em::PendingText{QStringLiteral("stub-1"), kStubChatId, QStringLiteral("On my way."), now, {}, {}, 901});
    chat.pending.append(em::PendingText{QStringLiteral("stub-2"), kStubChatId, QStringLiteral("Did this go?"), now,
                                        {}, QStringLiteral("could not send"), 902});
    // NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    return chat;
}

inline bool ClickChat(NotesWindow& r, const QString& name) {
    auto* list = r.window.findChild<QListView*>(QStringLiteral("messengerChats"));
    const QAbstractItemModel* model = list->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        const QModelIndex index = model->index(row, 0);
        if (index.data().toString() == name) {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(index).center());
            return true;
        }
    }
    return false;
}

inline void PushHaoma(NotesWindow& r, std::string_view type, const QJsonObject& payload) {
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(type)}, {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

struct StubCall {
    const char* callId = nullptr;
    const char* chatId = nullptr;
    const char* peerId = nullptr;
    const char* direction = nullptr;
    const char* status = nullptr;
    bool video = false;
    qint64 startedAt = 0;
};

inline void PushCall(NotesWindow& r, const StubCall& call) {
    QJsonArray modalities{QStringLiteral("audio")};
    if (call.video) {
        modalities.append(QStringLiteral("video"));
    }
    const qint64 started = call.startedAt == 0 ? QDateTime::currentSecsSinceEpoch() : call.startedAt;
    PushHaoma(r, haoma::wire::kCallStateChanged,
              {{QStringLiteral("call"), QJsonObject{{QStringLiteral("call_id"), QString::fromUtf8(call.callId)},
                                                    {QStringLiteral("chat_id"), QString::fromUtf8(call.chatId)},
                                                    {QStringLiteral("peer_id"), QString::fromUtf8(call.peerId)},
                                                    {QStringLiteral("direction"), QString::fromUtf8(call.direction)},
                                                    {QStringLiteral("status"), QString::fromUtf8(call.status)},
                                                    {QStringLiteral("modalities"), modalities},
                                                    {QStringLiteral("started_at"), started}}}});
    QApplication::processEvents();
}

inline void SearchConnected(NotesWindow& r) { r.core.store.session.haomaConnected = true; }

inline void AnswerSearches(NotesWindow& r, qsizetype& answered) {
    const QList<QJsonObject>& frames = r.core.outbox.haoma;
    for (; answered < frames.size(); ++answered) {
        const QJsonObject& frame = frames.at(answered);
        if (frame.value(QStringLiteral("type")).toString() != nr::Word(haoma::wire::kChatSearch)) {
            continue;
        }
        const QJsonObject ask = frame.value(QStringLiteral("payload")).toObject();
        const QString chatId = ask.value(QStringLiteral("chat_id")).toString();
        const QString query = ask.value(QStringLiteral("query")).toString();
        QJsonArray matches;
        const QList<em::TimelineRow> rows = r.core.store.timeline.chats.value(chatId).rows;
        for (auto row = rows.crbegin(); row != rows.crend(); ++row) {
            const QString text = row->body.value(QStringLiteral("text")).toString();
            const qsizetype at = text.indexOf(query, 0, Qt::CaseInsensitive);
            if (row->kind == QStringLiteral("text") && row->deletedAt == 0 && at >= 0) {
                matches.append(QJsonObject{{QStringLiteral("msg_id"), row->msgId},
                                           {QStringLiteral("display_ts"), static_cast<qint64>(row->displayTs)},
                                           {QStringLiteral("body_offset"), at}});
            }
        }
        const QJsonObject reply{{QStringLiteral("type"), nr::Word(haoma::wire::kChatSearched)},
                                {QStringLiteral("id"), frame.value(QStringLiteral("id"))},
                                {QStringLiteral("payload"),
                                 QJsonObject{{QStringLiteral("chat_id"), chatId},
                                             {QStringLiteral("query"), query},
                                             {QStringLiteral("matches"), matches}}}};
        r.core.dispatcher.OnHaomaFrame(QJsonDocument(reply).toJson(QJsonDocument::Compact));
    }
}

inline QMenu* ShownMenu(const QString& name = QStringLiteral("messengerChatMenu")) {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* menu = qobject_cast<QMenu*>(widget);
        if (menu != nullptr && menu->objectName() == name && menu->isVisible()) {
            return menu;
        }
    }
    return nullptr;
}

inline QAction* Item(QMenu* menu, const QString& text) {
    for (QAction* action : menu->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

inline QModelIndex RowNamed(NotesWindow& r, const QString& name) {
    const QAbstractItemModel* model = r.window.findChild<QListView*>(QStringLiteral("messengerChats"))->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->index(row, 0).data().toString() == name) {
            return model->index(row, 0);
        }
    }
    return {};
}

inline bool RightClickRow(NotesWindow& r, const QString& name) {
    const QModelIndex index = RowNamed(r, name);
    if (!index.isValid()) {
        return false;
    }
    auto* chats = r.window.findChild<QListView*>(QStringLiteral("messengerChats"));
    const QPoint at = chats->visualRect(index).center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, at, chats->viewport()->mapToGlobal(at));
    QApplication::sendEvent(chats->viewport(), &event);
    return true;
}

inline void RightClickHeader(NotesWindow& r) {
    auto* header = r.window.findChild<em::ChatHeader*>();
    const QPoint at = header->rect().center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, at, header->mapToGlobal(at));
    QApplication::sendEvent(header, &event);
}

inline void DeleteChat(NotesWindow& r, const QString& chatId) {
    PushHaoma(r, haoma::wire::kChatDeleted, {{QStringLiteral("chat_id"), chatId}});
}

inline constexpr int kMessengerWidth = 1024;
inline constexpr int kMessengerHeight = 768;

inline void FillStubs(NotesWindow& r, const em::ChatTimeline& timeline = StubTimeline()) {
    r.core.store.chats.rows = StubChats();
    for (em::ChatEntry& chat : r.core.store.chats.rows) {
        if (chat.chatId == kStubChatId) {
            chat.retentionTtl = kStubRetention;
        }
    }
    r.core.store.contacts.rows = StubPeers();
    r.core.store.settings.selfNick = kStubOwnNick;
    r.core.store.timeline.chats.insert(kStubChatId, timeline);
    r.core.store.drafts.messages.insert(QStringLiteral("c-carol"), QStringLiteral("See you at"));
}

inline QList<QJsonObject> KeeperLines(NotesWindow& r, std::string_view verb) {
    QList<QJsonObject> found;
    for (const QByteArray& bytes : r.core.outbox.keeper) {
        const QJsonObject line = QJsonDocument::fromJson(bytes).object();
        if (line.value(QStringLiteral("verb")).toString() == nr::Word(verb)) {
            found.append(line);
        }
    }
    return found;
}

inline QList<QJsonObject> HaomaFrames(NotesWindow& r, std::string_view type) {
    QList<QJsonObject> found;
    for (const QJsonObject& frame : std::as_const(r.core.outbox.haoma)) {
        if (frame.value(QStringLiteral("type")).toString() == nr::Word(type)) {
            found.append(frame);
        }
    }
    return found;
}

inline void Welcome(NotesWindow& r) {
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionMade);
    const QList<QJsonObject> hello = HaomaFrames(r, haoma::wire::kHello);
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(haoma::wire::kWelcome)},
                            {QStringLiteral("id"), hello.isEmpty() ? QString() : hello.last().value(QStringLiteral("id")).toString()},
                            {QStringLiteral("payload"),
                             QJsonObject{{QStringLiteral("protocol_version"), haoma::wire::kProtocolVersion},
                                         {QStringLiteral("self_nick"), kStubOwnNick},
                                         {QStringLiteral("default_retention_sec"), kStubDefaultRetention},
                                         {QStringLiteral("default_send_receipts"), true},
                                         {QStringLiteral("chat_font_scale"), 1.0}}}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

inline void AnswerKeeper(NotesWindow& r, std::string_view verb, const QJsonObject& answer) {
    const QList<QJsonObject> lines = KeeperLines(r, verb);
    QJsonObject line = answer;
    line.insert(QStringLiteral("id"), lines.isEmpty() ? QString() : lines.last().value(QStringLiteral("id")).toString());
    if (!line.contains(QStringLiteral("ok"))) {
        line.insert(QStringLiteral("ok"), true);
    }
    Keeper(r, line);
}

inline bool OpenAlice(NotesWindow& r, const em::ChatTimeline& timeline = StubTimeline()) {
    r.window.resize(kMessengerWidth, kMessengerHeight);
    FillStubs(r, timeline);
    if (!Activate(r)) {
        return false;
    }
    OpenMessenger(r);
    if (!ClickChat(r, kStubChatName)) {
        return false;
    }
    QApplication::processEvents();
    return true;
}

}  
