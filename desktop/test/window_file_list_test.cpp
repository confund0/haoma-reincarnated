
#include <QAction>
#include <QActionGroup>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QProxyStyle>
#include <QPushButton>

#include <algorithm>
#include <array>
#include <string_view>

#include "src/ui/messenger/file_list_popup.h"
#include "src/ui/messenger/image_viewer.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowFileListTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ViewFilesShowsLoadingThenTheRows();
    void NoRowsAndRefusalHaveTheirWords();
    void ButtonsFollowTheSelectedRow();
    void OpenAndSaveAsSendForARowNotHeld();
    void ViewOpensTheViewerAboveTheList();
    void DeleteAsksWithCancelFocused();
    void ClickSelectsDoubleClickAndReturnAct();
    void ClosesWhenAnotherChatOpens();
    void DeletedRowLeavesTheList();
    void ThemeReachesTheOpenList();
};

namespace {

constexpr int kWaitMs = 2000;
constexpr qint64 kListedSize = 4096;
constexpr qint64 kListedTs = 1765000000;

struct Row {
    const char* msgId;
    const char* name;
    const char* mime;
    const char* state;
    const char* direction;
    bool deletable;
};

constexpr std::array kRows{
    Row{.msgId = "l-pic", .name = "pic.png", .mime = "image/png", .state = "ready", .direction = "in", .deletable = false},
    Row{.msgId = "l-pdf", .name = "notes.pdf", .mime = "application/pdf", .state = "ready", .direction = "out",
        .deletable = true},
    Row{.msgId = "l-dl", .name = "far.jpg", .mime = "image/jpeg", .state = "downloading", .direction = "in",
        .deletable = false},
    Row{.msgId = "l-jpg", .name = "a.jpg", .mime = "image/jpeg", .state = "ready", .direction = "in", .deletable = false},
    Row{.msgId = "l-gif", .name = "b.gif", .mime = "image/gif", .state = "ready", .direction = "in", .deletable = false},
    Row{.msgId = "l-webp", .name = "c.webp", .mime = "image/webp", .state = "ready", .direction = "in",
        .deletable = false},
    Row{.msgId = "l-tif", .name = "d.tif", .mime = "image/tiff", .state = "ready", .direction = "in",
        .deletable = false},
};
constexpr int kPicRow = 0;
constexpr int kPdfRow = 1;
constexpr int kDownloading = 2;
constexpr int kTiff = 6;

QJsonArray Files() {
    QJsonArray files;
    for (const Row& row : kRows) {
        files.append(QJsonObject{{QStringLiteral("msg_id"), QString::fromUtf8(row.msgId)},
                                 {QStringLiteral("direction"), QString::fromUtf8(row.direction)},
                                 {QStringLiteral("original_name"), QString::fromUtf8(row.name)},
                                 {QStringLiteral("mime"), QString::fromUtf8(row.mime)},
                                 {QStringLiteral("size"), kListedSize},
                                 {QStringLiteral("display_ts"), kListedTs},
                                 {QStringLiteral("state"), QString::fromUtf8(row.state)},
                                 {QStringLiteral("delivery_state"), QStringLiteral("delivered")},
                                 {QStringLiteral("deletable"), row.deletable}});
    }
    return files;
}

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    return std::count_if(r.sent.cbegin(), r.sent.cend(), [action](const Sent& s) { return s.name == nr::Word(action); });
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

QString LastOut(NotesWindow& r, std::string_view type) {
    QString id;
    for (const QJsonObject& frame : r.core.outbox.haoma) {
        if (frame.value(QStringLiteral("type")).toString() == nr::Word(type)) {
            id = frame.value(QStringLiteral("id")).toString();
        }
    }
    return id;
}

void Reply(NotesWindow& r, std::string_view type, const QString& id, const QJsonObject& payload) {
    const QJsonObject frame{
        {QStringLiteral("type"), nr::Word(type)}, {QStringLiteral("id"), id}, {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
}

bool BackToWindow(NotesWindow& r) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

em::FileListPopup* Popup(NotesWindow& r) {
    for (auto* popup : r.window.findChildren<em::FileListPopup*>(QStringLiteral("fileListPopup"))) {
        if (popup->isVisible()) {
            return popup;
        }
    }
    return nullptr;
}

em::ImageViewer* Viewer(NotesWindow& r) {
    auto* viewer = r.window.findChild<em::ImageViewer*>(QStringLiteral("messengerImageViewer"));
    return viewer != nullptr && viewer->isVisible() ? viewer : nullptr;
}

em::FileListPopup* OpenList(NotesWindow& r) {
    if (!OpenAlice(r)) {
        return nullptr;
    }
    SearchConnected(r);
    if (!RightClickRow(r, kStubChatName) || !QTest::qWaitFor([] { return ShownMenu() != nullptr; }, kWaitMs)) {
        return nullptr;
    }
    QMenu* menu = ShownMenu();
    QAction* item = Item(menu, QStringLiteral("View files…"));
    if (item == nullptr) {
        return nullptr;
    }
    item->trigger();
    menu->close();
    QApplication::processEvents();
    return Popup(r);
}

void Answer(NotesWindow& r, const QJsonArray& files) {
    Reply(r, haoma::wire::kFilesList, LastOut(r, haoma::wire::kListFiles),
          {{QStringLiteral("chat_id"), kStubChatId}, {QStringLiteral("files"), files}});
}

em::FileListPopup* OpenRows(NotesWindow& r) {
    if (OpenList(r) == nullptr) {
        return nullptr;
    }
    Answer(r, Files());
    return Popup(r);
}

QString Words(em::FileListPopup* popup) {
    const auto* words = popup->findChild<QLabel*>(QStringLiteral("fileListWords"));
    return words->isVisible() ? words->text() : QString();
}

QListWidget& List(em::FileListPopup* popup) { return *popup->findChild<QListWidget*>(QStringLiteral("fileListRows")); }

QPushButton& Button(em::FileListPopup* popup, const char* name) {
    return *popup->findChild<QPushButton*>(QString::fromLatin1(name));
}

QStringList Names(em::FileListPopup* popup) {
    QStringList names;
    for (int row = 0; row < List(popup).count(); ++row) {
        names.append(List(popup).item(row)->text());
    }
    return names;
}

void Select(em::FileListPopup* popup, int row) {
    List(popup).setCurrentRow(row);
    QApplication::processEvents();
}

QPoint RowCentre(em::FileListPopup* popup, int row) {
    return List(popup).visualItemRect(List(popup).item(row)).center();
}

void Accept(QDialog* dialog) { dialog->accept(); }

class SingleClickStyle final : public QProxyStyle {
   public:
    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* returned) const override {
        return hint == SH_ItemView_ActivateItemOnSingleClick ? 1
                                                              : QProxyStyle::styleHint(hint, option, widget, returned);
    }
};

}  

void WindowFileListTest::ViewFilesShowsLoadingThenTheRows() {
    NotesWindow r;
    em::FileListPopup* popup = OpenList(r);
    QVERIFY(popup != nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kViewFiles), 1);
    QCOMPARE(LastSent(r, em::person_actions::kViewFiles)->args.value(QStringLiteral("chat_id")).toString(),
             kStubChatId);
    QVERIFY(!LastOut(r, haoma::wire::kListFiles).isEmpty());
    QCOMPARE(Words(popup), QStringLiteral("Loading…"));
    Answer(r, Files());
    QVERIFY(Words(popup).isEmpty());
    QVERIFY(List(popup).isVisible());
    QCOMPARE(Names(popup).size(), static_cast<qsizetype>(kRows.size()));
    QCOMPARE(Names(popup).first(), QStringLiteral("pic.png"));
    QTest::keyClick(&List(popup), Qt::Key_Escape);
    QVERIFY(BackToWindow(r));
    QVERIFY(Popup(r) == nullptr);
}

void WindowFileListTest::NoRowsAndRefusalHaveTheirWords() {
    {
        NotesWindow r;
        em::FileListPopup* popup = OpenList(r);
        QVERIFY(popup != nullptr);
        Answer(r, {});
        QCOMPARE(Words(popup), QStringLiteral("No attachments in this chat."));
        QVERIFY(BackToWindow(r));
    }
    NotesWindow r;
    em::FileListPopup* popup = OpenList(r);
    QVERIFY(popup != nullptr);
    Reply(r, haoma::wire::kError, LastOut(r, haoma::wire::kListFiles),
          {{QStringLiteral("code"), QStringLiteral("storage_error")}});
    QCOMPARE(Words(popup), QStringLiteral("The files could not be listed."));
    QVERIFY(BackToWindow(r));
}

void WindowFileListTest::ButtonsFollowTheSelectedRow() {
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    for (int row = 0; row < static_cast<int>(kRows.size()); ++row) {
        const Row& want = kRows.at(static_cast<std::size_t>(row));
        Select(popup, row);
        const bool ready = QByteArray(want.state) == "ready";
        const bool picture = ready && row != kTiff && QByteArray(want.mime).startsWith("image/");
        QVERIFY2(Button(popup, "fileListView").isEnabled() == picture, want.msgId);
        QVERIFY2(Button(popup, "fileListSaveAs").isEnabled() == ready, want.msgId);
        QVERIFY2(Button(popup, "fileListOpen").isEnabled() == ready, want.msgId);
        QVERIFY2(Button(popup, "fileListDelete").isEnabled() == want.deletable, want.msgId);
    }
    QVERIFY(BackToWindow(r));
}

void WindowFileListTest::OpenAndSaveAsSendForARowNotHeld() {
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), TestDir().path());
    Select(popup, kPdfRow);
    Button(popup, "fileListOpen").click();
    QApplication::processEvents();
    QCOMPARE(LastSent(r, em::person_actions::kOpenFile)->args.value(QStringLiteral("msg_id")).toString(),
             QStringLiteral("l-pdf"));
    QVERIFY(!LastOut(r, haoma::wire::kOpenFile).isEmpty());
    Button(popup, "fileListSaveAs").click();
    QApplication::processEvents();
    QFileDialog* dialog = nullptr;
    for (QFileDialog* shown : r.window.findChildren<QFileDialog*>(QStringLiteral("fileSaveAsDialog"))) {
        dialog = shown->isVisible() ? shown : dialog;
    }
    QVERIFY(dialog != nullptr);
    QCOMPARE(QFileInfo(dialog->selectedFiles().value(0)).fileName(), QStringLiteral("notes.pdf"));
    Accept(dialog);
    QVERIFY(BackToWindow(r));
    const Sent* save = LastSent(r, em::person_actions::kSaveFile);
    QVERIFY(save != nullptr);
    QCOMPARE(save->args.value(QStringLiteral("msg_id")).toString(), QStringLiteral("l-pdf"));
    QVERIFY(!LastOut(r, haoma::wire::kSaveFile).isEmpty());
    QVERIFY(Popup(r) != nullptr);
}

void WindowFileListTest::ViewOpensTheViewerAboveTheList() {
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    Select(popup, kPicRow);
    Button(popup, "fileListView").click();
    QApplication::processEvents();
    em::ImageViewer* viewer = Viewer(r);
    QVERIFY(viewer != nullptr);
    QCOMPARE(viewer->Row().msgId, QStringLiteral("l-pic"));
    QVERIFY(Popup(r) != nullptr);
    const QWidgetList order = Messenger(r)->findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
    QVERIFY(order.indexOf(viewer) > order.indexOf(popup));
    QTest::keyClick(viewer, Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(Viewer(r) == nullptr);
    QVERIFY(Popup(r) != nullptr);
    QVERIFY(BackToWindow(r));
}

void WindowFileListTest::DeleteAsksWithCancelFocused() {
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    QVERIFY(BackToWindow(r));
    Select(popup, kPdfRow);
    Button(popup, "fileListDelete").click();
    QApplication::processEvents();
    const auto* title = popup->findChild<QLabel*>(QStringLiteral("fileListConfirmTitle"));
    QVERIFY(title->isVisible());
    QCOMPARE(title->text(), QStringLiteral("Delete attachment?"));
    QVERIFY(popup->findChild<QLabel*>(QStringLiteral("fileListConfirm"))->text().contains(QStringLiteral("notes.pdf")));
    QPushButton& cancel = Button(popup, "fileListConfirmCancel");
    QVERIFY(cancel.hasFocus());
    QTest::keyClick(&cancel, Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), 0);
    QVERIFY(!title->isVisible());
    QVERIFY(Popup(r) != nullptr);
    Button(popup, "fileListDelete").click();
    Button(popup, "fileListConfirmDelete").click();
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kDeleteMessage), 1);
    QCOMPARE(LastSent(r, em::person_actions::kDeleteMessage)->args.value(QStringLiteral("msg_id")).toString(),
             QStringLiteral("l-pdf"));
}

void WindowFileListTest::ClickSelectsDoubleClickAndReturnAct() {
    SingleClickStyle style;
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    QVERIFY(BackToWindow(r));
    List(popup).setStyle(&style);
    QWidget* viewport = List(popup).viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, {}, RowCentre(popup, kPdfRow));
    QApplication::processEvents();
    QCOMPARE(List(popup).currentRow(), kPdfRow);
    QCOMPARE(SentCount(r, em::person_actions::kOpenFile), 0);
    QTest::mouseDClick(viewport, Qt::LeftButton, {}, RowCentre(popup, kPdfRow));
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kOpenFile), 1);
    QVERIFY(Viewer(r) == nullptr);
    Select(popup, kPicRow);
    List(popup).setFocus();
    QTest::keyClick(&List(popup), Qt::Key_Return);
    QApplication::processEvents();
    QVERIFY(Viewer(r) != nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kOpenFile), 1);
    QVERIFY(BackToWindow(r));
}

void WindowFileListTest::ClosesWhenAnotherChatOpens() {
    NotesWindow r;
    QVERIFY(OpenRows(r) != nullptr);
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kSelectChat,
                               {{QStringLiteral("chat_id"), QStringLiteral("c-bob")}});
    QApplication::processEvents();
    QVERIFY(Popup(r) == nullptr);
    QVERIFY(BackToWindow(r));
}

void WindowFileListTest::DeletedRowLeavesTheList() {
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    PushHaoma(r, haoma::wire::kTimelineEvent,
              {{QStringLiteral("event"), QJsonObject{{QStringLiteral("chat_id"), kStubChatId},
                                                     {QStringLiteral("msg_id"), QStringLiteral("l-pic")},
                                                     {QStringLiteral("kind"), QStringLiteral("file")},
                                                     {QStringLiteral("direction"), QStringLiteral("in")},
                                                     {QStringLiteral("deleted_at"), 1}}}});
    QApplication::processEvents();
    QCOMPARE(Names(popup).size(), static_cast<qsizetype>(kRows.size()) - 1);
    QVERIFY(!Names(popup).contains(QStringLiteral("pic.png")));
    QVERIFY(Names(popup).contains(QStringLiteral("far.jpg")));
    QCOMPARE(kRows.at(kDownloading).name, "far.jpg");
    QVERIFY(BackToWindow(r));
}

void WindowFileListTest::ThemeReachesTheOpenList() {
    NotesWindow r;
    em::FileListPopup* popup = OpenRows(r);
    QVERIFY(popup != nullptr);
    const em::theme::Theme* before = &popup->Theme();
    QAction* other = nullptr;
    for (QAction* action : r.window.ThemeGroup()->actions()) {
        other = (other == nullptr && !action->isChecked()) ? action : other;
    }
    QVERIFY(other != nullptr);
    QVERIFY(PickTheme(r, other->data().toString()));
    QApplication::processEvents();
    QVERIFY(Popup(r) != nullptr);
    QVERIFY(&popup->Theme() != before);
    QVERIFY(BackToWindow(r));
}

namespace {
const Area kArea{&MakeArea<WindowFileListTest>};
}  

}  

#include "window_file_list_test.moc"
