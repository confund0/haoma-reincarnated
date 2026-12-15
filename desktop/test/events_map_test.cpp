
#include <QtTest/QtTest>

#include <array>
#include <cstddef>
#include <string_view>

#include "src/core/events_map.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
using em::Kind;
using em::Row;
using em::Source;
using em::View;

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

template <typename Check, std::size_t N>
QStringList Failures(const Check& check, const std::array<Row, N>& rows, bool& ok) {
    const em::Index<N> index = em::MakeIndex(rows);
    QStringList names;
    const auto report = [&names](std::string_view name) { names.append(ToQString(name)); };
    ok = check(index, report);
    return names;
}

template <typename Check>
void ExpectClean(const Check& check, const char* what) {
    bool ok = false;
    const QStringList names = Failures(check, em::kEventsMap, ok);
    QVERIFY2(ok && names.isEmpty(),
             qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(what), names.join(QStringLiteral(", ")))));
}

template <typename Check, std::size_t N>
void ExpectFailure(const Check& check, const std::array<Row, N>& rows, const QStringList& want) {
    bool ok = true;
    const QStringList names = Failures(check, rows, ok);
    QVERIFY(!ok);
    QCOMPARE(names, want);
}

template <typename Check, std::size_t N>
bool Reports(const Check& check, const std::array<Row, N>& rows, const QString& name) {
    bool ok = true;
    return Failures(check, rows, ok).contains(name);
}

constexpr std::array<Row, 0> kNoRows{};

const auto kEveryFrameHasARow = [](const auto& index, const auto& report) {
    return em::EveryFrameHasARow(index, report);
};
const auto kFrameRowsNameRealFrames = [](const auto& index, const auto& report) {
    return em::FrameRowsNameRealFrames(index, report);
};
const auto kFramesHaveTheRightKind = [](const auto& index, const auto& report) {
    return em::FramesHaveTheRightKind(index, report);
};
const auto kUnusedFramesStandAlone = [](const auto& index, const auto& report) {
    return em::UnusedFramesStandAlone(index, report);
};
const auto kSourcesFitKinds = [](const auto& index, const auto& report) {
    return em::SourcesFitKinds(index, report);
};
const auto kNoDuplicateRows = [](const auto& index, const auto& report) {
    return em::NoDuplicateRows(index, report);
};
const auto kLinksNameRows = [](const auto& index, const auto& report) {
    return em::LinksNameRows(index, report);
};
const auto kLinksFit = [](const auto& index, const auto& report) {
    return em::LinksFit(index, report);
};
const auto kRepliesAreLinked = [](const auto& index, const auto& report) {
    return em::RepliesAreLinked(index, report);
};
const auto kNamedEventsHaveRows = [](const auto& index, const auto& report) {
    return em::NamedEventsHaveRows(index, report);
};
const auto kRowsNameKnownEvents = [](const auto& index, const auto& report) {
    return em::RowsNameKnownEvents(index, report);
};

class EventsMapTest : public QObject {
    Q_OBJECT

   private slots:
    void ProtocolVersionMatches();
    void RealTablePassesEveryCheck();

    void MissingFrameIsCaught();
    void FakeFrameIsCaught();
    void ToClientWithRequestIsCaught();
    void ToClientWithNothingTakenIsCaught();
    void ToClientUnusedIsAllowed();
    void ToClientPushMarkedUnusedIsCaught();
    void ToServerWithReplyIsCaught();
    void BothWithOnlyUnusedIsCaught();
    void UnusedWithAnotherRowIsCaught();
    void WrongSourceForKindIsCaught();
    void KeeperKindsAreChecked();
    void DiskKindsAreChecked();
    void DuplicateRowIsCaught();
    void LinkToNoRowIsCaught();
    void LinkToWrongKindIsCaught();
    void LinkOnPushOrUnusedIsCaught();
    void CrossSourceLinkIsCaught();
    void ThenIsChecked();
    void TooManyLinksAreCaught();
    void UnlinkedReplyIsCaught();
    void ErrorRepliesNeedNoLink();
    void MissingNamedEventIsCaught();
    void UnknownNameIsCaught();
};

void EventsMapTest::ProtocolVersionMatches() {
    QCOMPARE(wire::kProtocolVersion, em::kReadAgainstProtocolVersion);
}

void EventsMapTest::RealTablePassesEveryCheck() {
    ExpectClean(kEveryFrameHasARow, "frames with no row");
    ExpectClean(kFrameRowsNameRealFrames, "haoma rows that name no frame");
    ExpectClean(kFramesHaveTheRightKind, "frames whose rows do not fit their direction");
    ExpectClean(kUnusedFramesStandAlone, "unused frames with another row");
    ExpectClean(kSourcesFitKinds, "rows whose kind does not fit their source");
    ExpectClean(kNoDuplicateRows, "rows that share source, kind and name");
    ExpectClean(kLinksNameRows, "rows whose link or then names no row of the right kind");
    ExpectClean(kLinksFit, "rows with too many links or then");
    ExpectClean(kRepliesAreLinked, "replies no request links to");
    ExpectClean(kNamedEventsHaveRows, "named events with no row");
    ExpectClean(kRowsNameKnownEvents, "rows that name no constant");
}

void EventsMapTest::MissingFrameIsCaught() {
    bool ok = true;
    const QStringList names = Failures(kEveryFrameHasARow, kNoRows, ok);
    QVERIFY(!ok);
    QCOMPARE(names.size(), static_cast<qsizetype>(wire::kFrames.size()));
    QVERIFY(names.contains(QStringLiteral("system.welcome")));
}

void EventsMapTest::FakeFrameIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Push, "no_such_frame", {}, View::Timeline, {}, {}},
    });
    ExpectFailure(kFrameRowsNameRealFrames, rows, {QStringLiteral("no_such_frame")});
}

void EventsMapTest::ToClientWithRequestIsCaught() {
    const auto good = std::to_array<Row>({
        {Source::Haoma, Kind::Reply, wire::kWelcome, {}, View::Settings, {}, {}},
    });
    const auto bad = std::to_array<Row>({
        {Source::Haoma, Kind::Reply, wire::kWelcome, {}, View::Settings, {}, {}},
        {Source::Haoma, Kind::Request, wire::kWelcome, {}, {}, {}, {}},
    });
    QVERIFY(!Reports(kFramesHaveTheRightKind, good, QStringLiteral("system.welcome")));
    QVERIFY(Reports(kFramesHaveTheRightKind, bad, QStringLiteral("system.welcome")));
}

void EventsMapTest::ToClientWithNothingTakenIsCaught() {
    QVERIFY(Reports(kFramesHaveTheRightKind, kNoRows, QStringLiteral("system.welcome")));
}

void EventsMapTest::ToClientUnusedIsAllowed() {
    const auto linked = std::to_array<Row>({
        {Source::Haoma, Kind::Unused, wire::kInviteDHT, {}, {}, {{Source::Haoma, wire::kInvitedDHT}}, {}},
        {Source::Haoma, Kind::Unused, wire::kInvitedDHT, {}, {}, {}, {}},
    });
    const auto alone = std::to_array<Row>({
        {Source::Haoma, Kind::Unused, wire::kInvitedDHT, {}, {}, {}, {}},
    });
    QVERIFY(!Reports(kFramesHaveTheRightKind, linked, QStringLiteral("invited_dht")));
    QVERIFY(Reports(kFramesHaveTheRightKind, alone, QStringLiteral("invited_dht")));
}

void EventsMapTest::ToClientPushMarkedUnusedIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Unused, wire::kTimelineEvent, {}, {}, {}, {}},
    });
    QVERIFY(Reports(kFramesHaveTheRightKind, rows, QStringLiteral("msg.timeline-event")));
}

void EventsMapTest::ToServerWithReplyIsCaught() {
    const auto good = std::to_array<Row>({
        {Source::Haoma, Kind::Request, wire::kHello, {}, {}, {}, {}},
    });
    const auto bad = std::to_array<Row>({
        {Source::Haoma, Kind::Request, wire::kHello, {}, {}, {}, {}},
        {Source::Haoma, Kind::Reply, wire::kHello, {}, {}, {}, {}},
    });
    QVERIFY(!Reports(kFramesHaveTheRightKind, good, QStringLiteral("hello")));
    QVERIFY(Reports(kFramesHaveTheRightKind, bad, QStringLiteral("hello")));
    QVERIFY(Reports(kFramesHaveTheRightKind, kNoRows, QStringLiteral("hello")));
}

void EventsMapTest::BothWithOnlyUnusedIsCaught() {
    const auto good = std::to_array<Row>({
        {Source::Haoma, Kind::Push, wire::kPing, {}, {}, {}, {}},
    });
    const auto bad = std::to_array<Row>({
        {Source::Haoma, Kind::Unused, wire::kPing, {}, {}, {}, {}},
    });
    QVERIFY(!Reports(kFramesHaveTheRightKind, good, QStringLiteral("ping")));
    QVERIFY(Reports(kFramesHaveTheRightKind, bad, QStringLiteral("ping")));
}

void EventsMapTest::UnusedWithAnotherRowIsCaught() {
    const auto good = std::to_array<Row>({
        {Source::Haoma, Kind::Unused, wire::kHello, {}, {}, {}, {}},
    });
    const auto bad = std::to_array<Row>({
        {Source::Haoma, Kind::Unused, wire::kHello, {}, {}, {}, {}},
        {Source::Haoma, Kind::Request, wire::kHello, {}, {}, {}, {}},
    });
    QVERIFY(!Reports(kUnusedFramesStandAlone, good, QStringLiteral("hello")));
    ExpectFailure(kUnusedFramesStandAlone, bad, {QStringLiteral("hello")});
}

void EventsMapTest::WrongSourceForKindIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Person, Kind::Push, em::person_actions::kSend, {}, View::Timeline, {}, {}},
        {Source::System, Kind::Request, em::system_events::kResume, {}, {}, {}, {}},
        {Source::Haoma, Kind::Action, wire::kHello, {}, {}, {}, {}},
    });
    ExpectFailure(kSourcesFitKinds, rows,
                  {QStringLiteral("send"), QStringLiteral("resume"), QStringLiteral("hello")});
}

void EventsMapTest::KeeperKindsAreChecked() {
    const auto rows = std::to_array<Row>({
        {Source::Keeper, Kind::Push, em::keeper::kUnlock, {}, {}, {}, {}},
        {Source::Keeper, Kind::Request, em::keeper::kModeChanged, {}, {}, {}, {}},
        {Source::Keeper, Kind::Request, em::keeper::kErrorReply, {}, {}, {}, {}},
        {Source::Keeper, Kind::Request, em::keeper::kIdle, {}, {}, {}, {}},
        {Source::Keeper, Kind::Push, em::keeper::kStarted, {}, {}, {}, {}},
        {Source::Keeper, Kind::Reply, em::keeper::kErrorReply, {}, {}, {}, {}},
    });
    ExpectFailure(kSourcesFitKinds, rows,
                  {QStringLiteral("unlock"), QStringLiteral("mode_changed"), QStringLiteral("error")});
}

void EventsMapTest::DiskKindsAreChecked() {
    const auto rows = std::to_array<Row>({
        {Source::Disk, Kind::Push, em::disk::kScan, {}, {}, {}, {}},
        {Source::Disk, Kind::Action, em::disk::kTrash, {}, {}, {}, {}},
        {Source::Disk, Kind::Request, em::disk::kErrorReply, {}, {}, {}, {}},
        {Source::Disk, Kind::Request, em::disk::kOpenNote, {}, {}, {}, {}},
        {Source::Disk, Kind::Reply, em::disk::kOpenNote, {}, View::Cover, {}, {}},
        {Source::Disk, Kind::Reply, em::disk::kErrorReply, {}, View::Cover, {}, {}},
    });
    ExpectFailure(kSourcesFitKinds, rows, {QStringLiteral("scan"), QStringLiteral("trash"), QStringLiteral("error")});
}

void EventsMapTest::DuplicateRowIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Push, wire::kChatUpdated, {}, View::ChatList, {}, {}},
        {Source::Haoma, Kind::Push, wire::kChatUpdated, {}, View::Timeline, {}, {}},
        {Source::Haoma, Kind::Push, wire::kChatCleared, {}, View::Timeline, {}, {}},
    });
    ExpectFailure(kNoDuplicateRows, rows, {QStringLiteral("chat.updated")});
}

void EventsMapTest::LinkToNoRowIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Person, Kind::Action, em::person_actions::kSend, {}, View::Timeline,
         {{Source::Haoma, "no_such_request"}}, {}},
    });
    ExpectFailure(kLinksNameRows, rows, {QStringLiteral("send")});
}

void EventsMapTest::LinkToWrongKindIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Request, wire::kSendText, {}, {},
         {{Source::Haoma, wire::kSendText}}, {}},
        {Source::Haoma, Kind::Reply, wire::kEditSent, {}, {},
         {{Source::Haoma, wire::kSendText}}, {}},
        {Source::Person, Kind::Action, em::person_actions::kReact, {}, {},
         {{Source::Haoma, wire::kEditSent}}, {}},
    });
    ExpectFailure(kLinksNameRows, rows,
                  {QStringLiteral("send_text"), QStringLiteral("edit_sent"), QStringLiteral("react")});
}

void EventsMapTest::LinkOnPushOrUnusedIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Push, wire::kChatUpdated, {}, View::ChatList,
         {{Source::Haoma, wire::kChatCleared}}, {}},
        {Source::Haoma, Kind::Push, wire::kChatCleared, {}, View::Timeline, {}, {}},
        {Source::Haoma, Kind::Unused, wire::kGetSettings, {}, {}, {{Source::Haoma, wire::kChatCleared}}, {}},
    });
    ExpectFailure(kLinksNameRows, rows, {QStringLiteral("chat.updated"), QStringLiteral("get_settings")});
}

void EventsMapTest::CrossSourceLinkIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Request, wire::kHello, {}, {},
         {{Source::Keeper, em::keeper::kUnlock}}, {}},
        {Source::Keeper, Kind::Reply, em::keeper::kUnlock, {}, View::LandingPage, {}, {}},
        {Source::Keeper, Kind::Request, em::keeper::kUnlock, {}, {},
         {{Source::Keeper, em::keeper::kUnlock}}, {}},
        {Source::Person, Kind::Action, em::person_actions::kSubmitPassphrase, {}, View::Cover,
         {{Source::Keeper, em::keeper::kUnlock}}, {}},
    });
    ExpectFailure(kLinksNameRows, rows, {QStringLiteral("hello")});
}

void EventsMapTest::ThenIsChecked() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Request, wire::kPong, {}, {}, {}, {}},
        {Source::Haoma, Kind::Push, wire::kPing, {}, {}, {}, {{Source::Haoma, wire::kPong}}},
        {Source::Haoma, Kind::Push, wire::kChatUpdated, {}, {}, {},
         {{Source::Haoma, wire::kPing}}},
        {Source::Haoma, Kind::Request, wire::kHello, {}, {}, {}, {{Source::Haoma, wire::kPong}}},
        {Source::Person, Kind::Action, em::person_actions::kSend, {}, {}, {},
         {{Source::Haoma, wire::kPong}}},
    });
    ExpectFailure(kLinksNameRows, rows,
                  {QStringLiteral("chat.updated"), QStringLiteral("hello"), QStringLiteral("send")});
}

void EventsMapTest::TooManyLinksAreCaught() {
    const em::Link pong{Source::Haoma, wire::kPong};
    const auto rows = std::to_array<Row>({
        {Source::Person, Kind::Action, em::person_actions::kSend, {}, View::Timeline,
         {pong, pong, pong, pong, pong}, {}},
        {Source::Person, Kind::Action, em::person_actions::kReact, {}, View::Timeline,
         {pong, pong, pong, pong}, {}},
        {Source::Haoma, Kind::Push, wire::kPing, {}, View::StatusLight, {},
         {pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong}},
        {Source::Haoma, Kind::Reply, wire::kWelcome, {}, View::StatusTab, {},
         {pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong, pong}},
    });
    ExpectFailure(kLinksFit, rows, {QStringLiteral("send"), QStringLiteral("ping")});
}

void EventsMapTest::UnlinkedReplyIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Request, wire::kSendText, {}, {}, {{Source::Haoma, wire::kTextSent}}, {}},
        {Source::Haoma, Kind::Reply, wire::kTextSent, {}, View::Timeline, {}, {}},
        {Source::Haoma, Kind::Reply, wire::kEditSent, {}, View::Timeline, {}, {}},
        {Source::Keeper, Kind::Request, em::keeper::kIdle, {}, {},
         {{Source::Keeper, em::keeper::kIdle}}, {}},
        {Source::Haoma, Kind::Reply, em::keeper::kIdle, {}, View::Cover, {}, {}},
    });
    ExpectFailure(kRepliesAreLinked, rows, {QStringLiteral("edit_sent"), QStringLiteral("idle")});
}

void EventsMapTest::ErrorRepliesNeedNoLink() {
    const auto rows = std::to_array<Row>({
        {Source::Haoma, Kind::Reply, wire::kError, {}, {}, {}, {}},
        {Source::Keeper, Kind::Reply, em::keeper::kErrorReply, {}, {}, {}, {}},
        {Source::Disk, Kind::Reply, em::disk::kErrorReply, {}, {}, {}, {}},
    });
    bool ok = false;
    const QStringList names = Failures(kRepliesAreLinked, rows, ok);
    QVERIFY(ok);
    QVERIFY(names.isEmpty());
}

void EventsMapTest::MissingNamedEventIsCaught() {
    bool ok = true;
    const QStringList names = Failures(kNamedEventsHaveRows, kNoRows, ok);
    QVERIFY(!ok);
    QVERIFY(names.contains(QStringLiteral("check_pin")));
    QVERIFY(names.contains(QStringLiteral("mode_changed")));
    QVERIFY(names.contains(QStringLiteral("error")));
    QVERIFY(names.contains(QStringLiteral("triple_escape")));
    QVERIFY(names.contains(QStringLiteral("save_settings")));
    QVERIFY(names.contains(QStringLiteral("notes_scan_timer")));
    QVERIFY(names.contains(QStringLiteral("write_back")));
    const auto onlyRequest = std::to_array<Row>({
        {Source::Disk, Kind::Request, em::disk::kScan, {}, {}, {}, {}},
    });
    QVERIFY(Reports(kNamedEventsHaveRows, onlyRequest, QStringLiteral("scan")));
}

void EventsMapTest::UnknownNameIsCaught() {
    const auto rows = std::to_array<Row>({
        {Source::Person, Kind::Action, "no_such_action", {}, View::Timeline, {}, {}},
        {Source::Keeper, Kind::Request, "no_such_verb", {}, {}, {}, {}},
        {Source::System, Kind::Action, "no_such_event", {}, View::Cover, {}, {}},
        {Source::Haoma, Kind::Push, "no_such_frame", {}, View::Cover, {}, {}},
        {Source::Disk, Kind::Request, "no_such_request", {}, {}, {}, {}},
    });
    ExpectFailure(kRowsNameKnownEvents, rows,
                  {QStringLiteral("no_such_action"), QStringLiteral("no_such_verb"),
                   QStringLiteral("no_such_event"), QStringLiteral("no_such_request")});
}

}  

QTEST_MAIN(EventsMapTest)
#include "events_map_test.moc"
