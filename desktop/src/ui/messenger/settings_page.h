
#pragma once

#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <string_view>

#include "src/ui/messenger/panic_consent_dialog.h"
#include "src/ui/messenger/security_dialogs.h"

class QAbstractButton;
class QCheckBox;
class QComboBox;
class QFileDialog;
class QFrame;
class QJsonValue;
class QLabel;
class QLayout;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QToolButton;

namespace haoma::desktop {

struct Store;
class LinkedDevicesPage;
class WipeBlock;

namespace theme {
struct Theme;
}

namespace settings_draft {
struct Field;
enum class ActionKind : std::uint8_t;
}

class SettingsPage final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;

    SettingsPage(const Store* store, Send send, SecuritySends security, QWidget* parent = nullptr);

    void CloseSecurityDialog();
    [[nodiscard]] SecurityDialog* OpenSecurityDialog() const { return dialog_; }

    void Follow();
    void FollowLinked();
    void SetTheme(const theme::Theme& theme);
    [[nodiscard]] LinkedDevicesPage* Linked() const { return linked_; }
    void FollowErase();
    [[nodiscard]] WipeBlock* Wipe() const { return wipe_; }
    [[nodiscard]] PanicConsentDialog* Consent() const { return consent_; }

    [[nodiscard]] bool Changed() const;
    [[nodiscard]] QStringList ChangedFields() const;
    void SaveAll();
    [[nodiscard]] bool Saving() const;
    [[nodiscard]] bool Saveable() const;
    void CloseAfterSave();

   signals:
    void ChangedNow(bool changed);
    void CloseWanted();
    void CopyWanted(const QString& text);

   private:
    struct Row {
        const settings_draft::Field* field = nullptr;
        QFrame* mark = nullptr;
        QCheckBox* box = nullptr;
        QLineEdit* line = nullptr;
        QComboBox* levels = nullptr;
        QComboBox* choices = nullptr;
        QLabel* status = nullptr;
        QLabel* choiceHint = nullptr;
        QSpinBox* seconds = nullptr;
        QLabel* folder = nullptr;
        QPushButton* choose = nullptr;
        QPushButton* clear = nullptr;
        QToolButton* reset = nullptr;
        QLabel* reason = nullptr;
    };

    [[nodiscard]] QWidget* BuildSection(int section);
    [[nodiscard]] QWidget* BuildRow(const settings_draft::Field& field);
    [[nodiscard]] QLayout* BuildLevels(Row& row, const QString& key);
    [[nodiscard]] QLayout* BuildChoices(Row& row, const QString& key);
    [[nodiscard]] QLayout* BuildSeconds(Row& row, const QString& key);
    [[nodiscard]] QLayout* BuildFolder(Row& row, const QString& key);
    [[nodiscard]] QLayout* BuildTorStatus();
    [[nodiscard]] QWidget* BuildBar();
    void FollowRow(const Row& row, bool waiting);
    static void FollowLevels(const Row& row, const QJsonValue& value, const QJsonValue& saved, bool editable);
    static void FollowChoices(const Row& row, const QJsonValue& value, const QJsonValue& saved, bool editable);
    static void FollowSeconds(const Row& row, const QJsonValue& value, bool editable);
    static void FollowFolder(const Row& row, const QJsonValue& value, bool editable);
    void FollowTorStatus();
    void Edit(const QString& key, const QJsonValue& value);
    void PickChoice(const QString& key, const QString& value);
    void FollowConsent();
    void ChooseFolder(const QString& key);
    void Show(int section);
    void OpenAction(settings_draft::ActionKind kind);

    const Store* store_;
    Send send_;
    SecuritySends security_;
    QPointer<SecurityDialog> dialog_;
    QPointer<QFileDialog> folderDialog_;
    QPointer<PanicConsentDialog> consent_;
    QLabel* torHead_ = nullptr;
    QLabel* torLine_ = nullptr;
    LinkedDevicesPage* linked_ = nullptr;
    WipeBlock* wipe_ = nullptr;
    QList<Row> rows_;
    QList<QPushButton*> sectionItems_;
    QStackedWidget* sections_ = nullptr;
    QLabel* count_ = nullptr;
    QLabel* barReasons_ = nullptr;
    QPushButton* revert_ = nullptr;
    QPushButton* save_ = nullptr;
    bool changed_ = false;
    bool closeAfterSave_ = false;
};

}  
