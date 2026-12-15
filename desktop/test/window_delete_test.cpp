
#include <QAbstractButton>
#include <QAction>
#include <QContextMenuEvent>
#include <QJsonObject>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>

#include <string_view>

#include "src/ui/messenger/bubble_menu.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowDeleteTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void MenuOffersDeleteByRow();
    void DeleteWordsCutAtEighty();
    void DeleteAsksCancelsAndSends();
    void SecondDeleteBeforeThePushSendsAgain();
    void DeleteSendsNothingLate();
    void DeleteClosesWhenTheChatIsCleared();
};

namespace {

constexpr int kWaitMs = 2000;
constexpr qint64 kReplyMinutesAgo = 5;
constexpr int kScanStep = 2;
constexpr qint64 kMinutesPerHour = 60;
constexpr qint64 kOldMinutes = 25 * kMinutesPerHour;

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

QJsonObject Ids(const QString& msgId) {
    return {{QStringLiteral("chat_id"), kStubChatId}, {QStringLiteral("msg_id"), msgId}};
}

struct Quoting {
    const char* msgId;
    const char* quoted;
    const char* quote;
};

em::TimelineRow ReplyRow(const Quoting& quoting) {
    QJsonObject body = Says("Sounds good.");
    body.insert(QStringLiteral("reply_to"), QJsonObject{{QStringLiteral("msg_id"), QString::fromUtf8(quoting.quoted)},
                                                        {QStringLiteral("text"), QString::fromUtf8(quoting.quote)}});
    return StubRow("text", "in", kReplyMinutesAgo, quoting.msgId, "", body);
}

em::ChatTimeline ReplyTimeline() {
    em::ChatTimeline chat = StubTimeline();
    chat.rows.append(ReplyRow({.msgId = "r1", .quoted = "m2", .quote = "Yes. 7 pm at the old usual place."}));
    chat.rows.append(ReplyRow({.msgId = "r2", .quoted = "gone", .quote = "Old quote from before"}));
    chat.rows.append(ReplyRow({.msgId = "r3", .quoted = "gone2", .quote = ""}));
    return chat;
}

void NoOlderPage(NotesWindow& r) {
    r.core.store.timeline.paging[kStubChatId] = em::ChatPaging{};
    r.core.store.timeline.paging[kStubChatId].hasMore = false;
}

bool OpenReplies(NotesWindow& r) {
    if (!OpenAlice(r, ReplyTimeline())) {
        return false;
    }
    SearchConnected(r);
    NoOlderPage(r);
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

bool CloseMenu(NotesWindow& r, QMenu* menu) {
    menu->close();
    QApplication::processEvents();
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

bool BackToWindow(NotesWindow& r) {
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

em::TimelineRow HeldRow(NotesWindow& r, const QString& msgId) {
    for (const em::TimelineRow& row : r.core.store.timeline.chats.value(kStubChatId).rows) {
        if (row.msgId == msgId) {
            return row;
        }
    }
    return {};
}

QAction* DeleteItem(QMenu* menu) { return menu->findChild<QAction*>(QStringLiteral("messengerDeleteAction")); }

QStringList Items(QMenu* menu) {
    QStringList items;
    for (const QAction* action : menu->actions()) {
        items.append(action->text());
    }
    return items;
}

QMessageBox* Asked(NotesWindow& r) {
    for (QMessageBox* box : r.window.findChildren<QMessageBox*>(QStringLiteral("deleteMessage"))) {
        if (box->isVisible()) {
            return box;
        }
    }
    return nullptr;
}

QMessageBox* AskDelete(NotesWindow& r, const QString& msgId) {
    FocusOff(r);
    QMenu* menu = MenuOf(r, msgId);
    if (menu == nullptr || DeleteItem(menu) == nullptr || !DeleteItem(menu)->isEnabled()) {
        return nullptr;
    }
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(DeleteItem(menu)).center());
    QApplication::processEvents();
    return Asked(r);
}

QAbstractButton* ButtonNamed(QMessageBox* box, const char* name) {
    return box->findChild<QAbstractButton*>(QString::fromLatin1(name));
}

QString Warning() { return QStringLiteral("This removes the message for both ends. This can't be undone."); }

}  

void WindowDeleteTest::MenuOffersDeleteByRow() {
    NotesWindow r;
    em::ChatTimeline chat = ReplyTimeline();
    chat.rows.prepend(StubRow("text", "out", kOldMinutes, "old", "read", Says("An old own text.")));
    em::TimelineRow tombstone = StubRow("text", "out", kReplyMinutesAgo, "dead", "read", {});
    tombstone.deletedAt = tombstone.displayTs + 1;
    chat.rows.append(tombstone);
    QVERIFY(OpenAlice(r, chat));
    SearchConnected(r);
    NoOlderPage(r);
    FocusOff(r);
    QListView& list = Timeline(r);
    const QModelIndex dead = list.model()->index(RowOf(r, QStringLiteral("dead")), 0);
    list.scrollTo(dead, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    RightClick(list.viewport(), list.visualRect(dead).center());
    QCOMPARE(ShownBubbleMenu(), nullptr);
    for (const char* off : {"m1", "old", "m5"}) {
        FocusOff(r);
        QMenu* menu = MenuOf(r, QString::fromLatin1(off));
        QVERIFY2(menu != nullptr && DeleteItem(menu) != nullptr, off);
        QVERIFY2(!DeleteItem(menu)->isEnabled(), off);
        QVERIFY(CloseMenu(r, menu));
    }
    for (const char* on : {"m2", "m7"}) {
        FocusOff(r);
        QMenu* menu = MenuOf(r, QString::fromLatin1(on));
        QVERIFY2(menu != nullptr && DeleteItem(menu) != nullptr, on);
        QVERIFY2(DeleteItem(menu)->isEnabled(), on);
        QVERIFY(CloseMenu(r, menu));
    }
    FocusOff(r);
    QMenu* menu = MenuOf(r, QStringLiteral("m7"));
    QVERIFY(menu != nullptr);
    QCOMPARE(Items(menu), (QStringList{QStringLiteral("React"), QStringLiteral("Open"), QStringLiteral("Save as..."),
                                       QStringLiteral("Delete")}));
    QVERIFY(CloseMenu(r, menu));
}

void WindowDeleteTest::DeleteWordsCutAtEighty() {
    QCOMPARE(em::DeleteMessage::Words(QString()), Warning());
    const QString eighty(80, QLatin1Char('a'));
    QCOMPARE(em::DeleteMessage::Words(eighty), QStringLiteral("“%1”\n\n%2").arg(eighty, Warning()));
    QCOMPARE(em::DeleteMessage::Words(eighty + QLatin1Char('b')),
             QStringLiteral("“%1…”\n\n%2").arg(eighty, Warning()));
    const QString emoji = QString(79, QLatin1Char('a')) + QStringLiteral("😀b");
    QCOMPARE(em::DeleteMessage::Words(emoji),
             QStringLiteral("“%1…”\n\n%2").arg(QString(79, QLatin1Char('a')), Warning()));
}

void WindowDeleteTest::DeleteAsksCancelsAndSends() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QMessageBox* box = AskDelete(r, QStringLiteral("m2"));
    QVERIFY(box != nullptr);
    QCOMPARE(box->windowTitle(), QStringLiteral("Delete message?"));
    QCOMPARE(box->text(), QStringLiteral("Delete message?"));
    QCOMPARE(box->informativeText(), QStringLiteral("“Yes. 7 pm at the ~old~ _usual_ place.”\n\n") + Warning());
    QCOMPARE(box->textFormat(), Qt::PlainText);
    const auto* body = box->findChild<QLabel*>(QStringLiteral("qt_msgbox_informativelabel"));
    QVERIFY(body != nullptr);
    QCOMPARE(body->textFormat(), Qt::PlainText);
    QCOMPARE(box->defaultButton(), ButtonNamed(box, "deleteMessageCancel"));
    ButtonNamed(box, "deleteMessageCancel")->click();
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), 0);
    QVERIFY(BackToWindow(r));
    QVERIFY(QTest::qWaitFor([&r] { return Box(r).hasFocus(); }, kWaitMs));

    box = AskDelete(r, QStringLiteral("m7"));
    QVERIFY(box != nullptr);
    QCOMPARE(box->text(), QStringLiteral("Delete attachment?"));
    QCOMPARE(box->informativeText(),
             QStringLiteral("“plan.odt”\n\nThis removes the file for both ends. This can't be undone."));
    ButtonNamed(box, "deleteMessageDelete")->click();
    QApplication::processEvents();
    const Sent* sent = LastSent(r, em::person_actions::kDeleteMessage);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, Ids(QStringLiteral("m7")));
    QVERIFY(BackToWindow(r));
    QVERIFY(QTest::qWaitFor([&r] { return Box(r).hasFocus(); }, kWaitMs));
}

void WindowDeleteTest::SecondDeleteBeforeThePushSendsAgain() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    for (qsizetype round = 1; round <= 2; ++round) {
        QMessageBox* box = AskDelete(r, QStringLiteral("m2"));
        QVERIFY(box != nullptr);
        ButtonNamed(box, "deleteMessageDelete")->click();
        QApplication::processEvents();
        QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), round);
        QVERIFY(BackToWindow(r));
    }
    const Sent* sent = LastSent(r, em::person_actions::kDeleteMessage);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, Ids(QStringLiteral("m2")));
}

void WindowDeleteTest::DeleteSendsNothingLate() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(AskDelete(r, QStringLiteral("m2")) != nullptr);
    const em::TimelineRow held = HeldRow(r, QStringLiteral("m2"));
    const QJsonObject tombstone{{QStringLiteral("recv_seq"), static_cast<qint64>(held.recvSeq)},
                                {QStringLiteral("chat_id"), kStubChatId},
                                {QStringLiteral("direction"), held.direction},
                                {QStringLiteral("kind"), held.kind},
                                {QStringLiteral("display_ts"), static_cast<qint64>(held.displayTs)},
                                {QStringLiteral("msg_id"), held.msgId},
                                {QStringLiteral("delivery_state"), held.deliveryState},
                                {QStringLiteral("deleted_at"), static_cast<qint64>(held.displayTs + 1)}};
    PushHaoma(r, haoma::wire::kTimelineEvent, {{QStringLiteral("event"), tombstone}});
    QApplication::processEvents();
    QVERIFY(HeldRow(r, QStringLiteral("m2")).deletedAt > 0);
    QCOMPARE(Asked(r), nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), 0);
    QVERIFY(BackToWindow(r));

    QVERIFY(AskDelete(r, QStringLiteral("m7")) != nullptr);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QApplication::processEvents();
    QCOMPARE(Asked(r), nullptr);
    QVERIFY(BackToWindow(r));

    QVERIFY(ClickChat(r, kStubChatName));
    NoOlderPage(r);
    QApplication::processEvents();
    FocusOff(r);
    QMenu* menu = MenuOf(r, QStringLiteral("m7"));
    QVERIFY(menu != nullptr);
    QVERIFY(DeleteItem(menu)->isEnabled());
    QVERIFY(CloseMenu(r, menu));
    QPointer<QMessageBox> dialog = AskDelete(r, QStringLiteral("m7"));
    QVERIFY(dialog != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(dialog != nullptr);
    QVERIFY(!dialog->isVisible());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog.isNull());
    QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), 0);
    QVERIFY(BackToWindow(r));
}

void WindowDeleteTest::DeleteClosesWhenTheChatIsCleared() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(AskDelete(r, QStringLiteral("m7")) != nullptr);
    PushHaoma(r, haoma::wire::kChatCleared, {{QStringLiteral("chat_id"), kStubChatId}});
    QApplication::processEvents();
    QCOMPARE(Asked(r), nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), 0);
    QVERIFY(BackToWindow(r));
}

namespace {
const Area kArea{&MakeArea<WindowDeleteTest>};
}  

}  

#include "window_delete_test.moc"
