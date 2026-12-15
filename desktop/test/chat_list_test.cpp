
#include <QtTest/QtTest>

#include <QList>
#include <QString>

#include "src/core/chat_details.h"
#include "src/core/chat_list.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace cl = haoma::desktop::chatlist;
namespace cd = haoma::desktop::chatdetails;

constexpr qint64 kNow = 1'800'000'000;
constexpr qint64 kMinute = 60;
constexpr qint64 kHour = 60 * kMinute;
constexpr qint64 kDay = 24 * kHour;
constexpr qint64 kWeek = 7 * kDay;
constexpr qint64 kMonth = 30 * kDay;
constexpr qint64 kYear = 365 * kDay;

em::ChatEntry Direct(const QString& chatId, const QString& peerId) {
    em::ChatEntry chat;
    chat.chatId = chatId;
    chat.peerId = peerId;
    return chat;
}

em::ChatEntry Group(const QString& chatId) {
    em::ChatEntry chat;
    chat.chatId = chatId;
    chat.kind = em::ChatKind::Group;
    return chat;
}

em::ChatEntry At(const QString& chatId, qint64 at) {
    em::ChatEntry chat = Direct(chatId, {});
    chat.lastActivityAt = at;
    return chat;
}

QStringList Ids(const QList<em::ChatEntry>& rows) {
    QStringList ids;
    for (const em::ChatEntry& chat : rows) {
        ids.append(chat.chatId);
    }
    return ids;
}

}  

class ChatListTest : public QObject {
    Q_OBJECT

   private slots:
    void LabelWinsOverEveryFallback();
    void GroupFallsBackToAliasThenNameThenChatId();
    void DirectFallsBackToPeerIdThenChatId();
    void LabelIsAnIdOnlyWithNoName();
    void RelativeTimeFollowsThePhone_data();
    void RelativeTimeFollowsThePhone();
    void ChattyKnowsThreeStates();
    void SortedPutsNewestFirstAndKeepsTies();
    void RetentionWordFollowsHaomaText_data();
    void RetentionWordFollowsHaomaText();
    void OwnNickTakesTheChatsOwn();
    void RenamedFromOnlyForARenamedPeer();
    void RetentionLabelShowsAnyValue_data();
    void RetentionLabelShowsAnyValue();
    void NickFitsCountsUtf8Bytes();
    void WithoutControlsDropsHaomasControls();
    void SaveArgsTrimsTheNick();
    void ChangedFieldsInThePageOrder();
    void FollowKeepsAnEditAndTakesTheRest();
};

void ChatListTest::LabelWinsOverEveryFallback() {
    em::ChatEntry chat = Group(QStringLiteral("chat-id-0123456789"));
    chat.label = QStringLiteral("Alice");
    chat.groupAlias = QStringLiteral("alias");
    chat.groupName = QStringLiteral("name");
    QCOMPARE(cl::Label(chat), QStringLiteral("Alice"));
    chat.kind = em::ChatKind::Direct;
    chat.peerId = QStringLiteral("peer-id-0123456789");
    QCOMPARE(cl::Label(chat), QStringLiteral("Alice"));
}

void ChatListTest::GroupFallsBackToAliasThenNameThenChatId() {
    em::ChatEntry chat = Group(QStringLiteral("chat-id-0123456789"));
    chat.groupAlias = QStringLiteral("alias");
    chat.groupName = QStringLiteral("name");
    QCOMPARE(cl::Label(chat), QStringLiteral("alias"));
    chat.groupAlias.clear();
    QCOMPARE(cl::Label(chat), QStringLiteral("name"));
    chat.groupName.clear();
    QCOMPARE(cl::Label(chat), QStringLiteral("chat-id-"));
    chat.peerId = QStringLiteral("peer-id-0123456789");
    QCOMPARE(cl::Label(chat), QStringLiteral("chat-id-"));
}

void ChatListTest::DirectFallsBackToPeerIdThenChatId() {
    em::ChatEntry chat = Direct(QStringLiteral("chat-id-0123456789"), QStringLiteral("peer-id-0123456789"));
    chat.groupAlias = QStringLiteral("alias");
    QCOMPARE(cl::Label(chat), QStringLiteral("peer-id-"));
    chat.peerId.clear();
    QCOMPARE(cl::Label(chat), QStringLiteral("chat-id-"));
    chat.chatId = QStringLiteral("short");
    QCOMPARE(cl::Label(chat), QStringLiteral("short"));
}

void ChatListTest::LabelIsAnIdOnlyWithNoName() {
    em::ChatEntry chat = Direct(QStringLiteral("c"), QStringLiteral("p"));
    QVERIFY(cl::LabelIsAnId(chat));
    chat.label = QStringLiteral("Alice");
    QVERIFY(!cl::LabelIsAnId(chat));
    chat.label.clear();
    chat.groupAlias = QStringLiteral("alias");
    QVERIFY(!cl::LabelIsAnId(chat));
    chat.groupAlias.clear();
    chat.groupName = QStringLiteral("name");
    QVERIFY(!cl::LabelIsAnId(chat));
}

void ChatListTest::RelativeTimeFollowsThePhone_data() {
    QTest::addColumn<qint64>("at");
    QTest::addColumn<QString>("shown");
    QTest::newRow("none") << qint64{0} << QStringLiteral("—");
    QTest::newRow("negative") << -kMinute << QStringLiteral("—");
    QTest::newRow("future") << kNow + kHour << QStringLiteral("now");
    QTest::newRow("same second") << kNow << QStringLiteral("now");
    QTest::newRow("59 s") << kNow - (kMinute - 1) << QStringLiteral("now");
    QTest::newRow("60 s") << kNow - kMinute << QStringLiteral("1min");
    QTest::newRow("59 min") << kNow - (kHour - 1) << QStringLiteral("59min");
    QTest::newRow("1 h") << kNow - kHour << QStringLiteral("1h");
    QTest::newRow("23 h") << kNow - (kDay - 1) << QStringLiteral("23h");
    QTest::newRow("1 d") << kNow - kDay << QStringLiteral("1d0h");
    QTest::newRow("1 m") << kNow - kMonth << QStringLiteral("1m0d");
    QTest::newRow("1 y") << kNow - kYear << QStringLiteral("1y0m");
    QTest::newRow("3 d 4 h") << kNow - ((3 * kDay) + (4 * kHour) + kMinute) << QStringLiteral("3d4h");
    QTest::newRow("29 d") << kNow - (kMonth - 1) << QStringLiteral("29d23h");
    QTest::newRow("1 m 7 d") << kNow - (kMonth + kWeek) << QStringLiteral("1m7d");
    QTest::newRow("364 d") << kNow - (kYear - kDay) << QStringLiteral("12m4d");
    QTest::newRow("2 y 3 m") << kNow - ((2 * kYear) + (3 * kMonth) + kDay) << QStringLiteral("2y3m");
}

void ChatListTest::RelativeTimeFollowsThePhone() {
    QFETCH(qint64, at);
    QFETCH(QString, shown);
    QCOMPARE(cl::RelativeTime(kNow, at), shown);
}

void ChatListTest::ChattyKnowsThreeStates() {
    QCOMPARE(cl::ChattyOf(QStringLiteral("available")), cl::Chatty::Available);
    QCOMPARE(cl::ChattyOf(QStringLiteral("away")), cl::Chatty::Away);
    QCOMPARE(cl::ChattyOf(QStringLiteral("busy")), cl::Chatty::Busy);
    QCOMPARE(cl::ChattyOf(QString()), cl::Chatty::None);
    QCOMPARE(cl::ChattyOf(QStringLiteral("dnd")), cl::Chatty::None);
    QCOMPARE(cl::ChattyOf(QStringLiteral("Busy")), cl::Chatty::None);
}

void ChatListTest::SortedPutsNewestFirstAndKeepsTies() {
    const QList<em::ChatEntry> rows = {
        At(QStringLiteral("none1"), 0), At(QStringLiteral("old"), 100),   At(QStringLiteral("tieA"), 300),
        At(QStringLiteral("none2"), 0), At(QStringLiteral("new"), 500),   At(QStringLiteral("tieB"), 300),
    };
    QCOMPARE(Ids(cl::Sorted(rows)), QStringList({QStringLiteral("new"), QStringLiteral("tieA"), QStringLiteral("tieB"),
                                                 QStringLiteral("old"), QStringLiteral("none1"),
                                                 QStringLiteral("none2")}));
}

void ChatListTest::RetentionWordFollowsHaomaText_data() {
    QTest::addColumn<qint64>("seconds");
    QTest::addColumn<QString>("word");
    // NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    QTest::newRow("off") << qint64{0} << QString();
    QTest::newRow("1m") << qint64{60} << QStringLiteral("1m");
    QTest::newRow("10m") << qint64{600} << QStringLiteral("10m");
    QTest::newRow("1h") << qint64{3600} << QStringLiteral("1h");
    QTest::newRow("6h") << qint64{21600} << QStringLiteral("6h");
    QTest::newRow("1d") << qint64{86400} << QStringLiteral("1d");
    QTest::newRow("3d") << qint64{259200} << QStringLiteral("3d");
    QTest::newRow("1w") << qint64{604800} << QStringLiteral("1w");
    QTest::newRow("2w") << qint64{1209600} << QStringLiteral("2w");
    QTest::newRow("4w") << qint64{2419200} << QStringLiteral("4w");
    QTest::newRow("other") << qint64{90} << QStringLiteral("custom");
    // NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
}

void ChatListTest::RetentionWordFollowsHaomaText() {
    QFETCH(qint64, seconds);
    QFETCH(QString, word);
    QCOMPARE(cl::RetentionWord(seconds), word);
}

void ChatListTest::OwnNickTakesTheChatsOwn() {
    em::ChatEntry chat;
    QCOMPARE(cl::OwnNick(chat, QStringLiteral("me")), QStringLiteral("me"));
    chat.nickOverride = QStringLiteral("boss");
    QCOMPARE(cl::OwnNick(chat, QStringLiteral("me")), QStringLiteral("boss"));
}

void ChatListTest::RenamedFromOnlyForARenamedPeer() {
    em::PeerEntry peer;
    peer.nick = QStringLiteral("ally");
    peer.label = QStringLiteral("ally");
    QVERIFY(cl::RenamedFrom(peer).isEmpty());
    peer.alias = QStringLiteral("Alice");
    peer.label = QStringLiteral("Alice");
    QCOMPARE(cl::RenamedFrom(peer), QStringLiteral("ally"));
    peer.alias = QStringLiteral("ally");
    peer.label = QStringLiteral("ally");
    QVERIFY(cl::RenamedFrom(peer).isEmpty());
    peer.alias = QStringLiteral("Alice");
    peer.nick.clear();
    QVERIFY(cl::RenamedFrom(peer).isEmpty());
}

void ChatListTest::RetentionLabelShowsAnyValue_data() {
    QTest::addColumn<qint64>("seconds");
    QTest::addColumn<QString>("label");
    QTest::addColumn<int>("index");
    // NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
    QTest::newRow("off") << qint64{0} << QStringLiteral("Off") << 0;
    QTest::newRow("a minute") << kMinute << QStringLiteral("1m") << 1;
    QTest::newRow("four weeks") << 4 * kWeek << QStringLiteral("4w") << 9;
    QTest::newRow("90 minutes") << 90 * kMinute << QStringLiteral("1h 30m") << -1;
    QTest::newRow("a day and a second") << kDay + 1 << QStringLiteral("1d 1s") << -1;
    QTest::newRow("45 seconds") << qint64{45} << QStringLiteral("45s") << -1;
    QTest::newRow("five weeks") << 5 * kWeek << QStringLiteral("35d") << -1;
    // NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers)
}

void ChatListTest::RetentionLabelShowsAnyValue() {
    QFETCH(qint64, seconds);
    QFETCH(QString, label);
    QFETCH(int, index);
    QCOMPARE(cd::RetentionLabel(seconds), label);
    QCOMPARE(cd::LevelIndex(seconds), index);
}

void ChatListTest::NickFitsCountsUtf8Bytes() {
    QVERIFY(cd::NickFits(QString(32, QLatin1Char('a'))));
    QVERIFY(!cd::NickFits(QString(33, QLatin1Char('a'))));
    QVERIFY(cd::NickFits(QString(16, QChar(0x0436))));
    QVERIFY(!cd::NickFits(QString(17, QChar(0x0436))));
    QVERIFY(cd::NickFits(QString()));
}

void ChatListTest::WithoutControlsDropsHaomasControls() {
    const QString typed = QStringLiteral("a\tb\nc") + QChar(0x7f) + QStringLiteral("d") + QChar(0x1f) +
                          QStringLiteral(" é");
    QCOMPARE(cd::WithoutControls(typed), QStringLiteral("abcd é"));
}

void ChatListTest::SaveArgsTrimsTheNick() {
    const cd::Settings draft{3600, true, false, QStringLiteral("  me  ")};
    QCOMPARE(cd::SaveArgs(QStringLiteral("c1"), draft),
             QJsonObject({{QStringLiteral("chat_id"), QStringLiteral("c1")},
                          {QStringLiteral("retention_ttl"), 3600},
                          {QStringLiteral("disable_read_receipts"), true},
                          {QStringLiteral("notifications_muted"), false},
                          {QStringLiteral("nick_override"), QStringLiteral("me")}}));
}

void ChatListTest::ChangedFieldsInThePageOrder() {
    const cd::Settings saved{0, false, false, QStringLiteral("me")};
    QVERIFY(!cd::Changed({0, false, false, QStringLiteral(" me ")}, saved));
    const cd::Settings draft{60, true, true, QStringLiteral("you")};
    QCOMPARE(cd::ChangedFields(draft, saved),
             QStringList({QLatin1StringView(cd::kNickWord), QLatin1StringView(cd::kRetentionWord),
                          QLatin1StringView(cd::kReceiptsWord), QLatin1StringView(cd::kMuteWord)}));
    QCOMPARE(cd::ChangedFields({0, false, true, QStringLiteral("me")}, saved),
             QStringList({QLatin1StringView(cd::kMuteWord)}));
}

void ChatListTest::FollowKeepsAnEditAndTakesTheRest() {
    const cd::Settings was{0, false, false, QStringLiteral("me")};
    const cd::Settings draft{60, false, false, QStringLiteral("typed")};
    const cd::Settings now{600, true, true, QStringLiteral("other")};
    QCOMPARE(cd::Follow(draft, was, now), cd::Settings({60, true, true, QStringLiteral("typed")}));
    QCOMPARE(cd::Follow(was, was, now), now);
    QCOMPARE(cd::Follow({0, false, false, QStringLiteral("me")}, was, now), now);
    QCOMPARE(cd::Follow({0, false, false, QStringLiteral("me ")}, was, now).nickOverride, QStringLiteral("me "));
}

QTEST_GUILESS_MAIN(ChatListTest)
#include "chat_list_test.moc"
