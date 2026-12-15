
#include <QAction>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListView>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVariantAnimation>

#include <cstdlib>
#include <optional>
#include <string_view>

#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/search_bar.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowSearchTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void EnterLandsOnTheNewestMatchAndPulses();
    void EnterStepsOlderShiftEnterNewer();
    void ButtonsStepAsEnterAndShiftEnter();
    void HeaderButtonOpensTheBarWithTheFocus();
    void MenuSearchOpensTheBarOfItsChat();
    void EscClosesAndTheMessageBoxTakesTheFocus();
    void NotConnectedShowsNoResult();
    void AnotherChatClosesTheBar();
    void MatchAboveTheRowsHeldLandsWhenItsPageComes();
    void MatchLandsInTheMiddle();
    void TallBubbleShowsFromItsTop();
    void ChatTabKeepsItsStateAcrossSwitches();
};

namespace {

em::ChatView& View(NotesWindow& r) { return *r.window.findChild<em::ChatView*>(); }
em::SearchBar& Bar(NotesWindow& r) { return *r.window.findChild<em::SearchBar*>(); }
QLineEdit& Field(NotesWindow& r) { return *r.window.findChild<QLineEdit*>(QStringLiteral("messengerSearchField")); }
QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }

constexpr int kWaitMs = 2000;
constexpr qint64 kAnHour = 3600;
constexpr int kTallLines = 80;
constexpr qint64 kTallMinutesAgo = 400;
constexpr int kPadRows = 40;
constexpr qint64 kPadMinutesAgo = 1000;

QToolButton& Button(NotesWindow& r, const char* name) {
    return *r.window.findChild<QToolButton*>(QString::fromUtf8(name));
}

QRect RowRect(NotesWindow& r, const QString& msgId) {
    const auto* model = qobject_cast<const em::TimelineModel*>(Timeline(r).model());
    const qsizetype row = model->Keys().indexOf(em::TimelineModel::MsgKey(msgId));
    return row < 0 ? QRect() : Timeline(r).visualRect(model->index(static_cast<int>(row), 0));
}

bool Shown(NotesWindow& r, const QString& msgId) {
    return RowRect(r, msgId).intersects(Timeline(r).viewport()->rect());
}

bool Centred(NotesWindow& r, const QString& msgId) {
    return std::abs(RowRect(r, msgId).center().y() - Timeline(r).viewport()->rect().center().y()) <= 1;
}

em::ChatSearch Held(const NotesWindow& r) { return r.core.store.timeline.search.value_or(em::ChatSearch{}); }

qsizetype SearchesSent(const NotesWindow& r) {
    qsizetype count = 0;
    for (const QJsonObject& frame : r.core.outbox.haoma) {
        count += frame.value(QStringLiteral("type")).toString() == nr::Word(haoma::wire::kChatSearch) ? 1 : 0;
    }
    return count;
}

std::optional<QJsonObject> LastHaoma(const NotesWindow& r, std::string_view type) {
    for (auto frame = r.core.outbox.haoma.crbegin(); frame != r.core.outbox.haoma.crend(); ++frame) {
        if (frame->value(QStringLiteral("type")).toString() == nr::Word(type)) {
            return *frame;
        }
    }
    return std::nullopt;
}

void Reply(NotesWindow& r, std::string_view request, std::string_view type, const QJsonObject& payload) {
    const QJsonObject frame{{QStringLiteral("type"), nr::Word(type)},
                            {QStringLiteral("id"), LastHaoma(r, request).value_or(QJsonObject{}).value(QStringLiteral("id"))},
                            {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

bool OpenForSearch(NotesWindow& r, qsizetype& answered) {
    if (!OpenAlice(r)) {
        return false;
    }
    SearchConnected(r);
    answered = r.core.outbox.haoma.size();
    return true;
}

void Enter(NotesWindow& r, qsizetype& answered, const QString& query, Qt::KeyboardModifiers mods = {}) {
    if (Field(r).text() != query) {
        Field(r).setText(query);
    }
    QTest::keyClick(&Field(r), Qt::Key_Return, mods);
    AnswerSearches(r, answered);
    QApplication::processEvents();
}

}  

void WindowSearchTest::EnterLandsOnTheNewestMatchAndPulses() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    QVERIFY(!Bar(r).isHidden());
    QVERIFY(Field(r).hasFocus());
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("—/—"));
    Enter(r, answered, QStringLiteral("the"));
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("1/3"));
    const QString target = Held(r).target;
    QCOMPARE(target, Held(r).matches.at(0).msgId);
    QCOMPARE(View(r).PulseKey(), em::TimelineModel::MsgKey(target));
    QVERIFY(Shown(r, target));
}

void WindowSearchTest::EnterStepsOlderShiftEnterNewer() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Enter(r, answered, QStringLiteral("the"));
    const qsizetype searches = SearchesSent(r);
    Enter(r, answered, QStringLiteral("the"));
    QCOMPARE(SearchesSent(r), searches);
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("2/3"));
    const QString older = Held(r).matches.at(1).msgId;
    QCOMPARE(View(r).PulseKey(), em::TimelineModel::MsgKey(older));
    QVERIFY(Shown(r, older));
    Enter(r, answered, QStringLiteral("the"), Qt::ShiftModifier);
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("1/3"));
    Enter(r, answered, QStringLiteral("zzz"), Qt::ShiftModifier);
    QCOMPARE(SearchesSent(r), searches + 1);
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("0/0"));
}

void WindowSearchTest::ButtonsStepAsEnterAndShiftEnter() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Field(r).setText(QStringLiteral("the"));
    Button(r, "messengerSearchOlder").click();  
    AnswerSearches(r, answered);
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("1/3"));
    Button(r, "messengerSearchOlder").click();
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("2/3"));
    Button(r, "messengerSearchNewer").click();
    Button(r, "messengerSearchNewer").click();  
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("3/3"));
    QVERIFY(Field(r).hasFocus());
}

void WindowSearchTest::HeaderButtonOpensTheBarWithTheFocus() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QVERIFY(Bar(r).isHidden());
    Button(r, "messengerChatSearchButton").click();
    QVERIFY(!Bar(r).isHidden());
    QVERIFY(Field(r).hasFocus());
    QCOMPARE(Held(r).chatId, kStubChatId);
}

void WindowSearchTest::MenuSearchOpensTheBarOfItsChat() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    RightClickHeader(r);
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    QAction* search = Item(ShownMenu(), QStringLiteral("Search…"));
    QVERIFY(search != nullptr);
    search->trigger();
    QVERIFY(!Bar(r).isHidden());
    QCOMPARE(Held(r).chatId, kStubChatId);
    ShownMenu()->close();
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() == nullptr; }, kWaitMs));

    const QString carol = QStringLiteral("c-carol");
    QVERIFY(RightClickRow(r, QStringLiteral("Carol")));
    QVERIFY(QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs));
    Item(ShownMenu(), QStringLiteral("Search…"))->trigger();
    QCOMPARE(r.core.store.timeline.openChat, carol);
    QCOMPARE(Held(r).chatId, carol);
    QCOMPARE(View(r).ChatId(), carol);
    QVERIFY(!Bar(r).isHidden());
    QVERIFY(Field(r).hasFocus());
}

void WindowSearchTest::EscClosesAndTheMessageBoxTakesTheFocus() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Enter(r, answered, QStringLiteral("the"));
    QTest::keyClick(&Field(r), Qt::Key_Escape);
    QVERIFY(Bar(r).isHidden());
    QVERIFY(!r.core.store.timeline.search.has_value());
    QVERIFY(r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"))->hasFocus());
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    QVERIFY(Field(r).text().isEmpty());
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("—/—"));
    auto* pulse = View(r).findChild<QVariantAnimation*>();
    pulse->setCurrentTime(pulse->duration());  
    QVERIFY(View(r).PulseKey().isEmpty());
    Enter(r, answered, QStringLiteral("the"));
    QVERIFY(!View(r).PulseKey().isEmpty());
}

void WindowSearchTest::NotConnectedShowsNoResult() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Field(r).setText(QStringLiteral("the"));
    QTest::keyClick(&Field(r), Qt::Key_Return);
    QCOMPARE(SearchesSent(r), 0);
    QCOMPARE(Bar(r).CounterText(), QStringLiteral("—/—"));
}

void WindowSearchTest::AnotherChatClosesTheBar() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    QVERIFY(ClickChat(r, QStringLiteral("Carol")));
    QVERIFY(Bar(r).isHidden());
    QVERIFY(!r.core.store.timeline.search.has_value());
}

void WindowSearchTest::MatchAboveTheRowsHeldLandsWhenItsPageComes() {
    NotesWindow r;
    qsizetype answered = 0;
    QVERIFY(OpenForSearch(r, answered));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Field(r).setText(QStringLiteral("old"));
    QTest::keyClick(&Field(r), Qt::Key_Return);
    const QString old = QStringLiteral("m-old");
    const qint64 oldTs = r.core.store.timeline.chats.value(kStubChatId).rows.constFirst().displayTs - kAnHour;
    Reply(r, haoma::wire::kChatSearch, haoma::wire::kChatSearched,
          {{QStringLiteral("chat_id"), kStubChatId},
           {QStringLiteral("query"), QStringLiteral("old")},
           {QStringLiteral("matches"),
            QJsonArray{QJsonObject{{QStringLiteral("msg_id"), old}, {QStringLiteral("display_ts"), oldTs}}}}});
    QVERIFY(View(r).PulseKey().isEmpty());
    QVERIFY(LastHaoma(r, haoma::wire::kListTimeline).has_value());
    Reply(r, haoma::wire::kListTimeline, haoma::wire::kTimelinePage,
          {{QStringLiteral("peer_id"), QStringLiteral("p-alice")},
           {QStringLiteral("has_more"), true},
           {QStringLiteral("events"),
            QJsonArray{QJsonObject{{QStringLiteral("recv_seq"), 1},
                                   {QStringLiteral("chat_id"), kStubChatId},
                                   {QStringLiteral("direction"), QStringLiteral("in")},
                                   {QStringLiteral("kind"), QStringLiteral("text")},
                                   {QStringLiteral("display_ts"), oldTs},
                                   {QStringLiteral("msg_id"), old},
                                   {QStringLiteral("body"), Says("An old note")}}}}});
    QApplication::processEvents();
    QCOMPARE(View(r).PulseKey(), em::TimelineModel::MsgKey(old));
    QVERIFY(Shown(r, old));
}

void WindowSearchTest::MatchLandsInTheMiddle() {
    NotesWindow r;
    em::ChatTimeline timeline = StubTimeline();
    QList<em::TimelineRow> older;
    for (int n = 0; n < kPadRows; ++n) {
        older.append(StubRow("text", "in", kPadMinutesAgo - n, "", "", Says("Some words")));
        if (n == kPadRows / 2) {
            older.append(StubRow("text", "in", kPadMinutesAgo - n, "m-needle", "", Says("The needle")));
        }
    }
    timeline.rows = older + timeline.rows;
    QVERIFY(OpenAlice(r, timeline));
    SearchConnected(r);
    qsizetype answered = r.core.outbox.haoma.size();
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Enter(r, answered, QStringLiteral("needle"));
    QCOMPARE(View(r).PulseKey(), em::TimelineModel::MsgKey(QStringLiteral("m-needle")));
    QVERIFY2(Centred(r, QStringLiteral("m-needle")),
             qPrintable(QStringLiteral("row %1, the view's middle %2")
                            .arg(RowRect(r, QStringLiteral("m-needle")).center().y())
                            .arg(Timeline(r).viewport()->rect().center().y())));
}

void WindowSearchTest::TallBubbleShowsFromItsTop() {
    NotesWindow r;
    em::ChatTimeline timeline = StubTimeline();
    QString tall = QStringLiteral("Tall");
    for (int line = 0; line < kTallLines; ++line) {
        tall += QStringLiteral("\nline");
    }
    timeline.rows.prepend(StubRow("text", "in", kTallMinutesAgo, "m-tall", "", {{QStringLiteral("text"), tall}}));
    QVERIFY(OpenAlice(r, timeline));
    SearchConnected(r);
    qsizetype answered = r.core.outbox.haoma.size();
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Enter(r, answered, QStringLiteral("tall"));
    QCOMPARE(View(r).PulseKey(), em::TimelineModel::MsgKey(QStringLiteral("m-tall")));
    const QRect rect = RowRect(r, QStringLiteral("m-tall"));
    QVERIFY(rect.height() > Timeline(r).viewport()->height());
    QCOMPARE(rect.top(), 0);
}

void WindowSearchTest::ChatTabKeepsItsStateAcrossSwitches() {
    NotesWindow r;
    em::ChatTimeline timeline = StubTimeline();
    QString tall = QStringLiteral("Tall");
    for (int line = 0; line < kTallLines; ++line) {
        tall += QStringLiteral("\nline");
    }
    timeline.rows.prepend(StubRow("text", "in", kTallMinutesAgo, "m-tall", "", {{QStringLiteral("text"), tall}}));
    QVERIFY(OpenAlice(r, timeline));
    SearchConnected(r);
    qsizetype answered = r.core.outbox.haoma.size();
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    Enter(r, answered, QStringLiteral("tall"));
    auto& compose = *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
    QTest::keyClicks(&compose, "half a reply");
    QApplication::processEvents();
    const int place = Timeline(r).verticalScrollBar()->value();
    QVERIFY(place < Timeline(r).verticalScrollBar()->maximum());
    const qsizetype searches = SearchesSent(r);

    auto& tabs = *r.window.findChild<QTabWidget*>(QStringLiteral("messengerTabs"));
    Button(r, "messengerContactsButton").click();
    Button(r, "messengerSettingsButton").click();
    QApplication::processEvents();
    QVERIFY(!View(r).isVisible());
    QTest::mouseClick(tabs.tabBar(), Qt::LeftButton, {}, tabs.tabBar()->tabRect(0).center());
    QApplication::processEvents();

    QVERIFY(View(r).isVisible());
    QCOMPARE(Timeline(r).verticalScrollBar()->value(), place);
    QCOMPARE(RowRect(r, QStringLiteral("m-tall")).top(), 0);
    QCOMPARE(compose.toPlainText(), QStringLiteral("half a reply"));
    QVERIFY(Bar(r).isVisible());
    QCOMPARE(Field(r).text(), QStringLiteral("tall"));
    QCOMPARE(SearchesSent(r), searches);
}

namespace {
const Area kArea{&MakeArea<WindowSearchTest>};
}  

}  

#include "window_search_test.moc"
