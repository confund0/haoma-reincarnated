
#pragma once

#include <QJsonObject>
#include <QString>
#include <QWidget>

#include <functional>
#include <string_view>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;

namespace haoma::desktop {

struct PeerEntry;
struct Store;

class ContactPage final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;

    ContactPage(const Store* store, Send send, QWidget* parent = nullptr);

    void Show(const QString& peerId);
    [[nodiscard]] const QString& PeerId() const { return peerId_; }
    void Follow();

    [[nodiscard]] bool AliasChanged() const;

   signals:
    void BackWanted();

   private:
    [[nodiscard]] const PeerEntry* Held() const;
    void Draw();
    void SaveAlias();

    const Store* store_;
    Send send_;
    QString peerId_;
    QString savedAlias_;
    QString draftAlias_;

    QToolButton* back_;
    QLabel* title_;
    QLabel* warning_;
    QWidget* nickSection_;
    QLabel* nick_;
    QLabel* aliasHint_;
    QLineEdit* alias_;
    QPushButton* saveAlias_;
    QPushButton* resetAlias_;
    QLabel* aliasReason_;
    QLabel* peerIdText_;
    QPushButton* copyPeerId_;
    QLabel* fingerprint_;
    QPushButton* copyFingerprint_;
    QCheckBox* verified_;
    QLabel* verifiedReason_;
    QCheckBox* risks_;
    QPushButton* unpair_;
    QPushButton* delete_;
};

}  
