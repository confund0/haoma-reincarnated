
#include <QAction>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QJsonObject>
#include <QListView>
#include <QMenu>
#include <QPlainTextEdit>
#include <QScreen>
#include <QSignalSpy>
#include <QTextCursor>
#include <QToolButton>

#include <algorithm>
#include <optional>
#include <string_view>

#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/emoji_picker.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowReactTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void MenuOffersReactByRow();
    void PendingTextCannotReact();
    void PickerOpensAtTheBubble();
    void PickerFlipsBelowAHighBubble();
    void ReactPicksSendAndEscClearsTheRow();
    void ClickOutsideClearsTheRow();
    void ReactSendsNothingLate();
    void TombstoneClosesThePicker();
    void ChatChangeAndLockCloseThePicker();
    void BoxPickInsertsOnceAtTheCursor();
    void PillClickSendsItsEmoji();
    void PillOfMyReactionRemovesIt();
    void PushAddsAndRemovesAPill();
};

namespace {

constexpr int kScanStep = 2;
constexpr qint64 kPushSeq = 5000;
constexpr qint64 kSetAt = 100;
constexpr qint64 kRemoveAt = 200;

constexpr QLatin1StringView kBobChatId{"c-bob"};

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
const em::BubbleDelegate& Bubbles(NotesWindow& r) {
    return *qobject_cast<const em::BubbleDelegate*>(Timeline(r).itemDelegate());
}
QPlainTextEdit& Box(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    qsizetype count = 0;
    for (const Sent& sent : r.sent) {
        count += sent.name == nr::Word(action) ? 1 : 0;
    }
    return count;
}

bool OpenStub(NotesWindow& r, const em::ChatTimeline& chat = StubTimeline()) {
    if (!OpenAlice(r, chat)) {
        return false;
    }
    SearchConnected(r);
    r.core.store.timeline.paging[kStubChatId] = em::ChatPaging{};
    r.core.store.timeline.paging[kStubChatId].hasMore = false;
    return true;
}

void FocusOff(NotesWindow& r) { r.window.findChild<QListView*>(QStringLiteral("messengerChats"))->setFocus(); }

int RowOf(NotesWindow& r, const QString& msgId) {
    const auto* model = qobject_cast<const em::TimelineModel*>(Timeline(r).model());
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).msgId == msgId) {
            return row;
        }
    }
    return -1;
}

QRect BubbleOf(NotesWindow& r, const QString& msgId) {
    QListView& list = Timeline(r);
    const int row = RowOf(r, msgId);
    const QModelIndex index = list.model()->index(row, 0);
    list.scrollTo(index, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    return Bubbles(r).BubblePlace(list.font(), row).translated(list.visualRect(index).topLeft());
}

void RightClick(QWidget* widget, const QPoint& pos) {
    QTest::mouseMove(widget->window()->windowHandle(), widget->mapTo(widget->window(), pos));
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, widget->mapToGlobal(pos));
    QApplication::sendEvent(widget, &event);
    QApplication::processEvents();
}

QMenu* ShownBubbleMenu() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* menu = qobject_cast<QMenu*>(widget);
        if (menu != nullptr && menu->isVisible()) {
            return menu->objectName() == QStringLiteral("messengerBubbleMenu") ? menu : nullptr;
        }
    }
    return nullptr;
}

QMenu* MenuOf(NotesWindow& r, const QString& msgId) {
    RightClick(Timeline(r).viewport(), BubbleOf(r, msgId).topLeft() + QPoint(kScanStep, kScanStep));
    return ShownBubbleMenu();
}

bool BackToWindow(NotesWindow& r) {
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

bool CloseMenu(NotesWindow& r, QMenu* menu) {
    menu->close();
    QApplication::processEvents();
    return BackToWindow(r);
}

QAction* ReactItem(QMenu* menu) { return menu->findChild<QAction*>(QStringLiteral("messengerReactAction")); }

em::EmojiPicker* ShownPicker() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* picker = qobject_cast<em::EmojiPicker*>(widget);
        if (picker != nullptr && picker->isVisible()) {
            return picker;
        }
    }
    return nullptr;
}

em::EmojiPicker* OpenReact(NotesWindow& r, const QString& msgId) {
    FocusOff(r);
    QMenu* menu = MenuOf(r, msgId);
    if (menu == nullptr || ReactItem(menu) == nullptr || !ReactItem(menu)->isEnabled()) {
        return nullptr;
    }
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(ReactItem(menu)).center());
    QApplication::processEvents();
    return ShownPicker();
}

em::EmojiPicker* OpenFromBox(NotesWindow& r) {
    r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeEmoji"))->click();
    QApplication::processEvents();
    return ShownPicker();
}

void PickFirst(em::EmojiPicker* picker) {
    QTest::keyClick(picker->findChild<QListView*>(), Qt::Key_Return);
    QApplication::processEvents();
}

bool BoxPickTypes(NotesWindow& r) {
    const qsizetype before = SentCount(r, em::person_actions::kReact);
    const QString text = Box(r).toPlainText();
    em::EmojiPicker* picker = OpenFromBox(r);
    if (picker == nullptr) {
        return false;
    }
    PickFirst(picker);
    return SentCount(r, em::person_actions::kReact) == before && Box(r).toPlainText() != text && BackToWindow(r);
}

struct PillOn {
    QString msgId;
    QString emoji;
};

std::optional<QPoint> PillPoint(NotesWindow& r, const PillOn& on) {
    const QString& msgId = on.msgId;
    const QString& emoji = on.emoji;
    QListView& list = Timeline(r);
    const QRect bubble = BubbleOf(r, msgId);
    const int row = RowOf(r, msgId);
    const QRect place = list.visualRect(list.model()->index(row, 0));
    QStringList order;
    std::optional<QPoint> found;
    for (int y = bubble.top(); y <= place.bottom(); y += kScanStep) {
        for (int x = place.left(); x <= place.right(); x += kScanStep) {
            const QString at = Bubbles(r).PillAt(list.font(), row, QPoint(x, y) - place.topLeft());
            if (!at.isEmpty() && !order.contains(at)) {
                order.append(at);
            }
            if (!found && !at.isEmpty() && (emoji.isEmpty() || at == emoji)) {
                found = QPoint(x, y);
            }
        }
    }
    QStringList pills;
    for (const auto& pill :qobject_cast<const em::TimelineModel*>(list.model())->PillsAt(row)) {
        pills.append(pill.emoji);
    }
    return order == pills ? found : std::nullopt;
}

QJsonObject LastReactionFrame(NotesWindow& r) {
    const QList<QJsonObject> frames = HaomaFrames(r, haoma::wire::kSendReaction);
    return frames.isEmpty() ? QJsonObject() : frames.last().value(QStringLiteral("payload")).toObject();
}

struct Pushed {
    qint64 seq;
    const char* target;
    const char* emoji;
    qint64 at;
};

void PushReaction(NotesWindow& r, const Pushed& pushed) {
    const QJsonObject event{
        {QStringLiteral("recv_seq"), pushed.seq},
        {QStringLiteral("chat_id"), kStubChatId},
        {QStringLiteral("direction"), QStringLiteral("in")},
        {QStringLiteral("kind"), QStringLiteral("reaction")},
        {QStringLiteral("display_ts"), QDateTime::currentSecsSinceEpoch()},
        {QStringLiteral("msg_id"), QStringLiteral("rx%1").arg(pushed.seq)},
        {QStringLiteral("sender_peer_id"), QStringLiteral("p-alice")},
        {QStringLiteral("body"),
         QJsonObject{{QStringLiteral("target_msg_id"), QString::fromUtf8(pushed.target)},
                     {QStringLiteral("emoji"), QString::fromUtf8(pushed.emoji)},
                     {QStringLiteral("at"), pushed.at}}}};
    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), event}});
    QApplication::processEvents();
}

}  

void WindowReactTest::MenuOffersReactByRow() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    for (const char* on : {"m1", "m2", "m5", "m7"}) {
        FocusOff(r);
        QMenu* menu = MenuOf(r, QString::fromLatin1(on));
        QVERIFY2(menu != nullptr && ReactItem(menu) != nullptr, on);
        QVERIFY2(ReactItem(menu)->isEnabled(), on);
        QCOMPARE(menu->actions().constFirst(), ReactItem(menu));
        QVERIFY(CloseMenu(r, menu));
    }
    FocusOff(r);
    QListView& list = Timeline(r);
    const QModelIndex dead = list.model()->index(RowOf(r, QStringLiteral("m9")), 0);
    list.scrollTo(dead, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    RightClick(list.viewport(), list.visualRect(dead).center());
    QCOMPARE(ShownBubbleMenu(), nullptr);
}

void WindowReactTest::PendingTextCannotReact() {
    NotesWindow r;
    em::ChatTimeline chat = StubTimeline();
    chat.rows.append(StubRow("text", "out", 0, "", "pending", Says("Not sent yet")));
    QVERIFY(OpenStub(r, chat));
    const auto* model = qobject_cast<const em::TimelineModel*>(Timeline(r).model());
    int pending = -1;
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).msgId.isEmpty() && model->At(row).kind == QStringLiteral("text")) {
            pending = row;
        }
    }
    QVERIFY(pending >= 0);
    FocusOff(r);
    QListView& list = Timeline(r);
    const QModelIndex index = list.model()->index(pending, 0);
    list.scrollTo(index, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    const QRect bubble = Bubbles(r).BubblePlace(list.font(), pending).translated(list.visualRect(index).topLeft());
    RightClick(list.viewport(), bubble.topLeft() + QPoint(kScanStep, kScanStep));
    QMenu* menu = ShownBubbleMenu();
    QVERIFY(menu != nullptr && ReactItem(menu) != nullptr);
    QVERIFY(!ReactItem(menu)->isEnabled());
    QVERIFY(CloseMenu(r, menu));
}

void WindowReactTest::PickerFlipsBelowAHighBubble() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    em::EmojiPicker* picker = OpenReact(r, QStringLiteral("m1"));
    QVERIFY(picker != nullptr);
    const QRect bubble = BubbleOf(r, QStringLiteral("m1"));
    const QRect shown = bubble.intersected(Timeline(r).viewport()->rect());
    const int top = Timeline(r).viewport()->mapToGlobal(shown.topLeft()).y();
    const int bottom = Timeline(r).viewport()->mapToGlobal(shown.bottomLeft()).y();
    const QRect placed = picker->geometry();
    const QRect screen = picker->screen()->availableGeometry();
    QVERIFY2(top - placed.height() < screen.top(), "the bubble has room above: no flip to check");
    QVERIFY2(placed.top() > bottom, qPrintable(QStringLiteral("picker top %1, bubble bottom %2")
                                                   .arg(placed.top())
                                                   .arg(bottom)));
    picker->close();
    QVERIFY(BackToWindow(r));
}

void WindowReactTest::PickerOpensAtTheBubble() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    em::EmojiPicker* picker = OpenReact(r, QStringLiteral("m14"));
    QVERIFY(picker != nullptr);
    const QRect bubble = BubbleOf(r, QStringLiteral("m14"));
    const QPoint top = Timeline(r).viewport()->mapToGlobal(bubble.topLeft());
    const QRect placed = picker->geometry();
    QVERIFY2(placed.bottom() < top.y(), qPrintable(QStringLiteral("picker bottom %1, bubble top %2")
                                                       .arg(placed.bottom())
                                                       .arg(top.y())));
    const QRect screen = picker->screen()->availableGeometry();
    QCOMPARE(placed.left(), std::min(top.x(), screen.right() + 1 - placed.width()));
    QVERIFY(r.window.geometry().contains(placed));
    picker->close();
    QVERIFY(BackToWindow(r));
}

void WindowReactTest::ReactPicksSendAndEscClearsTheRow() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    em::EmojiPicker* picker = OpenReact(r, QStringLiteral("m1"));
    QVERIFY(picker != nullptr);
    PickFirst(picker);
    QCOMPARE(SentCount(r, em::person_actions::kReact), 1);
    const Sent* sent = LastSent(r, em::person_actions::kReact);
    QCOMPARE(sent->args.value(QStringLiteral("msg_id")).toString(), QStringLiteral("m1"));
    QCOMPARE(sent->args.value(QStringLiteral("chat_id")).toString(), QString(kStubChatId));
    QVERIFY(!sent->args.value(QStringLiteral("emoji")).toString().isEmpty());
    QVERIFY(Box(r).toPlainText().isEmpty());
    QCOMPARE(ShownPicker(), nullptr);
    QVERIFY(BackToWindow(r));

    QVERIFY(OpenReact(r, QStringLiteral("m7")) != nullptr);
    QTest::keyClick(ShownPicker()->findChild<QListView*>(), Qt::Key_Escape);
    QApplication::processEvents();
    QCOMPARE(ShownPicker(), nullptr);
    QVERIFY(BackToWindow(r));
    em::EmojiPicker* fromBox = OpenFromBox(r);
    QVERIFY(fromBox != nullptr);
    PickFirst(fromBox);
    QCOMPARE(SentCount(r, em::person_actions::kReact), 1);
    QVERIFY(!Box(r).toPlainText().isEmpty());
    QVERIFY(BackToWindow(r));
}

void WindowReactTest::ClickOutsideClearsTheRow() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    QVERIFY(OpenReact(r, QStringLiteral("m1")) != nullptr);
    QWidget* viewport = Timeline(r).viewport();
    QTest::mouseClick(r.window.windowHandle(), Qt::LeftButton, {}, viewport->mapTo(&r.window, QPoint(1, 1)));
    QApplication::processEvents();
    QCOMPARE(ShownPicker(), nullptr);
    QVERIFY(BackToWindow(r));
    em::EmojiPicker* fromBox = OpenFromBox(r);
    QVERIFY(fromBox != nullptr);
    PickFirst(fromBox);
    QCOMPARE(SentCount(r, em::person_actions::kReact), 0);
    QVERIFY(HaomaFrames(r, haoma::wire::kSendReaction).isEmpty());
    QVERIFY(!Box(r).toPlainText().isEmpty());
    QVERIFY(BackToWindow(r));
}

void WindowReactTest::ReactSendsNothingLate() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    em::EmojiPicker* picker = OpenReact(r, QStringLiteral("m1"));
    QVERIFY(picker != nullptr);
    for (em::TimelineRow& row : r.core.store.timeline.chats[kStubChatId].rows) {
        if (row.msgId == QStringLiteral("m1")) {
            row.deletedAt = 1;
        }
    }
    PickFirst(picker);
    QCOMPARE(SentCount(r, em::person_actions::kReact), 0);
    QVERIFY(BackToWindow(r));
    QVERIFY(BoxPickTypes(r));
}

void WindowReactTest::TombstoneClosesThePicker() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    QVERIFY(OpenReact(r, QStringLiteral("m2")) != nullptr);
    const em::TimelineRow* held = nullptr;
    for (const em::TimelineRow& row : r.core.store.timeline.chats[kStubChatId].rows) {
        held = row.msgId == QStringLiteral("m2") ? &row : held;
    }
    QVERIFY(held != nullptr);
    const QJsonObject tombstone{{QStringLiteral("recv_seq"), static_cast<qint64>(held->recvSeq)},
                                {QStringLiteral("chat_id"), kStubChatId},
                                {QStringLiteral("direction"), held->direction},
                                {QStringLiteral("kind"), held->kind},
                                {QStringLiteral("display_ts"), static_cast<qint64>(held->displayTs)},
                                {QStringLiteral("msg_id"), held->msgId},
                                {QStringLiteral("delivery_state"), held->deliveryState},
                                {QStringLiteral("deleted_at"), static_cast<qint64>(held->displayTs + 1)}};
    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), tombstone}});
    QApplication::processEvents();
    QCOMPARE(ShownPicker(), nullptr);
    QVERIFY(BackToWindow(r));
    QVERIFY(BoxPickTypes(r));
}

void WindowReactTest::ChatChangeAndLockCloseThePicker() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    QVERIFY(OpenReact(r, QStringLiteral("m1")) != nullptr);
    r.window.findChild<em::ChatView*>()->Show(kBobChatId);
    QApplication::processEvents();
    QCOMPARE(ShownPicker(), nullptr);
    QVERIFY(BackToWindow(r));
    QVERIFY(ClickChat(r, kStubChatName));
    QApplication::processEvents();
    QVERIFY(BoxPickTypes(r));
    Box(r).clear();

    QVERIFY(OpenReact(r, QStringLiteral("m2")) != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCOMPARE(ShownPicker(), nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kReact), 0);
    QVERIFY(HaomaFrames(r, haoma::wire::kSendReaction).isEmpty());
    QVERIFY(BackToWindow(r));
}

void WindowReactTest::BoxPickInsertsOnceAtTheCursor() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    QPlainTextEdit& box = Box(r);
    box.setPlainText(QStringLiteral("ab"));
    QTextCursor cursor = box.textCursor();
    cursor.setPosition(1);
    box.setTextCursor(cursor);
    em::EmojiPicker* picker = OpenFromBox(r);
    QVERIFY(picker != nullptr);
    QSignalSpy picked(picker, &em::EmojiPicker::Picked);
    PickFirst(picker);
    QCOMPARE(picked.count(), 1);
    const QString glyph = picked.constFirst().constFirst().toString();
    QVERIFY(!glyph.isEmpty());
    QCOMPARE(box.toPlainText(), QStringLiteral("a") + glyph + QStringLiteral("b"));
    QCOMPARE(box.textCursor().position(), 1 + glyph.size());
    QCOMPARE(ShownPicker(), nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kReact), 0);
    QVERIFY(BackToWindow(r));
}

void WindowReactTest::PillClickSendsItsEmoji() {
    NotesWindow r;
    em::ChatTimeline chat = StubTimeline();
    chat.reactions[QStringLiteral("m2")][QStringLiteral("peer-x")] = {.emoji = QStringLiteral("👍"), .at = 1};
    QVERIFY(OpenAlice(r, chat));
    const std::optional<QPoint> pill = PillPoint(r, {.msgId = QStringLiteral("m2"), .emoji = {}});
    QVERIFY(pill.has_value());
    QTest::mouseClick(Timeline(r).viewport(), Qt::LeftButton, {}, pill.value_or(QPoint()));
    QApplication::processEvents();
    const Sent* sent = LastSent(r, em::person_actions::kReact);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args.value(QStringLiteral("msg_id")).toString(), QStringLiteral("m2"));
    QCOMPARE(sent->args.value(QStringLiteral("emoji")).toString(), QStringLiteral("👍"));
}

void WindowReactTest::PillOfMyReactionRemovesIt() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    const std::optional<QPoint> mine = PillPoint(r, {.msgId = QStringLiteral("m12"), .emoji = QStringLiteral("👍")});
    QVERIFY(mine.has_value());
    QTest::mouseClick(Timeline(r).viewport(), Qt::LeftButton, {}, mine.value_or(QPoint()));
    QApplication::processEvents();
    const QJsonObject removed = LastReactionFrame(r);
    QCOMPARE(removed.value(QStringLiteral("peer_id")).toString(), QStringLiteral("p-alice"));
    QCOMPARE(removed.value(QStringLiteral("target_msg_id")).toString(), QStringLiteral("m12"));
    QVERIFY(removed.contains(QStringLiteral("emoji")));
    QCOMPARE(removed.value(QStringLiteral("emoji")).toString(), QString());

    const std::optional<QPoint> other = PillPoint(r, {.msgId = QStringLiteral("m12"), .emoji = QStringLiteral("❤")});
    QVERIFY(other.has_value());
    QTest::mouseClick(Timeline(r).viewport(), Qt::LeftButton, {}, other.value_or(QPoint()));
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kSendReaction).size(), 2);
    QCOMPARE(LastReactionFrame(r).value(QStringLiteral("emoji")).toString(), QStringLiteral("❤"));
}

void WindowReactTest::PushAddsAndRemovesAPill() {
    NotesWindow r;
    QVERIFY(OpenStub(r));
    QVERIFY(!PillPoint(r, {.msgId = QStringLiteral("m1"), .emoji = {}}).has_value());
    PushReaction(r, {.seq = kPushSeq, .target = "m1", .emoji = "🎉", .at = kSetAt});
    QVERIFY(PillPoint(r, {.msgId = QStringLiteral("m1"), .emoji = QStringLiteral("🎉")}).has_value());
    PushReaction(r, {.seq = kPushSeq + 1, .target = "m1", .emoji = "", .at = kRemoveAt});
    QVERIFY(!PillPoint(r, {.msgId = QStringLiteral("m1"), .emoji = {}}).has_value());
}

namespace {
const Area kArea{&MakeArea<WindowReactTest>};
}  

}  

#include "window_react_test.moc"
