
#pragma once

#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/settings_draft.h"
#include "src/core/store.h"

namespace settings_draft_rig {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
namespace sd = haoma::desktop::settings_draft;
using em::SaveStep;
using em::Source;

inline QString Word(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

inline QString Shell() { return QStringLiteral("notify_shell_enabled"); }
inline QString Body() { return QStringLiteral("notify_show_body"); }
inline QString Nick() { return Word(sd::kNickKey); }
inline QString Retention() { return Word(sd::kRetentionKey); }
inline QString Receipts() { return Word(sd::kReceiptsKey); }

constexpr qint64 kHour = 3600;
constexpr qint64 kDay = 24 * kHour;

constexpr int kIdleSeconds = 300;

inline QJsonObject VaultFields() {
    return {{Shell(), false},
            {Body(), false},
            {QStringLiteral("idle_action"), QStringLiteral("soft-lock")},
            {QStringLiteral("idle_timeout_seconds"), kIdleSeconds},
            {QStringLiteral("rotation_interval_sec"), 0}};
}

inline QByteArray Json(const QJsonObject& object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray& line) override { keeper.append(QJsonDocument::fromJson(line).object()); }
    void ToDisk(const QJsonObject&  ) override {}

    QList<QJsonObject> haoma;
    QList<QJsonObject> keeper;
};

struct Rig {
    Rig() {
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet views) {
            heardParts.append(parts);
            heardViews.append(views);
        });
    }

    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(Json(frame));
    }
    void Keeper(const QJsonObject& line) { dispatcher.OnKeeperLine(Json(line)); }
    void KeeperOk(const QString& id, const QJsonObject& fields) {
        QJsonObject line = fields;
        line.insert(QStringLiteral("id"), id);
        line.insert(QStringLiteral("ok"), true);
        Keeper(line);
    }
    void KeeperRefused(const QString& id, std::string_view code, const QJsonObject& badFields = {}) {
        QJsonObject line{{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), Word(code)}};
        if (!badFields.isEmpty()) {
            line.insert(QStringLiteral("bad_fields"), badFields);
        }
        Keeper(line);
    }
    void System(std::string_view event) { dispatcher.OnAction(Source::System, event); }
    void Person(std::string_view action, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::Person, action, args);
    }
    void Mode(std::string_view mode) {
        Keeper({{QStringLiteral("event"), Word(keeper::kModeChanged)},
                {QStringLiteral("mode"), Word(mode)},
                {QStringLiteral("reason"), QStringLiteral("idle")}});
    }

    [[nodiscard]] QList<QJsonObject> Frames(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame);
            }
        }
        return found;
    }
    [[nodiscard]] QList<QJsonObject> Lines(std::string_view verb) const {
        QList<QJsonObject> found;
        for (const QJsonObject& line : outbox.keeper) {
            if (line.value(QStringLiteral("verb")).toString() == Word(verb)) {
                found.append(line);
            }
        }
        return found;
    }
    [[nodiscard]] QString LastHaomaId(std::string_view type) const {
        const QList<QJsonObject> frames = Frames(type);
        return frames.isEmpty() ? QString() : frames.last().value(QStringLiteral("id")).toString();
    }
    [[nodiscard]] QString LastKeeperId(std::string_view verb) const {
        const QList<QJsonObject> lines = Lines(verb);
        return lines.isEmpty() ? QString() : lines.last().value(QStringLiteral("id")).toString();
    }

    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        Connect();
    }
    void Connect(const QJsonObject& extra = {}) {
        System(system_events::kHaomaConnectionMade);
        QJsonObject welcome{{QStringLiteral("protocol_version"), wire::kProtocolVersion},
                            {QStringLiteral("self_nick"), QStringLiteral("ann")}};
        for (auto it = extra.begin(); it != extra.end(); ++it) {
            welcome.insert(it.key(), it.value());
        }
        Frame(wire::kWelcome, LastHaomaId(wire::kHello), welcome);
    }
    void Read(const QJsonObject& fields = VaultFields()) {
        Person(person::kOpenSettings);
        KeeperOk(LastKeeperId(keeper::kReadSettings), {{QStringLiteral("fields"), fields}});
    }
    void Ready() {
        Messenger();
        Read();
        Clear();
    }
    void Clear() {
        outbox.haoma.clear();
        outbox.keeper.clear();
        heardParts.clear();
        heardViews.clear();
    }
    void Edit(const QString& key, const QJsonValue& value) {
        Person(person::kEditSetting, {{QStringLiteral("key"), key}, {QStringLiteral("value"), value}});
    }
    void Save() { Person(person::kSaveSettings); }
    [[nodiscard]] QJsonObject Written() const {
        const QList<QJsonObject> lines = Lines(keeper::kWriteSettings);
        return lines.isEmpty() ? QJsonObject()
                               : lines.last().value(QStringLiteral("args")).toObject().value(QStringLiteral("fields")).toObject();
    }
    [[nodiscard]] bool Changed(const QString& key) const { return sd::Changed(store, *sd::FindField(key)); }
    [[nodiscard]] QString Reason(const QString& key) const { return sd::Refused(store, *sd::FindField(key)); }
    [[nodiscard]] const em::SettingsDraft& Draft() const { return store.drafts.settings; }
    [[nodiscard]] SaveStep Step(sd::Where part) const {
        return store.drafts.settings.parts.at(static_cast<std::size_t>(part)).step;
    }
    [[nodiscard]] QJsonObject LastPayload(std::string_view type) const {
        const QList<QJsonObject> frames = Frames(type);
        return frames.isEmpty() ? QJsonObject() : frames.last().value(QStringLiteral("payload")).toObject();
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    QList<em::PartSet> heardParts;
    QList<em::ViewSet> heardViews;
};

inline QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

inline void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
    CapturedLog().append(message);
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
        return qInstallMessageHandler(CaptureMessage);
    }

    QtMessageHandler previous = nullptr;
};

class SettingsDraftTest : public QObject {
    Q_OBJECT

   private slots:
    void EditMarksAndBackUnmarks();
    void EditNeedsAKnownFieldAndKind();
    void NickIsComparedTrimmed();
    void SaveSendsTheVaultFirstThenTheNick();
    void SaveWithOnlyTheNickSendsItAtOnce();
    void SecondSaveWhileOneWaitsSendsNothing();
    void KeeperGoneLeavesNoReasonOnAFieldNoLongerChanged();
    void NoEditWhileTheSaveWaits();
    void RefusalOfAFieldNoLongerChangedLeavesNoReason();
    void RefusedFieldsGetTheirReasons();
    void RefusalCodeMarksEveryVaultField();
    void RefusedNickKeepsItsDraft();
    void ReadAgainKeepsTheReasons();
    void SavedValuePushFollowsTheDraft();
    void ResetRevertAndDiscard();
    void SoftLockKeepsTheSaveSafeLockDropsIt();
    void LostConnectionEndsTheNick();
    void KeeperGoneEndsTheVaultPart();
    void PartNotSentEndsRefused();
    void SyncAfterTheWelcomeAndTheRead();
    void SyncAfterEverySavedWrite();
    void ReasonsAreTheClientsSentences();
    void SettingsChangedChangesNothing();
    void NoValueInTheLog();

    void HaomaFieldsNeedTheWelcomeAndTheirValues();
    void SavedValueOffTheLevelsIsTaken();
    void SaveSendsHaomaPartsAfterTheVault();
    void ChatDefaultsCarryTheOtherSavedValue();
    void RefusedChatDefaultsKeepTheirDraft();
    void LostConnectionEndsEveryHaomaPart();
    void NewConnectionEndsThePartsHeldForTheVault();
    void RefusedVaultStillSendsHaomaParts();
    void ChatDefaultsNotSentEndRefused();
    void ChatDefaultsPushFollowsTheDraft();
    void ChatFontScaleIsHeldNeverSent();

    void SecurityFieldsGoInTheVaultWrite();
    void EmptyIdleActionIsSafeLock();
    void ChoiceTakesItsItemsOrTheSavedValue();
    void SecondsTakeWholeNumbersFromTheLeast();

    void FilesAndAdvancedGoInTheVaultWrite();
    void TorStatusFollowsTheKeeperAndTheVault();
    void TorPasswordWithItsOwnTor();
    void TorPasswordWithASystemTor();
    void TorPasswordNotSentOnWhenNoReplyOrNoHaoma();
    void TorPasswordNotSentAfterALock();
    void TorPasswordOnlyFromASecret();
    void TorPasswordNeverInTheLog();

    void PresetPickFillsTheDraft();
    void PresetPickKeepsAnUnknownRetention();
    void SaveSendsThePresetFirst();
    void PresetAloneSendsNoWrite();
    void RefusedPresetStopsTheRest();
    void KeeperGoneEndsThePresetAndTheRest();
    void PresetKeepsASavedValueTurnedBack();
    void PresetResetTakesBackItsValues();
    void PresetClearSendsTheEmptyWord();
    void PresetKeepsAResetField();
    void PresetPickAfterATierTakesItBack();
    void RefusedWriteAfterThePresetSendsHaomaParts();
    void HaomaLostWhileThePresetIsOut();
    void PresetWaitsPastAnotherId();
    void PresetStatusFollowsTheSavedValues();
};

}  
