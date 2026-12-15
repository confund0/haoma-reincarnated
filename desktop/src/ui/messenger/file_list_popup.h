
#pragma once

#include <QString>

#include <optional>

#include "src/core/store_files.h"
#include "src/ui/messenger/in_window_popup.h"

class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;

namespace haoma::desktop {

class FileListPopup final : public InWindowPopup {
    Q_OBJECT

   public:
    FileListPopup(const QString& chatId, const theme::Theme& theme, QWidget* parent);

    [[nodiscard]] const QString& ChatId() const { return chatId_; }
    [[nodiscard]] QWidget* Rows() const;
    void Show(const FilesList& list);

   signals:
    void ViewWanted(const QString& chatId, const QString& msgId);
    void OpenWanted(const QString& chatId, const QString& msgId);
    void SaveAsWanted(const QString& chatId, const QString& msgId);
    void DeleteWanted(const QString& chatId, const QString& msgId);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    [[nodiscard]] const FileEntry* Selected() const;
    void Activate();
    void FollowSelection();
    void AskDelete();

    QString chatId_;
    std::optional<FilesList> shown_;
    QList<FileEntry> rows_;
    QStackedWidget* pages_;
    QLabel* words_;
    QListWidget* list_;
    QPushButton* view_;
    QPushButton* saveAs_;
    QPushButton* open_;
    QPushButton* delete_;
    QLabel* confirm_;
    QPushButton* confirmDelete_;
    QPushButton* confirmCancel_ = nullptr;
    QString deleteAsked_;
};

}  
