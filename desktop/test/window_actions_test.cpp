
#include <QAction>
#include <QContextMenuEvent>
#include <QDialog>
#include <QFontMetricsF>
#include <QJsonObject>
#include <QLabel>
#include <QListView>
#include <QLoggingCategory>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QToolButton>

#include "src/app/panic_keys.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowActionsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void MenuOffersReplyByRow();
    void BannerFollowsTheStagedReply();
    void ReplyLineCutsAtFortyAndKeepsAnEmojiWhole();
    void CloseAndEscCancelTheReply();
    void EscThatCancelsCountsTowardThePanic();
    void ChipIsHitAndItsClickOpensTheReply();
    void ChipFitsItsQuoteAtEachZoom();
    void ChipShowsThreeLinesAtMost();
    void MissShowsTheChipsQuote();
    void MissOfAnotherRowOrChatShowsNothing();
    void OriginalMessageClosesAtAChatChangeAndALock();
    void MenuOffersEditByRow();
    void EditModeSavesAndCancels();
    void SoftLockKeepsTheEditInTheBox();
    void UpInAnEmptyBoxEditsTheLastOwnMessage();
    void DeleteDuringAnEditKeepsItAndSaveRefuses();
    void OriginalMessageClosesWithItsReplyRow();
    void TypingLogsNoReadyLinePerKey();
    void SavingKeepsTheBoxReadOnly();
};

namespace {

constexpr int kWaitMs = 2000;
constexpr int kPanicWaitMs = 5000;
constexpr qint64 kReplyMinutesAgo = 5;
constexpr qsizetype kReplyChars = 40;
constexpr qsizetype kLongText = 50;
constexpr int kScanStep = 2;

constexpr QLatin1StringView kQuote{"Old quote from before"};

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
const em::BubbleDelegate& Bubbles(NotesWindow& r) {
    return *qobject_cast<const em::BubbleDelegate*>(Timeline(r).itemDelegate());
}
QPlainTextEdit& Box(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}
QWidget* Banner(NotesWindow& r) { return r.window.findChild<QWidget*>(QStringLiteral("messengerComposeBanner")); }
QString BannerText(NotesWindow& r) {
    return r.window.findChild<QLabel*>(QStringLiteral("messengerBannerText"))->text();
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

QString ChipAt(NotesWindow& r, const QPoint& pos) {
    QListView& list = Timeline(r);
    const QModelIndex index = list.indexAt(pos);
    return Bubbles(r).ChipAt(list.font(), index.row(), pos - list.visualRect(index).topLeft());
}

std::optional<QPoint> ChipPoint(NotesWindow& r, const QString& msgId) {
    const QRect bubble = BubbleOf(r, msgId);
    for (int y = bubble.top(); y <= bubble.bottom(); y += kScanStep) {
        for (int x = bubble.left(); x <= bubble.right(); x += kScanStep) {
            if (!ChipAt(r, QPoint(x, y)).isEmpty()) {
                return QPoint(x, y);
            }
        }
    }
    return std::nullopt;
}

bool ClickChip(NotesWindow& r, const QString& msgId) {
    const std::optional<QPoint> chip = ChipPoint(r, msgId);
    if (!chip.has_value()) {
        return false;
    }
    QTest::mouseClick(Timeline(r).viewport(), Qt::LeftButton, {}, chip.value_or(QPoint()));
    QApplication::processEvents();
    return true;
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

QAction* ReplyItem(QMenu* menu) { return menu->findChild<QAction*>(QStringLiteral("messengerReplyAction")); }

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

QDialog* Original(NotesWindow& r) {
    for (QDialog* dialog : r.window.findChildren<QDialog*>(QStringLiteral("originalMessage"))) {
        if (dialog->isVisible()) {
            return dialog;
        }
    }
    return nullptr;
}

QString OriginalText(QDialog* dialog) {
    return dialog->findChild<QLabel*>(QStringLiteral("originalMessageText"))->text();
}

void StartReply(NotesWindow& r, const QString& msgId) {
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kStartReply, Ids(msgId));
    QApplication::processEvents();
}

void Redraw(NotesWindow& r, const QString& chatId) {
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kCancelReply,
                               {{QStringLiteral("chat_id"), chatId}});
    QApplication::processEvents();
}

void Miss(NotesWindow& r, const QString& chatId, const QString& msgId) {
    em::ReplyMiss& miss = r.core.store.timeline.replyMiss;
    miss.chatId = chatId;
    miss.msgId = msgId;
    ++miss.count;
}

}  

void WindowActionsTest::MenuOffersReplyByRow() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    for (const char* msgId : {"m1", "m2"}) {
        QMenu* menu = MenuOf(r, QString::fromLatin1(msgId));
        QVERIFY2(menu != nullptr, msgId);
        QVERIFY2(ReplyItem(menu) != nullptr && ReplyItem(menu)->isEnabled(), msgId);
        QVERIFY(CloseMenu(r, menu));
    }
    QCOMPARE(MenuOf(r, QStringLiteral("m9")), nullptr);
    QCOMPARE(MenuOf(r, QStringLiteral("m10")), nullptr);

    FocusOff(r);
    QMenu* menu = MenuOf(r, QStringLiteral("m1"));
    QVERIFY(menu != nullptr);
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(ReplyItem(menu)).center());
    QApplication::processEvents();
    const Sent* sent = LastSent(r, em::person_actions::kStartReply);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, Ids(QStringLiteral("m1")));
    QVERIFY(BackToWindow(r));
    QVERIFY(QTest::qWaitFor([&r] { return Box(r).hasFocus(); }, kWaitMs));
    QVERIFY(!Banner(r)->isHidden());
}

void WindowActionsTest::BannerFollowsTheStagedReply() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(Banner(r)->isHidden());
    StartReply(r, QStringLiteral("m1"));
    QVERIFY(r.core.store.drafts.replies.contains(kStubChatId));
    const QString line = em::ComposeBar::ReplyLine(r.core.store.drafts.replies.value(kStubChatId).text);
    QVERIFY(Banner(r)->isVisible());
    QCOMPARE(BannerText(r), line);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QVERIFY(Banner(r)->isHidden());
    QApplication::processEvents();
    QVERIFY(Banner(r)->isHidden());
    QVERIFY(ClickChat(r, kStubChatName));
    NoOlderPage(r);
    QApplication::processEvents();
    QVERIFY(Banner(r)->isVisible());
    QCOMPARE(BannerText(r), line);
}

void WindowActionsTest::ReplyLineCutsAtFortyAndKeepsAnEmojiWhole() {
    const QString prefix = QStringLiteral("Reply: ");
    const QString ellipsis = QStringLiteral("…");
    QCOMPARE(em::ComposeBar::ReplyLine(QString(kLongText, QLatin1Char('a'))),
             prefix + QString(kReplyChars, QLatin1Char('a')) + ellipsis);
    QCOMPARE(em::ComposeBar::ReplyLine(QString(kReplyChars, QLatin1Char('a'))),
             prefix + QString(kReplyChars, QLatin1Char('a')));
    QCOMPARE(em::ComposeBar::ReplyLine(QStringLiteral("one\ntwo\nthree")), prefix + QStringLiteral("one two three"));
    const QString before(kReplyChars - 1, QLatin1Char('a'));
    QCOMPARE(em::ComposeBar::ReplyLine(before + QStringLiteral("😀b")), prefix + before + ellipsis);
}

void WindowActionsTest::CloseAndEscCancelTheReply() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    StartReply(r, QStringLiteral("m1"));
    auto* close = r.window.findChild<QToolButton*>(QStringLiteral("messengerBannerCancel"));
    QVERIFY(close != nullptr && close->isVisible());
    QCOMPARE(close->toolTip(), QStringLiteral("Cancel reply"));
    QTest::mouseClick(close, Qt::LeftButton);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kCancelReply), 1);
    QCOMPARE(LastSent(r, em::person_actions::kCancelReply)->args, QJsonObject({{QStringLiteral("chat_id"), kStubChatId}}));
    QVERIFY(Banner(r)->isHidden());

    StartReply(r, QStringLiteral("m2"));
    QVERIFY(Banner(r)->isVisible());
    QTest::keyClick(&Box(r), Qt::Key_Escape);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kCancelReply), 2);
    QVERIFY(Banner(r)->isHidden());
    QTest::keyClick(&Box(r), Qt::Key_Escape);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kCancelReply), 2);
}

void WindowActionsTest::EscThatCancelsCountsTowardThePanic() {
    NotesWindow r;
    const em::PanicKeys keys(*QCoreApplication::instance(), [&r] { r.core.System(em::system_events::kTripleEscape); });
    QVERIFY(OpenReplies(r));
    StartReply(r, QStringLiteral("m1"));
    Box(r).setFocus();
    QVERIFY(Box(r).hasFocus());
    QTest::keyClick(r.window.windowHandle(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kCancelReply), 1);
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Messenger);
    QTest::keyClick(r.window.windowHandle(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Messenger);
    QTest::keyClick(r.window.windowHandle(), Qt::Key_Escape);
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.lock.screen == em::screens::Screen::Cover; }, kPanicWaitMs));
}

void WindowActionsTest::ChipIsHitAndItsClickOpensTheReply() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(!ChipPoint(r, QStringLiteral("m12")).has_value());
    const std::optional<QPoint> chip = ChipPoint(r, QStringLiteral("r1"));
    QVERIFY(chip.has_value());
    const QPoint on = chip.value_or(QPoint());
    QCOMPARE(ChipAt(r, on), QStringLiteral("m2"));
    const QRect bubble = BubbleOf(r, QStringLiteral("r1"));
    QCOMPARE(ChipAt(r, QPoint(bubble.center().x(), bubble.bottom() - kScanStep)), QString());
    QVERIFY(ChipPoint(r, QStringLiteral("r1")) == chip);

    QTest::mouseClick(Timeline(r).viewport(), Qt::LeftButton, {}, on);
    QApplication::processEvents();
    const Sent* sent = LastSent(r, em::person_actions::kOpenReply);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, Ids(QStringLiteral("m2")));

    const QPoint again = ChipPoint(r, QStringLiteral("r1")).value_or(QPoint());
    const QRect off = BubbleOf(r, QStringLiteral("r1"));
    QTest::mousePress(Timeline(r).viewport(), Qt::LeftButton, {}, again);
    QTest::mouseRelease(Timeline(r).viewport(), Qt::LeftButton, {}, QPoint(off.center().x(), off.bottom() - kScanStep));
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kOpenReply), 1);
}

namespace {

constexpr QLatin1StringView kWideQuote{"See you at the old usual place on Thursday"};
constexpr QLatin1StringView kShortQuote{"Ok"};

em::ChatTimeline ChipTimeline() {
    em::ChatTimeline chat = StubTimeline();
    chat.rows.append(ReplyRow({.msgId = "c1", .quoted = "m2", .quote = "See you at the old usual place on Thursday"}));
    em::TimelineRow longText = ReplyRow({.msgId = "c2", .quoted = "m2", .quote = "Ok"});
    longText.body.insert(QStringLiteral("text"), QStringLiteral("Good. I will bring the minutes from last time, the "
                                                                "list of books we talked about and the old photos."));
    chat.rows.append(longText);
    chat.rows.append(ReplyRow({.msgId = "c3", .quoted = "m2", .quote = "one\ntwo\nthree\nfour\nfive"}));
    chat.rows.append(ReplyRow({.msgId = "c4", .quoted = "m2", .quote = "first\nsecond"}));
    chat.rows.append(ReplyRow({.msgId = "c5", .quoted = "m2", .quote = "a\nb\nc\n\n"}));
    chat.rows.append(ReplyRow({.msgId = "c6", .quoted = "m2", .quote = "a\n\n\nb"}));
    return chat;
}

QList<QFont> ZoomFonts(const QFont& base) {
    QList<QFont> fonts;
    for (const double zoom : {1.0, 1.25, 1.5, 2.0}) {
        QFont font = base;
        font.setPointSizeF(base.pointSizeF() * zoom);
        fonts.append(font);
    }
    constexpr int kPixels = 22;
    QFont pixels = base;
    pixels.setPixelSize(kPixels);
    fonts.append(pixels);
    return fonts;
}

}  

void WindowActionsTest::ChipFitsItsQuoteAtEachZoom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r, ChipTimeline()));
    QListView& list = Timeline(r);
    for (const QFont& font : ZoomFonts(list.font())) {
        list.setFont(font);
        QApplication::processEvents();
        const int wide = RowOf(r, QStringLiteral("c1"));
        const em::BubbleDelegate::Chip chip = Bubbles(r).ChipOf(font, wide);
        QCOMPARE(chip.lines, QStringList{kWideQuote});
        const int advance = static_cast<int>(std::ceil(QFontMetricsF(chip.font).horizontalAdvance(kWideQuote)));
        QVERIFY2(chip.inside.width() >= advance, qPrintable(QStringLiteral("%1 < %2").arg(chip.inside.width()).arg(advance)));
        const QRect bubble = Bubbles(r).BubblePlace(font, wide);
        const int pad = chip.place.left() - bubble.left();
        QCOMPARE(bubble.width(), chip.place.width() + (2 * pad));
        QVERIFY(Bubbles(r).TextPlace(font, wide).width() <= chip.place.width());

        const int under = RowOf(r, QStringLiteral("c2"));
        const em::BubbleDelegate::Chip small = Bubbles(r).ChipOf(font, under);
        QCOMPARE(small.lines, QStringList{kShortQuote});
        QCOMPARE(small.place.width(), Bubbles(r).TextPlace(font, under).width());
        QCOMPARE(Bubbles(r).BubblePlace(font, under).width(), small.place.width() + (2 * pad));
    }
}

void WindowActionsTest::ChipShowsThreeLinesAtMost() {
    NotesWindow r;
    QVERIFY(OpenAlice(r, ChipTimeline()));
    QListView& list = Timeline(r);
    for (const QFont& font : ZoomFonts(list.font())) {
        list.setFont(font);
        QApplication::processEvents();
        const int five = RowOf(r, QStringLiteral("c3"));
        const em::BubbleDelegate::Chip three = Bubbles(r).ChipOf(font, five);
        QCOMPARE(three.lines, (QStringList{QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three…")}));
        const int lineHeight = QFontMetrics(three.font).height();
        QCOMPARE(three.inside.height(), 3 * lineHeight);
        QVERIFY(three.place.contains(three.inside));
        QVERIFY(three.place.bottom() < Bubbles(r).TextPlace(font, five).top());

        const int two = RowOf(r, QStringLiteral("c4"));
        const em::BubbleDelegate::Chip pair = Bubbles(r).ChipOf(font, two);
        QCOMPARE(pair.lines, (QStringList{QStringLiteral("first"), QStringLiteral("second")}));
        QCOMPARE(pair.inside.height(), 2 * lineHeight);
        QCOMPARE(pair.place.height() - pair.inside.height(), three.place.height() - three.inside.height());
        QCOMPARE(pair.inside.top() - pair.place.top(), three.inside.top() - three.place.top());

        const em::BubbleDelegate::Chip trailing = Bubbles(r).ChipOf(font, RowOf(r, QStringLiteral("c5")));
        QCOMPARE(trailing.lines, (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
        const em::BubbleDelegate::Chip inner = Bubbles(r).ChipOf(font, RowOf(r, QStringLiteral("c6")));
        QCOMPARE(inner.lines, (QStringList{QStringLiteral("a"), QString(), QStringLiteral("…")}));
    }
}

void WindowActionsTest::MissShowsTheChipsQuote() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    FocusOff(r);
    QVERIFY(ClickChip(r, QStringLiteral("r2")));
    QPointer<QDialog> dialog = Original(r);
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Original message"));
    QCOMPARE(OriginalText(dialog), kQuote);
    const auto* label = dialog->findChild<QLabel*>(QStringLiteral("originalMessageText"));
    QVERIFY(label != nullptr);
    QVERIFY(!(label->textInteractionFlags() & (Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard)));
    QVERIFY(label->actions().isEmpty());
    QCOMPARE(label->focusPolicy(), Qt::NoFocus);
    QTest::keyClick(dialog, Qt::Key_Escape);
    QApplication::processEvents();
    QCOMPARE(Original(r), nullptr);
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    QVERIFY(QTest::qWaitFor([&r] { return Box(r).hasFocus(); }, kWaitMs));

    Redraw(r, kStubChatId);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QVERIFY(ClickChat(r, kStubChatName));
    NoOlderPage(r);
    QApplication::processEvents();
    QCOMPARE(Original(r), nullptr);

    FocusOff(r);
    QVERIFY(ClickChip(r, QStringLiteral("r3")));
    dialog = Original(r);
    QVERIFY(dialog != nullptr);
    QCOMPARE(OriginalText(dialog), QStringLiteral("(empty)"));
    auto* close = dialog->findChild<QPushButton*>(QStringLiteral("originalMessageClose"));
    QVERIFY(close != nullptr);
    QTest::mouseClick(close, Qt::LeftButton);
    QApplication::processEvents();
    QCOMPARE(Original(r), nullptr);
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    QVERIFY(QTest::qWaitFor([&r] { return Box(r).hasFocus(); }, kWaitMs));
}

void WindowActionsTest::MissOfAnotherRowOrChatShowsNothing() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(ClickChip(r, QStringLiteral("r1")));
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kOpenReply, Ids(QStringLiteral("gone")));
    QApplication::processEvents();
    QVERIFY(r.core.store.timeline.replyMiss.count > 0);
    QCOMPARE(Original(r), nullptr);

    r.core.store.session.haomaConnected = false;
    QVERIFY(ClickChip(r, QStringLiteral("r2")));
    Miss(r, QStringLiteral("c-bob"), QStringLiteral("gone"));
    Redraw(r, kStubChatId);
    QCOMPARE(Original(r), nullptr);

    QVERIFY(ClickChip(r, QStringLiteral("r2")));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QApplication::processEvents();
    Miss(r, kStubChatId, QStringLiteral("gone"));
    Redraw(r, QStringLiteral("c-bob"));
    QCOMPARE(Original(r), nullptr);
    QVERIFY(ClickChat(r, kStubChatName));
    NoOlderPage(r);
    QApplication::processEvents();
    QCOMPARE(Original(r), nullptr);
}

void WindowActionsTest::OriginalMessageClosesAtAChatChangeAndALock() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(ClickChip(r, QStringLiteral("r2")));
    QVERIFY(Original(r) != nullptr);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QApplication::processEvents();
    QCOMPARE(Original(r), nullptr);
    QVERIFY(BackToWindow(r));

    QVERIFY(ClickChat(r, kStubChatName));
    NoOlderPage(r);
    QApplication::processEvents();
    QVERIFY(ClickChip(r, QStringLiteral("r2")));
    QPointer<QDialog> dialog = Original(r);
    QVERIFY(dialog != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(dialog != nullptr);
    QVERIFY(!dialog->isVisible());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog.isNull());
    QVERIFY(BackToWindow(r));
}

namespace {

QAction* EditItem(QMenu* menu) { return menu->findChild<QAction*>(QStringLiteral("messengerEditAction")); }

void StartEdit(NotesWindow& r, const QString& msgId) {
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kStartEdit, Ids(msgId));
    QApplication::processEvents();
}

QLabel* Refused(NotesWindow& r) { return r.window.findChild<QLabel*>(QStringLiteral("messengerEditRefused")); }

em::OpenEdit Open(const NotesWindow& r) { return r.core.store.drafts.edit.value_or(em::OpenEdit{}); }

constexpr qint64 kMinutesPerHour = 60;
constexpr qint64 kOldMinutes = 25 * kMinutesPerHour;

QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
    CapturedLog().append(message);
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

qsizetype LoggedCount(const QString& part) {
    return std::ranges::count_if(CapturedLog(), [&part](const QString& line) { return line.contains(part); });
}

em::TimelineRow HeldRow(NotesWindow& r, const QString& msgId) {
    for (const em::TimelineRow& row : r.core.store.timeline.chats.value(kStubChatId).rows) {
        if (row.msgId == msgId) {
            return row;
        }
    }
    return {};
}

}  

void WindowActionsTest::MenuOffersEditByRow() {
    NotesWindow r;
    em::ChatTimeline chat = ReplyTimeline();
    chat.rows.prepend(StubRow("text", "out", kOldMinutes, "old", "read", Says("An old own text.")));
    QVERIFY(OpenAlice(r, chat));
    SearchConnected(r);
    NoOlderPage(r);
    QMenu* menu = MenuOf(r, QStringLiteral("m1"));
    QVERIFY(menu != nullptr && EditItem(menu) != nullptr);
    QVERIFY(!EditItem(menu)->isEnabled());
    QVERIFY(CloseMenu(r, menu));

    FocusOff(r);
    menu = MenuOf(r, QStringLiteral("old"));
    QVERIFY(menu != nullptr && EditItem(menu) != nullptr);
    QVERIFY(!EditItem(menu)->isEnabled());
    QVERIFY(CloseMenu(r, menu));

    FocusOff(r);
    menu = MenuOf(r, QStringLiteral("m2"));
    QVERIFY(menu != nullptr && EditItem(menu)->isEnabled());
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(EditItem(menu)).center());
    QApplication::processEvents();
    const Sent* sent = LastSent(r, em::person_actions::kStartEdit);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, Ids(QStringLiteral("m2")));
    QVERIFY(BackToWindow(r));
    QVERIFY(QTest::qWaitFor([&r] { return Box(r).hasFocus(); }, kWaitMs));
}

void WindowActionsTest::EditModeSavesAndCancels() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QTest::keyClicks(&Box(r), QStringLiteral("draft"));
    StartReply(r, QStringLiteral("m1"));
    StartEdit(r, QStringLiteral("m2"));
    QVERIFY(r.core.store.drafts.edit.has_value());
    const QString before = Open(r).before;
    QVERIFY(Banner(r)->isVisible());
    QCOMPARE(BannerText(r), em::ComposeBar::EditLine(before));
    QCOMPARE(Box(r).toPlainText(), before);
    QCOMPARE(Box(r).placeholderText(), QStringLiteral("Edit message…"));
    QCOMPARE(r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeSend"))->toolTip(),
             QStringLiteral("Save edit"));
    QCOMPARE(r.window.findChild<QToolButton*>(QStringLiteral("messengerBannerCancel"))->toolTip(),
             QStringLiteral("Cancel edit"));

    QTest::keyClicks(&Box(r), QStringLiteral(" new"));
    QTest::keyClick(&Box(r), Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kEditMessage), 1);
    QJsonObject args = Ids(QStringLiteral("m2"));
    args.insert(QStringLiteral("text"), before + QStringLiteral(" new"));
    QCOMPARE(LastSent(r, em::person_actions::kEditMessage)->args, args);
    QCOMPARE(Box(r).toPlainText(), before + QStringLiteral(" new"));
    QVERIFY(r.core.store.drafts.edit && Open(r).saving);
    QTest::keyClick(&Box(r), Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kEditMessage), 1);

    QTest::keyClick(&Box(r), Qt::Key_Escape);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kCancelEdit), 1);
    QVERIFY(!r.core.store.drafts.edit.has_value());
    QVERIFY(Banner(r)->isHidden());
    QCOMPARE(Box(r).toPlainText(), QStringLiteral("draft"));
}

void WindowActionsTest::SoftLockKeepsTheEditInTheBox() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QTest::keyClicks(&Box(r), QStringLiteral("draft"));
    StartEdit(r, QStringLiteral("m2"));
    QVERIFY(r.core.store.drafts.edit.has_value());
    const QString before = Open(r).before;
    QTest::keyClicks(&Box(r), QStringLiteral(" new"));
    QApplication::processEvents();
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("idle")}});
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(Messenger(r), nullptr);
    OpenMessenger(r);
    QApplication::processEvents();
    QVERIFY(ClickChat(r, kStubChatName));
    QApplication::processEvents();
    QVERIFY(Banner(r)->isVisible());
    QCOMPARE(BannerText(r), em::ComposeBar::EditLine(before));
    QVERIFY(BannerText(r).startsWith(QStringLiteral("Editing: ")));
    QCOMPARE(Box(r).toPlainText(), before + QStringLiteral(" new"));
}

void WindowActionsTest::UpInAnEmptyBoxEditsTheLastOwnMessage() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    StartReply(r, QStringLiteral("m1"));
    QVERIFY(Banner(r)->isVisible());
    QTest::keyClick(&Box(r), Qt::Key_Up);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kStartEdit), 0);
    QTest::keyClick(&Box(r), Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(Banner(r)->isHidden());

    QTest::keyClicks(&Box(r), QStringLiteral("x"));
    QTest::keyClick(&Box(r), Qt::Key_Up);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kStartEdit), 0);
    QTest::keyClick(&Box(r), Qt::Key_Backspace);
    QTest::keyClick(&Box(r), Qt::Key_Up);
    QApplication::processEvents();
    const Sent* sent = LastSent(r, em::person_actions::kStartEdit);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args, Ids(QStringLiteral("m15")));
    QVERIFY(r.core.store.drafts.edit.has_value());
}

void WindowActionsTest::DeleteDuringAnEditKeepsItAndSaveRefuses() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    StartEdit(r, QStringLiteral("m2"));
    QVERIFY(r.core.store.drafts.edit.has_value());
    QVERIFY(!Open(r).before.isEmpty());
    QTest::keyClicks(&Box(r), QStringLiteral(" more"));
    QApplication::processEvents();
    const QString before = Box(r).toPlainText();
    QCOMPARE(Open(r).text, before);
    const em::TimelineRow held = HeldRow(r, QStringLiteral("m2"));
    QVERIFY(held.recvSeq > 0);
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
    QVERIFY(r.core.store.drafts.edit.has_value());
    QVERIFY(Open(r).before.isEmpty());
    QVERIFY(Banner(r)->isVisible());
    QCOMPARE(BannerText(r), QStringLiteral("Editing: [message deleted]"));
    QVERIFY(Refused(r)->isHidden());
    QCOMPARE(Box(r).toPlainText(), before);

    QTest::keyClick(&Box(r), Qt::Key_Return);
    QApplication::processEvents();
    QVERIFY(r.core.store.drafts.edit.has_value());
    QVERIFY(!Open(r).saving);
    QVERIFY(!Open(r).refused.isEmpty());
    QVERIFY(Refused(r)->isVisible());
    QCOMPARE(Refused(r)->text(), Open(r).refused);
    QCOMPARE(Box(r).toPlainText(), before);
    QTest::keyClick(&Box(r), Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(!r.core.store.drafts.edit.has_value());
    QVERIFY(Banner(r)->isHidden());
    QVERIFY(!Refused(r)->isVisible());
}

void WindowActionsTest::OriginalMessageClosesWithItsReplyRow() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    QVERIFY(ClickChip(r, QStringLiteral("r2")));
    QPointer<QDialog> dialog = Original(r);
    QVERIFY(dialog != nullptr);
    const em::TimelineRow held = HeldRow(r, QStringLiteral("r2"));
    QVERIFY(held.recvSeq > 0);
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
    QVERIFY(HeldRow(r, QStringLiteral("r2")).deletedAt > 0);
    QVERIFY(dialog.isNull() || !dialog->isVisible());
    QVERIFY(BackToWindow(r));

    QVERIFY(ClickChip(r, QStringLiteral("r3")));
    dialog = Original(r);
    QVERIFY(dialog != nullptr);
    PushHaoma(r, haoma::wire::kChatCleared, {{QStringLiteral("chat_id"), kStubChatId}});
    QApplication::processEvents();
    QVERIFY(dialog.isNull() || !dialog->isVisible());
    QVERIFY(BackToWindow(r));
}

void WindowActionsTest::TypingLogsNoReadyLinePerKey() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    {
        const LogCapture capture;
        QTest::keyClicks(&Box(r), QStringLiteral("abcde"));
        QApplication::processEvents();
        QCOMPARE(LoggedCount(QStringLiteral("send button ready")), 1);
    }
    StartEdit(r, QStringLiteral("m2"));
    QVERIFY(r.core.store.drafts.edit.has_value());
    {
        const LogCapture capture;
        QTest::keyClicks(&Box(r), QStringLiteral(" new"));
        QApplication::processEvents();
        QCOMPARE(LoggedCount(QStringLiteral("send button ready")), 0);
        QCOMPARE(LoggedCount(QStringLiteral("edit mode")), 0);
    }
    QCOMPARE(Open(r).text, Open(r).before + QStringLiteral(" new"));
}

void WindowActionsTest::SavingKeepsTheBoxReadOnly() {
    NotesWindow r;
    QVERIFY(OpenReplies(r));
    StartEdit(r, QStringLiteral("m2"));
    QVERIFY(r.core.store.drafts.edit.has_value());
    const QString text = Open(r).before + QStringLiteral(" new");
    QTest::keyClicks(&Box(r), QStringLiteral(" new"));
    QVERIFY(!Box(r).isReadOnly());
    QTest::keyClick(&Box(r), Qt::Key_Return);
    QApplication::processEvents();
    QVERIFY(r.core.store.drafts.edit.has_value());
    QVERIFY(Open(r).saving);
    QVERIFY(Box(r).isReadOnly());
    QTest::keyClicks(&Box(r), QStringLiteral("zz"));
    QApplication::processEvents();
    QCOMPARE(Box(r).toPlainText(), text);

    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionLost);
    QApplication::processEvents();
    QVERIFY(r.core.store.drafts.edit.has_value());
    QVERIFY(!Open(r).saving);
    QVERIFY(!Box(r).isReadOnly());
    QTest::keyClicks(&Box(r), QStringLiteral("zz"));
    QApplication::processEvents();
    QCOMPARE(Box(r).toPlainText(), text + QStringLiteral("zz"));
}

namespace {
const Area kArea{&MakeArea<WindowActionsTest>};
}  

}  

#include "window_actions_test.moc"
