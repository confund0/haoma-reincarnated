
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <optional>

#include "src/core/chat_details.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace haoma::desktop {

struct ChatEntry;
struct ChatsPart;
struct SettingsPart;

class ChatDetails final : public QWidget {
    Q_OBJECT

   public:
    ChatDetails(const ChatsPart* chats, const SettingsPart* settings, QWidget* parent = nullptr);

    void Show(const QString& chatId);
    [[nodiscard]] const QString& ChatId() const { return chatId_; }
    void Follow();

    [[nodiscard]] bool Changed() const;
    [[nodiscard]] bool Unsent() const;
    [[nodiscard]] QStringList ChangedFields() const;
    [[nodiscard]] const chatdetails::Settings& Draft() const { return draft_; }
    void Save();

   signals:
    void SaveWanted(const QJsonObject& args);
    void ClearWanted(const QString& chatId);
    void DeleteWanted(const QString& chatId);
    void ChangedNow(bool changed);
    void Gone(const QString& chatId);
    void CopyWanted(const QString& text);

   private:
    [[nodiscard]] const ChatEntry* Held() const;
    void Draw();
    void FollowChanged();
    void Confirm(bool clear);

    const ChatsPart* chats_;
    const SettingsPart* settings_;
    QString chatId_;
    chatdetails::Settings saved_;
    chatdetails::Settings draft_;
    std::optional<chatdetails::Settings> sent_;
    bool changed_ = false;

    QLabel* title_;
    QLineEdit* nick_;
    QComboBox* retention_;
    QCheckBox* receipts_;
    QCheckBox* mute_;
    QPushButton* save_;
    QPushButton* reset_;
    QCheckBox* risks_;
    QPushButton* clear_;
    QPushButton* delete_;
};

}  
