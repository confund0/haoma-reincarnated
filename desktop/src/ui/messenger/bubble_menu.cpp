
#include "src/ui/messenger/bubble_menu.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include "src/core/clipboard.h"

namespace haoma::desktop {

BubbleMenu::BubbleMenu(const Target& target, const Copied& copied, QWidget* parent)
    : QMenu(parent), copied_(copied), canCopy_(target.canCopy) {
    setObjectName(QStringLiteral("messengerBubbleMenu"));
    setAttribute(Qt::WA_DeleteOnClose);
    QAction* react = addAction(QStringLiteral("React"), this, [this, chatId = target.chatId, msgId = target.msgId] {
        emit ReactWanted(chatId, msgId);
    });
    react->setObjectName(QStringLiteral("messengerReactAction"));
    react->setEnabled(target.canReact);
    const auto addDelete = [this, &target] {
        QAction* remove = addAction(QStringLiteral("Delete"), this,
                                    [this, chatId = target.chatId, msgId = target.msgId] {
                                        emit DeleteWanted(chatId, msgId);
                                    });
        remove->setObjectName(QStringLiteral("messengerDeleteAction"));
        remove->setEnabled(target.canDelete);
    };
    if (target.file) {
        AddFileItems(target);
        addDelete();
        return;
    }
    QAction* reply = addAction(QStringLiteral("Reply"), this, [this, chatId = target.chatId, msgId = target.msgId] {
        emit ReplyWanted(chatId, msgId);
    });
    reply->setObjectName(QStringLiteral("messengerReplyAction"));
    reply->setEnabled(target.canReply);
    QAction* edit = addAction(QStringLiteral("Edit"), this, [this, chatId = target.chatId, msgId = target.msgId] {
        emit EditWanted(chatId, msgId);
    });
    edit->setObjectName(QStringLiteral("messengerEditAction"));
    edit->setEnabled(target.canEdit);
    addDelete();
    addSeparator();
    AddCopy(QStringLiteral("Copy"), copy_text::Form::Markers);
    AddCopy(QStringLiteral("Copy as text"), copy_text::Form::Plain);
    AddCopy(QStringLiteral("Copy as HTML"), copy_text::Form::Html);
}

void BubbleMenu::AddFileItems(const Target& target) {
    if (target.canRetry) {
        QAction* retry = addAction(QStringLiteral("Retry download"), this,
                                   [this, chatId = target.chatId, msgId = target.msgId] {
                                       emit RetryWanted(chatId, msgId);
                                   });
        retry->setObjectName(QStringLiteral("messengerRetryAction"));
    }
    QAction* open = addAction(QStringLiteral("Open"), this, [this, chatId = target.chatId, msgId = target.msgId] {
        emit OpenWanted(chatId, msgId);
    });
    open->setObjectName(QStringLiteral("messengerOpenAction"));
    open->setEnabled(target.canOpen);
    QAction* save = addAction(QStringLiteral("Save as..."), this, [this, chatId = target.chatId, msgId = target.msgId] {
        emit SaveAsWanted(chatId, msgId);
    });
    save->setObjectName(QStringLiteral("messengerSaveAsAction"));
    save->setEnabled(target.canSaveAs);
    if (target.image) {
        QAction* copy = addAction(QStringLiteral("Copy image"), this,
                                  [this, chatId = target.chatId, msgId = target.msgId] {
                                      emit CopyImageWanted(chatId, msgId);
                                  });
        copy->setObjectName(QStringLiteral("messengerCopyImageAction"));
        copy->setEnabled(target.canCopyImage);
    }
}

void BubbleMenu::AddCopy(const QString& label, copy_text::Form form) {
    QAction* copy = addAction(label, this, [this, form] {
        const clipboard::Copy made = copied_.part ? copy_text::OfPart(copied_.text, copied_.range, form)
                                                  : copy_text::Whole(copied_.text, form);
        emit CopyWanted(made.text, made.html);
    });
    copy->setEnabled(canCopy_);
}

OriginalMessage::OriginalMessage(const Quote& quote, QWidget* parent)
    : QDialog(parent), chatId_(quote.chatId), replyMsgId_(quote.replyMsgId) {
    setObjectName(QStringLiteral("originalMessage"));
    setWindowTitle(QStringLiteral("Original message"));
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_DeleteOnClose);
    auto* layout = new QVBoxLayout(this);
    auto* text = new QLabel(this);
    text->setTextFormat(Qt::PlainText);
    text->setText(quote.text.isEmpty() ? QStringLiteral("(empty)") : quote.text);
    text->setWordWrap(true);
    text->setObjectName(QStringLiteral("originalMessageText"));
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(text);
    layout->addWidget(scroll);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* close = buttons->button(QDialogButtonBox::Close);
    close->setObjectName(QStringLiteral("originalMessageClose"));
    close->setDefault(true);
    close->setFocus();
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

namespace {

constexpr qsizetype kDeleteQuoteChars = 80;

}  

QString DeleteMessage::Words(const QString& text) {
    const QString warning = QStringLiteral("This removes the message for both ends. This can't be undone.");
    if (text.isEmpty()) {
        return warning;
    }
    qsizetype cut = kDeleteQuoteChars;
    if (text.size() > cut && text.at(cut - 1).isHighSurrogate()) {
        --cut;
    }
    const QString quote = text.left(cut) + (text.size() > cut ? QStringLiteral("…") : QString());
    return QStringLiteral("“%1”\n\n%2").arg(quote, warning);
}

QString DeleteMessage::FileWords(const QString& name) {
    const QString warning = QStringLiteral("This removes the file for both ends. This can't be undone.");
    return name.isEmpty() ? warning : QStringLiteral("“%1”\n\n%2").arg(name, warning);
}

DeleteMessage::DeleteMessage(const Ask& ask, QWidget* parent) : QMessageBox(parent), chatId_(ask.chatId), msgId_(ask.msgId) {
    const QString title = ask.fileName ? QStringLiteral("Delete attachment?") : QStringLiteral("Delete message?");
    setObjectName(QStringLiteral("deleteMessage"));
    setWindowTitle(title);
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_DeleteOnClose);
    setIcon(QMessageBox::NoIcon);
    setInformativeText(ask.fileName ? FileWords(*ask.fileName) : Words(ask.text));
    setTextFormat(Qt::PlainText);
    setText(title);
    QPushButton* cancel = addButton(QMessageBox::Cancel);
    cancel->setObjectName(QStringLiteral("deleteMessageCancel"));
    QPushButton* remove = addButton(QStringLiteral("Delete"), QMessageBox::DestructiveRole);
    remove->setObjectName(QStringLiteral("deleteMessageDelete"));
    setDefaultButton(cancel);
    setEscapeButton(cancel);
    connect(remove, &QPushButton::clicked, this,
            [this, chatId = ask.chatId, msgId = ask.msgId] { emit Confirmed(chatId, msgId); });
}

}  
