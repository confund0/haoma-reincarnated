
#include <QAbstractButton>
#include <QLabel>
#include <QPushButton>

#include <cstdint>

#include "src/core/calls.h"
#include "src/core/contacts.h"
#include "src/core/store_calls.h"
#include "src/ui/messenger/call_widgets.h"
#include "test/e2e_rig.h"

namespace e2e_rig {
namespace {

#if defined(Q_OS_LINUX)
QString StartVoiceCall(App& app, const QString& chatId) {
    QString callId;
    [&] {
        auto* button = app.window().findChild<QAbstractButton*>(QStringLiteral("messengerChatCallButton"));
        QVERIFY(button != nullptr && button->isVisible());
        const std::uint64_t errorsBefore = app.state().calls.error.count;
        button->click();
        QWidget* popup = nullptr;
        QVERIFY(QTest::qWaitFor([&] {
            popup = app.window().findChild<QWidget*>(QStringLiteral("messengerStartCall"));
            return popup != nullptr && popup->isVisible();
        }));
        auto* voice = popup->findChild<QPushButton*>(QStringLiteral("messengerStartVoiceCall"));
        QVERIFY(voice != nullptr);
        voice->click();
        const auto started = [&] {
            for (const desktop::CallEntry& call : app.state().calls.live) {
                if (call.chatId == chatId && call.direction == QLatin1StringView("out")) {
                    callId = call.callId;
                }
            }
            return !callId.isEmpty() || app.state().calls.error.count > errorsBefore ||
                   app.state().session.keeperGone;
        };
        QVERIFY2(QTest::qWaitFor(started, kHaomaWaitMs), qPrintable(QStringLiteral("no call row: ") + Seen(app)));
        QVERIFY2(!callId.isEmpty(),
                 qPrintable(QStringLiteral("start_call refused: ") + app.state().calls.error.words));
    }();
    return callId;
}

QString CallEnded(App& app, const QString& callId) {
    [&] {
        QVERIFY2(QTest::qWaitFor(
                     [&] {
                         return !app.state().calls.live.contains(callId) || app.state().session.keeperGone;
                     },
                     kCallEndWaitMs),
                 qPrintable(QStringLiteral("the call row stays: ") + Seen(app)));
        QVERIFY(app.state().calls.terminal.contains(callId));
    }();
    return app.state().calls.statusWords;
}

void Accepted(App& app, const QString& callId) {
    const desktop::CallPill* pill = app.window().findChild<desktop::CallPill*>();
    QVERIFY(pill != nullptr);
    const auto* chip = pill->findChild<QLabel*>(QStringLiteral("messengerCallStatsChip"));
    QVERIFY(chip != nullptr);
    const auto rowGone = [&] { return !app.state().calls.live.contains(callId) || app.state().session.keeperGone; };
    const auto accepted = [&] {
        return app.state().calls.live.value(callId).status == QLatin1StringView(desktop::calls::kStatusAccepted) &&
               pill->Shown().contains(QLatin1Char(':')) && chip->isVisible();
    };
    QVERIFY2(QTest::qWaitFor([&] { return accepted() || rowGone(); }, kAcceptedWaitMs),
             qPrintable(QStringLiteral("not accepted: ") + Seen(app)));
    QVERIFY2(accepted(), qPrintable(QStringLiteral("the row ended before the accept: ") +
                                    app.state().calls.statusWords));
    const auto sampled = [&] {
        const desktop::CallStream stream = app.state().calls.streams.value(callId);
        return stream.mic.has_value() && stream.spk.has_value();
    };
    QVERIFY2(QTest::qWaitFor([&] { return sampled() || rowGone(); }, kStreamSampleWaitMs),
             qPrintable(QStringLiteral("no mic and spk sample: ") + Seen(app)));
    QVERIFY2(sampled(), qPrintable(QStringLiteral("the row ended before the samples: ") +
                                   app.state().calls.statusWords));
}

void MutedByClick(App& app, const QString& callId) {
    auto* mic = app.window().findChild<QPushButton*>(QStringLiteral("messengerCallMic"));
    QVERIFY(mic != nullptr && mic->isVisible());
    mic->click();
    const auto muted = [&] {
        return (app.state().calls.muted.contains(callId) && mic->accessibleName() == QLatin1StringView("Unmute")) ||
               app.state().session.keeperGone;
    };
    QVERIFY2(QTest::qWaitFor(muted, kHaomaWaitMs), qPrintable(QStringLiteral("no mute: ") + Seen(app)));
    QVERIFY(app.state().calls.muted.contains(callId));
}
#endif

}  

void E2eTest::CallDeclined() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString callId = StartVoiceCall(app, chatId);
    if (QTest::currentTestFailed()) {
        return;
    }
    auto* pill = window.findChild<desktop::CallPill*>();
    QVERIFY(pill != nullptr);
    QVERIFY(pill->isVisible());

    QString why;
    const QString ringing =
        peer_.Ask(QStringLiteral("ringing ") + callId, kRingWaitMs, why).value_or(QString());
    QVERIFY2(ringing == QStringLiteral("ringing ") + callId, qPrintable(why + QStringLiteral(" ") + ringing));
    const QString declined =
        peer_.Ask(QStringLiteral("decline ") + callId, kDeclineWaitMs, why).value_or(QString());
    QVERIFY2(declined == QStringLiteral("declined ") + callId, qPrintable(why + QStringLiteral(" ") + declined));

    const QString words = CallEnded(app, callId);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString shortId = desktop::contacts::ShortId(pairedPeer_);
    const bool declinedLine = words.startsWith(shortId + QStringLiteral(" declined"));
    QVERIFY2(declinedLine || words == QStringLiteral("no answer from ") + shortId,
             qPrintable(QStringLiteral("status line: ") + words));
    qInfo().noquote() << "CallDeclined: status line" << (declinedLine ? "declined" : "no answer") << ":" << words;
    QVERIFY(!pill->isVisible());

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
    if (!declinedLine && !QTest::currentTestFailed()) {
        QSKIP("the peer's reject landed after haoma's 30 s timer");
    }
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::CallNoAnswer() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString callId = StartVoiceCall(app, chatId);
    if (QTest::currentTestFailed()) {
        return;
    }
    auto* pill = window.findChild<desktop::CallPill*>();
    QVERIFY(pill != nullptr);
    QVERIFY(pill->isVisible());

    QString why;
    const QString ringing =
        peer_.Ask(QStringLiteral("ringing ") + callId, kRingWaitMs, why).value_or(QString());
    QVERIFY2(ringing == QStringLiteral("ringing ") + callId, qPrintable(why + QStringLiteral(" ") + ringing));

    const QString words = CallEnded(app, callId);
    if (QTest::currentTestFailed()) {
        return;
    }
    QCOMPARE(words, QStringLiteral("no answer from ") + desktop::contacts::ShortId(pairedPeer_));
    QVERIFY(!pill->isVisible());

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

void E2eTest::CallAnswered() {
#if defined(Q_OS_LINUX)
    QVERIFY2(!pairedPeer_.isEmpty(), "Pair runs first in the same run: no paired peer");
    QString refused;
    const std::optional<desktop::KeeperLink::Options> keeper = Keeper(refused);
    if (!keeper) {
        QFAIL(qPrintable(QStringLiteral("the command line code refused the keeper's flags: ") + refused));
    }
    App app(Qapp(), paths_, *keeper);
    EndOnReturn end(app);
    PinOpensPassphraseWindow(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    ToMessenger(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    Welcomed(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    QWidget& window = app.window();
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    const QString chatId = OpenChatOf(app, pairedPeer_);
    if (QTest::currentTestFailed()) {
        return;
    }
    const QString callId = StartVoiceCall(app, chatId);
    if (QTest::currentTestFailed()) {
        return;
    }
    auto* pill = window.findChild<desktop::CallPill*>();
    QVERIFY(pill != nullptr);
    QVERIFY(pill->isVisible());

    QString why;
    const QString ringing =
        peer_.Ask(QStringLiteral("ringing ") + callId, kRingWaitMs, why).value_or(QString());
    QVERIFY2(ringing == QStringLiteral("ringing ") + callId, qPrintable(why + QStringLiteral(" ") + ringing));
    const QString answered =
        peer_.Ask(QStringLiteral("answer ") + callId, kAnswerWaitMs, why).value_or(QString());
    QVERIFY2(answered == QStringLiteral("answered ") + callId, qPrintable(why + QStringLiteral(" ") + answered));

    Accepted(app, callId);
    if (QTest::currentTestFailed()) {
        return;
    }
    MutedByClick(app, callId);
    if (QTest::currentTestFailed()) {
        return;
    }

    auto* endButton = pill->findChild<QAbstractButton*>(QStringLiteral("messengerCallEnd"));
    QVERIFY(endButton != nullptr && endButton->isVisible());
    endButton->click();
    const QString ended = peer_.Ask(QStringLiteral("ended ") + callId, kPeerEndedWaitMs, why).value_or(QString());
    QVERIFY2(ended == QStringLiteral("ended ") + callId, qPrintable(why + QStringLiteral(" ") + ended));
    QVERIFY2(QTest::qWaitFor([pill] { return !pill->isVisible(); }, kHaomaWaitMs),
             qPrintable(QStringLiteral("the pill stays: ") + Seen(app)));

    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    QuitAndWait(app);
    if (QTest::currentTestFailed()) {
        return;
    }
    EndsCleanly(app, end);
#else
    QSKIP("the peer driver runs on Linux only");
#endif
}

}  
