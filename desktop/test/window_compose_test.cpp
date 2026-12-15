
#include <QImage>
#include <QListView>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextLayout>
#include <QToolButton>

#include <cstdlib>

#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowComposeTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void BarSitsUnderTheTimeline();
    void ButtonAttachesUntilTheFieldHoldsText();
    void FieldGrowsToFiveLinesThenScrolls();
    void LongLineWrapsAndTheFieldGrows();
    void EmojiLinesGetTheirRoom();
    void WrappedMiddleLineCounts();
    void WrapAtTheCapShowsTheScrollBarOnlyPastIt();
    void NarrowerWindowShowsEveryLine();
    void TwoWrappedParagraphsShowEveryLine();
    void TallerBarPushesTheTimelineUp();
    void TimelineAtTheBottomStaysThereAsTheBarGrows();
    void JumpToLatestStaysClearOfATallerBar();
    void OneLineFieldIsAPill();
    void BorderTakesTheLinkColourWithTheFocus();
    void SendFillAndPlaceholderFollowTheTheme();
    void FieldFollowsTheZoom();
    void TabLeavesTheField();
};

namespace {

em::ComposeBar& Bar(NotesWindow& r) { return *r.window.findChild<em::ComposeBar*>(); }
QPlainTextEdit& Text(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}
QWidget& Field(NotesWindow& r) { return *r.window.findChild<QWidget*>(QStringLiteral("messengerComposeField")); }
QToolButton& Send(NotesWindow& r) {
    return *r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeSend"));
}
QToolButton& Emoji(NotesWindow& r) {
    return *r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeEmoji"));
}

void Draw(NotesWindow& r, const em::theme::Theme& theme, double zoom = 1.0) {
    QVERIFY(PickTheme(r, QString::fromUtf8(theme.id.data(), static_cast<qsizetype>(theme.id.size()))));
    em::theme::Apply(Qapp(), theme, zoom);
    QApplication::processEvents();
}

int Lines(NotesWindow& r, int n) { return em::ComposeBar::TextHeight(Text(r).font(), n); }

bool Shows(NotesWindow& r, int n) { return Text(r).height() >= Lines(r, n) && Text(r).height() < Lines(r, n + 1); }

bool Near(const QColor& a, const QColor& b, int tolerance) {
    return std::abs(a.red() - b.red()) <= tolerance && std::abs(a.green() - b.green()) <= tolerance &&
           std::abs(a.blue() - b.blue()) <= tolerance;
}

constexpr int kBlend = 24;

void Settle() {
    QApplication::processEvents();
    QApplication::processEvents();
}

void Unfocus(NotesWindow& r) {
    r.window.findChild<QListView*>(QStringLiteral("messengerChats"))->setFocus(Qt::TabFocusReason);
    Settle();
}

qreal LaidOutHeight(NotesWindow& r) {
    qreal height = 0;
    for (QTextBlock block = Text(r).document()->begin(); block.isValid(); block = block.next()) {
        for (int i = 0; i < block.layout()->lineCount(); ++i) {
            height += block.layout()->lineAt(i).height();
        }
    }
    return height;
}

int LineCount(NotesWindow& r) {
    int lines = 0;
    for (QTextBlock block = Text(r).document()->begin(); block.isValid(); block = block.next()) {
        lines += block.layout()->lineCount();
    }
    return lines;
}

bool EveryLineShowsOrScrolls(NotesWindow& r) {
    const QScrollBar& scroll = *Text(r).verticalScrollBar();
    if (LineCount(r) <= em::ComposeBar::kMaxLines) {
        return Text(r).height() > LaidOutHeight(r) && scroll.maximum() == 0;
    }
    return Shows(r, em::ComposeBar::kMaxLines) && scroll.isVisible() && scroll.maximum() > 0;
}

}  

void WindowComposeTest::BarSitsUnderTheTimeline() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    auto& view = *r.window.findChild<em::ChatView*>();
    auto& timeline = *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(Bar(r).isVisible());
    QVERIFY(view.isAncestorOf(&Bar(r)));
    QVERIFY(Bar(r).geometry().top() >= timeline.geometry().bottom());
    QCOMPARE(Bar(r).width(), view.width());
    QCOMPARE(Text(r).placeholderText(), QStringLiteral("From: ") + kStubOwnNick);
    QCOMPARE(Text(r).accessibleName(), QStringLiteral("Message"));
    QCOMPARE(Emoji(r).accessibleName(), QStringLiteral("Emoji"));
    QCOMPARE(Emoji(r).parentWidget(), &Field(r));
    QVERIFY(Emoji(r).geometry().right() < Text(r).geometry().left());
    QVERIFY(Send(r).geometry().left() > Field(r).geometry().right());
}

void WindowComposeTest::ButtonAttachesUntilTheFieldHoldsText() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto attaches = [&r] {
        return Send(r).toolTip() == QStringLiteral("Attach file") &&
               Send(r).accessibleName() == QStringLiteral("Attach file") && !Send(r).property("ready").toBool();
    };
    QVERIFY(attaches());
    Text(r).setFocus();
    QTest::keyClicks(&Text(r), QStringLiteral("   "));
    QVERIFY(attaches());
    QTest::keyClicks(&Text(r), QStringLiteral("hi"));
    QCOMPARE(Send(r).toolTip(), QStringLiteral("Send"));
    QCOMPARE(Send(r).accessibleName(), QStringLiteral("Send"));
    QVERIFY(Send(r).property("ready").toBool());
    Text(r).clear();
    QVERIFY(attaches());
}

void WindowComposeTest::FieldGrowsToFiveLinesThenScrolls() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(Shows(r, 1));
    const int empty = Field(r).height();
    QCOMPARE(empty, em::ComposeBar::OneLineHeight(Text(r).font()));
    Text(r).setPlainText(QStringLiteral("one\ntwo\nthree"));
    QApplication::processEvents();
    QVERIFY(Shows(r, 3));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
    QVERIFY(Field(r).height() > empty);
    Text(r).setPlainText(QStringLiteral("1\n2\n3\n4\n5\n6\n7"));
    QApplication::processEvents();
    QVERIFY(Shows(r, em::ComposeBar::kMaxLines));
    QVERIFY(Text(r).verticalScrollBar()->maximum() > 0);
    QVERIFY(Text(r).verticalScrollBar()->isVisible());
    Text(r).clear();
    QApplication::processEvents();
    QCOMPARE(Field(r).height(), empty);
}

void WindowComposeTest::LongLineWrapsAndTheFieldGrows() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    constexpr int kWords = 60;
    Text(r).setPlainText(QStringLiteral("word ").repeated(kWords).trimmed());
    QApplication::processEvents();
    QVERIFY(Text(r).height() >= Lines(r, 2));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
}

void WindowComposeTest::EmojiLinesGetTheirRoom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Draw(r, em::theme::DefaultTheme());
    Text(r).setPlainText(QStringLiteral("See you 😀\nThe map 🗺️\nSnacks 🍪"));
    QApplication::processEvents();
    QVERIFY(Shows(r, 3));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
}

void WindowComposeTest::WrappedMiddleLineCounts() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Draw(r, em::theme::DefaultTheme());
    constexpr int kWords = 40;
    const QString words = QStringLiteral("word ").repeated(kWords).trimmed();
    Text(r).setPlainText(QStringLiteral("a\n") + words + QStringLiteral("\nb"));
    Settle();
    QVERIFY(Text(r).height() >= Lines(r, 4));
    QVERIFY(Text(r).height() > LaidOutHeight(r));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
    Text(r).setPlainText(QStringLiteral("a\nb\nc"));
    Settle();
    QTextCursor cursor(Text(r).document()->findBlockByNumber(1));
    cursor.movePosition(QTextCursor::EndOfBlock);
    cursor.insertText(QLatin1Char(' ') + words);
    Settle();
    QVERIFY(Text(r).height() >= Lines(r, 4));
    QVERIFY(Text(r).height() > LaidOutHeight(r));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
}

void WindowComposeTest::WrapAtTheCapShowsTheScrollBarOnlyPastIt() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Draw(r, em::theme::DefaultTheme());
    QString words;
    while (LineCount(r) < em::ComposeBar::kMaxLines) {
        words += QStringLiteral("word ");
        Text(r).setPlainText(words.trimmed());
        Settle();
    }
    QVERIFY(Shows(r, em::ComposeBar::kMaxLines));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
    QVERIFY(!Text(r).verticalScrollBar()->isVisible());
    while (LineCount(r) <= em::ComposeBar::kMaxLines) {
        words += QStringLiteral("word ");
        Text(r).setPlainText(words.trimmed());
        Settle();
    }
    QVERIFY(Shows(r, em::ComposeBar::kMaxLines));
    QVERIFY(Text(r).verticalScrollBar()->isVisible());
    QVERIFY(Text(r).verticalScrollBar()->maximum() > 0);
}

void WindowComposeTest::NarrowerWindowShowsEveryLine() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Draw(r, em::theme::DefaultTheme());
    constexpr int kWords = 30;
    Text(r).setPlainText(QStringLiteral("word ").repeated(kWords).trimmed());
    Settle();
    const int wide = LineCount(r);
    QVERIFY(EveryLineShowsOrScrolls(r));
    constexpr int kNarrow = 640;
    r.window.resize(kNarrow, kMessengerHeight);
    Settle();
    QVERIFY(LineCount(r) > wide);
    QVERIFY(EveryLineShowsOrScrolls(r));
    r.window.resize(kMessengerWidth, kMessengerHeight);
    Settle();
    QCOMPARE(LineCount(r), wide);
    QVERIFY(Shows(r, wide));
}

void WindowComposeTest::TwoWrappedParagraphsShowEveryLine() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Draw(r, em::theme::DefaultTheme());
    constexpr int kWords = 25;
    const QString words = QStringLiteral("word ").repeated(kWords).trimmed();
    Text(r).setPlainText(QStringLiteral("a\n") + words + QLatin1Char('\n') + words);
    Settle();
    QVERIFY(EveryLineShowsOrScrolls(r));
}

void WindowComposeTest::TallerBarPushesTheTimelineUp() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const auto& timeline = *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    const int bar = Bar(r).height();
    const int lines = timeline.height();
    Text(r).setPlainText(QStringLiteral("one\ntwo\nthree"));
    Settle();
    QVERIFY(Bar(r).height() > bar);
    QCOMPARE(timeline.height(), lines - (Bar(r).height() - bar));
}

void WindowComposeTest::TimelineAtTheBottomStaysThereAsTheBarGrows() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QScrollBar& scroll = *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"))->verticalScrollBar();
    const auto& jump = *r.window.findChild<QToolButton*>(QStringLiteral("messengerJumpToLatest"));
    QVERIFY(scroll.maximum() > 0);
    QCOMPARE(scroll.value(), scroll.maximum());
    Text(r).setPlainText(QStringLiteral("1\n2\n3\n4\n5"));
    Settle();
    QCOMPARE(scroll.value(), scroll.maximum());
    QVERIFY(!jump.isVisible());
    Text(r).clear();
    Settle();
    QCOMPARE(scroll.value(), scroll.maximum());
    QVERIFY(!jump.isVisible());
}

void WindowComposeTest::JumpToLatestStaysClearOfATallerBar() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    auto& view = *r.window.findChild<em::ChatView*>();
    auto& timeline = *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    auto& jump = *r.window.findChild<QToolButton*>(QStringLiteral("messengerJumpToLatest"));
    timeline.scrollToTop();
    QVERIFY(jump.isVisible());
    Text(r).setPlainText(QStringLiteral("1\n2\n3\n4\n5"));
    Settle();
    const QWidget* viewport = timeline.viewport();
    const QRect corner(viewport->mapTo(&view, QPoint(0, 0)), viewport->size());
    QVERIFY(corner.contains(jump.geometry()));
}

void WindowComposeTest::OneLineFieldIsAPill() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Unfocus(r);
    const em::theme::Theme& theme = em::theme::DefaultTheme();
    Draw(r, theme);
    const QColor page = em::theme::Color(theme, em::theme::Role::BgBase);
    const QColor border = em::theme::Color(theme, em::theme::Role::Divider);
    const QColor fill = em::theme::Color(theme, em::theme::Role::BgBubbleIn);
    const auto at = [&r](QPoint point) { return Bar(r).grab().toImage().pixelColor(point); };
    const QRect field = Field(r).geometry();
    QCOMPARE(at(field.topLeft() + QPoint(1, 1)), page);
    QVERIFY(Near(at(QPoint(field.left(), field.center().y())), border, kBlend));
    QCOMPARE(at(field.center() + QPoint(0, field.height() / 4)), fill);
    Text(r).setPlainText(QStringLiteral("1\n2\n3\n4\n5"));
    QApplication::processEvents();
    const QRect tall = Field(r).geometry();
    QVERIFY(tall.height() > field.height());
    QCOMPARE(at(tall.topLeft() + QPoint(1, 1)), page);
    const int below = field.height() * 3 / 4;
    QVERIFY(below < tall.height() / 2);
    QVERIFY(Near(at(QPoint(tall.left(), tall.top() + below)), border, kBlend));
}

void WindowComposeTest::BorderTakesTheLinkColourWithTheFocus() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Unfocus(r);
    const em::theme::Theme& theme = em::theme::DefaultTheme();
    Draw(r, theme);
    const auto side = [&r] {
        const QPoint point = Field(r).mapTo(&r.window, QPoint(0, Field(r).height() / 2));
        return r.window.screen()->grabWindow(r.window.winId()).toImage().pixelColor(point);
    };
    QVERIFY(Near(side(), em::theme::Color(theme, em::theme::Role::Divider), kBlend));
    Text(r).setFocus();
    Settle();
    QVERIFY(Text(r).hasFocus());
    QVERIFY(Near(side(), em::theme::Color(theme, em::theme::Role::FgLink), kBlend));
}

void WindowComposeTest::SendFillAndPlaceholderFollowTheTheme() {
    for (const em::theme::Theme& theme : em::theme::Themes()) {
        NotesWindow r;
        QVERIFY(OpenAlice(r));
        Draw(r, theme);
        QCOMPARE(Text(r).palette().color(QPalette::PlaceholderText),
                 em::theme::Color(theme, em::theme::Role::FgSecondary));
        Text(r).setPlainText(QStringLiteral("hi"));
        QApplication::processEvents();
        const QImage button = Send(r).grab().toImage();
        constexpr int kInside = 8;
        QCOMPARE(button.pixelColor(button.width() / 2, kInside), em::theme::Color(theme, em::theme::Role::BgSend));
    }
}

void WindowComposeTest::FieldFollowsTheZoom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const em::theme::Theme& theme = em::theme::DefaultTheme();
    Draw(r, theme);
    const int before = Field(r).height();
    constexpr double kZoom = 2.0;
    Draw(r, theme, kZoom);
    QVERIFY(Field(r).height() > before);
    const int oneLine = em::ComposeBar::OneLineHeight(Text(r).font());
    QVERIFY(Field(r).height() >= oneLine && Field(r).height() <= oneLine + 1);
    Text(r).setPlainText(QStringLiteral("one\ntwo\nthree"));
    QApplication::processEvents();
    QVERIFY(Shows(r, 3));
    QCOMPARE(Text(r).verticalScrollBar()->maximum(), 0);
}

void WindowComposeTest::TabLeavesTheField() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Text(r).setFocus();
    Settle();
    QVERIFY(Text(r).hasFocus());
    QTest::keyClick(&Text(r), Qt::Key_Tab);
    QVERIFY(!Text(r).toPlainText().contains(QLatin1Char('\t')));
    QVERIFY(!Text(r).hasFocus());
    QVERIFY(!Emoji(r).hasFocus());
    QVERIFY(!Send(r).hasFocus());
}

namespace {
const Area kArea{&MakeArea<WindowComposeTest>};
}  

}  

#include "window_compose_test.moc"
