
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string_view>

#include "src/core/events_map.h"
#include "src/core/secret_text.h"
#include "src/core/store.h"

namespace haoma::desktop {

class Outbox {
   public:
    Outbox() = default;
    Outbox(const Outbox&) = delete;
    Outbox& operator=(const Outbox&) = delete;
    Outbox(Outbox&&) = delete;
    Outbox& operator=(Outbox&&) = delete;
    virtual ~Outbox() = default;

    virtual void ToHaoma(const QByteArray& frame) = 0;
    virtual void ToKeeper(const QByteArray& line) = 0;
    virtual void ToDisk(const QJsonObject& request) = 0;
};

enum class PinCheckFor : std::uint8_t { Screen, Wipe, PanicConsent };

struct Incoming {
    const Row* row = nullptr;
    QJsonObject body;
    QString id;
    QString request;
    QString requestKey;
    bool stale = false;
    bool staleAhead = false;
    PinCheckFor pinFor = PinCheckFor::Screen;
    bool reload = false;
    bool check = false;
};

class Dispatcher {
   public:
    using Listener = std::function<void(PartSet, ViewSet)>;
    using NoteKeyRule = std::function<NoteKey(const QString& folder, const QSet<QString>& ids)>;
    struct NotesSink {
        std::function<void(const QJsonObject&)> opened;
        std::function<void(const QJsonObject&)> saved;
        std::function<void(const QJsonObject&)> refused;
        std::function<void(const QJsonObject&)> reloadRefused;
        std::function<void(const QJsonObject&)> draft;
        std::function<void(const QJsonObject&)> read;
        std::function<void(const QJsonObject&)> restored;
        std::function<void(const QJsonObject&)> search;
        std::function<void(const QJsonObject&)> attached;
        std::function<void(const QJsonObject&)> foundAttachment;
    };

    Dispatcher(Store* store, Outbox* outbox);

    void SetListener(Listener listener);
    void SetNoteKeyRule(NoteKeyRule rule);
    void SetNotesSink(NotesSink sink);

    void OnHaomaFrame(const QByteArray& frame);
    void OnKeeperLine(const QByteArray& line);
    void OnDiskReply(const QJsonObject& reply);
    void OnAction(Source source, std::string_view name, const QJsonObject& args = {});
    QString Request(Source source, std::string_view name, const QJsonObject& args = {});

    QString RequestSecret(std::string_view verb, const SecretText& secret);
    QString RequestSecretChange(std::string_view verb, const SecretText& current, const SecretText& next);
    QString RequestWipePin(const SecretText& pin);
    QString RequestPanicConsentPin(const SecretText& pin);

    [[nodiscard]] qsizetype PendingCount() const { return pending_.size(); }
    [[nodiscard]] bool IsPending(const QString& id) const { return pending_.contains(id); }
    [[nodiscard]] QString PendingName(const QString& id) const { return pending_.value(id).name; }
    [[nodiscard]] bool IsStale(const QString& id) const { return staleAnswers_.contains(id) || IsStaleOpen(id); }
    [[nodiscard]] bool IsForgotten(const QString& id) const { return forgotten_.contains(id); }

   private:
    struct Pending {
        Source source = Source::Haoma;
        QString name;
        QString key;  
        bool reload = false;
        bool check = false;
        PinCheckFor pinFor = PinCheckFor::Screen;
    };

    [[nodiscard]] bool IsStaleOpen(const QString& id) const;
    [[nodiscard]] NoteKey NewNoteKey(const QJsonObject& args) const;
    void OpenAgainAfterAMove(const Incoming& refused, const QString& key);
    void Take(const Row& row, const Incoming& in);
    void Send(Source source, std::string_view name, const Incoming& trigger);
    QString Write(const Row& row, const QJsonObject& payload, bool reload = false, bool check = false);
    QString WriteDisk(std::string_view name, const QJsonObject& payload, bool reload = false, bool check = false);
    QString StartKeeperRequest(Source source, std::string_view verb);
    struct SecretArg {
        std::string_view key;
        const SecretText* secret = nullptr;
    };
    QString WriteSecretLine(std::string_view verb, std::initializer_list<SecretArg> args);
    void SendHeldTorPassword(const Incoming& trigger);
    void DropHeldTorPassword();
    bool HoldForCalls(std::string_view verb, const Incoming& trigger);
    void SendCallEnds(const QStringList& callIds);
    void SendAutoEnds();
    void ReleaseHeldLock(const char* why);
    void FollowCallHold();
    void CountLockSent();
    [[nodiscard]] static bool IsLock(const QString& verb);
    [[nodiscard]] static const Row* RowOf(Source source, Kind kind, std::string_view name);
    void DropPending(Source source);
    void MarkStaleAnswers();
    bool StopCoverNotesAtMessenger();
    [[nodiscard]] bool ScanPending() const;

    Store* store_;
    Outbox* outbox_;
    Listener listener_;
    NoteKeyRule noteKeyRule_;
    NotesSink notesSink_;
    QHash<QString, Pending> pending_;
    QList<QString> answersDue_;
    QSet<QString> staleAnswers_;
    QSet<QString> forgotten_;
    SecretText heldTorPassword_{SecretText::kPassphraseBytes};
    QString heldTorPasswordId_;
    bool actionAtMessenger_ = false;
    bool releasingHold_ = false;
    bool heldLockMoved_ = false;
    std::uint64_t nextHaomaId_ = 1;
    std::uint64_t nextKeeperId_ = 1;
    std::uint64_t nextDiskId_ = 1;
};

[[nodiscard]] bool HasHandler(Source source, Kind kind, std::string_view name);
[[nodiscard]] bool HasBuilder(Source source, std::string_view name);

}  
