
#include <QListView>
#include <QScrollBar>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QWidget>

#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowReadGateTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ActivationReachesTheStore();
    void ChatOpensAtTheBottomThroughTheView();
    void OpenChatClickedAgainSaysItsPlace();
    void ScrollUpAndDownReachTheStoreOnce();
    void ChatTabShownReachesTheStore();
};

namespace {

constexpr int kWaitMs = 2000;

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
QScrollBar& Bar(NotesWindow& r) { return *Timeline(r).verticalScrollBar(); }
int HalfABubble(NotesWindow& r) { return em::BubbleDelegate::OneLineHeight(Timeline(r).font()) / 2; }

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    qsizetype count = 0;
    for (const Sent& sent : r.sent) {
        count += sent.name == nr::Word(action) ? 1 : 0;
    }
    return count;
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

}  

void WindowReadGateTest::ActivationReachesTheStore() {
    NotesWindow r;
    QVERIFY(Activate(r));
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.lock.windowActive; }, kWaitMs));
    QWidget other;
    other.show();
    other.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    QVERIFY2(QTest::qWaitFor([&] { return !r.core.store.lock.windowActive; }, kWaitMs), "still active");
    QVERIFY(Activate(r));
    QVERIFY2(QTest::qWaitFor([&] { return r.core.store.lock.windowActive; }, kWaitMs), "still inactive");
}

void WindowReadGateTest::ChatOpensAtTheBottomThroughTheView() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
    const Sent* bottom = LastSent(r, em::person_actions::kScrollToBottom);
    QVERIFY(bottom != nullptr);
    QCOMPARE(bottom->args.value(QStringLiteral("chat_id")).toString(), kStubChatId);
    QCOMPARE(SentCount(r, em::person_actions::kScrollUp), 0);
}

void WindowReadGateTest::OpenChatClickedAgainSaysItsPlace() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
    QApplication::processEvents();
    const qsizetype downs = SentCount(r, em::person_actions::kScrollToBottom);
    QVERIFY(ClickChat(r, kStubChatName));
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
    QCOMPARE(SentCount(r, em::person_actions::kScrollToBottom), downs + 1);
}

void WindowReadGateTest::ScrollUpAndDownReachTheStoreOnce() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
    const qsizetype downs = SentCount(r, em::person_actions::kScrollToBottom);
    Bar(r).setValue(Bar(r).maximum() - HalfABubble(r) - 1);
    QVERIFY(QTest::qWaitFor([&] { return !r.core.store.timeline.gate.atBottom; }, kWaitMs));
    Bar(r).setValue(0);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kScrollUp), 1);
    Bar(r).setValue(Bar(r).maximum());
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
    QCOMPARE(SentCount(r, em::person_actions::kScrollToBottom), downs + 1);
}

void WindowReadGateTest::ChatTabShownReachesTheStore() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QTest::mouseClick(r.window.findChild<QToolButton*>(QStringLiteral("messengerContactsButton")), Qt::LeftButton);
    QVERIFY(QTest::qWaitFor([&] { return !r.core.store.timeline.gate.chatTabShown; }, kWaitMs));
    QCOMPARE(LastSent(r, em::person_actions::kSwitchTab)->args.value(QStringLiteral("section")).toString(),
             QStringLiteral("contacts"));
    QTabBar* bar = r.window.findChild<QTabWidget*>(QStringLiteral("messengerTabs"))->tabBar();
    QTest::mouseClick(bar, Qt::LeftButton, {}, bar->tabRect(0).center());
    QVERIFY(QTest::qWaitFor([&] { return r.core.store.timeline.gate.chatTabShown; }, kWaitMs));
    QCOMPARE(LastSent(r, em::person_actions::kSwitchTab)->args.value(QStringLiteral("section")).toString(),
             QStringLiteral("chat"));
}

namespace {
const Area kArea{&MakeArea<WindowReadGateTest>};
}  

}  

#include "window_read_gate_test.moc"
