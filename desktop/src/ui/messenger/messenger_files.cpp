
#include "src/ui/messenger/messenger_page.h"

#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QPlainTextEdit>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>

#include "src/app/log.h"
#include "src/core/events_map.h"
#include "src/core/files.h"
#include "src/core/files_list.h"
#include "src/core/settings_draft.h"
#include "src/core/store.h"
#include "src/ui/forgetful_file_dialog.h"
#include "src/ui/messenger/attach_dialog.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/file_dialogs.h"
#include "src/ui/messenger/file_list_popup.h"
#include "src/ui/messenger/image_viewer.h"
#include "src/ui/messenger/paste_dir.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcMessenger, "haoma.messenger")

struct OpenAt {
    QString chatId;
    QString msgId;
    std::uint64_t visit = 0;
};

bool OpenHeld(const Store& store, const OpenAt& at) {
    return store.files.visit == at.visit && store.timeline.openChat == at.chatId &&
           store.files.transients.contains(at.msgId);
}

}  

void MessengerPage::FollowFiles() {
    const FilesPart& files = store_->files;
    if (files.wordsCount != shownFileWords_) {
        shownFileWords_ = files.wordsCount;
        statusWords_->setText(files.words);
        statusClear_->start();
        qCDebug(lcMessenger) << "file words shown:" << shownFileWords_;
    }
    if (files.ready.count != shownOpenReady_) {
        shownOpenReady_ = files.ready.count;
        if (!files.ready.path.isEmpty()) {
            AskOpen(files.ready);
        }
    }
    if (files.imagesCount != shownImages_) {
        shownImages_ = files.imagesCount;
        chatView_->FollowImages();
    }
    FollowOpenQuestion();
    FollowViewer();
    FollowFileList();
    EmptyPastes();
}

void MessengerPage::AttachPastedImage(const QString& chatId, const QImage& image) {
    const QString path = paste_dir::Write(image, files::kMaxSendBytes);
    if (path.isEmpty()) {
        statusWords_->setText(QStringLiteral("The picture could not be pasted."));
        statusClear_->start();
        return;
    }
    ShowAttach(chatId, path);
}

void MessengerPage::EmptyPastes() {
    if (!paste_dir::Any() || store_->timeline.fileAsk) {
        return;
    }
    for (const AttachDialog* attach : findChildren<AttachDialog*>()) {
        if (!attach->IsClosed() && paste_dir::Holds(attach->Path())) {
            return;
        }
    }
    if (store_->files.sendsOut.isEmpty()) {
        paste_dir::Empty();
    }
}

void MessengerPage::OpenFileList(const QString& chatId) {
    if (chatId != timeline_->openChat) {
        OpenChat(chatId);
    }
    send_(person_actions::kViewFiles, {{QStringLiteral("chat_id"), chatId}});
    if (store_->files.list.chatId != chatId) {
        qCDebug(lcMessenger) << "file list of chat" << chatId << "refused; not opened";
        return;
    }
    if (fileList_ != nullptr) {
        fileList_->Close();
    }
    fileList_ = new FileListPopup(chatId, *theme_, this);
    connect(fileList_, &FileListPopup::ViewWanted, this, &MessengerPage::OpenViewer);
    connect(fileList_, &FileListPopup::OpenWanted, this, [this](const QString& listChat, const QString& msgId) {
        send_(person_actions::kOpenFile, {{QStringLiteral("chat_id"), listChat}, {QStringLiteral("msg_id"), msgId}});
    });
    connect(fileList_, &FileListPopup::SaveAsWanted, this, &MessengerPage::AskSaveAs);
    connect(fileList_, &FileListPopup::DeleteWanted, this, [this](const QString& listChat, const QString& msgId) {
        send_(person_actions::kDeleteMessage,
              {{QStringLiteral("chat_id"), listChat}, {QStringLiteral("msg_id"), msgId}});
    });
    qCDebug(lcMessenger) << "file list opens for chat" << chatId;
    OpenPopup(fileList_, fileList_->Rows());
    FollowFileList();
}

void MessengerPage::FollowFileList() {
    if (fileList_ == nullptr || fileList_->IsClosed()) {
        return;
    }
    const FilesList& list = store_->files.list;
    if (list.chatId != fileList_->ChatId()) {
        qCDebug(lcMessenger) << "file list of chat" << fileList_->ChatId() << ": its chat left or locked; closes";
        fileList_->Close();
        return;
    }
    fileList_->Show(list);
}

void MessengerPage::FollowOpenQuestion() {
    if (openQuestion_ == nullptr ||
        OpenHeld(*store_, {.chatId = openQuestion_->ChatId(), .msgId = openQuestion_->MsgId(), .visit = openVisit_})) {
        return;
    }
    qCDebug(lcMessenger) << "open question for" << openQuestion_->MsgId() << ": its open copy went; closes";
    openQuestion_->reject();
    openQuestion_ = nullptr;
}

void MessengerPage::OpenViewer(const QString& chatId, const QString& msgId) {
    if (viewer_ != nullptr) {
        return;
    }
    const QSize screen = this->screen() != nullptr ? this->screen()->availableSize() : QSize();
    const qreal ratio = this->screen() != nullptr ? this->screen()->devicePixelRatio() : 1.0;
    const int maxSide = static_cast<int>(std::max(screen.width(), screen.height()) * ratio);
    send_(person_actions::kViewImage, {{QStringLiteral("chat_id"), chatId},
                                       {QStringLiteral("msg_id"), msgId},
                                       {QStringLiteral("max_side"), maxSide}});
    if (store_->files.view.msgId != msgId || store_->files.view.chatId != chatId) {
        qCDebug(lcMessenger) << "viewer of" << msgId << "in chat" << chatId << "refused; not opened";
        return;
    }
    viewer_ = new ImageViewer({.chatId = chatId, .msgId = msgId}, *theme_, this);
    connect(viewer_, &InWindowPopup::Closed, this, [this] {
        if (viewer_ == nullptr) {
            return;
        }
        viewer_ = nullptr;
        qCDebug(lcMessenger) << "viewer closed";
        send_(person_actions::kCloseImage, {});
    });
    qCDebug(lcMessenger) << "viewer opens for" << msgId << "in chat" << chatId;
    OpenPopup(viewer_);
    FollowViewer();
}

void MessengerPage::FollowViewer() {
    if (viewer_ == nullptr) {
        return;
    }
    const ImageView& view = store_->files.view;
    if (view.msgId != viewer_->Row().msgId || view.chatId != viewer_->Row().chatId) {
        qCDebug(lcMessenger) << "viewer of" << viewer_->Row().msgId << ": its picture dropped; closes";
        viewer_->Close();
        return;
    }
    if (!view.image.isNull()) {
        viewer_->ShowImage(view.image);
    } else if (view.failed) {
        viewer_->ShowFailed();
    }
}

void MessengerPage::AskOpen(const OpenReady& ready) {
    const QUrl url = QUrl::fromLocalFile(ready.path);
    if (ready.mimeMatches && !kConfirmOpen) {
        qCDebug(lcMessenger) << "open copy of" << ready.msgId << "in chat" << ready.chatId << "opens";
        OpenCopy(url);
        return;
    }
    auto* question = new OpenQuestion({.chatId = ready.chatId,
                                       .msgId = ready.msgId,
                                       .declaredMime = ready.declaredMime,
                                       .sniffedMime = ready.sniffedMime,
                                       .mismatch = !ready.mimeMatches},
                                      this);
    if (openQuestion_ != nullptr) {
        openQuestion_->reject();
    }
    openQuestion_ = question;
    openVisit_ = store_->files.visit;
    connect(question, &OpenQuestion::OpenConfirmed, this,
            [this, url, at = OpenAt{.chatId = ready.chatId, .msgId = ready.msgId, .visit = openVisit_}] {
                if (!OpenHeld(*store_, at)) {
                    qCDebug(lcMessenger) << "open copy of" << at.msgId << "in chat" << at.chatId
                                         << ": no longer held; opens nothing";
                    return;
                }
                qCDebug(lcMessenger) << "open copy of" << at.msgId << "in chat" << at.chatId << "opens";
                OpenCopy(url);
            });
    connect(question, &OpenQuestion::OpenCancelled, this, [this, chatId = ready.chatId, msgId = ready.msgId] {
        qCDebug(lcMessenger) << "open of" << msgId << "in chat" << chatId << "cancelled";
        send_(person_actions::kCancelOpen, {{QStringLiteral("msg_id"), msgId}});
    });
    qCDebug(lcMessenger) << "open question for" << ready.msgId << "in chat" << ready.chatId
                         << (ready.mimeMatches ? "" : "(type mismatch)");
    question->open();
}

void MessengerPage::OpenCopy(const QUrl& url) {
    bool opened = false;
    {
        const log::WithheldText withheld;
        opened = QDesktopServices::openUrl(url);
    }
    if (!opened) {
        qCDebug(lcMessenger) << "open copy: no app could open it";
        statusWords_->setText(QStringLiteral("No app could open the file."));
        statusClear_->start();
    }
}

void MessengerPage::AskSaveAs(const QString& chatId, const QString& msgId) {
    std::optional<QString> name;
    if (const auto chat = store_->timeline.chats.constFind(chatId); chat != store_->timeline.chats.cend()) {
        const auto row = std::ranges::find(chat->rows, msgId, &TimelineRow::msgId);
        if (row != chat->rows.cend()) {
            name = row->body.value(QLatin1StringView("name")).toString();
        }
    }
    if (const FileEntry* listed = files::ListedRow(*store_, {.chatId = chatId, .msgId = msgId});
        !name && listed != nullptr) {
        name = listed->originalName;
    }
    if (!name) {
        return;
    }
    ForgetfulFileDialog* dialog = NewSaveDialog({.folder = SaveFolder(), .name = files::SafeName(*name)}, this);
    connect(dialog, &QFileDialog::fileSelected, this, [this, chatId, msgId](const QString& path) {
        const QFileInfo picked(path);
        qCDebug(lcMessenger) << "save as picked for" << msgId << "in chat" << chatId;
        AskReplace(picked.absoluteFilePath(), [this, chatId, msgId, picked] {
            send_(person_actions::kSaveFile, {{QStringLiteral("chat_id"), chatId},
                                              {QStringLiteral("msg_id"), msgId},
                                              {QStringLiteral("dest_dir"), picked.absolutePath()},
                                              {QStringLiteral("name"), picked.fileName()}});
        });
    });
    qCDebug(lcMessenger) << "save as dialog opens for" << msgId << "in chat" << chatId;
    dialog->open();
}

QString MessengerPage::SaveFolder() const {
    QString folder;
    if (const settings_draft::Field* field = settings_draft::FindField(QStringLiteral("default_save_dir"))) {
        folder = settings_draft::Saved(*store_, *field).toString();
    }
    if (folder.isEmpty() || !QDir(folder).exists()) {
        folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    }
    if (folder.isEmpty() || !QDir(folder).exists()) {
        folder = QDir::homePath();
    }
    return folder;
}

void MessengerPage::AskExportLogs() {
    const QString name =
        QStringLiteral("haoma-logs-%1.zip").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    ForgetfulFileDialog* dialog = NewSaveDialog({.folder = SaveFolder(), .name = name}, this);
    dialog->setWindowTitle(QStringLiteral("Export logs"));
    connect(dialog, &QFileDialog::fileSelected, this, [this](const QString& path) {
        qCDebug(lcMessenger) << "export logs: a path picked";
        const QString absolute = QFileInfo(path).absoluteFilePath();
        AskReplace(absolute,
                   [this, absolute] { send_(person_actions::kExportLogs, {{QStringLiteral("path"), absolute}}); });
    });
    qCDebug(lcMessenger) << "export logs dialog opens";
    dialog->open();
}

void MessengerPage::AskAttach(const QString& chatId) {
    if (chatId.isEmpty()) {
        return;
    }
    QString folder;
    if (const settings_draft::Field* field = settings_draft::FindField(QStringLiteral("default_attach_start_dir"))) {
        folder = settings_draft::Saved(*store_, *field).toString();
    }
    if (folder.isEmpty() || !QDir(folder).exists()) {
        folder = QDir::homePath();
    }
    auto* dialog = new ForgetfulFileDialog(this, QStringLiteral("Attach file"), folder);
    dialog->setObjectName(QStringLiteral("fileAttachDialog"));
    dialog->setAcceptMode(QFileDialog::AcceptOpen);
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setOptions(QFileDialog::DontUseNativeDialog);
    dialog->setWindowModality(Qt::WindowModal);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QFileDialog::fileSelected, this,
            [this, chatId](const QString& path) { ShowAttach(chatId, path); });
    qCDebug(lcMessenger) << "attach dialog opens for chat" << chatId;
    dialog->open();
}

void MessengerPage::ShowAttach(const QString& chatId, const QString& path) {
    const auto sendFile = [this](const files::SendAt& at) {
        send_(person_actions::kSendFile, {{QStringLiteral("chat_id"), at.chatId},
                                          {QStringLiteral("path"), at.path},
                                          {QStringLiteral("compressed"), at.compressed},
                                          {QStringLiteral("caption"), at.caption}});
    };
    const QFileInfo info(path);
    if (!info.isFile() || info.size() > files::kMaxSendBytes) {
        sendFile({.chatId = chatId, .path = path, .caption = {}, .compressed = true});
        return;
    }
    const auto chat = std::ranges::find(store_->chats.rows, chatId, &ChatEntry::chatId);
    const QString label = chat == store_->chats.rows.cend() ? QString() : chat->label;
    auto* dialog = new AttachDialog({.chatId = chatId, .label = label, .path = path}, *theme_, this);
    connect(dialog, &AttachDialog::SendWanted, this, sendFile);
    connect(dialog, &InWindowPopup::Closed, this, [this] {
        EmptyPastes();
        if (chatView_->isVisible()) {
            chatView_->FocusMessageBox();
        }
    });
    qCDebug(lcMessenger) << "attach preview opens for chat" << chatId;
    OpenPopup(dialog, dialog->Caption());
}

}  
