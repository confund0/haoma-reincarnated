
#include <QAbstractButton>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScreen>
#include <QTextCursor>
#include <QToolButton>

#include "src/app/panic_keys.h"
#include "src/core/emoji_table.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/messenger/emoji_picker.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowEmojiTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void GlyphOpensThePickerAboveIt();
    void PickerTakesThreeQuartersOfTheMessages();
    void PickGoesInAtTheCaretAndCloses();
    void PickFocusesTheTextFromTheTimeline();
    void GlyphClickWhileOpenOnlyCloses();
    void ShowingAnotherChatClosesThePicker();
    void EmojiTypedInTheGridGoesToTheSearch();
    void LargeZoomFitsTheScreen();
    void EnterPicksTheCurrentCell();
    void RecentHoldsTheLastPicksNewestFirst();
    void CategoryButtonShowsItsRows();
    void TypingInTheGridSearches();
    void InputMethodAltGrAndSpaceInTheGrid();
    void EnterInAnEmptySearchPicksNothing();
    void NoMatchSaysSoAndTheSearchTakesTheFocus();
    void NoMatchThenMatchKeepsTheSize();
    void DownInTheSearchGoesToTheGrid();
    void EscapeClosesAndTheTextKeepsTheFocus();
    void ClickOutsideCloses();
    void LockClosesThePicker();
    void ChatLeavingClosesThePicker();
    void CellsFollowTheZoom();
    void PanicKeysPassThePicker();
    void EscapeThatClosesThePickerCounts();
};

namespace {

QPlainTextEdit& Text(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}
QToolButton& Glyph(NotesWindow& r) {
    return *r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeEmoji"));
}
QWidget& Field(NotesWindow& r) { return *r.window.findChild<QWidget*>(QStringLiteral("messengerComposeField")); }
em::EmojiPicker& Picker(NotesWindow& r) { return *r.window.findChild<em::EmojiPicker*>(); }
QListView& Grid(NotesWindow& r) { return *Picker(r).findChild<QListView*>(QStringLiteral("messengerEmojiGrid")); }
QLineEdit& Search(NotesWindow& r) { return *Picker(r).findChild<QLineEdit*>(QStringLiteral("messengerEmojiSearch")); }
QLabel& None(NotesWindow& r) { return *Picker(r).findChild<QLabel*>(QStringLiteral("messengerEmojiNone")); }

QString Utf8(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QAbstractButton* Category(NotesWindow& r, const QString& name) {
    for (auto* button : Picker(r).findChildren<QToolButton*>(QStringLiteral("messengerEmojiCategory"))) {
        if (button->toolTip() == name) {
            return button;
        }
    }
    return nullptr;
}

QString CellAt(NotesWindow& r, int row) {
    return Grid(r).model()->index(row, 0).data(Qt::DisplayRole).toString();
}

int Cells(NotesWindow& r) { return Grid(r).model()->rowCount(); }

bool OpenPicker(NotesWindow& r) {
    Text(r).setFocus();
    Glyph(r).click();
    QApplication::processEvents();
    return Picker(r).isVisible();
}

QString LastKeeperVerb(NotesWindow& r) {
    return QJsonDocument::fromJson(r.core.outbox.keeper.last()).object().value(QStringLiteral("verb")).toString();
}

constexpr int kPanicWaitMs = 5000;

void ClickCell(NotesWindow& r, int row) {
    QListView& grid = Grid(r);
    const QPoint at = grid.visualRect(grid.model()->index(row, 0)).center();
    QTest::mouseClick(grid.viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QApplication::processEvents();
}

}  

void WindowEmojiTest::GlyphOpensThePickerAboveIt() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Text(r).setPlainText(QStringLiteral("one\ntwo\nthree"));
    QApplication::processEvents();
    QApplication::processEvents();
    QVERIFY(OpenPicker(r));
    const int field = Field(r).mapToGlobal(QPoint(0, 0)).y();
    const QRect picker = Picker(r).frameGeometry();
    QVERIFY2(picker.bottom() < field && picker.bottom() >= field - 10,
             qPrintable(QStringLiteral("%1 %2").arg(picker.bottom()).arg(field)));
    QCOMPARE(picker.left(), Glyph(r).mapToGlobal(QPoint(0, 0)).x());
    const em::emoji::Category& first = em::emoji::Categories().front();
    QVERIFY(Category(r, Utf8(first.name))->isChecked());
    QCOMPARE(Cells(r), static_cast<int>(first.rows.size()));
    QCOMPARE(CellAt(r, 0), Utf8(first.rows.front().glyph));
    QVERIFY(Grid(r).hasFocus());
    QVERIFY(Search(r).text().isEmpty());
}

void WindowEmojiTest::PickerTakesThreeQuartersOfTheMessages() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    const int share = r.window.findChild<em::ComposeBar*>()->y() * 3 / 4;
    const int cell = Grid(r).gridSize().height();
    QVERIFY2(Picker(r).height() <= share + 1 && Picker(r).height() > share - cell - 1,
             qPrintable(QStringLiteral("%1 %2 %3").arg(Picker(r).height()).arg(share).arg(cell)));
    QCOMPARE(Grid(r).height() % cell, 0);
    QTest::keyClick(&Grid(r), Qt::Key_Escape);
    constexpr int kLow = 300;
    r.window.resize(r.window.width(), kLow);
    QApplication::processEvents();
    QVERIFY(OpenPicker(r));
    QCOMPARE(Grid(r).height(), em::EmojiPicker::kMinRows * cell);
}

void WindowEmojiTest::PickGoesInAtTheCaretAndCloses() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Text(r).setPlainText(QStringLiteral("ab"));
    QTextCursor cursor = Text(r).textCursor();
    cursor.setPosition(1);
    Text(r).setTextCursor(cursor);
    QVERIFY(OpenPicker(r));
    const QString emoji = CellAt(r, 2);
    ClickCell(r, 2);
    QVERIFY(!Picker(r).isVisible());
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("a") + emoji + QStringLiteral("b"));
    QCOMPARE(Text(r).textCursor().position(), 1 + emoji.size());
    QVERIFY(Text(r).hasFocus());
}

void WindowEmojiTest::PickFocusesTheTextFromTheTimeline() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    auto* timeline = r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    QVERIFY(timeline != nullptr && timeline->focusPolicy() != Qt::NoFocus);
    timeline->setFocus();
    QVERIFY(timeline->hasFocus());
    Glyph(r).click();
    QApplication::processEvents();
    QVERIFY(Picker(r).isVisible());
    ClickCell(r, 0);
    QVERIFY(Text(r).hasFocus());
    QVERIFY(!Text(r).toPlainText().isEmpty());
}

void WindowEmojiTest::EnterPicksTheCurrentCell() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::keyClick(&Grid(r), Qt::Key_Right);
    QTest::keyClick(&Grid(r), Qt::Key_Right);
    const QString emoji = CellAt(r, 2);
    QCOMPARE(Grid(r).currentIndex().row(), 2);
    QTest::keyClick(&Grid(r), Qt::Key_Return);
    QVERIFY(!Picker(r).isVisible());
    QCOMPARE(Text(r).toPlainText(), emoji);
}

void WindowEmojiTest::RecentHoldsTheLastPicksNewestFirst() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QStringList picked;
    const QString first = Utf8(em::emoji::Categories().front().name);
    for (int i = 0; i < em::EmojiPicker::kRecentMax + 2; ++i) {
        QVERIFY(OpenPicker(r));
        Category(r, first)->click();
        picked.prepend(CellAt(r, i));
        ClickCell(r, i);
    }
    QVERIFY(OpenPicker(r));
    QVERIFY(Category(r, QStringLiteral("Recent"))->isChecked());
    QCOMPARE(Cells(r), em::EmojiPicker::kRecentMax);
    for (int i = 0; i < em::EmojiPicker::kRecentMax; ++i) {
        QCOMPARE(CellAt(r, i), picked.at(i));
    }
    const QString again = CellAt(r, 3);
    ClickCell(r, 3);
    QVERIFY(OpenPicker(r));
    QCOMPARE(CellAt(r, 0), again);
    QCOMPARE(Cells(r), em::EmojiPicker::kRecentMax);
    QCOMPARE(CellAt(r, 1), picked.at(0));
    QCOMPARE(CellAt(r, 4), picked.at(4));
}

void WindowEmojiTest::CategoryButtonShowsItsRows() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    const em::emoji::Category& flags = em::emoji::Categories().back();
    QAbstractButton* button = Category(r, Utf8(flags.name));
    QVERIFY(button != nullptr);
    QVERIFY(!button->icon().isNull());
    QVERIFY2(button->iconSize().height() * 3 / 2 >= Grid(r).gridSize().height() - 1,
             qPrintable(QStringLiteral("%1 %2").arg(button->iconSize().height()).arg(Grid(r).gridSize().height())));
    button->click();
    QVERIFY(button->isChecked());
    QCOMPARE(Cells(r), static_cast<int>(flags.rows.size()));
    QCOMPARE(CellAt(r, 0), Utf8(flags.rows.front().glyph));
    Category(r, QStringLiteral("Recent"))->click();
    QCOMPARE(Cells(r), 0);
    QVERIFY(None(r).isVisible());
    QCOMPARE(None(r).text(), QStringLiteral("No recent emoji"));
}

void WindowEmojiTest::TypingInTheGridSearches() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::keyClicks(&Grid(r), QStringLiteral("hearts"));
    QCOMPARE(Search(r).text(), QStringLiteral("hearts"));
    QVERIFY(Grid(r).hasFocus());
    const QList<const em::emoji::Emoji*> found = em::emoji::Search(QStringLiteral("hearts"));
    QVERIFY(!found.isEmpty());
    QCOMPARE(Cells(r), found.size());
    QCOMPARE(Grid(r).currentIndex().row(), 0);
    for (auto* button : Picker(r).findChildren<QToolButton*>(QStringLiteral("messengerEmojiCategory"))) {
        QVERIFY(!button->isChecked());
    }
    QTest::keyClick(&Grid(r), Qt::Key_Backspace);
    QCOMPARE(Search(r).text(), QStringLiteral("heart"));
    QCOMPARE(Cells(r), em::emoji::Search(QStringLiteral("heart")).size());
    for (qsizetype i = 0; i < QStringLiteral("heart").size(); ++i) {
        QTest::keyClick(&Grid(r), Qt::Key_Backspace);
    }
    QVERIFY(Search(r).text().isEmpty());
    const em::emoji::Category& first = em::emoji::Categories().front();
    QVERIFY(Category(r, Utf8(first.name))->isChecked());
    QCOMPARE(Cells(r), static_cast<int>(first.rows.size()));
    QTest::keyClicks(&Grid(r), QStringLiteral("zealand"));
    QTest::keyClick(&Grid(r), Qt::Key_Return);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("🇳🇿"));
}

void WindowEmojiTest::InputMethodAltGrAndSpaceInTheGrid() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::keyClick(&Grid(r), Qt::Key_Right);
    QTest::sendKeyEvent(QTest::Click, &Grid(r), Qt::Key_Space, QStringLiteral(" "), Qt::NoModifier);
    QVERIFY(Search(r).text().isEmpty());
    QCOMPARE(Grid(r).currentIndex().row(), 1);
    QInputMethodEvent composed;
    composed.setCommitString(QStringLiteral("é"));
    QApplication::sendEvent(&Grid(r), &composed);
    QCOMPARE(Search(r).text(), QStringLiteral("é"));
    QTest::sendKeyEvent(QTest::Click, &Grid(r), Qt::Key_At, QStringLiteral("@"),
                        Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(Search(r).text(), QStringLiteral("é@"));
    QTest::sendKeyEvent(QTest::Click, &Grid(r), Qt::Key_Space, QStringLiteral(" "), Qt::NoModifier);
    QCOMPARE(Search(r).text(), QStringLiteral("é@ "));
}

void WindowEmojiTest::EnterInAnEmptySearchPicksNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    Search(r).setFocus();
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QVERIFY(Picker(r).isVisible());
    QVERIFY(Text(r).toPlainText().isEmpty());
}

void WindowEmojiTest::NoMatchSaysSoAndTheSearchTakesTheFocus() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::keyClicks(&Grid(r), QStringLiteral("qqq"));
    QVERIFY(!Grid(r).isVisible());
    QVERIFY(None(r).isVisible());
    QCOMPARE(None(r).text(), QStringLiteral("No emoji found"));
    QVERIFY(Search(r).hasFocus());
    QTest::keyClick(&Search(r), Qt::Key_Return);
    QVERIFY(Picker(r).isVisible());
    QVERIFY(Text(r).toPlainText().isEmpty());
}

void WindowEmojiTest::NoMatchThenMatchKeepsTheSize() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    const QSize size = Picker(r).size();
    const int grid = Grid(r).height();
    QCOMPARE(grid % Grid(r).gridSize().height(), 0);
    QTest::keyClicks(&Grid(r), QStringLiteral("catq"));
    QApplication::processEvents();
    QVERIFY(None(r).isVisible());
    QCOMPARE(None(r).height(), grid);
    QCOMPARE(Picker(r).size(), size);
    QTest::keyClick(&Search(r), Qt::Key_Backspace);
    QApplication::processEvents();
    QVERIFY(Grid(r).isVisible());
    QVERIFY(!None(r).isVisible());
    QCOMPARE(Grid(r).height(), grid);
    QCOMPARE(Picker(r).size(), size);
    QTest::keyClicks(&Search(r), QStringLiteral("q"));
    QTest::keyClick(&Search(r), Qt::Key_Down);
    QVERIFY(Search(r).hasFocus());
}

void WindowEmojiTest::DownInTheSearchGoesToTheGrid() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    Search(r).setFocus();
    QTest::keyClicks(&Search(r), QStringLiteral("cat"));
    QVERIFY(Search(r).hasFocus());
    QTest::keyClick(&Search(r), Qt::Key_Down);
    QVERIFY(Grid(r).hasFocus());
    QTest::keyClick(&Grid(r), Qt::Key_Right);
    const QString second = CellAt(r, 1);
    QTest::keyClick(&Grid(r), Qt::Key_Return);
    QCOMPARE(Text(r).toPlainText(), second);
}

void WindowEmojiTest::EscapeClosesAndTheTextKeepsTheFocus() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::keyClick(&Grid(r), Qt::Key_Escape);
    QVERIFY(!Picker(r).isVisible());
    QVERIFY(Text(r).toPlainText().isEmpty());
    QVERIFY(Text(r).hasFocus());
    QVERIFY(OpenPicker(r));
    Search(r).setFocus();
    QTest::keyClick(&Search(r), Qt::Key_Escape);
    QVERIFY(!Picker(r).isVisible());
}

void WindowEmojiTest::ClickOutsideCloses() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    const QPoint inText = Text(r).mapTo(&r.window, QPoint(4, 4));
    QTest::mouseClick(r.window.windowHandle(), Qt::LeftButton, Qt::NoModifier, inText);
    QApplication::processEvents();
    QVERIFY(!Picker(r).isVisible());
    QVERIFY(Text(r).toPlainText().isEmpty());
}

void WindowEmojiTest::LockClosesThePicker() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QPointer<em::EmojiPicker> picker = &Picker(r);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Cover);
    QVERIFY(!picker.isNull());
    QVERIFY(!picker->isVisible());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(picker.isNull());
}

void WindowEmojiTest::PanicKeysPassThePicker() {
    NotesWindow r;
    const em::PanicKeys keys(*QCoreApplication::instance(),
                             [&r] { r.core.System(em::system_events::kTripleEscape); });
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QPointer<em::EmojiPicker> picker = &Picker(r);
    QTest::keyPress(picker->windowHandle(), Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.lock.screen == em::screens::Screen::Cover; }, kPanicWaitMs));
    QCOMPARE(LastKeeperVerb(r), QStringLiteral("panic"));
    QCOMPARE(r.core.store.lock.locksOut, 1);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(picker.isNull());
}

void WindowEmojiTest::EscapeThatClosesThePickerCounts() {
    NotesWindow r;
    const em::PanicKeys keys(*QCoreApplication::instance(),
                             [&r] { r.core.System(em::system_events::kTripleEscape); });
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::keyClick(Picker(r).windowHandle(), Qt::Key_Escape);
    QVERIFY(!Picker(r).isVisible());
    QTest::keyClick(r.window.windowHandle(), Qt::Key_Escape);
    QCoreApplication::processEvents();
    QCOMPARE(r.core.store.lock.screen, em::screens::Screen::Messenger);
    QTest::keyClick(r.window.windowHandle(), Qt::Key_Escape);
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.lock.screen == em::screens::Screen::Cover; }, kPanicWaitMs));
    QCOMPARE(LastKeeperVerb(r), QStringLiteral("panic"));
}

void WindowEmojiTest::ChatLeavingClosesThePicker() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    DeleteChat(r, kStubChatId);
    QVERIFY(!Text(r).isVisible());
    QVERIFY(!Picker(r).isVisible());
}

void WindowEmojiTest::GlyphClickWhileOpenOnlyCloses() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    const QPoint glyph = Glyph(r).mapTo(&r.window, Glyph(r).rect().center());
    QTest::mouseClick(r.window.windowHandle(), Qt::LeftButton, Qt::NoModifier, glyph);
    QApplication::processEvents();
    QVERIFY(!Picker(r).isVisible());
    QTest::mouseClick(r.window.windowHandle(), Qt::LeftButton, Qt::NoModifier, glyph);
    QApplication::processEvents();
    QVERIFY(Picker(r).isVisible());
}

void WindowEmojiTest::ShowingAnotherChatClosesThePicker() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    auto* view = r.window.findChild<em::ChatView*>();
    QVERIFY(view != nullptr);
    view->Show(kStubChatId);
    QVERIFY(Picker(r).isVisible());
    view->Show(QStringLiteral("c-other"));
    QVERIFY(!Picker(r).isVisible());
}

void WindowEmojiTest::EmojiTypedInTheGridGoesToTheSearch() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(OpenPicker(r));
    QTest::sendKeyEvent(QTest::Click, &Grid(r), Qt::Key_unknown, QStringLiteral("😀"), Qt::NoModifier);
    QCOMPARE(Search(r).text(), QStringLiteral("😀"));
}

void WindowEmojiTest::LargeZoomFitsTheScreen() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::theme::Apply(Qapp(), em::theme::DefaultTheme(), em::SettingsPart::kMaxZoom);
    QApplication::processEvents();
    QVERIFY(OpenPicker(r));
    const QRect screen = Picker(r).screen()->availableGeometry();
    QVERIFY2(Picker(r).width() <= screen.width() && Picker(r).height() <= screen.height(),
             qPrintable(QStringLiteral("%1x%2 on %3x%4")
                            .arg(Picker(r).width())
                            .arg(Picker(r).height())
                            .arg(screen.width())
                            .arg(screen.height())));
    QVERIFY(screen.contains(Picker(r).frameGeometry()));
}

void WindowEmojiTest::CellsFollowTheZoom() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const em::theme::Theme& theme = em::theme::DefaultTheme();
    em::theme::Apply(Qapp(), theme, 1.0);
    QApplication::processEvents();
    QVERIFY(OpenPicker(r));
    const QSize before = Grid(r).gridSize();
    QTest::keyClick(&Grid(r), Qt::Key_Escape);
    constexpr double kZoom = 2.0;
    em::theme::Apply(Qapp(), theme, kZoom);
    QApplication::processEvents();
    QVERIFY(OpenPicker(r));
    QVERIFY2(Grid(r).gridSize().height() > before.height() * 3 / 2,
             qPrintable(QStringLiteral("%1 %2").arg(before.height()).arg(Grid(r).gridSize().height())));
    const int last = em::EmojiPicker::kColumns - 1;
    QCOMPARE(Grid(r).visualRect(Grid(r).model()->index(last, 0)).y(), 0);
    QVERIFY(Grid(r).visualRect(Grid(r).model()->index(last + 1, 0)).y() > 0);
}

namespace {
const Area kArea{&MakeArea<WindowEmojiTest>};
}  

}  

#include "window_emoji_test.moc"
