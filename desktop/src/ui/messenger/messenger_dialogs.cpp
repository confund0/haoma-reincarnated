
#include "src/ui/messenger/messenger_page.h"

#include <QAbstractButton>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QLatin1StringView>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QPushButton>

#include <utility>

#include "src/core/events_map.h"
#include "src/ui/messenger/add_contact_page.h"
#include "src/ui/messenger/chat_details.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/file_dialogs.h"
#include "src/ui/messenger/in_window_popup.h"
#include "src/ui/messenger/link_dialog.h"
#include "src/ui/messenger/linked_device_part.h"
#include "src/ui/messenger/paste_dir.h"
#include "src/ui/messenger/reset_tor_dialog.h"
#include "src/ui/messenger/section_tabs.h"
#include "src/ui/messenger/settings_page.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcMessenger, "haoma.messenger")

}  

void MessengerPage::CloseLinkedQuestions() {
    const QList<QMessageBox*> boxes =
        findChildren<QMessageBox*>(QString::fromUtf8(LinkedDevicePart::kQuestionName));
    for (QMessageBox* box : boxes) {
        box->close();
    }
    qCDebug(lcMessenger) << "linked-device questions closed:" << boxes.size();
}

void MessengerPage::CloseLinkDialog() {
    if (linkDialog_ == nullptr) {
        return;
    }
    linkDialog_->hide();
    linkDialog_->deleteLater();
    linkDialog_ = nullptr;
    qCDebug(lcMessenger) << "the link dialog closes";
}

void MessengerPage::CloseSecurityDialog() {
    if (SettingsPage* settings = Settings()) {
        settings->CloseSecurityDialog();
    }
    if (AddContactPage* addContact = AddContact()) {
        addContact->CloseForLock();
    }
}

void MessengerPage::CloseDialogs() {
    if (chatView_ != nullptr) {
        chatView_->CloseDialogs();
    }
    for (QDialog* dialog : findChildren<QDialog*>()) {
        if (qobject_cast<OpenQuestion*>(dialog) != nullptr ||
            dialog->objectName() == QLatin1StringView("fileSaveAsDialog") ||
            dialog->objectName() == QLatin1StringView("fileAttachDialog")) {
            for (QDialog* child : dialog->findChildren<QDialog*>()) {
                child->reject();
            }
            dialog->reject();
        }
    }
    for (InWindowPopup* popup : findChildren<InWindowPopup*>()) {
        popup->Close();
    }
    paste_dir::Empty();
    if (resetTor_ != nullptr) {
        disconnect(resetTor_, nullptr, this, nullptr);
        resetTor_->close();
        qCDebug(lcMessenger) << "reset tor dialog closed for a lock; nothing sent";
    }
    if (replace_ != nullptr) {
        disconnect(replace_, nullptr, this, nullptr);
        replace_->close();
        qCDebug(lcMessenger) << "replace question closed for a lock; nothing sent";
    }
}

void MessengerPage::AskResetTor() {
    if (resetTor_ != nullptr) {
        resetTor_->raise();
        resetTor_->activateWindow();
        return;
    }
    resetTor_ = new ResetTorDialog(this);
    connect(resetTor_, &ResetTorDialog::Confirmed, this, [this] {
        qCDebug(lcMessenger) << "reset tor confirmed";
        send_(person_actions::kResetTor, {});
    });
    qCDebug(lcMessenger) << "reset tor asks";
    resetTor_->open();
}

void MessengerPage::AskReplace(const QString& path, std::function<void()> send) {
    if (!QFileInfo::exists(path)) {
        send();
        return;
    }
    auto* box = new QMessageBox(this);
    box->setObjectName(QStringLiteral("replaceQuestion"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->setWindowTitle(QStringLiteral("Replace the file?"));
    box->setText(QStringLiteral("A file with this name already exists. Replace it?"));
    QPushButton* cancel = box->addButton(QMessageBox::Cancel);
    cancel->setObjectName(QStringLiteral("replaceCancel"));
    QPushButton* replace = box->addButton(QStringLiteral("Replace"), QMessageBox::DestructiveRole);
    replace->setObjectName(QStringLiteral("replaceReplace"));
    box->setDefaultButton(cancel);
    box->setEscapeButton(cancel);
    connect(box, &QMessageBox::buttonClicked, this, [replace, send = std::move(send)](QAbstractButton* clicked) {
        qCDebug(lcMessenger) << "replace question answer: replace" << (clicked == replace);
        if (clicked == replace) {
            send();
        }
    });
    replace_ = box;
    qCDebug(lcMessenger) << "replace question asks";
    box->open();
}

void MessengerPage::AskBeforeLeaving(const std::function<void()>& next) {
    ChatDetails* details = Details();
    if (details == nullptr || !details->Unsent()) {
        next();
        return;
    }
    tabs_->setCurrentWidget(details);
    auto* box = new QMessageBox(details);
    box->setObjectName(QStringLiteral("detailsLeave"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->setWindowTitle(QStringLiteral("Details"));
    box->setText(QStringLiteral("Save the changes?"));
    box->setInformativeText(details->ChangedFields().join(QLatin1Char('\n')));
    box->setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box->setDefaultButton(QMessageBox::Save);
    qCDebug(lcMessenger) << "details of chat" << details->ChatId() << "asks before leaving";
    connect(box, &QMessageBox::finished, this, [box, details, next] {
        const QMessageBox::StandardButton answer = box->standardButton(box->clickedButton());
        qCDebug(lcMessenger) << "details of chat" << details->ChatId() << "answer" << answer;
        if (answer == QMessageBox::Save) {
            details->Save();
        }
        if (answer == QMessageBox::Save || answer == QMessageBox::Discard) {
            next();
        }
    });
    box->open();
}

void MessengerPage::AskBeforeClosingSettings() {
    SettingsPage* settings = Settings();
    if (settings != nullptr && settings->Saving()) {
        settings->CloseAfterSave();
        return;
    }
    if (settings == nullptr || !settings->Changed()) {
        Drop(Section::Settings);
        return;
    }
    tabs_->setCurrentWidget(settings);
    auto* box = new QMessageBox(settings);
    box->setObjectName(QStringLiteral("settingsLeave"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->setWindowTitle(QStringLiteral("Settings"));
    box->setText(QStringLiteral("Save the changes?"));
    box->setInformativeText(settings->ChangedFields().join(QLatin1Char('\n')));
    box->setStandardButtons(QMessageBox::SaveAll | QMessageBox::Discard | QMessageBox::Cancel);
    box->setDefaultButton(QMessageBox::SaveAll);
    box->button(QMessageBox::SaveAll)->setEnabled(settings->Saveable());
    qCDebug(lcMessenger) << "settings asks before closing; save all on" << settings->Saveable();
    connect(box, &QMessageBox::finished, this, [this, box, settings] {
        const QMessageBox::StandardButton answer = box->standardButton(box->clickedButton());
        qCDebug(lcMessenger) << "settings close answer" << answer;
        if (answer == QMessageBox::SaveAll) {
            settings->SaveAll();
        } else if (answer == QMessageBox::Discard) {
            send_(person_actions::kCloseSettingsTab, {});
            Drop(Section::Settings);
        }
    });
    box->open();
}

}  
