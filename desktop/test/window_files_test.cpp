
#include <QAbstractButton>
#include <QAction>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QTemporaryDir>
#include <QUrl>

#include <algorithm>
#include <string_view>

#include "src/ui/messenger/bubble_menu.h"
#include "src/ui/messenger/file_dialogs.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class UrlCatcher final : public QObject {
    Q_OBJECT

   public:
    QList<QUrl> opened;

   public slots:
    void Open(const QUrl& url) { opened.append(url); }
};

class WindowFilesTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void FileMenuByState();
    void CopyImageOnAPictureOnly();
    void SaveAsStartsWithTheSafeNameAndCancelSendsNothing();
    void SaveAsOkSendsSaveFile();
    void ConfirmBeforeOpen();
    void RowGoneClosesTheConfirm();
    void MismatchAsksFirst();
    void LockClosesEachDialog();
    void LockClosesTheReplaceQuestion();
    void StatusBarShowsTheWords();
};

namespace {

constexpr int kScanStep = 2;
constexpr qint64 kFileMinutesAgo = 5;
constexpr const char* kOpenCopy = "/data/files/open/r4nd0m.pdf";
constexpr int kFileSize = 1024;

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
const em::BubbleDelegate& Bubbles(NotesWindow& r) {
    return *qobject_cast<const em::BubbleDelegate*>(Timeline(r).itemDelegate());
}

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

QJsonObject FileBody(const char* name, const char* mime, const char* state) {
    return {{QStringLiteral("name"), QString::fromUtf8(name)},
            {QStringLiteral("size"), kFileSize},
            {QStringLiteral("mime"), QString::fromUtf8(mime)},
            {QStringLiteral("state"), QString::fromUtf8(state)}};
}

em::ChatTimeline FilesTimeline() {
    em::ChatTimeline chat = StubTimeline();
    chat.rows.append(StubRow("file", "out", kFileMinutesAgo, "f-out", "sent",
                             FileBody("mine.pdf", "application/pdf", "ready")));
    chat.rows.append(StubRow("file", "in", kFileMinutesAgo, "f-failed", "",
                             FileBody("late.pdf", "application/pdf", "failed_transient")));
    chat.rows.append(StubRow("file", "in", kFileMinutesAgo, "f-expired", "",
                             FileBody("old.pdf", "application/pdf", "expired")));
    chat.rows.append(StubRow("file", "in", kFileMinutesAgo, "f-blank", "", FileBody("../.hidden", "", "ready")));
    return chat;
}

bool OpenFiles(NotesWindow& r) {
    if (!OpenAlice(r, FilesTimeline())) {
        return false;
    }
    SearchConnected(r);
    r.core.store.timeline.paging[kStubChatId] = em::ChatPaging{};
    r.core.store.timeline.paging[kStubChatId].hasMore = false;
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
    FocusOff(r);
    RightClick(Timeline(r).viewport(), BubbleOf(r, msgId).topLeft() + QPoint(kScanStep, kScanStep));
    return ShownBubbleMenu();
}

bool BackToWindow(NotesWindow& r) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

bool CloseMenu(NotesWindow& r, QMenu* menu) {
    menu->close();
    QApplication::processEvents();
    return BackToWindow(r);
}

QAction* Item(QMenu* menu, const char* name) { return menu->findChild<QAction*>(QString::fromLatin1(name)); }

QStringList Items(QMenu* menu) {
    QStringList items;
    for (const QAction* action : menu->actions()) {
        items.append(action->text());
    }
    return items;
}

bool Choose(NotesWindow& r, const QString& msgId, const char* item) {
    QMenu* menu = MenuOf(r, msgId);
    if (menu == nullptr || Item(menu, item) == nullptr || !Item(menu, item)->isEnabled()) {
        return false;
    }
    const QPointer<QMenu> shown = menu;
    Item(menu, item)->trigger();
    QApplication::processEvents();
    if (shown != nullptr) {
        shown->close();
        QApplication::processEvents();
    }
    return true;
}

template <typename T>
T* Shown(NotesWindow& r, const char* name) {
    for (T* widget : r.window.findChildren<T*>(QString::fromLatin1(name))) {
        if (widget->isVisible()) {
            return widget;
        }
    }
    return nullptr;
}

QAbstractButton* ButtonNamed(QMessageBox* box, const char* name) {
    return box->findChild<QAbstractButton*>(QString::fromLatin1(name));
}

bool OpenReady(NotesWindow& r, const QString& msgId, const QJsonObject& ready) {
    if (!Choose(r, msgId, "messengerOpenAction")) {
        return false;
    }
    const QString id = LastOut(r, haoma::wire::kOpenFile);
    if (id.isEmpty()) {
        return false;
    }
    Reply(r, haoma::wire::kFileOpenReady, id, ready);
    return true;
}

QJsonObject Ready(const char* sniffed, bool matches) {
    return {{QStringLiteral("full_path"), QString::fromLatin1(kOpenCopy)},
            {QStringLiteral("sniffed_mime"), QString::fromUtf8(sniffed)},
            {QStringLiteral("mime_matches"), matches}};
}

void Accept(QDialog* dialog) { dialog->accept(); }

QLabel& StatusWords(NotesWindow& r) { return *r.window.findChild<QLabel*>(QStringLiteral("messengerStatusWords")); }

struct MenuCase {
    const char* msgId = nullptr;
    QStringList items;
    bool open = false;
    bool saveAs = false;
};

}  

void WindowFilesTest::FileMenuByState() {
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    const QStringList plain{QStringLiteral("React"), QStringLiteral("Open"), QStringLiteral("Save as..."),
                            QStringLiteral("Delete")};
    const QStringList retry{QStringLiteral("React"), QStringLiteral("Retry download"), QStringLiteral("Open"),
                            QStringLiteral("Save as..."), QStringLiteral("Delete")};
    for (const MenuCase& item : {MenuCase{.msgId = "m5", .items = plain, .open = true, .saveAs = true},
                                 MenuCase{.msgId = "f-out", .items = plain, .open = true, .saveAs = true},
                                 MenuCase{.msgId = "m6",
                                          .items = {QStringLiteral("React"), QStringLiteral("Open"),
                                                    QStringLiteral("Save as..."), QStringLiteral("Copy image"),
                                                    QStringLiteral("Delete")},
                                          .open = false,
                                          .saveAs = false},
                                 MenuCase{.msgId = "f-failed", .items = retry, .open = false, .saveAs = false},
                                 MenuCase{.msgId = "f-expired", .items = plain, .open = false, .saveAs = false}}) {
        QMenu* menu = MenuOf(r, QString::fromLatin1(item.msgId));
        QVERIFY2(menu != nullptr, item.msgId);
        QCOMPARE(Items(menu), item.items);
        QCOMPARE(Item(menu, "messengerOpenAction")->isEnabled(), item.open);
        QCOMPARE(Item(menu, "messengerSaveAsAction")->isEnabled(), item.saveAs);
        QVERIFY(CloseMenu(r, menu));
    }
    QVERIFY(Choose(r, QStringLiteral("f-failed"), "messengerRetryAction"));
    QVERIFY(LastSent(r, em::person_actions::kRetryDownload) != nullptr);
    QCOMPARE(LastSent(r, em::person_actions::kRetryDownload)->args.value(QStringLiteral("msg_id")).toString(),
             QStringLiteral("f-failed"));
    QVERIFY(!LastOut(r, haoma::wire::kRetryFiles).isEmpty());
    QVERIFY(BackToWindow(r));
}

void WindowFilesTest::CopyImageOnAPictureOnly() {
    NotesWindow r;
    em::ChatTimeline chat = FilesTimeline();
    chat.rows.append(
        StubRow("file", "in", kFileMinutesAgo, "f-pic", "", FileBody("photo.png", "image/png", "ready")));
    chat.rows.append(StubRow("file", "in", kFileMinutesAgo, "f-pic-late", "",
                             FileBody("later.jpg", "image/jpeg", "downloading")));
    QVERIFY(OpenAlice(r, chat));
    SearchConnected(r);
    const QStringList picture{QStringLiteral("React"), QStringLiteral("Open"), QStringLiteral("Save as..."),
                              QStringLiteral("Copy image"), QStringLiteral("Delete")};
    QMenu* menu = MenuOf(r, QStringLiteral("f-pic-late"));
    QVERIFY(menu != nullptr);
    QCOMPARE(Items(menu), picture);
    QVERIFY(!Item(menu, "messengerCopyImageAction")->isEnabled());
    QVERIFY(CloseMenu(r, menu));
    menu = MenuOf(r, QStringLiteral("m5"));
    QVERIFY(menu != nullptr);
    QVERIFY(Item(menu, "messengerCopyImageAction") == nullptr);
    QVERIFY(CloseMenu(r, menu));
    QVERIFY(Choose(r, QStringLiteral("f-pic"), "messengerCopyImageAction"));
    const Sent* sent = LastSent(r, em::person_actions::kCopyImage);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args.value(QStringLiteral("msg_id")).toString(), QStringLiteral("f-pic"));
    QCOMPARE(r.core.store.files.copy.msgId, QStringLiteral("f-pic"));
    QVERIFY(!r.core.store.files.copy.requestId.isEmpty());
    QCOMPARE(r.core.store.files.copy.requestId, LastOut(r, haoma::wire::kImageStream));
    QVERIFY(BackToWindow(r));
}

void WindowFilesTest::SaveAsStartsWithTheSafeNameAndCancelSendsNothing() {
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), TestDir().path());
    QVERIFY(Choose(r, QStringLiteral("f-blank"), "messengerSaveAsAction"));
    QPointer<QFileDialog> dialog = Shown<QFileDialog>(r, "fileSaveAsDialog");
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->testOption(QFileDialog::DontUseNativeDialog));
    QCOMPARE(dialog->acceptMode(), QFileDialog::AcceptSave);
    QCOMPARE(dialog->windowModality(), Qt::WindowModal);
    QCOMPARE(QFileInfo(dialog->directory().absolutePath()).canonicalFilePath(),
             QFileInfo(TestDir().path()).canonicalFilePath());
    QCOMPARE(QFileInfo(dialog->selectedFiles().value(0)).fileName(), QStringLiteral("hidden"));
    dialog->reject();
    QVERIFY(BackToWindow(r));
    QVERIFY(dialog.isNull());
    QCOMPARE(SentCount(r, em::person_actions::kSaveFile), 0);
    QVERIFY(LastOut(r, haoma::wire::kSaveFile).isEmpty());
}

void WindowFilesTest::SaveAsOkSendsSaveFile() {
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), TestDir().path());
    QVERIFY(Choose(r, QStringLiteral("m5"), "messengerSaveAsAction"));
    QFileDialog* dialog = Shown<QFileDialog>(r, "fileSaveAsDialog");
    QVERIFY(dialog != nullptr);
    QCOMPARE(QFileInfo(dialog->selectedFiles().value(0)).fileName(), QStringLiteral("minutes.pdf"));
    Accept(dialog);
    QVERIFY(BackToWindow(r));
    const Sent* sent = LastSent(r, em::person_actions::kSaveFile);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args.value(QStringLiteral("chat_id")).toString(), kStubChatId);
    QCOMPARE(sent->args.value(QStringLiteral("msg_id")).toString(), QStringLiteral("m5"));
    QCOMPARE(QFileInfo(sent->args.value(QStringLiteral("dest_dir")).toString()).canonicalFilePath(),
             QFileInfo(TestDir().path()).canonicalFilePath());
    QCOMPARE(sent->args.value(QStringLiteral("name")).toString(), QStringLiteral("minutes.pdf"));
    QVERIFY(!LastOut(r, haoma::wire::kSaveFile).isEmpty());
}

void WindowFilesTest::ConfirmBeforeOpen() {
    QVERIFY(em::kConfirmOpen);
    UrlCatcher catcher;
    QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "Open");
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    QVERIFY(OpenReady(r, QStringLiteral("m5"), Ready("application/pdf", true)));
    QMessageBox* confirm = Shown<QMessageBox>(r, "fileOpenConfirm");
    QVERIFY(confirm != nullptr);
    QCOMPARE(confirm->text(), QStringLiteral("Open in another app?"));
    QCOMPARE(confirm->informativeText(),
             QStringLiteral("The file opens in the system's app for its type. That app may keep it in its recent "
                            "files."));
    QCOMPARE(confirm->defaultButton(), ButtonNamed(confirm, "fileOpenCancel"));
    ButtonNamed(confirm, "fileOpenCancel")->click();
    QVERIFY(BackToWindow(r));
    QVERIFY(catcher.opened.isEmpty());
    QCOMPARE(SentCount(r, em::person_actions::kCancelOpen), 1);
    QCOMPARE(LastSent(r, em::person_actions::kCancelOpen)->args.value(QStringLiteral("msg_id")).toString(),
             QStringLiteral("m5"));

    QVERIFY(OpenReady(r, QStringLiteral("m5"), Ready("application/pdf", true)));
    confirm = Shown<QMessageBox>(r, "fileOpenConfirm");
    QVERIFY(confirm != nullptr);
    ButtonNamed(confirm, "fileOpenOpen")->click();
    QVERIFY(BackToWindow(r));
    QCOMPARE(SentCount(r, em::person_actions::kCancelOpen), 1);
    QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    QCOMPARE(catcher.opened, QList<QUrl>{QUrl::fromLocalFile(QString::fromLatin1(kOpenCopy))});
}

void WindowFilesTest::RowGoneClosesTheConfirm() {
    UrlCatcher catcher;
    QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "Open");
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    QVERIFY(OpenReady(r, QStringLiteral("m5"), Ready("application/pdf", true)));
    QPointer<QMessageBox> confirm = Shown<QMessageBox>(r, "fileOpenConfirm");
    QVERIFY(confirm != nullptr);
    const QList<em::TimelineRow>& rows = r.core.store.timeline.chats.value(kStubChatId).rows;
    const auto row = std::ranges::find(rows, QStringLiteral("m5"), &em::TimelineRow::msgId);
    QVERIFY(row != rows.cend());
    Reply(r, haoma::wire::kTimelineEventDeleted, {},
          {{QStringLiteral("chat_id"), kStubChatId}, {QStringLiteral("recv_seq"), static_cast<qint64>(row->recvSeq)}});
    QVERIFY(QTest::qWaitFor([&confirm] { return confirm.isNull() || !confirm->isVisible(); }));
    QVERIFY(BackToWindow(r));
    QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    QVERIFY(catcher.opened.isEmpty());
    QCOMPARE(SentCount(r, em::person_actions::kCancelOpen), 0);
    QVERIFY(!LastOut(r, haoma::wire::kWipeOpenTransient).isEmpty());
}

void WindowFilesTest::MismatchAsksFirst() {
    UrlCatcher catcher;
    QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "Open");
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    QVERIFY(OpenReady(r, QStringLiteral("m5"), Ready("image/jpeg", false)));
    QMessageBox* question = Shown<QMessageBox>(r, "fileTypeMismatch");
    QVERIFY(question != nullptr);
    QCOMPARE(question->text(), QStringLiteral("Type mismatch"));
    QCOMPARE(question->informativeText(),
             QStringLiteral("Sender claimed application/pdf, bytes look like image/jpeg. Open anyway?"));
    QCOMPARE(question->buttonRole(ButtonNamed(question, "fileOpenOpen")), QMessageBox::DestructiveRole);
    QCOMPARE(question->defaultButton(), ButtonNamed(question, "fileOpenCancel"));
    ButtonNamed(question, "fileOpenCancel")->click();
    QVERIFY(BackToWindow(r));
    QVERIFY(catcher.opened.isEmpty());
    QCOMPARE(SentCount(r, em::person_actions::kCancelOpen), 1);

    QVERIFY(OpenReady(r, QStringLiteral("f-blank"), Ready("", false)));
    question = Shown<QMessageBox>(r, "fileTypeMismatch");
    QVERIFY(question != nullptr);
    QCOMPARE(question->informativeText(), QStringLiteral("Sender claimed ?, bytes look like ?. Open anyway?"));
    ButtonNamed(question, "fileOpenOpen")->click();
    QVERIFY(BackToWindow(r));
    QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    QCOMPARE(catcher.opened.size(), 1);
}

void WindowFilesTest::LockClosesEachDialog() {
    UrlCatcher catcher;
    QDesktopServices::setUrlHandler(QStringLiteral("file"), &catcher, "Open");
    for (const char* dialogName : {"fileOpenConfirm", "fileTypeMismatch", "fileSaveAsDialog"}) {
        NotesWindow r;
        QVERIFY(OpenFiles(r));
        const QByteArray name(dialogName);
        if (name == "fileSaveAsDialog") {
            QVERIFY(Choose(r, QStringLiteral("m5"), "messengerSaveAsAction"));
        } else {
            QVERIFY(OpenReady(r, QStringLiteral("m5"), Ready("image/jpeg", name == "fileOpenConfirm")));
        }
        QPointer<QDialog> dialog = Shown<QDialog>(r, dialogName);
        QVERIFY2(dialog != nullptr, dialogName);
        Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
                   {QStringLiteral("mode"), QStringLiteral("soft-lock")},
                   {QStringLiteral("reason"), QStringLiteral("person")}});
        QVERIFY2(dialog.isNull() || !dialog->isVisible(), dialogName);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY2(dialog.isNull(), dialogName);
        QCOMPARE(SentCount(r, em::person_actions::kSaveFile), 0);
        QVERIFY(BackToWindow(r));
    }
    QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    QVERIFY(catcher.opened.isEmpty());
}

void WindowFilesTest::LockClosesTheReplaceQuestion() {
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), folder.path());
    QVERIFY(Choose(r, QStringLiteral("m5"), "messengerSaveAsAction"));
    QPointer<QFileDialog> dialog = Shown<QFileDialog>(r, "fileSaveAsDialog");
    QVERIFY(dialog != nullptr);
    QFile target(dialog->selectedFiles().value(0));
    QVERIFY(target.open(QIODevice::WriteOnly));
    target.close();
    Accept(dialog.data());
    QApplication::processEvents();
    QPointer<QMessageBox> question = Shown<QMessageBox>(r, "replaceQuestion");
    QVERIFY(question != nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kSaveFile), 0);
    ButtonNamed(question, "replaceReplace")->click();
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kSaveFile), 1);
    QVERIFY(BackToWindow(r));
    QVERIFY(Choose(r, QStringLiteral("m5"), "messengerSaveAsAction"));
    dialog = Shown<QFileDialog>(r, "fileSaveAsDialog");
    QVERIFY(dialog != nullptr);
    Accept(dialog.data());
    QApplication::processEvents();
    question = Shown<QMessageBox>(r, "replaceQuestion");
    QVERIFY(question != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(question.isNull() || !question->isVisible());
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(question.isNull());
    QCOMPARE(SentCount(r, em::person_actions::kSaveFile), 1);
    QVERIFY(BackToWindow(r));
}

void WindowFilesTest::StatusBarShowsTheWords() {
    NotesWindow r;
    QVERIFY(OpenFiles(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), TestDir().path());
    QVERIFY(Choose(r, QStringLiteral("m5"), "messengerSaveAsAction"));
    QFileDialog* dialog = Shown<QFileDialog>(r, "fileSaveAsDialog");
    QVERIFY(dialog != nullptr);
    Accept(dialog);
    QVERIFY(BackToWindow(r));
    Reply(r, haoma::wire::kError, LastOut(r, haoma::wire::kSaveFile),
          {{QStringLiteral("code"), QStringLiteral("dest_missing")},
           {QStringLiteral("message"), QStringLiteral("stat /home/x")}});
    QCOMPARE(StatusWords(r).text(), QStringLiteral("That folder is gone."));
}

namespace {

const Area kArea{&MakeArea<WindowFilesTest>};

}  

}  

#include "window_files_test.moc"
