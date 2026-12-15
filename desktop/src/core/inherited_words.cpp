
#include <QJsonValue>
#include <QLatin1StringView>

#include "src/core/inherited.h"

namespace haoma::desktop::inherited {
namespace {

bool Has(const QString& norm, const char* token) { return norm.contains(QLatin1StringView(token)); }

}  

QString Unworded(const QString& norm) {
    if (norm.isEmpty()) {
        return QStringLiteral("The daemon gave no reason.");
    }
    return QStringLiteral("The daemon refused with \"%1\", which this build has no wording for.").arg(norm);
}

QStringList Refusal::Lines() const { return QStringList{headline} + guidance; }

Refusal ExplainOffer(const QString& code) {
    const QString norm = NormalisedCode(code);
    const QString standsEarlier =
        QStringLiteral("An invitation offered earlier may still stand. If it does, this row changes to invitation sent.");
    if (norm.isEmpty()) {
        return {.headline = QStringLiteral("The invitation was not offered."), .guidance = {Unworded(norm)}, .worded = false};
    }
    if (Has(norm, "no_answer")) {
        return {.headline = QStringLiteral("The invitation had no answer."),
                .guidance = {QStringLiteral("No answer came back from the daemon, so this device cannot say whether the "
                                            "invitation went out."),
                             QStringLiteral("If it did, this row changes to invitation sent once the daemon is back. "
                                            "Offer again only if it does not, because a second invitation retires the "
                                            "first.")}};
    }
    if (Has(norm, "self_check_failed")) {
        return {.headline = QString::fromUtf8(kTorSlow), .guidance = {QStringLiteral("Nothing new went out.")}};
    }
    if (Has(norm, "offer_in_progress")) {
        return {.headline = QStringLiteral("Another invitation is being offered right now."),
                .guidance = {QStringLiteral(
                    "Nothing went out for this contact. Pair again once the other offer has finished.")}};
    }
    if (Has(norm, "already_paired")) {
        return {.headline = QStringLiteral("This device is already paired with every device of that person it knows of."),
                .guidance = {QStringLiteral("An invitation is for a contact this device has no pairing with. Open the "
                                            "conversation and write to them instead.")}};
    }
    if (Has(norm, "contact_offers")) {
        return {.headline = QStringLiteral("That person's device offers this pairing, not this one."),
                .guidance = {QStringLiteral(
                    "Nothing went out. Their invitation shows under invitations when it arrives; accept it there.")}};
    }
    if (Has(norm, "nothing_open")) {
        return {.headline =
                    QStringLiteral("An invitation from this device already stands for each device of that person."),
                .guidance = {QStringLiteral("Nothing new went out, and nothing was taken back.")}};
    }
    if (Has(norm, "invitation_from_contact")) {
        return {.headline = QStringLiteral("That person's device has already sent this device an invitation."),
                .guidance = {QStringLiteral("Nothing went out. Accept their invitation under invitations.")}};
    }
    if (Has(norm, "unknown_contact")) {
        return {.headline = QStringLiteral("No conversation on this device belongs to that person."),
                .guidance = {QStringLiteral("This list may be out of date. Click Read again.")}};
    }
    if (Has(norm, "not_inherited")) {
        return {.headline = QStringLiteral("That conversation did not come from one of your own devices."),
                .guidance = {QStringLiteral("An invitation travels through a device of yours that still holds a "
                                            "pairing with that person, and this contact reached you some other way.")}};
    }
    if (Has(norm, "no_sibling")) {
        return {.headline = QStringLiteral("This device has no linked device to carry the invitation."),
                .guidance = {QStringLiteral("The invitation reaches that person through a device of yours that is "
                                            "still paired with them."),
                             QStringLiteral("Link this device to another of yours in Settings, under Linked devices.")}};
    }
    if (Has(norm, "rail_send_failed")) {
        return {.headline = QStringLiteral("None of your devices accepted the invitation to pass on."),
                .guidance = {QStringLiteral(
                    "They may be offline. Check that your linked device is on, then pair again.")}};
    }
    const QString couldNotRecord = QStringLiteral("This device could not record the invitation, so it took it back.");
    const QString storage = QStringLiteral("If it keeps failing, this device's storage is the thing to look at.");
    if (Has(norm, "tag_failed") || Has(norm, "key_stash_failed")) {
        return {.headline = couldNotRecord, .guidance = {standsEarlier, storage}};
    }
    if (Has(norm, "persist_failed") || Has(norm, "store_read_failed")) {
        return {.headline = couldNotRecord,
                .guidance = {QStringLiteral("Pair again; if it keeps failing, this device's storage is the thing to "
                                            "look at.")}};
    }
    if (Has(norm, "invite_failed") || Has(norm, "build_failed")) {
        return {.headline = QStringLiteral("This device could not mint a pairing to offer."),
                .guidance = {QStringLiteral("Check that Tor is up in the Status tab, then pair again."), standsEarlier}};
    }
    if (Has(norm, "backend_unavailable") || Has(norm, "not_ready")) {
        return {.headline = QStringLiteral("The daemon is not ready to offer an invitation."),
                .guidance = {QStringLiteral("Wait until the Status tab shows the backend up, then pair again."),
                             standsEarlier}};
    }
    if (Has(norm, "bad_request")) {
        return {.headline = QStringLiteral("The daemon could not tell which person this was for."),
                .guidance = {QStringLiteral("Pair again from this list.")}};
    }
    if (Has(norm, "encode_frame")) {
        return {.headline = QStringLiteral("The invitation went out, but the daemon's answer could not be read."),
                .guidance = {OfferedUnreadable()}};
    }
    return {.headline = QStringLiteral("The invitation was not offered."), .guidance = {Unworded(norm)}, .worded = false};
}

Refusal ExplainList(const QString& code) {
    const QString norm = NormalisedCode(code);
    const QString headline = QStringLiteral("The contacts with no pairing could not be read.");
    if (Has(norm, "no_answer")) {
        return {.headline = headline,
                .guidance = {QStringLiteral("No answer came back from the daemon. This is not an empty section.")}};
    }
    if (Has(norm, "store_read_failed")) {
        return {.headline = headline,
                .guidance = {QStringLiteral("This is not an empty section. It is a section that failed, and there may "
                                            "be contacts behind it."),
                             QStringLiteral("If it keeps failing, this device's storage is the thing to look at.")}};
    }
    if (Has(norm, "encode_frame")) {
        return {.headline = QStringLiteral("The daemon could not put the contacts into a frame."),
                .guidance = {QStringLiteral("Nothing is wrong with the contacts themselves. A build that keeps doing "
                                            "this is the thing to look at.")}};
    }
    return {.headline = headline, .guidance = {Unworded(norm)}, .worded = false};
}

Refusal ExplainSync(const QString& code) {
    const QString norm = NormalisedCode(code);
    if (Has(norm, "no_answer")) {
        return {.headline = QStringLiteral("The sync request had no answer."),
                .guidance = {QStringLiteral("No answer came back from the daemon, so this device cannot say whether "
                                            "it asked your linked devices."),
                             QStringLiteral("Asking again is safe.")}};
    }
    if (Has(norm, "encode_frame")) {
        return {.headline = QStringLiteral("The daemon's answer could not be read."),
                .guidance = {QStringLiteral("If this device has a linked device, it was asked. Anything missing will "
                                            "appear in the chats as it arrives.")}};
    }
    if (Has(norm, "bad_payload")) {
        return {.headline = QStringLiteral("The daemon could not read the sync request."),
                .guidance = {QStringLiteral(
                    "Nothing was asked. This build and the daemon disagree about the request.")}};
    }
    return {.headline = QStringLiteral("The sync request was refused."), .guidance = {Unworded(norm)}, .worded = false};
}

QString FinishedWords(const QJsonObject& body) {
    const auto count = [&](const char* key) { return body.value(QLatin1StringView(key)).toInt(); };
    const int changes = count("rows_applied") + count("snapshot_applied");
    const int held = count("held");
    const int unreachable = count("unreachable");
    const int answered = count("answered");
    const int siblings = count("siblings");
    const bool timedOut = body.value(QLatin1StringView("timed_out")).toBool();
    QStringList parts;
    if (changes == 1) {
        parts.append(QStringLiteral("1 change"));
    } else if (changes > 1) {
        parts.append(QStringLiteral("%1 changes").arg(changes));
    }
    if (held > 0) {
        parts.append(QStringLiteral("%1 not placed yet").arg(held));
    }
    const QString brought = parts.join(QStringLiteral(", "));
    if (unreachable > 0 && answered == 0 && !timedOut) {
        return unreachable == 1 ? QStringLiteral("Sync failed: could not reach the linked device")
                                : QStringLiteral("Sync failed: could not reach the linked devices");
    }
    if (timedOut || unreachable > 0) {
        QString heard;
        if (answered == 0 && timedOut && unreachable == 0) {
            heard = siblings == 1 ? QStringLiteral("no answer from the linked device")
                                  : QStringLiteral("no answer from the linked devices");
        } else {
            heard = QStringLiteral("%1 of %2 linked devices answered").arg(answered).arg(siblings);
        }
        const QString head = timedOut ? QStringLiteral("Sync stopped waiting") : QStringLiteral("Sync finished");
        return head + QStringLiteral(": ") + heard + (brought.isEmpty() ? QString() : QStringLiteral(", ") + brought);
    }
    const QString name = body.value(QLatin1StringView("full")).toBool() ? QStringLiteral("Full sync finished")
                                                                          : QStringLiteral("Sync finished");
    return name + QStringLiteral(": ") + (brought.isEmpty() ? QStringLiteral("nothing new") : brought);
}

}  
