
#include <QLatin1StringView>

#include "src/core/devicelink.h"

namespace haoma::desktop::devicelink {
namespace {

QString Normalise(const QString& code) {
    QString norm = code.trimmed().toLower();
    norm.replace(QLatin1Char('-'), QLatin1Char('_'));
    return norm;
}

}  

FailureText ExplainFailure(const QString& code) {
    const QString norm = Normalise(code);
    if (norm.isEmpty()) {
        return FailureText{.headline = QString::fromUtf8(kFailureFallback), .guidance = {}};
    }
    if (norm.contains(QLatin1StringView("no_answer"))) {
        return FailureText{
            .headline = QStringLiteral("The link may have gone through."),
            .guidance = {QStringLiteral(
                             "Restart the app, then read the linked-device list on this device. If it lists the "
                             "other device, this one catches up on its own. If it does not, this device kept "
                             "part of a join that never finished: erase it under %1, then join again.")
                             .arg(QString::fromUtf8(kWipePath))},
        };
    }
    if (norm.contains(QLatin1StringView("not_empty")) || norm.contains(QLatin1StringView("has_contact")) ||
        norm.contains(QLatin1StringView("has_chat")) || norm.contains(QLatin1StringView("has_peer")) ||
        norm.contains(QLatin1StringView("nonempty"))) {
        return FailureText{
            .headline =
                QStringLiteral("This device already has contacts or chats, so it cannot join another device."),
            .guidance = {QStringLiteral("A joining device takes on the other device's identity whole, which "
                                        "only works from a clean slate."),
                         QStringLiteral("Use a device you have not set up yet, or erase this one under %1, "
                                        "then join again.")
                             .arg(QString::fromUtf8(kWipePath))},
        };
    }
    if (norm.contains(QLatin1StringView("peer_check")) || norm.contains(QLatin1StringView("registry"))) {
        return FailureText{
            .headline = QStringLiteral("This device could not confirm it is a clean slate, so it did not join."),
            .guidance = {QStringLiteral("Joining is only safe from a device with no contacts and no chats, and "
                                        "that could not be checked just now."),
                         QStringLiteral("Check that this device's daemon is up, then join again.")},
        };
    }
    if (norm.contains(QLatin1StringView("bundle"))) {
        return FailureText{
            .headline = QStringLiteral("The other device never sent its identity, so this device stayed "
                                        "unchanged."),
            .guidance = {QStringLiteral("The handshake got as far as connecting, then stopped. Nothing was "
                                        "adopted and nothing was linked."),
                         QStringLiteral("Offer the link again on the other device and enter the fresh words "
                                        "here.")},
        };
    }
    if (norm.contains(QLatin1StringView("expire")) || norm.contains(QLatin1StringView("timeout")) ||
        norm.contains(QLatin1StringView("timed_out"))) {
        return FailureText{
            .headline = QString::fromUtf8(kOfferRanOut),
            .guidance = {QStringLiteral("Offer the link again and enter the fresh words on the other device.")},
        };
    }
    if (norm.contains(QLatin1StringView("cancel")) || norm.contains(QLatin1StringView("withdraw"))) {
        return FailureText{.headline = QStringLiteral("The offer was withdrawn before the other device joined."),
                            .guidance = {}};
    }
    if (norm.contains(QLatin1StringView("already_linked")) || norm.contains(QLatin1StringView("already_a_device"))) {
        return FailureText{
            .headline = QStringLiteral("This device already has a linked device, and you can only have one."),
            .guidance = {QStringLiteral("Unlink it from the linked-device list, then link the new device.")},
        };
    }
    if (norm.contains(QLatin1StringView("word"))) {
        return FailureText{
            .headline = QStringLiteral("Those words did not open a link offer."),
            .guidance = {QStringLiteral(
                "Re-read them from the offering device, all of them, in order, then join again.")},
        };
    }
    if (norm.contains(QLatin1StringView("unreachable")) || norm.contains(QLatin1StringView("dial")) ||
        norm.contains(QLatin1StringView("connect"))) {
        return FailureText{
            .headline = QStringLiteral("This device could not reach the one that made the offer."),
            .guidance = {QStringLiteral(
                "Both devices need a working Tor connection. Check the status on each, then try again.")},
        };
    }
    return FailureText{.headline = QString::fromUtf8(kFailureFallback), .guidance = {norm}};
}

QString VerifyReasonLine(const QString& reason) {
    if (reason == QLatin1StringView("answer_did_not_check_out")) {
        return QString::fromUtf8(kVerifyAnswerBad);
    }
    if (reason == QLatin1StringView("no_salt_for_sibling")) {
        return QString::fromUtf8(kVerifyNoDetails);
    }
    if (reason == QLatin1StringView("not_my_device")) {
        return QString::fromUtf8(kVerifyNotMyDevice);
    }
    if (reason == QLatin1StringView("bad_pin_shape")) {
        return QString::fromUtf8(kPinFourDigits);
    }
    return QString::fromUtf8(kVerifyNotSent);
}

}  
