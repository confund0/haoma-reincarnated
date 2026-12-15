
#pragma once

#include <QDialog>
#include <QMenu>
#include <QMessageBox>
#include <QString>

#include <optional>

#include "src/core/copy_text.h"

namespace haoma::desktop {

class BubbleMenu final : public QMenu {
    Q_OBJECT

   public:
    struct Target {
        QString chatId;
        QString msgId;
        bool canReact = false;
        bool canReply = false;
        bool canEdit = false;
        bool canDelete = false;
        bool canCopy = false;
        bool file = false;
        bool canRetry = false;
        bool canOpen = false;
        bool canSaveAs = false;
        bool image = false;
        bool canCopyImage = false;
    };
    struct Copied {
        QString text;
        bool part = false;
        copy_text::Part range;
    };

    BubbleMenu(const Target& target, const Copied& copied, QWidget* parent);

   signals:
    void ReactWanted(const QString& chatId, const QString& msgId);
    void ReplyWanted(const QString& chatId, const QString& msgId);
    void EditWanted(const QString& chatId, const QString& msgId);
    void DeleteWanted(const QString& chatId, const QString& msgId);
    void CopyWanted(const QString& text, const QString& html);
    void RetryWanted(const QString& chatId, const QString& msgId);
    void OpenWanted(const QString& chatId, const QString& msgId);
    void SaveAsWanted(const QString& chatId, const QString& msgId);
    void CopyImageWanted(const QString& chatId, const QString& msgId);

   private:
    void AddFileItems(const Target& target);
    void AddCopy(const QString& label, copy_text::Form form);

    Copied copied_;
    bool canCopy_ = false;
};

class OriginalMessage final : public QDialog {
    Q_OBJECT

   public:
    struct Quote {
        QString chatId;
        QString replyMsgId;
        QString text;
    };
    OriginalMessage(const Quote& quote, QWidget* parent);
    [[nodiscard]] const QString& ChatId() const { return chatId_; }
    [[nodiscard]] const QString& ReplyMsgId() const { return replyMsgId_; }

   private:
    QString chatId_;
    QString replyMsgId_;
};

class DeleteMessage final : public QMessageBox {
    Q_OBJECT

   public:
    struct Ask {
        QString chatId;
        QString msgId;
        QString text;
        std::optional<QString> fileName;
    };
    DeleteMessage(const Ask& ask, QWidget* parent);
    [[nodiscard]] const QString& ChatId() const { return chatId_; }
    [[nodiscard]] const QString& MsgId() const { return msgId_; }
    [[nodiscard]] static QString Words(const QString& text);
    [[nodiscard]] static QString FileWords(const QString& name);

   signals:
    void Confirmed(const QString& chatId, const QString& msgId);

   private:
    QString chatId_;
    QString msgId_;
};

}  
