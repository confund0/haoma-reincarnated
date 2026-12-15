
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/screens.h"
#include "src/core/store.h"
#include "src/dev/script.h"
#include "src/dev/script_parse.h"

namespace haoma::desktop::dev {

struct Sent {
    Source source = Source::Haoma;
    QString name;
    QString id;
    screens::Screen screen = screens::Screen::Cover;
    std::optional<bool> softLocked;
    std::optional<bool> reload;
    std::optional<bool> check;
};

struct ModeMove {
    int before = -1;
    int after = -1;
};

struct NextReply {
    QString id;
    QString what;                
    std::optional<bool> match;   
    QString code;                
    int line = 0;                
};

enum class Policy : std::uint8_t { Idle, Panic };

class ScriptOutbox : public Outbox {
   public:
    explicit ScriptOutbox(std::function<void(Sent)> onSent) : onSent_(std::move(onSent)) {}

    void ToHaoma(const QByteArray& frame) override;
    void ToKeeper(const QByteArray& line) override;
    void ToDisk(const QJsonObject& request) override;

   private:
    std::function<void(Sent)> onSent_;
};

class Runner {
   public:
    Runner(Options options, Print print, Store* store, Dispatcher* dispatcher);

    Result Run(const QList<Step>& steps);
    void OnSent(Sent sent);
    void OnText(const QJsonObject& note);

   private:
    void Action(const Step& step);
    void Request(const Step& step);
    void Line(const Step& step);
    void DiskLine(const Step& step);
    void CheckKeeperLine(const QJsonObject& line, const QString& request);
    void CheckModeCause(const QJsonObject& line, ModeMove move, bool afterDaemonDied);
    void CheckReplyForItsMode(const QJsonObject& line, const QString& request);
    void KeepTarget(Policy policy, const QString& mode);
    void ExpectSent(const Step& step);
    void ExpectNothingSent(const Step& step);
    void ExpectStale(const Step& step);
    void ExpectState(const Step& step);

    void Pass(const QString& check);
    void Failed(const QString& check, const QString& seen);
    void NoteScreen();
    [[nodiscard]] QString Actual(const std::pair<QString, QString>& pair) const;
    [[nodiscard]] QString NotesActual(const std::pair<QString, QString>& pair) const;
    [[nodiscard]] QString OldestKeeperId() const;
    [[nodiscard]] QStringList Unchecked() const;
    std::optional<QJsonObject> LoadFixture(const QString& name);

    Options options_;
    Print print_;
    Store* store_;
    Dispatcher* dispatcher_;

    QHash<QString, QString> labels_;  
    QList<Sent> sent_;
    qsizetype checked_ = 0;   
    QStringList keeperIds_;   
    QStringList diskIds_;     
    QHash<QString, QString> diskNames_;  
    screens::Screen screen_ = screens::Screen::Cover;
    int line_ = 0;
    const Step* lastEvent_ = nullptr;
    bool lastEventMoved_ = false;  
    int fileQuitLine_ = 0;         
    QString keeperMode_;           
    int keeperLines_ = 0;
    std::optional<NextReply> nextReply_;
    bool afterPinValidity_ = false;
    bool afterDaemonDied_ = false;   
    bool unlockedOnce_ = false;      
    QString idleTarget_;             
    QString panicTarget_;            
    int softLockMisses_ = 0;         
    qsizetype texts_ = 0;            
    int expectLines_ = 0;
    Result result_;
};

}  
