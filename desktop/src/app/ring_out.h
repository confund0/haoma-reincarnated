
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <memory>

#include "src/core/ring.h"

namespace haoma::desktop {

class RingOut : public QObject {
    Q_OBJECT

   public:
    [[nodiscard]] static std::unique_ptr<RingOut> Make();

    virtual void Show(const ring::Plan& plan) = 0;
    virtual void Stop() = 0;

   signals:
    void AnswerWanted(const QString& callId);
    void DeclineWanted(const QString& callId);
    void SilenceWanted(const QString& callId);
    void WindowWanted(const QByteArray& token);
};

}  
