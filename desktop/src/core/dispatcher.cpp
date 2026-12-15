
#include "src/core/dispatcher.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QRandomGenerator>
#include <QSet>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "src/core/calls.h"
#include "src/core/chat_search.h"
#include "src/core/chats.h"
#include "src/core/clipboard.h"
#include "src/core/contacts.h"
#include "src/core/devicelink.h"
#include "src/core/dispatcher_calls.h"
#include "src/core/files.h"
#include "src/core/files_list.h"
#include "src/core/inherited.h"
#include "src/core/invitations.h"
#include "src/core/invites.h"
#include "src/core/links.h"
#include "src/core/notices.h"
#include "src/core/peers.h"
#include "src/core/read_gate.h"
#include "src/core/send.h"
#include "src/core/panic_consent.h"
#include "src/core/settings_draft.h"
#include "src/core/status.h"
#include "src/core/timeline.h"
#include "src/core/wipe.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcDispatch, "haoma.dispatch")

constexpr auto kIndex = MakeIndex(kEventsMap);

qint64 Now() { return QDateTime::currentSecsSinceEpoch(); }
qint64 NowMs() { return QDateTime::currentMSecsSinceEpoch(); }

constexpr std::string_view kClientName = "haoma-notes";

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QLatin1StringView SourceWord(Source source) {
    switch (source) {
        case Source::Haoma:
            return QLatin1StringView("haoma");
        case Source::Keeper:
            return QLatin1StringView("keeper");
        case Source::System:
            return QLatin1StringView("system");
        case Source::Person:
            return QLatin1StringView("person");
        case Source::Disk:
            return QLatin1StringView("disk");
    }
    return QLatin1StringView("?");
}

QLatin1StringView KindWord(Kind kind) {
    switch (kind) {
        case Kind::Push:
            return QLatin1StringView("push");
        case Kind::Reply:
            return QLatin1StringView("reply");
        case Kind::Request:
            return QLatin1StringView("request");
        case Kind::Action:
            return QLatin1StringView("action");
        case Kind::Unused:
            return QLatin1StringView("unused");
    }
    return QLatin1StringView("?");
}

const Row* FindRow(Source source, Kind kind, const QByteArray& name) {
    const std::string_view view(name.constData(), static_cast<std::size_t>(name.size()));
    const std::optional<std::size_t> place = PlaceOf(kIndex, source, kind, view);
    if (!place) {
        return nullptr;
    }
    return &kEventsMap.at(*place);
}

const Row* FindRow(Source source, Kind kind, std::string_view name) {
    const std::optional<std::size_t> place = PlaceOf(kIndex, source, kind, name);
    if (!place) {
        return nullptr;
    }
    return &kEventsMap.at(*place);
}

template <typename T>
bool Set(T& field, const T& value) {
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

std::optional<QString> ModeOf(const QJsonValue& value) {
    const QString mode = value.toString();
    const QByteArray utf8 = mode.toUtf8();
    const std::string_view view(utf8.constData(), static_cast<std::size_t>(utf8.size()));
    if (std::ranges::find(keeper::kModes, view) == keeper::kModes.end()) {
        return std::nullopt;
    }
    return mode;
}

bool IsMode(const QString& mode, std::string_view word) { return mode == ToQString(word); }

bool ForgetHaoma(SessionPart& session) {
    bool changed = Set(session.apiAddr, QString());
    changed = Set(session.certPath, QString()) || changed;
    changed = Set(session.tokenPath, QString()) || changed;
    changed = Set(session.selfPresence, QString()) || changed;
    return changed;
}

bool TakeHaomaAddress(SessionPart& session, const QJsonObject& line) {
    bool changed = Set(session.apiAddr, line.value(QLatin1StringView("api_addr")).toString());
    changed = Set(session.certPath, line.value(QLatin1StringView("cert_path")).toString()) || changed;
    changed = Set(session.tokenPath, line.value(QLatin1StringView("token_path")).toString()) || changed;
    return changed;
}

QLatin1StringView ScreenLogWord(screens::Screen screen) {
    const std::string_view word = screens::ScreenWord(screen);
    return {word.data(), static_cast<qsizetype>(word.size())};
}

screens::Mode ScreenMode(const QString& mode) {
    if (IsMode(mode, keeper::kModeUnlocked)) {
        return screens::Mode::Unlocked;
    }
    if (IsMode(mode, keeper::kModeSoftLock)) {
        return screens::Mode::SoftLock;
    }
    if (IsMode(mode, keeper::kModeSafeLock)) {
        return screens::Mode::SafeLock;
    }
    if (IsMode(mode, keeper::kModeHardLock)) {
        return screens::Mode::HardLock;
    }
    return screens::Mode::None;
}

std::optional<screens::Event> ModeEvent(const QString& mode) {
    switch (ScreenMode(mode)) {
        case screens::Mode::Unlocked:
            return screens::Event::ToUnlocked;
        case screens::Mode::SoftLock:
            return screens::Event::ToSoftLock;
        case screens::Mode::SafeLock:
            return screens::Event::ToSafeLock;
        case screens::Mode::HardLock:
            return screens::Event::ToHardLock;
        case screens::Mode::None:
            return std::nullopt;
    }
    return std::nullopt;
}

bool IsLockVerb(const QString& verb) {
    return verb == ToQString(keeper::kIdle) || verb == ToQString(keeper::kLock) || verb == ToQString(keeper::kPanic);
}

bool Move(Store& store, std::optional<screens::Event> event) {
    if (!event) {
        qCDebug(lcDispatch) << "no screen event for this mode; screen kept";
        return false;
    }
    LockPart& lock = store.lock;
    const screens::State before{lock.screen, ScreenMode(lock.mode), lock.windowShown, lock.pinChecks,
                                lock.passphraseStrikes, lock.locksOut, lock.quitting};
    const screens::State after = screens::Next(before, *event);
    if (after.screen != before.screen) {
        qCDebug(lcDispatch) << "screen" << ScreenLogWord(before.screen) << "->" << ScreenLogWord(after.screen);
    }
    if (after.locksOut != before.locksOut) {
        qCDebug(lcDispatch) << "locks out" << before.locksOut << "->" << after.locksOut;
    }
    bool changed = Set(lock.screen, after.screen);
    if (before.screen == screens::Screen::Messenger && after.screen != screens::Screen::Messenger) {
        changed = read_gate::LeaveMessenger(store) || changed;
        changed = links::LeaveMessenger(store) || changed;
    }
    changed = Set(lock.windowShown, after.shown) || changed;
    changed = Set(lock.pinChecks, after.pinChecks) || changed;
    changed = Set(lock.passphraseStrikes, after.strikes) || changed;
    changed = Set(lock.locksOut, after.locksOut) || changed;
    if (after.quitting && !before.quitting) {
        qCDebug(lcDispatch) << "quitting: the app ends once no lock is out";
    }
    changed = Set(lock.quitting, after.quitting) || changed;
    return changed;
}

bool TakeMode(Store& store, const Incoming& in) {
    const std::optional<QString> mode = ModeOf(in.body.value(QLatin1StringView("mode")));
    if (!mode) {
        qCDebug(lcDispatch) << "keeper reply has no known mode; mode kept";
        return false;
    }
    std::optional<screens::Event> event = ModeEvent(*mode);
    if (event == screens::Event::ToUnlocked && in.staleAhead) {
        qCDebug(lcDispatch) << "unlocked by a request no longer waited for";
        event = screens::Event::ToUnlockedLate;
    }
    bool changed = Move(store, event);
    changed = Set(store.lock.mode, *mode) || changed;
    if (IsMode(*mode, keeper::kModeSafeLock) || IsMode(*mode, keeper::kModeHardLock)) {
        changed = ForgetHaoma(store.session) || changed;
        changed = calls::Forget(store) || changed;
    }
    return changed;
}

using Handler = bool (*)(Store&, const Incoming&);

bool OnWelcome(Store& store, const Incoming& in) {
    const QJsonObject& p = in.body;
    bool changed = Set(store.session.daemonVersion, p.value(QLatin1StringView("daemon_version")).toString());
    changed = Set(store.session.protocolVersion, p.value(QLatin1StringView("protocol_version")).toInt()) ||
              changed;
    if (store.session.protocolVersion != wire::kProtocolVersion) {
        qCDebug(lcDispatch) << "haoma speaks protocol" << store.session.protocolVersion << "; this client"
                            << wire::kProtocolVersion;
    }
    changed = Set(store.settings.selfNick, p.value(QLatin1StringView("self_nick")).toString()) || changed;
    changed = Set(store.settings.selfNickIsDefault, p.value(QLatin1StringView("self_nick_is_default")).toBool()) ||
              changed;
    changed = Set(store.settings.chatFontScale, p.value(QLatin1StringView("chat_font_scale")).toDouble()) ||
              changed;
    changed = Set(store.settings.defaultRetentionSec,
                  static_cast<std::uint64_t>(p.value(QLatin1StringView("default_retention_sec")).toInteger())) ||
              changed;
    changed =
        Set(store.settings.defaultSendReceipts, p.value(QLatin1StringView("default_send_receipts")).toBool()) ||
        changed;
    changed = Set(store.settings.welcomed, true) || changed;
    changed = Set(store.settings.synced, false) || changed;
    changed = settings_draft::Follow(store) || changed;
    changed = inherited::TakeWelcome(store) || changed;
    changed = devicelink::TakeWelcome(store) || changed;
    return chats::AskHeadAgain(store) || changed;
}

bool OnNick(Store& store, const Incoming& in) {
    bool changed = Set(store.settings.selfNick, in.body.value(QLatin1StringView("nick")).toString());
    changed = Set(store.settings.selfNickIsDefault, in.body.value(QLatin1StringView("is_default")).toBool()) ||
              changed;
    return settings_draft::Follow(store) || changed;
}

bool OnNickReply(Store& store, const Incoming& in) {
    const bool changed = OnNick(store, in);
    return settings_draft::HaomaSaved(store, settings_draft::Where::Nick, in.id) || changed;
}

bool OnChatFontScale(Store& store, const Incoming& in) {
    return Set(store.settings.chatFontScale, in.body.value(QLatin1StringView("scale")).toDouble());
}

bool OnChatDefaults(Store& store, const Incoming& in) {
    bool changed =
        Set(store.settings.defaultRetentionSec,
            static_cast<std::uint64_t>(in.body.value(QLatin1StringView("retention_sec")).toInteger()));
    changed = Set(store.settings.defaultSendReceipts, in.body.value(QLatin1StringView("send_receipts")).toBool()) ||
              changed;
    return settings_draft::Follow(store) || changed;
}

bool OnChatDefaultsReply(Store& store, const Incoming& in) {
    const bool changed = OnChatDefaults(store, in);
    return settings_draft::HaomaSaved(store, settings_draft::Where::ChatDefaults, in.id) || changed;
}

bool OnDestroyDevice(Store& store, const Incoming& in) { return wipe::TakeDestroy(store, in.body); }

bool OnWipe(Store& store, const Incoming& in) {
    return wipe::Press(store, in.body.value(QLatin1StringView("word")).toString());
}

bool OnDeviceWiping(Store& store, const Incoming& in) { return wipe::Answered(store, in.id, in.body); }

bool OnOpenPanicConsent(Store& store, const Incoming&  ) { return panic_consent::Open(store); }
bool OnTurnOnSelfDestruct(Store& store, const Incoming&  ) { return panic_consent::Press(store); }
bool OnCancelPanicConsent(Store& store, const Incoming&  ) { return panic_consent::Cancel(store); }

bool OnEraseReply(Store&  , const Incoming& in) {
    qCDebug(lcDispatch) << "erase answered id" << in.id << "mode" << in.body.value(QLatin1StringView("mode")).toString();
    return false;
}

bool OnUnlockReply(Store& store, const Incoming& in) {
    bool changed = TakeHaomaAddress(store.session, in.body);
    changed = Set(store.session.daemonDied, QString()) || changed;
    changed = Set(store.lock.refusedVerb, QString()) || changed;
    changed = Set(store.lock.refusedCode, QString()) || changed;
    changed = Set(store.lock.resetFailed, false) || changed;
    return status::TakePassphraseIsDefault(store, in.body) || changed;
}

bool OnModeReply(Store& store, const Incoming& in) { return TakeMode(store, in); }

bool OnResetTorReply(Store& store, const Incoming& in) {
    qCDebug(lcDispatch) << "reset_tor answered id" << in.id;
    if (!status::ResetEnded(store, "answered")) {
        qCDebug(lcDispatch) << "reset_tor reply after the reset ended; its address not taken";
        return false;
    }
    store.session.selfPresence.clear();
    TakeHaomaAddress(store.session, in.body);
    return true;
}

bool OnResetTor(Store& store, const Incoming&  ) { return status::TakeReset(store); }

bool OnExportLogsReply(Store& store, const Incoming& in) {
    return status::ExportAnswered(store, {.id = in.id, .files = in.body.value(QLatin1StringView("files")).toInteger()});
}

bool OnSystemInfoResponse(Store& store, const Incoming& in) {
    if (!IsMode(store.lock.mode, keeper::kModeUnlocked) || !store.status.resetId.isEmpty()) {
        qCDebug(lcDispatch) << "system_info_response dropped: not unlocked, or a Reset Tor is out";
        return false;
    }
    return status::TakeSystemInfo(store, in.body);
}
bool OnOpenStatus(Store& store, const Incoming&  ) { return status::AskBinaries(store); }
bool OnBinariesHashed(Store& store, const Incoming& in) { return status::TakeBinaries(store, in.body); }
bool OnMissingParts(Store& store, const Incoming& in) { return status::TakeMissingParts(store, in.body); }
bool OnDestroyAttemptsSeen(Store& store, const Incoming& in) { return status::TakeDestroyAttempts(store, in.body); }
bool OnWriteNoticeSnoozeReply(Store& store, const Incoming& in) {
    return status::SnoozeAnswered(store, in.id, in.body);
}

bool OnReadSettingsReply(Store& store, const Incoming& in) {
    bool changed = Set(store.settings.vaultFields, in.body.value(QLatin1StringView("fields")).toObject());
    changed = Set(store.settings.pinSet, in.body.value(QLatin1StringView("pin_set")).toBool()) || changed;
    changed =
        Set(store.settings.torPasswordSet, in.body.value(QLatin1StringView("tor_password_set")).toBool()) || changed;
    changed = Set(store.settings.presets, in.body.value(QLatin1StringView("presets")).toObject()) || changed;
    changed = Set(store.settings.vaultFieldsRead, true) || changed;
    changed = Set(store.settings.readRefusedCode, QString()) || changed;
    changed = status::TakeNoticeFields(store, in.body, true) || changed;
    return settings_draft::Follow(store) || changed;
}

bool OnWriteSettingsReply(Store& store, const Incoming& in) {
    store.settings.vaultFields = in.body.value(QLatin1StringView("fields")).toObject();
    ++store.settings.savedCount;
    status::TakeNoticeFields(store, in.body, false);
    if (!settings_draft::KeeperSaved(store, in.id)) {
        settings_draft::Follow(store);
    }
    return true;
}

bool TakeActionAnswer(Store& store, const Incoming& in, const QString& code, bool vaultCopy) {
    store.settings.actionAnswerId = in.id;
    store.settings.actionAnswerCode = code;
    store.settings.actionAnswerVaultCopy = vaultCopy;
    return true;
}

bool IsSecurityAction(const QString& verb) {
    return verb == ToQString(keeper::kChangePin) || verb == ToQString(keeper::kChangePassphrase) ||
           verb == ToQString(keeper::kWriteUnlockKeys) || verb == ToQString(keeper::kWriteTorPassword);
}

bool OnChangePinReply(Store& store, const Incoming& in) {
    const bool vaultCopy = in.body.value(QLatin1StringView("vault_copy")).toBool(true);
    qCDebug(lcDispatch) << "change_pin done id" << in.id << "vault copy" << vaultCopy;
    return TakeActionAnswer(store, in, QString(), vaultCopy);
}

bool OnChangePassphraseReply(Store& store, const Incoming& in) {
    qCDebug(lcDispatch) << "change_passphrase done id" << in.id;
    status::TakePassphraseIsDefault(store, in.body);
    return TakeActionAnswer(store, in, QString(), true);
}

bool OnWriteUnlockKeysReply(Store& store, const Incoming& in) {
    const QString keys = in.body.value(QLatin1StringView("arm_keys")).toString();
    qCDebug(lcDispatch) << "write_unlock_keys done id" << in.id << "arm keys set" << !keys.isEmpty();
    const bool changed = Set(store.lock.armKeys, keys);
    return TakeActionAnswer(store, in, QString(), true) || changed;
}

bool OnWriteTorPasswordReply(Store& store, const Incoming& in) {
    const bool set = in.body.value(QLatin1StringView("tor_password_set")).toBool();
    qCDebug(lcDispatch) << "write_tor_password done id" << in.id << "tor password set" << set;
    const bool changed = Set(store.settings.torPasswordSet, set);
    return TakeActionAnswer(store, in, QString(), true) || changed;
}

bool OnKeeperError(Store& store, const Incoming& in) {
    const QString code = in.body.value(QLatin1StringView("code")).toString();
    qCDebug(lcDispatch) << "keeper refused" << in.request << "id" << in.id << "code" << code;
    if (in.pinFor == PinCheckFor::Wipe) {
        return wipe::PinRefused(store, in.id);
    }
    if (in.pinFor == PinCheckFor::PanicConsent) {
        return panic_consent::PinRefused(store, in.id);
    }
    if (in.request == ToQString(keeper::kErase)) {
        qCWarning(lcDispatch) << "the keeper refused the erase:" << code;
        return wipe::EraseRefused(store);
    }
    if (in.request == ToQString(keeper::kExportLogs)) {
        return status::ExportAnswered(store, {.id = in.id, .code = code});
    }
    if (in.request == ToQString(keeper::kWriteNoticeSnooze)) {
        return status::SnoozeAnswered(store, in.id, std::nullopt);
    }
    if (IsSecurityAction(in.request)) {
        return TakeActionAnswer(store, in, code, true);
    }
    if (in.request == ToQString(keeper::kResetTor)) {
        qCWarning(lcDispatch) << "the keeper refused reset_tor id" << in.id << ":" << code;
        status::ResetEnded(store, "refused");
        store.lock.refusedVerb = in.request;
        store.lock.refusedCode = code;
        ++store.lock.refusedCount;
        store.lock.resetFailed = code == ToQString(keeper::kCodeDaemonFailed);
        return true;
    }
    if (in.request == ToQString(keeper::kReadSettings)) {
        store.settings.readRefusedCode = code;
        ++store.settings.refusedCount;
        store.status.noticeSnoozeRead = true;
        return true;
    }
    if (in.request == ToQString(keeper::kWriteSettings) || in.request == ToQString(keeper::kApplyPreset)) {
        return settings_draft::KeeperRefused(
            store, {.id = in.id, .code = code, .badFields = in.body.value(QLatin1StringView("bad_fields")).toObject()});
    }
    if (in.stale) {
        qCDebug(lcDispatch) << "refused" << in.request << "no longer waited for; dropped";
        return false;
    }
    if (in.request == ToQString(keeper::kCheckPin)) {
        Move(store, screens::Event::PinMiss);
    } else if (in.request == ToQString(keeper::kUnlock)) {
        store.lock.resetFailed = false;
        Move(store, code == ToQString(keeper::kCodeWrongPassphrase) ? screens::Event::WrongPassphrase
                                                                      : screens::Event::UnlockRefused);
    }
    store.lock.refusedVerb = in.request;
    store.lock.refusedCode = code;
    ++store.lock.refusedCount;
    return true;
}

bool OnStarted(Store& store, const Incoming& in) {
    bool changed = Set(store.lock.started, true);
    changed = Set(store.lock.firstRun, in.body.value(QLatin1StringView("first_run")).toBool()) || changed;
    changed = Set(store.lock.vaultExists, in.body.value(QLatin1StringView("vault_exists")).toBool()) || changed;
    const QString armKeys = in.body.value(QLatin1StringView("arm_keys")).toString();
    const bool systemTor = in.body.value(QLatin1StringView("system_tor")).toBool();
    qCDebug(lcDispatch) << "keeper started; arm keys set" << !armKeys.isEmpty() << "system tor" << systemTor;
    changed = Set(store.lock.armKeys, armKeys) || changed;
    changed = Set(store.session.systemTor, systemTor) || changed;
    changed = Set(store.lock.resetFailed, false) || changed;
    if (const std::optional<QString> mode = ModeOf(in.body.value(QLatin1StringView("mode")))) {
        changed = Move(store, ModeEvent(*mode)) || changed;
        changed = Set(store.lock.mode, *mode) || changed;
    } else {
        qCDebug(lcDispatch) << "keeper started with no known mode";
    }
    return changed;
}

bool OnErased(Store& store, const Incoming& in) {
    if (in.body.value(QLatin1StringView("complete")).toBool()) {
        qCDebug(lcDispatch) << "erased; the cfg-dir is empty";
    } else {
        qCWarning(lcDispatch) << "erased, but the cfg-dir did not empty fully (the keeper's log says how)";
    }
    bool changed = OnStarted(store, in);
    if (in.body.value(QLatin1StringView("self_destruct")).toBool()) {
        ++store.session.selfDestructs;
        changed = true;
        qCDebug(lcDispatch) << "decided: self-destruct; the app clears its log";
    }
    return wipe::TakeErased(store) || changed;
}

bool OnModeChanged(Store& store, const Incoming& in) {
    bool changed = TakeMode(store, in);
    const std::optional<QString> mode = ModeOf(in.body.value(QLatin1StringView("mode")));
    const bool haomaStops = mode && (IsMode(*mode, keeper::kModeSafeLock) || IsMode(*mode, keeper::kModeHardLock));
    if (haomaStops && ClearTimeline(store.timeline)) {
        qCDebug(lcDispatch) << "timeline dropped at" << *mode;
        changed = true;
    }
    if (mode) {
        changed = chats::TakeLock(store, IsMode(*mode, keeper::kModeUnlocked), haomaStops) || changed;
        changed = peers::TakeLock(store, haomaStops) || changed;
        changed = status::TakeLock(store, haomaStops) || changed;
        changed = status::NoticesTakeLock(store, haomaStops, IsMode(*mode, keeper::kModeHardLock)) || changed;
        changed = settings_draft::TakeLock(store, haomaStops) || changed;
        changed = invitations::TakeLock(store, haomaStops) || changed;
        changed = invites::TakeLock(
                      store, {.locked = !IsMode(*mode, keeper::kModeUnlocked), .haomaStops = haomaStops}) ||
                  changed;
        if (!IsMode(*mode, keeper::kModeUnlocked)) {
            changed = inherited::TakeLock(store) || changed;
            changed = devicelink::TakeLock(store, haomaStops) || changed;
            changed = wipe::TakeLock(store, haomaStops) || changed;
            changed = panic_consent::End(store) || changed;
            changed = files::TakeLock(store, haomaStops) || changed;
            changed = status::ResetEnded(store, "a lock") || changed;
            changed = status::ExportEnded(store, "a lock") || changed;
        }
        if (!IsMode(*mode, keeper::kModeUnlocked)) {
            changed = links::TakeLock(store) || changed;
            changed = clipboard::TakeLock(store) || changed;
        }
    }
    return Set(store.lock.reason, in.body.value(QLatin1StringView("reason")).toString()) || changed;
}

bool BlankEditOf(Store& store, const QString& chatId, const QString& msgId) {
    std::optional<OpenEdit>& edit = store.drafts.edit;
    if (msgId.isEmpty() || !edit || edit->chatId != chatId || edit->msgId != msgId || edit->before.isEmpty()) {
        return false;
    }
    if (edit->text == edit->before) {
        edit.reset();
        qCDebug(lcDispatch) << "timeline row msg_id" << msgId << ": deleted; the untouched open edit ended";
        return true;
    }
    edit->before.clear();
    qCDebug(lcDispatch) << "timeline row msg_id" << msgId << ": deleted; the open edit's old text dropped";
    return true;
}

bool TakeEvent(Store& store, const QJsonObject& event) {
    TimelineRow row = RowFromEvent(event);
    const QString msgId = row.msgId;
    const std::uint64_t recvSeq = row.recvSeq;
    if (row.chatId.isEmpty()) {
        qCDebug(lcDispatch) << "timeline row msg_id" << msgId << "recv_seq" << recvSeq << ": no chat_id; dropped";
        return false;
    }
    const QString chatId = row.chatId;
    const bool tombstone = row.deletedAt > 0;
    const MergeResult result = MergeRow(store.timeline, std::move(row));
    qCDebug(lcDispatch) << "timeline row msg_id" << msgId << "recv_seq" << recvSeq << ":"
                        << (result.inserted ? "inserted" : (result.changed ? "updated" : "no change"));
    const auto staged = store.drafts.replies.constFind(chatId);
    const bool replyDropped = tombstone && staged != store.drafts.replies.cend() && staged->msgId == msgId;
    if (replyDropped) {
        store.drafts.replies.erase(staged);
        qCDebug(lcDispatch) << "timeline row msg_id" << msgId << ": deleted; the staged reply to it dropped";
    }
    const bool editBlanked = tombstone && BlankEditOf(store, chatId, msgId);
    const bool copyGone = tombstone && files::RowGone(store, msgId);
    if (result.heldStateKept) {
        qCDebug(lcDispatch) << "timeline row msg_id" << msgId << ": the held delivery state outranks the new one; kept";
    }
    if (result.tombstoneKept) {
        qCDebug(lcDispatch) << "timeline row msg_id" << msgId << ": a tombstone; body and edited_at not taken";
    }
    if (result.pendingDropped) {
        qCDebug(lcDispatch) << "timeline row msg_id" << msgId << ": replaces its pending text";
    }
    return result.changed || replyDropped || editBlanked || copyGone;
}

bool TimelineClosed(const Store& store) {
    return IsMode(store.lock.mode, keeper::kModeSafeLock) || IsMode(store.lock.mode, keeper::kModeHardLock);
}

bool OnTimelineEvent(Store& store, const Incoming& in) {
    if (TimelineClosed(store)) {
        qCDebug(lcDispatch) << "timeline push id" << in.id << ": locked; dropped";
        return false;
    }
    return TakeEvent(store, in.body.value(QLatin1StringView("event")).toObject());
}

bool OnTimelinePage(Store& store, const Incoming& in) {
    const QJsonArray events = in.body.value(QLatin1StringView("events")).toArray();
    if (TimelineClosed(store)) {
        qCDebug(lcDispatch) << "timeline page id" << in.id << ": locked; dropped";
        return false;
    }
    qCDebug(lcDispatch) << "timeline page id" << in.id << ":" << events.size() << "rows";
    const QString paged = chats::ChatOfPage(store, in.id);
    if (paged.isEmpty()) {
        qCDebug(lcDispatch) << "timeline page id" << in.id << ": no chat waits for it; dropped";
        return false;
    }
    const bool hasMore = in.body.value(QLatin1StringView("has_more")).toBool();
    std::int64_t oldest = 0;
    for (const QJsonValue& event : events) {
        const std::int64_t at = event.toObject().value(QLatin1StringView("display_ts")).toInteger();
        oldest = oldest == 0 ? at : std::min(oldest, at);
    }
    bool changed = chats::ForgetBelowAGap(store, paged, oldest, hasMore);
    const qsizetype heldBefore = store.timeline.chats.value(paged).rows.size();
    for (const QJsonValue& event : events) {
        const QJsonObject object = event.toObject();
        if (object.value(QLatin1StringView("chat_id")).toString() != paged) {
            qCDebug(lcDispatch) << "timeline page id" << in.id << ": a row of another chat; dropped";
            continue;
        }
        changed = TakeEvent(store, object) || changed;
    }
    if (DropSentPending(store.timeline, paged)) {
        qCDebug(lcDispatch) << "timeline page id" << in.id << ": sent pending texts dropped";
        changed = true;
    }
    const qsizetype added = store.timeline.chats.value(paged).rows.size() - heldBefore;
    changed = chats::TakePage(store, paged, hasMore, added) || changed;
    return chat_search::Chase(store) || changed;
}

bool OnDeliveryStatus(Store& store, const Incoming& in) {
    const QString envelopeId = in.body.value(QLatin1StringView("envelope_id")).toString();
    const DeliveryOutcome outcome = ApplyDeliveryStatus(store.timeline, in.body);
    switch (outcome) {
        case DeliveryOutcome::NoRow:
            qCDebug(lcDispatch) << "delivery envelope_id" << envelopeId << ": no outbound row; dropped";
            return false;
        case DeliveryOutcome::Refused:
            qCDebug(lcDispatch) << "delivery envelope_id" << envelopeId << "state"
                                << in.body.value(QLatin1StringView("state")).toString()
                                << ": does not advance the held state; dropped";
            return false;
        case DeliveryOutcome::Applied:
            qCDebug(lcDispatch) << "delivery envelope_id" << envelopeId << "state"
                                << in.body.value(QLatin1StringView("state")).toString() << ": applied";
            return true;
    }
    return false;
}

bool OnTimelineEventDeleted(Store& store, const Incoming& in) {
    const auto recvSeq = static_cast<std::uint64_t>(
        std::max<qint64>(0, in.body.value(QLatin1StringView("recv_seq")).toInteger()));
    const QString chatId = in.body.value(QLatin1StringView("chat_id")).toString();
    QString msgId;
    if (const auto chat = store.timeline.chats.constFind(chatId); chat != store.timeline.chats.cend() && recvSeq > 0) {
        const auto row =
            std::ranges::find_if(chat->rows, [recvSeq](const TimelineRow& held) { return held.recvSeq == recvSeq; });
        msgId = row == chat->rows.cend() ? QString() : row->msgId;
    }
    const bool removed = RemoveRow(store.timeline, chatId, recvSeq);
    qCDebug(lcDispatch) << "retention recv_seq" << recvSeq << ":" << (removed ? "removed" : "no row");
    if (removed) {
        const auto staged = store.drafts.replies.constFind(chatId);
        if (!msgId.isEmpty() && staged != store.drafts.replies.cend() && staged->msgId == msgId) {
            store.drafts.replies.erase(staged);
            qCDebug(lcDispatch) << "retention msg_id" << msgId << ": removed; the staged reply to it dropped";
        }
        BlankEditOf(store, chatId, msgId);
        files::RowGone(store, msgId);
    }
    return removed;
}

bool OnTextSent(Store& store, const Incoming& in) {
    const SentOutcome outcome = TakeTextSent(store.timeline, in.id, in.body);
    const QString msgId = in.body.value(QLatin1StringView("msg_id")).toString();
    switch (outcome) {
        case SentOutcome::NoText:
            qCDebug(lcDispatch) << "text_sent id" << in.id << "msg_id" << msgId << ": no pending text";
            return false;
        case SentOutcome::Dropped:
            qCDebug(lcDispatch) << "text_sent id" << in.id << "msg_id" << msgId << ": pending text dropped";
            return true;
        case SentOutcome::Waits:
            qCDebug(lcDispatch) << "text_sent id" << in.id << "msg_id" << msgId << ": pending text waits for its row";
            return true;
    }
    return false;
}

bool OnTypeMessage(Store& store, const Incoming& in) {
    return send::Type(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                              .text = in.body.value(QLatin1StringView("text")).toString()});
}

bool OnSend(Store& store, const Incoming& in) {
    return send::Ask(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                             .text = in.body.value(QLatin1StringView("text")).toString()});
}

bool OnStartReply(Store& store, const Incoming& in) {
    return send::StartReply(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                                    .msgId = in.body.value(QLatin1StringView("msg_id")).toString()});
}

bool OnCancelReply(Store& store, const Incoming& in) {
    return send::CancelReply(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

send::EditSave EditSaveOf(const Incoming& in) {
    return {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
            .msgId = in.body.value(QLatin1StringView("msg_id")).toString(),
            .text = in.body.value(QLatin1StringView("text")).toString()};
}

bool OnStartEdit(Store& store, const Incoming& in) {
    return send::StartEdit(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                                   .msgId = in.body.value(QLatin1StringView("msg_id")).toString()});
}

bool OnCancelEdit(Store& store, const Incoming& in) {
    return send::CancelEdit(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

bool OnEditMessage(Store& store, const Incoming& in) { return send::SaveEdit(store, EditSaveOf(in)); }

bool OnEditSent(Store& store, const Incoming& in) { return send::EditDone(store, in.id); }

bool OnFileOpenReady(Store& store, const Incoming& in) { return files::TakeOpenReady(store, in.id, in.body); }

bool OnFileSaved(Store& store, const Incoming& in) { return files::TakeSaved(store, in.id, in.body); }

bool OnCancelOpen(Store& store, const Incoming& in) {
    return files::CancelOpen(store, in.body.value(QLatin1StringView("msg_id")).toString());
}

bool OnRetryFilesResult(Store&  , const Incoming& in) {
    files::TakeRetried(in.id, in.body);
    return false;
}

bool OnSendFile(Store& store, const Incoming& in) {
    return files::AskSend(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                                  .path = in.body.value(QLatin1StringView("path")).toString(),
                                  .caption = in.body.value(QLatin1StringView("caption")).toString(),
                                  .compressed = in.body.value(QLatin1StringView("compressed")).toBool(true)});
}

bool OnFileSent(Store& store, const Incoming& in) { return files::TakeFileSent(store, in.id, in.body); }

bool OnViewFiles(Store& store, const Incoming& in) {
    return files::AskList(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

bool OnFilesList(Store& store, const Incoming& in) { return files::TakeList(store, in.id, in.body); }

bool OnTimelineInView(Store& store, const Incoming& in) {
    QStringList msgIds;
    for (const QJsonValue& msgId : in.body.value(QLatin1StringView("msg_ids")).toArray()) {
        msgIds.append(msgId.toString());
    }
    return files::TakeInView(store, in.body.value(QLatin1StringView("chat_id")).toString(), msgIds);
}

bool OnViewImage(Store& store, const Incoming& in) {
    return files::OpenView(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                                   .msgId = in.body.value(QLatin1StringView("msg_id")).toString(),
                                   .maxSide = in.body.value(QLatin1StringView("max_side")).toInt()});
}

bool OnCloseImage(Store& store, const Incoming&  ) { return files::CloseView(store); }

bool OnImageStreamReady(Store& store, const Incoming& in) { return files::TakeImage(store, in.id, in.body); }

files::FileAt FileAtOf(const Incoming& in) {
    return {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
            .msgId = in.body.value(QLatin1StringView("msg_id")).toString()};
}

files::SaveAt SaveAtOf(const Incoming& in) {
    return {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
            .msgId = in.body.value(QLatin1StringView("msg_id")).toString(),
            .destDir = in.body.value(QLatin1StringView("dest_dir")).toString(),
            .name = in.body.value(QLatin1StringView("name")).toString()};
}

bool OnCopyImage(Store& store, const Incoming& in) { return files::CopyImage(store, FileAtOf(in)); }

QString Arg(const Incoming& in, QLatin1StringView key) { return in.body.value(key).toString(); }

bool OnClickLink(Store& store, const Incoming& in) { return links::Click(store, Arg(in, QLatin1StringView("url"))); }

bool OnOpenLink(Store& store, const Incoming& in) {
    const QString browser = Arg(in, QLatin1StringView("browser"));
    if (browser != ToQString(person_actions::kBrowserTor) && browser != ToQString(person_actions::kBrowserDefault)) {
        qCDebug(lcDispatch) << "open_link with no known browser; dropped";
        return false;
    }
    return links::Open(store, Arg(in, QLatin1StringView("url")),
                       browser == ToQString(person_actions::kBrowserTor) ? Browser::Tor : Browser::Default);
}

bool OnCloseLinkDialog(Store& store, const Incoming& in) {
    return links::CloseDialog(store, Arg(in, QLatin1StringView("url")));
}

bool OnCopy(Store& store, const Incoming& in) {
    return clipboard::Take(store,
                           {.text = Arg(in, QLatin1StringView("text")),
                            .html = Arg(in, QLatin1StringView("html")),
                            .image = {}});
}

bool OnClipboardTimer(Store& store, const Incoming&  ) { return clipboard::TimerRan(store); }

bool OnDaemonDied(Store& store, const Incoming& in) {
    store.session.daemonDied = in.body.value(QLatin1StringView("name")).toString();
    ++store.session.daemonDiedCount;
    return true;
}

bool OnHaomaConnectionLost(Store& store, const Incoming&  ) {
    bool changed = chats::NoPageOut(store);
    changed = chat_search::NoSearchOut(store) || changed;
    changed = read_gate::ConnectionLost(store) || changed;
    changed = send::ConnectionLost(store) || changed;
    changed = settings_draft::HaomaConnection(store) || changed;
    changed = contacts::TakeConnectionLost(store) || changed;
    changed = invites::TakeConnectionLost(store) || changed;
    changed = devicelink::TakeConnectionLost(store, NowMs()) || changed;
    changed = wipe::ConnectionLost(store) || changed;
    changed = files::ConnectionLost(store) || changed;
    changed = calls::ConnectionLost(store) || changed;
    changed = Set(store.session.haomaConnected, false) || changed;
    changed = invitations::TakeConnectionLost(store) || changed;
    return inherited::TakeConnectionLost(store, Now()) || changed;
}

bool OnHaomaConnectionMade(Store& store, const Incoming&  ) {
    bool changed = chats::NoPageOut(store);
    changed = chat_search::NoSearchOut(store) || changed;
    changed = settings_draft::HaomaConnection(store) || changed;
    return Set(store.session.haomaConnected, true) || changed;
}

bool OnChatsListed(Store& store, const Incoming& in) {
    return chats::TakeList(store, in.body.value(QLatin1StringView("chats")).toArray());
}

bool OnChatUpdated(Store& store, const Incoming& in) {
    return chats::TakeUpdated(store, in.body.value(QLatin1StringView("chat")).toObject());
}

bool OnChatActivityChanged(Store& store, const Incoming& in) { return chats::TakeActivity(store, in.body); }

bool OnChatUnreadChanged(Store& store, const Incoming& in) { return chats::TakeUnread(store, in.body); }

bool OnChatPresenceChanged(Store& store, const Incoming& in) { return chats::TakePresence(store, in.body); }

bool OnChatSettingsChanged(Store& store, const Incoming& in) { return chats::TakeSettings(store, in.body); }

bool OnBackendStatus(Store& store, const Incoming& in) { return status::TakeBackendStatus(store, in.body); }

bool OnPeerSelfReach(Store& store, const Incoming& in) { return status::TakePeerSelfReach(store, in.body); }

bool OnPeerSelfProbed(Store&  , const Incoming&  ) {
    qCDebug(lcDispatch) << "peer_self_probed dropped; its push carries the same";
    return false;
}

bool OnNewCircuitClosed(Store&  , const Incoming& in) {
    qCDebug(lcDispatch) << "new_circuit_closed: tor closed" << in.body.value(QLatin1StringView("closed")).toInt()
                        << "circuit(s) to peer" << in.body.value(QLatin1StringView("peer_id")).toString();
    return false;
}

bool OnExternalReach(Store& store, const Incoming& in) { return status::TakeExternalReach(store, in.body); }

bool OnShownPeer(Store& store, const Incoming& in) {
    return status::TakeShownPeer(store, in.body.value(QLatin1StringView("peer_id")).toString());
}

bool IsPresenceState(const QString& state) {
    return state == QLatin1StringView("available") || state == QLatin1StringView("away") ||
           state == QLatin1StringView("busy");
}

bool OnSetPresence(Store& store, const Incoming& in) {
    const QString state = in.body.value(QLatin1StringView("state")).toString();
    if (!IsPresenceState(state)) {
        qCDebug(lcDispatch) << "own state" << state << ": not a state; dropped";
        return false;
    }
    if (!store.session.haomaConnected) {
        qCDebug(lcDispatch) << "own state" << state << ": haoma not connected; dropped";
        return false;
    }
    qCDebug(lcDispatch) << "own state:" << state;
    return Set(store.session.selfPresence, state);
}

bool OnChatDeleted(Store& store, const Incoming& in) {
    return chats::Delete(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

bool OnChatCleared(Store& store, const Incoming& in) {
    return chats::Clear(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

bool OnPeerDeleted(Store& store, const Incoming& in) {
    const QString peerId = in.body.value(QLatin1StringView("peer_id")).toString();
    bool changed = chats::DeletePeer(store, peerId);
    changed = contacts::ForgetPeer(store, peerId) || changed;
    return peers::Delete(store, peerId) || changed;
}

bool OnPeersListed(Store& store, const Incoming& in) {
    return peers::TakeList(store, in.body.value(QLatin1StringView("peers")).toArray());
}

bool OnPeerUpdated(Store& store, const Incoming& in) {
    return peers::TakeUpdated(store, in.body.value(QLatin1StringView("peer")).toObject());
}

bool OnPresenceChanged(Store& store, const Incoming& in) { return peers::TakePresence(store, in.body); }

bool OnPeerLastSeenChanged(Store& store, const Incoming& in) { return peers::TakeLastSeen(store, in.body); }

bool OnSelectChat(Store& store, const Incoming& in) {
    const QString left = store.timeline.openChat;
    bool changed = chats::Select(store, in.body.value(QLatin1StringView("chat_id")).toString());
    files::NewVisit(store);
    if (store.timeline.openChat != left) {
        changed = files::LeaveChat(store, left) || changed;
    }
    changed = contacts::ForgetOpening(store) || changed;
    return read_gate::LeaveBottom(store) || changed;
}

QString PeerIdArg(const Incoming& in) { return in.body.value(QLatin1StringView("peer_id")).toString(); }

bool OnOpenContactChat(Store& store, const Incoming& in) {
    const bool cleared = invites::ClearFresh(store, PeerIdArg(in));
    return contacts::OpenChat(store, PeerIdArg(in)) || cleared;
}

bool OnChatEnsured(Store& store, const Incoming& in) { return contacts::TakeEnsured(store, in.id, in.body); }

bool OnOpenContactPage(Store& store, const Incoming& in) {
    const bool cleared = invites::ClearFresh(store, PeerIdArg(in));
    return contacts::OpenPage(store, PeerIdArg(in)) || cleared;
}

bool OnPeerFingerprint(Store& store, const Incoming& in) { return contacts::TakeFingerprint(store, in.id, in.body); }

bool OnContactAnswer(Store& store, const Incoming& in) { return contacts::TakeAnswer(store, in.id, in.body); }

QString FingerprintArg(const Incoming& in) { return in.body.value(QLatin1StringView("fingerprint")).toString(); }

bool OnPair(Store& store, const Incoming& in) { return inherited::Pair(store, FingerprintArg(in), false, Now()); }

bool OnPairAnyway(Store& store, const Incoming& in) {
    return inherited::Pair(store, FingerprintArg(in), true, Now());
}

bool OnPairAll(Store& store, const Incoming&  ) { return inherited::PairAll(store, Now()); }

bool OnStopPairing(Store& store, const Incoming&  ) { return inherited::Stop(store); }

bool OnReadAgain(Store& store, const Incoming&  ) { return inherited::ReadAgain(store); }

bool OnSync(Store& store, const Incoming& in) {
    return inherited::SyncPressed(store, in.body.value(QLatin1StringView("full")).toBool());
}

bool OnInheritedListed(Store& store, const Incoming& in) { return inherited::TakeList(store, in.id, in.body, Now()); }

bool OnInheritedChanged(Store& store, const Incoming& in) { return inherited::TakePush(store, in.body, Now()); }

bool OnInvitationOffered(Store& store, const Incoming& in) {
    return inherited::TakeOffered(store, in.id, in.body, Now());
}

bool OnInvitationsListed(Store& store, const Incoming& in) {
    return inherited::TakeInvitations(store, in.id, in.body, Now());
}

bool OnDeviceSyncSent(Store& store, const Incoming& in) {
    return inherited::TakeSyncSent(store, in.id, in.body, Now());
}

bool OnDeviceSyncFinished(Store& store, const Incoming& in) {
    return inherited::TakeSyncFinished(store, in.body, Now());
}

bool OnPairingTimer(Store& store, const Incoming& in) {
    const QJsonValue now = in.body.value(QLatin1StringView("now"));
    const qint64 seconds = now.isDouble() ? now.toInteger() : Now();
    const bool joinEnded = invites::Tick(store, now.isDouble() ? seconds * 1000 : NowMs());
    const bool acceptEnded = invitations::Tick(store, seconds);
    return inherited::Tick(store, seconds) || joinEnded || acceptEnded;
}

bool OnAcceptInvitation(Store& store, const Incoming& in) {
    return invitations::Accept(store, in.body.value(QLatin1StringView("msg_id")).toString(), Now());
}

bool OnReadInvitationsAgain(Store& store, const Incoming&  ) { return invitations::ReadAgain(store); }

bool OnDismissAcceptOutcome(Store& store, const Incoming&  ) { return invitations::Dismiss(store); }

bool OnInvitationAccepted(Store& store, const Incoming& in) { return invitations::TakeAccepted(store, in.id); }

QString HandleIdArg(const Incoming& in) { return in.body.value(QLatin1StringView("handle_id")).toString(); }

bool OnAccept(Store& store, const Incoming&  ) { return invites::Accept(store, NowMs()); }

bool OnRenameInvite(Store& store, const Incoming& in) {
    return invites::Rename(store,
                           {.handleId = HandleIdArg(in), .alias = in.body.value(QLatin1StringView("alias")).toString()});
}

bool OnDismissInvite(Store& store, const Incoming& in) { return invites::Dismiss(store, HandleIdArg(in)); }

bool OnEditJoinWords(Store& store, const Incoming& in) {
    return invites::EditWords(store, in.body.value(QLatin1StringView("text")).toString());
}

bool OnPairOnionStarted(Store& store, const Incoming& in) { return invites::TakeStarted(store, in.body); }

bool OnPairOnionProbe(Store& store, const Incoming& in) { return invites::TakeProbe(store, in.body); }

bool OnPairOnionCompleted(Store& store, const Incoming& in) { return invites::TakeCompleted(store, in.body, Now()); }

bool OnPairOnionFailed(Store& store, const Incoming& in) { return invites::TakeFailed(store, in.body, Now()); }

bool OnPairOnionAccepted(Store& store, const Incoming& in) { return invites::TakeAccepted(store, in.id, in.body); }

bool OnPairOnionCancelled(Store& store, const Incoming& in) { return invites::TakeCancelled(store, in.id, Now()); }

QString TextArg(const Incoming& in, const char* key) { return in.body.value(QLatin1StringView(key)).toString(); }

bool OnLinkTab(Store& store, const Incoming& in) {
    return devicelink::SetTab(store, in.body.value(QLatin1StringView("join")).toBool());
}

bool OnLinkPins(Store& store, const Incoming& in) {
    return devicelink::EditPins(store, TextArg(in, "mine"), TextArg(in, "other"));
}

bool OnLinkWords(Store& store, const Incoming& in) { return devicelink::EditWords(store, TextArg(in, "text")); }

bool OnLinkInvite(Store& store, const Incoming&  ) {
    return devicelink::Start(store, LinkMode::Inviting, NowMs());
}

bool OnLinkJoin(Store& store, const Incoming&  ) { return devicelink::Start(store, LinkMode::Joining, NowMs()); }

bool OnLinkProceed(Store& store, const Incoming&  ) { return devicelink::Proceed(store, NowMs()); }

bool OnLinkCancel(Store& store, const Incoming&  ) { return devicelink::Cancel(store); }

bool OnLinkClose(Store& store, const Incoming&  ) { return devicelink::Close(store); }

bool OnLinkRetryPin(Store& store, const Incoming&  ) { return devicelink::RetryPin(store, NowMs()); }

bool OnLinkTimer(Store& store, const Incoming& in) {
    const QJsonValue now = in.body.value(QLatin1StringView("now"));
    const qint64 nowMs = now.isDouble() ? now.toInteger() : NowMs();
    const bool changed = devicelink::Tick(store, nowMs);
    return wipe::Tick(store, nowMs) || changed;
}

bool OnDeviceLinkStarted(Store& store, const Incoming& in) {
    return devicelink::TakeStarted(store, in.id, in.body);
}

bool OnDeviceLinkAccepted(Store& store, const Incoming& in) {
    return devicelink::TakeAccepted(store, in.id, in.body, NowMs());
}

bool OnDeviceLinkProbe(Store& store, const Incoming& in) { return devicelink::TakeProbe(store, in.body); }

bool OnDeviceLinkCompleted(Store& store, const Incoming& in) {
    return devicelink::TakeCompleted(store, in.body, NowMs());
}

bool OnDeviceLinkFailed(Store& store, const Incoming& in) { return devicelink::TakeFailed(store, in.body); }

bool OnDeviceLinksListed(Store& store, const Incoming& in) {
    return devicelink::TakeDevices(store, in.id, in.body, NowMs());
}

bool OnDestroyPinListed(Store& store, const Incoming& in) {
    return devicelink::TakeGuard(store, in.id, in.body, NowMs());
}

bool OnDestroyPinSet(Store& store, const Incoming& in) {
    return devicelink::TakePinSet(store, in.id, in.body, NowMs());
}

bool OnDestroyPinVerified(Store& store, const Incoming& in) {
    return devicelink::TakeVerified(store, in.id, in.body);
}

bool OnSetDestroyPin(Store& store, const Incoming&  ) { return devicelink::StartGuardOnly(store); }

bool OnVerifyDestroyPin(Store& store, const Incoming& in) {
    return devicelink::Verify(store, TextArg(in, "peer_id"), TextArg(in, "pin"));
}

bool OnUnlink(Store& store, const Incoming& in) { return devicelink::Unlink(store, TextArg(in, "peer_id")); }

bool OnDestroy(Store& store, const Incoming& in) {
    return devicelink::Destroy(store, TextArg(in, "peer_id"), TextArg(in, "pin"));
}

bool OnStopWaiting(Store& store, const Incoming&  ) { return devicelink::StopWaiting(store); }

bool OnDeviceUnlinked(Store& store, const Incoming& in) { return devicelink::TakeUnlinked(store, in.id, in.body); }

bool OnDestroyWaitingStopped(Store& store, const Incoming& in) {
    return devicelink::TakeWaitingStopped(store, in.id);
}

bool OnScrollToBottom(Store& store, const Incoming& in) {
    return read_gate::TakeBottom(store, in.body.value(QLatin1StringView("chat_id")).toString(), true);
}

bool OnScrollUp(Store& store, const Incoming& in) {
    return read_gate::TakeBottom(store, in.body.value(QLatin1StringView("chat_id")).toString(), false);
}

bool OnSwitchTab(Store& store, const Incoming& in) {
    const QString section = in.body.value(QLatin1StringView("section")).toString();
    return read_gate::TakeChatTab(store, section == ToQString(person_actions::kChatSection));
}

bool OnEditSetting(Store& store, const Incoming& in) { return settings_draft::Edit(store, in.body); }

bool OnResetSetting(Store& store, const Incoming& in) { return settings_draft::Reset(store, in.body); }

bool OnRevertSettings(Store& store, const Incoming&  ) { return settings_draft::Revert(store); }

bool OnSaveSettings(Store& store, const Incoming&  ) { return settings_draft::StartSave(store); }

bool OnWindowActive(Store& store, const Incoming&  ) { return read_gate::TakeWindowActive(store, true); }

bool OnWindowInactive(Store& store, const Incoming&  ) { return read_gate::TakeWindowActive(store, false); }

bool OnLoadOlder(Store& store, const Incoming& in) {
    return chats::AskOlder(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

bool OnOpenChatSearch(Store& store, const Incoming& in) {
    return chat_search::Open(store, in.body.value(QLatin1StringView("chat_id")).toString());
}

bool OnSearchChat(Store& store, const Incoming& in) {
    return chat_search::Run(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                                    .query = in.body.value(QLatin1StringView("query")).toString(),
                                    .delta = in.body.value(QLatin1StringView("delta")).toInt(1)});
}

bool OnCloseChatSearch(Store& store, const Incoming&  ) { return chat_search::Close(store); }

bool OnOpenReply(Store& store, const Incoming& in) {
    return chat_search::OpenReply(store, {.chatId = in.body.value(QLatin1StringView("chat_id")).toString(),
                                          .msgId = in.body.value(QLatin1StringView("msg_id")).toString()});
}

bool OnChatSearched(Store& store, const Incoming& in) { return chat_search::TakeReply(store, in.id, in.body); }

bool OnHaomaErrorReply(Store& store, const Incoming& in) {
    if (in.request == ToQString(wire::kSetNick) || in.request == ToQString(wire::kSetChatDefaults)) {
        return settings_draft::HaomaRefused(
            store,
            {.request = in.request, .id = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kChatSearch)) {
        return chat_search::Refused(store, in.id);
    }
    if (in.request == ToQString(wire::kStartCall) || in.request == ToQString(wire::kRespondCall)) {
        return calls::Refused(store, {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kCallControl)) {
        return calls::ControlRefused(store,
                                     {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kSendText)) {
        return send::Refused(store,
                             {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kSendEdit)) {
        return send::EditRefused(store,
                                 {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kGetPeerFingerprint)) {
        return contacts::FingerprintRefused(store, in.id);
    }
    if (in.request == ToQString(wire::kEnsureChat)) {
        return contacts::EnsureRefused(store, in.id);
    }
    if (in.request == ToQString(wire::kSetAlias) || in.request == ToQString(wire::kSetPeerVerified)) {
        return contacts::Refused(store, in.id, in.body.value(QLatin1StringView("code")).toString());
    }
    if (in.request == ToQString(wire::kInvitationOffer) || in.request == ToQString(wire::kListInheritedContacts) ||
        in.request == ToQString(wire::kInvitationsList) || in.request == ToQString(wire::kDeviceSync)) {
        return inherited::Refused(
            store, {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()}, Now());
    }
    if (in.request == ToQString(wire::kInvitationAccept)) {
        return invitations::Refused(
            store, {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kPairOnionInvite) || in.request == ToQString(wire::kPairOnionAccept) ||
        in.request == ToQString(wire::kPairOnionCancel)) {
        return invites::Refused(store, {.request = in.request,
                                        .requestId = in.id,
                                        .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kDeviceLinkOffer) || in.request == ToQString(wire::kDeviceLinkAccept) ||
        in.request == ToQString(wire::kSetDestroyPIN) || in.request == ToQString(wire::kGetDestroyPIN) ||
        in.request == ToQString(wire::kVerifyDestroyPIN) || in.request == ToQString(wire::kDeviceLinksList) ||
        in.request == ToQString(wire::kUnlinkDevice) || in.request == ToQString(wire::kStopDestroyWaiting)) {
        return devicelink::Refused(store,
                                   {.request = in.request,
                                    .requestId = in.id,
                                    .code = in.body.value(QLatin1StringView("code")).toString()},
                                   NowMs());
    }
    if (in.request == ToQString(wire::kSendFile)) {
        return files::SendRefused(store, {.request = in.request,
                                          .requestId = in.id,
                                          .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kOpenFile) || in.request == ToQString(wire::kSaveFile) ||
        in.request == ToQString(wire::kRetryFiles)) {
        return files::Refused(store, {.request = in.request,
                                      .requestId = in.id,
                                      .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kImageStream)) {
        return files::ImageRefused(store, in.id, in.body.value(QLatin1StringView("code")).toString());
    }
    if (in.request == ToQString(wire::kListFiles)) {
        return files::ListRefused(store, in.id, in.body.value(QLatin1StringView("code")).toString());
    }
    if (in.request == ToQString(wire::kWipeDevice)) {
        return wipe::Refused(store, {.requestId = in.id, .code = in.body.value(QLatin1StringView("code")).toString()});
    }
    if (in.request == ToQString(wire::kSendDelete)) {
        qCDebug(lcDispatch).noquote() << "send_delete" << in.id << "refused:"
                                      << in.body.value(QLatin1StringView("code")).toString();
        return false;
    }
    if (in.request == ToQString(wire::kSendReaction)) {
        qCDebug(lcDispatch).noquote() << "send_reaction" << in.id << "refused:"
                                      << in.body.value(QLatin1StringView("code")).toString();
        return false;
    }
    if (in.request == ToQString(wire::kPeerAction)) {
        qCDebug(lcDispatch).noquote() << "peer_action" << in.id << "refused:"
                                      << in.body.value(QLatin1StringView("code")).toString();
        return false;
    }
    if (in.request != ToQString(wire::kListTimeline) || !chats::PageRefused(store, in.id)) {
        return false;
    }
    chat_search::Chase(store);
    return true;
}

bool OnKeeperGone(Store& store, const Incoming&  ) {
    bool changed = Move(store, screens::Event::KeeperGone);
    changed = Set(store.session.keeperGone, true) || changed;
    changed = ForgetHaoma(store.session) || changed;
    changed = calls::Forget(store) || changed;
    changed = Set(store.lock.mode, QString()) || changed;
    changed = links::TakeLock(store) || changed;
    changed = clipboard::TakeLock(store) || changed;
    changed = settings_draft::KeeperGone(store) || changed;
    changed = wipe::KeeperGone(store) || changed;
    changed = panic_consent::End(store) || changed;
    changed = files::TakeLock(store, false) || changed;
    changed = status::ResetEnded(store, "keeper gone") || changed;
    changed = status::ExportEnded(store, "keeper gone") || changed;
    changed = status::NoticesTakeLock(store, true, false) || changed;
    return changed;
}

bool OnCheckPinReply(Store& store, const Incoming& in) {
    if (in.pinFor == PinCheckFor::Wipe) {
        return wipe::PinChecked(store, in.id, in.body.value(QLatin1StringView("match")).toBool());
    }
    if (in.pinFor == PinCheckFor::PanicConsent) {
        return panic_consent::PinChecked(store, in.id, in.body.value(QLatin1StringView("match")).toBool());
    }
    if (in.stale) {
        qCDebug(lcDispatch) << "check_pin id" << in.id << "no longer waited for; screen kept";
        return false;
    }
    const bool match = in.body.value(QLatin1StringView("match")).toBool();
    bool changed = Move(store, match ? screens::Event::PinMatch : screens::Event::PinMiss);
    if (match) {
        changed = Set(store.lock.refusedVerb, QString()) || changed;
        changed = Set(store.lock.refusedCode, QString()) || changed;
    }
    return changed;
}

bool OnIdle(Store& store, const Incoming&  ) { return Move(store, screens::Event::Idle); }

bool OnArmKeys(Store& store, const Incoming&  ) {
    if (store.lock.locksOut > 0) {
        qCDebug(lcDispatch) << "arm keys: a lock is out; not armed";
    }
    return Move(store, screens::Event::ArmKeys);
}

bool OnArmTimeout(Store& store, const Incoming&  ) { return Move(store, screens::Event::ArmTimeout); }

bool OnPassphraseTimeout(Store& store, const Incoming&  ) {
    return Move(store, screens::Event::PassphraseTimeout);
}

bool OnCloseWindow(Store& store, const Incoming&  ) { return Move(store, screens::Event::CloseWindow); }

bool OnSecondLaunch(Store& store, const Incoming&  ) { return Move(store, screens::Event::SecondLaunch); }

bool OnTripleEscape(Store& store, const Incoming&  ) { return Move(store, screens::Event::TripleEscape); }

bool OnSubmitUnlockPin(Store& store, const Incoming&  ) { return Move(store, screens::Event::SubmitPin); }

bool OnSubmitPassphrase(Store& store, const Incoming&  ) {
    return Move(store, screens::Event::SubmitPassphrase);
}

bool OnClosePassphrase(Store& store, const Incoming&  ) {
    return Move(store, screens::Event::ClosePassphrase);
}

bool OnFileQuit(Store& store, const Incoming&  ) { return Move(store, screens::Event::FileQuit); }

bool OnChooseTheme(Store& store, const Incoming& in) {
    return Set(store.settings.theme, in.body.value(QLatin1StringView("theme")).toString());
}

bool OnChangeZoom(Store& store, const Incoming& in) {
    const double zoom = in.body.value(QLatin1StringView("zoom")).toDouble();
    if (!(zoom >= SettingsPart::kMinZoom && zoom <= SettingsPart::kMaxZoom)) {
        qCDebug(lcDispatch) << "zoom outside" << SettingsPart::kMinZoom << "to" << SettingsPart::kMaxZoom
                            << "; zoom kept";
        return false;
    }
    return Set(store.settings.zoom, zoom);
}

bool OnChangeNoteWidth(Store& store, const Incoming& in) {
    const int width = in.body.value(QLatin1StringView("width")).toInt(-1);
    const auto& widths = SettingsPart::kNoteWidths;
    if (std::find(widths.begin(), widths.end(), width) == widths.end()) {
        qCDebug(lcDispatch) << "note width" << width << "not one of the presets; width kept";
        return false;
    }
    return Set(store.settings.noteMaxWidth, width);
}

bool OnChangeNoteFont(Store& store, const Incoming& in) {
    const QString font = in.body.value(QLatin1StringView("font")).toString().trimmed();
    if (font.size() > SettingsPart::kMaxNoteFontLength) {
        qCDebug(lcDispatch) << "note font of" << font.size() << "characters, over" << SettingsPart::kMaxNoteFontLength
                            << "; font kept";
        return false;
    }
    if (font.contains(QLatin1Char('"')) || font.contains(QLatin1Char('\\'))) {
        qCDebug(lcDispatch) << "note font with a quote or a backslash; font kept";
        return false;
    }
    return Set(store.settings.noteFont, font);
}

bool OnSetRevealOpenNote(Store& store, const Incoming& in) {
    return Set(store.settings.revealOpenNote, in.body.value(QLatin1StringView("reveal")).toBool(false));
}

bool OnSetRestoreTabs(Store& store, const Incoming& in) {
    return Set(store.settings.restoreTabs, in.body.value(QLatin1StringView("on")).toBool(false));
}

bool OnLocalSettingsRead(Store& store, const Incoming& in) {
    bool changed = false;
    if (in.body.contains(QLatin1StringView("theme"))) {
        changed = OnChooseTheme(store, in);
    }
    if (in.body.contains(QLatin1StringView("zoom"))) {
        changed = OnChangeZoom(store, in) || changed;
    }
    if (in.body.contains(QLatin1StringView("width"))) {
        changed = OnChangeNoteWidth(store, in) || changed;
    }
    if (in.body.contains(QLatin1StringView("font"))) {
        changed = OnChangeNoteFont(store, in) || changed;
    }
    if (in.body.contains(QLatin1StringView("reveal"))) {
        changed = OnSetRevealOpenNote(store, in) || changed;
    }
    if (in.body.contains(QLatin1StringView("restore"))) {
        changed = Set(store.settings.restoreTabs, in.body.value(QLatin1StringView("restore")).toBool(true)) ||
                  changed;
    }
    changed = Set(store.status.stateDir, in.body.value(QLatin1StringView("state_dir")).toString()) || changed;
    return changed;
}

constexpr QLatin1StringView kKeyKey{"key"};
constexpr QLatin1StringView kItemsKey{"items"};
constexpr QLatin1StringView kMovedKey{"moved"};
constexpr QLatin1StringView kFolderKey{"folder"};
constexpr QLatin1StringView kNameKey{"name"};
constexpr QLatin1StringView kToKey{"to"};
constexpr QLatin1StringView kSortByKey{"sortby"};
constexpr QLatin1StringView kOrderKey{"order"};

constexpr qint64 kSecondsPerDay = 86400;

QString NotesRoot() { return ToQString(disk::kNotesArea); }
QString TrashRoot() { return ToQString(disk::kTrashArea); }

QString RootOf(const NotesPart& notes, const QString& key) {
    QString at = key;
    for (qsizetype steps = 0; steps <= notes.items.size(); ++steps) {
        const auto item = notes.items.constFind(at);
        if (item == notes.items.cend()) {
            return {};
        }
        if (item->parent.isEmpty()) {
            return at;
        }
        at = item->parent;
    }
    return {};
}

bool InNotes(const NotesPart& notes, const QString& key) { return RootOf(notes, key) == NotesRoot(); }

bool InTrash(const NotesPart& notes, const QString& key) { return RootOf(notes, key) == TrashRoot(); }

QStringList ParentsOf(const NotesPart& notes, const QString& key) {
    QStringList parents;
    QString at = key;
    for (qsizetype steps = 0; steps <= notes.items.size(); ++steps) {
        const auto item = notes.items.constFind(at);
        if (item == notes.items.cend() || item->parent.isEmpty()) {
            break;
        }
        parents.append(item->parent);
        at = item->parent;
    }
    return parents;
}

const NoteItem* LiveItem(const NotesPart& notes, const QString& key) {
    const auto item = notes.items.constFind(key);
    if (item == notes.items.cend() || item->state == NoteState::Gone) {
        return nullptr;
    }
    return &*item;
}

bool IsNotesFolder(const NotesPart& notes, const QString& key) {
    const NoteItem* item = LiveItem(notes, key);
    return item != nullptr && item->kind == NoteKind::Folder && InNotes(notes, key);
}

bool IsOpenable(const NotesPart& notes, const QString& key) {
    const NoteItem* item = LiveItem(notes, key);
    return item != nullptr && item->kind != NoteKind::Folder && !item->container && item->opens &&
           InNotes(notes, key);
}

bool IsReadable(const NotesPart& notes, const QString& key) {
    const NoteItem* item = LiveItem(notes, key);
    return item != nullptr && item->kind != NoteKind::Folder && !item->container && item->opens &&
           (InNotes(notes, key) || InTrash(notes, key));
}

template <std::size_t N>
bool OneOf(const QString& value, const std::array<std::string_view, N>& words) {
    return std::ranges::any_of(words, [&value](std::string_view word) { return value == ToQString(word); });
}

NoteKind KindFromWord(const QString& word) {
    if (word == ToQString(disk::kKindNote)) {
        return NoteKind::Note;
    }
    if (word == ToQString(disk::kKindFolder)) {
        return NoteKind::Folder;
    }
    return NoteKind::Imported;
}

NoteState BaseState(NoteKind kind) { return kind == NoteKind::Imported ? NoteState::Imported : NoteState::Normal; }

std::optional<NoteItem> ItemFromJson(const QJsonValue& value) {
    const QJsonObject o = value.toObject();
    NoteItem item;
    item.key = o.value(kKeyKey).toString();
    if (item.key.isEmpty()) {
        return std::nullopt;
    }
    item.parent = o.value(QLatin1StringView("parent")).toString();
    item.trashed = o.value(QLatin1StringView("trashed")).toString();
    item.kind = KindFromWord(o.value(QLatin1StringView("kind")).toString());
    item.state = BaseState(item.kind);
    item.id = o.value(QLatin1StringView("id")).toString();
    item.title = o.value(QLatin1StringView("title")).toString();
    item.name = o.value(QLatin1StringView("name")).toString();
    item.created = o.value(QLatin1StringView("created")).toString();
    item.modified = o.value(QLatin1StringView("modified")).toString();
    item.size = o.value(QLatin1StringView("size")).toInteger();
    item.dir = o.value(QLatin1StringView("dir")).toBool();
    item.draft = o.value(QLatin1StringView("draft")).toBool();
    item.container = o.value(QLatin1StringView("container")).toBool();
    item.opens = o.value(QLatin1StringView("opens")).toBool(true);
    if (item.kind == NoteKind::Folder) {
        item.sortBy = o.value(QLatin1StringView("sortby")).toString();
        if (!OneOf(item.sortBy, disk::kSorts)) {
            item.sortBy = ToQString(disk::kSortModified);
        }
        item.order = o.value(QLatin1StringView("order")).toString();
        if (!OneOf(item.order, disk::kOrders)) {
            item.order = ToQString(disk::kOrderDesc);
        }
    }
    return item;
}

QList<NoteMove> TakeItems(NotesPart& notes, const QJsonArray& list, bool markGone) {
    QMap<QString, NoteItem> next;
    for (const QJsonValue& value : list) {
        std::optional<NoteItem> item = ItemFromJson(value);
        if (!item) {
            qCDebug(lcDispatch) << "notes item with no key; skipped";
            continue;
        }
        const auto old = notes.items.constFind(item->key);
        if (old != notes.items.cend() && old->state == NoteState::Gone) {
            qCDebug(lcDispatch).noquote() << "notes item" << item->key << "is back";
        }
        next.insert(item->key, *item);
    }
    QHash<QString, QStringList> newKeysById;
    for (const NoteItem& item : std::as_const(next)) {
        if (!item.id.isEmpty() && !notes.items.contains(item.key)) {
            newKeysById[item.id].append(item.key);
        }
    }
    QHash<QString, int> missingById;
    for (const NoteItem& old : std::as_const(notes.items)) {
        if (!next.contains(old.key) && old.state != NoteState::Gone && !old.id.isEmpty()) {
            ++missingById[old.id];
        }
    }
    QList<NoteMove> moves;
    for (const NoteItem& old : std::as_const(notes.items)) {
        if (next.contains(old.key)) {
            continue;
        }
        const QStringList newKeys = newKeysById.value(old.id);
        if (old.state == NoteState::Gone) {
            next.insert(old.key, old);
        } else if (!markGone) {
            qCDebug(lcDispatch).noquote() << "notes item" << old.key << ": moved or removed by the backend";
        } else if (!old.id.isEmpty() && newKeys.size() == 1 && missingById.value(old.id) == 1) {
            qCDebug(lcDispatch).noquote() << "notes item" << old.key << ": id" << old.id << "moved by hand to"
                                          << newKeys.front();
            moves.append(NoteMove{old.key, newKeys.front()});
        } else {
            qCDebug(lcDispatch).noquote() << "notes item" << old.key << ": gone; its id is in" << newKeys.size()
                                          << "new keys";
            NoteItem gone = old;
            gone.state = NoteState::Gone;
            next.insert(gone.key, gone);
        }
    }
    notes.items = std::move(next);
    return moves;
}

QList<NoteMove> MovesOf(const QJsonObject& body) {
    QList<NoteMove> moves;
    for (const QJsonValue& value : body.value(kMovedKey).toArray()) {
        const QJsonObject move = value.toObject();
        const QString from = move.value(QLatin1StringView("from")).toString();
        const QString to = move.value(QLatin1StringView("to")).toString();
        if (from.isEmpty() || to.isEmpty()) {
            qCDebug(lcDispatch) << "a move with no from or to; skipped";
            continue;
        }
        moves.append(NoteMove{from, to});
    }
    return moves;
}

void CloseNote(NotesPart& notes, const QString& key);

bool FollowMoves(NotesPart& notes, const QList<NoteMove>& moves) {
    if (moves.isEmpty()) {
        return false;
    }
    QHash<QString, QString> to;
    for (const NoteMove& move : moves) {
        to.insert(move.from, move.to);
    }
    bool closed = false;
    for (const NoteMove& move : moves) {
        if (notes.openNotes.contains(move.to) && !to.contains(move.to)) {
            qCDebug(lcDispatch).noquote() << "open note" << move.to << ": a moved note takes its key";
            CloseNote(notes, move.to);
            closed = true;
        }
    }
    QMap<QString, OpenNote> open;
    QList<QString> order;
    for (const QString& from : std::as_const(notes.openOrder)) {
        const QString key = to.value(from, from);
        if (key != from) {
            qCDebug(lcDispatch).noquote() << "open note moved:" << from << "->" << key;
        }
        if (!open.contains(key)) {
            open.insert(key, notes.openNotes.value(from));
            order.append(key);
        }
    }
    bool changed = Set(notes.openNotes, open) || closed;
    changed = Set(notes.openOrder, order) || changed;
    changed = Set(notes.active, to.value(notes.active, notes.active)) || changed;
    QSet<QString> fresh;
    for (const QString& key : std::as_const(notes.fresh)) {
        fresh.insert(to.value(key, key));
    }
    changed = Set(notes.fresh, fresh) || changed;
    return changed;
}

void CloseNote(NotesPart& notes, const QString& key) {
    const auto found = notes.openNotes.find(key);
    if (found == notes.openNotes.end()) {
        return;
    }
    notes.openNotes.erase(found);
    const qsizetype at = notes.openOrder.indexOf(key);
    if (at >= 0) {
        notes.openOrder.removeAt(at);
    }
    if (notes.active != key) {
        qCDebug(lcDispatch).noquote() << "open note" << key << "closed; the active note stays";
        return;
    }
    if (at >= 0 && at < notes.openOrder.size()) {
        notes.active = notes.openOrder.at(at);
    } else if (!notes.openOrder.isEmpty()) {
        notes.active = notes.openOrder.last();
    } else {
        notes.active.clear();
    }
    qCDebug(lcDispatch).noquote() << "open note" << key << "closed; active:"
                                  << (notes.active.isEmpty() ? QStringLiteral("none") : notes.active);
}

bool CloseRemoved(NotesPart& notes, const QMap<QString, NoteItem>& before) {
    QStringList removed;
    for (auto it = notes.openNotes.cbegin(); it != notes.openNotes.cend(); ++it) {
        if (!notes.items.contains(it.key()) && before.contains(it.key())) {
            removed.append(it.key());
        }
    }
    for (const QString& key : removed) {
        qCDebug(lcDispatch).noquote() << "open note" << key << "is no longer an item";
        CloseNote(notes, key);
    }
    return !removed.isEmpty();
}

bool CloseMovedToTrash(NotesPart& notes, const QList<NoteMove>& moves) {
    QStringList trashed;
    for (const NoteMove& move : moves) {
        if (InTrash(notes, move.to) && notes.openNotes.contains(move.to)) {
            trashed.append(move.to);
        }
    }
    for (const QString& key : trashed) {
        qCDebug(lcDispatch).noquote() << "open note" << key << "trashed by the app; closed";
        CloseNote(notes, key);
    }
    return !trashed.isEmpty();
}

std::optional<QDateTime> TimeOf(const QString& word) {
    constexpr qsizetype kDateSize = 8;
    constexpr qsizetype kTimeWordSize = 15;
    if (word.size() != kTimeWordSize || word.at(kDateSize) != QLatin1Char('-')) {
        return std::nullopt;
    }
    const QDate date = QDate::fromString(word.left(kDateSize), QStringLiteral("yyyyMMdd"));
    const QTime time = QTime::fromString(word.mid(kDateSize + 1), QStringLiteral("HHmmss"));
    if (!date.isValid() || !time.isValid()) {
        return std::nullopt;
    }
    return QDateTime(date, time, QTimeZone::UTC);
}

QString AgeTimeOf(const NotesPart& notes, const NoteItem& item) {
    if (!item.trashed.isEmpty()) {
        return item.trashed;
    }
    QString at = item.parent;
    for (qsizetype steps = 0; steps <= notes.items.size(); ++steps) {
        const auto folder = notes.items.constFind(at);
        if (folder == notes.items.cend() || folder->parent.isEmpty()) {
            break;
        }
        if (!folder->trashed.isEmpty()) {
            return folder->trashed;
        }
        at = folder->parent;
    }
    return item.modified;
}

bool TrashIsOld(const NotesPart& notes) {
    if (notes.trashTtlDays <= 0 || notes.items.isEmpty()) {
        return false;
    }
    const std::optional<QDateTime> now = TimeOf(notes.trashNow);
    if (!now) {
        return false;
    }
    const qint64 limit = qint64{notes.trashTtlDays} * kSecondsPerDay;
    return std::ranges::any_of(notes.items, [&](const NoteItem& item) {
        if (item.state == NoteState::Gone || item.parent.isEmpty() || !InTrash(notes, item.key)) {
            return false;
        }
        const std::optional<QDateTime> time = TimeOf(AgeTimeOf(notes, item));
        return time && time->secsTo(*now) > limit;
    });
}

bool AfterItems(NotesPart& notes, const QMap<QString, NoteItem>& before, const QList<NoteMove>& moves) {
    bool changed = FollowMoves(notes, moves);
    if (notes.items != before) {
        ++notes.treeRev;
        qCDebug(lcDispatch) << "notes tree-rev" << notes.treeRev;
        notes.moved = moves;
        changed = true;
        CloseRemoved(notes, before);
    }
    const bool old = TrashIsOld(notes);
    if (old != notes.trashOld) {
        qCDebug(lcDispatch) << "trash old:" << (old ? "yes" : "no");
        notes.trashOld = old;
        changed = true;
    }
    return changed;
}

bool TakeGarbage(NotesPart& notes, const QJsonObject& counts) {
    QMap<QString, qint64> next;
    for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
        next.insert(it.key(), it.value().toInteger());
    }
    if (next == notes.garbage) {
        return false;
    }
    for (auto it = next.constBegin(); it != next.constEnd(); ++it) {
        qCDebug(lcDispatch).noquote() << "garbage found:" << it.key() << it.value();
    }
    notes.garbage = std::move(next);
    return true;
}

bool OnNotesStart(Store& store, const Incoming&  ) {
    NotesPart& notes = store.coverNotes;
    if (notes.running) {
        qCDebug(lcDispatch) << "the cover's notes run already";
        return false;
    }
    const std::uint64_t treeRev = notes.treeRev;
    notes = NotesPart{};
    notes.treeRev = treeRev;
    notes.running = true;
    return true;
}

bool OnNewNote(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QString key = in.body.value(kKeyKey).toString();
    if (!notes.running || key.isEmpty()) {
        qCDebug(lcDispatch) << "new_note: no key; nothing opens";
        return false;
    }
    OpenNote open;
    open.newId = in.body.value(QLatin1StringView("id")).toString();
    open.isNewNote = true;
    notes.openNotes.insert(key, open);
    notes.openOrder.append(key);
    notes.active = key;
    qCDebug(lcDispatch).noquote() << "new note" << key << "open, loading and active";
    return true;
}

bool OnDuplicate(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QString original = in.body.value(kKeyKey).toString();
    const QString key = in.body.value(kToKey).toString();
    if (!notes.running || key.isEmpty()) {
        qCDebug(lcDispatch).noquote() << "duplicate" << original << ": no key for the copy; nothing opens";
        return false;
    }
    OpenNote open;
    open.newId = in.body.value(QLatin1StringView("id")).toString();
    notes.openNotes.insert(key, open);
    const qsizetype at = notes.openOrder.indexOf(original);
    if (at >= 0) {
        notes.openOrder.insert(at + 1, key);
    } else {
        notes.openOrder.append(key);
    }
    notes.active = key;
    qCDebug(lcDispatch).noquote() << "duplicate" << original << "->" << key << ": open, loading and active";
    return true;
}

bool OnEditNote(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QString key = in.body.value(kKeyKey).toString();
    if (!notes.running) {
        qCDebug(lcDispatch) << "edit_note: the cover's notes do not run";
        return false;
    }
    if (notes.openNotes.contains(key)) {
        qCDebug(lcDispatch).noquote() << "edit_note" << key << ": open already; made active";
        return Set(notes.active, key);
    }
    if (!IsOpenable(notes, key)) {
        qCDebug(lcDispatch).noquote() << "edit_note" << key << ": no note among the notes; nothing opens";
        return false;
    }
    if (notes.fresh.remove(key) > 0) {
        qCDebug(lcDispatch).noquote() << "note" << key << "leaves fresh: opened from the tree";
    }
    notes.openNotes.insert(key, OpenNote{});
    notes.openOrder.append(key);
    notes.active = key;
    qCDebug(lcDispatch).noquote() << "edit_note" << key << ": open, loading and active";
    return true;
}

bool OnCloseNote(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QString key = in.body.value(kKeyKey).toString();
    const auto open = notes.openNotes.constFind(key);
    if (open == notes.openNotes.cend()) {
        qCDebug(lcDispatch).noquote() << "close_note" << key << ": not open";
        return false;
    }
    if (!open->loadingId.isEmpty()) {
        qCDebug(lcDispatch) << "open_note id" << open->loadingId << ": its note closed; stale";
    }
    CloseNote(notes, key);
    return true;
}

bool OnNotesTrashAge(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    if (!notes.running) {
        qCDebug(lcDispatch) << "notes_trash_age: the cover's notes do not run; not kept";
        return false;
    }
    const QJsonValue ttl = in.body.value(QLatin1StringView("ttl_days"));
    int days = 0;
    if (ttl.isDouble() && ttl.toDouble() >= 1.0) {
        days = ttl.toDouble() >= disk::kTrashTtlDaysMax ? disk::kTrashTtlDaysMax : static_cast<int>(ttl.toDouble());
    }
    bool changed = Set(notes.trashTtlDays, days);
    changed = Set(notes.trashNow, in.body.value(QLatin1StringView("now")).toString()) || changed;
    const bool old = TrashIsOld(notes);
    changed = Set(notes.trashOld, old) || changed;
    const auto inTrash = std::ranges::count_if(notes.items, [&](const NoteItem& item) {
        return !item.parent.isEmpty() && item.state != NoteState::Gone && InTrash(notes, item.key);
    });
    qCDebug(lcDispatch) << "notes_trash_age: ttl" << days << "days;" << inTrash << "items in the trash; old:"
                        << (old ? "yes" : "no");
    return changed;
}

bool OnRemoveGone(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QString key = in.body.value(kKeyKey).toString();
    const auto item = notes.items.constFind(key);
    if (item == notes.items.cend() || item->state != NoteState::Gone) {
        qCDebug(lcDispatch).noquote() << "remove_gone" << key << ": no gone item; nothing removed";
        return false;
    }
    QStringList removed{key};
    for (const NoteItem& below : std::as_const(notes.items)) {
        if (below.state == NoteState::Gone && ParentsOf(notes, below.key).contains(key)) {
            removed.append(below.key);
        }
    }
    const QMap<QString, NoteItem> before = notes.items;
    for (const QString& gone : removed) {
        notes.items.remove(gone);
    }
    qCDebug(lcDispatch).noquote() << "remove_gone" << key << ":" << removed.size() << "gone items removed";
    return AfterItems(notes, before, {});
}

QString LoadingKey(const NotesPart& notes, const QString& id) {
    for (auto it = notes.openNotes.cbegin(); it != notes.openNotes.cend(); ++it) {
        if (it->loadingId == id) {
            return it.key();
        }
    }
    return {};
}

bool TakeOpen(NotesPart& notes, const Incoming& in) {
    if (in.stale) {
        qCDebug(lcDispatch) << "open_note id" << in.id << ": its note was closed; opens nothing";
        return false;
    }
    const QString key = LoadingKey(notes, in.id);
    OpenNote& open = notes.openNotes[key];
    open.loading = false;
    open.loadingId.clear();
    open.readOnly = in.body.value(QLatin1StringView("read_only")).toBool();
    open.reason = open.readOnly ? in.body.value(QLatin1StringView("reason")).toString() : QString();
    if (open.readOnly) {
        qCDebug(lcDispatch).noquote()
            << "open_note id" << in.id << ":" << key << "read-only, reason" << open.reason;
    }
    if (open.isNewNote) {
        if (!notes.fresh.contains(key)) {
            notes.fresh.insert(key);
            qCDebug(lcDispatch).noquote() << "new note" << key << "joins fresh";
        }
        open.isNewNote = false;
    }
    return true;
}

bool RefuseOpen(NotesPart& notes, const Incoming& in, const QString& code) {
    if (in.stale) {
        qCDebug(lcDispatch) << "refused open_note id" << in.id << "no longer waited for; code not kept";
        return false;
    }
    const QString key = LoadingKey(notes, in.id);
    if (key != in.requestKey && code == ToQString(disk::kCodeNotFound)) {
        if (InNotes(notes, key)) {
            qCDebug(lcDispatch).noquote() << "refused open_note id" << in.id << "for" << in.requestKey
                                          << ": the note moved to" << key << "; it stays loading";
            notes.openNotes[key].loadingId.clear();
            return true;
        }
        if (in.reload) {
            qCDebug(lcDispatch).noquote() << "refused reload id" << in.id << "for" << in.requestKey
                                          << ": moved to" << key << ", where no note opens; stays open; code kept";
            notes.openNotes[key].loadingId.clear();
            notes.diskError = code;
            notes.refusedRequest = in.request;
            ++notes.refusedCount;
            return true;
        }
        qCDebug(lcDispatch).noquote() << "refused open_note id" << in.id << "for" << in.requestKey
                                      << ": the note moved to" << key << ", where no note opens; it closes";
        CloseNote(notes, key);
        return true;
    }
    if (in.reload) {
        qCDebug(lcDispatch).noquote() << "refused reload id" << in.id << "for" << key
                                      << ": the note stays open; code kept";
        notes.openNotes[key].loadingId.clear();
        notes.diskError = code;
        notes.refusedRequest = in.request;
        ++notes.refusedCount;
        return true;
    }
    CloseNote(notes, key);
    notes.diskError = code;
    notes.refusedRequest = in.request;
    ++notes.refusedCount;
    return true;
}

bool CountDiskChanges(NotesPart& notes, const QMap<QString, NoteItem>& before, const QSet<QString>& edited,
                      bool countComeBack) {
    bool rose = false;
    for (auto it = notes.openNotes.begin(); it != notes.openNotes.end(); ++it) {
        if (it->loading) {
            continue;
        }
        const QString& key = it.key();
        const auto wasBefore = before.constFind(key);
        const auto isNow = notes.items.constFind(key);
        const bool cameBack = countComeBack && wasBefore != before.cend() && wasBefore->state == NoteState::Gone &&
                              isNow != notes.items.cend() && isNow->state != NoteState::Gone;
        if (edited.contains(key) || cameBack) {
            ++it->diskChanges;
            rose = true;
            qCDebug(lcDispatch).noquote() << "note" << key << "changed outside the app; diskChanges"
                                          << it->diskChanges;
        }
    }
    return rose;
}

QSet<QString> EditedKeys(const QJsonObject& body) {
    QSet<QString> keys;
    for (const QJsonValue& value : body.value(QLatin1StringView("edited")).toArray()) {
        keys.insert(value.toString());
    }
    return keys;
}

bool OnDiskOk(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QMap<QString, NoteItem> before = notes.items;
    bool changed = !in.stale && Set(notes.diskError, QString());
    changed = (!in.stale && Set(notes.refusedRequest, QString())) || changed;
    QList<NoteMove> moves = MovesOf(in.body);
    const QJsonValue items = in.body.value(kItemsKey);
    if (in.request == ToQString(disk::kScan)) {
        changed = Set(notes.scanned, true) || changed;
        if (!in.body.value(QLatin1StringView("changed")).toBool()) {
            return changed;
        }
        moves = TakeItems(notes, items.toArray(), true);
        changed = TakeGarbage(notes, in.body.value(QLatin1StringView("garbage")).toObject()) || changed;
        changed = CountDiskChanges(notes, before, EditedKeys(in.body), true) || changed;
    } else if (items.isArray()) {
        TakeItems(notes, items.toArray(), false);
    }
    if (in.request == ToQString(disk::kOpenNote)) {
        changed = TakeOpen(notes, in) || changed;
    }
    if (in.request == ToQString(disk::kSaveNote) && notes.fresh.remove(in.requestKey) > 0) {
        qCDebug(lcDispatch).noquote() << "note" << in.requestKey << "leaves fresh: it was saved";
        changed = true;
    }
    changed = AfterItems(notes, before, moves) || changed;
    if (in.request == ToQString(disk::kTrash)) {
        changed = CloseMovedToTrash(notes, moves) || changed;
    }
    return changed;
}

bool OnReadNoteReply(Store&  , const Incoming&  ) { return false; }

bool OnSearchNotesReply(Store&  , const Incoming&  ) { return false; }

bool OnFindAttachmentReply(Store&  , const Incoming&  ) { return false; }

bool OnDeleteNewReply(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QMap<QString, NoteItem> before = notes.items;
    bool changed = !in.stale && Set(notes.diskError, QString());
    changed = (!in.stale && Set(notes.refusedRequest, QString())) || changed;
    QList<NoteMove> moves;
    const QJsonValue items = in.body.value(kItemsKey);
    if (items.isArray()) {
        moves = MovesOf(in.body);
        TakeItems(notes, items.toArray(), false);
    } else {
        qCDebug(lcDispatch).noquote() << "delete_new" << in.requestKey << ": the disk side kept it; no items";
    }
    const bool left = notes.fresh.remove(in.requestKey) > 0;
    if (left) {
        qCDebug(lcDispatch).noquote() << "note" << in.requestKey << "leaves fresh";
    }
    return AfterItems(notes, before, moves) || changed || left;
}

bool OnDiskError(Store& store, const Incoming& in) {
    NotesPart& notes = store.coverNotes;
    const QString code = in.body.value(QLatin1StringView("error")).toString();
    qCDebug(lcDispatch) << "disk refused" << in.request << "id" << in.id << "code" << code;
    const QMap<QString, NoteItem> before = notes.items;
    QList<NoteMove> moves;
    const QJsonValue items = in.body.value(kItemsKey);
    if (items.isArray()) {
        qCDebug(lcDispatch) << "disk refused" << in.request << "id" << in.id << "after a part of the work; tree taken";
        TakeItems(notes, items.toArray(), false);
        moves = MovesOf(in.body);
    }
    bool changed = false;
    if (in.request == ToQString(disk::kOpenNote)) {
        changed = RefuseOpen(notes, in, code);
    } else if (in.request == ToQString(disk::kReadNote)) {
        qCDebug(lcDispatch) << "read_note" << in.id << "refused; nothing in the store changes";
    } else if (in.request == ToQString(disk::kSearchNotes)) {
        qCDebug(lcDispatch) << "search_notes" << in.id << "refused; nothing in the store changes";
    } else if (in.request == ToQString(disk::kAttachFile)) {
        qCDebug(lcDispatch) << "attach_file" << in.id << "refused; nothing in the store changes";
    } else if (in.request == ToQString(disk::kFindAttachment)) {
        qCDebug(lcDispatch) << "find_attachment" << in.id << "refused; nothing in the store changes";
    } else {
        const bool makes = in.request == ToQString(disk::kCreateNote) || in.request == ToQString(disk::kDuplicate);
        if (makes && notes.openNotes.contains(in.requestKey)) {
            qCDebug(lcDispatch).noquote() << in.request << in.requestKey << "refused; the new tab closes";
            CloseNote(notes, in.requestKey);
        }
        if (in.request == ToQString(disk::kDeleteNew) && notes.fresh.remove(in.requestKey) > 0) {
            qCDebug(lcDispatch).noquote() << "note" << in.requestKey << "leaves fresh: delete_new refused";
        }
        notes.diskError = code;
        notes.refusedRequest = in.request;
        ++notes.refusedCount;
        changed = true;
    }
    changed = AfterItems(notes, before, moves) || changed;
    if (in.request == ToQString(disk::kTrash)) {
        changed = CloseMovedToTrash(notes, moves) || changed;
    }
    return changed;
}

struct HandlerEntry {
    Source source;
    Kind kind;
    std::string_view name;
    Handler handle;
};

constexpr auto kHandlers = std::to_array<HandlerEntry>({
    {Source::Haoma, Kind::Reply, wire::kWelcome, OnWelcome},
    {Source::Haoma, Kind::Push, wire::kNick, OnNick},
    {Source::Haoma, Kind::Reply, wire::kNick, OnNickReply},
    {Source::Haoma, Kind::Push, wire::kChatFontScale, OnChatFontScale},
    {Source::Haoma, Kind::Push, wire::kChatDefaultsChanged, OnChatDefaults},
    {Source::Haoma, Kind::Reply, wire::kChatDefaultsChanged, OnChatDefaultsReply},
    {Source::Haoma, Kind::Push, wire::kDestroyDevice, OnDestroyDevice},
    {Source::Haoma, Kind::Push, wire::kTimelineEvent, OnTimelineEvent},
    {Source::Haoma, Kind::Push, wire::kDeliveryStatus, OnDeliveryStatus},
    {Source::Haoma, Kind::Push, wire::kTimelineEventDeleted, OnTimelineEventDeleted},
    {Source::Haoma, Kind::Reply, wire::kTimelinePage, OnTimelinePage},
    {Source::Haoma, Kind::Reply, wire::kChatSearched, OnChatSearched},
    {Source::Haoma, Kind::Reply, wire::kTextSent, OnTextSent},
    {Source::Haoma, Kind::Reply, wire::kEditSent, OnEditSent},
    {Source::Haoma, Kind::Reply, wire::kFileOpenReady, OnFileOpenReady},
    {Source::Haoma, Kind::Reply, wire::kFileSaved, OnFileSaved},
    {Source::Haoma, Kind::Reply, wire::kRetryFilesResponse, OnRetryFilesResult},
    {Source::Haoma, Kind::Reply, wire::kImageStreamReady, OnImageStreamReady},
    {Source::Haoma, Kind::Reply, wire::kFileSent, OnFileSent},
    {Source::Person, Kind::Action, person_actions::kSendFile, OnSendFile},
    {Source::Person, Kind::Action, person_actions::kViewFiles, OnViewFiles},
    {Source::Haoma, Kind::Reply, wire::kFilesList, OnFilesList},
    {Source::Person, Kind::Action, person_actions::kTimelineInView, OnTimelineInView},
    {Source::Person, Kind::Action, person_actions::kViewImage, OnViewImage},
    {Source::Person, Kind::Action, person_actions::kCloseImage, OnCloseImage},
    {Source::Person, Kind::Action, person_actions::kCopyImage, OnCopyImage},
    {Source::Person, Kind::Action, person_actions::kCall, dispatcher_calls::OnCall},
    {Source::Haoma, Kind::Reply, wire::kCallStarted, dispatcher_calls::OnCallStarted},
    {Source::Haoma, Kind::Reply, wire::kCallResponded, dispatcher_calls::OnCallResponded},
    {Source::Haoma, Kind::Push, wire::kCallStateChanged, dispatcher_calls::OnCallStateChanged},
    {Source::Haoma, Kind::Reply, wire::kCallControlled, dispatcher_calls::OnCallControlled},
    {Source::Haoma, Kind::Push, wire::kCallStreamEvent, dispatcher_calls::OnCallStreamEvent},
    {Source::Haoma, Kind::Push, wire::kCallStreamRawTransport, dispatcher_calls::OnCallStreamRawTransport},
    {Source::Haoma, Kind::Push, wire::kCallClockSample, dispatcher_calls::OnCallClockSample},
    {Source::System, Kind::Action, system_events::kCallWatchTick, dispatcher_calls::OnCallWatchTick},
    {Source::System, Kind::Action, system_events::kAudioDevices, dispatcher_calls::OnAudioDevices},
    {Source::Person, Kind::Action, person_actions::kRoute, dispatcher_calls::OnRoute},
    {Source::Person, Kind::Action, person_actions::kAudioVolume, dispatcher_calls::OnAudioVolume},
    {Source::Person, Kind::Action, person_actions::kSoundLevels, dispatcher_calls::OnSoundLevels},
    {Source::Person, Kind::Action, person_actions::kSilence, dispatcher_calls::OnSilence},
    {Source::Haoma, Kind::Reply, wire::kError, OnHaomaErrorReply},
    {Source::Haoma, Kind::Reply, wire::kChatsListed, OnChatsListed},
    {Source::Haoma, Kind::Push, wire::kChatUpdated, OnChatUpdated},
    {Source::Haoma, Kind::Push, wire::kChatActivityChanged, OnChatActivityChanged},
    {Source::Haoma, Kind::Push, wire::kChatUnreadChanged, OnChatUnreadChanged},
    {Source::Haoma, Kind::Push, wire::kChatPresenceChanged, OnChatPresenceChanged},
    {Source::Haoma, Kind::Push, wire::kChatSettings, OnChatSettingsChanged},
    {Source::Haoma, Kind::Push, wire::kBackendStatus, OnBackendStatus},
    {Source::Haoma, Kind::Push, wire::kPeerSelfReachChanged, OnPeerSelfReach},
    {Source::Haoma, Kind::Reply, wire::kPeerSelfProbed, OnPeerSelfProbed},
    {Source::Haoma, Kind::Reply, wire::kNewCircuitClosed, OnNewCircuitClosed},
    {Source::Haoma, Kind::Push, wire::kExternalReachChanged, OnExternalReach},
    {Source::Person, Kind::Action, person_actions::kSetPresence, OnSetPresence},
    {Source::Haoma, Kind::Push, wire::kChatDeleted, OnChatDeleted},
    {Source::Haoma, Kind::Push, wire::kChatCleared, OnChatCleared},
    {Source::Haoma, Kind::Push, wire::kPeerDeleted, OnPeerDeleted},
    {Source::Haoma, Kind::Reply, wire::kPeersListed, OnPeersListed},
    {Source::Haoma, Kind::Push, wire::kPeerUpdated, OnPeerUpdated},
    {Source::Haoma, Kind::Push, wire::kPresenceChanged, OnPresenceChanged},
    {Source::Haoma, Kind::Push, wire::kPeerLastSeenChanged, OnPeerLastSeenChanged},
    {Source::Person, Kind::Action, person_actions::kSelectChat, OnSelectChat},
    {Source::Person, Kind::Action, person_actions::kCancelOpen, OnCancelOpen},
    {Source::Person, Kind::Action, person_actions::kOpenContactChat, OnOpenContactChat},
    {Source::Haoma, Kind::Reply, wire::kChatEnsured, OnChatEnsured},
    {Source::Person, Kind::Action, person_actions::kOpenContactPage, OnOpenContactPage},
    {Source::Person, Kind::Action, person_actions::kShownPeer, OnShownPeer},
    {Source::Haoma, Kind::Reply, wire::kPeerFingerprint, OnPeerFingerprint},
    {Source::Haoma, Kind::Reply, wire::kAliasUpdated, OnContactAnswer},
    {Source::Haoma, Kind::Reply, wire::kPeerVerified, OnContactAnswer},
    {Source::Person, Kind::Action, person_actions::kPair, OnPair},
    {Source::Person, Kind::Action, person_actions::kPairAnyway, OnPairAnyway},
    {Source::Person, Kind::Action, person_actions::kPairAll, OnPairAll},
    {Source::Person, Kind::Action, person_actions::kStop, OnStopPairing},
    {Source::Person, Kind::Action, person_actions::kReadAgain, OnReadAgain},
    {Source::Person, Kind::Action, person_actions::kSync, OnSync},
    {Source::Haoma, Kind::Reply, wire::kInheritedContactsListed, OnInheritedListed},
    {Source::Haoma, Kind::Push, wire::kInheritedContactsChanged, OnInheritedChanged},
    {Source::Haoma, Kind::Reply, wire::kInvitationOffered, OnInvitationOffered},
    {Source::Haoma, Kind::Reply, wire::kInvitationsListed, OnInvitationsListed},
    {Source::Haoma, Kind::Reply, wire::kDeviceSyncSent, OnDeviceSyncSent},
    {Source::Haoma, Kind::Push, wire::kDeviceSyncFinished, OnDeviceSyncFinished},
    {Source::System, Kind::Action, system_events::kPairingTimer, OnPairingTimer},
    {Source::Person, Kind::Action, person_actions::kAcceptInvitation, OnAcceptInvitation},
    {Source::Person, Kind::Action, person_actions::kReadInvitationsAgain, OnReadInvitationsAgain},
    {Source::Person, Kind::Action, person_actions::kDismissAcceptOutcome, OnDismissAcceptOutcome},
    {Source::Haoma, Kind::Reply, wire::kInvitationAccepted, OnInvitationAccepted},
    {Source::Person, Kind::Action, person_actions::kAccept, OnAccept},
    {Source::Person, Kind::Action, person_actions::kRenameInvite, OnRenameInvite},
    {Source::Person, Kind::Action, person_actions::kDismissInvite, OnDismissInvite},
    {Source::Person, Kind::Action, person_actions::kEditJoinWords, OnEditJoinWords},
    {Source::Haoma, Kind::Reply, wire::kPairOnionStarted, OnPairOnionStarted},
    {Source::Haoma, Kind::Push, wire::kPairOnionProbe, OnPairOnionProbe},
    {Source::Haoma, Kind::Push, wire::kPairOnionCompleted, OnPairOnionCompleted},
    {Source::Haoma, Kind::Push, wire::kPairOnionFailed, OnPairOnionFailed},
    {Source::Haoma, Kind::Reply, wire::kPairOnionAccepted, OnPairOnionAccepted},
    {Source::Haoma, Kind::Reply, wire::kPairOnionCancelled, OnPairOnionCancelled},
    {Source::Person, Kind::Action, person_actions::kLinkTab, OnLinkTab},
    {Source::Person, Kind::Action, person_actions::kLinkPins, OnLinkPins},
    {Source::Person, Kind::Action, person_actions::kLinkWords, OnLinkWords},
    {Source::Person, Kind::Action, person_actions::kLinkInvite, OnLinkInvite},
    {Source::Person, Kind::Action, person_actions::kLinkJoin, OnLinkJoin},
    {Source::Person, Kind::Action, person_actions::kLinkProceed, OnLinkProceed},
    {Source::Person, Kind::Action, person_actions::kLinkCancel, OnLinkCancel},
    {Source::Person, Kind::Action, person_actions::kLinkClose, OnLinkClose},
    {Source::Person, Kind::Action, person_actions::kLinkRetryPin, OnLinkRetryPin},
    {Source::System, Kind::Action, system_events::kLinkTimer, OnLinkTimer},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinkStarted, OnDeviceLinkStarted},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinkAccepted, OnDeviceLinkAccepted},
    {Source::Haoma, Kind::Push, wire::kDeviceLinkProbe, OnDeviceLinkProbe},
    {Source::Haoma, Kind::Push, wire::kDeviceLinkCompleted, OnDeviceLinkCompleted},
    {Source::Haoma, Kind::Push, wire::kDeviceLinkFailed, OnDeviceLinkFailed},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinksListed, OnDeviceLinksListed},
    {Source::Haoma, Kind::Reply, wire::kDestroyPINListed, OnDestroyPinListed},
    {Source::Haoma, Kind::Reply, wire::kDestroyPINSet, OnDestroyPinSet},
    {Source::Haoma, Kind::Reply, wire::kDestroyPINVerified, OnDestroyPinVerified},
    {Source::Person, Kind::Action, person_actions::kSetDestroyPin, OnSetDestroyPin},
    {Source::Person, Kind::Action, person_actions::kVerifyDestroyPin, OnVerifyDestroyPin},
    {Source::Person, Kind::Action, person_actions::kUnlink, OnUnlink},
    {Source::Person, Kind::Action, person_actions::kDestroy, OnDestroy},
    {Source::Person, Kind::Action, person_actions::kStopWaiting, OnStopWaiting},
    {Source::Haoma, Kind::Reply, wire::kDeviceUnlinked, OnDeviceUnlinked},
    {Source::Person, Kind::Action, person_actions::kWipe, OnWipe},
    {Source::Person, Kind::Action, person_actions::kOpenPanicConsent, OnOpenPanicConsent},
    {Source::Person, Kind::Action, person_actions::kTurnOnSelfDestruct, OnTurnOnSelfDestruct},
    {Source::Person, Kind::Action, person_actions::kCancelPanicConsent, OnCancelPanicConsent},
    {Source::Person, Kind::Action, person_actions::kResetTor, OnResetTor},
    {Source::Person, Kind::Action, person_actions::kOpenStatus, OnOpenStatus},
    {Source::Haoma, Kind::Reply, wire::kSystemInfoResponse, OnSystemInfoResponse},
    {Source::System, Kind::Action, system_events::kBinariesHashed, OnBinariesHashed},
    {Source::System, Kind::Action, system_events::kMissingParts, OnMissingParts},
    {Source::Haoma, Kind::Push, wire::kDestroyAttemptsSeen, OnDestroyAttemptsSeen},
    {Source::Haoma, Kind::Reply, wire::kDeviceWiping, OnDeviceWiping},
    {Source::Haoma, Kind::Reply, wire::kDestroyWaitingStopped, OnDestroyWaitingStopped},
    {Source::Person, Kind::Action, person_actions::kLoadOlder, OnLoadOlder},
    {Source::Person, Kind::Action, person_actions::kOpenChatSearch, OnOpenChatSearch},
    {Source::Person, Kind::Action, person_actions::kSearchChat, OnSearchChat},
    {Source::Person, Kind::Action, person_actions::kCloseChatSearch, OnCloseChatSearch},
    {Source::Person, Kind::Action, person_actions::kOpenReply, OnOpenReply},
    {Source::Person, Kind::Action, person_actions::kScrollToBottom, OnScrollToBottom},
    {Source::Person, Kind::Action, person_actions::kScrollUp, OnScrollUp},
    {Source::Person, Kind::Action, person_actions::kTypeMessage, OnTypeMessage},
    {Source::Person, Kind::Action, person_actions::kSend, OnSend},
    {Source::Person, Kind::Action, person_actions::kStartReply, OnStartReply},
    {Source::Person, Kind::Action, person_actions::kCancelReply, OnCancelReply},
    {Source::Person, Kind::Action, person_actions::kStartEdit, OnStartEdit},
    {Source::Person, Kind::Action, person_actions::kCancelEdit, OnCancelEdit},
    {Source::Person, Kind::Action, person_actions::kEditMessage, OnEditMessage},
    {Source::Person, Kind::Action, person_actions::kClickLink, OnClickLink},
    {Source::Person, Kind::Action, person_actions::kOpenLink, OnOpenLink},
    {Source::Person, Kind::Action, person_actions::kCloseLinkDialog, OnCloseLinkDialog},
    {Source::Person, Kind::Action, person_actions::kCopy, OnCopy},
    {Source::System, Kind::Action, system_events::kClipboardTimer, OnClipboardTimer},
    {Source::Person, Kind::Action, person_actions::kSwitchTab, OnSwitchTab},
    {Source::Person, Kind::Action, person_actions::kEditSetting, OnEditSetting},
    {Source::Person, Kind::Action, person_actions::kResetSetting, OnResetSetting},
    {Source::Person, Kind::Action, person_actions::kRevertSettings, OnRevertSettings},
    {Source::Person, Kind::Action, person_actions::kCloseSettingsTab, OnRevertSettings},
    {Source::Person, Kind::Action, person_actions::kSaveSettings, OnSaveSettings},
    {Source::System, Kind::Action, system_events::kWindowActive, OnWindowActive},
    {Source::System, Kind::Action, system_events::kWindowInactive, OnWindowInactive},
    {Source::Keeper, Kind::Reply, keeper::kCheckPin, OnCheckPinReply},
    {Source::Keeper, Kind::Reply, keeper::kUnlock, OnUnlockReply},
    {Source::Keeper, Kind::Reply, keeper::kIdle, OnModeReply},
    {Source::Keeper, Kind::Reply, keeper::kLock, OnModeReply},
    {Source::Keeper, Kind::Reply, keeper::kPanic, OnModeReply},
    {Source::Keeper, Kind::Reply, keeper::kResetTor, OnResetTorReply},
    {Source::Keeper, Kind::Reply, keeper::kReadSettings, OnReadSettingsReply},
    {Source::Keeper, Kind::Reply, keeper::kWriteSettings, OnWriteSettingsReply},
    {Source::Keeper, Kind::Reply, keeper::kApplyPreset, OnWriteSettingsReply},
    {Source::Keeper, Kind::Reply, keeper::kChangePin, OnChangePinReply},
    {Source::Keeper, Kind::Reply, keeper::kChangePassphrase, OnChangePassphraseReply},
    {Source::Keeper, Kind::Reply, keeper::kWriteUnlockKeys, OnWriteUnlockKeysReply},
    {Source::Keeper, Kind::Reply, keeper::kWriteTorPassword, OnWriteTorPasswordReply},
    {Source::Keeper, Kind::Reply, keeper::kErrorReply, OnKeeperError},
    {Source::Keeper, Kind::Push, keeper::kStarted, OnStarted},
    {Source::Keeper, Kind::Push, keeper::kModeChanged, OnModeChanged},
    {Source::Keeper, Kind::Push, keeper::kDaemonDied, OnDaemonDied},
    {Source::Keeper, Kind::Push, keeper::kErased, OnErased},
    {Source::Keeper, Kind::Reply, keeper::kErase, OnEraseReply},
    {Source::Keeper, Kind::Reply, keeper::kExportLogs, OnExportLogsReply},
    {Source::Keeper, Kind::Reply, keeper::kWriteNoticeSnooze, OnWriteNoticeSnoozeReply},
    {Source::System, Kind::Action, system_events::kHaomaConnectionLost, OnHaomaConnectionLost},
    {Source::System, Kind::Action, system_events::kHaomaConnectionMade, OnHaomaConnectionMade},
    {Source::System, Kind::Action, system_events::kKeeperGone, OnKeeperGone},
    {Source::System, Kind::Action, system_events::kLocalSettingsRead, OnLocalSettingsRead},
    {Source::System, Kind::Action, system_events::kIdleTimer, OnIdle},
    {Source::System, Kind::Action, system_events::kScreensaver, OnIdle},
    {Source::System, Kind::Action, system_events::kScreenLock, OnIdle},
    {Source::System, Kind::Action, system_events::kLidClosed, OnIdle},
    {Source::System, Kind::Action, system_events::kSessionEnding, OnIdle},
    {Source::System, Kind::Action, system_events::kSuspend, OnIdle},
    {Source::System, Kind::Action, system_events::kArmKeys, OnArmKeys},
    {Source::System, Kind::Action, system_events::kArmTimeout, OnArmTimeout},
    {Source::System, Kind::Action, system_events::kPassphraseTimeout, OnPassphraseTimeout},
    {Source::System, Kind::Action, system_events::kCloseWindow, OnCloseWindow},
    {Source::System, Kind::Action, system_events::kSecondLaunch, OnSecondLaunch},
    {Source::System, Kind::Action, system_events::kTripleEscape, OnTripleEscape},
    {Source::Person, Kind::Action, person_actions::kSubmitUnlockPin, OnSubmitUnlockPin},
    {Source::Person, Kind::Action, person_actions::kSubmitPassphrase, OnSubmitPassphrase},
    {Source::Person, Kind::Action, person_actions::kClosePassphrase, OnClosePassphrase},
    {Source::Person, Kind::Action, person_actions::kFileQuit, OnFileQuit},
    {Source::Person, Kind::Action, person_actions::kChooseTheme, OnChooseTheme},
    {Source::Person, Kind::Action, person_actions::kChangeZoom, OnChangeZoom},
    {Source::Person, Kind::Action, person_actions::kChangeNoteWidth, OnChangeNoteWidth},
    {Source::Person, Kind::Action, person_actions::kChangeNoteFont, OnChangeNoteFont},
    {Source::System, Kind::Action, system_events::kNotesStart, OnNotesStart},
    {Source::System, Kind::Action, system_events::kNotesTrashAge, OnNotesTrashAge},
    {Source::Person, Kind::Action, person_actions::kNewNote, OnNewNote},
    {Source::Person, Kind::Action, person_actions::kEditNote, OnEditNote},
    {Source::Person, Kind::Action, person_actions::kCloseNote, OnCloseNote},
    {Source::Person, Kind::Action, person_actions::kRemoveGone, OnRemoveGone},
    {Source::Person, Kind::Action, person_actions::kDuplicate, OnDuplicate},
    {Source::Person, Kind::Action, person_actions::kSetRevealOpenNote, OnSetRevealOpenNote},
    {Source::Person, Kind::Action, person_actions::kSetRestoreTabs, OnSetRestoreTabs},
    {Source::Disk, Kind::Reply, disk::kScan, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kCreateNote, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kCreateFolder, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kOpenNote, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kRenameFolder, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kSortFolder, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kMove, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kTrash, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kRestore, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kDeleteForever, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kEmptyTrash, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kDuplicate, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kDiscardDraft, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kDeleteNew, OnDeleteNewReply},
    {Source::Disk, Kind::Reply, disk::kSaveNote, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kWriteDraft, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kReadNote, OnReadNoteReply},
    {Source::Disk, Kind::Reply, disk::kSearchNotes, OnSearchNotesReply},
    {Source::Disk, Kind::Reply, disk::kWriteBack, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kAttachFile, OnDiskOk},
    {Source::Disk, Kind::Reply, disk::kFindAttachment, OnFindAttachmentReply},
    {Source::Disk, Kind::Reply, disk::kErrorReply, OnDiskError},
});

[[maybe_unused]] constexpr bool EveryDiskReplyHasAHandler() {
    return std::ranges::all_of(disk::kRequests, [](std::string_view name) {
        return std::ranges::any_of(kHandlers, [name](const HandlerEntry& entry) {
            return entry.source == Source::Disk && entry.kind == Kind::Reply && entry.name == name;
        });
    });
}
#ifndef HAOMA_EVENTS_MAP_NO_ASSERTS
static_assert(EveryDiskReplyHasAHandler(), "a disk reply has no handler");
#endif

[[maybe_unused]] constexpr bool HandlersNameRowsWithState() {
    return std::ranges::all_of(kHandlers, [](const HandlerEntry& entry) {
        const std::optional<std::size_t> place = PlaceOf(kIndex, entry.source, entry.kind, entry.name);
        return place && !kEventsMap.at(*place).state.Empty();
    });
}
#ifndef HAOMA_EVENTS_MAP_NO_ASSERTS
static_assert(HandlersNameRowsWithState(), "a handler names no row of the events map, or a row with no state");
#endif

Handler FindHandler(Source source, Kind kind, std::string_view name) {
    const auto* found = std::ranges::find_if(kHandlers, [&](const HandlerEntry& entry) {
        return entry.source == source && entry.kind == kind && entry.name == name;
    });
    return found == kHandlers.end() ? nullptr : found->handle;
}

using Builder = std::optional<QJsonObject> (*)(const Store&, const Incoming&);

std::optional<QJsonObject> NoPayload(const Store&  , const Incoming&  ) {
    return QJsonObject();
}

std::optional<QJsonObject> BuildHello(const Store&  , const Incoming&  ) {
    return QJsonObject{{QLatin1StringView("client_name"), ToQString(kClientName)}};
}

std::optional<QJsonObject> BuildClientLockState(const Store& store, const Incoming&  ) {
    if (!store.session.haomaConnected) {
        return std::nullopt;
    }
    const bool soft = IsMode(store.lock.mode, keeper::kModeSoftLock);
    if (!soft && !IsMode(store.lock.mode, keeper::kModeUnlocked)) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("soft_locked"), soft}};
}

std::optional<QJsonObject> BuildInvitationsList(const Store& store, const Incoming& trigger) {
    if (trigger.row != nullptr && trigger.row->name == wire::kTimelineEvent) {
        const QJsonObject event = trigger.body.value(QLatin1StringView("event")).toObject();
        if (event.value(QLatin1StringView("kind")).toString() != kKindInvitation) {
            return std::nullopt;
        }
    }
    if (trigger.row != nullptr &&
        (trigger.row->name == wire::kInvitationOffered || trigger.row->name == wire::kInvitationAccepted ||
         trigger.row->name == wire::kError || trigger.row->name == system_events::kPairingTimer) &&
        !inherited::InvitationsWanted(store)) {
        return std::nullopt;
    }
    if (trigger.row != nullptr && trigger.row->name == person_actions::kReadInvitationsAgain &&
        !store.session.haomaConnected) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildListInheritedContacts(const Store& store, const Incoming& trigger) {
    if (trigger.row == nullptr) {
        return QJsonObject();
    }
    if (trigger.row->name == wire::kInvitationOffered || trigger.row->name == wire::kError ||
        trigger.row->name == system_events::kPairingTimer) {
        return inherited::RequeueReadWanted(store) ? std::optional<QJsonObject>(QJsonObject()) : std::nullopt;
    }
    if (trigger.row->name == person_actions::kReadAgain && !store.session.haomaConnected) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildInvitationOffer(const Store& store, const Incoming&  ) {
    return inherited::OfferRequest(store);
}

std::optional<QJsonObject> BuildDeviceSync(const Store& store, const Incoming&  ) {
    std::optional<QJsonObject> sync = inherited::SyncRequest(store);
    return sync ? sync : devicelink::SyncRequest(store);
}

std::optional<QJsonObject> BuildPairOnionInvite(const Store& store, const Incoming&  ) {
    return invites::InviteRequest(store);
}

std::optional<QJsonObject> BuildPairOnionAccept(const Store& store, const Incoming&  ) {
    return invites::AcceptRequest(store);
}

std::optional<QJsonObject> BuildInvitationAccept(const Store& store, const Incoming&  ) {
    return invitations::AcceptRequest(store);
}

std::optional<QJsonObject> BuildPairOnionCancel(const Store& store, const Incoming& trigger) {
    return invites::CancelRequest(store, trigger.body);
}

std::optional<QJsonObject> BuildDeviceLinkOffer(const Store& store, const Incoming&  ) {
    return devicelink::OfferRequest(store);
}

std::optional<QJsonObject> BuildDeviceLinkAccept(const Store& store, const Incoming&  ) {
    return devicelink::AcceptRequest(store);
}

std::optional<QJsonObject> BuildDeviceLinkCancel(const Store& store, const Incoming&  ) {
    return devicelink::CancelRequest(store);
}

std::optional<QJsonObject> BuildSetDestroyPin(const Store& store, const Incoming&  ) {
    return devicelink::SetPinRequest(store);
}

std::optional<QJsonObject> BuildVerifyDestroyPin(const Store& store, const Incoming&  ) {
    return devicelink::CheckRequest(store);
}

std::optional<QJsonObject> BuildUnlinkDevice(const Store& store, const Incoming&  ) {
    return devicelink::UnlinkRequest(store);
}

std::optional<QJsonObject> BuildStopDestroyWaiting(const Store& store, const Incoming&  ) {
    return devicelink::StopWaitingRequest(store);
}

std::optional<QJsonObject> BuildWipeDevice(const Store& store, const Incoming&  ) {
    return wipe::WipeRequest(store);
}

std::optional<QJsonObject> BuildResetTor(const Store& store, const Incoming&  ) {
    if (!store.status.resetId.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{};
}

std::optional<QJsonObject> BuildExportLogs(const Store& store, const Incoming& trigger) {
    const QString path = trigger.body.value(QLatin1StringView("path")).toString();
    if (!IsMode(store.lock.mode, keeper::kModeUnlocked) || !store.status.exportId.isEmpty() ||
        !store.status.resetId.isEmpty() || !QDir::isAbsolutePath(path)) {
        qCDebug(lcDispatch) << "export_logs not sent: not unlocked, one is out, a reset is out, or the path is not absolute";
        return std::nullopt;
    }
    QJsonObject request{{QStringLiteral("path"), path}};
    if (!store.status.stateDir.isEmpty()) {
        request.insert(QStringLiteral("state_dir"), store.status.stateDir);
    }
    return request;
}

std::optional<QJsonObject> BuildWriteNoticeSnooze(const Store& store, const Incoming&  ) {
    const qint64 now = NowMs();
    const QList<notices::Notice> live = notices::Live(store.status, now);
    if (!IsMode(store.lock.mode, keeper::kModeUnlocked) || !store.status.snoozeId.isEmpty() || live.isEmpty()) {
        qCDebug(lcDispatch) << "write_notice_snooze not sent: not unlocked, one is out, or no notice is live";
        return std::nullopt;
    }
    QJsonArray ids;
    for (const notices::Notice& notice : live) {
        ids.append(notice.id);
    }
    const NoticeSnooze next = notices::NextSnooze(store.status, live, now);
    return QJsonObject{{QStringLiteral("notices"), ids},
                       {QStringLiteral("until"), next.until},
                       {QStringLiteral("step"), next.step}};
}

std::optional<QJsonObject> BuildErase(const Store& store, const Incoming&  ) {
    return wipe::EraseRequest(store);
}

bool LinkRunTrigger(const Incoming& trigger) {
    return trigger.row != nullptr &&
           (trigger.row->name == system_events::kLinkTimer || trigger.row->name == wire::kDestroyPINSet ||
            trigger.row->name == wire::kDestroyPINListed || trigger.row->name == wire::kDeviceLinksListed ||
            trigger.row->name == wire::kDeviceLinkCompleted || trigger.row->name == wire::kError ||
            trigger.row->name == person_actions::kLinkClose);
}

std::optional<QJsonObject> BuildGetDestroyPin(const Store& store, const Incoming& trigger) {
    const bool closeCompanion = trigger.row != nullptr && trigger.row->name == person_actions::kLinkClose;
    if (LinkRunTrigger(trigger) && !closeCompanion && !devicelink::GuardReadWanted(store)) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildDeviceLinksList(const Store& store, const Incoming& trigger) {
    if (trigger.row != nullptr && trigger.row->name == wire::kDeviceLinkCompleted &&
        devicelink::CompletionReadWanted(store)) {
        return QJsonObject();
    }
    if (LinkRunTrigger(trigger) && !devicelink::DevicesReadWanted(store)) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildReadSettings(const Store& store, const Incoming& trigger) {
    if (store.lock.screen != screens::Screen::Messenger) {
        return std::nullopt;
    }
    const bool refusal = trigger.row != nullptr && trigger.row->source == Source::Keeper &&
                         trigger.row->name == keeper::kErrorReply;
    if (refusal && trigger.request != ToQString(keeper::kWriteSettings) &&
        trigger.request != ToQString(keeper::kApplyPreset)) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildApplyPreset(const Store& store, const Incoming&  ) {
    return settings_draft::PresetArgs(store);
}

std::optional<QJsonObject> BuildWriteSettings(const Store& store, const Incoming&  ) {
    return settings_draft::WriteArgs(store);
}

std::optional<QJsonObject> BuildSetNick(const Store& store, const Incoming&  ) {
    return settings_draft::NickArgs(store);
}

std::optional<QJsonObject> BuildSetChatDefaults(const Store& store, const Incoming&  ) {
    return settings_draft::ChatDefaultsArgs(store);
}

std::optional<QJsonObject> BuildSyncSettings(const Store& store, const Incoming& trigger) {
    if (!store.session.haomaConnected || !store.settings.welcomed) {
        return std::nullopt;
    }
    const bool read = trigger.row != nullptr && trigger.row->source == Source::Keeper &&
                      trigger.row->name == keeper::kReadSettings;
    if (read && store.settings.synced) {
        return std::nullopt;
    }
    return settings_draft::SyncArgs(store);
}

std::optional<QJsonObject> BuildLock(const Store&  , const Incoming&  ) {
    return QJsonObject{{QLatin1StringView("mode"), ToQString(keeper::kModeHardLock)}};
}

std::optional<QJsonObject> Refused(QLatin1StringView why, const QString& key) {
    qCDebug(lcDispatch).noquote() << "notes builder:" << key << why << "; not sent";
    return std::nullopt;
}

std::optional<QJsonObject> BuildScan(const Store& store, const Incoming& trigger) {
    if (trigger.row != nullptr && trigger.row->name == system_events::kNotesStart &&
        !store.coverNotes.items.isEmpty()) {
        qCDebug(lcDispatch) << "notes_start: the cover's notes run already; no scan";
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildCreateNote(const Store&  , const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    if (key.isEmpty()) {
        return Refused(QLatin1StringView("new_note made no key"), key);
    }
    return QJsonObject{{kKeyKey, key}};
}

std::optional<QJsonObject> BuildCreateFolder(const Store& store, const Incoming& trigger) {
    const QString parent = trigger.body.value(QLatin1StringView("parent")).toString();
    if (!IsNotesFolder(store.coverNotes, parent)) {
        return Refused(QLatin1StringView("is no folder among the notes"), parent);
    }
    return QJsonObject{{QLatin1StringView("parent"), parent}, {kNameKey, trigger.body.value(kNameKey).toString()}};
}

std::optional<QJsonObject> BuildOpenNote(const Store& store, const Incoming& trigger) {
    const bool copy = trigger.row != nullptr && trigger.row->source == Source::Person &&
                      trigger.row->name == person_actions::kDuplicate;
    const bool reload = trigger.body.value(QLatin1StringView("reload")).toBool();
    const QString key = trigger.body.value(copy ? kToKey : kKeyKey).toString();
    const auto open = store.coverNotes.openNotes.constFind(key);
    if (open == store.coverNotes.openNotes.cend() || !open->loadingId.isEmpty() ||
        (reload ? open->loading : !open->loading)) {
        return Refused(reload ? QLatin1StringView("is not open and loaded, or waits for an open already")
                               : QLatin1StringView("waits for no open"),
                       key);
    }
    return QJsonObject{{kKeyKey, key}};
}

std::optional<QJsonObject> BuildDeleteNew(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    const bool unchanged = trigger.body.value(QLatin1StringView("unchanged")).toBool();
    const NotesPart& notes = store.coverNotes;
    if (!unchanged || !notes.fresh.contains(key) || notes.openNotes.contains(key)) {
        return Refused(QLatin1StringView("is no fresh note closed unchanged"), key);
    }
    return QJsonObject{{kKeyKey, key}};
}

std::optional<QJsonObject> BuildRenameFolder(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    const NoteItem* item = LiveItem(store.coverNotes, key);
    if (!IsNotesFolder(store.coverNotes, key) || item->parent.isEmpty()) {
        return Refused(QLatin1StringView("is no folder among the notes but the root"), key);
    }
    return QJsonObject{{kKeyKey, key}, {kNameKey, trigger.body.value(kNameKey).toString()}};
}

std::optional<QJsonObject> BuildSortFolder(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    const QString sortBy = trigger.body.value(kSortByKey).toString();
    const QString order = trigger.body.value(kOrderKey).toString();
    if (!IsNotesFolder(store.coverNotes, key)) {
        return Refused(QLatin1StringView("is no folder among the notes"), key);
    }
    if (!OneOf(sortBy, disk::kSorts) || !OneOf(order, disk::kOrders)) {
        return Refused(QLatin1StringView("has no known sort"), key);
    }
    return QJsonObject{{kKeyKey, key}, {kSortByKey, sortBy}, {kOrderKey, order}};
}

std::optional<QJsonObject> BuildMove(const Store& store, const Incoming& trigger) {
    const NotesPart& notes = store.coverNotes;
    const QString key = trigger.body.value(kKeyKey).toString();
    const QString to = trigger.body.value(kToKey).toString();
    const NoteItem* item = LiveItem(notes, key);
    if (item == nullptr || !InNotes(notes, key) || item->parent.isEmpty() || item->kind == NoteKind::Imported) {
        return Refused(QLatin1StringView("is no note or folder among the notes"), key);
    }
    if (!IsNotesFolder(notes, to)) {
        return Refused(QLatin1StringView("goes to no folder among the notes"), key);
    }
    if (to == item->parent) {
        return Refused(QLatin1StringView("is in that folder already"), key);
    }
    if (item->kind == NoteKind::Folder && (to == key || ParentsOf(notes, to).contains(key))) {
        return Refused(QLatin1StringView("would move into itself"), key);
    }
    return QJsonObject{{kKeyKey, key}, {kToKey, to}};
}

std::optional<QJsonObject> BuildTrash(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    const NoteItem* item = LiveItem(store.coverNotes, key);
    if (item == nullptr || !InNotes(store.coverNotes, key) || item->parent.isEmpty()) {
        return Refused(QLatin1StringView("is no item among the notes but the root"), key);
    }
    return QJsonObject{{kKeyKey, key}};
}

std::optional<QJsonObject> BuildInTrash(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    const NoteItem* item = LiveItem(store.coverNotes, key);
    if (item == nullptr || !InTrash(store.coverNotes, key) || item->parent.isEmpty()) {
        return Refused(QLatin1StringView("is no item in the trash"), key);
    }
    return QJsonObject{{kKeyKey, key}};
}

std::optional<QJsonObject> BuildEmptyTrash(const Store& store, const Incoming&  ) {
    const NotesPart& notes = store.coverNotes;
    const bool any = std::ranges::any_of(notes.items, [&notes](const NoteItem& item) {
        return item.state != NoteState::Gone && !item.parent.isEmpty() && InTrash(notes, item.key);
    });
    if (!any) {
        return Refused(QLatin1StringView("is empty"), TrashRoot());
    }
    return QJsonObject();
}

std::optional<QJsonObject> BuildDuplicate(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    const NoteItem* item = LiveItem(store.coverNotes, key);
    if (item == nullptr || !InNotes(store.coverNotes, key) || item->kind != NoteKind::Note) {
        return Refused(QLatin1StringView("is no note among the notes"), key);
    }
    const QString to = trigger.body.value(kToKey).toString();
    if (to.isEmpty()) {
        return Refused(QLatin1StringView("has no key for its copy"), key);
    }
    return QJsonObject{{kKeyKey, key}, {kToKey, to}};
}

std::optional<QJsonObject> BuildDiscardDraft(const Store& store, const Incoming& trigger) {
    const QString key = trigger.body.value(kKeyKey).toString();
    if (!IsOpenable(store.coverNotes, key) &&
        !(store.coverNotes.openNotes.contains(key) && InTrash(store.coverNotes, key))) {
        return Refused(QLatin1StringView("is no note among the notes"), key);
    }
    return QJsonObject{{kKeyKey, key}};
}

std::optional<QJsonObject> BuildListTimeline(const Store& store, const Incoming&  ) {
    if (!store.timeline.pageAsk) {
        return std::nullopt;
    }
    QJsonObject payload{{QLatin1StringView("peer_id"), store.timeline.pageAsk->peerId},
                        {QLatin1StringView("limit"), chats::kPageRows}};
    if (store.timeline.pageAsk->beforeDisplayTs > 0) {
        payload.insert(QLatin1StringView("before_display_ts"),
                       static_cast<qint64>(store.timeline.pageAsk->beforeDisplayTs));
    }
    return payload;
}

std::optional<QJsonObject> BuildChatSearch(const Store& store, const Incoming&  ) {
    const std::optional<ChatSearch>& search = store.timeline.search;
    if (!search || !search->ask) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("chat_id"), search->chatId}, {QLatin1StringView("query"), search->query}};
}

std::optional<QJsonObject> BuildSendText(const Store& store, const Incoming&  ) {
    const PendingText* text = AskedText(store.timeline);
    if (text == nullptr) {
        return std::nullopt;
    }
    const auto chat = std::ranges::find(store.chats.rows, text->chatId, &ChatEntry::chatId);
    if (chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        return std::nullopt;
    }
    QJsonObject body{{QLatin1StringView("peer_id"), chat->peerId}, {QLatin1StringView("text"), text->text}};
    if (!text->replyTo.isEmpty()) {
        body.insert(QLatin1StringView("reply_to_msg_id"), text->replyTo);
    }
    return body;
}

std::optional<QJsonObject> BuildSendEdit(const Store& store, const Incoming& trigger) {
    return send::SendEditBody(store, EditSaveOf(trigger));
}

std::optional<QJsonObject> BuildSendDelete(const Store& store, const Incoming& trigger) {
    const QString chatId = trigger.body.value(QLatin1StringView("chat_id")).toString();
    const QString msgId = trigger.body.value(QLatin1StringView("msg_id")).toString();
    const auto chat = std::ranges::find(store.chats.rows, chatId, &ChatEntry::chatId);
    if (chatId.isEmpty() || msgId.isEmpty() || chat == store.chats.rows.end() || chat->peerId.isEmpty()) {
        qCDebug(lcDispatch) << "delete of" << msgId << "in chat" << chatId << ": not held; not sent";
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("peer_id"), chat->peerId}, {QLatin1StringView("target_msg_id"), msgId}};
}

std::optional<QJsonObject> BuildSendReaction(const Store& store, const Incoming& trigger) {
    return send::SendReactionBody(store, {.chatId = trigger.body.value(QLatin1StringView("chat_id")).toString(),
                                          .msgId = trigger.body.value(QLatin1StringView("msg_id")).toString(),
                                          .emoji = trigger.body.value(QLatin1StringView("emoji")).toString()});
}

std::optional<QJsonObject> BuildOpenFile(const Store& store, const Incoming& trigger) {
    return files::OpenFileBody(store, FileAtOf(trigger));
}

std::optional<QJsonObject> BuildSaveFile(const Store& store, const Incoming& trigger) {
    return files::SaveFileBody(store, SaveAtOf(trigger));
}

std::optional<QJsonObject> BuildRetryFiles(const Store& store, const Incoming& trigger) {
    return files::RetryFilesBody(store, FileAtOf(trigger));
}

std::optional<QJsonObject> BuildWipeOpenTransient(const Store& store, const Incoming&  ) {
    return files::WipeBody(store);
}

std::optional<QJsonObject> BuildListFiles(const Store& store, const Incoming&  ) {
    return files::ListFilesBody(store);
}

std::optional<QJsonObject> BuildSendFile(const Store& store, const Incoming&  ) {
    return files::SendFileBody(store);
}

std::optional<QJsonObject> BuildImageStream(const Store& store, const Incoming&  ) {
    return files::ImageStreamBody(store);
}

std::optional<QJsonObject> BuildSetChatSettings(const Store& store, const Incoming& trigger) {
    const QString chatId = trigger.body.value(QLatin1StringView("chat_id")).toString();
    const auto found = std::ranges::find(store.chats.rows, chatId, &ChatEntry::chatId);
    if (chatId.isEmpty() || found == store.chats.rows.end()) {
        qCDebug(lcDispatch) << "settings of chat" << chatId << ": not held; not sent";
        return std::nullopt;
    }
    QJsonObject payload{{QLatin1StringView("chat_id"), chatId},
                        {QLatin1StringView("retention_ttl"), found->retentionTtl},
                        {QLatin1StringView("disable_read_receipts"), found->disableReadReceipts},
                        {QLatin1StringView("notifications_muted"), found->notificationsMuted},
                        {QLatin1StringView("nick_override"), found->nickOverride}};
    for (const QString& key : payload.keys()) {
        if (key != QLatin1StringView("chat_id") && trigger.body.contains(key)) {
            payload.insert(key, trigger.body.value(key));
        }
    }
    return payload;
}

std::optional<QJsonObject> BuildChatAction(const Store& store, const Incoming& trigger) {
    const QString chatId = trigger.body.value(QLatin1StringView("chat_id")).toString();
    const std::string_view action = trigger.row == nullptr ? std::string_view() : trigger.row->name;
    const QLatin1StringView word = action == person_actions::kClearChat    ? QLatin1StringView("clear")
                                   : action == person_actions::kDeleteChat ? QLatin1StringView("delete")
                                                                           : QLatin1StringView();
    const bool held = std::ranges::find(store.chats.rows, chatId, &ChatEntry::chatId) != store.chats.rows.end();
    if (chatId.isEmpty() || word.isEmpty() || !held) {
        qCDebug(lcDispatch) << "chat action on chat" << chatId << ": not held; not sent";
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("chat_id"), chatId}, {QLatin1StringView("action"), word}};
}

std::optional<QJsonObject> BuildSetPresenceOverride(const Store&  , const Incoming& trigger) {
    const QString state = trigger.body.value(QLatin1StringView("state")).toString();
    if (!IsPresenceState(state)) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("state"), state}};
}

std::optional<QJsonObject> BuildPushPresence(const Store&  , const Incoming& trigger) {
    if (!IsPresenceState(trigger.body.value(QLatin1StringView("state")).toString())) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("target"), QString()}};
}

std::optional<QJsonObject> BuildMarkRead(const Store& store, const Incoming&  ) {
    if (!store.session.gateSent.markAsk) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("chat_id"), *store.session.gateSent.markAsk}};
}

std::optional<QJsonObject> BuildEnsureChat(const Store& store, const Incoming&  ) {
    const ContactsPart& contacts = store.contacts;
    if (contacts.opening.isEmpty() || !contacts.openingId.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("peer_id"), contacts.opening}};
}

std::optional<QJsonObject> BuildPeerSelfProbe(const Store& store, const Incoming&  ) {
    if (store.status.shownPeer.isEmpty() && store.timeline.gate.chatTabShown && !store.timeline.openChat.isEmpty()) {
        qCDebug(lcDispatch) << "peer_self_probe skipped: the chat shown has no peer";
        return std::nullopt;
    }
    const QString peerId = status::SelfProbePeer(store, QRandomGenerator::global()->generate());
    if (peerId.isEmpty()) {
        qCDebug(lcDispatch) << "peer_self_probe skipped: no peer shown and none paired";
        return std::nullopt;
    }
    qCDebug(lcDispatch) << "peer_self_probe for peer" << peerId
                        << (store.status.shownPeer.isEmpty() ? "(random)" : "(shown)");
    return QJsonObject{{QLatin1StringView("peer_id"), peerId}};
}

std::optional<QJsonObject> BuildNewCircuitForPeer(const Store& store, const Incoming& trigger) {
    const QString chatId = trigger.body.value(QLatin1StringView("chat_id")).toString();
    const auto found = std::ranges::find(store.chats.rows, chatId, &ChatEntry::chatId);
    if (found == store.chats.rows.end() || found->peerId.isEmpty()) {
        qCDebug(lcDispatch) << "new_circuit_for_peer of chat" << chatId << ": no peer held; not sent";
        return std::nullopt;
    }
    qCDebug(lcDispatch) << "new_circuit_for_peer for peer" << found->peerId;
    return QJsonObject{{QLatin1StringView("peer_id"), found->peerId}};
}

std::optional<QJsonObject> BuildSystemInfo(const Store& store, const Incoming& trigger) {
    if (trigger.row == nullptr || trigger.row->name != wire::kBackendStatus) {
        return QJsonObject();
    }
    if (!store.status.torTurnedReady || !store.status.system.tor.version.isEmpty()) {
        return std::nullopt;
    }
    qCDebug(lcDispatch) << "system_info again: tor turned ready and its version is empty";
    return QJsonObject();
}

std::optional<QJsonObject> BuildExternalProbeBurst(const Store& store, const Incoming&  ) {
    if (!status::ExternalBurstDue(store.status, Now())) {
        qCDebug(lcDispatch) << "external_probe_burst skipped: held result ok, at" << store.status.externalReach.at;
        return std::nullopt;
    }
    return QJsonObject{};
}

std::optional<QJsonObject> BuildGetPeerFingerprint(const Store& store, const Incoming&  ) {
    const ContactFingerprint& fingerprint = store.contacts.fingerprint;
    if (fingerprint.state != ContactFingerprint::State::Loading || !fingerprint.requestId.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("peer_id"), fingerprint.peerId}};
}

std::optional<QJsonObject> BuildSetAlias(const Store& store, const Incoming& trigger) {
    return contacts::AliasRequest(store, trigger.body);
}

std::optional<QJsonObject> BuildSetPeerVerified(const Store& store, const Incoming& trigger) {
    return contacts::VerifiedRequest(store, trigger.body);
}

std::optional<QJsonObject> BuildPeerAction(const Store& store, const Incoming& trigger) {
    if (trigger.row == nullptr || trigger.row->kind != Kind::Action) {
        return std::nullopt;
    }
    return contacts::PeerActionRequest(store, trigger.row->name, trigger.body);
}

std::optional<QJsonObject> BuildClientFocus(const Store& store, const Incoming&  ) {
    const ClientFocus focus = read_gate::Wanted(store);
    if (!store.session.haomaConnected || store.session.gateSent.focus == focus) {
        return std::nullopt;
    }
    return QJsonObject{{QLatin1StringView("chat_id"), focus.chatId},
                       {QLatin1StringView("scroll_position"), focus.scrollPosition}};
}

struct BuilderEntry {
    Source source;
    std::string_view name;
    Builder build;
};

constexpr auto kBuilders = std::to_array<BuilderEntry>({
    {Source::Haoma, wire::kHello, BuildHello},
    {Source::Haoma, wire::kPong, NoPayload},
    {Source::Haoma, wire::kSubscribe, NoPayload},
    {Source::Haoma, wire::kClientLockState, BuildClientLockState},
    {Source::Haoma, wire::kListPeers, NoPayload},
    {Source::Haoma, wire::kListChats, NoPayload},
    {Source::Haoma, wire::kListTimeline, BuildListTimeline},
    {Source::Haoma, wire::kChatSearch, BuildChatSearch},
    {Source::Haoma, wire::kSendText, BuildSendText},
    {Source::Haoma, wire::kSendEdit, BuildSendEdit},
    {Source::Haoma, wire::kSendDelete, BuildSendDelete},
    {Source::Haoma, wire::kSendReaction, BuildSendReaction},
    {Source::Haoma, wire::kOpenFile, BuildOpenFile},
    {Source::Haoma, wire::kSaveFile, BuildSaveFile},
    {Source::Haoma, wire::kRetryFiles, BuildRetryFiles},
    {Source::Haoma, wire::kSendFile, BuildSendFile},
    {Source::Haoma, wire::kListFiles, BuildListFiles},
    {Source::Haoma, wire::kWipeOpenTransient, BuildWipeOpenTransient},
    {Source::Haoma, wire::kImageStream, BuildImageStream},
    {Source::Haoma, wire::kStartCall, dispatcher_calls::BuildStartCall},
    {Source::Haoma, wire::kRespondCall, dispatcher_calls::BuildRespondCall},
    {Source::Haoma, wire::kCallControl, dispatcher_calls::BuildCallControl},
    {Source::Haoma, wire::kMarkRead, BuildMarkRead},
    {Source::Haoma, wire::kSetChatSettings, BuildSetChatSettings},
    {Source::Haoma, wire::kChatAction, BuildChatAction},
    {Source::Haoma, wire::kSetPresenceOverride, BuildSetPresenceOverride},
    {Source::Haoma, wire::kPushPresence, BuildPushPresence},
    {Source::Haoma, wire::kClientFocus, BuildClientFocus},
    {Source::Haoma, wire::kEnsureChat, BuildEnsureChat},
    {Source::Haoma, wire::kGetPeerFingerprint, BuildGetPeerFingerprint},
    {Source::Haoma, wire::kSetAlias, BuildSetAlias},
    {Source::Haoma, wire::kSetPeerVerified, BuildSetPeerVerified},
    {Source::Haoma, wire::kPeerAction, BuildPeerAction},
    {Source::Haoma, wire::kSystemInfo, BuildSystemInfo},
    {Source::Haoma, wire::kListInheritedContacts, BuildListInheritedContacts},
    {Source::Haoma, wire::kInvitationsList, BuildInvitationsList},
    {Source::Haoma, wire::kInvitationOffer, BuildInvitationOffer},
    {Source::Haoma, wire::kDeviceSync, BuildDeviceSync},
    {Source::Haoma, wire::kPairOnionInvite, BuildPairOnionInvite},
    {Source::Haoma, wire::kPairOnionAccept, BuildPairOnionAccept},
    {Source::Haoma, wire::kInvitationAccept, BuildInvitationAccept},
    {Source::Haoma, wire::kPairOnionCancel, BuildPairOnionCancel},
    {Source::Haoma, wire::kExternalProbeBurst, BuildExternalProbeBurst},
    {Source::Haoma, wire::kPeerSelfProbe, BuildPeerSelfProbe},
    {Source::Haoma, wire::kNewCircuitForPeer, BuildNewCircuitForPeer},
    {Source::Haoma, wire::kDeviceLinksList, BuildDeviceLinksList},
    {Source::Haoma, wire::kGetDestroyPIN, BuildGetDestroyPin},
    {Source::Haoma, wire::kDeviceLinkOffer, BuildDeviceLinkOffer},
    {Source::Haoma, wire::kDeviceLinkAccept, BuildDeviceLinkAccept},
    {Source::Haoma, wire::kDeviceLinkCancel, BuildDeviceLinkCancel},
    {Source::Haoma, wire::kSetDestroyPIN, BuildSetDestroyPin},
    {Source::Haoma, wire::kVerifyDestroyPIN, BuildVerifyDestroyPin},
    {Source::Haoma, wire::kUnlinkDevice, BuildUnlinkDevice},
    {Source::Haoma, wire::kStopDestroyWaiting, BuildStopDestroyWaiting},
    {Source::Haoma, wire::kWipeDevice, BuildWipeDevice},
    {Source::Keeper, keeper::kErase, BuildErase},
    {Source::Keeper, keeper::kExportLogs, BuildExportLogs},
    {Source::Keeper, keeper::kWriteNoticeSnooze, BuildWriteNoticeSnooze},
    {Source::Keeper, keeper::kResetTor, BuildResetTor},
    {Source::Keeper, keeper::kIdle, NoPayload},
    {Source::Keeper, keeper::kLock, BuildLock},
    {Source::Keeper, keeper::kPanic, NoPayload},
    {Source::Keeper, keeper::kReadSettings, BuildReadSettings},
    {Source::Keeper, keeper::kWriteSettings, BuildWriteSettings},
    {Source::Keeper, keeper::kApplyPreset, BuildApplyPreset},
    {Source::Haoma, wire::kSetNick, BuildSetNick},
    {Source::Haoma, wire::kSetChatDefaults, BuildSetChatDefaults},
    {Source::Haoma, wire::kSyncSettings, BuildSyncSettings},
    {Source::Disk, disk::kScan, BuildScan},
    {Source::Disk, disk::kCreateNote, BuildCreateNote},
    {Source::Disk, disk::kCreateFolder, BuildCreateFolder},
    {Source::Disk, disk::kOpenNote, BuildOpenNote},
    {Source::Disk, disk::kRenameFolder, BuildRenameFolder},
    {Source::Disk, disk::kSortFolder, BuildSortFolder},
    {Source::Disk, disk::kMove, BuildMove},
    {Source::Disk, disk::kTrash, BuildTrash},
    {Source::Disk, disk::kRestore, BuildInTrash},
    {Source::Disk, disk::kDeleteForever, BuildInTrash},
    {Source::Disk, disk::kEmptyTrash, BuildEmptyTrash},
    {Source::Disk, disk::kDuplicate, BuildDuplicate},
    {Source::Disk, disk::kDiscardDraft, BuildDiscardDraft},
    {Source::Disk, disk::kDeleteNew, BuildDeleteNew},
});

[[maybe_unused]] constexpr bool TextRequestsHaveNoBuilder() {
    return std::ranges::none_of(kBuilders, [](const BuilderEntry& entry) {
        return (entry.source == Source::Disk && (entry.name == disk::kSaveNote || entry.name == disk::kWriteDraft ||
                                                 entry.name == disk::kWriteBack)) ||
               (entry.source == Source::Keeper &&
                (entry.name == keeper::kCheckPin || entry.name == keeper::kUnlock || entry.name == keeper::kChangePin ||
                 entry.name == keeper::kChangePassphrase || entry.name == keeper::kWriteUnlockKeys ||
                 entry.name == keeper::kWriteTorPassword)) ||
               (entry.source == Source::Haoma && entry.name == wire::kSetTorPassword);
    });
}
#ifndef HAOMA_EVENTS_MAP_NO_ASSERTS
static_assert(TextRequestsHaveNoBuilder(), "a request that carries text or a secret has a builder");
#endif

[[maybe_unused]] constexpr bool BuildersNameRequests() {
    return std::ranges::all_of(kBuilders, [](const BuilderEntry& entry) {
        return HasRow(kIndex, entry.source, Kind::Request, entry.name);
    });
}
#ifndef HAOMA_EVENTS_MAP_NO_ASSERTS
static_assert(BuildersNameRequests(), "a builder names no request row of the events map");
#endif

Builder FindBuilder(Source source, std::string_view name) {
    const auto* found = std::ranges::find_if(
        kBuilders, [&](const BuilderEntry& entry) { return entry.source == source && entry.name == name; });
    return found == kBuilders.end() ? nullptr : found->build;
}

QByteArray Utf8(const QString& text) { return text.toUtf8(); }

bool Silent(const Row& row) {
    return row.source == Source::Person &&
           (row.name == person_actions::kTypeMessage || row.name == person_actions::kEditSetting ||
            row.name == person_actions::kEditJoinWords || row.name == person_actions::kLinkPins ||
            row.name == person_actions::kLinkWords);
}

bool Quiet(const Row& row, const Incoming& in) {
    if (row.source == Source::System &&
        (row.name == system_events::kNotesScanTimer || row.name == system_events::kCallWatchTick)) {
        return true;
    }
    if (row.source == Source::Haoma && (row.name == wire::kCallStreamEvent || row.name == wire::kCallClockSample)) {
        return true;
    }
    if (Silent(row)) {
        return true;
    }
    return row.source == Source::Disk && row.kind == Kind::Reply && row.name == disk::kScan &&
           !in.body.value(QLatin1StringView("changed")).toBool();
}

void LogIn(const Row& row, const Incoming& in) {
    if (in.id.isEmpty()) {
        qCDebug(lcDispatch).noquote() << "in" << SourceWord(row.source) << KindWord(row.kind) << ToQString(row.name);
        return;
    }
    qCDebug(lcDispatch).noquote() << "in" << SourceWord(row.source) << KindWord(row.kind) << ToQString(row.name)
                                  << "id" << in.id;
}

}  

bool HasHandler(Source source, Kind kind, std::string_view name) {
    return FindHandler(source, kind, name) != nullptr;
}

bool HasBuilder(Source source, std::string_view name) { return FindBuilder(source, name) != nullptr; }

Dispatcher::Dispatcher(Store* store, Outbox* outbox) : store_(store), outbox_(outbox) {}

void Dispatcher::SetListener(Listener listener) { listener_ = std::move(listener); }

void Dispatcher::SetNoteKeyRule(NoteKeyRule rule) { noteKeyRule_ = std::move(rule); }

void Dispatcher::SetNotesSink(NotesSink sink) { notesSink_ = std::move(sink); }

bool Dispatcher::IsStaleOpen(const QString& id) const {
    const auto found = pending_.constFind(id);
    return found != pending_.cend() && found->source == Source::Disk && found->name == ToQString(disk::kOpenNote) &&
           LoadingKey(store_->coverNotes, id).isEmpty();
}

NoteKey Dispatcher::NewNoteKey(const QJsonObject& args) const {
    const NotesPart& notes = store_->coverNotes;
    const QJsonValue named = args.value(kFolderKey);
    const QString folder = named.isUndefined() ? NotesRoot() : named.toString();
    if (!notes.running) {
        qCDebug(lcDispatch) << "new_note: the cover's notes do not run; no key";
        return {};
    }
    if (!IsNotesFolder(notes, folder)) {
        qCDebug(lcDispatch).noquote() << "new_note:" << folder << "is no folder among the notes; no key";
        return {};
    }
    if (!noteKeyRule_) {
        qCWarning(lcDispatch) << "new_note: no key rule; no key";
        return {};
    }
    QSet<QString> ids;
    for (const NoteItem& item : notes.items) {
        if (!item.id.isEmpty()) {
            ids.insert(item.id);
        }
    }
    for (const OpenNote& open : notes.openNotes) {
        if (open.loading && !open.newId.isEmpty()) {
            ids.insert(open.newId);
        }
    }
    const NoteKey made = noteKeyRule_(folder, ids);
    if (made.key.isEmpty() || notes.items.contains(made.key) || notes.openNotes.contains(made.key)) {
        qCDebug(lcDispatch).noquote() << "new_note: the key rule gave" << made.key << "; not taken";
        return {};
    }
    qCDebug(lcDispatch).noquote() << "new_note: key" << made.key;
    return made;
}

void Dispatcher::OpenAgainAfterAMove(const Incoming& refused, const QString& key) {
    const auto open = store_->coverNotes.openNotes.constFind(key);
    if (open == store_->coverNotes.openNotes.cend() || !open->loadingId.isEmpty() ||
        (refused.reload ? open->loading : !open->loading)) {
        return;
    }
    qCDebug(lcDispatch).noquote() << "open_note id" << refused.id << "was for" << refused.requestKey
                                  << "; the open goes out again for" << key;
    Incoming again;
    again.body = QJsonObject{{kKeyKey, key}};
    if (refused.reload) {
        again.body.insert(QLatin1StringView("reload"), true);
    }
    if (refused.check) {
        again.body.insert(QLatin1StringView("check"), true);
    }
    Send(Source::Disk, disk::kOpenNote, again);
}

void Dispatcher::OnHaomaFrame(const QByteArray& frame) {
    const QJsonDocument doc = QJsonDocument::fromJson(frame);
    if (!doc.isObject()) {
        qCDebug(lcDispatch) << "in haoma: not a JSON object; dropped";
        return;
    }
    const QJsonObject obj = doc.object();
    const QString type = obj.value(QLatin1StringView("type")).toString();
    Incoming in;
    in.id = obj.value(QLatin1StringView("id")).toString();
    in.body = obj.value(QLatin1StringView("payload")).toObject();

    if (in.id.isEmpty()) {
        in.row = FindRow(Source::Haoma, Kind::Push, Utf8(type));
        if (in.row == nullptr) {
            qCDebug(lcDispatch) << "in haoma push" << type << ": no push row; dropped";
            return;
        }
        Take(*in.row, in);
        return;
    }

    const auto found = pending_.constFind(in.id);
    if (found == pending_.cend() || found->source != Source::Haoma) {
        qCDebug(lcDispatch) << "in haoma" << type << "id" << in.id << ": no request has this id; dropped";
        return;
    }
    in.request = found->name;
    pending_.erase(found);

    in.row = FindRow(Source::Haoma, Kind::Reply, Utf8(type));
    const Row* request = FindRow(Source::Haoma, Kind::Request, Utf8(in.request));
    const bool error = type == ToQString(wire::kError);
    const bool answers =
        error || (request != nullptr && std::ranges::any_of(request->links.Items(), [&](const Link& link) {
                      return link.source == Source::Haoma && ToQString(link.name) == type;
                  }));
    if (in.row == nullptr || !answers) {
        qCWarning(lcDispatch) << "in haoma" << type << "id" << in.id << "does not answer" << in.request
                              << "; dropped";
        return;
    }
    if (error) {
        qCDebug(lcDispatch) << "in haoma error id" << in.id << "for" << in.request << "code"
                            << in.body.value(QLatin1StringView("code")).toString();
    }
    Take(*in.row, in);
    const QString startedId = in.body.value(QLatin1StringView("call_id")).toString();
    if (!store_->calls.held.verb.isEmpty() && type == ToQString(wire::kCallStarted) &&
        calls::EndsDue(*store_).contains(startedId)) {
        SendCallEnds({startedId});
    }
    FollowCallHold();
}

void Dispatcher::OnKeeperLine(const QByteArray& line) {
    if (store_->session.keeperGone) {
        qCDebug(lcDispatch) << "in keeper: the keeper is gone; dropped";
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) {
        qCDebug(lcDispatch) << "in keeper: not a JSON object; dropped";
        return;
    }
    Incoming in;
    in.body = doc.object();
    in.staleAhead = !answersDue_.isEmpty() && staleAnswers_.contains(answersDue_.first());
    const QJsonValue event = in.body.value(QLatin1StringView("event"));
    if (!event.isUndefined()) {
        const QString name = event.toString();
        in.row = FindRow(Source::Keeper, Kind::Push, Utf8(name));
        if (in.row == nullptr) {
            qCDebug(lcDispatch) << "in keeper event" << name << ": no push row; dropped";
            return;
        }
        Take(*in.row, in);
        if (!IsMode(store_->lock.mode, keeper::kModeUnlocked)) {
            DropHeldTorPassword();
        }
        FollowCallHold();
        return;
    }

    in.id = in.body.value(QLatin1StringView("id")).toString();
    if (in.id.isEmpty()) {
        qCWarning(lcDispatch) << "in keeper: a reply with no id; one request will get no answer";
        return;
    }
    const auto found = pending_.constFind(in.id);
    if (found == pending_.cend() || found->source != Source::Keeper) {
        qCDebug(lcDispatch) << "in keeper id" << in.id << ": no request has this id; dropped";
        return;
    }
    in.request = found->name;
    in.pinFor = found->pinFor;
    pending_.erase(found);
    if (answersDue_.removeOne(in.id)) {
        in.stale = staleAnswers_.remove(in.id);
    }
    if (IsLockVerb(in.request)) {
        Move(*store_, screens::Event::LockAnswered);
    }

    const bool ok = in.body.value(QLatin1StringView("ok")).toBool();
    in.row = ok ? FindRow(Source::Keeper, Kind::Reply, Utf8(in.request))
                : FindRow(Source::Keeper, Kind::Reply, keeper::kErrorReply);
    if (in.row == nullptr) {
        qCWarning(lcDispatch) << "in keeper reply id" << in.id << "for" << in.request << ": no reply row; dropped";
    } else {
        Take(*in.row, in);
    }
    if (in.id == heldTorPasswordId_) {
        DropHeldTorPassword();
    }
    FollowCallHold();
}

void Dispatcher::OnDiskReply(const QJsonObject& reply) {
    Incoming in;
    in.body = reply;
    in.id = reply.value(QLatin1StringView("id")).toString();
    if (forgotten_.remove(in.id)) {
        qCDebug(lcDispatch) << "in disk id" << in.id << ": forgotten when the messenger opened; dropped";
        return;
    }
    const auto found = pending_.constFind(in.id);
    if (found == pending_.cend() || found->source != Source::Disk) {
        qCDebug(lcDispatch) << "in disk id" << in.id << ": no request has this id; dropped";
        return;
    }
    in.request = found->name;
    in.requestKey = found->key;
    in.reload = found->reload;
    in.check = found->check;
    pending_.erase(found);
    const bool open = in.request == ToQString(disk::kOpenNote);
    const QString openKey = open ? LoadingKey(store_->coverNotes, in.id) : QString();
    in.stale = open && openKey.isEmpty();

    const bool ok = reply.value(QLatin1StringView("ok")).toBool();
    in.row = ok ? FindRow(Source::Disk, Kind::Reply, Utf8(in.request))
                : FindRow(Source::Disk, Kind::Reply, disk::kErrorReply);
    if (in.row == nullptr) {
        qCWarning(lcDispatch) << "in disk reply id" << in.id << "for" << in.request << ": no reply row; dropped";
        return;
    }
    const bool save = in.request == ToQString(disk::kSaveNote);
    const bool writeBack = in.request == ToQString(disk::kWriteBack);
    Take(*in.row, in);
    if (open && !ok && !in.stale) {
        const QString code = reply.value(QLatin1StringView("error")).toString();
        if (openKey != in.requestKey && (!in.reload || code == ToQString(disk::kCodeNotFound))) {
            OpenAgainAfterAMove(in, openKey);
        } else if (in.reload && notesSink_.reloadRefused) {
            qCDebug(lcDispatch).noquote() << "reload" << openKey << "refused; goes to the screen";
            notesSink_.reloadRefused(QJsonObject{
                {kKeyKey, openKey}, {QLatin1StringView("code"), code}, {QLatin1StringView("check"), in.check}});
        }
    }
    if (open && ok && !in.stale) {
        if (notesSink_.opened) {
            qCDebug(lcDispatch).noquote() << "the note" << openKey << "goes to the screen";
            QJsonObject note{
                {kKeyKey, openKey},
                {QLatin1StringView("text"), reply.value(QLatin1StringView("text")).toString()},
                {QLatin1StringView("hash"), reply.value(QLatin1StringView("hash")).toString()},
                {QLatin1StringView("readOnly"), reply.value(QLatin1StringView("read_only")).toBool()},
                {QLatin1StringView("reason"), reply.value(QLatin1StringView("reason")).toString()},
                {QLatin1StringView("reload"), in.reload},
                {QLatin1StringView("check"), in.check},
                {QLatin1StringView("modified"), reply.value(QLatin1StringView("modified"))},
            };
            if (!in.reload && reply.contains(QLatin1StringView("draft"))) {
                note.insert(QLatin1StringView("draft"), reply.value(QLatin1StringView("draft")));
            }
            notesSink_.opened(note);
        } else {
            qCDebug(lcDispatch).noquote() << "the note" << openKey << ": no screen takes it";
        }
    }
    if (save || writeBack) {
        const char* word = save ? "save" : "write back";
        if (ok && notesSink_.saved) {
            qCDebug(lcDispatch).noquote() << word << in.id << "ok; goes to the screen";
            notesSink_.saved(QJsonObject{
                {QLatin1StringView("id"), in.id},
                {QLatin1StringView("revision"), reply.value(QLatin1StringView("revision"))},
                {QLatin1StringView("hash"), reply.value(QLatin1StringView("hash")).toString()},
                {QLatin1StringView("modified"), reply.value(QLatin1StringView("modified"))},
            });
        } else if (!ok && notesSink_.refused) {
            qCDebug(lcDispatch).noquote() << word << in.id << "refused; goes to the screen";
            notesSink_.refused(
                QJsonObject{{QLatin1StringView("id"), in.id},
                           {QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString()},
                           {QLatin1StringView("copy"), reply.value(QLatin1StringView("copy")).toString()}});
        }
    }
    if (in.request == ToQString(disk::kWriteDraft) && notesSink_.draft) {
        qCDebug(lcDispatch).noquote() << "draft" << in.id << (ok ? "ok" : "refused") << "; goes to the screen";
        QJsonObject draftReply{{QLatin1StringView("id"), in.id}, {QLatin1StringView("ok"), ok}};
        if (!ok) {
            draftReply.insert(QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString());
        }
        notesSink_.draft(draftReply);
    }
    if (in.request == ToQString(disk::kRestore) && notesSink_.restored) {
        qCDebug(lcDispatch).noquote() << "restore" << in.requestKey << (ok ? "ok" : "refused") << "; goes to the screen";
        QJsonObject restoredReply{{kKeyKey, in.requestKey}, {QLatin1StringView("ok"), ok}};
        if (!ok) {
            restoredReply.insert(QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString());
        }
        notesSink_.restored(restoredReply);
    }
    if (in.request == ToQString(disk::kReadNote) && notesSink_.read) {
        qCDebug(lcDispatch).noquote() << "read" << in.id << (ok ? "ok" : "refused") << "; goes to the screen";
        QJsonObject readReply{
            {QLatin1StringView("id"), in.id}, {QLatin1StringView("ok"), ok}, {kKeyKey, in.requestKey}};
        if (ok) {
            readReply.insert(QLatin1StringView("hash"), reply.value(QLatin1StringView("hash")).toString());
            readReply.insert(QLatin1StringView("modified"), reply.value(QLatin1StringView("modified")));
            readReply.insert(QLatin1StringView("text"), reply.value(QLatin1StringView("text")).toString());
        } else {
            readReply.insert(QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString());
        }
        notesSink_.read(readReply);
    }
    if (in.request == ToQString(disk::kSearchNotes) && notesSink_.search) {
        qCDebug(lcDispatch).noquote() << "search" << in.id << (ok ? "ok" : "refused") << "; goes to the screen";
        QJsonObject searchReply{{QLatin1StringView("id"), in.id}, {QLatin1StringView("ok"), ok}};
        if (ok) {
            searchReply.insert(QLatin1StringView("keys"), reply.value(QLatin1StringView("keys")));
        } else {
            searchReply.insert(QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString());
        }
        notesSink_.search(searchReply);
    }
    if (in.request == ToQString(disk::kAttachFile) && notesSink_.attached) {
        qCDebug(lcDispatch).noquote() << "attach" << in.id << (ok ? "ok" : "refused") << "; goes to the screen";
        QJsonObject attachedReply{{QLatin1StringView("id"), in.id}, {QLatin1StringView("ok"), ok}};
        if (ok) {
            attachedReply.insert(QLatin1StringView("path"), reply.value(QLatin1StringView("path")).toString());
            attachedReply.insert(QLatin1StringView("link"), reply.value(QLatin1StringView("link")).toString());
            attachedReply.insert(QLatin1StringView("label"), reply.value(QLatin1StringView("label")).toString());
            attachedReply.insert(QLatin1StringView("image"), reply.value(QLatin1StringView("image")));
        } else {
            attachedReply.insert(QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString());
        }
        notesSink_.attached(attachedReply);
    }
    if (in.request == ToQString(disk::kFindAttachment) && notesSink_.foundAttachment) {
        qCDebug(lcDispatch).noquote() << "find_attachment" << in.id << (ok ? "ok" : "refused") << "; goes to the screen";
        QJsonObject foundReply{{QLatin1StringView("id"), in.id}, {QLatin1StringView("ok"), ok}};
        if (ok) {
            foundReply.insert(QLatin1StringView("open"), reply.value(QLatin1StringView("open")).toString());
        } else {
            foundReply.insert(QLatin1StringView("code"), reply.value(QLatin1StringView("error")).toString());
        }
        notesSink_.foundAttachment(foundReply);
    }
}

void Dispatcher::OnAction(Source source, std::string_view name, const QJsonObject& args) {
    Incoming in;
    in.body = args;
    in.row = (source == Source::System || source == Source::Person) ? FindRow(source, Kind::Action, name)
                                                                    : nullptr;
    if (in.row == nullptr) {
        qCWarning(lcDispatch) << "in" << SourceWord(source) << "action" << ToQString(name)
                              << ": no action row; dropped";
        return;
    }
    if (source == Source::Person && name == person_actions::kNewNote) {
        in.body.remove(kKeyKey);
        in.body.remove(QLatin1StringView("id"));
        const NoteKey made = NewNoteKey(args);
        if (!made.key.isEmpty()) {
            in.body.insert(kKeyKey, made.key);
            in.body.insert(QLatin1StringView("id"), made.id);
        }
    }
    if (source == Source::Person && name == person_actions::kDuplicate) {
        in.body.remove(kToKey);
        in.body.remove(QLatin1StringView("id"));
        const QString key = args.value(kKeyKey).toString();
        const NoteItem* item = LiveItem(store_->coverNotes, key);
        if (item != nullptr && item->kind == NoteKind::Note && InNotes(store_->coverNotes, key)) {
            const NoteKey made = NewNoteKey({{kFolderKey, item->parent}});
            if (!made.key.isEmpty()) {
                in.body.insert(kToKey, made.key);
                in.body.insert(QLatin1StringView("id"), made.id);
            }
        }
    }
    if (source == Source::Person && name == person_actions::kReloadNote) {
        in.body.insert(QLatin1StringView("reload"), true);
    } else {
        in.body.remove(QLatin1StringView("check"));
    }
    if (source == Source::System && (name == system_events::kHaomaConnectionLost ||
                                     name == system_events::kHaomaConnectionMade)) {
        DropPending(Source::Haoma);
    } else if (source == Source::System && name == system_events::kKeeperGone) {
        DropPending(Source::Keeper);
    }
    actionAtMessenger_ = store_->lock.screen == screens::Screen::Messenger;
    Take(*in.row, in);
    actionAtMessenger_ = false;
    if (source == Source::System && name == system_events::kCallHoldTimeout) {
        const auto serial = static_cast<std::uint64_t>(args.value(QLatin1StringView("serial")).toInteger());
        if (serial != store_->calls.held.serial || store_->calls.held.verb.isEmpty()) {
            qCDebug(lcDispatch) << "call hold timer" << serial << ": no such hold; nothing to do";
        } else {
            ReleaseHeldLock("200 ms passed");
        }
    }
    if (source == Source::System && name == system_events::kCallWatchTick) {
        SendAutoEnds();
    }
    FollowCallHold();
}

void Dispatcher::Take(const Row& row, const Incoming& in) {
    const bool quiet = Quiet(row, in);
    if (!quiet) {
        LogIn(row, in);
    }

    if (row.kind == Kind::Reply && row.state.Empty() && !row.links.Empty()) {
        qCDebug(lcDispatch) << "only confirms" << in.request << "; a push carries the change";
    }

    if (row.state.Empty()) {
        if (row.then.Empty() && row.links.Empty()) {
            qCDebug(lcDispatch) << "no state; nothing to do";
        }
    } else {
        const Handler handle = FindHandler(row.source, row.kind, row.name);
        if (handle == nullptr) {
            qCDebug(lcDispatch).noquote() << "no handler yet";
            if (row.kind != Kind::Action) {
                return;
            }
        } else if (handle(*store_, in)) {
            if (quiet && !Silent(row)) {
                LogIn(row, in);
            }
            if (!Silent(row)) {
                qCDebug(lcDispatch) << "state changed";
            }
            PartSet parts = row.state;
            ViewSet views = row.views;
            if (StopCoverNotesAtMessenger()) {
                parts = parts | Part::CoverNotes;
                views = views | View::Cover;
            }
            if (listener_) {
                listener_(parts, views);
            }
        }
    }
    MarkStaleAnswers();

    const auto& sends = row.kind == Kind::Action ? row.links.Items() : row.then.Items();
    const auto sendsHaoma = [&sends](std::string_view name) {
        return std::ranges::any_of(
            sends, [name](const Link& link) { return link.source == Source::Haoma && link.name == name; });
    };
    if (sendsHaoma(wire::kClientFocus)) {
        read_gate::Follow(*store_, sendsHaoma(wire::kMarkRead));
    }
    for (const Link& link : sends) {
        Send(link.source, link.name, in);
    }
}

void Dispatcher::Send(Source source, std::string_view name, const Incoming& trigger) {
    if (source == Source::Haoma && name == wire::kSetTorPassword) {
        SendHeldTorPassword(trigger);
        return;
    }
    if (source == Source::Keeper && HoldForCalls(name, trigger)) {
        return;
    }
    const Builder build = FindBuilder(source, name);
    const Row* row = FindRow(source, Kind::Request, name);
    if (build == nullptr || row == nullptr) {
        if (source == Source::Disk) {
            qCDebug(lcDispatch).noquote() << "out disk" << ToQString(name) << ": the screen sends it with the text";
        } else {
            qCDebug(lcDispatch).noquote() << "out" << SourceWord(source) << ToQString(name) << ": no builder yet";
        }
        return;
    }
    const std::optional<QJsonObject> payload = build(*store_, trigger);
    if (source == Source::Haoma && name == wire::kSendFile && !payload) {
        store_->timeline.fileAsk.reset();
    }
    if (!payload) {
        qCDebug(lcDispatch).noquote() << "out" << SourceWord(source) << ToQString(name) << ": not sent now";
        return;
    }
    const bool reload = name == disk::kOpenNote && trigger.body.value(QLatin1StringView("reload")).toBool();
    const bool check = name == disk::kOpenNote && trigger.body.value(QLatin1StringView("check")).toBool();
    const QString id = Write(*row, *payload, reload, check);
    if (source == Source::Haoma &&
        (name == wire::kStartCall || name == wire::kRespondCall || name == wire::kCallControl)) {
        calls::Sent(*store_, {.requestId = id, .payload = *payload});
    }
    if (source == Source::Haoma && name == wire::kListTimeline) {
        chats::PageSent(*store_, id);
    }
    if (source == Source::Keeper && name == keeper::kResetTor && !id.isEmpty()) {
        status::ResetSent(*store_, id);
    }
    if (source == Source::Keeper && name == keeper::kExportLogs && !id.isEmpty()) {
        status::ExportSent(*store_, id, *payload);
    }
    if (source == Source::Keeper && name == keeper::kWriteNoticeSnooze && !id.isEmpty()) {
        status::SnoozeSent(*store_, id);
    }
    if (source == Source::Keeper &&
        (name == keeper::kResetTor || name == keeper::kExportLogs || name == keeper::kWriteNoticeSnooze) &&
        !id.isEmpty() && listener_) {
        listener_(Part::Status, View::StatusTab);
    }
    if (source == Source::Haoma && name == wire::kChatSearch) {
        chat_search::Sent(*store_, id);
    }
    if (source == Source::Haoma && name == wire::kSendText) {
        qCDebug(lcDispatch) << "send_text id" << id << "for text" << store_->timeline.sendAsk.value_or(0);
        TextOut(store_->timeline, id);
    }
    if (source == Source::Haoma && (name == wire::kSendDelete || name == wire::kSendReaction)) {
        qCDebug(lcDispatch).noquote() << ToQString(name) << "id" << id << "for msg"
                                      << payload->value(QLatin1StringView("target_msg_id")).toString();
    }
    if (source == Source::Haoma && name == wire::kSendEdit && send::EditSent(*store_, id) && listener_) {
        listener_(Part::Drafts, View::Timeline);
    }
    if (source == Source::Haoma && name == wire::kOpenFile) {
        files::OpenSent(*store_, FileAtOf(trigger), id);
    }
    if (source == Source::Haoma && name == wire::kSaveFile) {
        files::SaveSent(*store_, SaveAtOf(trigger), id);
    }
    if (source == Source::Haoma && name == wire::kImageStream &&
        files::ImageSent(*store_,
                         {.chatId = payload->value(QLatin1StringView("chat_id")).toString(),
                          .msgId = payload->value(QLatin1StringView("msg_id")).toString()},
                         id) &&
        listener_) {
        listener_(Part::Files, View::Timeline);
    }
    if (source == Source::Haoma && name == wire::kSendFile && files::FileOut(*store_, id) && listener_) {
        listener_(Part::Timeline | Part::Files, View::Timeline);
    }
    if (source == Source::Haoma && name == wire::kListFiles && files::ListSent(*store_, id) && listener_) {
        listener_(Part::Files, View::Timeline);
    }
    if (source == Source::Haoma && name == wire::kWipeOpenTransient && files::WipeSent(*store_, id)) {
        Send(source, name, trigger);
        return;
    }
    if (source == Source::Haoma && name == wire::kClientFocus) {
        read_gate::FocusSent(*store_);
    }
    if (source == Source::Haoma && name == wire::kMarkRead) {
        read_gate::MarkSent(*store_);
    }
    if (source == Source::Haoma && name == wire::kEnsureChat) {
        contacts::EnsureSent(*store_, id);
        if (id.isEmpty() && listener_) {
            listener_(Part::Contacts, View::ContactsTab);
        }
    }
    if (source == Source::Haoma && name == wire::kGetPeerFingerprint) {
        contacts::FingerprintSent(*store_, id);
        if (id.isEmpty() && listener_) {
            listener_(Part::Contacts, View::ContactPage);
        }
    }
    if (source == Source::Haoma && contacts::Sent(*store_, name, id, *payload) && listener_) {
        listener_(Part::Contacts, View::ContactPage);
    }
    if (source == Source::Haoma && inherited::Written(*store_, name, id, Now()) && id.isEmpty() && listener_) {
        listener_(Part::Contacts | Part::LinkedDevices, View::ContactsTab);
    }
    if (source == Source::Haoma && invites::Written(*store_, name, id, *payload, NowMs()) && id.isEmpty() &&
        listener_) {
        listener_(Part::Invites, View::AddContact);
    }
    if (source == Source::Haoma && invitations::Written(*store_, name, id, Now()) && id.isEmpty() && listener_) {
        listener_(Part::Invites, View::ContactsTab);
    }
    if (source == Source::Haoma && devicelink::Written(*store_, name, id, NowMs()) && id.isEmpty() && listener_) {
        listener_(Part::LinkedDevices, View::Settings);
    }
    if (source == Source::Haoma && wipe::Written(*store_, name, id, NowMs()) && listener_) {
        listener_(Part::Erase, View::Settings);
    }
    if (source == Source::Keeper && name == keeper::kErase) {
        wipe::EraseWritten(*store_);
    }
    if (settings_draft::Sent(*store_, name, id) && listener_) {
        listener_(Part::Drafts, View::Settings);
    }
}

QString Dispatcher::Request(Source source, std::string_view name, const QJsonObject& args) {
    if (source == Source::Keeper &&
        (name == keeper::kCheckPin || name == keeper::kUnlock || name == keeper::kChangePin ||
         name == keeper::kChangePassphrase || name == keeper::kWriteTorPassword)) {
        qCWarning(lcDispatch).noquote()
            << "out keeper" << ToQString(name) << ": a secret goes only through RequestSecret; not sent";
        return {};
    }
    if (source == Source::Haoma && name == wire::kSetTorPassword) {
        qCWarning(lcDispatch) << "out haoma set_tor_password: only write_tor_password's reply sends it; not sent";
        return {};
    }
    const bool peer = source == Source::Haoma || source == Source::Keeper || source == Source::Disk;
    const Row* row = peer ? FindRow(source, Kind::Request, name) : nullptr;
    if (row == nullptr) {
        qCWarning(lcDispatch).noquote() << "out" << SourceWord(source) << ToQString(name)
                                        << ": no request row; not sent";
        return {};
    }
    if (source == Source::Disk && FindBuilder(source, name) != nullptr) {
        qCWarning(lcDispatch).noquote() << "out disk" << ToQString(name) << ": an action sends it; not sent";
        return {};
    }
    if (source == Source::Keeper && IsLockVerb(ToQString(name))) {
        qCWarning(lcDispatch).noquote() << "out keeper" << ToQString(name) << ": an action sends it; not sent";
        return {};
    }
    if (source == Source::Haoma && (inherited::Unwanted(*store_, name) || invites::Unwanted(*store_, name) ||
                                    invitations::Unwanted(*store_, name) || devicelink::Unwanted(*store_, name))) {
        qCWarning(lcDispatch).noquote() << "out haoma" << ToQString(name) << ": only its want sends it; not sent";
        return {};
    }
    if (source == Source::Disk && name == disk::kSaveNote) {
        const QString key = args.value(kKeyKey).toString();
        const NotesPart& notes = store_->coverNotes;
        const auto open = notes.openNotes.constFind(key);
        const bool sendable =
            open != notes.openNotes.cend() && !open->loading && !open->readOnly && InNotes(notes, key);
        if (!sendable) {
            qCDebug(lcDispatch).noquote() << "save_note" << key
                                          << ": not open, loaded, writable and under notes/; not sent";
            return {};
        }
    }
    if (source == Source::Disk && name == disk::kWriteBack) {
        const QString key = args.value(kKeyKey).toString();
        const NotesPart& notes = store_->coverNotes;
        const auto open = notes.openNotes.constFind(key);
        const auto item = notes.items.constFind(key);
        const bool sendable = open != notes.openNotes.cend() && !open->loading && !open->readOnly &&
                              InNotes(notes, key) && item != notes.items.cend() && item->state == NoteState::Gone;
        if (!sendable) {
            qCDebug(lcDispatch).noquote() << "write_back" << key
                                          << ": not an open, loaded, writable, gone note under notes/; not sent";
            return {};
        }
    }
    if (source == Source::Disk && name == disk::kReadNote) {
        const QString key = args.value(kKeyKey).toString();
        if (!IsReadable(store_->coverNotes, key)) {
            qCDebug(lcDispatch).noquote() << "read_note" << key << ": is no note under notes/ or trash/; not sent";
            return {};
        }
    }
    const QString id = Write(*row, args);
    if (source == Source::Haoma) {
        inherited::Written(*store_, name, id, Now());
        if (devicelink::Written(*store_, name, id, NowMs()) && id.isEmpty() && listener_) {
            listener_(Part::LinkedDevices, View::Settings);
        }
        if (invitations::Written(*store_, name, id, Now()) && id.isEmpty() && listener_) {
            listener_(Part::Invites, View::ContactsTab);
        }
    }
    return id;
}

bool Dispatcher::ScanPending() const {
    for (const Pending& pending : pending_) {
        if (pending.source == Source::Disk && pending.name == ToQString(disk::kScan)) {
            return true;
        }
    }
    return false;
}

QString Dispatcher::WriteDisk(std::string_view name, const QJsonObject& payload, bool reload, bool check) {
    if (!store_->coverNotes.running) {
        qCDebug(lcDispatch).noquote() << "out disk" << ToQString(name) << ": the cover's notes do not run; not sent";
        return {};
    }
    const bool scan = name == disk::kScan;
    if (scan && ScanPending()) {
        qCDebug(lcDispatch) << "out disk scan: a scan is pending; not sent";
        return {};
    }
    const QString id = QStringLiteral("d%1").arg(nextDiskId_++);
    const QString key = payload.value(name == disk::kDuplicate ? kToKey : kKeyKey).toString();
    if (name == disk::kOpenNote) {
        const auto open = store_->coverNotes.openNotes.find(key);
        if (open != store_->coverNotes.openNotes.end()) {
            open->loadingId = id;
        }
    }
    pending_.insert(id, Pending{Source::Disk, ToQString(name), key, reload, check});
    QJsonObject request{{QLatin1StringView("id"), id}, {QLatin1StringView("verb"), ToQString(name)}};
    if (!payload.isEmpty()) {
        request.insert(QLatin1StringView("args"), payload);
    }
    if (reload) {
        request.insert(QLatin1StringView("reload"), true);
    }
    if (check) {
        request.insert(QLatin1StringView("check"), true);
    }
    if (!scan) {
        qCDebug(lcDispatch).noquote() << "out disk request" << ToQString(name) << "id" << id;
    }
    outbox_->ToDisk(request);
    return id;
}

bool Dispatcher::StopCoverNotesAtMessenger() {
    if (store_->lock.screen != screens::Screen::Messenger || !store_->coverNotes.running) {
        return false;
    }
    qCDebug(lcDispatch) << "the messenger opened: the cover's notes stop";
    const std::uint64_t treeRev = store_->coverNotes.treeRev + (store_->coverNotes.items.isEmpty() ? 0 : 1);
    store_->coverNotes = NotesPart{};
    store_->coverNotes.treeRev = treeRev;
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->source == Source::Disk) {
            qCDebug(lcDispatch) << "forget disk request" << it->name << "id" << it.key();
            forgotten_.insert(it.key());
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
    return true;
}

QString Dispatcher::Write(const Row& row, const QJsonObject& payload, bool reload, bool check) {
    const Source source = row.source;
    const std::string_view name = row.name;
    if (source == Source::Disk) {
        return WriteDisk(name, payload, reload, check);
    }
    const bool replies = !row.links.Empty();

    if (source == Source::Haoma) {
        if (!store_->session.haomaConnected) {
            qCDebug(lcDispatch).noquote() << "out haoma" << ToQString(name) << ": haoma is not connected; not sent";
            return {};
        }
        QJsonObject frame{{QLatin1StringView("type"), ToQString(name)}};
        QString id;
        if (replies) {
            id = QStringLiteral("h-%1").arg(nextHaomaId_++);
            frame.insert(QLatin1StringView("id"), id);
            pending_.insert(id, Pending{source, ToQString(name), QString()});
        }
        if (!payload.isEmpty()) {
            frame.insert(QLatin1StringView("payload"), payload);
        }
        qCDebug(lcDispatch).noquote() << "out haoma request" << ToQString(name) << "id" << id;
        outbox_->ToHaoma(QJsonDocument(frame).toJson(QJsonDocument::Compact));
        return id;
    }

    const QString id = StartKeeperRequest(source, name);
    if (id.isEmpty()) {
        return {};
    }
    QJsonObject line{{QLatin1StringView("id"), id}, {QLatin1StringView("verb"), ToQString(name)}};
    if (!payload.isEmpty()) {
        line.insert(QLatin1StringView("args"), payload);
    }
    QByteArray bytes = QJsonDocument(line).toJson(QJsonDocument::Compact);
    bytes.append('\n');
    outbox_->ToKeeper(bytes);
    return id;
}

QString Dispatcher::StartKeeperRequest(Source source, std::string_view verb) {
    if (store_->session.keeperGone) {
        qCDebug(lcDispatch).noquote() << "out keeper" << ToQString(verb) << ": the keeper is gone; not sent";
        return {};
    }
    const QString id = QStringLiteral("k-%1").arg(nextKeeperId_++);
    pending_.insert(id, Pending{source, ToQString(verb), QString()});
    if (verb == keeper::kCheckPin || verb == keeper::kUnlock) {
        answersDue_.append(id);
    }
    qCDebug(lcDispatch).noquote() << "out keeper request" << ToQString(verb) << "id" << id;
    if (IsLockVerb(ToQString(verb))) {
        if (heldLockMoved_) {
            heldLockMoved_ = false;
        } else {
            Move(*store_, screens::Event::LockSent);
        }
        DropHeldTorPassword();
    }
    return id;
}

QString Dispatcher::RequestSecret(std::string_view verb, const SecretText& secret) {
    if (verb == keeper::kWriteTorPassword) {
        DropHeldTorPassword();
        const QString id = WriteSecretLine(verb, {SecretArg{"password", &secret}});
        if (id.isEmpty() || !store_->session.systemTor) {
            return id;
        }
        if (heldTorPassword_.CopyFrom(secret)) {
            heldTorPasswordId_ = id;
        } else {
            qCWarning(lcDispatch) << "write_tor_password id" << id << ": the password is too long to hold for haoma";
        }
        return id;
    }
    if (verb != keeper::kCheckPin && verb != keeper::kUnlock) {
        qCWarning(lcDispatch).noquote() << "out keeper" << ToQString(verb) << ": no secret verb; not sent";
        return {};
    }
    const std::string_view key = verb == keeper::kCheckPin ? std::string_view("pin") : std::string_view("passphrase");
    return WriteSecretLine(verb, {SecretArg{key, &secret}});
}

QString Dispatcher::RequestSecretChange(std::string_view verb, const SecretText& current, const SecretText& next) {
    if (verb != keeper::kChangePin && verb != keeper::kChangePassphrase) {
        qCWarning(lcDispatch).noquote() << "out keeper" << ToQString(verb) << ": no secret change verb; not sent";
        return {};
    }
    return WriteSecretLine(verb, {SecretArg{"old", &current}, SecretArg{"new", &next}});
}

namespace {

constexpr std::size_t kLongestEscape = 6;
constexpr std::string_view kMidKey = "\":\"";
constexpr std::size_t kPerArg = 4 + kMidKey.size();

class SecretJson {
   public:
    explicit SecretJson(std::size_t most) { line_.reserve(most); }
    ~SecretJson() { ::explicit_bzero(line_.data(), line_.capacity()); }
    SecretJson(const SecretJson&) = delete;
    SecretJson& operator=(const SecretJson&) = delete;
    SecretJson(SecretJson&&) = delete;
    SecretJson& operator=(SecretJson&&) = delete;

    void Put(std::string_view text) { line_.insert(line_.end(), text.begin(), text.end()); }
    void Put(char byte) { line_.push_back(byte); }
    void PutArg(std::string_view key, const SecretText& secret) {
        static constexpr char kFirstPlain = 0x20;
        static constexpr std::string_view kHex = "0123456789abcdef";
        static constexpr int kNibbleBits = 4;
        static constexpr unsigned kNibbleMask = 0xF;
        Put('"');
        Put(key);
        Put(kMidKey);
        for (const char byte : secret.View()) {
            const auto value = static_cast<unsigned char>(byte);
            if (byte == '"' || byte == '\\') {
                Put('\\');
                Put(byte);
            } else if (value < static_cast<unsigned char>(kFirstPlain)) {
                Put("\\u00");
                Put(kHex.at((value >> kNibbleBits) & kNibbleMask));
                Put(kHex.at(value & kNibbleMask));
            } else {
                Put(byte);
            }
        }
        Put('"');
    }
    [[nodiscard]] QByteArray Bytes() const {
        return QByteArray::fromRawData(line_.data(), static_cast<qsizetype>(line_.size()));
    }

   private:
    std::vector<char> line_;
};

std::string_view BytesView(const QByteArray& bytes) {
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

}  

QString Dispatcher::RequestWipePin(const SecretText& pin) {
    if (store_->wipe.step != WipeStep::PinWanted) {
        qCDebug(lcDispatch) << "out keeper check_pin for the Erase block: no press wants it; not sent";
        return {};
    }
    const QString id = WriteSecretLine(keeper::kCheckPin, {SecretArg{"pin", &pin}});
    if (const auto found = pending_.find(id); found != pending_.end()) {
        found->pinFor = PinCheckFor::Wipe;
    }
    wipe::PinSent(*store_, id);
    if (listener_) {
        listener_(Part::Erase, View::Settings);
    }
    return id;
}

QString Dispatcher::RequestPanicConsentPin(const SecretText& pin) {
    if (store_->panicConsent.step != ConsentStep::PinWanted) {
        qCDebug(lcDispatch) << "out keeper check_pin for the panic consent: no press wants it; not sent";
        return {};
    }
    const QString id = WriteSecretLine(keeper::kCheckPin, {SecretArg{"pin", &pin}});
    if (const auto found = pending_.find(id); found != pending_.end()) {
        found->pinFor = PinCheckFor::PanicConsent;
    }
    panic_consent::PinSent(*store_, id);
    if (listener_) {
        listener_(Part::Erase, View::Settings);
    }
    return id;
}

QString Dispatcher::WriteSecretLine(std::string_view verb, std::initializer_list<SecretArg> args) {
    const QString id = StartKeeperRequest(Source::Keeper, verb);
    if (id.isEmpty()) {
        return {};
    }
    const QByteArray idUtf8 = id.toUtf8();

    static constexpr std::string_view kHead = "{\"id\":\"";
    static constexpr std::string_view kMidId = "\",\"verb\":\"";
    static constexpr std::string_view kMidVerb = "\",\"args\":{";
    static constexpr std::string_view kTail = "}}\n";

    std::size_t size = kHead.size() + static_cast<std::size_t>(idUtf8.size()) + kMidId.size() + verb.size() +
                       kMidVerb.size() + kTail.size();
    for (const SecretArg& arg : args) {
        size += kPerArg + arg.key.size() + (kLongestEscape * arg.secret->Size());
    }
    SecretJson line(size);
    line.Put(kHead);
    line.Put(BytesView(idUtf8));
    line.Put(kMidId);
    line.Put(verb);
    line.Put(kMidVerb);
    bool first = true;
    for (const SecretArg& arg : args) {
        if (!first) {
            line.Put(',');
        }
        first = false;
        line.PutArg(arg.key, *arg.secret);
    }
    line.Put(kTail);
    outbox_->ToKeeper(line.Bytes());
    return id;
}

void Dispatcher::SendHeldTorPassword(const Incoming& trigger) {
    if (heldTorPasswordId_.isEmpty() || trigger.id != heldTorPasswordId_) {
        qCDebug(lcDispatch) << "out haoma set_tor_password: no password held for this reply (haomad's own tor); "
                               "not sent";
        return;
    }
    if (!store_->session.haomaConnected) {
        qCDebug(lcDispatch) << "out haoma set_tor_password: haoma is not connected; not sent";
        DropHeldTorPassword();
        return;
    }
    const QString id = QStringLiteral("h-%1").arg(nextHaomaId_++);
    pending_.insert(id, Pending{Source::Haoma, ToQString(wire::kSetTorPassword), QString()});
    const QByteArray idUtf8 = id.toUtf8();

    static constexpr std::string_view kHead = "{\"type\":\"";
    static constexpr std::string_view kMidType = "\",\"id\":\"";
    static constexpr std::string_view kMidId = "\",\"payload\":{";
    static constexpr std::string_view kTail = "}}";
    static constexpr std::string_view kKey = "password";

    const std::size_t size = kHead.size() + wire::kSetTorPassword.size() + kMidType.size() +
                             static_cast<std::size_t>(idUtf8.size()) + kMidId.size() + kPerArg + kKey.size() +
                             (kLongestEscape * heldTorPassword_.Size()) + kTail.size();
    {
        SecretJson frame(size);
        frame.Put(kHead);
        frame.Put(wire::kSetTorPassword);
        frame.Put(kMidType);
        frame.Put(BytesView(idUtf8));
        frame.Put(kMidId);
        frame.PutArg(kKey, heldTorPassword_);
        frame.Put(kTail);
        qCDebug(lcDispatch).noquote() << "out haoma request set_tor_password id" << id;
        outbox_->ToHaoma(frame.Bytes());
    }
    DropHeldTorPassword();
}

void Dispatcher::DropHeldTorPassword() {
    if (!heldTorPasswordId_.isEmpty()) {
        qCDebug(lcDispatch) << "held Tor password of id" << heldTorPasswordId_ << "zeroed";
    }
    heldTorPasswordId_.clear();
    heldTorPassword_.Clear();
}

void Dispatcher::CountLockSent() {
    Move(*store_, screens::Event::LockSent);
    DropHeldTorPassword();
}

bool Dispatcher::IsLock(const QString& verb) { return IsLockVerb(verb); }

const Row* Dispatcher::RowOf(Source source, Kind kind, std::string_view name) { return FindRow(source, kind, name); }

void Dispatcher::MarkStaleAnswers() {
    const LockPart& lock = store_->lock;
    if (lock.pinChecks > 0 || lock.screen == screens::Screen::Unlocking) {
        return;
    }
    for (const QString& id : std::as_const(answersDue_)) {
        if (!staleAnswers_.contains(id)) {
            qCDebug(lcDispatch) << "request id" << id << "no longer waited for";
            staleAnswers_.insert(id);
        }
    }
}

void Dispatcher::DropPending(Source source) {
    if (source == Source::Keeper) {
        answersDue_.clear();
        staleAnswers_.clear();
        DropHeldTorPassword();
    }
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->source == source) {
            qCDebug(lcDispatch) << "drop request" << it->name << "id" << it.key() << ": no reply will come";
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
}

}  
