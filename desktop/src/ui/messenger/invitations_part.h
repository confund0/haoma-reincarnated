
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>
#include <string_view>

#include "src/core/store.h"

class QFrame;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace haoma::desktop {

class InvitationsPart final : public QWidget {
    Q_OBJECT

   public:
    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;

    InvitationsPart(const Store* store, Send send, QWidget* parent = nullptr);

    void Follow();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    struct Shown {
        QString msgId;
        QString name;
        QString line;

        bool operator==(const Shown&) const = default;
    };
    void MakeRows(const QList<Shown>& shown);
    void ShowOutcome();

    const Store* store_;
    Send send_;
    QLabel* failure_;
    QLabel* failureHint_;
    QPushButton* readAgain_;
    QLabel* note_;
    QLabel* accepting_;
    QFrame* outcome_;
    QVBoxLayout* outcomeLines_;
    QWidget* rows_;
    QVBoxLayout* rowsLayout_;
    QList<Shown> shown_;
    QList<QPushButton*> accepts_;
    std::optional<AcceptOutcome> outcomeShown_;
};

}  
