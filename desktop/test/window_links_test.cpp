
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QToolButton>
#include <QUrl>

#include <optional>

#include "src/app/app.h"
#include "src/app/browser.h"
#include "src/app/clipboard_owner.h"
#include "src/ui/messenger/link_dialog.h"
#include "src/ui/messenger/style_box.h"
#include "src/ui/messenger/styled_text.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowLinksTest final : public WindowTest {
    Q_OBJECT

   public slots:
    void TakeUrl(const QUrl& url) { opened_.append(url); }

   private slots:
    void BubbleTakesTheMarkersAsFormats();
    void PeerHtmlStaysText();
    void ClickOnALinkShowsTheDialog();
    void PressOffTheLinkClicksNothing();
    void DialogCopiesAndOpens();
    void DialogOffersTorBrowserWhenInstalled();
    void ChooserOffOpensAtOnce();
    void LinkMenuCopiesAndOpens();
    void LockClosesTheDialog();
    void StyleBoxOverASelection();
    void StyleKeysAndUndo();
    void StyleBoxRefusesItalicBesideUnderline();
    void EmojiInTheBoxAreLarger();
    void StyleBoxKeepsANoBreakSpace();
    void CaptionIsPlain();
    void ClipboardOwnerMarksAndClearsItsCopy();
    void OpenLinkInTheDefaultBrowser();
    void AppPutsCopiesOpensLinksAndClearsAtALock();

   private:
    QList<QUrl> opened_;
};

namespace {

QString BooksUrl() { return QStringLiteral("https://example.org/books"); }

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
QPlainTextEdit& Text(NotesWindow& r) {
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

std::optional<QPoint> LinkPoint(NotesWindow& r, const QString& msgId) {
    QListView& list = Timeline(r);
    const int row = RowOf(r, msgId);
    const QModelIndex index = list.model()->index(row, 0);
    list.scrollTo(index, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    const QRect rect = list.visualRect(index);
    const auto* bubbles = qobject_cast<const em::BubbleDelegate*>(list.itemDelegate());
    constexpr int kStep = 2;
    for (int y = rect.top(); y < rect.bottom(); y += kStep) {
        for (int x = rect.left(); x < rect.right(); x += kStep) {
            if (!bubbles->LinkAt(list.font(), row, QPoint(x, y) - rect.topLeft()).isEmpty()) {
                return QPoint(x, y);
            }
        }
    }
    return std::nullopt;
}

void Click(NotesWindow& r, const QPoint& at) {
    QWidget* viewport = Timeline(r).viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, at);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, at);
    QApplication::processEvents();
}

em::LinkDialog* Dialog(NotesWindow& r) {
    for (em::LinkDialog* dialog : r.window.findChildren<em::LinkDialog*>()) {
        if (dialog->isVisible()) {
            return dialog;
        }
    }
    return nullptr;
}

QPushButton* DialogButton(NotesWindow& r, const char* name) {
    return Dialog(r)->findChild<QPushButton*>(QLatin1StringView(name));
}

QMenu* LinkMenu() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* menu = qobject_cast<QMenu*>(widget);
        if (menu != nullptr && menu->objectName() == QStringLiteral("messengerLinkMenu") && menu->isVisible()) {
            return menu;
        }
    }
    return nullptr;
}

em::StyleBox* Box(NotesWindow& r) {
    auto* box = r.window.findChild<em::StyleBox*>();
    return box != nullptr && box->isVisible() ? box : nullptr;
}

QToolButton* BoxButton(NotesWindow& r, const char* name) {
    return Box(r)->findChild<QToolButton*>(QLatin1StringView(name));
}

void TypeAndSelect(NotesWindow& r, const QString& text, const QString& word) {
    QPlainTextEdit& field = Text(r);
    field.setFocus();
    field.setPlainText(text);
    QTextCursor cursor = field.textCursor();
    const auto start = static_cast<int>(text.indexOf(word));
    cursor.setPosition(start);
    cursor.setPosition(start + static_cast<int>(word.size()), QTextCursor::KeepAnchor);
    field.setTextCursor(cursor);
    QApplication::processEvents();
}

bool HostHasFlatpakTor() {
    return QFileInfo::exists(QStringLiteral("/var/lib/flatpak/exports/bin/org.torproject.torbrowser-launcher"));
}

class TorPlaces {
   public:
    TorPlaces() : path_(qgetenv("PATH")), home_(qgetenv("HOME")) {
        qputenv("PATH", dir_.path().toUtf8());
        qputenv("HOME", dir_.path().toUtf8());
    }
    TorPlaces(const TorPlaces&) = delete;
    TorPlaces& operator=(const TorPlaces&) = delete;
    TorPlaces(TorPlaces&&) = delete;
    TorPlaces& operator=(TorPlaces&&) = delete;
    ~TorPlaces() {
        qputenv("PATH", path_);
        qputenv("HOME", home_);
    }
    bool Install() const {
        QFile launcher(dir_.filePath(QStringLiteral("torbrowser-launcher")));
        return launcher.open(QIODevice::WriteOnly) && launcher.write("#!/bin/sh\n") > 0 &&
               launcher.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
    }

   private:
    QTemporaryDir dir_;
    QByteArray path_;
    QByteArray home_;
};

}  

void WindowLinksTest::BubbleTakesTheMarkersAsFormats() {
    constexpr double kPoints = 10;
    constexpr double kJumboOfTwo = 2.1;
    QFont font;
    font.setPointSizeF(kPoints);
    QTextDocument document;
    em::styled_text::Build(document, QStringLiteral("*a* _b_ __c__ ~d~ https://x.org 😀"), font, Qt::blue);
    const QString text = document.toPlainText();
    QCOMPARE(text, QStringLiteral("a b c d https://x.org 😀"));
    const auto formatAt = [&document](int position) {
        QTextCursor cursor(&document);
        cursor.setPosition(position + 1);
        return cursor.charFormat();
    };
    QCOMPARE(formatAt(0).fontWeight(), int(QFont::Bold));
    QVERIFY(formatAt(2).fontItalic());
    QVERIFY(formatAt(4).fontUnderline());
    QVERIFY(formatAt(6).fontStrikeOut());
    QVERIFY(formatAt(1).fontWeight() != int(QFont::Bold));
    const int link = static_cast<int>(text.indexOf(QStringLiteral("https")));
    QVERIFY(formatAt(link).isAnchor());
    QCOMPARE(formatAt(link).anchorHref(), QStringLiteral("https://x.org"));
    QCOMPARE(formatAt(link).foreground().color(), QColor(Qt::blue));
    const int emoji = static_cast<int>(text.indexOf(QStringLiteral("😀")));
    QCOMPARE(formatAt(emoji).fontFamilies().toStringList(), QStringList{em::styled_text::EmojiFamily()});
    QCOMPARE(formatAt(emoji).fontPointSize(), kPoints * em::styled_text::kEmojiScale);

    QTextDocument jumbo;
    em::styled_text::Build(jumbo, QStringLiteral("😀😀"), font, Qt::blue);
    QTextCursor cursor(&jumbo);
    cursor.setPosition(1);
    QCOMPARE(cursor.charFormat().fontPointSize(), kPoints * kJumboOfTwo);

    QTextDocument crlf;
    em::styled_text::Build(crlf, QStringLiteral("a\r\nb\r\n*c* https://x.org"), font, Qt::blue);
    const QString crlfText = crlf.toPlainText();
    QCOMPARE(crlfText, QStringLiteral("a\nb\nc https://x.org"));
    QTextCursor at(&crlf);
    const int linkStart = static_cast<int>(crlfText.indexOf(QStringLiteral("https")));
    at.setPosition(linkStart + 1);
    QVERIFY(at.charFormat().isAnchor());
    at.setPosition(linkStart);
    QVERIFY(!at.charFormat().isAnchor());
    at.setPosition(static_cast<int>(crlfText.indexOf(u'c')) + 1);
    QCOMPARE(at.charFormat().fontWeight(), int(QFont::Bold));
}

void WindowLinksTest::PeerHtmlStaysText() {
    QTextDocument document;
    const QString html = QStringLiteral("<b>bold</b> <a href=\"https://x.org\">x</a> <img src=x>");
    em::styled_text::Build(document, html, QFont(), Qt::blue);
    QCOMPARE(document.toPlainText(), html);
    QTextCursor cursor(&document);
    cursor.setPosition(4);
    QVERIFY(cursor.charFormat().fontWeight() != int(QFont::Bold));
    QVERIFY(!cursor.charFormat().isAnchor());
}

void WindowLinksTest::ClickOnALinkShowsTheDialog() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    QTest::mouseMove(Timeline(r).viewport(), at.value_or(QPoint()));
    QCOMPARE(Timeline(r).viewport()->cursor().shape(), Qt::PointingHandCursor);
    Click(r, at.value_or(QPoint()));
    QCOMPARE(r.core.store.links.asked, BooksUrl());
    QVERIFY(Dialog(r) != nullptr);
    QCOMPARE(Dialog(r)->findChild<QLabel*>(QStringLiteral("linkAddress"))->text(), BooksUrl());
    QCOMPARE(Dialog(r)->findChild<QLabel*>(QStringLiteral("linkAddress"))->textFormat(), Qt::PlainText);
    DialogButton(r, "linkCancel")->click();
    QApplication::processEvents();
    QVERIFY(r.core.store.links.asked.isEmpty());
    QVERIFY(Dialog(r) == nullptr);
    Click(r, at.value_or(QPoint()));
    QVERIFY(Dialog(r) != nullptr);
    QTest::keyClick(Dialog(r), Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(r.core.store.links.asked.isEmpty());
    QVERIFY(Dialog(r) == nullptr);
}

void WindowLinksTest::PressOffTheLinkClicksNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    QWidget* viewport = Timeline(r).viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, at.value_or(QPoint()));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(1, 1));
    Click(r, QPoint(1, 1));
    QApplication::processEvents();
    QVERIFY(r.core.store.links.asked.isEmpty());
    QVERIFY(Dialog(r) == nullptr);
}

void WindowLinksTest::DialogCopiesAndOpens() {
    if (HostHasFlatpakTor()) {
        QSKIP("the host has the system Flatpak's Tor Browser");
    }
    const TorPlaces places;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    Click(r, at.value_or(QPoint()));
    QVERIFY(Dialog(r) != nullptr);
    QVERIFY(DialogButton(r, "linkOpenTor") == nullptr);
    DialogButton(r, "linkCopy")->click();
    QApplication::processEvents();
    QCOMPARE(r.core.store.clipboard.text, BooksUrl());
    QCOMPARE(r.core.store.clipboard.copies, std::uint64_t{1});
    QVERIFY(Dialog(r) == nullptr);

    Click(r, at.value_or(QPoint()));
    DialogButton(r, "linkOpenDefault")->click();
    QApplication::processEvents();
    QCOMPARE(r.core.store.links.opened, BooksUrl());
    QVERIFY(r.core.store.links.browser == em::Browser::Default);
    QCOMPARE(r.core.store.links.opens, std::uint64_t{1});
    QVERIFY(Dialog(r) == nullptr);
}

void WindowLinksTest::DialogOffersTorBrowserWhenInstalled() {
    const TorPlaces places;
    QVERIFY(places.Install());
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    Click(r, at.value_or(QPoint()));
    QVERIFY(Dialog(r) != nullptr);
    QVERIFY(DialogButton(r, "linkOpenTor") != nullptr);
    QVERIFY(DialogButton(r, "linkCancel")->isDefault());
    DialogButton(r, "linkOpenTor")->click();
    QApplication::processEvents();
    QVERIFY(r.core.store.links.browser == em::Browser::Tor);
    QCOMPARE(r.core.store.links.opens, std::uint64_t{1});
}

void WindowLinksTest::ChooserOffOpensAtOnce() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("url_force_chooser"), false);
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    Click(r, at.value_or(QPoint()));
    QVERIFY(Dialog(r) == nullptr);
    QCOMPARE(r.core.store.links.opened, BooksUrl());
    QVERIFY(r.core.store.links.browser == em::Browser::TorFirst);
    QCOMPARE(r.core.store.links.opens, std::uint64_t{1});
}

void WindowLinksTest::LinkMenuCopiesAndOpens() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    QWidget* viewport = Timeline(r).viewport();
    const auto rightClick = [viewport](const QPoint& pos) {
        QContextMenuEvent event(QContextMenuEvent::Mouse, pos, viewport->mapToGlobal(pos));
        QApplication::sendEvent(viewport, &event);
        QApplication::processEvents();
    };
    rightClick(QPoint(1, 1));
    QVERIFY(LinkMenu() == nullptr);

    rightClick(at.value_or(QPoint()));
    QMenu* menu = LinkMenu();
    QVERIFY(menu != nullptr);
    QAction* copy = Item(menu, QStringLiteral("Copy link address"));
    QVERIFY(copy != nullptr);
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(copy).center());
    QApplication::processEvents();
    QVERIFY(LinkMenu() == nullptr);
    QCOMPARE(r.core.store.clipboard.text, BooksUrl());

    rightClick(at.value_or(QPoint()));
    menu = LinkMenu();
    QVERIFY(menu != nullptr);
    QAction* open = Item(menu, QStringLiteral("Open link"));
    QVERIFY(open != nullptr);
    QTest::mouseClick(menu->windowHandle(), Qt::LeftButton, {}, menu->actionGeometry(open).center());
    QApplication::processEvents();
    QCOMPARE(r.core.store.links.asked, BooksUrl());
}

void WindowLinksTest::LockClosesTheDialog() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const std::optional<QPoint> at = LinkPoint(r, QStringLiteral("m3"));
    QVERIFY(at.has_value());
    Click(r, at.value_or(QPoint()));
    QVERIFY(Dialog(r) != nullptr);
    r.core.dispatcher.OnKeeperLine(R"({"event":"mode_changed","mode":"soft-lock","reason":"idle"})");
    QApplication::processEvents();
    QVERIFY(r.core.store.links.asked.isEmpty());
    QVERIFY(Dialog(r) == nullptr);
}

void WindowLinksTest::StyleBoxOverASelection() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    TypeAndSelect(r, QStringLiteral("say hello"), QStringLiteral("hello"));
    QVERIFY(Box(r) != nullptr);
    QVERIFY(!BoxButton(r, "styleBold")->isChecked());
    BoxButton(r, "styleBold")->click();
    QApplication::processEvents();
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *hello*"));
    QCOMPARE(Text(r).textCursor().selectionStart(), 4);
    QCOMPARE(Text(r).textCursor().selectionEnd(), 11);
    QCOMPARE(Text(r).textCursor().position(), 11);
    QVERIFY(BoxButton(r, "styleBold")->isChecked());
    QVERIFY(Box(r)->geometry().bottom() < Text(r).mapTo(&r.window, QPoint(0, 0)).y());
    BoxButton(r, "styleItalic")->click();
    QApplication::processEvents();
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *_hello_*"));
    QCOMPARE(Text(r).textCursor().position(), 13);
    QCOMPARE(r.core.store.drafts.messages.value(kStubChatId), QStringLiteral("say *_hello_*"));
    BoxButton(r, "styleBold")->click();
    QApplication::processEvents();
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say _hello_"));
    QTextCursor cursor = Text(r).textCursor();
    cursor.clearSelection();
    Text(r).setTextCursor(cursor);
    QApplication::processEvents();
    QVERIFY(Box(r) == nullptr);
}

void WindowLinksTest::StyleKeysAndUndo() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    TypeAndSelect(r, QStringLiteral("say hello"), QStringLiteral("hello"));
    QTest::keyClick(&Text(r), Qt::Key_B, Qt::ControlModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *hello*"));
    QTest::keyClick(&Text(r), Qt::Key_U, Qt::ControlModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *__hello__*"));
    QTest::keyClick(&Text(r), Qt::Key_X, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *__~hello~__*"));
    QTest::keyClick(&Text(r), Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *__hello__*"));
    QTest::keyClick(&Text(r), Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *hello*"));
    QTextCursor cursor = Text(r).textCursor();
    cursor.clearSelection();
    Text(r).setTextCursor(cursor);
    QTest::keyClick(&Text(r), Qt::Key_I, Qt::ControlModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say *hello*"));
}

void WindowLinksTest::StyleBoxRefusesItalicBesideUnderline() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    TypeAndSelect(r, QStringLiteral("say __hello__"), QStringLiteral("hello"));
    QVERIFY(Box(r) != nullptr);
    QVERIFY(BoxButton(r, "styleUnderline")->isChecked());
    QVERIFY(!BoxButton(r, "styleItalic")->isEnabled());
    QVERIFY(BoxButton(r, "styleBold")->isEnabled());
    QTest::keyClick(&Text(r), Qt::Key_I, Qt::ControlModifier);
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("say __hello__"));
}

void WindowLinksTest::EmojiInTheBoxAreLarger() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    Text(r).setFocus();
    Text(r).insertPlainText(QStringLiteral("ok 👍"));
    QApplication::processEvents();
    QCOMPARE(Text(r).toPlainText(), QStringLiteral("ok 👍"));
    const QTextBlock block = Text(r).document()->firstBlock();
    const QList<QTextLayout::FormatRange> formats = block.layout()->formats();
    QCOMPARE(formats.size(), 1);
    QCOMPARE(formats.first().start, 3);
    QCOMPARE(formats.first().length, 2);
    QCOMPARE(formats.first().format.fontFamilies().toStringList(), QStringList{em::styled_text::EmojiFamily()});
    QFont bigger = Text(r).font();
    bigger.setPointSizeF(bigger.pointSizeF() * 2);
    Text(r).setFont(bigger);
    QApplication::processEvents();
    QCOMPARE(Text(r).document()->firstBlock().layout()->formats().first().format.fontPointSize(),
             bigger.pointSizeF() * em::styled_text::kEmojiScale);
    QTest::keyClick(&Text(r), Qt::Key_Backspace);
    QApplication::processEvents();
    QVERIFY(Text(r).document()->firstBlock().layout()->formats().isEmpty());
}

void WindowLinksTest::StyleBoxKeepsANoBreakSpace() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QString words = QStringLiteral("a") + QChar(0x00A0) + QStringLiteral("b");
    TypeAndSelect(r, QStringLiteral("say ") + words, words);
    BoxButton(r, "styleBold")->click();
    QApplication::processEvents();
    QCOMPARE(Text(r).document()->toRawText(), QStringLiteral("say *") + words + QStringLiteral("*"));
}

void WindowLinksTest::CaptionIsPlain() {
    em::ChatTimeline timeline = StubTimeline();
    timeline.rows.append(StubRow("file", "in", 1, "mcap", "",
                                 {{QStringLiteral("name"), QStringLiteral("a.txt")},
                                  {QStringLiteral("size"), 1},
                                  {QStringLiteral("state"), QStringLiteral("ready")},
                                  {QStringLiteral("caption"), QStringLiteral("*see* https://example.org/cap")}}));
    NotesWindow r;
    QVERIFY(OpenAlice(r, timeline));
    QVERIFY(RowOf(r, QStringLiteral("mcap")) >= 0);
    QVERIFY(!LinkPoint(r, QStringLiteral("mcap")).has_value());
    QVERIFY(LinkPoint(r, QStringLiteral("m3")).has_value());
}

void WindowLinksTest::ClipboardOwnerMarksAndClearsItsCopy() {
    int ran = 0;
    constexpr std::chrono::milliseconds kClearAfter{20};
    em::ClipboardOwner owner(kClearAfter, [&ran] { ++ran; });
    QClipboard* clipboard = QGuiApplication::clipboard();
    owner.Put({.text = QStringLiteral("words"), .html = QStringLiteral("<em>words</em>"), .image = {}});
    QCOMPARE(clipboard->text(), QStringLiteral("words"));
    const QMimeData* data = clipboard->mimeData();
    QCOMPARE(data->data(QStringLiteral("x-kde-passwordManagerHint")), QByteArray("secret"));
    QCOMPARE(data->html(), QStringLiteral("<em>words</em>"));
    constexpr int kWait = 100;
    QTest::qWait(kWait);
    QCOMPARE(ran, 1);
    owner.Clear();
    QVERIFY(clipboard->text().isEmpty());
    owner.Put({.text = QStringLiteral("words"), .html = {}, .image = {}});
    clipboard->setText(QStringLiteral("other"));
    owner.Clear();
    QCOMPARE(clipboard->text(), QStringLiteral("other"));
    owner.Put({.text = QStringLiteral("words"), .html = {}, .image = {}});
    clipboard->clear();
    clipboard->setText(QStringLiteral("words"));
    owner.Clear();
    QCOMPARE(clipboard->text(), QStringLiteral("words"));
    QTest::qWait(kWait);
    QCOMPARE(ran, 1);
    clipboard->clear();
}

void WindowLinksTest::OpenLinkInTheDefaultBrowser() {
    if (HostHasFlatpakTor()) {
        QSKIP("the host has the system Flatpak's Tor Browser");
    }
    const TorPlaces places;
    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "TakeUrl");
    opened_.clear();
    QVERIFY(em::OpenLink(BooksUrl(), em::Browser::Default));
    QVERIFY(em::OpenLink(BooksUrl(), em::Browser::TorFirst));
    QVERIFY(!em::OpenLink(BooksUrl(), em::Browser::Tor));
    const QString percent = QStringLiteral("https://example.org/100%");
    QVERIFY(em::OpenLink(percent, em::Browser::Default));
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
    QCOMPARE(opened_.size(), 3);
    QCOMPARE(opened_.at(0), QUrl(BooksUrl()));
    QCOMPARE(opened_.at(1), QUrl(BooksUrl()));
    QCOMPARE(opened_.at(2), QUrl(percent, QUrl::TolerantMode));
}

void WindowLinksTest::AppPutsCopiesOpensLinksAndClearsAtALock() {
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(WaitForInputEnabled(app));
    em::Dispatcher& dispatcher = app.dispatcher();
    dispatcher.OnKeeperLine(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"unlocked"})");
    QCOMPARE(app.state().lock.mode, QStringLiteral("unlocked"));

    dispatcher.OnAction(em::Source::Person, em::person_actions::kCopy, {{QStringLiteral("text"), QStringLiteral("app words")}});
    QClipboard* clipboard = QGuiApplication::clipboard();
    QCOMPARE(clipboard->text(), QStringLiteral("app words"));
    QCOMPARE(clipboard->mimeData()->data(QStringLiteral("x-kde-passwordManagerHint")), QByteArray("secret"));

    QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "TakeUrl");
    opened_.clear();
    dispatcher.OnAction(em::Source::Person, em::person_actions::kClickLink, {{QStringLiteral("url"), BooksUrl()}});
    dispatcher.OnAction(em::Source::Person, em::person_actions::kOpenLink,
                        {{QStringLiteral("url"), BooksUrl()}, {QStringLiteral("browser"), QStringLiteral("default")}});
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
    QCOMPARE(opened_, QList<QUrl>{QUrl(BooksUrl())});

    dispatcher.OnKeeperLine(R"({"event":"mode_changed","mode":"soft-lock","reason":"idle"})");
    QVERIFY(clipboard->text().isEmpty());
    QVERIFY(app.StopNotes());
}

namespace {
const Area kArea{&MakeArea<WindowLinksTest>};
}  

}  

#include "window_links_test.moc"
