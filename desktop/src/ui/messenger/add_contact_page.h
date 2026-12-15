
#pragma once

#include <QFrame>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <string_view>

#include "src/core/store.h"

class QIcon;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

namespace haoma::desktop {

class QrOverlay;
class QrWordsField;

namespace theme {
struct Theme;
}

class InviteCard final : public QFrame {
    Q_OBJECT

   public:
    explicit InviteCard(const QString& handleId, QWidget* parent = nullptr);

    void Drop();

    void Show(const LiveInvite& invite, qint64 now);
    void SetIcons(const QIcon& close, const QIcon& copy);
    [[nodiscard]] const QString& HandleId() const { return handleId_; }

   signals:
    void RenameWanted(const QString& handleId, const QString& alias);
    void CancelWanted(const QString& handleId);
    void CopyWanted(const QString& text);
    void QrWanted(const QString& handleId);

   private:
    void EndEdit();
    void SendRename();

    QString handleId_;
    QString alias_;
    QString renamed_;
    QString words_;
    QLineEdit* name_;
    QLabel* pill_;
    QToolButton* cancel_;
    QLabel* publishing_;
    QWidget* wordsRow_;
    QLabel* wordsLabel_;
    QToolButton* copy_;
    QPushButton* qr_;
    QLabel* note_;
    QLabel* handle_;
};

class EndedRow final : public QWidget {
    Q_OBJECT

   public:
    explicit EndedRow(const QString& handleId, QWidget* parent = nullptr);

    void Show(const EndedInvite& ended, qint64 now);
    void SetIcon(const QIcon& close);
    [[nodiscard]] const QString& HandleId() const { return handleId_; }

   signals:
    void DismissWanted(const QString& handleId);

   private:
    QString handleId_;
    QLabel* glyph_;
    QLabel* name_;
    QLabel* detail_;
    QLabel* ago_;
    QToolButton* remove_;
};

class AddContactPage final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;
    enum class Form : std::uint8_t {
        Invite,
        Accept,
    };

    AddContactPage(const Store* store, Send send, QWidget* parent = nullptr);

    void Follow();
    void SetTheme(const theme::Theme& theme);
    [[nodiscard]] Form Shown() const;
    void Show(Form form);
    void CloseForLock();

   private:
    QWidget* BuildInvite();
    QWidget* BuildAccept();
    void FollowCards(qint64 now);
    void FollowEnded(qint64 now);
    void FollowJoin(qint64 nowMs);
    void SendWords(const QString& text);
    void ShowQr(const QString& handleId);
    [[nodiscard]] QIcon CloseIcon() const;
    [[nodiscard]] QIcon CopyIcon() const;

    const Store* store_;
    Send send_;
    const theme::Theme* theme_;
    QTimer clock_;
    QLabel* banner_;
    QList<QPushButton*> forms_;
    QStackedWidget* stack_;
    QLabel* activeTitle_;
    QVBoxLayout* cards_;
    QHash<QString, QPointer<InviteCard>> cardsByHandle_;
    QLabel* recentTitle_;
    QVBoxLayout* ended_;
    QHash<QString, QPointer<EndedRow>> endedByHandle_;
    QrWordsField* words_;
    QPushButton* accept_;
    QLabel* wait_;
    QLabel* error_;
    QrOverlay* qrOverlay_;
};

}  
