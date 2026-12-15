
#include "src/core/devicelink.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QLoggingCategory>

#include "src/core/devicelink_actions.h"
#include "src/core/events_map.h"
#include "src/core/invites.h"

namespace haoma::desktop::devicelink {
namespace {

Q_LOGGING_CATEGORY(lcDeviceLink, "haoma.devicelink")

namespace wire = haoma::wire;

constexpr qsizetype kFewestJoinWords = 3;

int StepTag(LinkStep step) { return static_cast<int>(step); }

bool Is(const QString& request, std::string_view name) {
    return request == QLatin1StringView(name.data(), static_cast<qsizetype>(name.size()));
}

void MarkLast(QList<LinkLogLine>& log, LinkOutcome outcome) {
    for (qsizetype i = log.size() - 1; i >= 0; --i) {
        if (!log[i].aside) {
            log[i].outcome = outcome;
            return;
        }
    }
}

void Say(LinkRun& run, const QString& text) {
    run.log.append(LinkLogLine{.text = text});
    run.busy = true;
}

void Aside(LinkRun& run, const QString& text) { run.log.append(LinkLogLine{.text = text, .aside = true}); }

void StepOk(LinkRun& run, const QString& next) {
    MarkLast(run.log, LinkOutcome::Done);
    run.log.append(LinkLogLine{.text = next});
    run.busy = true;
}

void Refuse(LinkRun& run, const QString& text) {
    run.log.append(LinkLogLine{.text = text, .outcome = LinkOutcome::Failed});
    run.busy = false;
}

void FailRun(LinkRun& run, const QString& text) {
    MarkLast(run.log, LinkOutcome::Failed);
    run.log.append(LinkLogLine{.text = text, .aside = true});
    run.phase = LinkPhase::Done;
    run.busy = false;
    run.failed = true;
}

void FailRetryable(LinkRun& run, const QString& text) {
    FailRun(run, text);
    run.retryable = true;
}

void FinishRun(LinkRun& run, const QString& text) {
    MarkLast(run.log, LinkOutcome::Done);
    run.log.append(LinkLogLine{.text = text, .outcome = LinkOutcome::Done});
    run.phase = LinkPhase::Done;
    run.busy = false;
    run.failed = false;
    run.retryable = false;
}

void FinishLinked(LinkRun& run, const QString& text) {
    run.log.append(LinkLogLine{.text = text, .outcome = LinkOutcome::Done});
    run.phase = LinkPhase::Done;
    run.busy = false;
    run.failed = false;
    run.retryable = false;
}

void FinishLinkedUnchecked(LinkRun& run, const QString& reason) {
    MarkLast(run.log, LinkOutcome::Warning);
    run.log.append(LinkLogLine{.text = reason, .aside = true});
    run.log.append(LinkLogLine{.text = QString::fromUtf8(kLinkedVerifyLater)});
    run.phase = LinkPhase::Done;
    run.busy = false;
    run.failed = false;
    run.retryable = false;
}

bool RetryLater(LinkRun& run, const QString& line, bool torSlow) {
    if (run.mode != LinkMode::Joining || run.phase != LinkPhase::Working) {
        return false;
    }
    if (!run.peerId.isEmpty() || run.guardStepsStarted) {
        return false;
    }
    MarkLast(run.log, LinkOutcome::Failed);
    run.log.append(LinkLogLine{.text = line, .aside = true, .torSlow = torSlow});
    run.phase = LinkPhase::Collecting;
    run.busy = false;
    run.failed = false;
    run.retryable = false;
    run.dialStartedMs = 0;
    return true;
}

bool Unanswered(LinkRun& run) {
    if (run.phase != LinkPhase::Working || run.guardStepsStarted) {
        return false;
    }
    const FailureText text = ExplainFailure(QStringLiteral("no_answer"));
    FailRun(run, text.headline);
    for (const QString& line : text.guidance) {
        Aside(run, line);
    }
    return true;
}

bool PushBelongsToRun(const LinkedDevicesPart& part, const LinkRun& run, const QString& handleId) {
    if (!handleId.isEmpty() && part.cancelledHandles.contains(handleId)) {
        return false;
    }
    if (run.handleId.isEmpty()) {
        return true;
    }
    return handleId.isEmpty() || handleId == run.handleId;
}

bool Claim(LinkRun& run) {
    if (run.phase != LinkPhase::Working || run.guardStepsStarted || run.peerId.isEmpty()) {
        return false;
    }
    run.guardStepsStarted = true;
    return true;
}

void GuardSteps(LinkRun& run) {
    if (run.myPin.isEmpty() || run.otherPin.isEmpty()) {
        FailRun(run, QString::fromUtf8(kPinsNotCollected));
        return;
    }
    StepOk(run, QString::fromUtf8(kGuardSetting));
    run.want = LinkStep::SetPin;
}

void SaltWaitStep(Store& store, bool saltHeld, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run) {
        return;
    }
    LinkRun& run = *part.run;
    if (saltHeld) {
        if (run.otherPin.isEmpty()) {
            FinishLinkedUnchecked(run, QString::fromUtf8(kPinsNotCollected));
            return;
        }
        StepOk(run, QString::fromUtf8(kGuardChecking));
        run.want = LinkStep::Check;
        return;
    }
    if (nowMs - run.saltSinceMs >= kSaltWaitMs) {
        if (!part.wantSync && part.sync.id.isEmpty()) {
            run.wantSync = true;
        }
        FinishLinked(run, QString::fromUtf8(kGuardNoDetails));
        return;
    }
    run.nextReadMs = nowMs + kSaltPollMs;
}

bool CloseReadFailed(LinkRun& run, qint64 nowMs) {
    if (run.closeReads <= 1) {
        run.nextReadMs = nowMs + kCloseRetryMs;
        return true;
    }
    run.log.append(LinkLogLine{.text = QString::fromUtf8(kLinkedDevicesNotRead), .outcome = LinkOutcome::Failed});
    run.closing = false;
    return true;
}

LinkStep StepForRequest(std::string_view request) {
    if (request == wire::kDeviceLinkOffer) {
        return LinkStep::Offer;
    }
    if (request == wire::kDeviceLinkAccept) {
        return LinkStep::Join;
    }
    if (request == wire::kSetDestroyPIN) {
        return LinkStep::SetPin;
    }
    if (request == wire::kGetDestroyPIN) {
        return LinkStep::SaltRead;
    }
    if (request == wire::kVerifyDestroyPIN) {
        return LinkStep::Check;
    }
    return LinkStep::None;
}

qint64 TimeoutFor(LinkStep step) {
    switch (step) {
        case LinkStep::Join:
            return kJoinTimeoutMs;
        case LinkStep::Check:
            return kVerifyTimeoutMs;
        case LinkStep::Offer:
        case LinkStep::SetPin:
        case LinkStep::SaltRead:
        case LinkStep::CloseRead:
        case LinkStep::None:
            break;
    }
    return kRequestTimeoutMs;
}

bool NoAnswer(Store& store, LinkStep step, qint64 nowMs) {
    if (!store.linkedDevices.run) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    run.ask = LinkAsk{};
    switch (step) {
        case LinkStep::Offer: {
            const FailureText text = ExplainFailure(QString());
            FailRun(run, text.headline);
            for (const QString& line : text.guidance) {
                Aside(run, line);
            }
            return true;
        }
        case LinkStep::Join:
            run.dialStartedMs = 0;
            return Unanswered(run);
        case LinkStep::SetPin:
            FailRetryable(run, QString::fromUtf8(kGuardNotTaken));
            return true;
        case LinkStep::SaltRead:
            SaltWaitStep(store, false, nowMs);
            return true;
        case LinkStep::Check:
            FinishLinkedUnchecked(run, QString::fromUtf8(kVerifyDaemonNoAnswer));
            return true;
        case LinkStep::CloseRead:
            return CloseReadFailed(run, nowMs);
        case LinkStep::None:
            break;
    }
    return false;
}

bool MatchesAsk(const Store& store, const QString& requestId, LinkStep step) {
    if (!store.linkedDevices.run || requestId.isEmpty()) {
        return false;
    }
    const LinkAsk& ask = store.linkedDevices.run->ask;
    return ask.step == step && ask.id == requestId;
}

void Reconcile(Store& store, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run || part.run->phase != LinkPhase::Working) {
        return;
    }
    LinkRun& run = *part.run;
    const QString sibling = (part.devices && !part.devices->isEmpty()) ? part.devices->first().peerId : QString();
    if (!sibling.isEmpty()) {
        const bool guardSet = part.guard && part.guard->set;
        if (guardSet) {
            if (run.otherPin.isEmpty()) {
                FinishRun(run, QString::fromUtf8(kCeremonyLinkedUnchecked));
                return;
            }
            if (run.peerId.isEmpty()) {
                run.peerId = sibling;
            }
            Aside(run, QString::fromUtf8(kLinkedWhileAway));
            StepOk(run, QString::fromUtf8(kGuardChecking));
            run.want = LinkStep::Check;
            run.nextReadMs = 0;
            return;
        }
        if (run.peerId.isEmpty()) {
            run.peerId = sibling;
        }
        if (!Claim(run)) {
            Aside(run, QString::fromUtf8(kReconnected));
            return;
        }
        Aside(run, QString::fromUtf8(kLinkedWhileAway));
        GuardSteps(run);
        return;
    }
    const qint64 nowSeconds = nowMs / 1000;
    if (run.expiresAt > 0 && nowSeconds > run.expiresAt) {
        FailRun(run, QString::fromUtf8(kOfferRanOut));
        Aside(run, QString::fromUtf8(kNothingLinked));
        return;
    }
    Aside(run, QString::fromUtf8(kReconnected));
}

bool ReconcileBookkeeping(Store& store, bool guardRead, qint64 nowMs) {
    if (!store.linkedDevices.run || !store.linkedDevices.run->reconcile) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    if (guardRead) {
        run.reconcileGuardRead = true;
    } else {
        run.reconcileDevicesRead = true;
    }
    if (run.reconcileGuardRead && run.reconcileDevicesRead) {
        run.reconcile = false;
        Reconcile(store, nowMs);
    }
    return true;
}

}  

bool SetTab(Store& store, bool join) {
    LinkDraft& draft = store.linkedDevices.draft;
    if (draft.joinTab == join) {
        return false;
    }
    draft.joinTab = join;
    return true;
}

bool EditPins(Store& store, const QString& mine, const QString& other) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (part.run && part.run->phase == LinkPhase::Collecting) {
        LinkRun& run = *part.run;
        const QString note = PinNote(mine, other);
        if (run.myPin == mine && run.otherPin == other && run.note == note) {
            return false;
        }
        run.myPin = mine;
        run.otherPin = other;
        run.note = note;
        return true;
    }
    LinkDraft& draft = part.draft;
    if (draft.myPin == mine && draft.otherPin == other) {
        return false;
    }
    draft.myPin = mine;
    draft.otherPin = other;
    return true;
}

bool EditWords(Store& store, const QString& text) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (part.run && part.run->phase == LinkPhase::Collecting) {
        LinkRun& run = *part.run;
        if (run.wordsInput == text) {
            return false;
        }
        run.wordsInput = text;
        return true;
    }
    LinkDraft& draft = part.draft;
    if (draft.words == text) {
        return false;
    }
    draft.words = text;
    return true;
}

bool Start(Store& store, LinkMode mode, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (part.run || ActionBusy(part)) {
        qCDebug(lcDeviceLink) << "start ignored; a run or an action stands";
        return false;
    }
    ForgetActionNote(part.action);
    const LinkDraft draft = part.draft;
    part.runSeq += 1;
    LinkRun run;
    run.id = part.runSeq;
    run.mode = mode;
    run.myPin = draft.myPin;
    run.otherPin = draft.otherPin;
    if (mode == LinkMode::Joining) {
        run.wordsInput = draft.words;
    }
    run.note = PinNote(run.myPin, run.otherPin);
    part.run = run;
    LinkDraft keptTab;
    keptTab.joinTab = draft.joinTab;
    part.draft = keptTab;
    qCDebug(lcDeviceLink) << "run" << run.id << "opened mode" << static_cast<int>(mode);
    Proceed(store, nowMs);
    return true;
}

bool Proceed(Store& store, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run || part.run->phase != LinkPhase::Collecting) {
        return false;
    }
    LinkRun& run = *part.run;
    if (!store.session.haomaConnected) {
        Refuse(run, QString::fromUtf8(kNoDaemon));
        return true;
    }
    const QString mine = run.myPin.trimmed();
    const QString other = run.otherPin.trimmed();
    if (!FourDigits(mine) || !FourDigits(other)) {
        Refuse(run, QString::fromUtf8(kPinFourDigits));
        return true;
    }
    if (mine == other) {
        Refuse(run, QString::fromUtf8(kPinMustDiffer));
        return true;
    }
    QStringList words;
    if (run.mode == LinkMode::Joining) {
        words = invites::SplitWords(run.wordsInput);
        if (words.size() < kFewestJoinWords) {
            Refuse(run, QString::fromUtf8(kWordsNeeded));
            return true;
        }
        if (!invites::LooksValid(words)) {
            Refuse(run, QString::fromUtf8(kJoinWordsWrong));
            return true;
        }
    }
    run.myPin = mine;
    run.otherPin = other;
    run.phase = LinkPhase::Working;
    run.note.clear();
    switch (run.mode) {
        case LinkMode::Joining:
            run.words = words;
            Say(run, QString::fromUtf8(kJoinContacting));
            run.dialStartedMs = nowMs;
            run.want = LinkStep::Join;
            break;
        case LinkMode::Inviting:
            Say(run, QString::fromUtf8(kOfferPublishing));
            run.want = LinkStep::Offer;
            break;
        case LinkMode::GuardOnly: {
            const QString peerId =
                (part.devices && !part.devices->isEmpty()) ? part.devices->first().peerId : QString();
            if (peerId.isEmpty()) {
                FailRun(run, QString::fromUtf8(kNotLinked));
                break;
            }
            run.peerId = peerId;
            if (Claim(run)) {
                GuardSteps(run);
            }
            break;
        }
    }
    qCDebug(lcDeviceLink) << "run" << run.id << "proceeds, want" << StepTag(run.want);
    return true;
}

bool Cancel(Store& store) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run) {
        return false;
    }
    const QString handle = part.run->handleId;
    const quint64 id = part.run->id;
    const LinkAsk ask = part.run->ask;
    part.run.reset();
    if (!handle.isEmpty()) {
        part.cancelWant = handle;
        part.cancelledHandles.insert(handle);
    } else if (ask.step == LinkStep::Offer && !ask.id.isEmpty()) {
        part.orphanOfferIds.insert(ask.id);
    }
    qCDebug(lcDeviceLink) << "run" << id << "cancelled, withdraw" << !handle.isEmpty();
    return true;
}

bool Close(Store& store) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run) {
        return false;
    }
    LinkRun& run = *part.run;
    if (run.phase != LinkPhase::Done) {
        return Cancel(store);
    }
    if (run.closing) {
        return false;
    }
    run.myPin.clear();
    run.otherPin.clear();
    run.retryable = false;
    run.closing = true;
    run.closeReads = 0;
    run.want = LinkStep::CloseRead;
    qCDebug(lcDeviceLink) << "run" << run.id << "closing";
    return true;
}

bool RetryPin(Store& store, qint64  ) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run || !part.run->retryable) {
        return false;
    }
    LinkRun& run = *part.run;
    QString peerId = run.peerId;
    if (peerId.isEmpty() && part.devices && !part.devices->isEmpty()) {
        peerId = part.devices->first().peerId;
    }
    if (peerId.isEmpty()) {
        FailRun(run, QString::fromUtf8(kNotLinked));
        return true;
    }
    run.peerId = peerId;
    if (run.myPin.isEmpty() || run.otherPin.isEmpty()) {
        FailRun(run, QString::fromUtf8(kPinsNotCollected));
        return true;
    }
    run.phase = LinkPhase::Working;
    run.failed = false;
    run.retryable = false;
    Say(run, QString::fromUtf8(kGuardSetting));
    run.want = LinkStep::SetPin;
    qCDebug(lcDeviceLink) << "run" << run.id << "retries the guard write";
    return true;
}

bool StartGuardOnly(Store& store) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (part.run || ActionBusy(part)) {
        qCDebug(lcDeviceLink) << "guard-only run ignored; a run or an action stands";
        return false;
    }
    ForgetActionNote(part.action);
    part.runSeq += 1;
    LinkRun run;
    run.id = part.runSeq;
    run.mode = LinkMode::GuardOnly;
    part.run = run;
    qCDebug(lcDeviceLink) << "run" << run.id << "opened mode" << static_cast<int>(LinkMode::GuardOnly);
    return true;
}

bool TakeWelcome(Store& store) {
    if (!store.linkedDevices.run || store.linkedDevices.run->phase != LinkPhase::Working) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    run.reconcile = true;
    run.reconcileDevicesRead = false;
    run.reconcileGuardRead = false;
    return true;
}

std::optional<QJsonObject> OfferRequest(const Store& store) {
    if (!store.linkedDevices.run || store.linkedDevices.run->want != LinkStep::Offer) {
        return std::nullopt;
    }
    return QJsonObject();
}

std::optional<QJsonObject> AcceptRequest(const Store& store) {
    if (!store.linkedDevices.run || store.linkedDevices.run->want != LinkStep::Join) {
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("words"), QJsonArray::fromStringList(store.linkedDevices.run->words)}};
}

std::optional<QJsonObject> CancelRequest(const Store& store) {
    if (store.linkedDevices.cancelWant.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("handle_id"), store.linkedDevices.cancelWant}};
}

std::optional<QJsonObject> SetPinRequest(const Store& store) {
    if (!store.linkedDevices.run || store.linkedDevices.run->want != LinkStep::SetPin) {
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("new"), store.linkedDevices.run->myPin}};
}

std::optional<QJsonObject> CheckRequest(const Store& store) {
    const LinkedAction& action = store.linkedDevices.action;
    if (action.want && action.kind == LinkedActionKind::Verify) {
        return QJsonObject{{QStringLiteral("peer_id"), action.peerId}, {QStringLiteral("pin"), action.pin}};
    }
    if (!store.linkedDevices.run || store.linkedDevices.run->want != LinkStep::Check) {
        return std::nullopt;
    }
    const LinkRun& run = *store.linkedDevices.run;
    return QJsonObject{{QStringLiteral("peer_id"), run.peerId}, {QStringLiteral("pin"), run.otherPin}};
}

bool GuardReadWanted(const Store& store) {
    return store.linkedDevices.run && store.linkedDevices.run->want == LinkStep::SaltRead;
}

bool DevicesReadWanted(const Store& store) {
    return store.linkedDevices.run && store.linkedDevices.run->want == LinkStep::CloseRead;
}

std::optional<QJsonObject> SyncRequest(const Store& store) {
    const LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run || !part.run->wantSync) {
        return std::nullopt;
    }
    if (part.wantSync || !part.sync.id.isEmpty()) {
        return std::nullopt;
    }
    return QJsonObject{{QStringLiteral("full"), false}};
}

bool Written(Store& store, std::string_view request, const QString& requestId, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (ActionWritten(store, request, requestId, nowMs)) {
        return true;
    }
    if (request == wire::kDeviceLinkCancel) {
        if (part.cancelWant.isEmpty()) {
            return false;
        }
        part.cancelWant.clear();
        qCDebug(lcDeviceLink) << "devicelink_cancel out:" << requestId;
        return true;
    }
    if (request == wire::kDeviceSync) {
        if (!part.run || !part.run->wantSync) {
            return false;
        }
        part.run->wantSync = false;
        qCDebug(lcDeviceLink) << "devicesync (salt wait) out:" << requestId;
        return true;
    }
    if (request == wire::kDeviceLinksList) {
        bool changed = part.completionRead;
        part.completionRead = false;
        if (part.run && part.run->want == LinkStep::CloseRead) {
            LinkRun& run = *part.run;
            run.want = LinkStep::None;
            run.closeReads += 1;
            changed = true;
            if (requestId.isEmpty()) {
                qCDebug(lcDeviceLink) << "run" << run.id << "close read not sent: no answer";
                return NoAnswer(store, LinkStep::CloseRead, nowMs) || changed;
            }
            run.ask = LinkAsk{.step = LinkStep::CloseRead, .id = requestId, .sentMs = nowMs};
        }
        return changed;
    }
    const LinkStep step = StepForRequest(request);
    if (step == LinkStep::None || !part.run || part.run->want != step) {
        return false;
    }
    LinkRun& run = *part.run;
    run.want = LinkStep::None;
    if (requestId.isEmpty()) {
        qCDebug(lcDeviceLink) << "run" << run.id << "step" << StepTag(step) << "not sent: no answer";
        return NoAnswer(store, step, nowMs);
    }
    run.ask = LinkAsk{.step = step, .id = requestId, .sentMs = nowMs};
    qCDebug(lcDeviceLink) << "run" << run.id << "step" << StepTag(step) << "out:" << requestId;
    return true;
}

bool Unwanted(const Store& store, std::string_view request) {
    if (ActionWants(store.linkedDevices, request)) {
        return false;
    }
    if (request == wire::kUnlinkDevice || request == wire::kStopDestroyWaiting) {
        return true;
    }
    if (request != wire::kDeviceLinkOffer && request != wire::kDeviceLinkAccept &&
        request != wire::kSetDestroyPIN && request != wire::kVerifyDestroyPIN) {
        return false;
    }
    const LinkStep step = StepForRequest(request);
    return !store.linkedDevices.run || store.linkedDevices.run->want != step;
}

bool TakeStarted(Store& store, const QString& requestId, const QJsonObject& body) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!requestId.isEmpty() && part.orphanOfferIds.remove(requestId)) {
        const QString handle = body.value(QLatin1StringView("handle_id")).toString();
        if (!handle.isEmpty()) {
            part.cancelWant = handle;
            part.cancelledHandles.insert(handle);
        }
        qCDebug(lcDeviceLink) << "a cancelled offer went live; withdrawn";
        return true;
    }
    if (!store.linkedDevices.run || !MatchesAsk(store, requestId, LinkStep::Offer)) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    run.ask = LinkAsk{};
    run.handleId = body.value(QLatin1StringView("handle_id")).toString();
    QStringList words;
    for (const QJsonValue& word : body.value(QLatin1StringView("words")).toArray()) {
        words.append(word.toString());
    }
    run.words = std::move(words);
    run.expiresAt = body.value(QLatin1StringView("expires_at")).toInteger();
    qCDebug(lcDeviceLink) << "run" << run.id << "offer live";
    return true;
}

bool TakeAccepted(Store& store, const QString& requestId, const QJsonObject& body, qint64  ) {
    if (!store.linkedDevices.run || !MatchesAsk(store, requestId, LinkStep::Join)) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    run.ask = LinkAsk{};
    run.dialStartedMs = 0;
    run.peerId = body.value(QLatin1StringView("peer_id")).toString();
    run.adoptedFingerprint = body.value(QLatin1StringView("adopted_fingerprint")).toString();
    run.contactsCleared = body.value(QLatin1StringView("contacts_cleared")).toBool();
    Aside(run, QString::fromUtf8(kJoinFingerprintPrefix) + run.adoptedFingerprint);
    if (run.contactsCleared) {
        Aside(run, QString::fromUtf8(kContactsCleared));
    }
    if (Claim(run)) {
        GuardSteps(run);
    }
    qCDebug(lcDeviceLink) << "run" << run.id << "joined";
    return true;
}

bool TakePinSet(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs) {
    if (!store.linkedDevices.run || !MatchesAsk(store, requestId, LinkStep::SetPin)) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    run.ask = LinkAsk{};
    if (body.value(QLatin1StringView("accepted")).toBool()) {
        StepOk(run, QString::fromUtf8(kGuardWaiting));
        run.saltSinceMs = nowMs;
        run.want = LinkStep::SaltRead;
    } else {
        FailRetryable(run, QString::fromUtf8(kGuardNotTaken));
    }
    qCDebug(lcDeviceLink) << "run" << run.id << "destroy_pin_set";
    return true;
}

bool TakeGuard(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    DestroyGuard guard;
    guard.set = body.value(QLatin1StringView("set")).toBool();
    for (const QJsonValue& value : body.value(QLatin1StringView("siblings")).toArray()) {
        const QJsonObject sibling = value.toObject();
        if (sibling.value(QLatin1StringView("salt_held")).toBool()) {
            guard.saltHeld.insert(sibling.value(QLatin1StringView("peer_id")).toString());
        }
    }
    const QJsonValue waiting = body.value(QLatin1StringView("waiting"));
    if (waiting.isObject()) {
        const QJsonObject held = waiting.toObject();
        guard.waiting = DestroyWaiting{.peerId = held.value(QLatin1StringView("peer_id")).toString(),
                                       .deadline = held.value(QLatin1StringView("deadline")).toInteger(),
                                       .startedAt = held.value(QLatin1StringView("started_at")).toInteger()};
    }
    part.guard = guard;
    bool changed = true;
    changed = ReconcileBookkeeping(store,  true, nowMs) || changed;
    if (part.run && MatchesAsk(store, requestId, LinkStep::SaltRead)) {
        LinkRun& run = *part.run;
        run.ask = LinkAsk{};
        SaltWaitStep(store, guard.saltHeld.contains(run.peerId), nowMs);
    }
    return changed;
}

bool TakeVerified(Store& store, const QString& requestId, const QJsonObject& body) {
    if (ActionVerified(store, requestId, body)) {
        return true;
    }
    if (!store.linkedDevices.run || !MatchesAsk(store, requestId, LinkStep::Check)) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    run.ask = LinkAsk{};
    const QString reason = body.value(QLatin1StringView("reason")).toString();
    if (!reason.isEmpty()) {
        FailRun(run, VerifyReasonLine(reason));
    } else if (!body.value(QLatin1StringView("answered")).toBool()) {
        FinishLinkedUnchecked(run, QString::fromUtf8(kVerifyNoAnswer));
    } else if (!body.value(QLatin1StringView("verified")).toBool()) {
        FailRun(run, QString::fromUtf8(kVerifyRefused));
    } else {
        FinishRun(run, QString::fromUtf8(kCeremonyDone));
    }
    qCDebug(lcDeviceLink) << "run" << run.id << "verified, reason" << reason;
    return true;
}

bool TakeDevices(Store& store, const QString& requestId, const QJsonObject& body, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    QList<LinkedDevice> devices;
    for (const QJsonValue& value : body.value(QLatin1StringView("devices")).toArray()) {
        const QJsonObject device = value.toObject();
        devices.append(LinkedDevice{.peerId = device.value(QLatin1StringView("peer_id")).toString(),
                                    .linkedAt = device.value(QLatin1StringView("linked_at")).toInteger()});
    }
    part.devices = devices;
    bool changed = true;
    changed = ReconcileBookkeeping(store,  false, nowMs) || changed;
    if (part.run && MatchesAsk(store, requestId, LinkStep::CloseRead)) {
        const quint64 id = part.run->id;
        part.run.reset();
        qCDebug(lcDeviceLink) << "run" << id << "closed";
    }
    return changed;
}

bool Refused(Store& store, const ErrorAnswer& answer, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!answer.requestId.isEmpty() && part.orphanOfferIds.remove(answer.requestId)) {
        return true;
    }
    if (ActionRefused(store, answer)) {
        return true;
    }
    if (!part.run) {
        return false;
    }
    bool changed = false;
    const bool guardRead = Is(answer.request, wire::kGetDestroyPIN);
    if (guardRead || Is(answer.request, wire::kDeviceLinksList)) {
        changed = ReconcileBookkeeping(store, guardRead, nowMs);
    }
    if (!part.run) {
        return changed;
    }
    LinkRun& run = *part.run;
    if (answer.requestId.isEmpty() || run.ask.id != answer.requestId || run.ask.step == LinkStep::None) {
        return changed;
    }
    const LinkStep step = run.ask.step;
    run.ask = LinkAsk{};
    qCDebug(lcDeviceLink) << "run" << run.id << "step" << StepTag(step) << "refused:" << answer.code;
    switch (step) {
        case LinkStep::Offer: {
            const FailureText text = ExplainFailure(answer.code);
            FailRun(run, text.headline);
            for (const QString& line : text.guidance) {
                Aside(run, line);
            }
            return true;
        }
        case LinkStep::Join: {
            run.dialStartedMs = 0;
            const std::optional<QString> line = invites::JoinFailureLine(answer.code);
            if (line) {
                return RetryLater(run, *line, invites::TorSlow(*line));
            }
            if (answer.code == QStringLiteral("no_answer")) {
                return Unanswered(run);
            }
            const FailureText text = ExplainFailure(answer.code);
            FailRun(run, text.headline);
            for (const QString& guidance : text.guidance) {
                Aside(run, guidance);
            }
            return true;
        }
        case LinkStep::SetPin:
            FailRetryable(run, QString::fromUtf8(kGuardNotTaken));
            return true;
        case LinkStep::SaltRead:
            SaltWaitStep(store, false, nowMs);
            return true;
        case LinkStep::Check:
            FinishLinkedUnchecked(run, QString::fromUtf8(kVerifyNotSent));
            return true;
        case LinkStep::CloseRead:
            return CloseReadFailed(run, nowMs);
        case LinkStep::None:
            break;
    }
    return false;
}

bool TakeProbe(Store& store, const QJsonObject& body) {
    if (!store.linkedDevices.run) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    if (run.mode != LinkMode::Inviting || run.phase != LinkPhase::Working) {
        return false;
    }
    if (!PushBelongsToRun(store.linkedDevices, run, body.value(QLatin1StringView("handle_id")).toString())) {
        return false;
    }
    if (!body.value(QLatin1StringView("ready")).toBool()) {
        if (run.wordsReleased) {
            return false;
        }
        Say(run, ProbeStillWaiting(body.value(QLatin1StringView("attempt")).toInt()));
        return true;
    }
    if (run.wordsReleased) {
        return false;
    }
    run.wordsReleased = true;
    StepOk(run, QString::fromUtf8(kOfferWaitingForJoin));
    Aside(run, body.value(QLatin1StringView("error")).toString().isEmpty() ? QString::fromUtf8(kProbeReachable)
                                                                           : QString::fromUtf8(kProbeUnconfirmed));
    return true;
}

bool TakeCompleted(Store& store, const QJsonObject& body, qint64  ) {
    LinkedDevicesPart& part = store.linkedDevices;
    if (!part.run) {
        if (part.completionRead) {
            return false;
        }
        part.completionRead = true;
        return true;
    }
    LinkRun& run = *part.run;
    if (!PushBelongsToRun(store.linkedDevices, run, body.value(QLatin1StringView("handle_id")).toString())) {
        return false;
    }
    bool changed = false;
    if (run.peerId.isEmpty()) {
        run.peerId = body.value(QLatin1StringView("peer_id")).toString();
        changed = true;
    }
    if (Claim(run)) {
        GuardSteps(run);
        changed = true;
    }
    qCDebug(lcDeviceLink) << "run" << run.id << "devicelink.completed";
    return changed;
}

bool TakeFailed(Store& store, const QJsonObject& body) {
    if (!store.linkedDevices.run) {
        return false;
    }
    LinkRun& run = *store.linkedDevices.run;
    if (run.phase != LinkPhase::Working) {
        return false;
    }
    if (!PushBelongsToRun(store.linkedDevices, run, body.value(QLatin1StringView("handle_id")).toString())) {
        return false;
    }
    const QString reason = body.value(QLatin1StringView("reason")).toString();
    const FailureText text = ExplainFailure(reason);
    FailRun(run, text.headline);
    for (const QString& line : text.guidance) {
        Aside(run, line);
    }
    qCDebug(lcDeviceLink) << "run" << run.id << "devicelink.failed, reason" << reason;
    return true;
}

bool CompletionReadWanted(const Store& store) {
    return !store.linkedDevices.run && store.linkedDevices.completionRead;
}

bool Tick(Store& store, qint64 nowMs) {
    LinkedDevicesPart& part = store.linkedDevices;
    const bool actionChanged = ActionTick(store, nowMs);
    if (!part.run) {
        return actionChanged;
    }
    LinkRun& run = *part.run;
    if (run.ask.step != LinkStep::None) {
        if (nowMs - run.ask.sentMs >= TimeoutFor(run.ask.step)) {
            qCDebug(lcDeviceLink) << "run" << run.id << "step" << StepTag(run.ask.step) << "timed out";
            return NoAnswer(store, run.ask.step, nowMs) || actionChanged;
        }
        return actionChanged;
    }
    if (run.guardStepsStarted && run.phase == LinkPhase::Working && run.want == LinkStep::None &&
        run.nextReadMs > 0 && nowMs >= run.nextReadMs) {
        run.want = LinkStep::SaltRead;
        run.nextReadMs = 0;
        return true;
    }
    if (run.closing && run.closeReads == 1 && run.nextReadMs > 0 && nowMs >= run.nextReadMs) {
        run.want = LinkStep::CloseRead;
        return true;
    }
    return actionChanged;
}

bool TimerWanted(const Store& store) {
    if (ActionBusy(store.linkedDevices)) {
        return true;
    }
    if (!store.linkedDevices.run) {
        return false;
    }
    const LinkRun& run = *store.linkedDevices.run;
    return run.phase == LinkPhase::Working || run.closing;
}

bool TakeConnectionLost(Store& store, qint64 nowMs) {
    bool changed = !store.linkedDevices.orphanOfferIds.isEmpty();
    store.linkedDevices.orphanOfferIds.clear();
    changed = ActionConnectionLost(store) || changed;
    if (!store.linkedDevices.run) {
        return changed;
    }
    LinkRun& run = *store.linkedDevices.run;
    if (run.ask.step != LinkStep::None) {
        changed = NoAnswer(store, run.ask.step, nowMs) || changed;
    }
    if (run.reconcile || run.reconcileDevicesRead || run.reconcileGuardRead) {
        run.reconcile = false;
        run.reconcileDevicesRead = false;
        run.reconcileGuardRead = false;
        changed = true;
    }
    return changed;
}

bool TakeLock(Store& store, bool haomaStops) {
    LinkedDevicesPart& part = store.linkedDevices;
    bool changed = false;
    if (!(part.draft == LinkDraft{})) {
        part.draft = LinkDraft{};
        changed = true;
    }
    if (part.run) {
        LinkRun& run = *part.run;
        if (haomaStops || run.phase == LinkPhase::Collecting) {
            part.run.reset();
            changed = true;
        } else if (!run.myPin.isEmpty() || !run.otherPin.isEmpty() || !run.wordsInput.isEmpty() ||
                   !run.words.isEmpty() || !run.note.isEmpty()) {
            run.myPin.clear();
            run.otherPin.clear();
            run.wordsInput.clear();
            run.words.clear();
            run.note.clear();
            changed = true;
        }
    }
    changed = ActionLock(store, haomaStops) || changed;
    if (!haomaStops) {
        return changed;
    }
    if (part.devices.has_value() || part.guard.has_value() || !part.cancelWant.isEmpty() || part.completionRead ||
        !part.orphanOfferIds.isEmpty() || !part.cancelledHandles.isEmpty()) {
        part.devices.reset();
        part.guard.reset();
        part.cancelWant.clear();
        part.completionRead = false;
        part.orphanOfferIds.clear();
        part.cancelledHandles.clear();
        changed = true;
    }
    if (changed) {
        qCDebug(lcDeviceLink) << "the linked-devices part dropped at a lock, haoma stops" << haomaStops;
    }
    return changed;
}

}  
