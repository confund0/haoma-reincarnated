
#include "src/core/status.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include "src/core/events_map.h"
#include "src/core/timeline.h"

namespace haoma::desktop::status {
namespace {

Q_LOGGING_CATEGORY(lcStatus, "haoma.status")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QString ExportRefusedWords(const QString& code) {
    if (code == ToQString(keeper::kCodeNoLogs)) {
        return QStringLiteral("export: no log files to zip");
    }
    QString why;
    if (code == ToQString(keeper::kCodeRedactFailed)) {
        why = QStringLiteral("the logs could not be cleaned");
    } else if (code == ToQString(keeper::kCodeWriteFailed)) {
        why = QStringLiteral("the zip could not be written");
    } else if (code == ToQString(keeper::kCodeBusy)) {
        why = QStringLiteral("an export is already running");
    } else if (code == ToQString(keeper::kCodeBadRequest)) {
        why = QStringLiteral("that folder is gone");
    } else if (code == ToQString(keeper::kCodeErasing)) {
        why = QStringLiteral("the device is being erased");
    } else if (code == ToQString(keeper::kCodeUnknownVerb)) {
        why = QStringLiteral("the keeper is too old");
    } else {
        why = RefusalReason(code);
    }
    return QStringLiteral("export failed: ") + why;
}

}  

bool TakeBackendStatus(Store& store, const QJsonObject& body) {
    const QJsonObject tor = body.value(QLatin1StringView("tor")).toObject();
    BackendStatus backend;
    backend.backendReachable = body.value(QLatin1StringView("backend_reachable")).toBool();
    backend.torBootstrap = tor.value(QLatin1StringView("bootstrap")).toInt();
    backend.torReady = tor.value(QLatin1StringView("ready")).toBool();
    backend.torUnreachable = tor.value(QLatin1StringView("unreachable")).toBool();
    backend.onionCount = body.value(QLatin1StringView("onion_count")).toInt();
    if (backend != store.status.backend || store.status.backendPushes == 0) {
        qCDebug(lcStatus) << "backend status: reachable" << backend.backendReachable << "tor bootstrap"
                          << backend.torBootstrap << "ready" << backend.torReady << "unreachable"
                          << backend.torUnreachable << "onions" << backend.onionCount;
    }
    store.status.torTurnedReady = backend.torReady && !store.status.backend.torReady;
    store.status.backend = backend;
    ++store.status.backendPushes;
    return true;
}

bool TakePeerSelfReach(Store& store, const QJsonObject& body) {
    const QString peerId = body.value(QLatin1StringView("peer_id")).toString();
    if (peerId.isEmpty()) {
        qCDebug(lcStatus) << "peer.self-reach-changed with no peer id; dropped";
        return false;
    }
    const ReachState reach{.ok = body.value(QLatin1StringView("ok")).toBool(),
                           .at = body.value(QLatin1StringView("at")).toInteger()};
    qCDebug(lcStatus) << "peer self reach: peer" << peerId << "ok" << reach.ok << "at" << reach.at;
    store.status.selfReach.insert(peerId, reach);
    return true;
}

bool TakeExternalReach(Store& store, const QJsonObject& body) {
    const ReachState reach{.ok = body.value(QLatin1StringView("ok")).toBool(),
                           .at = body.value(QLatin1StringView("at")).toInteger()};
    qCDebug(lcStatus) << "external reach: ok" << reach.ok << "at" << reach.at;
    store.status.externalReach = reach;
    return true;
}

Lamp ReachLamp(std::optional<ReachState> reach, qint64 nowSecs) {
    if (!reach) {
        return Lamp::Expired;
    }
    const std::chrono::seconds age{nowSecs - reach->at};
    if (!reach->ok && age <= kReachStale) {
        return Lamp::Bad;
    }
    if (age <= kReachFresh) {
        return Lamp::Ok;
    }
    return age <= kReachStale ? Lamp::Warn : Lamp::Expired;
}

std::optional<ReachState> TopReach(const StatusPart& status, const QString& shownPeer) {
    if (!shownPeer.isEmpty()) {
        const auto found = status.selfReach.constFind(shownPeer);
        return found == status.selfReach.cend() ? std::nullopt : std::optional<ReachState>(*found);
    }
    std::optional<ReachState> freshest;
    for (const ReachState& reach : status.selfReach) {
        if (!freshest || reach.at > freshest->at) {
            freshest = reach;
        }
    }
    return freshest;
}

std::optional<ReachState> MiddleReach(const StatusPart& status) {
    if (status.externalReach.at == 0) {
        return std::nullopt;
    }
    return status.externalReach;
}

bool TakeShownPeer(Store& store, const QString& peerId) {
    if (store.status.shownPeer == peerId) {
        return false;
    }
    qCDebug(lcStatus) << "shown peer:" << (peerId.isEmpty() ? QStringLiteral("none") : peerId);
    store.status.shownPeer = peerId;
    return true;
}

QString SelfProbePeer(const Store& store, quint32 pick) {
    if (!store.status.shownPeer.isEmpty()) {
        return store.status.shownPeer;
    }
    QList<QString> paired;
    for (const PeerEntry& peer : store.contacts.rows) {
        if (peer.retiredAt == 0) {
            paired.append(peer.id);
        }
    }
    if (paired.isEmpty()) {
        return {};
    }
    return paired.at(static_cast<qsizetype>(pick % static_cast<quint32>(paired.size())));
}

bool ExternalBurstDue(const StatusPart& status, qint64 nowSecs) {
    const ReachState held = MiddleReach(status).value_or(ReachState{});
    if (!held.ok) {
        return true;
    }
    return std::chrono::seconds{nowSecs - held.at} >= kReachFresh;
}

bool TakeLock(Store& store, bool haomaStops) {
    StatusPart& status = store.status;
    const bool nothingHeld = status.backend == BackendStatus{} && status.selfReach.isEmpty() &&
                             status.externalReach == ReachState{} && !status.systemRead &&
                             status.exportWords.isEmpty();
    if (!haomaStops || nothingHeld) {
        return false;
    }
    qCDebug(lcStatus) << "backend status, self reach, external reach, system info and export words dropped at a "
                         "lock that stops haoma";
    status.exportWords.clear();
    status.backend = BackendStatus{};
    status.selfReach.clear();
    status.externalReach = ReachState{};
    status.system = SystemInfo{};
    status.systemRead = false;
    return true;
}

namespace {

SystemProcess ReadProcess(const QJsonObject& body, QLatin1StringView name) {
    const QJsonObject process = body.value(name).toObject();
    return SystemProcess{.version = process.value(QLatin1StringView("version")).toString(),
                         .startedAt = process.value(QLatin1StringView("started_at")).toString()};
}

}  

bool TakeSystemInfo(Store& store, const QJsonObject& body) {
    const SystemInfo system{.haoma = ReadProcess(body, QLatin1StringView("haoma")),
                            .haomad = ReadProcess(body, QLatin1StringView("haomad")),
                            .tor = ReadProcess(body, QLatin1StringView("tor"))};
    qCDebug(lcStatus) << "system info: haoma" << system.haoma.version << "haomad" << system.haomad.version << "tor"
                      << (system.tor.version.isEmpty() ? QStringLiteral("(none)") : system.tor.version);
    if (store.status.systemRead && store.status.system == system) {
        return false;
    }
    store.status.system = system;
    store.status.systemRead = true;
    return true;
}

bool AskBinaries(Store& store) {
    if (store.status.binariesAsked) {
        return false;
    }
    qCDebug(lcStatus) << "binaries: hashes asked";
    store.status.binariesAsked = true;
    return true;
}

bool TakeBinaries(Store& store, const QJsonObject& args) {
    if (!store.status.binaries.isEmpty()) {
        qCDebug(lcStatus) << "binaries: hashes already held; this result dropped";
        return false;
    }
    QList<BinaryHash> binaries;
    const QJsonArray list = args.value(QLatin1StringView("binaries")).toArray();
    for (const QJsonValue& value : list) {
        const QJsonObject row = value.toObject();
        binaries.append(BinaryHash{.name = row.value(QLatin1StringView("name")).toString(),
                                   .sha256 = row.value(QLatin1StringView("sha256")).toString()});
    }
    qCDebug(lcStatus) << "binaries: hashes of" << binaries.size() << "files";
    store.status.binaries = binaries;
    return !binaries.isEmpty();
}

bool TakeMissingParts(Store& store, const QJsonObject& args) {
    QStringList parts;
    for (const QJsonValue& value : args.value(QLatin1StringView("parts")).toArray()) {
        parts.append(value.toString());
    }
    const QString osId = args.value(QLatin1StringView("os")).toString();
    StatusPart& status = store.status;
    if (parts == status.missingParts && osId == status.osId) {
        qCDebug(lcStatus) << "missing parts: the same as before";
        return false;
    }
    qCDebug(lcStatus) << "missing parts:" << parts << "os" << osId;
    status.missingParts = parts;
    status.osId = osId;
    return true;
}

bool TakeReset(Store& store) {
    StatusPart& status = store.status;
    if (!status.resetId.isEmpty()) {
        qCDebug(lcStatus) << "reset tor: id" << status.resetId << "still out; this click sends nothing";
        return false;
    }
    qCDebug(lcStatus) << "reset tor: backend status, reach, system info and the push count dropped";
    status.backend = BackendStatus{};
    status.selfReach.clear();
    status.externalReach = ReachState{};
    status.backendPushes = 0;
    status.system = SystemInfo{};
    status.systemRead = false;
    return true;
}

void ResetSent(Store& store, const QString& requestId) {
    qCDebug(lcStatus) << "reset tor: sent id" << requestId;
    store.status.resetId = requestId;
}

bool ResetEnded(Store& store, const char* why) {
    QString& resetId = store.status.resetId;
    if (resetId.isEmpty()) {
        return false;
    }
    qCDebug(lcStatus) << "reset tor: id" << resetId << "ended:" << why;
    resetId.clear();
    return true;
}

void ExportSent(Store& store, const QString& requestId, const QJsonObject& request) {
    qCDebug(lcStatus) << "export logs: sent id" << requestId;
    store.status.exportId = requestId;
    store.status.exportName = QFileInfo(request.value(QLatin1StringView("path")).toString()).fileName();
}

bool ExportAnswered(Store& store, const ExportAnswer& answer) {
    StatusPart& status = store.status;
    if (status.exportId.isEmpty() || answer.id != status.exportId) {
        qCDebug(lcStatus) << "export logs: answer to id" << answer.id << "not out; dropped";
        return false;
    }
    qCDebug(lcStatus) << "export logs: id" << answer.id << "answered; files" << answer.files << "code"
                      << answer.code;
    status.exportId.clear();
    if (answer.code == ToQString(keeper::kCodeLocked)) {
        status.exportName.clear();
        return true;
    }
    status.exportWords = answer.code.isEmpty()
                             ? QStringLiteral("export: %1 files → %2").arg(answer.files).arg(status.exportName)
                             : ExportRefusedWords(answer.code);
    ++status.exportWordsCount;
    status.exportName.clear();
    return true;
}

bool ExportEnded(Store& store, const char* why) {
    StatusPart& status = store.status;
    if (status.exportId.isEmpty()) {
        return false;
    }
    qCDebug(lcStatus) << "export logs: id" << status.exportId << "ended:" << why;
    status.exportId.clear();
    status.exportName.clear();
    return true;
}

namespace {

QHash<QString, NoticeSnooze> ReadSnooze(const QJsonObject& map) {
    QHash<QString, NoticeSnooze> out;
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        if (!it.value().isObject()) {
            qCDebug(lcStatus) << "notice snooze: entry" << it.key() << "is no object; left out";
            continue;
        }
        const QJsonObject entry = it.value().toObject();
        out.insert(it.key(), NoticeSnooze{.until = entry.value(QLatin1StringView("until")).toInteger(),
                                          .step = entry.value(QLatin1StringView("step")).toInt()});
    }
    return out;
}

}  

bool NoticesTakeLock(Store& store, bool haomaStops, bool hardLock) {
    StatusPart& status = store.status;
    bool changed = false;
    if (haomaStops) {
        const StatusPart fresh;
        changed = status.passphraseIsDefault != fresh.passphraseIsDefault ||
                  status.saysPassphraseIsDefault != fresh.saysPassphraseIsDefault ||
                  status.noticeSnooze != fresh.noticeSnooze || status.noticeSnoozeRead != fresh.noticeSnoozeRead ||
                  status.snoozeId != fresh.snoozeId;
        status.passphraseIsDefault = fresh.passphraseIsDefault;
        status.saysPassphraseIsDefault = fresh.saysPassphraseIsDefault;
        status.noticeSnooze = fresh.noticeSnooze;
        status.noticeSnoozeRead = fresh.noticeSnoozeRead;
        status.snoozeId = fresh.snoozeId;
    }
    if (hardLock && status.destroyAttempts.has_value()) {
        status.destroyAttempts.reset();
        changed = true;
    }
    if (changed) {
        qCDebug(lcStatus) << "notices: dropped at a lock; hard-lock" << hardLock;
    }
    return changed;
}

bool TakePassphraseIsDefault(Store& store, const QJsonObject& body) {
    const bool isDefault = body.value(QLatin1StringView("passphrase_is_default")).toBool();
    qCDebug(lcStatus) << "notices: passphrase is default" << isDefault;
    if (store.status.passphraseIsDefault == isDefault) {
        return false;
    }
    store.status.passphraseIsDefault = isDefault;
    return true;
}

bool TakeNoticeFields(Store& store, const QJsonObject& body, bool withSnooze) {
    StatusPart& status = store.status;
    bool changed = false;
    const QJsonValue says = body.value(QLatin1StringView("fields"))
                                .toObject()
                                .value(QLatin1StringView("say_passphrase_is_default"));
    if (says.isBool() && says.toBool() != status.saysPassphraseIsDefault) {
        status.saysPassphraseIsDefault = says.toBool();
        changed = true;
    }
    if (withSnooze) {
        QHash<QString, NoticeSnooze> snooze = ReadSnooze(body.value(QLatin1StringView("notice_snooze")).toObject());
        qCDebug(lcStatus) << "notices: snooze map read," << snooze.size() << "entries";
        if (snooze != status.noticeSnooze || !status.noticeSnoozeRead) {
            status.noticeSnooze = std::move(snooze);
            status.noticeSnoozeRead = true;
            changed = true;
        }
    }
    return changed;
}

bool TakeDestroyAttempts(Store& store, const QJsonObject& body) {
    const DestroyAttempts attempts{.count = body.value(QLatin1StringView("count")).toInt(),
                                   .lastAt = body.value(QLatin1StringView("last_at")).toInteger()};
    qCDebug(lcStatus) << "notices: destroy attempts" << attempts.count;
    if (store.status.destroyAttempts == attempts) {
        return false;
    }
    store.status.destroyAttempts = attempts;
    return true;
}

void SnoozeSent(Store& store, const QString& requestId) {
    qCDebug(lcStatus) << "notices: snooze sent id" << requestId;
    store.status.snoozeId = requestId;
}

bool SnoozeAnswered(Store& store, const QString& requestId, const std::optional<QJsonObject>& reply) {
    StatusPart& status = store.status;
    if (status.snoozeId.isEmpty() || requestId != status.snoozeId) {
        qCDebug(lcStatus) << "notices: snooze answer id" << requestId << "not waited for; dropped";
        return false;
    }
    status.snoozeId.clear();
    if (!reply.has_value()) {
        qCWarning(lcStatus) << "notices: snooze refused id" << requestId << "; the map stays";
        return true;
    }
    status.noticeSnooze = ReadSnooze(reply->value(QLatin1StringView("notice_snooze")).toObject());
    qCDebug(lcStatus) << "notices: snooze saved id" << requestId << "," << status.noticeSnooze.size() << "entries";
    return true;
}

}  
