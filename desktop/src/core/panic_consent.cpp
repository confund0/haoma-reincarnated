
#include "src/core/panic_consent.h"

#include <QLoggingCategory>

#include "src/core/settings_draft.h"

namespace haoma::desktop::panic_consent {
namespace {

Q_LOGGING_CATEGORY(lcConsent, "haoma.consent")

int StepTag(ConsentStep step) { return static_cast<int>(step); }

bool PinMatches(const PanicConsentPart& part, const QString& requestId) {
    return part.step == ConsentStep::PinOut && !requestId.isEmpty() && part.pinCheckId == requestId;
}

void Back(PanicConsentPart& part, const char* note) {
    part.step = ConsentStep::Open;
    part.pinCheckId.clear();
    part.note = QString::fromUtf8(note);
}

}  

bool Open(Store& store) {
    PanicConsentPart& part = store.panicConsent;
    if (part.step != ConsentStep::Closed) {
        qCDebug(lcConsent) << "open ignored; step" << StepTag(part.step);
        return false;
    }
    if (store.session.keeperGone) {
        qCDebug(lcConsent) << "refused: no keeper to check the PIN; not opened";
        return false;
    }
    part.step = ConsentStep::Open;
    part.note.clear();
    qCDebug(lcConsent) << "the dialog opens";
    return true;
}

bool Cancel(Store& store) {
    PanicConsentPart& part = store.panicConsent;
    if (part.step == ConsentStep::Closed) {
        return false;
    }
    qCDebug(lcConsent) << "cancelled at step" << StepTag(part.step);
    part.step = ConsentStep::Closed;
    part.pinCheckId.clear();
    part.note.clear();
    return true;
}

bool Press(Store& store) {
    PanicConsentPart& part = store.panicConsent;
    if (part.step != ConsentStep::Open) {
        qCDebug(lcConsent) << "press ignored; step" << StepTag(part.step);
        return false;
    }
    if (store.session.keeperGone) {
        qCDebug(lcConsent) << "refused: no keeper to check the PIN";
        Back(part, kNoUnlockCheck);
        return true;
    }
    part.step = ConsentStep::PinWanted;
    part.note.clear();
    qCDebug(lcConsent) << "the PIN goes to the keeper";
    return true;
}

bool PinSent(Store& store, const QString& requestId) {
    PanicConsentPart& part = store.panicConsent;
    if (part.step != ConsentStep::PinWanted) {
        return false;
    }
    if (requestId.isEmpty()) {
        qCDebug(lcConsent) << "refused: the PIN check was not sent";
        Back(part, kNoUnlockCheck);
        return true;
    }
    part.step = ConsentStep::PinOut;
    part.pinCheckId = requestId;
    qCDebug(lcConsent) << "PIN check out:" << requestId;
    return true;
}

bool PinChecked(Store& store, const QString& requestId, bool match) {
    PanicConsentPart& part = store.panicConsent;
    if (!PinMatches(part, requestId)) {
        qCDebug(lcConsent) << "check_pin" << requestId << "no longer waited for; dropped";
        return false;
    }
    if (!match) {
        qCDebug(lcConsent) << "refused: the PIN was wrong";
        Back(part, kWrongPin);
        return true;
    }
    if (!settings_draft::HoldSelfDestruct(store)) {
        qCDebug(lcConsent) << "refused: the draft did not take self-destruct";
        Back(part, kDraftBusy);
        return true;
    }
    part.step = ConsentStep::Closed;
    part.pinCheckId.clear();
    part.note.clear();
    ++part.given;
    qCDebug(lcConsent) << "consent given; self-destruct is in the draft";
    return true;
}

bool PinRefused(Store& store, const QString& requestId) {
    PanicConsentPart& part = store.panicConsent;
    if (!PinMatches(part, requestId)) {
        return false;
    }
    qCDebug(lcConsent) << "refused: the keeper could not check the PIN";
    Back(part, kNoUnlockCheck);
    return true;
}

bool End(Store& store) {
    if (store.panicConsent.step == ConsentStep::Closed) {
        return false;
    }
    qCDebug(lcConsent) << "the run ends at a lock or with the keeper";
    return Cancel(store);
}

}  
