
#include <QtTest/QtTest>

#include <QList>

#include <array>
#include <initializer_list>

#include "src/core/screens.h"

namespace {

using haoma::desktop::screens::Event;
using haoma::desktop::screens::Mode;
using haoma::desktop::screens::Screen;
using haoma::desktop::screens::State;
namespace screens = haoma::desktop::screens;

QList<State> AllStates() {
    QList<State> states;
    for (const Screen screen : screens::kScreens) {
        for (const Mode mode : screens::kModes) {
            for (const bool shown : {true, false}) {
                for (int pins = 0; pins <= screens::kMaxPinChecks; ++pins) {
                    for (int strikes = 0; strikes < screens::kMaxStrikes; ++strikes) {
                        for (int locks = 0; locks <= 2; ++locks) {
                            for (const bool quitting : {false, true}) {
                                const State s{screen, mode, shown, pins, strikes, locks, quitting};
                                if (screens::Valid(s)) {
                                    states.append(s);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return states;
}

Mode ModeOf(Event event) {
    switch (event) {
        case Event::ToUnlocked:
        case Event::ToUnlockedLate:
            return Mode::Unlocked;
        case Event::ToSoftLock:
            return Mode::SoftLock;
        case Event::ToSafeLock:
            return Mode::SafeLock;
        case Event::ToHardLock:
            return Mode::HardLock;
        default:
            return Mode::None;
    }
}

bool IsModeEvent(Event event) { return ModeOf(event) != Mode::None; }

bool Waits(const State& s) { return s.pinChecks > 0 || s.screen == Screen::Unlocking; }

State Walk(State s, std::initializer_list<Event> events) {
    for (const Event event : events) {
        s = screens::Next(s, event);
    }
    return s;
}

QString Describe(const State& s, Event event) {
    return QStringLiteral("screen %1 mode %2 shown %3 pins %4 strikes %5 locks %6 quitting %7 event %8")
        .arg(static_cast<int>(s.screen))
        .arg(static_cast<int>(s.mode))
        .arg(s.shown)
        .arg(s.pinChecks)
        .arg(s.strikes)
        .arg(s.locksOut)
        .arg(s.quitting)
        .arg(static_cast<int>(event));
}

constexpr State kHardCover{Screen::Cover, Mode::HardLock, true, 0, 0};
constexpr State kSafeCover{Screen::Cover, Mode::SafeLock, true, 0, 0};
constexpr State kSoftCover{Screen::Cover, Mode::SoftLock, true, 0, 0};
constexpr State kUnlockedCover{Screen::Cover, Mode::Unlocked, true, 0, 0};
constexpr State kMessenger{Screen::Messenger, Mode::Unlocked, true, 0, 0};
constexpr State kHardPassphrase{Screen::PassphraseWindow, Mode::HardLock, true, 0, 0};

constexpr auto kLocks = std::to_array<Event>({
    Event::CloseWindow, Event::SecondLaunch, Event::TripleEscape, Event::FileQuit, Event::Idle, Event::KeeperGone,
    Event::LockSent,
});

}  

class ScreensTest : public QObject {
    Q_OBJECT

   private slots:
    void EveryPairEndsInAValidState();
    void OnlyTheKeeperSetsTheMode();
    void LocksEndOnTheCover();
    void MessengerOnlyForAWaitingWindow();
    void PassphraseWindowOnlyAfterAMatch();
    void ArmingNeedsTheKeeper();
    void ArmingWaitsForTheLock();

    void SoftLockPinOpensTheMessenger();
    void HardLockPinOpensThePassphraseWindow();
    void WrongPinShowsNothing();
    void ThirdWrongPassphraseReturnsToTheCover();
    void OtherRefusalIsNoStrike();
    void TimeoutReturnsToTheCoverButNotWhileUnlocking();
    void CloseReturnsToTheCoverButNotWhileUnlocking();
    void SafeToHardKeepsThePassphraseWindow();
    void SecondLaunchShowsTheCover();
    void KeeperGoneLeavesANotesApp();
    void QuitHidesForGood();

    void LateUnlockOpensNothing();
    void LatePinMatchOpensNothing();
    void UnlockedWithNoWaitShowsTheCover();
    void LateUnlockedKeepsTheNewerCheck();
    void TwoPinsInFlight();

    void LocksOutCountTheReplies();
    void IdleRaceOpensTheMessengerAfterTheReply();
};

void ScreensTest::EveryPairEndsInAValidState() {
    const QList<State> states = AllStates();
    QVERIFY(!states.isEmpty());
    for (const State& s : states) {
        for (const Event event : screens::kEvents) {
            QVERIFY2(screens::Valid(screens::Next(s, event)), qPrintable(Describe(s, event)));
        }
    }
}

void ScreensTest::OnlyTheKeeperSetsTheMode() {
    for (const State& s : AllStates()) {
        for (const Event event : screens::kEvents) {
            const Mode after = screens::Next(s, event).mode;
            Mode want = s.mode;
            if (IsModeEvent(event)) {
                want = ModeOf(event);
            } else if (event == Event::KeeperGone) {
                want = Mode::None;
            }
            QVERIFY2(after == want, qPrintable(Describe(s, event)));
        }
    }
}

void ScreensTest::LocksEndOnTheCover() {
    for (const State& s : AllStates()) {
        for (const Event event : kLocks) {
            const State after = screens::Next(s, event);
            QVERIFY2(after.screen == Screen::Cover && !Waits(after), qPrintable(Describe(s, event)));
        }
        if (s.mode == Mode::Unlocked) {
            for (const Event event : {Event::ToSoftLock, Event::ToSafeLock, Event::ToHardLock}) {
                QVERIFY2(screens::Next(s, event).screen == Screen::Cover, qPrintable(Describe(s, event)));
            }
        }
    }
}

void ScreensTest::MessengerOnlyForAWaitingWindow() {
    for (const State& s : AllStates()) {
        if (s.screen == Screen::Messenger) {
            continue;
        }
        for (const Event event : screens::kEvents) {
            if (screens::Next(s, event).screen != Screen::Messenger) {
                continue;
            }
            const bool allowed = Waits(s) && (event == Event::ToUnlocked ||
                                              (event == Event::PinMatch && s.mode == Mode::Unlocked));
            QVERIFY2(allowed, qPrintable(Describe(s, event)));
        }
    }
}

void ScreensTest::PassphraseWindowOnlyAfterAMatch() {
    for (const State& s : AllStates()) {
        if (screens::OnPassphrase(s.screen)) {
            continue;
        }
        for (const Event event : screens::kEvents) {
            if (screens::OnPassphrase(screens::Next(s, event).screen)) {
                QVERIFY2(event == Event::PinMatch && s.pinChecks > 0, qPrintable(Describe(s, event)));
            }
        }
    }
}

void ScreensTest::ArmingNeedsTheKeeper() {
    const State none{Screen::Cover, Mode::None, true, 0, 0};
    QCOMPARE(screens::Next(none, Event::ArmKeys).screen, Screen::Cover);
    QCOMPARE(screens::Next(kHardCover, Event::ArmKeys).screen, Screen::Armed);
    QCOMPARE(screens::Next(kMessenger, Event::ArmKeys).screen, Screen::Messenger);
}

void ScreensTest::ArmingWaitsForTheLock() {
    int checked = 0;
    for (const State& s : AllStates()) {
        if (s.locksOut == 0) {
            continue;
        }
        ++checked;
        QVERIFY2(screens::Next(s, Event::ArmKeys) == s, qPrintable(Describe(s, Event::ArmKeys)));
    }
    QVERIFY(checked > 0);
}

void ScreensTest::SoftLockPinOpensTheMessenger() {
    State s = Walk(kSoftCover, {Event::ArmKeys, Event::SubmitPin});
    QCOMPARE(s.pinChecks, 1);
    s = Walk(s, {Event::ToUnlocked, Event::PinMatch});
    QCOMPARE(s, kMessenger);
}

void ScreensTest::HardLockPinOpensThePassphraseWindow() {
    State s = Walk(kHardCover, {Event::ArmKeys, Event::SubmitPin});
    QCOMPARE(s.screen, Screen::Cover);
    s = Walk(s, {Event::PinMatch});
    QCOMPARE(s, kHardPassphrase);
    s = Walk(s, {Event::SubmitPassphrase});
    QCOMPARE(s.screen, Screen::Unlocking);
    s = Walk(s, {Event::ToUnlocked});
    QCOMPARE(s, kMessenger);
}

void ScreensTest::WrongPinShowsNothing() {
    QCOMPARE(Walk(kSafeCover, {Event::ArmKeys, Event::SubmitPin, Event::PinMiss}), kSafeCover);
    QCOMPARE(Walk(kSoftCover, {Event::ArmKeys, Event::SubmitPin, Event::ToSafeLock, Event::PinMiss}), kSafeCover);
}

void ScreensTest::ThirdWrongPassphraseReturnsToTheCover() {
    State s = Walk(kHardPassphrase, {Event::SubmitPassphrase, Event::WrongPassphrase});
    QCOMPARE(s.screen, Screen::PassphraseWindow);
    QCOMPARE(s.strikes, 1);
    s = Walk(s, {Event::SubmitPassphrase, Event::WrongPassphrase});
    QCOMPARE(s.strikes, 2);
    s = Walk(s, {Event::SubmitPassphrase, Event::WrongPassphrase});
    QCOMPARE(s, kHardCover);
    s = Walk(s, {Event::ArmKeys, Event::SubmitPin, Event::PinMatch});
    QCOMPARE(s, kHardPassphrase);
}

void ScreensTest::OtherRefusalIsNoStrike() {
    const State s = Walk(kHardPassphrase, {Event::SubmitPassphrase, Event::UnlockRefused});
    QCOMPARE(s, kHardPassphrase);
}

void ScreensTest::TimeoutReturnsToTheCoverButNotWhileUnlocking() {
    QCOMPARE(Walk(kHardPassphrase, {Event::PassphraseTimeout}), kHardCover);
    const State unlocking = Walk(kHardPassphrase, {Event::SubmitPassphrase});
    QCOMPARE(Walk(unlocking, {Event::PassphraseTimeout}), unlocking);
}

void ScreensTest::CloseReturnsToTheCoverButNotWhileUnlocking() {
    QCOMPARE(Walk(kHardPassphrase, {Event::ClosePassphrase}), kHardCover);
    const State struck = Walk(kHardPassphrase, {Event::SubmitPassphrase, Event::WrongPassphrase});
    QCOMPARE(struck.strikes, 1);
    QCOMPARE(Walk(struck, {Event::ClosePassphrase}), kHardCover);
    const State unlocking = Walk(kHardPassphrase, {Event::SubmitPassphrase});
    QCOMPARE(Walk(unlocking, {Event::ClosePassphrase}), unlocking);
    QCOMPARE(Walk(kHardCover, {Event::ClosePassphrase}), kHardCover);
}

void ScreensTest::SafeToHardKeepsThePassphraseWindow() {
    const State safe{Screen::Unlocking, Mode::SafeLock, true, 0, 1};
    const State s = Walk(safe, {Event::ToHardLock, Event::UnlockRefused});
    QCOMPARE(s, (State{Screen::PassphraseWindow, Mode::HardLock, true, 0, 1}));
}

void ScreensTest::SecondLaunchShowsTheCover() {
    QCOMPARE(Walk(kMessenger, {Event::SecondLaunch}), kUnlockedCover);
    QCOMPARE(Walk(kSoftCover, {Event::CloseWindow, Event::SecondLaunch}), kSoftCover);
    QCOMPARE(Walk(kUnlockedCover, {Event::ArmKeys, Event::SubmitPin, Event::PinMatch}), kMessenger);
}

void ScreensTest::KeeperGoneLeavesANotesApp() {
    const State s = Walk(kMessenger, {Event::KeeperGone, Event::ArmKeys, Event::SubmitPin, Event::PinMatch});
    QCOMPARE(s, (State{Screen::Cover, Mode::None, true, 0, 0}));
}

void ScreensTest::QuitHidesForGood() {
    QCOMPARE(Walk(kMessenger, {Event::FileQuit}), (State{Screen::Cover, Mode::Unlocked, false, 0, 0, 0, true}));
    int checked = 0;
    for (const State& s : AllStates()) {
        if (!s.quitting) {
            continue;
        }
        ++checked;
        for (const Event event : screens::kEvents) {
            const State after = screens::Next(s, event);
            QVERIFY2(after.quitting && !after.shown, qPrintable(Describe(s, event)));
        }
    }
    QVERIFY(checked > 0);
}

void ScreensTest::LateUnlockOpensNothing() {
    const State unlocking = Walk(kHardPassphrase, {Event::SubmitPassphrase});
    for (const Event lock : kLocks) {
        if (lock == Event::KeeperGone) {
            continue;  
        }
        const State s = Walk(unlocking, {lock, Event::ToUnlocked});
        QVERIFY2(s.screen == Screen::Cover, qPrintable(Describe(unlocking, lock)));
    }
    QCOMPARE(Walk(unlocking, {Event::CloseWindow, Event::SecondLaunch, Event::ToUnlocked}), kUnlockedCover);
    QCOMPARE(Walk(unlocking, {Event::CloseWindow, Event::ToUnlocked, Event::SecondLaunch}), kUnlockedCover);
}

void ScreensTest::LatePinMatchOpensNothing() {
    for (const Event lock : kLocks) {
        if (lock == Event::KeeperGone) {
            continue;
        }
        const State hard = Walk(kHardCover, {Event::ArmKeys, Event::SubmitPin, lock, Event::PinMatch});
        QVERIFY2(hard.screen == Screen::Cover, qPrintable(Describe(kHardCover, lock)));
        const State soft =
            Walk(kSoftCover, {Event::ArmKeys, Event::SubmitPin, lock, Event::ToUnlocked, Event::PinMatch});
        QVERIFY2(soft.screen == Screen::Cover, qPrintable(Describe(kSoftCover, lock)));
    }
}

void ScreensTest::UnlockedWithNoWaitShowsTheCover() {
    QCOMPARE(Walk(kSoftCover, {Event::ToUnlocked}), kUnlockedCover);
    QCOMPARE(Walk(State{}, {Event::ToUnlocked}), kUnlockedCover);
}

void ScreensTest::LateUnlockedKeepsTheNewerCheck() {
    State s = Walk(kSoftCover, {Event::ArmKeys, Event::SubmitPin, Event::TripleEscape, Event::ArmKeys,
                                Event::SubmitPin, Event::ToUnlockedLate});
    QCOMPARE(s, (State{Screen::Cover, Mode::Unlocked, true, 1, 0}));
    QCOMPARE(Walk(s, {Event::PinMatch}), kMessenger);
    QCOMPARE(Walk(s, {Event::PinMiss}), kUnlockedCover);
    QCOMPARE(Walk(kHardPassphrase, {Event::SubmitPassphrase, Event::ToUnlockedLate}), kUnlockedCover);
}

void ScreensTest::TwoPinsInFlight() {
    State s = Walk(kSoftCover, {Event::ArmKeys, Event::SubmitPin, Event::ArmKeys, Event::SubmitPin});
    QCOMPARE(s.pinChecks, 2);
    s = Walk(s, {Event::PinMiss, Event::ToUnlocked, Event::PinMatch});
    QCOMPARE(s, kMessenger);
    s = kHardCover;
    for (int i = 0; i <= screens::kMaxPinChecks; ++i) {
        s = Walk(s, {Event::ArmKeys, Event::SubmitPin});
    }
    QCOMPARE(s.pinChecks, screens::kMaxPinChecks);
    for (int i = 0; i < screens::kMaxPinChecks; ++i) {
        s = Walk(s, {Event::PinMiss});
    }
    QCOMPARE(Walk(s, {Event::PinMatch}), kHardCover);
}

void ScreensTest::LocksOutCountTheReplies() {
    State s = Walk(kMessenger, {Event::LockSent});
    QCOMPARE(s, (State{Screen::Cover, Mode::Unlocked, true, 0, 0, 1}));
    s = Walk(s, {Event::LockSent, Event::LockAnswered, Event::ArmKeys});
    QCOMPARE(s, (State{Screen::Cover, Mode::Unlocked, true, 0, 0, 1}));
    s = Walk(s, {Event::LockAnswered, Event::LockAnswered});
    QCOMPARE(s, kUnlockedCover);
    QCOMPARE(Walk(s, {Event::ArmKeys}).screen, Screen::Armed);
    QCOMPARE(Walk(kSoftCover, {Event::LockSent, Event::KeeperGone}),
             (State{Screen::Cover, Mode::None, true, 0, 0, 0}));
}

void ScreensTest::IdleRaceOpensTheMessengerAfterTheReply() {
    State s = Walk(kMessenger, {Event::Idle, Event::LockSent, Event::ArmKeys, Event::SubmitPin});
    QCOMPARE(s, (State{Screen::Cover, Mode::Unlocked, true, 0, 0, 1}));
    s = Walk(s, {Event::ToSoftLock, Event::ArmKeys, Event::LockAnswered});
    QCOMPARE(s, kSoftCover);
    s = Walk(s, {Event::ArmKeys, Event::SubmitPin, Event::ToUnlocked, Event::PinMatch});
    QCOMPARE(s, kMessenger);
}

QTEST_MAIN(ScreensTest)
#include "screens_test.moc"
