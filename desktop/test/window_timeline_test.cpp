
#include <QImage>
#include <QListView>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QToolButton>

#include <cstdlib>

#include "src/ui/landing_page.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/timeline_list.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowTimelineTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ClickOnAChatOpensItInTheChatTab();
    void ChatTabKeepsItsTitleWhenTheChatIsRenamed();
    void ChatTabShowsTheLandingPageWhenTheChatLeaves();
    void ClickOnTheOpenChatKeepsItsPlace();
    void TimelineHoldsRowsAndPendingTextsNotReactions();
    void ChatOpensAtTheBottom();
    void NewRowNearTheBottomPullsTheViewDown();
    void HalfABubbleUpStillCountsAsTheBottom();
    void FurtherUpShowsJumpToLatest();
    void NewRowWhileReadingHistoryMovesNothing();
    void NewRowAbovePendingTextsColoursTheButton();
    void OlderRowAboveTheViewDoesNotColourTheButton();
    void JumpToLatestGoesDownAndClearsTheColour();
    void ScrollingDownByHandClearsTheColour();
    void ResizeAtTheBottomKeepsTheBottom();
    void BubblesSitOnTheirSide();
    void BubblesLineUpWithTheMessageBox();
    void ShortTextGetsANarrowBubble();
    void DecryptFailedTakesTheFailedFill();
    void BubblesFollowTheTheme();
    void PillsGiveTheirRowRoom();
    void OwnTextTakingItsRowDoesNotColourTheButton();
    void FollowWithNoChangeKeepsTheRows();
    void JumpToLatestSitsInTheViewportsCorner();
    void FooterGlyphTakesItsColour();
    void EditInTheSameSecondShowsTheNewText();
    void ScrollKeysMoveTheViewNotARow();
    void TopRowGoneTheNextRowStays();
    void TopOfTheViewAsksOlderRows();
    void EveryRowShownGoneGoesToTheBottom();
};

namespace {

QTabWidget& Tabs(NotesWindow& r) { return *r.window.findChild<QTabWidget*>(QStringLiteral("messengerTabs")); }
QStackedWidget& ChatTab(NotesWindow& r) { return *r.window.findChild<QStackedWidget*>(QStringLiteral("messengerChat")); }
em::ChatView& View(NotesWindow& r) { return *r.window.findChild<em::ChatView*>(); }
QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
QScrollBar& Bar(NotesWindow& r) { return *Timeline(r).verticalScrollBar(); }
QToolButton& Jump(NotesWindow& r) {
    return *r.window.findChild<QToolButton*>(QStringLiteral("messengerJumpToLatest"));
}
const em::TimelineModel& Model(NotesWindow& r) {
    return *qobject_cast<const em::TimelineModel*>(Timeline(r).model());
}

int HalfABubble(NotesWindow& r) { return em::BubbleDelegate::OneLineHeight(Timeline(r).font()) / 2; }

void AddRow(NotesWindow& r, const char* msgId) {
    r.core.store.timeline.chats[kStubChatId].rows.append(StubRow("text", "in", 0, msgId, "", Says("A new row.")));
    r.window.FollowTimeline();
}

void PrependOldRow(NotesWindow& r) {
    constexpr qint64 kLongAgo = 1000;
    r.core.store.timeline.chats[kStubChatId].rows.prepend(StubRow("text", "in", kLongAgo, "old", "", Says("Old.")));
    r.window.FollowTimeline();
}

int RowOf(NotesWindow& r, const QString& msgId) {
    for (int row = 0; row < Model(r).rowCount(); ++row) {
        if (Model(r).At(row).msgId == msgId) {
            return row;
        }
    }
    return -1;
}

QColor ColourIn(NotesWindow& r, const QString& msgId, int x) {
    const QModelIndex index = Model(r).index(RowOf(r, msgId), 0);
    Timeline(r).scrollTo(index);
    const QRect rect = Timeline(r).visualRect(index);
    const QImage image = Timeline(r).viewport()->grab().toImage();
    return image.pixelColor(x, rect.center().y());
}

bool RowHasColour(NotesWindow& r, const QString& msgId, const QColor& colour, int tolerance = 0) {
    const QModelIndex index = Model(r).index(RowOf(r, msgId), 0);
    Timeline(r).scrollTo(index);
    const QRect rect = Timeline(r).visualRect(index);
    const QImage image = Timeline(r).viewport()->grab().toImage();
    for (int y = std::max(0, rect.top()); y <= std::min(image.height() - 1, rect.bottom()); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor pixel = image.pixelColor(x, y);
            if (std::abs(pixel.red() - colour.red()) <= tolerance &&
                std::abs(pixel.green() - colour.green()) <= tolerance &&
                std::abs(pixel.blue() - colour.blue()) <= tolerance) {
                return true;
            }
        }
    }
    return false;
}

constexpr int kThinGlyph = 48;

QColor RoleColour(NotesWindow& r, em::theme::Role role) {
    return em::theme::Color(em::theme::FindTheme(r.core.store.settings.theme), role);
}

constexpr int kInLeft = em::ComposeBar::kSideStart + 6;
constexpr int kInRight = 40;
constexpr int kOffEdge = 3;

}  

void WindowTimelineTest::ClickOnAChatOpensItInTheChatTab() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QCOMPARE(Tabs(r).currentWidget(), &ChatTab(r));
    QCOMPARE(ChatTab(r).currentWidget(), &View(r));
    QVERIFY(Tabs(r).tabText(0).isEmpty());
    QVERIFY(!Tabs(r).tabIcon(0).isNull());
    QCOMPARE(Tabs(r).tabToolTip(0), QStringLiteral("Chat"));
    QCOMPARE(View(r).ChatId(), kStubChatId);
    Messenger(r)->findChild<QToolButton*>(QStringLiteral("messengerContactsButton"))->click();
    QVERIFY(Tabs(r).currentWidget() != &ChatTab(r));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QCOMPARE(Tabs(r).currentWidget(), &ChatTab(r));
    QCOMPARE(Tabs(r).tabToolTip(0), QStringLiteral("Chat"));
    QCOMPARE(Model(r).rowCount(), 0);
}

void WindowTimelineTest::ChatTabKeepsItsTitleWhenTheChatIsRenamed() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    for (em::ChatEntry& chat : r.core.store.chats.rows) {
        if (chat.chatId == kStubChatId) {
            chat.label = QStringLiteral("Alice B.");
        }
    }
    r.window.FollowChats();
    QCOMPARE(Tabs(r).tabToolTip(0), QStringLiteral("Chat"));
    QCOMPARE(ChatTab(r).currentWidget(), &View(r));
}

void WindowTimelineTest::ChatTabShowsTheLandingPageWhenTheChatLeaves() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    DeleteChat(r, kStubChatId);
    QVERIFY(r.core.store.timeline.openChat.isEmpty());
    QCOMPARE(ChatTab(r).currentWidget(), Messenger(r)->findChild<em::LandingPage*>());
    QCOMPARE(Tabs(r).tabToolTip(0), QStringLiteral("Chat"));
    QCOMPARE(Model(r).rowCount(), 0);
}

void WindowTimelineTest::ClickOnTheOpenChatKeepsItsPlace() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Timeline(r).scrollToTop();
    QCOMPARE(Bar(r).value(), 0);
    QVERIFY(ClickChat(r, kStubChatName));
    QCOMPARE(Bar(r).value(), 0);
}

void WindowTimelineTest::TimelineHoldsRowsAndPendingTextsNotReactions() {
    NotesWindow r;
    em::ChatTimeline stub = StubTimeline();
    em::TimelineRow reaction = StubRow("reaction", "in", 1, "r1", "", {{QStringLiteral("emoji"), QStringLiteral("👍")}});
    stub.rows.append(reaction);
    const auto rows = static_cast<int>(stub.rows.size());
    QVERIFY(OpenAlice(r, stub));
    QCOMPARE(Model(r).rowCount(), rows - 1 + 2);
    QCOMPARE(RowOf(r, QStringLiteral("r1")), -1);
    const int last = Model(r).rowCount() - 1;
    QCOMPARE(Model(r).index(last - 1, 0).data().toString(), QStringLiteral("On my way."));
    QCOMPARE(Model(r).index(last, 0).data().toString(), QStringLiteral("Did this go?"));
    QCOMPARE(Model(r).At(last).deliveryState, QStringLiteral("failed"));
    QCOMPARE(Model(r).PillsAt(RowOf(r, QStringLiteral("m12"))).size(), 2);
}

void WindowTimelineTest::ChatOpensAtTheBottom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(Bar(r).maximum() > 0);
    QCOMPARE(Bar(r).value(), Bar(r).maximum());
    QVERIFY(View(r).NearBottom());
    QVERIFY(!Jump(r).isVisible());
}

void WindowTimelineTest::NewRowNearTheBottomPullsTheViewDown() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const int before = Bar(r).maximum();
    AddRow(r, "n1");
    QVERIFY(Bar(r).maximum() > before);
    QCOMPARE(Bar(r).value(), Bar(r).maximum());
    QVERIFY(!View(r).Unseen());
    QVERIFY(!Jump(r).isVisible());
}

void WindowTimelineTest::HalfABubbleUpStillCountsAsTheBottom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Bar(r).setValue(Bar(r).maximum() - HalfABubble(r));
    QVERIFY(View(r).NearBottom());
    QVERIFY(!Jump(r).isVisible());
    AddRow(r, "n1");
    QCOMPARE(Bar(r).value(), Bar(r).maximum());
    QVERIFY(!View(r).Unseen());
}

void WindowTimelineTest::FurtherUpShowsJumpToLatest() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Bar(r).setValue(Bar(r).maximum() - HalfABubble(r) - 1);
    QVERIFY(!View(r).NearBottom());
    QVERIFY(Jump(r).isVisible());
    QVERIFY(!View(r).Unseen());
    QCOMPARE(Jump(r).property("unseen").toBool(), false);
    QCOMPARE(Jump(r).toolTip(), QStringLiteral("Jump to latest"));
}

void WindowTimelineTest::NewRowWhileReadingHistoryMovesNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const int up = Bar(r).maximum() - HalfABubble(r) - 1;
    Bar(r).setValue(up);
    AddRow(r, "n1");
    QCOMPARE(Bar(r).value(), up);
    QVERIFY(View(r).Unseen());
    QCOMPARE(Jump(r).property("unseen").toBool(), true);
    QVERIFY(Jump(r).isVisible());
    Timeline(r).scrollToTop();
    AddRow(r, "n2");
    QCOMPARE(Bar(r).value(), 0);
    QVERIFY(View(r).Unseen());
}

void WindowTimelineTest::NewRowAbovePendingTextsColoursTheButton() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(!r.core.store.timeline.chats.value(kStubChatId).pending.isEmpty());
    Timeline(r).scrollToTop();
    AddRow(r, "n1");
    const int row = RowOf(r, QStringLiteral("n1"));
    QVERIFY(row >= 0);
    QVERIFY(row < Model(r).rowCount() - 1);
    QVERIFY(View(r).Unseen());
}

void WindowTimelineTest::OlderRowAboveTheViewDoesNotColourTheButton() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Bar(r).setValue(Bar(r).maximum() / 2);
    const QModelIndex top = Timeline(r).indexAt(QPoint(0, 0));
    const QString topKey = Model(r).Keys().at(top.row());
    const int topY = Timeline(r).visualRect(top).top();
    PrependOldRow(r);
    QCOMPARE(RowOf(r, QStringLiteral("old")), 0);
    QVERIFY(!View(r).Unseen());
    const auto row = static_cast<int>(Model(r).Keys().indexOf(topKey));
    QCOMPARE(Timeline(r).visualRect(Model(r).index(row, 0)).top(), topY);
}

void WindowTimelineTest::OwnTextTakingItsRowDoesNotColourTheButton() {
    NotesWindow r;
    em::ChatTimeline stub = StubTimeline();
    stub.pending.first().msgId = QStringLiteral("own");
    QVERIFY(OpenAlice(r, stub));
    Timeline(r).scrollToTop();
    em::ChatTimeline& chat = r.core.store.timeline.chats[kStubChatId];
    chat.pending.removeFirst();
    chat.rows.append(StubRow("text", "out", 0, "own", "sent", Says("On my way.")));
    r.window.FollowTimeline();
    QVERIFY(RowOf(r, QStringLiteral("own")) >= 0);
    QVERIFY(!View(r).Unseen());
}

void WindowTimelineTest::FollowWithNoChangeKeepsTheRows() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QSignalSpy resets(&Model(r), &QAbstractItemModel::modelReset);
    r.core.store.timeline.chats.insert(QStringLiteral("c-bob"), StubTimeline());
    r.window.FollowTimeline();
    QCOMPARE(resets.count(), 0);
    AddRow(r, "n1");
    QCOMPARE(resets.count(), 1);
}

void WindowTimelineTest::JumpToLatestSitsInTheViewportsCorner() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Timeline(r).scrollToTop();
    QVERIFY(Jump(r).isVisible());
    const QWidget* viewport = Timeline(r).viewport();
    const QRect corner(viewport->mapTo(&View(r), QPoint(0, 0)), viewport->size());
    QVERIFY(corner.contains(Jump(r).geometry()));
    QVERIFY(corner.right() - Jump(r).geometry().right() < 2 * Jump(r).width());
}

void WindowTimelineTest::FooterGlyphTakesItsColour() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QColor ok = RoleColour(r, em::theme::Role::FgOk);
    QVERIFY(RowHasColour(r, QStringLiteral("m12"), ok, kThinGlyph));
    QVERIFY(RowHasColour(r, QStringLiteral("m4"), RoleColour(r, em::theme::Role::FgMirrored), kThinGlyph));
    QVERIFY(RowHasColour(r, QStringLiteral("m15"), RoleColour(r, em::theme::Role::FgBad), kThinGlyph));
    QVERIFY(!RowHasColour(r, QStringLiteral("m14"), ok, kThinGlyph));
}

void WindowTimelineTest::JumpToLatestGoesDownAndClearsTheColour() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Timeline(r).scrollToTop();
    AddRow(r, "n1");
    QVERIFY(View(r).Unseen());
    QTest::mouseClick(&Jump(r), Qt::LeftButton);
    QCOMPARE(Bar(r).value(), Bar(r).maximum());
    QVERIFY(!View(r).Unseen());
    QCOMPARE(Jump(r).property("unseen").toBool(), false);
    QVERIFY(!Jump(r).isVisible());
}

void WindowTimelineTest::ScrollingDownByHandClearsTheColour() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Timeline(r).scrollToTop();
    AddRow(r, "n1");
    QVERIFY(View(r).Unseen());
    Bar(r).setValue(Bar(r).maximum() - HalfABubble(r) - 1);
    QVERIFY(View(r).Unseen());
    Bar(r).setValue(Bar(r).maximum() - HalfABubble(r));
    QVERIFY(!View(r).Unseen());
    QVERIFY(!Jump(r).isVisible());
}

void WindowTimelineTest::ResizeAtTheBottomKeepsTheBottom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QModelIndex wraps = Model(r).index(RowOf(r, QStringLiteral("m3")), 0);
    const int before = Timeline(r).visualRect(wraps).height();
    const int range = Bar(r).maximum();
    auto& split = *r.window.findChild<QSplitter*>(QStringLiteral("messengerSplit"));
    const QList<int> sizes = split.sizes();
    constexpr int kWider = 300;
    constexpr int kLayoutWaitMs = 400;
    split.setSizes({sizes.at(0) + kWider, sizes.at(1) - kWider});
    QTest::qWait(kLayoutWaitMs);
    QVERIFY(Timeline(r).visualRect(wraps).height() > before);
    QVERIFY(Bar(r).maximum() > range);
    QCOMPARE(Bar(r).value(), Bar(r).maximum());
    QVERIFY(!Jump(r).isVisible());
    constexpr int kShort = 500;
    r.window.resize(kMessengerWidth, kShort);
    QTest::qWait(kLayoutWaitMs);
    const QModelIndex top = Model(r).index(RowOf(r, QStringLiteral("m5")), 0);
    Timeline(r).scrollTo(top, QAbstractItemView::PositionAtTop);
    QVERIFY(!View(r).NearBottom());
    const int topY = Timeline(r).visualRect(top).top();
    split.setSizes(sizes);
    QTest::qWait(kLayoutWaitMs);
    QVERIFY(Timeline(r).visualRect(wraps).height() == before);
    QCOMPARE(Timeline(r).visualRect(Model(r).index(RowOf(r, QStringLiteral("m5")), 0)).top(), topY);
    QVERIFY(!View(r).Unseen());
}

void WindowTimelineTest::BubblesSitOnTheirSide() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const int right = Timeline(r).viewport()->width() - kInRight;
    const QColor in = RoleColour(r, em::theme::Role::BgBubbleIn);
    const QColor out = RoleColour(r, em::theme::Role::BgBubbleOut);
    QCOMPARE(ColourIn(r, QStringLiteral("m1"), kInLeft), in);
    QVERIFY(ColourIn(r, QStringLiteral("m1"), right) != in);
    QCOMPARE(ColourIn(r, QStringLiteral("m2"), right), out);
    QVERIFY(ColourIn(r, QStringLiteral("m2"), kInLeft) != out);
}

void WindowTimelineTest::BubblesLineUpWithTheMessageBox() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QColor in = RoleColour(r, em::theme::Role::BgBubbleIn);
    const QColor out = RoleColour(r, em::theme::Role::BgBubbleOut);
    auto* field = r.window.findChild<QWidget*>(QStringLiteral("messengerComposeField"));
    auto* send = r.window.findChild<QWidget*>(QStringLiteral("messengerComposeSend"));
    QVERIFY(field != nullptr && send != nullptr);
    QWidget* viewport = Timeline(r).viewport();
    const int start = viewport->mapFromGlobal(field->mapToGlobal(QPoint(0, 0))).x();
    QCOMPARE(ColourIn(r, QStringLiteral("m1"), start + kOffEdge), in);
    QVERIFY(ColourIn(r, QStringLiteral("m1"), start - kOffEdge) != in);
    const int centre = viewport->mapFromGlobal(send->mapToGlobal(send->rect().center())).x();
    QCOMPARE(ColourIn(r, QStringLiteral("m2"), centre - kOffEdge), out);
    QVERIFY(ColourIn(r, QStringLiteral("m2"), centre + kOffEdge) != out);
    const int narrow = viewport->width();
    Timeline(r).setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QApplication::processEvents();
    QVERIFY(viewport->width() > narrow);
    const int wide = viewport->mapFromGlobal(send->mapToGlobal(send->rect().center())).x();
    QCOMPARE(ColourIn(r, QStringLiteral("m2"), wide - kOffEdge), out);
    QVERIFY(ColourIn(r, QStringLiteral("m2"), wide + kOffEdge) != out);
}

void WindowTimelineTest::ShortTextGetsANarrowBubble() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QColor in = RoleColour(r, em::theme::Role::BgBubbleIn);
    constexpr int kPastAShortBubble = 200;
    QCOMPARE(ColourIn(r, QStringLiteral("m13"), kInLeft), in);
    QVERIFY(ColourIn(r, QStringLiteral("m13"), kPastAShortBubble) != in);
    const int share = Timeline(r).viewport()->width() * 7 / 10;
    QCOMPARE(ColourIn(r, QStringLiteral("m3"), share - kInLeft), in);
    QVERIFY(ColourIn(r, QStringLiteral("m3"), share + kInLeft) != in);
}

void WindowTimelineTest::DecryptFailedTakesTheFailedFill() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QColor failed = RoleColour(r, em::theme::Role::BgBubbleFailed);
    QCOMPARE(ColourIn(r, QStringLiteral("m10"), kInLeft), failed);
    QCOMPARE(ColourIn(r, QStringLiteral("m11"), kInLeft), failed);
    QCOMPARE(ColourIn(r, QStringLiteral("m9"), kInLeft), RoleColour(r, em::theme::Role::BgBubbleIn));
    const QColor bad = RoleColour(r, em::theme::Role::FgBad);
    QVERIFY(RowHasColour(r, QStringLiteral("m10"), bad));
    QVERIFY(!RowHasColour(r, QStringLiteral("m1"), bad));
}

void WindowTimelineTest::BubblesFollowTheTheme() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(RowHasColour(r, QStringLiteral("m10"), RoleColour(r, em::theme::Role::FgBad)));
    QVERIFY(PickTheme(r, QStringLiteral("light_grey")));
    const em::theme::Theme& light = em::theme::FindTheme(QStringLiteral("light_grey"));
    const QColor in = em::theme::Color(light, em::theme::Role::BgBubbleIn);
    QCOMPARE(ColourIn(r, QStringLiteral("m1"), kInLeft), in);
    QVERIFY(in != em::theme::Color(em::theme::DefaultTheme(), em::theme::Role::BgBubbleIn));
    QVERIFY(RowHasColour(r, QStringLiteral("m10"), em::theme::Color(light, em::theme::Role::FgBad)));
}

void WindowTimelineTest::PillsGiveTheirRowRoom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const int oneLine = em::BubbleDelegate::OneLineHeight(Timeline(r).font());
    const auto height = [&r](const QString& msgId) {
        return Timeline(r).visualRect(Model(r).index(RowOf(r, msgId), 0)).height();
    };
    QCOMPARE(height(QStringLiteral("m14")), oneLine);
    QVERIFY(height(QStringLiteral("m12")) > oneLine);
    QVERIFY(Timeline(r).visualRect(Model(r).index(0, 0)).height() < oneLine);
}

namespace {

em::TimelineRow& StoreRow(NotesWindow& r, const QString& msgId) {
    QList<em::TimelineRow>& rows = r.core.store.timeline.chats[kStubChatId].rows;
    return *std::ranges::find(rows, msgId, &em::TimelineRow::msgId);
}

int RowHeight(NotesWindow& r, const QString& msgId) {
    return Timeline(r).visualRect(Model(r).index(RowOf(r, msgId), 0)).height();
}

}  

void WindowTimelineTest::EditInTheSameSecondShowsTheNewText() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QString edited = QStringLiteral("m8");
    const int before = RowHeight(r, edited);
    StoreRow(r, edited).body = Says("Thursday works, 7 pm. And I will bring the minutes, the list of books and the "
                                    "notes from the other meeting, as we said on the phone last week.");
    r.window.FollowTimeline();
    QVERIFY(RowHeight(r, edited) > before);
    const QString wraps = QStringLiteral("m3");
    const int tall = RowHeight(r, wraps);
    StoreRow(r, wraps).deletedAt = 1;
    StoreRow(r, wraps).body = {};
    r.window.FollowTimeline();
    QVERIFY(RowHeight(r, wraps) < tall);
    QCOMPARE(Model(r).index(RowOf(r, wraps), 0).data().toString(), QStringLiteral("[message deleted]"));
}

void WindowTimelineTest::ScrollKeysMoveTheViewNotARow() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const int middle = Bar(r).maximum() / 2;
    Bar(r).setValue(middle);
    AddRow(r, "n1");
    QCOMPARE(Bar(r).value(), middle);
    QTest::keyClick(&Timeline(r), Qt::Key_Down);
    QCOMPARE(Bar(r).value(), middle + Bar(r).singleStep());
    QTest::keyClick(&Timeline(r), Qt::Key_Home);
    QCOMPARE(Bar(r).value(), 0);
    QTest::keyClick(&Timeline(r), Qt::Key_End);
    QCOMPARE(Bar(r).value(), Bar(r).maximum());
}

void WindowTimelineTest::TopRowGoneTheNextRowStays() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QModelIndex wraps = Model(r).index(RowOf(r, QStringLiteral("m3")), 0);
    Timeline(r).scrollTo(wraps, QAbstractItemView::PositionAtTop);
    Bar(r).setValue(Bar(r).value() + 1);
    QVERIFY(!View(r).NearBottom());
    QCOMPARE(Timeline(r).indexAt(QPoint(0, 0)), wraps);
    const QString next = QStringLiteral("m4");
    const int nextY = Timeline(r).visualRect(Model(r).index(RowOf(r, next), 0)).top();
    r.core.store.timeline.chats[kStubChatId].rows.removeIf(
        [](const em::TimelineRow& row) { return row.msgId == QLatin1StringView("m3"); });
    r.window.FollowTimeline();
    QCOMPARE(RowOf(r, QStringLiteral("m3")), -1);
    QCOMPARE(Timeline(r).visualRect(Model(r).index(RowOf(r, next), 0)).top(), nextY);
}

void WindowTimelineTest::EveryRowShownGoneGoesToTheBottom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Timeline(r).scrollTo(Model(r).index(RowOf(r, QStringLiteral("m3")), 0), QAbstractItemView::PositionAtTop);
    Bar(r).setValue(Bar(r).value() + 1);
    QVERIFY(!View(r).NearBottom());
    em::ChatTimeline fresh;
    constexpr int kRows = 40;
    for (int i = 0; i < kRows; ++i) {
        const QByteArray msgId = QByteArray("n") + QByteArray::number(i);
        fresh.rows.append(StubRow("text", "in", kRows - i, msgId.constData(), "", Says("A new row.")));
    }
    r.core.store.timeline.chats.insert(kStubChatId, fresh);
    r.window.FollowTimeline();
    QVERIFY(View(r).NearBottom());
    QVERIFY(!View(r).Unseen());
}

void WindowTimelineTest::TopOfTheViewAsksOlderRows() {
    NotesWindow r;
    em::ChatTimeline timeline;
    constexpr int kRows = 120;
    for (int i = 0; i < kRows; ++i) {
        const QByteArray msgId = QByteArray("r") + QByteArray::number(i);
        timeline.rows.append(StubRow("text", "in", kRows - i, msgId.constData(), "", Says("A row.")));
    }
    QVERIFY(OpenAlice(r, timeline));
    const auto olders = [&r] {
        qsizetype count = 0;
        for (const Sent& action : r.sent) {
            if (action.name == nr::Word(em::person_actions::kLoadOlder) &&
                action.args.value(QStringLiteral("chat_id")).toString() == kStubChatId) {
                ++count;
            }
        }
        return count;
    };
    QApplication::processEvents();
    QCOMPARE(olders(), 0);
    Bar(r).setValue(0);
    QApplication::processEvents();
    QCOMPARE(olders(), 1);
    Bar(r).setValue(1);
    QApplication::processEvents();
    QCOMPARE(olders(), 1);
    Bar(r).setValue(Bar(r).maximum());
    Bar(r).setValue(0);
    QApplication::processEvents();
    QCOMPARE(olders(), 2);
    r.core.store.timeline.chats[kStubChatId].rows.prepend(StubRow("text", "in", kRows + 1, "old", "", Says("Old.")));
    r.window.FollowTimeline();
    QApplication::processEvents();
    QCOMPARE(olders(), 3);
    Bar(r).setValue(Bar(r).maximum());
    Bar(r).setValue(0);
    QVERIFY(ClickChat(r, QStringLiteral("g-7d2e44")));
    QCOMPARE(r.core.store.timeline.openChat, QStringLiteral("g-7d2e44b0a1"));
    QApplication::processEvents();
    QCOMPARE(olders(), 4);
}

namespace {
const Area kArea{&MakeArea<WindowTimelineTest>};
}  

}  

#include "window_timeline_test.moc"
