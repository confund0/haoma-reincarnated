
#pragma once

#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <string_view>

#include "src/core/store.h"

class QCheckBox;
class QDialog;
class QHBoxLayout;
class QHideEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTabBar;
class QVBoxLayout;

namespace haoma::desktop {

class QrOverlay;
class QrWordsField;

namespace theme {
struct Theme;
}

struct PinPair {
    QLineEdit* mine = nullptr;
    QLineEdit* other = nullptr;
};

class LinkedDevicesPage final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;

    LinkedDevicesPage(const Store* store, Send send, QWidget* parent = nullptr);

    void Follow();
    void SetTheme(const theme::Theme& theme);
    void CloseForLock();

   protected:
    void hideEvent(QHideEvent* event) override;

   private:
    QWidget* BuildForm();
    QWidget* BuildRun();
    QWidget* BuildLinked();
    void BuildLinkedActions(QVBoxLayout* layout);
    QWidget* BuildWaiting();
    PinPair BuildPins(QVBoxLayout* layout, const char* name);
    void SendPins(const PinPair& pins);
    void FollowForm();
    void FollowRun(qint64 nowMs);
    void FollowLog(const LinkRun& run);
    void FollowLinked(qint64 now);
    void FollowWaiting(qint64 now);
    void FollowBusy();
    void FollowVerify();
    [[nodiscard]] bool VerifyOut() const;
    void ForgetVerify();
    void FollowClocks(bool waiting);
    void ShowQr();
    void AskPin(LinkedActionKind kind);
    void AskUnlink();
    void CloseDialog();
    [[nodiscard]] QString CardPeer() const;

    const Store* store_;
    Send send_;
    QTimer clock_;
    QTimer spin_;
    int spinFrame_ = 0;
    QStackedWidget* views_;
    QLabel* formNote_;
    QTabBar* tabs_;
    QLabel* formTitle_;
    QrWordsField* formWords_;
    PinPair formPins_;
    QPushButton* formAction_;
    QWidget* joining_;
    QLabel* runTitle_;
    PinPair runPins_;
    QWidget* readout_;
    QLabel* readoutWords_;
    QPushButton* showQr_;
    QrWordsField* runWords_;
    QVBoxLayout* log_;
    QList<QWidget*> logRows_;
    QLabel* countdown_;
    QLabel* note_;
    QPushButton* runAction_;
    QPushButton* retryPin_;
    QPushButton* close_;
    QPushButton* cancel_;
    QLabel* deviceId_;
    QLabel* linkedAt_;
    QLabel* guard_;
    QLabel* salt_;
    QLabel* busy_;
    QLabel* actionNote_;
    QWidget* setPinGroup_;
    QPushButton* setPin_;
    QPushButton* verify_;
    QLabel* verifyOutcome_;
    bool verifyShown_ = false;
    QCheckBox* risks_;
    QPushButton* unlink_;
    QPushButton* destroy_;
    QLabel* waitingNote_;
    QLabel* waitingText_;
    QCheckBox* waitingAck_;
    QPushButton* stopWaiting_;
    QLabel* waitingBusy_;
    QPointer<QDialog> dialog_;
    QString cardPeer_;
    QrOverlay* qrOverlay_;
};

}  
