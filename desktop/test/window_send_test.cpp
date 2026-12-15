
#include <QAbstractItemDelegate>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QListView>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStyleOptionViewItem>
#include <QTextDocument>
#include <QToolButton>

#include <cstdint>
#include <cstdlib>
#include <string_view>

#include "src/core/timeline.h"
#include "src/ui/messenger/chat_list.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowSendTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void EnterSendsTheTextAndClearsTheField();
    void ShiftEnterPutsANewLine();
    void KeypadEnterSends();
    void SendArrowSends();
    void BlankTextSendsNothing();
    void DraftStaysWithItsChat();
    void SendBringsTheViewToTheBottom();
    void FailedTextSaysWhyUnderItsBubble();
    void TextSentIsNoNewRowUpTheView();
    void RowBeforeTextSentIsNoNewRowUpTheView();
    void OtherDevicesRowWhileTextOutIsNews();
    void UndoNeverBringsAnotherChatsText();
    void DraftMarksTheChatRow();
};

namespace {

em::ChatView& View(NotesWindow& r) { return *r.window.findChild<em::ChatView*>(); }
QPlainTextEdit& Text(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}
QToolButton& Arrow(NotesWindow& r) {
    return *r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeSend"));
}
QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
const em::TimelineModel& Model(NotesWindow& r) {
    return *qobject_cast<const em::TimelineModel*>(Timeline(r).model());
}

bool OpenAliceConnected(NotesWindow& r) {
    SearchConnected(r);
    return OpenAlice(r);
}

QList<QJsonObject> SentTexts(NotesWindow& r) {
    QList<QJsonObject> sent;
    for (const QJsonObject& frame : r.core.outbox.haoma) {
        if (frame.value(QStringLiteral("type")).toString() == nr::Word(haoma::wire::kSendText)) {
            sent.append(frame);
        }
    }
    return sent;
}

QString PayloadText(const QJsonObject& frame) {
    return frame.value(QStringLiteral("payload")).toObject().value(QStringLiteral("text")).toString();
}

constexpr std::uint64_t kStubSerials = 900;

QList<em::PendingText> MyPending(NotesWindow& r) {
    QList<em::PendingText> texts;
    for (const em::PendingText& text : r.core.store.timeline.chats.value(kStubChatId).pending) {
        if (text.serial < kStubSerials) {
            texts.append(text);
        }
    }
    return texts;
}

void Type(NotesWindow& r, const QString& text) {
    Text(r).setFocus();
    QTest::keyClicks(&Text(r), text);
}

void Reply(NotesWindow& r, std::string_view type, const QString& id, const QJsonObject& payload) {
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(type)},
                            {QStringLiteral("id"), id},
                            {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

QJsonObject WireText(const char* msgId, const char* direction, const char* text) {
    constexpr int kFirstRecvSeq = 10000;
    static int recvSeq = kFirstRecvSeq;
    return {{QStringLiteral("recv_seq"), ++recvSeq},
            {QStringLiteral("chat_id"), kStubChatId},
            {QStringLiteral("direction"), QString::fromUtf8(direction)},
            {QStringLiteral("kind"), QStringLiteral("text")},
            {QStringLiteral("display_ts"), QDateTime::currentSecsSinceEpoch()},
            {QStringLiteral("msg_id"), QString::fromUtf8(msgId)},
            {QStringLiteral("delivery_state"), QStringLiteral("sent")},
            {QStringLiteral("body"), QJsonObject{{QStringLiteral("text"), QString::fromUtf8(text)}}}};
}

}  

void WindowSendTest::EnterSendsTheTextAndClearsTheField() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("  On the train.  "));
    QCOMPARE(r.core.store.drafts.messages.value(kStubChatId), QStringLiteral("  On the train.  "));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    const QList<QJsonObject> sent = SentTexts(r);
    QCOMPARE(sent.size(), 1);
    const QJsonObject payload = sent.at(0).value(QStringLiteral("payload")).toObject();
    QCOMPARE(payload.value(QStringLiteral("peer_id")).toString(), QStringLiteral("p-alice"));
    QCOMPARE(payload.value(QStringLiteral("text")).toString(), QStringLiteral("On the train."));
    QVERIFY(Text(r).toPlainText().isEmpty());
    QVERIFY(!r.core.store.drafts.messages.contains(kStubChatId));
    const QList<em::PendingText> texts = MyPending(r);
    QCOMPARE(texts.size(), 1);
    QCOMPARE(texts.at(0).requestId, sent.at(0).value(QStringLiteral("id")).toString());
    QCOMPARE(texts.at(0).text, QStringLiteral("On the train."));
    QVERIFY(texts.at(0).failReason.isEmpty());
    QCOMPARE(Model(r).At(Model(r).rowCount() - 1).body.value(QStringLiteral("text")).toString(),
             QStringLiteral("On the train."));
}

void WindowSendTest::ShiftEnterPutsANewLine() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("one"));
    QTest::keyClick(&Text(r), Qt::Key_Return, Qt::ShiftModifier);
    QTest::keyClicks(&Text(r), QStringLiteral("two"));
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("one\ntwo"));
    QCOMPARE(Text(r).document()->blockCount(), 2);
    QVERIFY(SentTexts(r).isEmpty());
    QTest::keyClick(&Text(r), Qt::Key_Return);
    QCOMPARE(SentTexts(r).size(), 1);
    QCOMPARE(PayloadText(SentTexts(r).at(0)), QStringLiteral("one\ntwo"));
}

void WindowSendTest::KeypadEnterSends() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("keypad"));
    QTest::keyClick(&Text(r), Qt::Key_Enter, Qt::KeypadModifier);
    QCOMPARE(SentTexts(r).size(), 1);
    QCOMPARE(PayloadText(SentTexts(r).at(0)), QStringLiteral("keypad"));
    QVERIFY(Text(r).toPlainText().isEmpty());
}

void WindowSendTest::SendArrowSends() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    QTest::mouseClick(&Arrow(r), Qt::LeftButton);
    QVERIFY(SentTexts(r).isEmpty());
    Type(r, QStringLiteral("by the arrow"));
    QTest::mouseClick(&Arrow(r), Qt::LeftButton);
    QCOMPARE(SentTexts(r).size(), 1);
    QCOMPARE(PayloadText(SentTexts(r).at(0)), QStringLiteral("by the arrow"));
    QVERIFY(Text(r).toPlainText().isEmpty());
    QCOMPARE(Arrow(r).toolTip(), QStringLiteral("Attach file"));
}

void WindowSendTest::BlankTextSendsNothing() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("   "));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    QVERIFY(SentTexts(r).isEmpty());
    QVERIFY(MyPending(r).isEmpty());
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("   "));
}

void WindowSendTest::DraftStaysWithItsChat() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("for Alice"));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QVERIFY(Text(r).toPlainText().isEmpty());
    Type(r, QStringLiteral("for Bob"));
    QVERIFY(ClickChat(r, kStubChatName));
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("for Alice"));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("for Bob"));
    QCOMPARE(r.core.store.drafts.messages.value(kStubChatId), QStringLiteral("for Alice"));
    QCOMPARE(r.core.store.drafts.messages.value(QStringLiteral("c-bob")), QStringLiteral("for Bob"));
    Text(r).selectAll();
    QTest::keyClick(&Text(r), Qt::Key_Delete);
    QVERIFY(!r.core.store.drafts.messages.contains(QStringLiteral("c-bob")));
    QVERIFY(SentTexts(r).isEmpty());
}

void WindowSendTest::SendBringsTheViewToTheBottom() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Timeline(r).scrollToTop();
    QVERIFY(!View(r).NearBottom());
    Type(r, QStringLiteral("down we go"));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    QApplication::processEvents();
    QVERIFY(View(r).NearBottom());
    QCOMPARE(Timeline(r).verticalScrollBar()->value(), Timeline(r).verticalScrollBar()->maximum());
    QVERIFY(!View(r).Unseen());
}

void WindowSendTest::FailedTextSaysWhyUnderItsBubble() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Type(r, QStringLiteral("Did this go?"));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    QVERIFY(SentTexts(r).isEmpty());
    QCOMPARE(MyPending(r).size(), 1);
    QCOMPARE(MyPending(r).at(0).failReason, em::kNotConnected);
    const int last = Model(r).rowCount() - 1;
    QCOMPARE(Model(r).FailedLineAt(last), QStringLiteral("Failed: not connected to haoma"));
    QCOMPARE(Model(r).At(last).deliveryState, QStringLiteral("failed"));
    QVERIFY(Model(r).FailedLineAt(0).isEmpty());
    const QAbstractItemDelegate& delegate = *Timeline(r).itemDelegate();
    QStyleOptionViewItem option;
    option.initFrom(&Timeline(r));
    const int failedHeight = delegate.sizeHint(option, Model(r).index(last)).height();
    int pendingRow = -1;
    for (int row = 0; row < Model(r).rowCount(); ++row) {
        if (Model(r).At(row).deliveryState == QStringLiteral("pending")) {
            pendingRow = row;
        }
    }
    QVERIFY(pendingRow >= 0);
    QVERIFY(failedHeight > delegate.sizeHint(option, Model(r).index(pendingRow)).height());
}

void WindowSendTest::TextSentIsNoNewRowUpTheView() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("mine"));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    QCOMPARE(SentTexts(r).size(), 1);
    const QString id = SentTexts(r).at(0).value(QStringLiteral("id")).toString();
    Timeline(r).scrollToTop();
    QVERIFY(!View(r).Unseen());

    Reply(r, haoma::wire::kTextSent, id, {{QStringLiteral("msg_id"), QStringLiteral("m-mine")}});
    QCOMPARE(MyPending(r).size(), 1);
    QCOMPARE(MyPending(r).at(0).msgId, QStringLiteral("m-mine"));
    QVERIFY(!View(r).Unseen());
    const QString serialKey = QStringLiteral("pending:%1").arg(MyPending(r).at(0).serial);
    QCOMPARE(Model(r).KeyNow(serialKey), em::TimelineModel::MsgKey(QStringLiteral("m-mine")));

    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), WireText("m-mine", "out", "mine")}});
    QVERIFY(MyPending(r).isEmpty());
    QVERIFY(!View(r).Unseen());

    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), WireText("m-theirs", "in", "theirs")}});
    QVERIFY(View(r).Unseen());
}

void WindowSendTest::RowBeforeTextSentIsNoNewRowUpTheView() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("mine"));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    const QString id = SentTexts(r).at(0).value(QStringLiteral("id")).toString();
    Timeline(r).scrollToTop();
    QVERIFY(!View(r).Unseen());

    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), WireText("m-first", "out", "mine")}});
    QCOMPARE(MyPending(r).size(), 1);
    QVERIFY(!View(r).Unseen());
    Reply(r, haoma::wire::kTextSent, id, {{QStringLiteral("msg_id"), QStringLiteral("m-first")}});
    QVERIFY(MyPending(r).isEmpty());
    QVERIFY(!View(r).Unseen());

    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), WireText("m-later", "in", "theirs")}});
    QVERIFY(View(r).Unseen());
}

void WindowSendTest::OtherDevicesRowWhileTextOutIsNews() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("mine"));
    QTest::keyClick(&Text(r), Qt::Key_Return);
    Timeline(r).scrollToTop();
    QVERIFY(!View(r).Unseen());
    PushHaoma(r, haoma::wire::kTimelineEvent,
              {{QStringLiteral("event"), WireText("m-phone", "out", "from my phone")}});
    QCOMPARE(MyPending(r).size(), 1);
    QVERIFY(View(r).Unseen());
}

void WindowSendTest::UndoNeverBringsAnotherChatsText() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    Type(r, QStringLiteral("meet at 5"));
    Text(r).selectAll();
    QTest::keyClick(&Text(r), Qt::Key_Delete);
    QVERIFY(Text(r).toPlainText().isEmpty());
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    Text(r).setFocus();
    QTest::keyClick(&Text(r), Qt::Key_Z, Qt::ControlModifier);
    QVERIFY(Text(r).toPlainText().isEmpty());
    QVERIFY(!r.core.store.drafts.messages.contains(QStringLiteral("c-bob")));
}

void WindowSendTest::DraftMarksTheChatRow() {
    NotesWindow r;
    QVERIFY(OpenAliceConnected(r));
    auto* model = r.window.findChild<em::ChatListModel*>();
    QVERIFY(model != nullptr);
    const auto rowOf = [model](const QString& chatId) {
        for (int row = 0; row < model->rowCount(); ++row) {
            if (model->At(row).chatId == chatId) {
                return row;
            }
        }
        return -1;
    };
    const int alice = rowOf(kStubChatId);
    QVERIFY(alice >= 0);
    QVERIFY(!model->HasDraft(alice));
    QVERIFY(model->HasDraft(rowOf(QStringLiteral("c-carol"))));
    QSignalSpy drawn(model, &QAbstractItemModel::dataChanged);
    const auto drawnAlice = [&drawn, model, alice] {
        int count = 0;
        for (const QList<QVariant>& args : drawn) {
            if (args.at(0).toModelIndex() == model->index(alice)) {
                ++count;
            }
        }
        drawn.clear();
        return count;
    };
    Type(r, QStringLiteral("a"));
    QVERIFY(model->HasDraft(alice));
    QCOMPARE(drawnAlice(), 1);
    QTest::keyClicks(&Text(r), QStringLiteral("bc"));
    QCOMPARE(drawnAlice(), 0);
    QTest::keyClick(&Text(r), Qt::Key_Return);
    QVERIFY(!model->HasDraft(rowOf(kStubChatId)));
    QCOMPARE(drawnAlice(), 1);
}

namespace {
const Area kArea{&MakeArea<WindowSendTest>};
}  

}  

#include "window_send_test.moc"
