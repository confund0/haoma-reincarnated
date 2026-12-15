
#include <QtTest/QtTest>

#include <QJsonObject>
#include <QList>
#include <QStringList>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "src/core/ladder.h"
#include "src/core/store.h"
#include "src/core/timeline.h"

namespace {

namespace em = haoma::desktop;
namespace ladder = haoma::desktop::ladder;
using em::HeadColour;
using em::TimelineRow;

constexpr QLatin1StringView kChat{"c1"};
constexpr QLatin1StringView kPeer{"p1"};
constexpr std::int64_t kLater = 20;
constexpr std::int64_t kLatest = 30;

QJsonValue Num(std::int64_t value) { return QJsonValue(static_cast<qint64>(value)); }

TimelineRow Out(const QString& msgId, std::uint64_t recvSeq) {
    TimelineRow row;
    row.chatId = kChat;
    row.direction = QStringLiteral("out");
    row.kind = QStringLiteral("text");
    row.msgId = msgId;
    row.recvSeq = recvSeq;
    row.displayTs = 1;
    row.body = QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")}};
    return row;
}

TimelineRow In(const QString& msgId, std::uint64_t recvSeq) {
    TimelineRow row = Out(msgId, recvSeq);
    row.direction = QStringLiteral("in");
    return row;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters): a test helper
TimelineRow ReactionRow(std::uint64_t recvSeq, const QString& reactor, const QString& emoji, std::int64_t at) {
    TimelineRow row = In(QStringLiteral("r%1").arg(recvSeq), recvSeq);
    row.kind = QStringLiteral("reaction");
    row.senderPeerId = reactor;
    row.body = QJsonObject{{QStringLiteral("target_msg_id"), QStringLiteral("t")}, {QStringLiteral("emoji"), emoji}};
    if (at > 0) {
        row.body.insert(QStringLiteral("at"), Num(at));
    }
    return row;
}

QList<std::uint64_t> Seqs(const em::TimelinePart& part) {
    QList<std::uint64_t> seqs;
    for (const TimelineRow& row : part.chats.value(kChat).rows) {
        seqs.append(row.recvSeq);
    }
    return seqs;
}

const em::ChatTimeline& Chat(const em::TimelinePart& part) {
    const auto found = part.chats.constFind(kChat);
    Q_ASSERT(found != part.chats.cend());
    return *found;
}

em::PendingText Pending(const QString& requestId) {
    return em::PendingText{requestId, kChat, QStringLiteral("hello"), 1, {}, {}};
}

QJsonObject SentReply(const QString& msgId) { return QJsonObject{{QStringLiteral("msg_id"), msgId}}; }

QJsonObject Delivery(const QString& envelopeId, const QString& state) {
    return QJsonObject{{QStringLiteral("envelope_id"), envelopeId}, {QStringLiteral("state"), state}};
}

constexpr auto kStates = std::to_array<std::string_view>({
    "", "pending", "enqueued", "sent", "delivered", "read", "failed", "downloading",
});

constexpr auto kOutranks = std::to_array<std::string_view>({
    ".TTTTT..",  
    "...TTT..",  
    "...TTT..",  
    "....TT..",  
    ".....T..",  
    "........",  
    "........",  
    "........",  
});
constexpr auto kAdvances = std::to_array<std::string_view>({
    ".TTTTTTT",  
    "...TTTT.",  
    "...TTTT.",  
    "....TTT.",  
    ".....T..",  
    "........",  
    "........",  
    "......T.",  
});

QString Word(std::string_view word) { return QString::fromUtf8(word.data(), static_cast<qsizetype>(word.size())); }

}  

class TimelineTest : public QObject {
    Q_OBJECT

   private slots:
    void LadderRankMatchesGo();
    void LadderPairsMatchGo();

    void RowFromEventReadsTheWireNames();

    void Section1RowsSortByDisplayTsThenRecvSeq();
    void Section1UpdateThatMovesTheKeyMovesTheRow();

    void Section2ReactionSortsBesideItsTarget();
    void Section2LatestReactionWinsByAt();
    void Section2NoAtFallsBackToDisplayTs();
    void Section2EmptyEmojiRemoves();
    void Section2EmptyPeerIsMe();
    void Section2FoldDoesNotDependOnArrivalOrder();
    void Section2RetentionOfAReactionFoldsAgain();

    void Section3EmptyChangedByIsKept();

    void Section4UpdateByMsgIdInPlace();
    void Section4MsgIdIsTriedBeforeRecvSeq();
    void Section4RecvSeqOnlyWhenMsgIdMisses();
    void Section4UpdateKeepsOnlyAnOutrankingHeldState();
    void Section4DeliveryPushOnlyWhenItAdvances();
    void Section4RetentionRemovesByRecvSeq();

    void Section5TombstoneIsSticky();
    void Section5FreshTombstoneHasNoBody();
    void Section5DeleteBeatsEditInEitherOrder();

    void Section6HeadColourText();
    void Section6HeadColourFile();
    void Section6NoHeadOnInboundOrOtherKinds();

    void Section7InboundStateSkipsTheLadder();
    void Section7DeliveryPushSkipsInboundRows();

    void Section8RowFirstThenTextSent();
    void Section8TextSentFirstThenRow();
    void Section8TextSentWithNoMsgIdDrops();
    void Section8FailureKeepsTheTextMarked();
    void Section8InboundRowDropsNoText();
    void SendSerialsCountUp();
    void SendAskTakesTheIdOrFails();
    void SendFailBySerialKeepsTheFirstReason();
    void SendConnectionLostFailsOnlyTheUnanswered();
    void SendRefusalWordsForEachCode();

    void Section9EditOnlyMyLiveText();
    void Section9DeleteMyLiveTextOrFile();
    void Section9WindowEdgeFollowsTheDaemon();
    void Section9ReactAndReplyEitherSideNoWindow();
    void Section9CopyNeedsText();
    void Section9NoMsgIdOffersNoTargetAction();
    void Section9DecryptFailedOffersNothing();

    void ClearTimelineDropsEverything();
};

void TimelineTest::LadderRankMatchesGo() {
    const std::array<std::optional<int>, kStates.size()> want{0, 1, 1, 2, 3, 4, std::nullopt, std::nullopt};
    for (std::size_t i = 0; i < kStates.size(); ++i) {
        QCOMPARE(ladder::DeliveryRank(Word(kStates.at(i))), want.at(i));
    }
}

void TimelineTest::LadderPairsMatchGo() {
    QStringList wrong;
    for (std::size_t cur = 0; cur < kStates.size(); ++cur) {
        for (std::size_t next = 0; next < kStates.size(); ++next) {
            const QString curWord = Word(kStates.at(cur));
            const QString nextWord = Word(kStates.at(next));
            const QString pair = QStringLiteral("(\"%1\", \"%2\")").arg(curWord, nextWord);
            if (ladder::DeliveryOutranks(curWord, nextWord) != (kOutranks.at(cur).at(next) == 'T')) {
                wrong.append(QStringLiteral("DeliveryOutranks") + pair);
            }
            if (ladder::DeliveryAdvances(curWord, nextWord) != (kAdvances.at(cur).at(next) == 'T')) {
                wrong.append(QStringLiteral("DeliveryAdvances") + pair);
            }
        }
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(QStringLiteral(", "))));
}

void TimelineTest::RowFromEventReadsTheWireNames() {
    const QJsonObject body{{QStringLiteral("text"), QStringLiteral("x")}};
    const TimelineRow row = em::RowFromEvent({
        {QStringLiteral("recv_seq"), 3},
        {QStringLiteral("chat_id"), kChat},
        {QStringLiteral("direction"), QStringLiteral("out")},
        {QStringLiteral("kind"), QStringLiteral("text")},
        {QStringLiteral("display_ts"), Num(kLater)},
        {QStringLiteral("sender_peer_id"), kPeer},
        {QStringLiteral("envelope_id"), QStringLiteral("e")},
        {QStringLiteral("msg_id"), QStringLiteral("m")},
        {QStringLiteral("delivery_state"), QStringLiteral("sent")},
        {QStringLiteral("mirrored_from_sibling"), true},
        {QStringLiteral("edited_at"), Num(kLatest)},
        {QStringLiteral("body"), body},
    });
    QCOMPARE(row.recvSeq, std::uint64_t{3});
    QCOMPARE(row.chatId, kChat);
    QCOMPARE(row.direction, QStringLiteral("out"));
    QCOMPARE(row.kind, QStringLiteral("text"));
    QCOMPARE(row.displayTs, kLater);
    QCOMPARE(row.senderPeerId, kPeer);
    QCOMPARE(row.envelopeId, QStringLiteral("e"));
    QCOMPARE(row.msgId, QStringLiteral("m"));
    QCOMPARE(row.deliveryState, QStringLiteral("sent"));
    QVERIFY(row.mirroredFromSibling);
    QCOMPARE(row.editedAt, kLatest);
    QCOMPARE(row.deletedAt, std::int64_t{0});
    QCOMPARE(row.body, body);
    QVERIFY(!row.decryptFailed);
    QCOMPARE(em::RowFromEvent({{QStringLiteral("recv_seq"), -1}}).recvSeq, std::uint64_t{0});
    QVERIFY(em::RowFromEvent({{QStringLiteral("decrypt_status"), QStringLiteral("failed")}}).decryptFailed);
    QVERIFY(!em::RowFromEvent({{QStringLiteral("decrypt_status"), QStringLiteral("ok")}}).decryptFailed);
    QCOMPARE(em::RowFromEvent({{QStringLiteral("fail_reason"), QStringLiteral("version_mismatch")}}).failReason,
             QStringLiteral("version_mismatch"));
}

void TimelineTest::Section1RowsSortByDisplayTsThenRecvSeq() {
    em::TimelinePart part;
    TimelineRow late = Out(QStringLiteral("a"), 1);
    late.displayTs = kLater;
    TimelineRow second = Out(QStringLiteral("b"), 4);
    TimelineRow first = Out(QStringLiteral("c"), 2);
    em::MergeRow(part, late);
    em::MergeRow(part, second);
    em::MergeRow(part, first);
    QCOMPARE(Seqs(part), QList<std::uint64_t>({2, 4, 1}));
}

void TimelineTest::Section1UpdateThatMovesTheKeyMovesTheRow() {
    em::TimelinePart part;
    em::MergeRow(part, Out(QStringLiteral("a"), 1));
    em::MergeRow(part, Out(QStringLiteral("b"), 2));
    TimelineRow moved = Out(QStringLiteral("a"), 1);
    moved.displayTs = kLater;
    QVERIFY(em::MergeRow(part, moved).changed);
    QCOMPARE(Seqs(part), QList<std::uint64_t>({2, 1}));
}

void TimelineTest::Section2ReactionSortsBesideItsTarget() {
    em::TimelinePart part;
    em::MergeRow(part, Out(QStringLiteral("t"), 1));
    TimelineRow later = In(QStringLiteral("x"), 2);
    later.displayTs = kLater;
    em::MergeRow(part, later);
    em::MergeRow(part, ReactionRow(3, kPeer, QStringLiteral("+"), kLatest));
    QCOMPARE(Seqs(part), QList<std::uint64_t>({1, 3, 2}));
}

void TimelineTest::Section2LatestReactionWinsByAt() {
    em::Reactions reactions;
    QVERIFY(em::FoldReaction(reactions, ReactionRow(1, kPeer, QStringLiteral("a"), kLater)));
    QVERIFY(!em::FoldReaction(reactions, ReactionRow(2, kPeer, QStringLiteral("b"), 1)));
    QCOMPARE(reactions.value(QStringLiteral("t")).value(kPeer).emoji, QStringLiteral("a"));
    QVERIFY(em::FoldReaction(reactions, ReactionRow(3, kPeer, QStringLiteral("c"), kLatest)));
    QCOMPARE(reactions.value(QStringLiteral("t")).value(kPeer), (em::Reaction{QStringLiteral("c"), kLatest}));
    QVERIFY(!em::FoldReaction(reactions, ReactionRow(3, kPeer, QStringLiteral("c"), kLatest)));
    QVERIFY(!em::FoldReaction(reactions, Out(QStringLiteral("m"), 4)));
    TimelineRow noTarget = ReactionRow(4, kPeer, QStringLiteral("d"), kLatest);
    noTarget.body.remove(QStringLiteral("target_msg_id"));
    QVERIFY(!em::FoldReaction(reactions, noTarget));
}

void TimelineTest::Section2NoAtFallsBackToDisplayTs() {
    em::Reactions reactions;
    TimelineRow row = ReactionRow(1, kPeer, QStringLiteral("a"), 0);
    row.displayTs = kLater;
    QVERIFY(em::FoldReaction(reactions, row));
    QCOMPARE(reactions.value(QStringLiteral("t")).value(kPeer).at, kLater);
    QVERIFY(!em::FoldReaction(reactions, ReactionRow(2, kPeer, QStringLiteral("b"), 1)));
}

void TimelineTest::Section2EmptyEmojiRemoves() {
    em::TimelinePart part;
    em::MergeRow(part, ReactionRow(1, kPeer, QStringLiteral("a"), 1));
    em::MergeRow(part, ReactionRow(2, QString(), QStringLiteral("b"), 1));
    QCOMPARE(Chat(part).reactions.value(QStringLiteral("t")).size(), 2);
    QVERIFY(em::MergeRow(part, ReactionRow(3, kPeer, QString(), kLater)).changed);
    QCOMPARE(Chat(part).reactions.value(QStringLiteral("t")).size(), 1);
    em::MergeRow(part, ReactionRow(4, QString(), QString(), kLater));
    QVERIFY(!Chat(part).reactions.contains(QStringLiteral("t")));
    em::Reactions empty;
    QVERIFY(!em::FoldReaction(empty, ReactionRow(5, kPeer, QString(), kLatest)));
}

void TimelineTest::Section2EmptyPeerIsMe() {
    em::Reactions reactions;
    em::FoldReaction(reactions, ReactionRow(1, QString(), QStringLiteral("a"), 1));
    em::FoldReaction(reactions, ReactionRow(2, kPeer, QStringLiteral("b"), 1));
    const QHash<QString, em::Reaction> byPeer = reactions.value(QStringLiteral("t"));
    QCOMPARE(byPeer.value(QString()).emoji, QStringLiteral("a"));
    QCOMPARE(byPeer.value(kPeer).emoji, QStringLiteral("b"));
}

void TimelineTest::Section2FoldDoesNotDependOnArrivalOrder() {
    em::TimelinePart part;
    em::MergeRow(part, ReactionRow(2, kPeer, QString(), kLater));
    em::MergeRow(part, ReactionRow(1, kPeer, QStringLiteral("a"), 1));
    QVERIFY(Chat(part).reactions.isEmpty());

    em::TimelinePart other;
    em::MergeRow(other, ReactionRow(1, kPeer, QStringLiteral("a"), 1));
    em::MergeRow(other, ReactionRow(2, kPeer, QString(), kLater));
    QCOMPARE(Chat(other).reactions, Chat(part).reactions);

    em::TimelinePart late;
    em::MergeRow(late, ReactionRow(1, kPeer, QString(), kLater));
    em::MergeRow(late, ReactionRow(2, kPeer, QStringLiteral("a"), 1));
    QVERIFY(Chat(late).reactions.isEmpty());
}

void TimelineTest::Section2RetentionOfAReactionFoldsAgain() {
    em::TimelinePart part;
    em::MergeRow(part, ReactionRow(1, kPeer, QStringLiteral("a"), 1));
    em::MergeRow(part, ReactionRow(2, kPeer, QStringLiteral("b"), kLater));
    QVERIFY(em::RemoveRow(part, kChat, 2));
    QCOMPARE(Chat(part).reactions.value(QStringLiteral("t")).value(kPeer).emoji, QStringLiteral("a"));
}

void TimelineTest::Section3EmptyChangedByIsKept() {
    em::TimelinePart part;
    TimelineRow mine = Out(QString(), 1);
    mine.kind = QStringLiteral("timer_change");
    mine.body = QJsonObject{{QStringLiteral("from"), 0}, {QStringLiteral("to"), Num(kLater)}};
    TimelineRow theirs = In(QString(), 2);
    theirs.kind = QStringLiteral("timer_change");
    theirs.senderPeerId = kPeer;
    theirs.body = QJsonObject{{QStringLiteral("from"), 0}, {QStringLiteral("to"), Num(kLater)},
                              {QStringLiteral("changed_by"), kPeer}};
    em::MergeRow(part, mine);
    em::MergeRow(part, theirs);
    const QList<TimelineRow>& rows = Chat(part).rows;
    QCOMPARE(rows.size(), 2);
    QVERIFY(rows.at(0).body.value(QStringLiteral("changed_by")).toString().isEmpty());
    QVERIFY(rows.at(0).senderPeerId.isEmpty());
    QCOMPARE(rows.at(1).body.value(QStringLiteral("changed_by")).toString(), kPeer);
    QCOMPARE(rows.at(1).senderPeerId, kPeer);
}

void TimelineTest::Section4UpdateByMsgIdInPlace() {
    em::TimelinePart part;
    QVERIFY(em::MergeRow(part, Out(QStringLiteral("a"), 1)).inserted);
    em::MergeRow(part, Out(QStringLiteral("b"), 2));
    TimelineRow edit = Out(QStringLiteral("a"), 1);
    edit.body = QJsonObject{{QStringLiteral("text"), QStringLiteral("new")}};
    edit.editedAt = kLater;
    const em::MergeResult result = em::MergeRow(part, edit);
    QVERIFY(result.changed);
    QVERIFY(!result.inserted);
    QCOMPARE(Seqs(part), QList<std::uint64_t>({1, 2}));
    QCOMPARE(Chat(part).rows.at(0).editedAt, kLater);
    QVERIFY(!em::MergeRow(part, edit).changed);
}

void TimelineTest::Section4MsgIdIsTriedBeforeRecvSeq() {
    const QList<TimelineRow> rows{Out(QStringLiteral("a"), 1), Out(QStringLiteral("b"), 2)};
    QCOMPARE(em::FindHeldRow(rows, Out(QStringLiteral("b"), 1)), qsizetype{1});
}

void TimelineTest::Section4RecvSeqOnlyWhenMsgIdMisses() {
    const QList<TimelineRow> rows{Out(QString(), 1), Out(QStringLiteral("b"), 2)};
    QCOMPARE(em::FindHeldRow(rows, Out(QString(), 1)), qsizetype{0});
    QCOMPARE(em::FindHeldRow(rows, Out(QStringLiteral("x"), 1)), qsizetype{0});
    QCOMPARE(em::FindHeldRow(rows, Out(QStringLiteral("x"), 3)), qsizetype{-1});
    QCOMPARE(em::FindHeldRow(rows, Out(QString(), 0)), qsizetype{-1});
}

void TimelineTest::Section4UpdateKeepsOnlyAnOutrankingHeldState() {
    struct Case {
        const char* held;
        const char* next;
        const char* want;
    };
    const auto cases = std::to_array<Case>({
        {"read", "sent", "read"},             
        {"read", "", "read"},                 
        {"sent", "delivered", "delivered"},   
        {"sent", "sent", "sent"},
        {"sent", "failed", "failed"},         
        {"delivered", "failed", "delivered"}, 
        {"read", "failed", "read"},
        {"failed", "sent", "sent"},
    });
    for (const Case& c : cases) {
        TimelineRow held = Out(QStringLiteral("a"), 1);
        held.deliveryState = QLatin1StringView(c.held);
        TimelineRow next = held;
        next.deliveryState = QLatin1StringView(c.next);
        QCOMPARE(em::UpdatedDeliveryState(held, next), QLatin1StringView(c.want));

        em::TimelinePart part;
        em::MergeRow(part, held);
        const em::MergeResult result = em::MergeRow(part, next);
        QCOMPARE(Chat(part).rows.at(0).deliveryState, QLatin1StringView(c.want));
        QCOMPARE(result.heldStateKept, QLatin1StringView(c.want) != QLatin1StringView(c.next));
    }
}

void TimelineTest::Section4DeliveryPushOnlyWhenItAdvances() {
    em::TimelinePart part;
    TimelineRow row = Out(QStringLiteral("a"), 1);
    row.envelopeId = QStringLiteral("e");
    row.deliveryState = QStringLiteral("sent");
    em::MergeRow(part, row);
    const auto state = [&] { return Chat(part).rows.at(0).deliveryState; };

    QCOMPARE(em::ApplyDeliveryStatus(part, Delivery(QStringLiteral("e"), QStringLiteral("delivered"))),
             em::DeliveryOutcome::Applied);
    QCOMPARE(state(), QStringLiteral("delivered"));
    QCOMPARE(em::ApplyDeliveryStatus(part, Delivery(QStringLiteral("e"), QStringLiteral("failed"))),
             em::DeliveryOutcome::Refused);
    QCOMPARE(em::ApplyDeliveryStatus(part, Delivery(QStringLiteral("e"), QStringLiteral("sent"))),
             em::DeliveryOutcome::Refused);
    QCOMPARE(state(), QStringLiteral("delivered"));
    QCOMPARE(em::ApplyDeliveryStatus(part, Delivery(QStringLiteral("x"), QStringLiteral("read"))),
             em::DeliveryOutcome::NoRow);
    QCOMPARE(em::ApplyDeliveryStatus(part, Delivery(QString(), QStringLiteral("read"))), em::DeliveryOutcome::NoRow);

    for (const char* held : {"", "enqueued", "sent"}) {
        em::TimelinePart fresh;
        row.deliveryState = QLatin1StringView(held);
        em::MergeRow(fresh, row);
        QCOMPARE(em::ApplyDeliveryStatus(fresh, Delivery(QStringLiteral("e"), QStringLiteral("failed"))),
                 em::DeliveryOutcome::Applied);
    }
}

void TimelineTest::Section4RetentionRemovesByRecvSeq() {
    em::TimelinePart part;
    em::MergeRow(part, Out(QStringLiteral("a"), 1));
    em::MergeRow(part, Out(QStringLiteral("b"), 2));
    QVERIFY(!em::RemoveRow(part, kChat, 0));
    QVERIFY(!em::RemoveRow(part, kChat, 3));
    QVERIFY(!em::RemoveRow(part, QStringLiteral("other"), 1));
    QVERIFY(em::RemoveRow(part, kChat, 1));
    QCOMPARE(Seqs(part), QList<std::uint64_t>({2}));
}

void TimelineTest::Section5TombstoneIsSticky() {
    em::TimelinePart part;
    TimelineRow deleted = Out(QStringLiteral("a"), 1);
    deleted.body = QJsonObject();
    deleted.deletedAt = kLater;
    em::MergeRow(part, deleted);
    TimelineRow edit = Out(QStringLiteral("a"), 1);
    edit.body = QJsonObject{{QStringLiteral("text"), QStringLiteral("back")}};
    edit.editedAt = kLatest;
    const em::MergeResult result = em::MergeRow(part, edit);
    QVERIFY(result.tombstoneKept);
    QVERIFY(!result.changed);
    const TimelineRow& held = Chat(part).rows.at(0);
    QCOMPARE(held.deletedAt, kLater);
    QVERIFY(held.body.isEmpty());
    QCOMPARE(held.editedAt, std::int64_t{0});

    TimelineRow next = edit;
    QVERIFY(em::KeepTombstone(deleted, next));
    QCOMPARE(next.deletedAt, kLater);
    QVERIFY(next.body.isEmpty());
}

void TimelineTest::Section5FreshTombstoneHasNoBody() {
    TimelineRow row = Out(QStringLiteral("a"), 1);
    row.editedAt = kLater;
    QVERIFY(!em::ScrubTombstone(row));
    row.deletedAt = kLatest;
    QVERIFY(em::ScrubTombstone(row));
    QVERIFY(row.body.isEmpty());
    QCOMPARE(row.editedAt, std::int64_t{0});

    em::TimelinePart part;
    TimelineRow fresh = Out(QStringLiteral("b"), 2);
    fresh.deletedAt = kLater;
    QVERIFY(em::MergeRow(part, fresh).tombstoneKept);
    QVERIFY(Chat(part).rows.at(0).body.isEmpty());
}

void TimelineTest::Section5DeleteBeatsEditInEitherOrder() {
    TimelineRow edit = Out(QStringLiteral("a"), 1);
    edit.body = QJsonObject{{QStringLiteral("text"), QStringLiteral("edited")}};
    edit.editedAt = kLater;
    TimelineRow deleted = Out(QStringLiteral("a"), 1);
    deleted.body = QJsonObject();
    deleted.deletedAt = kLatest;

    em::TimelinePart editFirst;
    em::MergeRow(editFirst, edit);
    em::MergeRow(editFirst, deleted);
    em::TimelinePart deleteFirst;
    em::MergeRow(deleteFirst, deleted);
    em::MergeRow(deleteFirst, edit);
    for (const em::TimelinePart* part : {&editFirst, &deleteFirst}) {
        const TimelineRow& row = Chat(*part).rows.at(0);
        QCOMPARE(row.deletedAt, kLatest);
        QVERIFY(row.body.isEmpty());
        QCOMPARE(row.editedAt, std::int64_t{0});
    }
}

namespace {

HeadColour Head(const QString& kind, const char* state, bool mirrored) {
    TimelineRow row = Out(QStringLiteral("a"), 1);
    row.kind = kind;
    row.deliveryState = QLatin1StringView(state);
    row.mirroredFromSibling = mirrored;
    return em::DeliveryHeadColour(row);
}

struct HeadCase {
    const char* state;
    HeadColour plain;
    HeadColour mirrored;
};

}  

void TimelineTest::Section6HeadColourText() {
    const auto cases = std::to_array<HeadCase>({
        {"", HeadColour::Grey, HeadColour::Grey},
        {"pending", HeadColour::Grey, HeadColour::Grey},
        {"enqueued", HeadColour::Grey, HeadColour::Grey},
        {"sent", HeadColour::Green, HeadColour::Purple},
        {"delivered", HeadColour::Green, HeadColour::Purple},
        {"read", HeadColour::Green, HeadColour::Purple},
        {"failed", HeadColour::Red, HeadColour::Red},
        {"downloading", HeadColour::None, HeadColour::None},
    });
    for (const HeadCase& c : cases) {
        QCOMPARE(Head(QStringLiteral("text"), c.state, false), c.plain);
        QCOMPARE(Head(QStringLiteral("text"), c.state, true), c.mirrored);
    }
}

void TimelineTest::Section6HeadColourFile() {
    const auto cases = std::to_array<HeadCase>({
        {"", HeadColour::Grey, HeadColour::Grey},
        {"enqueued", HeadColour::Grey, HeadColour::Grey},
        {"sent", HeadColour::Grey, HeadColour::Grey},
        {"delivered", HeadColour::Green, HeadColour::Purple},
        {"read", HeadColour::Green, HeadColour::Purple},
        {"failed", HeadColour::Red, HeadColour::Red},
    });
    for (const HeadCase& c : cases) {
        QCOMPARE(Head(QStringLiteral("file"), c.state, false), c.plain);
        QCOMPARE(Head(QStringLiteral("file"), c.state, true), c.mirrored);
    }
}

void TimelineTest::Section6NoHeadOnInboundOrOtherKinds() {
    for (const QString& kind : {QStringLiteral("text"), QStringLiteral("file")}) {
        TimelineRow row = In(QStringLiteral("a"), 1);
        row.kind = kind;
        row.deliveryState = QStringLiteral("read");
        row.mirroredFromSibling = true;
        QCOMPARE(em::DeliveryHeadColour(row), HeadColour::None);
    }
    QCOMPARE(Head(QStringLiteral("reaction"), "read", false), HeadColour::None);
    QCOMPARE(Head(QStringLiteral("timer_change"), "sent", true), HeadColour::None);
}

void TimelineTest::Section7InboundStateSkipsTheLadder() {
    TimelineRow held = In(QStringLiteral("f"), 1);
    held.kind = QStringLiteral("file");
    held.deliveryState = QStringLiteral("pending");
    TimelineRow next = held;
    next.deliveryState.clear();
    QCOMPARE(em::UpdatedDeliveryState(held, next), QString());
    held.direction = QStringLiteral("out");
    next.direction = QStringLiteral("out");
    QCOMPARE(em::UpdatedDeliveryState(held, next), QStringLiteral("pending"));

    em::TimelinePart part;
    TimelineRow file = In(QStringLiteral("f"), 1);
    file.kind = QStringLiteral("file");
    file.deliveryState = QStringLiteral("ready");
    em::MergeRow(part, file);
    file.deliveryState = QStringLiteral("downloading");
    em::MergeRow(part, file);
    QCOMPARE(Chat(part).rows.at(0).deliveryState, QStringLiteral("downloading"));
}

void TimelineTest::Section7DeliveryPushSkipsInboundRows() {
    em::TimelinePart part;
    TimelineRow file = In(QStringLiteral("f"), 1);
    file.kind = QStringLiteral("file");
    file.envelopeId = QStringLiteral("e");
    file.deliveryState = QStringLiteral("downloading");
    em::MergeRow(part, file);
    QCOMPARE(em::ApplyDeliveryStatus(part, Delivery(QStringLiteral("e"), QStringLiteral("failed"))),
             em::DeliveryOutcome::NoRow);
    QCOMPARE(Chat(part).rows.at(0).deliveryState, QStringLiteral("downloading"));
}

void TimelineTest::Section8RowFirstThenTextSent() {
    em::TimelinePart part;
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    QVERIFY(!em::MergeRow(part, Out(QStringLiteral("m"), 1)).pendingDropped);
    QCOMPARE(Chat(part).pending.size(), 1);
    QCOMPARE(em::TakeTextSent(part, QStringLiteral("h-1"), SentReply(QStringLiteral("m"))), em::SentOutcome::Dropped);
    QVERIFY(Chat(part).pending.isEmpty());
}

void TimelineTest::Section8TextSentFirstThenRow() {
    em::TimelinePart part;
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    em::AddPendingText(part, Pending(QStringLiteral("h-2")));
    QCOMPARE(em::TakeTextSent(part, QStringLiteral("h-1"), SentReply(QStringLiteral("m"))), em::SentOutcome::Waits);
    QCOMPARE(Chat(part).pending.at(0).msgId, QStringLiteral("m"));
    const em::MergeResult result = em::MergeRow(part, Out(QStringLiteral("m"), 1));
    QVERIFY(result.pendingDropped);
    QCOMPARE(Chat(part).pending.size(), 1);
    QCOMPARE(Chat(part).pending.at(0).requestId, QStringLiteral("h-2"));
    QCOMPARE(em::TakeTextSent(part, QStringLiteral("h-9"), SentReply(QStringLiteral("n"))), em::SentOutcome::NoText);
    QCOMPARE(em::TakeTextSent(part, QString(), SentReply(QStringLiteral("n"))), em::SentOutcome::NoText);
}

void TimelineTest::Section8TextSentWithNoMsgIdDrops() {
    em::TimelinePart part;
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    QCOMPARE(em::TakeTextSent(part, QStringLiteral("h-1"), QJsonObject()), em::SentOutcome::Dropped);
    QVERIFY(Chat(part).pending.isEmpty());
}

void TimelineTest::SendSerialsCountUp() {
    em::TimelinePart part;
    QCOMPARE(em::AddPendingText(part, Pending(QStringLiteral("h-1"))), 1U);
    em::PendingText other = Pending(QStringLiteral("h-2"));
    other.chatId = QStringLiteral("c2");
    QCOMPARE(em::AddPendingText(part, other), 2U);
    QCOMPARE(Chat(part).pending.at(0).serial, 1U);
    QCOMPARE(part.chats.value(QStringLiteral("c2")).pending.at(0).serial, 2U);
    QCOMPARE(part.pendingSerial, 2U);
}

void TimelineTest::SendAskTakesTheIdOrFails() {
    em::TimelinePart part;
    QVERIFY(em::AskedText(part) == nullptr);
    QVERIFY(!em::TextOut(part, QStringLiteral("h-9")));
    part.sendAsk = em::AddPendingText(part, Pending({}));
    QCOMPARE(em::AskedText(part)->text, QStringLiteral("hello"));
    QVERIFY(em::TextOut(part, QStringLiteral("h-9")));
    QVERIFY(!part.sendAsk);
    QCOMPARE(Chat(part).pending.at(0).requestId, QStringLiteral("h-9"));
    QVERIFY(Chat(part).pending.at(0).failReason.isEmpty());

    part.sendAsk = em::AddPendingText(part, Pending({}));
    QVERIFY(em::TextOut(part, {}));
    QVERIFY(!part.sendAsk);
    QCOMPARE(Chat(part).pending.at(1).failReason, em::kNotConnected);
    part.sendAsk = em::AddPendingText(part, Pending({}));
    part.chats.clear();
    QVERIFY(em::AskedText(part) == nullptr);
    QVERIFY(em::TextOut(part, QStringLiteral("h-10")));
    QVERIFY(!part.sendAsk);
}

void TimelineTest::SendFailBySerialKeepsTheFirstReason() {
    em::TimelinePart part;
    const std::uint64_t serial = em::AddPendingText(part, Pending({}));
    QVERIFY(em::FailPendingText(part, serial, em::kChatNotFound));
    QVERIFY(!em::FailPendingText(part, serial, em::kNotConnected));
    QVERIFY(!em::FailPendingText(part, serial + 1, em::kNotConnected));
    QCOMPARE(Chat(part).pending.at(0).failReason, em::kChatNotFound);
}

void TimelineTest::SendConnectionLostFailsOnlyTheUnanswered() {
    em::TimelinePart part;
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    em::PendingText answered = Pending(QStringLiteral("h-2"));
    answered.msgId = QStringLiteral("m2");
    em::AddPendingText(part, answered);
    em::PendingText refused = Pending(QStringLiteral("h-3"));
    refused.failReason = QStringLiteral("could not send");
    em::AddPendingText(part, refused);
    const std::uint64_t notSent = em::AddPendingText(part, Pending({}));
    em::FailPendingText(part, notSent, em::kNotConnected);
    QVERIFY(em::FailUnanswered(part));
    const QList<em::PendingText>& pending = Chat(part).pending;
    QCOMPARE(pending.at(0).failReason, em::kNoAnswer);
    QVERIFY(pending.at(1).failReason.isEmpty());
    QCOMPARE(pending.at(2).failReason, QStringLiteral("could not send"));
    QCOMPARE(pending.at(3).failReason, em::kNotConnected);
    QVERIFY(!em::FailUnanswered(part));
}

void TimelineTest::SendRefusalWordsForEachCode() {
    QCOMPARE(em::RefusalReason(QStringLiteral("encrypt_failed")), QStringLiteral("no session with the contact yet"));
    QCOMPARE(em::RefusalReason(QStringLiteral("backend_send")), QStringLiteral("could not send"));
    QCOMPARE(em::RefusalReason(QStringLiteral("unknown_peer")), QStringLiteral("contact not found"));
    QCOMPARE(em::RefusalReason(QStringLiteral("not_ready")), QStringLiteral("haoma is not ready"));
    QCOMPARE(em::RefusalReason(QStringLiteral("internal")), QStringLiteral("internal"));
    QCOMPARE(em::RefusalReason({}), QStringLiteral("not sent"));
    QCOMPARE(em::RefusalReason(QStringLiteral("wrong_chat")), QStringLiteral("the message is in another chat"));
    QCOMPARE(em::RefusalReason(QStringLiteral("unknown_target")), QStringLiteral("unknown_target"));
}

void TimelineTest::Section8FailureKeepsTheTextMarked() {
    em::TimelinePart part;
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    QVERIFY(em::MarkPendingFailed(part, {.requestId = QStringLiteral("h-1"), .reason = QStringLiteral("could not send")}));
    QVERIFY(!em::MarkPendingFailed(part, {.requestId = QStringLiteral("h-1"), .reason = QStringLiteral("other")}));
    QVERIFY(
        !em::MarkPendingFailed(part, {.requestId = QStringLiteral("h-2"), .reason = QStringLiteral("could not send")}));
    QCOMPARE(Chat(part).pending.size(), 1);
    QCOMPARE(Chat(part).pending.at(0).failReason, QStringLiteral("could not send"));
    QCOMPARE(Chat(part).pending.at(0).text, QStringLiteral("hello"));
}

void TimelineTest::Section8InboundRowDropsNoText() {
    em::TimelinePart part;
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    em::TakeTextSent(part, QStringLiteral("h-1"), SentReply(QStringLiteral("m")));
    QVERIFY(!em::MergeRow(part, In(QStringLiteral("m"), 1)).pendingDropped);
    QCOMPARE(Chat(part).pending.size(), 1);
}

namespace {

constexpr std::int64_t kNow = 1000;

TimelineRow Kind(TimelineRow row, const QString& kind) {
    row.kind = kind;
    return row;
}

TimelineRow Deleted(TimelineRow row) {
    row.deletedAt = kLater;
    row.body = QJsonObject();
    return row;
}

}  

void TimelineTest::Section9EditOnlyMyLiveText() {
    const TimelineRow out = Out(QStringLiteral("m"), 1);
    QVERIFY(em::CanEdit(out, kNow));
    QVERIFY(!em::CanEdit(In(QStringLiteral("m"), 1), kNow));
    QVERIFY(!em::CanEdit(Kind(out, QStringLiteral("file")), kNow));
    QVERIFY(!em::CanEdit(Kind(out, QStringLiteral("reaction")), kNow));
    QVERIFY(!em::CanEdit(Kind(out, QStringLiteral("timer_change")), kNow));
    QVERIFY(!em::CanEdit(Deleted(out), kNow));
}

void TimelineTest::Section9DeleteMyLiveTextOrFile() {
    const TimelineRow out = Out(QStringLiteral("m"), 1);
    QVERIFY(em::CanDelete(out, kNow));
    QVERIFY(em::CanDelete(Kind(out, QStringLiteral("file")), kNow));
    QVERIFY(!em::CanDelete(In(QStringLiteral("m"), 1), kNow));
    QVERIFY(!em::CanDelete(Kind(In(QStringLiteral("m"), 1), QStringLiteral("file")), kNow));
    QVERIFY(!em::CanDelete(Kind(out, QStringLiteral("reaction")), kNow));
    QVERIFY(!em::CanDelete(Kind(out, QStringLiteral("invitation")), kNow));
    QVERIFY(!em::CanDelete(Deleted(out), kNow));
}

void TimelineTest::Section9WindowEdgeFollowsTheDaemon() {
    const TimelineRow out = Out(QStringLiteral("m"), 1);
    const std::int64_t edge = out.displayTs + em::kMutationWindowSec;
    QVERIFY(em::CanEdit(out, edge));
    QVERIFY(em::CanDelete(out, edge));
    QVERIFY(!em::CanEdit(out, edge + 1));
    QVERIFY(!em::CanDelete(out, edge + 1));
    QVERIFY(!em::CanDelete(Kind(out, QStringLiteral("file")), edge + 1));
}

void TimelineTest::Section9ReactAndReplyEitherSideNoWindow() {
    const std::int64_t late = 1 + em::kMutationWindowSec + 1;
    for (const TimelineRow& row : {Out(QStringLiteral("m"), 1), In(QStringLiteral("m"), 1)}) {
        QVERIFY(em::CanReact(row));
        QVERIFY(em::CanReply(row));
        QVERIFY(!em::CanEdit(row, late));
        QVERIFY(em::CanReact(Kind(row, QStringLiteral("file"))));
        QVERIFY(!em::CanReply(Kind(row, QStringLiteral("file"))));
        QVERIFY(!em::CanReact(Kind(row, QStringLiteral("reaction"))));
        QVERIFY(!em::CanReply(Kind(row, QStringLiteral("reaction"))));
        QVERIFY(!em::CanReact(Deleted(row)));
        QVERIFY(!em::CanReply(Deleted(row)));
    }
}

void TimelineTest::Section9CopyNeedsText() {
    TimelineRow row = In(QStringLiteral("m"), 1);
    QVERIFY(em::CanCopy(row));
    QVERIFY(!em::CanCopy(Kind(row, QStringLiteral("file"))));
    QVERIFY(!em::CanCopy(Deleted(row)));
    row.body = QJsonObject{{QStringLiteral("text"), QString()}};
    QVERIFY(!em::CanCopy(row));
    QVERIFY(em::CanCopy(Out(QString(), 1)));
}

void TimelineTest::Section9NoMsgIdOffersNoTargetAction() {
    const TimelineRow out = Out(QString(), 1);
    QVERIFY(!em::CanEdit(out, kNow));
    QVERIFY(!em::CanDelete(out, kNow));
    QVERIFY(!em::CanReact(out));
    QVERIFY(!em::CanReply(out));
}

void TimelineTest::Section9DecryptFailedOffersNothing() {
    TimelineRow row = In(QStringLiteral("m"), 1);
    row.decryptFailed = true;
    QVERIFY(!em::CanReact(row));
    QVERIFY(!em::CanReply(row));
    QVERIFY(!em::CanCopy(row));
    row.direction = QStringLiteral("out");
    QVERIFY(!em::CanEdit(row, kNow));
    QVERIFY(!em::CanDelete(row, kNow));
}

void TimelineTest::ClearTimelineDropsEverything() {
    em::TimelinePart part;
    QVERIFY(!em::ClearTimeline(part));
    em::MergeRow(part, Out(QStringLiteral("a"), 1));
    em::AddPendingText(part, Pending(QStringLiteral("h-1")));
    QVERIFY(em::ClearTimeline(part));
    QVERIFY(part.chats.isEmpty());
}

QTEST_MAIN(TimelineTest)
#include "timeline_test.moc"
