
#include <QtTest/QtTest>

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QStringList>

#include <cstdint>

#include "src/core/bubble_text.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace bubble = haoma::desktop::bubble;
using em::TimelineRow;

constexpr QLatin1StringView kChat{"c1"};
constexpr QLatin1StringView kPeer{"p1"};
constexpr std::int64_t kLater = 20;
constexpr std::int64_t kLatest = 30;

TimelineRow In(const QString& msgId, std::uint64_t recvSeq) {
    TimelineRow row;
    row.chatId = kChat;
    row.direction = QStringLiteral("in");
    row.kind = QStringLiteral("text");
    row.msgId = msgId;
    row.recvSeq = recvSeq;
    row.displayTs = 1;
    row.body = QJsonObject{{QStringLiteral("text"), QStringLiteral("hi")}};
    return row;
}

TimelineRow Out(const QString& msgId, std::uint64_t recvSeq) {
    TimelineRow row = In(msgId, recvSeq);
    row.direction = QStringLiteral("out");
    return row;
}

TimelineRow ReactionRow(std::uint64_t recvSeq) {
    TimelineRow row = In(QStringLiteral("r%1").arg(recvSeq), recvSeq);
    row.kind = QStringLiteral("reaction");
    return row;
}

em::PendingText Pending(const QString& requestId) {
    return em::PendingText{requestId, kChat, QStringLiteral("hello"), 1, {}, {}};
}

}  

class BubbleTextTest : public QObject {
    Q_OBJECT

   private slots:
    void BubbleLookOfEachRow();
    void BubbleNoticeWords();
    void BubblePendingTextIsAnOutboundText();
    void BubbleEmptyTextSaysSo();
    void BubbleTimeOfDayIsLocalHoursAndMinutes();
    void BubbleHumanBytesMatchesThePhone();
    void BubbleFileStripWordsAndTone();
    void BubbleGlyphOfEachTextState();
    void BubbleGlyphOfEachFileState();
    void BubbleGlyphMirroredTakesPurpleOnMySideOnly();
    void BubbleSystemLineTimerChange();
    void BubbleSystemLineCallSummary();
    void BubbleSystemLineOnionRotation();
    void BubbleSystemLineOtherKinds();
    void BubblePillsOneEmojiEachInTheOrderChosen();
};

namespace {

QString ToneName(bubble::Tone tone) {
    switch (tone) {
        case bubble::Tone::Plain:
            return QStringLiteral("plain");
        case bubble::Tone::Dim:
            return QStringLiteral("dim");
        case bubble::Tone::Accent:
            return QStringLiteral("accent");
        case bubble::Tone::Good:
            return QStringLiteral("good");
        case bubble::Tone::Purple:
            return QStringLiteral("purple");
        case bubble::Tone::Bad:
            return QStringLiteral("bad");
    }
    return {};
}

QString GlyphOf(const TimelineRow& row) {
    QStringList pieces;
    for (const bubble::GlyphPiece& piece : bubble::DeliveryGlyph(row)) {
        pieces.append(piece.text + QLatin1Char(' ') + ToneName(piece.tone));
    }
    return pieces.join(QStringLiteral(", "));
}

constexpr qint64 kSize = 2048;

TimelineRow OutIn(const QString& state) {
    TimelineRow row = Out(QStringLiteral("m"), 1);
    row.deliveryState = state;
    return row;
}

TimelineRow FileRow(const QJsonObject& body) {
    TimelineRow row = In(QStringLiteral("f"), 1);
    row.kind = QStringLiteral("file");
    row.body = body;
    return row;
}

TimelineRow SystemRow(const QString& kind, const QString& direction, const QJsonObject& body) {
    TimelineRow row = In(QString(), 1);
    row.kind = kind;
    row.direction = direction;
    row.displayTs = 0;
    row.body = body;
    return row;
}

}  

void BubbleTextTest::BubbleLookOfEachRow() {
    TimelineRow text = In(QStringLiteral("m"), 1);
    QCOMPARE(bubble::LookOf(text), bubble::Look::Text);
    TimelineRow file = FileRow({});
    QCOMPARE(bubble::LookOf(file), bubble::Look::File);
    QCOMPARE(bubble::LookOf(ReactionRow(2)), bubble::Look::None);
    QCOMPARE(bubble::LookOf(SystemRow(QStringLiteral("timer_change"), QStringLiteral("in"), {})), bubble::Look::System);
    QCOMPARE(bubble::LookOf(SystemRow(QStringLiteral("invitation"), QStringLiteral("in"), {})), bubble::Look::System);
    text.decryptFailed = true;
    QCOMPARE(bubble::LookOf(text), bubble::Look::DecryptFailed);
    text.failReason = QStringLiteral("version_mismatch");
    QCOMPARE(bubble::LookOf(text), bubble::Look::PeerTooOld);
    text.deletedAt = kLater;
    QCOMPARE(bubble::LookOf(text), bubble::Look::Deleted);
    file.deletedAt = kLater;
    QCOMPARE(bubble::LookOf(file), bubble::Look::Deleted);
}

void BubbleTextTest::BubbleNoticeWords() {
    const TimelineRow text = In(QStringLiteral("m"), 1);
    QCOMPARE(bubble::NoticeText(bubble::Look::Deleted, text), QStringLiteral("[message deleted]"));
    QCOMPARE(bubble::NoticeText(bubble::Look::Deleted, FileRow({})), QStringLiteral("[file deleted]"));
    QCOMPARE(bubble::NoticeText(bubble::Look::DecryptFailed, text), QStringLiteral("[decrypt failed]"));
    QCOMPARE(bubble::NoticeText(bubble::Look::PeerTooOld, text), QStringLiteral("peer too old, please upgrade"));
    QVERIFY(bubble::NoticeText(bubble::Look::Text, text).isEmpty());
}

void BubbleTextTest::BubblePendingTextIsAnOutboundText() {
    em::PendingText text = Pending(QStringLiteral("h-1"));
    text.msgId = QStringLiteral("m");
    TimelineRow row = bubble::RowOfPending(text);
    QCOMPARE(row.chatId, kChat);
    QCOMPARE(row.direction, QStringLiteral("out"));
    QCOMPARE(row.kind, QStringLiteral("text"));
    QCOMPARE(row.displayTs, std::int64_t{1});
    QCOMPARE(row.msgId, QStringLiteral("m"));
    QCOMPARE(row.deliveryState, QStringLiteral("pending"));
    QCOMPARE(bubble::BodyText(row), QStringLiteral("hello"));
    QCOMPARE(GlyphOf(row), QStringLiteral("✓ dim"));
    QVERIFY(bubble::FailedLine(text).isEmpty());
    text.failReason = QStringLiteral("could not send");
    row = bubble::RowOfPending(text);
    QCOMPARE(row.deliveryState, QStringLiteral("failed"));
    QCOMPARE(GlyphOf(row), QStringLiteral("✗ bad"));
    QCOMPARE(bubble::FailedLine(text), QStringLiteral("Failed: could not send"));
}

void BubbleTextTest::BubbleEmptyTextSaysSo() {
    TimelineRow row = In(QStringLiteral("m"), 1);
    row.body = {};
    QCOMPARE(bubble::BodyText(row), QStringLiteral("(empty)"));
}

void BubbleTextTest::BubbleTimeOfDayIsLocalHoursAndMinutes() {
    QVERIFY(bubble::TimeOfDay(0).isEmpty());
    QVERIFY(bubble::TimeOfDay(-1).isEmpty());
    const QDateTime at(QDate(2026, 11, 17), QTime(9, 5));
    QCOMPARE(bubble::TimeOfDay(at.toSecsSinceEpoch()), QStringLiteral("09:05"));
}

void BubbleTextTest::BubbleHumanBytesMatchesThePhone() {
    constexpr qint64 kKb = 1024;
    QCOMPARE(bubble::HumanBytes(0), QStringLiteral("0 B"));
    QCOMPARE(bubble::HumanBytes(kKb - 1), QStringLiteral("1023 B"));
    QCOMPARE(bubble::HumanBytes(kKb), QStringLiteral("1.0 KB"));
    QCOMPARE(bubble::HumanBytes(kKb + (kKb / 2)), QStringLiteral("1.5 KB"));
    QCOMPARE(bubble::HumanBytes(10 * kKb), QStringLiteral("10 KB"));
    QCOMPARE(bubble::HumanBytes((10 * kKb) + (kKb - 1)), QStringLiteral("10 KB"));
    QCOMPARE(bubble::HumanBytes(5 * kKb * kKb), QStringLiteral("5.0 MB"));
    QCOMPARE(bubble::HumanBytes(3 * kKb * kKb * kKb * kKb), QStringLiteral("3072 GB"));
}

void BubbleTextTest::BubbleFileStripWordsAndTone() {
    const auto strip = [](const QString& state, qint64 received) {
        return bubble::FileStripOf(FileRow({{QStringLiteral("name"), QStringLiteral("a.pdf")},
                                            {QStringLiteral("size"), kSize},
                                            {QStringLiteral("mime"), QStringLiteral("application/pdf")},
                                            {QStringLiteral("state"), state},
                                            {QStringLiteral("bytes_received"), received}}));
    };
    bubble::FileStrip ready = strip(QStringLiteral("ready"), 0);
    QCOMPARE(ready.name, QStringLiteral("a.pdf"));
    QCOMPARE(ready.details, QStringLiteral("2.0 KB · application/pdf · ready"));
    QCOMPARE(ready.tone, bubble::Tone::Dim);
    QCOMPARE(strip(QStringLiteral("downloading"), kSize / 4).details,
             QStringLiteral("2.0 KB · application/pdf · downloading 25%"));
    QCOMPARE(strip(QStringLiteral("downloading"), 0).details, QStringLiteral("2.0 KB · application/pdf · downloading"));
    QCOMPARE(strip(QStringLiteral("downloading"), kSize + 1).details,
             QStringLiteral("2.0 KB · application/pdf · downloading"));
    QCOMPARE(strip(QStringLiteral("downloading"), 0).tone, bubble::Tone::Accent);
    QCOMPARE(strip(QStringLiteral("awaiting_key"), 0).details, QStringLiteral("2.0 KB · application/pdf · awaiting key"));
    QCOMPARE(strip(QStringLiteral("awaiting_key"), 0).tone, bubble::Tone::Accent);
    QCOMPARE(strip(QStringLiteral("pending"), 0).tone, bubble::Tone::Accent);
    QCOMPARE(strip(QStringLiteral("failed_transient"), 0).details,
             QStringLiteral("2.0 KB · application/pdf · failed (transient)"));
    QCOMPARE(strip(QStringLiteral("failed_transient"), 0).tone, bubble::Tone::Bad);
    QCOMPARE(strip(QStringLiteral("failed_permanent"), 0).details, QStringLiteral("2.0 KB · application/pdf · failed"));
    QCOMPARE(strip(QStringLiteral("failed_permanent"), 0).tone, bubble::Tone::Bad);
    QCOMPARE(strip(QStringLiteral("expired"), 0).details, QStringLiteral("2.0 KB · application/pdf · expired"));
    QCOMPARE(strip(QStringLiteral("expired"), 0).tone, bubble::Tone::Bad);
    const bubble::FileStrip bare = bubble::FileStripOf(FileRow({}));
    QCOMPARE(bare.name, QStringLiteral("(unnamed)"));
    QVERIFY(bare.details.isEmpty());
    QCOMPARE(bare.tone, bubble::Tone::Dim);
}

void BubbleTextTest::BubbleGlyphOfEachTextState() {
    QCOMPARE(GlyphOf(OutIn(QString())), QStringLiteral("✓ dim"));
    QCOMPARE(GlyphOf(OutIn(QStringLiteral("pending"))), QStringLiteral("✓ dim"));
    QCOMPARE(GlyphOf(OutIn(QStringLiteral("enqueued"))), QStringLiteral("✓ dim"));
    QCOMPARE(GlyphOf(OutIn(QStringLiteral("sent"))), QStringLiteral("✓ good"));
    QCOMPARE(GlyphOf(OutIn(QStringLiteral("delivered"))), QStringLiteral("✓ good"));
    QCOMPARE(GlyphOf(OutIn(QStringLiteral("read"))), QStringLiteral("✓ good, ✓ good"));
    QCOMPARE(GlyphOf(OutIn(QStringLiteral("failed"))), QStringLiteral("✗ bad"));
    TimelineRow in = In(QStringLiteral("m"), 1);
    in.deliveryState = QStringLiteral("read");
    QVERIFY(GlyphOf(in).isEmpty());
    QVERIFY(GlyphOf(OutIn(QStringLiteral("downloading"))).isEmpty());
    QVERIFY(GlyphOf(SystemRow(QStringLiteral("timer_change"), QStringLiteral("out"), {})).isEmpty());
}

void BubbleTextTest::BubbleGlyphOfEachFileState() {
    const auto file = [](const QString& state) {
        TimelineRow row = OutIn(state);
        row.kind = QStringLiteral("file");
        return row;
    };
    QCOMPARE(GlyphOf(file(QString())), QStringLiteral("… dim"));
    QCOMPARE(GlyphOf(file(QStringLiteral("enqueued"))), QStringLiteral("… dim"));
    QCOMPARE(GlyphOf(file(QStringLiteral("sent"))), QStringLiteral("✓ dim"));
    QCOMPARE(GlyphOf(file(QStringLiteral("delivered"))), QStringLiteral("✓ good"));
    QCOMPARE(GlyphOf(file(QStringLiteral("read"))), QStringLiteral("✓ good, ✓ good"));
    QCOMPARE(GlyphOf(file(QStringLiteral("failed"))), QStringLiteral("✗ bad"));
}

void BubbleTextTest::BubbleGlyphMirroredTakesPurpleOnMySideOnly() {
    const auto mirrored = [](const QString& state) {
        TimelineRow row = OutIn(state);
        row.mirroredFromSibling = true;
        return row;
    };
    QCOMPARE(GlyphOf(mirrored(QStringLiteral("delivered"))), QStringLiteral("✓ purple"));
    QCOMPARE(GlyphOf(mirrored(QStringLiteral("read"))), QStringLiteral("✓ purple, ✓ good"));
    QCOMPARE(GlyphOf(mirrored(QStringLiteral("enqueued"))), QStringLiteral("✓ dim"));
    QCOMPARE(GlyphOf(mirrored(QStringLiteral("failed"))), QStringLiteral("✗ bad"));
}

void BubbleTextTest::BubbleSystemLineTimerChange() {
    const QString kind = QStringLiteral("timer_change");
    constexpr qint64 kMinute = 60;
    bubble::SystemLine line =
        bubble::SystemLineOf(SystemRow(kind, QStringLiteral("out"), {{QStringLiteral("to"), kMinute}}));
    QCOMPARE(line.text, QStringLiteral("* retention → 60s"));
    QCOMPARE(line.tone, bubble::Tone::Dim);
    QCOMPARE(line.side, bubble::Side::Centre);
    line = bubble::SystemLineOf(SystemRow(kind, QStringLiteral("in"), {{QStringLiteral("to"), 0}}));
    QCOMPARE(line.text, QStringLiteral("* retention → off"));
    TimelineRow timed = SystemRow(kind, QStringLiteral("in"), {{QStringLiteral("to"), 0}});
    const QDateTime at(QDate(2026, 11, 17), QTime(9, 5));
    timed.displayTs = at.toSecsSinceEpoch();
    QCOMPARE(bubble::SystemLineOf(timed).text, QStringLiteral("* 09:05 retention → off"));
}

void BubbleTextTest::BubbleSystemLineCallSummary() {
    const auto call = [](const QString& direction, const QJsonObject& body) {
        return bubble::SystemLineOf(SystemRow(QStringLiteral("call_summary"), direction, body));
    };
    const QString in = QStringLiteral("in");
    const QString out = QStringLiteral("out");
    const QString outcome = QStringLiteral("outcome");
    constexpr qint64 kSeconds = 75;
    bubble::SystemLine line = call(out, {{QStringLiteral("direction"), out},
                                         {outcome, QStringLiteral("completed")},
                                         {QStringLiteral("duration_seconds"), kSeconds}});
    QCOMPARE(line.text, QStringLiteral("* ↑ audio · 1m15s"));
    QCOMPARE(line.tone, bubble::Tone::Good);
    QCOMPARE(line.side, bubble::Side::Mine);
    line = call(in, {{QStringLiteral("direction"), in},
                     {outcome, QStringLiteral("missed")},
                     {QStringLiteral("modalities"), QJsonArray{QStringLiteral("audio"), QStringLiteral("video")}}});
    QCOMPARE(line.text, QStringLiteral("* ↓ video · missed"));
    QCOMPARE(line.tone, bubble::Tone::Bad);
    QCOMPARE(line.side, bubble::Side::Theirs);
    line = call(out, {{outcome, QStringLiteral("failed")}, {QStringLiteral("fail_reason"), QStringLiteral("no_answer")}});
    QCOMPARE(line.text, QStringLiteral("* ↑ audio · no answer"));
    QCOMPARE(line.tone, bubble::Tone::Dim);
    QCOMPARE(call(out, {{outcome, QStringLiteral("failed")}}).text, QStringLiteral("* ↑ audio · failed"));
    QCOMPARE(call(out, {{outcome, QStringLiteral("rejected")}}).text, QStringLiteral("* ↑ audio · declined"));
    line = call(in, {{outcome, QStringLiteral("answered_elsewhere")}});
    QCOMPARE(line.text, QStringLiteral("* ↑ audio · answered on another device"));
    QCOMPARE(line.tone, bubble::Tone::Good);
    constexpr qint64 kLong = 3723;
    QCOMPARE(call(out, {{outcome, QStringLiteral("completed")}, {QStringLiteral("duration_seconds"), kLong}}).text,
             QStringLiteral("* ↑ audio · 1h2m3s"));
    QCOMPARE(call(out, {{outcome, QStringLiteral("completed")}}).text, QStringLiteral("* ↑ audio · 0s"));
    QCOMPARE(call(out, {{outcome, QStringLiteral("new")}}).text, QStringLiteral("* ↑ audio"));
}

void BubbleTextTest::BubbleSystemLineOnionRotation() {
    const auto rotation = [](const QString& direction, const QJsonObject& body) {
        return bubble::SystemLineOf(SystemRow(QStringLiteral("onion_rotation"), direction, body));
    };
    const QString stage = QStringLiteral("stage");
    bubble::SystemLine line = rotation(QStringLiteral("out"), {{stage, QStringLiteral("started")}});
    QCOMPARE(line.text, QStringLiteral("* ↑ rotating our Tor address"));
    QCOMPARE(line.tone, bubble::Tone::Purple);
    QCOMPARE(line.side, bubble::Side::Mine);
    line = rotation(QStringLiteral("in"), {{stage, QStringLiteral("succeeded")}});
    QCOMPARE(line.text, QStringLiteral("* ↓ they rotated their Tor address"));
    QCOMPARE(line.side, bubble::Side::Theirs);
    QCOMPARE(rotation(QStringLiteral("in"), {{stage, QStringLiteral("started")}}).text,
             QStringLiteral("* ↓ they're rotating their Tor address"));
    QCOMPARE(rotation(QStringLiteral("out"), {{stage, QStringLiteral("succeeded")}}).text,
             QStringLiteral("* ↑ rotated our Tor address"));
    line = rotation(QStringLiteral("out"), {{stage, QStringLiteral("failed")}});
    QCOMPARE(line.text, QStringLiteral("* ↑ rotation failed: unknown"));
    QCOMPARE(line.tone, bubble::Tone::Accent);
    QCOMPARE(rotation(QStringLiteral("out"), {{stage, QStringLiteral("failed")}, {QStringLiteral("reason"), QStringLiteral("x")}})
                 .text,
             QStringLiteral("* ↑ rotation failed: x"));
    QCOMPARE(rotation(QStringLiteral("out"), {{stage, QStringLiteral("odd")}}).text, QStringLiteral("* ↑ rotation odd"));
}

void BubbleTextTest::BubbleSystemLineOtherKinds() {
    const QJsonObject body{{QStringLiteral("x"), 1}};
    bubble::SystemLine line = bubble::SystemLineOf(SystemRow(QStringLiteral("invitation"), QStringLiteral("out"), body));
    QCOMPARE(line.text, QStringLiteral("* invitation"));
    QCOMPARE(line.side, bubble::Side::Centre);
    QCOMPARE(line.tone, bubble::Tone::Dim);
    TimelineRow bare = SystemRow(QStringLiteral("timer_change"), QStringLiteral("in"), {});
    bare.displayTs = kLater;
    QCOMPARE(bubble::SystemLineOf(bare).text, QStringLiteral("* timer_change"));
}

void BubbleTextTest::BubblePillsOneEmojiEachInTheOrderChosen() {
    em::Reactions reactions;
    const QString target = QStringLiteral("t");
    reactions[target].insert(QStringLiteral("p2"), em::Reaction{QStringLiteral("👍"), kLatest});
    reactions[target].insert(QStringLiteral("p3"), em::Reaction{QStringLiteral("❤"), kLater});
    reactions[target].insert(QString(), em::Reaction{QStringLiteral("👍"), kLatest});
    reactions[target].insert(kPeer, em::Reaction{QStringLiteral("👍"), kLatest});
    const QList<bubble::Pill> pills = bubble::PillsOf(reactions, target);
    QCOMPARE(pills.size(), 2);
    QCOMPARE(pills.at(0).emoji, QStringLiteral("❤"));
    QCOMPARE(pills.at(0).count, 1);
    QVERIFY(!pills.at(0).mine);
    QCOMPARE(pills.at(1).emoji, QStringLiteral("👍"));
    QCOMPARE(pills.at(1).count, 3);
    QVERIFY(pills.at(1).mine);
    QCOMPARE(bubble::PillText(pills.at(0)), QStringLiteral("❤"));
    QCOMPARE(bubble::PillText(pills.at(1)), QStringLiteral("👍 3"));
    QVERIFY(bubble::PillsOf(reactions, QStringLiteral("other")).isEmpty());
}

QTEST_MAIN(BubbleTextTest)
#include "bubble_text_test.moc"
