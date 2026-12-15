
#include <QAction>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QImage>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolButton>

#include <memory>

#include "src/ui/messenger/bubble_selector.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/emoji_picker.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/timeline_list.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowCopyTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void SelectorGoesOverTheHoveredText();
    void KeysSelectAPartAndTheCopyKeyCopiesIt();
    void SelectedPartIsDrawnAndStays();
    void ClickOffOrNewTextClearsThePart();
    void DocumentCopiesDoNotPile();
    void ScrollKeysInTheSelector();
    void FieldFocusClearsThePart();
    void SelectorFollowsAWidthChange();
    void OtherFieldsCopyThroughCopy();
    void BubbleMenuCopiesThePartOrTheWhole();
    void NoMenuOffATextBubble();
    void LinkClickThroughTheSelector();
    void SelectionDataIsMarked();
    void MessageBoxCopiesGoThroughCopy();
    void SearchFieldCopiesGoThroughCopy();
    void EditMenuItems();
};

namespace {

constexpr int kOldStart = 17;
constexpr int kOldUsualEnd = 26;

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
em::ChatView& View(NotesWindow& r) { return *r.window.findChild<em::ChatView*>(QStringLiteral("messengerChatView")); }
em::BubbleSelector& Selector(NotesWindow& r) { return *r.window.findChild<em::BubbleSelector*>(); }
const em::BubbleDelegate& Bubbles(NotesWindow& r) {
    return *qobject_cast<const em::BubbleDelegate*>(Timeline(r).itemDelegate());
}
QPlainTextEdit& Box(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}

int RowOf(NotesWindow& r, const QString& msgId) {
    const auto* model = qobject_cast<const em::TimelineModel*>(Timeline(r).model());
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).msgId == msgId) {
            return row;
        }
    }
    return -1;
}

QRect PlaceNow(NotesWindow& r, const QString& msgId) {
    QListView& list = Timeline(r);
    const int row = RowOf(r, msgId);
    const QRect place = Bubbles(r).TextPlace(list.font(), row);
    return place.isNull() ? place : place.translated(list.visualRect(list.model()->index(row, 0)).topLeft());
}

QRect TextPlace(NotesWindow& r, const QString& msgId) {
    Timeline(r).scrollTo(Timeline(r).model()->index(RowOf(r, msgId), 0), QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    return PlaceNow(r, msgId);
}

QRect Hover(NotesWindow& r, const QString& msgId) {
    const QRect place = TextPlace(r, msgId);
    QTest::mouseMove(Timeline(r).viewport(), QPoint(1, 1));
    QTest::mouseMove(Timeline(r).viewport(), place.center());
    QApplication::processEvents();
    return place;
}

void SelectPart(NotesWindow& r, int start, int end) {
    Hover(r, QStringLiteral("m2"));
    em::BubbleSelector& selector = Selector(r);
    selector.setFocus();
    QTest::keyClick(&selector, Qt::Key_Home, Qt::ControlModifier);
    for (int i = 0; i < start; ++i) {
        QTest::keyClick(&selector, Qt::Key_Right);
    }
    for (int i = start; i < end; ++i) {
        QTest::keyClick(&selector, Qt::Key_Right, Qt::ShiftModifier);
    }
    QApplication::processEvents();
}

void RightClick(QWidget* widget, const QPoint& pos) {
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, widget->mapToGlobal(pos));
    QApplication::sendEvent(widget, &event);
    QApplication::processEvents();
}

QMenu* ShownMenuNamed(const QString& name) {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* menu = qobject_cast<QMenu*>(widget);
        if (menu != nullptr && menu->isVisible() && (name.isEmpty() || menu->objectName() == name)) {
            return menu;
        }
    }
    return nullptr;
}

bool ClickItem(QMenu* menu, const QString& text) {
    QAction* item = Item(menu, text);
    if (item == nullptr) {
        return false;
    }
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(item).center());
    QApplication::processEvents();
    return true;
}

QAction* EditAction(NotesWindow& r, const char* name) { return r.window.findChild<QAction*>(QLatin1StringView(name)); }

QString Copied(NotesWindow& r) {
    r.core.store.clipboard.text.clear();
    EditAction(r, "messengerCopyAction")->trigger();
    return r.core.store.clipboard.text;
}

struct TextEditPeek : QTextEdit {
    using QTextEdit::createMimeDataFromSelection;
};
struct PlainTextEditPeek : QPlainTextEdit {
    using QPlainTextEdit::createMimeDataFromSelection;
};

}  

void WindowCopyTest::SelectorGoesOverTheHoveredText() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::BubbleSelector& selector = Selector(r);
    QVERIFY(selector.isHidden());
    const QRect place = Hover(r, QStringLiteral("m2"));
    QVERIFY(selector.isVisible());
    QCOMPARE(selector.geometry(), place);
    QCOMPARE(selector.Key(), em::TimelineModel::MsgKey(QStringLiteral("m2")));
    QCOMPARE(selector.toPlainText(), QStringLiteral("Yes. 7 pm at the old usual place."));
    const QTextDocument* bubble = Bubbles(r).TextDocument(Timeline(r).font(), RowOf(r, QStringLiteral("m2")));
    QCOMPARE(selector.document()->size(), bubble->size());

    for (const char* msgId : {"m5", "m9"}) {
        const QModelIndex index = Timeline(r).model()->index(RowOf(r, QString::fromLatin1(msgId)), 0);
        Timeline(r).scrollTo(index, QAbstractItemView::PositionAtCenter);
        QApplication::processEvents();
        QTest::mouseMove(Timeline(r).viewport(), Timeline(r).visualRect(index).center());
        QApplication::processEvents();
        QCOMPARE(selector.Key(), em::TimelineModel::MsgKey(QStringLiteral("m2")));
    }

    Hover(r, QStringLiteral("m1"));
    QCOMPARE(selector.Key(), em::TimelineModel::MsgKey(QStringLiteral("m1")));
    constexpr int kScroll = 30;
    QScrollBar* bar = Timeline(r).verticalScrollBar();
    bar->setValue(bar->value() - kScroll);
    QApplication::processEvents();
    QCOMPARE(selector.geometry(), PlaceNow(r, QStringLiteral("m1")));

    constexpr double kZoom = 1.5;
    QFont font = Timeline(r).font();
    font.setPointSizeF(font.pointSizeF() * kZoom);
    Timeline(r).setFont(font);
    QApplication::processEvents();
    const QTextDocument* zoomed = Bubbles(r).TextDocument(Timeline(r).font(), RowOf(r, QStringLiteral("m1")));
    QCOMPARE(selector.document()->size(), zoomed->size());
    QCOMPARE(selector.geometry(), PlaceNow(r, QStringLiteral("m1")));
}

void WindowCopyTest::KeysSelectAPartAndTheCopyKeyCopiesIt() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SelectPart(r, kOldStart, kOldUsualEnd);
    QTest::keyClick(&Selector(r), Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("~old~ _usual_"));
    QVERIFY(r.core.store.clipboard.html.isEmpty());

    r.core.store.clipboard.text.clear();
    EditAction(r, "messengerCopyAction")->trigger();
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("~old~ _usual_"));

    r.core.store.clipboard.text.clear();
    QGuiApplication::clipboard()->clear();
    Timeline(r).setCurrentIndex(Timeline(r).model()->index(RowOf(r, QStringLiteral("m1")), 0));
    QKeyEvent press(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    QApplication::sendEvent(&Timeline(r), &press);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("~old~ _usual_"));
    QVERIFY(QGuiApplication::clipboard()->text().isEmpty());
    r.core.store.clipboard.text.clear();
    QTest::keyClick(&Timeline(r), Qt::Key_Insert, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("~old~ _usual_"));
    QVERIFY(QGuiApplication::clipboard()->text().isEmpty());
}

void WindowCopyTest::SelectedPartIsDrawnAndStays() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Hover(r, QStringLiteral("m2"));
    em::BubbleSelector& selector = Selector(r);
    QTextCursor at(selector.document());
    at.setPosition(kOldStart + 3);
    const QRect before = selector.cursorRect(at);
    at.setPosition(kOldStart + 4);
    const QRect after = selector.cursorRect(at);
    const QPoint inside =
        selector.geometry().topLeft() + QPoint((before.left() + after.left()) / 2, before.center().y());
    const QColor sel = theme::Color(theme::DefaultTheme(), Role::SelBg);
    const auto pixel = [&r, inside] { return Timeline(r).viewport()->grab().toImage().pixelColor(inside); };
    QVERIFY(pixel() != sel);

    SelectPart(r, kOldStart, kOldUsualEnd);
    QCOMPARE(pixel(), sel);
    Timeline(r).setFocus();
    selector.hide();
    QCOMPARE(pixel(), sel);
    selector.show();
    selector.setFocus();

    Hover(r, QStringLiteral("m1"));
    QCOMPARE(selector.Key(), em::TimelineModel::MsgKey(QStringLiteral("m1")));
    QCOMPARE(Copied(r), QStringLiteral("~old~ _usual_"));
    Hover(r, QStringLiteral("m2"));
    QCOMPARE(pixel(), sel);
    QCOMPARE(selector.textCursor().selectionStart(), kOldStart);
    QCOMPARE(selector.textCursor().selectionEnd(), kOldUsualEnd);
}

void WindowCopyTest::ClickOffOrNewTextClearsThePart() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SelectPart(r, kOldStart, kOldUsualEnd);
    QTest::mouseClick(Timeline(r).viewport(), Qt::LeftButton, {}, QPoint(1, 1));
    QVERIFY(Copied(r).isEmpty());
    QVERIFY(!Selector(r).textCursor().hasSelection());

    SelectPart(r, kOldStart, kOldUsualEnd);
    Hover(r, QStringLiteral("m1"));
    QTest::mouseClick(Selector(r).viewport(), Qt::LeftButton, {}, QPoint(2, 2));
    QVERIFY(Copied(r).isEmpty());

    SelectPart(r, kOldStart, kOldUsualEnd);
    QVERIFY(!Copied(r).isEmpty());
    for (em::TimelineRow& row : r.core.store.timeline.chats[kStubChatId].rows) {
        if (row.msgId == QStringLiteral("m2")) {
            row.body = Says("Yes. 7 pm at the new place.");
        }
    }
    View(r).Follow();
    QVERIFY(Copied(r).isEmpty());
    QVERIFY(!Selector(r).textCursor().hasSelection());
    QCOMPARE(Selector(r).toPlainText(), QStringLiteral("Yes. 7 pm at the new place."));

    SelectPart(r, kOldStart, kOldStart + 1);
    QVERIFY(Selector(r).hasFocus());
    r.core.store.timeline.chats[kStubChatId].rows.removeIf(
        [](const em::TimelineRow& row) { return row.msgId == QStringLiteral("m2"); });
    View(r).Follow();
    QVERIFY(Selector(r).isHidden());
    QVERIFY(Timeline(r).hasFocus());
    QVERIFY(Copied(r).isEmpty());
}

void WindowCopyTest::DocumentCopiesDoNotPile() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    for (const char* msgId : {"m1", "m2", "m1", "m3"}) {
        Hover(r, QString::fromLatin1(msgId));
    }
    QCOMPARE(Selector(r).findChildren<QTextDocument*>(Qt::FindDirectChildrenOnly).size(), 1);
}

void WindowCopyTest::ScrollKeysInTheSelector() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SelectPart(r, kOldStart, kOldStart + 1);
    QVERIFY(Selector(r).hasFocus());
    QScrollBar* bar = Timeline(r).verticalScrollBar();
    QTest::keyClick(&Selector(r), Qt::Key_End);
    QCOMPARE(bar->value(), bar->maximum());
    QTest::keyClick(&Selector(r), Qt::Key_PageUp);
    QVERIFY(bar->value() < bar->maximum());
    QTest::keyClick(&Selector(r), Qt::Key_Home, Qt::ControlModifier);
    QCOMPARE(bar->value(), bar->minimum());
    QCOMPARE(Copied(r), QStringLiteral("~o~"));
}

void WindowCopyTest::FieldFocusClearsThePart() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SelectPart(r, kOldStart, kOldUsualEnd);
    Box(r).setFocus();
    QApplication::processEvents();
    Selector(r).setFocus();
    QVERIFY(Copied(r).isEmpty());
}

void WindowCopyTest::SelectorFollowsAWidthChange() {
    NotesWindow r;
    em::ChatTimeline timeline = StubTimeline();
    timeline.rows.removeIf([](const em::TimelineRow& row) {
        return row.msgId != QStringLiteral("m1") && row.msgId != QStringLiteral("m2");
    });
    QVERIFY(OpenAlice(r, timeline));
    QCOMPARE(Timeline(r).verticalScrollBar()->maximum(), 0);
    Hover(r, QStringLiteral("m2"));
    const QRect before = Selector(r).geometry();
    constexpr int kWider = 200;
    r.window.resize(r.window.width() + kWider, r.window.height());
    QApplication::processEvents();
    QApplication::processEvents();
    QCOMPARE(Selector(r).geometry(), PlaceNow(r, QStringLiteral("m2")));
    QVERIFY(Selector(r).geometry() != before);
}

void WindowCopyTest::OtherFieldsCopyThroughCopy() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Box(r).setFocus();
    r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeEmoji"))->click();
    QApplication::processEvents();
    auto* picker = r.window.findChild<em::EmojiPicker*>();
    QVERIFY(picker != nullptr && picker->isVisible());
    auto* search = picker->findChild<QLineEdit*>(QStringLiteral("messengerEmojiSearch"));
    search->setText(QStringLiteral("smile"));
    search->selectAll();
    QTest::keyClick(search, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("smile"));
    r.core.store.clipboard.text.clear();
    QTest::keyClick(search, Qt::Key_Delete, Qt::ShiftModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("smile"));
    QVERIFY(search->text().isEmpty());
    auto* grid = picker->findChild<QListView*>(QStringLiteral("messengerEmojiGrid"));
    grid->setCurrentIndex(grid->model()->index(0, 0));
    QGuiApplication::clipboard()->clear();
    QTest::keyClick(grid, Qt::Key_C, Qt::ControlModifier);
    QVERIFY(QGuiApplication::clipboard()->text().isEmpty());
    picker->hide();

    Messenger(r)->OpenDetails(kStubChatId);
    QApplication::processEvents();
    auto* nick = r.window.findChild<QLineEdit*>(QStringLiteral("detailsNick"));
    QVERIFY(nick != nullptr && nick->isVisible());
    nick->setFocus();
    nick->setText(QStringLiteral("Ally"));
    nick->selectAll();
    r.core.store.clipboard.text.clear();
    QTest::keyClick(nick, Qt::Key_Insert, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("Ally"));
}

void WindowCopyTest::BubbleMenuCopiesThePartOrTheWhole() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SelectPart(r, kOldStart, kOldUsualEnd);
    em::BubbleSelector& selector = Selector(r);
    const QPoint onText(2, 2);
    RightClick(selector.viewport(), onText);
    QMenu* menu = ShownMenuNamed(QStringLiteral("messengerBubbleMenu"));
    QVERIFY(menu != nullptr);
    QStringList items;
    for (const QAction* action : menu->actions()) {
        items.append(action->text());
    }
    QCOMPARE(items, (QStringList{QStringLiteral("React"), QStringLiteral("Reply"), QStringLiteral("Edit"), QStringLiteral("Delete"), QString(),
                                 QStringLiteral("Copy"),
                                 QStringLiteral("Copy as text"), QStringLiteral("Copy as HTML")}));
    QVERIFY(ClickItem(menu, QStringLiteral("Copy as text")));
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("old usual"));

    RightClick(selector.viewport(), onText);
    QVERIFY(ClickItem(ShownMenuNamed(QStringLiteral("messengerBubbleMenu")), QStringLiteral("Copy as HTML")));
    QCOMPARE(r.core.store.clipboard.html, QStringLiteral("<s>old</s> <em>usual</em>"));
    QCOMPARE(r.core.store.clipboard.text, r.core.store.clipboard.html);

    const QRect bubble = Bubbles(r)
                             .BubblePlace(Timeline(r).font(), RowOf(r, QStringLiteral("m2")))
                             .translated(Timeline(r).visualRect(Timeline(r).model()->index(RowOf(r, QStringLiteral("m2")), 0))
                                             .topLeft());
    RightClick(Timeline(r).viewport(), bubble.topLeft() + QPoint(2, 2));
    QVERIFY(ClickItem(ShownMenuNamed(QStringLiteral("messengerBubbleMenu")), QStringLiteral("Copy")));
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("~old~ _usual_"));

    const QRect m1 = Hover(r, QStringLiteral("m1"));
    RightClick(Timeline(r).viewport(), m1.topLeft() - QPoint(0, 2));
    QMenu* whole = ShownMenuNamed(QStringLiteral("messengerBubbleMenu"));
    QVERIFY(whole != nullptr);
    QVERIFY(ClickItem(whole, QStringLiteral("Copy")));
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("Hi! Are we still on for *Thursday*?"));
    RightClick(Selector(r).viewport(), QPoint(2, 2));
    QVERIFY(ClickItem(ShownMenuNamed(QStringLiteral("messengerBubbleMenu")), QStringLiteral("Copy as text")));
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("Hi! Are we still on for Thursday?"));
}

void WindowCopyTest::NoMenuOffATextBubble() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QWidget* viewport = Timeline(r).viewport();
    for (const char* msgId : {"m5", "m9", "m10"}) {
        const int row = RowOf(r, QString::fromLatin1(msgId));
        const QModelIndex index = Timeline(r).model()->index(row, 0);
        Timeline(r).scrollTo(index, QAbstractItemView::PositionAtCenter);
        QApplication::processEvents();
        RightClick(viewport, Timeline(r).visualRect(index).center());
        QVERIFY2(ShownMenuNamed(QString()) == nullptr, msgId);
    }
    const int row = RowOf(r, QStringLiteral("m2"));
    const QModelIndex index = Timeline(r).model()->index(row, 0);
    Timeline(r).scrollTo(index, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    const QRect rect = Timeline(r).visualRect(index);
    RightClick(viewport, QPoint(rect.left() + 1, rect.center().y()));
    QVERIFY(ShownMenuNamed(QString()) == nullptr);
}

void WindowCopyTest::LinkClickThroughTheSelector() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Hover(r, QStringLiteral("m3"));
    em::BubbleSelector& selector = Selector(r);
    const QString text = selector.toPlainText();
    QTextCursor at(selector.document());
    at.setPosition(static_cast<int>(text.indexOf(QStringLiteral("example"))));
    const QPoint link = selector.cursorRect(at).center() + QPoint(2, 0);
    QWidget* viewport = selector.viewport();
    QTest::mouseMove(viewport, link);
    QCOMPARE(viewport->cursor().shape(), Qt::PointingHandCursor);
    QTest::mouseMove(viewport, QPoint(1, 1));
    QCOMPARE(viewport->cursor().shape(), Qt::IBeamCursor);
    QTest::mouseClick(viewport, Qt::LeftButton, {}, link);
    QCOMPARE(r.core.store.links.asked, QStringLiteral("https://example.org/books"));

    RightClick(viewport, link);
    QVERIFY(ShownMenuNamed(QStringLiteral("messengerLinkMenu")) != nullptr);
}

void WindowCopyTest::SelectionDataIsMarked() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SelectPart(r, kOldStart, kOldUsualEnd);
    const auto bubbleData = &TextEditPeek::createMimeDataFromSelection;
    const std::unique_ptr<QMimeData> bubble((Selector(r).*bubbleData)());
    QVERIFY(bubble->formats().contains(QStringLiteral("x-kde-passwordManagerHint")));
    QCOMPARE(bubble->data(QStringLiteral("x-kde-passwordManagerHint")), QByteArray("secret"));
    QCOMPARE(bubble->text(), QStringLiteral("old usual"));

    QPlainTextEdit& box = Box(r);
    box.setPlainText(QStringLiteral("draft words"));
    box.selectAll();
    const auto boxData = &PlainTextEditPeek::createMimeDataFromSelection;
    const std::unique_ptr<QMimeData> fromBox((box.*boxData)());
    QVERIFY(fromBox->formats().contains(QStringLiteral("x-kde-passwordManagerHint")));
    QCOMPARE(fromBox->text(), QStringLiteral("draft words"));
    QCOMPARE(fromBox->data(QStringLiteral("x-kde-passwordManagerHint")), QByteArray("secret"));
}

void WindowCopyTest::MessageBoxCopiesGoThroughCopy() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QPlainTextEdit& box = Box(r);
    box.setFocus();
    box.setPlainText(QStringLiteral("one two"));
    QTextCursor cursor = box.textCursor();
    constexpr int kTwoStart = 4;
    constexpr int kTwoEnd = 7;
    cursor.setPosition(kTwoStart);
    cursor.setPosition(kTwoEnd, QTextCursor::KeepAnchor);
    box.setTextCursor(cursor);
    QTest::keyClick(&box, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("two"));

    r.core.store.clipboard.text.clear();
    QTest::keyClick(&box, Qt::Key_X, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("two"));
    QCOMPARE(box.toPlainText(), QStringLiteral("one "));
    QTest::keyClick(&box, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(box.toPlainText(), QStringLiteral("one two"));

    box.selectAll();
    r.core.store.clipboard.text.clear();
    RightClick(box.viewport(), QPoint(2, 2));
    QMenu* menu = ShownMenuNamed(QString());
    QVERIFY(menu != nullptr);
    QAction* copy = menu->findChild<QAction*>(QStringLiteral("edit-copy"));
    QVERIFY(copy != nullptr);
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(copy).center());
    QApplication::processEvents();
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("one two"));
    RightClick(box.viewport(), QPoint(2, 2));
    menu = ShownMenuNamed(QString());
    QAction* cut = menu->findChild<QAction*>(QStringLiteral("edit-cut"));
    QVERIFY(cut != nullptr);
    r.core.store.clipboard.text.clear();
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(cut).center());
    QApplication::processEvents();
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("one two"));
    QVERIFY(box.toPlainText().isEmpty());
}

void WindowCopyTest::SearchFieldCopiesGoThroughCopy() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    QAction* search = r.window.findChild<QAction*>(QStringLiteral("messengerSearchAction"));
    search->trigger();
    QApplication::processEvents();
    auto* field = r.window.findChild<QLineEdit*>(QStringLiteral("messengerSearchField"));
    QVERIFY(field != nullptr && field->isVisible());
    field->setFocus();
    field->setText(QStringLiteral("projector"));
    field->selectAll();
    QTest::keyClick(field, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("projector"));

    r.core.store.clipboard.text.clear();
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    field->setFocus();
    field->selectAll();
    EditAction(r, "messengerCutAction")->trigger();
    QCOMPARE(r.core.store.clipboard.text, QStringLiteral("projector"));
    QVERIFY(field->text().isEmpty());
}

void WindowCopyTest::EditMenuItems() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QAction* copy = EditAction(r, "messengerCopyAction");
    QVERIFY(copy != nullptr);
    const QMenu* edit = nullptr;
    for (const QMenu* menu : r.window.findChildren<QMenu*>()) {
        if (menu->actions().contains(copy)) {
            edit = menu;
        }
    }
    QVERIFY(edit != nullptr);
    QStringList items;
    for (const QAction* action : edit->actions()) {
        if (!action->isSeparator()) {
            items.append(action->text());
        }
    }
    QCOMPARE(items, (QStringList{QStringLiteral("&Undo"), QStringLiteral("&Redo"), QStringLiteral("Cu&t"),
                                 QStringLiteral("&Copy"), QStringLiteral("&Paste"), QStringLiteral("&Search…")}));
    QCOMPARE(copy->shortcut(), QKeySequence(QKeySequence::Copy));
}

namespace {
const Area kArea{&MakeArea<WindowCopyTest>};
}  

}  

#include "window_copy_test.moc"
