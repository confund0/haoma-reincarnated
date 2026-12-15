
#include "src/core/wipe.h"

#include <QLoggingCategory>

#include "src/core/clipboard.h"
#include "src/core/events_map.h"

namespace haoma::desktop::wipe {
namespace {

Q_LOGGING_CATEGORY(lcWipe, "haoma.wipe")

int StepTag(WipeStep step) { return static_cast<int>(step); }

void End(WipePart& part, const char* note) {
    part.step = WipeStep::None;
    part.pinCheckId.clear();
    part.ask = AskOut{};
    part.note = QString::fromUtf8(note);
}

bool AskMatches(const WipePart& part, const QString& requestId) {
    return part.step == WipeStep::Out && !requestId.isEmpty() && part.ask.id == requestId;
}

bool PinMatches(const WipePart& part, const QString& requestId) {
    return part.step == WipeStep::PinOut && !requestId.isEmpty() && part.pinCheckId == requestId;
}

}  

bool Busy(const WipePart& part) { return part.step != WipeStep::None; }

QString DestroySentence(const QString& reason) {
    const QString stated = reason.trimmed();
    return QStringLiteral("This device is being erased: %1")
        .arg(stated.isEmpty() ? QString::fromUtf8(kDestroyReasonUnstated) : stated);
}

bool Press(Store& store, const QString& word) {
    WipePart& part = store.wipe;
    if (Busy(part)) {
        qCDebug(lcWipe) << "press ignored; step" << StepTag(part.step) << "is out";
        return false;
    }
    if (word.trimmed() != QLatin1StringView(kConfirmWord)) {
        qCDebug(lcWipe) << "refused: the confirmation word was wrong; the PIN was not read";
        End(part, kWrongWord);
        return true;
    }
    if (store.session.keeperGone) {
        qCDebug(lcWipe) << "refused: no keeper to check the PIN";
        End(part, kNoUnlockCheck);
        return true;
    }
    if (!store.session.haomaConnected) {
        qCDebug(lcWipe) << "refused: haoma not connected";
        End(part, kNoDaemon);
        return true;
    }
    part.step = WipeStep::PinWanted;
    part.note.clear();
    qCDebug(lcWipe) << "the word is right; the PIN goes to the keeper";
    return true;
}

bool PinSent(Store& store, const QString& requestId) {
    WipePart& part = store.wipe;
    if (part.step != WipeStep::PinWanted) {
        return false;
    }
    if (requestId.isEmpty()) {
        qCDebug(lcWipe) << "refused: the PIN check was not sent";
        End(part, kNoUnlockCheck);
        return true;
    }
    part.step = WipeStep::PinOut;
    part.pinCheckId = requestId;
    qCDebug(lcWipe) << "PIN check out:" << requestId;
    return true;
}

bool PinChecked(Store& store, const QString& requestId, bool match) {
    WipePart& part = store.wipe;
    if (!PinMatches(part, requestId)) {
        qCDebug(lcWipe) << "check_pin" << requestId << "no longer waited for; dropped";
        return false;
    }
    if (!match) {
        qCDebug(lcWipe) << "refused: the PIN was wrong";
        End(part, kWrongPin);
        return true;
    }
    part.step = WipeStep::Wanted;
    part.pinCheckId.clear();
    qCDebug(lcWipe) << "both answers accepted; asking the daemon to erase this device";
    return true;
}

bool PinRefused(Store& store, const QString& requestId) {
    WipePart& part = store.wipe;
    if (!PinMatches(part, requestId)) {
        return false;
    }
    qCDebug(lcWipe) << "refused: the keeper could not check the PIN";
    End(part, kNoUnlockCheck);
    return true;
}

std::optional<QJsonObject> WipeRequest(const Store& store) {
    if (store.wipe.step != WipeStep::Wanted) {
        return std::nullopt;
    }
    return QJsonObject();
}

bool Written(Store& store, std::string_view request, const QString& requestId, qint64 nowMs) {
    WipePart& part = store.wipe;
    if (request != wire::kWipeDevice || part.step != WipeStep::Wanted) {
        return false;
    }
    if (requestId.isEmpty()) {
        qCDebug(lcWipe) << "wipe_device not sent";
        End(part, kNoDaemon);
        return true;
    }
    part.step = WipeStep::Out;
    part.ask = AskOut{.id = requestId, .sentAt = nowMs};
    part.note = QString::fromUtf8(kAsking);
    qCDebug(lcWipe) << "wipe_device out:" << requestId;
    return true;
}

bool Answered(Store& store, const QString& requestId, const QJsonObject& body) {
    WipePart& part = store.wipe;
    if (!AskMatches(part, requestId)) {
        qCDebug(lcWipe) << "device_wiping" << requestId << "not the block's; dropped";
        return false;
    }
    if (!body.value(QLatin1StringView("started")).toBool()) {
        qCDebug(lcWipe) << "the daemon says the erasure did not start; this device is unchanged";
        End(part, kRefused);
        return true;
    }
    qCDebug(lcWipe) << "the erasure has started";
    part.step = WipeStep::Started;
    part.ask = AskOut{};
    part.note = QString::fromUtf8(kStarted);
    return true;
}

bool Refused(Store& store, const Refusal& refusal) {
    WipePart& part = store.wipe;
    if (!AskMatches(part, refusal.requestId)) {
        return false;
    }
    if (refusal.code == QLatin1StringView("no_answer")) {
        qCDebug(lcWipe) << "wipe_device got no answer; the erase may have started";
        End(part, kNoAnswer);
        return true;
    }
    qCDebug(lcWipe) << "the daemon refused the request; this device is unchanged:" << refusal.code;
    End(part, kRefused);
    return true;
}

bool Tick(Store& store, qint64 nowMs) {
    WipePart& part = store.wipe;
    if (part.step != WipeStep::Out || nowMs - part.ask.sentAt < kAskTimeoutMs) {
        return false;
    }
    qCDebug(lcWipe) << "wipe_device timed out; the erase may have started";
    End(part, kNoAnswer);
    return true;
}

bool TimerWanted(const Store& store) { return store.wipe.step == WipeStep::Out; }

bool ConnectionLost(Store& store) {
    WipePart& part = store.wipe;
    if (part.step == WipeStep::Wanted) {
        qCDebug(lcWipe) << "haoma went before wipe_device; nothing was sent";
        End(part, kNoDaemon);
        return true;
    }
    if (part.step != WipeStep::Out) {
        return false;
    }
    qCDebug(lcWipe) << "wipe_device lost with the connection; the erase may have started";
    End(part, kNoAnswer);
    return true;
}

bool TakeLock(Store& store, bool haomaStops) {
    WipePart& part = store.wipe;
    if (haomaStops) {
        if (part == WipePart{}) {
            return false;
        }
        qCDebug(lcWipe) << "dropped at a lock that stops haoma; step" << StepTag(part.step);
        part = WipePart{};
        return true;
    }
    if (part.step != WipeStep::PinWanted && part.step != WipeStep::PinOut && part.step != WipeStep::Wanted) {
        return false;
    }
    qCDebug(lcWipe) << "dropped at a lock before it went; step" << StepTag(part.step);
    part = WipePart{};
    return true;
}

bool KeeperGone(Store& store) {
    WipePart& part = store.wipe;
    if (part.step != WipeStep::PinWanted && part.step != WipeStep::PinOut) {
        return false;
    }
    qCDebug(lcWipe) << "the keeper went with the PIN check out";
    End(part, kNoUnlockCheck);
    return true;
}

bool TakeDestroy(Store& store, const QJsonObject& body) {
    SessionPart& session = store.session;
    const QString eraseId = body.value(QLatin1StringView("erase_id")).toString();
    const QString eraseTag = eraseId.size() > 8 ? eraseId.left(8) + QStringLiteral("…") : eraseId;
    if (session.beingDestroyed) {
        qCDebug(lcWipe).noquote() << "destroy_device again while the teardown runs; ignored erase_id=" + eraseTag;
        return false;
    }
    qCDebug(lcWipe).noquote() << "destroy_device received; the sentence shows, the keeper stops haoma erase_id=" +
                                     eraseTag;
    session.beingDestroyed = true;
    session.destroySentence = DestroySentence(body.value(QLatin1StringView("reason")).toString());
    session.eraseWanted = true;
    clipboard::TakeLock(store);
    return true;
}

std::optional<QJsonObject> EraseRequest(const Store& store) {
    if (!store.session.eraseWanted) {
        return std::nullopt;
    }
    return QJsonObject();
}

bool EraseWritten(Store& store) {
    if (!store.session.eraseWanted) {
        return false;
    }
    store.session.eraseWanted = false;
    qCDebug(lcWipe) << "the keeper's erase went";
    return true;
}

bool EraseRefused(Store& store) {
    SessionPart& session = store.session;
    if (!session.beingDestroyed) {
        return false;
    }
    qCWarning(lcWipe) << "the keeper refused the erase; the destroy is forgotten";
    session.beingDestroyed = false;
    session.destroySentence.clear();
    session.eraseWanted = false;
    return true;
}

bool TakeErased(Store& store) {
    bool changed = false;
    SessionPart& session = store.session;
    if (session.beingDestroyed || !session.destroySentence.isEmpty() || session.eraseWanted) {
        session.beingDestroyed = false;
        session.destroySentence.clear();
        session.eraseWanted = false;
        changed = true;
    }
    if (store.wipe != WipePart{}) {
        store.wipe = WipePart{};
        changed = true;
    }
    SettingsPart& settings = store.settings;
    const SettingsPart before = settings;
    settings.vaultFields = {};
    settings.pinSet = false;
    settings.torPasswordSet = false;
    settings.presets = {};
    settings.vaultFieldsRead = false;
    settings.readRefusedCode.clear();
    settings.actionAnswerId.clear();
    settings.actionAnswerCode.clear();
    settings.actionAnswerVaultCopy = true;
    settings.selfNick.clear();
    settings.selfNickIsDefault = false;
    settings.chatFontScale = 0.0;
    settings.defaultRetentionSec = 0;
    settings.defaultSendReceipts = false;
    settings.welcomed = false;
    settings.synced = false;
    changed = settings != before || changed;
    qCDebug(lcWipe) << "erased: the destroy, the run and the vault's settings are forgotten";
    return changed;
}

}  
