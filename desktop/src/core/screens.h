
#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace haoma::desktop::screens {

enum class Screen : std::uint8_t {
    Cover,             
    Armed,             
    PassphraseWindow,  
    Unlocking,         
    Messenger,
};

constexpr std::string_view ScreenWord(Screen screen) {
    switch (screen) {
        case Screen::Cover:
            return "cover";
        case Screen::Armed:
            return "armed";
        case Screen::PassphraseWindow:
            return "passphrase_window";
        case Screen::Unlocking:
            return "unlocking";
        case Screen::Messenger:
            return "messenger";
    }
    return "?";
}

enum class Mode : std::uint8_t {
    None,
    Unlocked,
    SoftLock,
    SafeLock,
    HardLock,
};

enum class Event : std::uint8_t {
    ToUnlocked,
    ToUnlockedLate,  
    ToSoftLock,
    ToSafeLock,
    ToHardLock,
    KeeperGone,
    ArmKeys,
    ArmTimeout,
    SubmitPin,
    PinMatch,
    PinMiss,  
    SubmitPassphrase,
    WrongPassphrase,  
    UnlockRefused,    
    PassphraseTimeout,
    ClosePassphrase,  
    Idle,         
    CloseWindow,  
    SecondLaunch,
    TripleEscape,  
    FileQuit,      
    LockSent,      
    LockAnswered,  
};

inline constexpr auto kScreens = std::to_array<Screen>({
    Screen::Cover, Screen::Armed, Screen::PassphraseWindow, Screen::Unlocking, Screen::Messenger,
});
inline constexpr auto kModes = std::to_array<Mode>({
    Mode::None, Mode::Unlocked, Mode::SoftLock, Mode::SafeLock, Mode::HardLock,
});
inline constexpr auto kEvents = std::to_array<Event>({
    Event::ToUnlocked, Event::ToUnlockedLate, Event::ToSoftLock, Event::ToSafeLock, Event::ToHardLock, Event::KeeperGone,
    Event::ArmKeys, Event::ArmTimeout, Event::SubmitPin, Event::PinMatch, Event::PinMiss,
    Event::SubmitPassphrase, Event::WrongPassphrase, Event::UnlockRefused, Event::PassphraseTimeout,
    Event::ClosePassphrase,
    Event::Idle, Event::CloseWindow, Event::SecondLaunch, Event::TripleEscape, Event::FileQuit,
    Event::LockSent, Event::LockAnswered,
});

inline constexpr int kMaxStrikes = 3;
inline constexpr int kMaxPinChecks = 3;

struct State {
    Screen screen = Screen::Cover;
    Mode mode = Mode::None;
    bool shown = true;
    int pinChecks = 0;  
    int strikes = 0;
    int locksOut = 0;  
    bool quitting = false;

    constexpr bool operator==(const State&) const = default;
};

constexpr bool IsLock(Mode mode) {
    switch (mode) {
        case Mode::SoftLock:
        case Mode::SafeLock:
        case Mode::HardLock:
            return true;
        case Mode::None:
        case Mode::Unlocked:
            return false;
    }
    return false;
}

constexpr bool AsksPassphrase(Mode mode) { return mode == Mode::SafeLock || mode == Mode::HardLock; }

constexpr bool OnPassphrase(Screen screen) {
    return screen == Screen::PassphraseWindow || screen == Screen::Unlocking;
}

constexpr bool Valid(const State& s) {
    if (s.strikes < 0 || s.strikes >= kMaxStrikes || s.pinChecks < 0 || s.pinChecks > kMaxPinChecks ||
        s.locksOut < 0) {
        return false;
    }
    if (s.locksOut > 0 && (s.screen != Screen::Cover || s.pinChecks > 0)) {
        return false;
    }
    if (s.strikes > 0 && !OnPassphrase(s.screen)) {
        return false;
    }
    if (s.pinChecks > 0 && (!s.shown || s.mode == Mode::None)) {
        return false;
    }
    if (s.quitting && s.shown) {
        return false;
    }
    switch (s.screen) {
        case Screen::Cover:
            return true;
        case Screen::Armed:
            return s.shown && s.mode != Mode::None;
        case Screen::PassphraseWindow:
        case Screen::Unlocking:
            return s.shown && AsksPassphrase(s.mode);
        case Screen::Messenger:
            return s.shown && s.mode == Mode::Unlocked;
    }
    return false;
}

constexpr State Locked(State s) {
    s.screen = Screen::Cover;
    s.pinChecks = 0;
    s.strikes = 0;
    return s;
}

constexpr State ToMode(State s, Mode mode) {
    if (s.mode == mode) {
        return s;
    }
    const Mode before = s.mode;
    const bool waits = s.screen == Screen::Unlocking || s.pinChecks > 0;
    s.mode = mode;
    if (mode == Mode::Unlocked) {
        if (!waits) {
            return Locked(s);
        }
        s.screen = Screen::Messenger;
        s.strikes = 0;
        return s;
    }
    if (IsLock(before) && IsLock(mode)) {
        return Valid(s) ? s : Locked(s);
    }
    return Locked(s);
}

constexpr State Next(State s, Event event) {
    switch (event) {
        case Event::ToUnlocked:
            return ToMode(s, Mode::Unlocked);
        case Event::ToUnlockedLate:
            if (s.mode == Mode::Unlocked) {
                return s;
            }
            s.mode = Mode::Unlocked;
            s.screen = Screen::Cover;
            s.strikes = 0;
            return s;
        case Event::ToSoftLock:
            return ToMode(s, Mode::SoftLock);
        case Event::ToSafeLock:
            return ToMode(s, Mode::SafeLock);
        case Event::ToHardLock:
            return ToMode(s, Mode::HardLock);
        case Event::KeeperGone:
            s.mode = Mode::None;
            s.locksOut = 0;
            return Locked(s);
        case Event::ArmKeys:
            if (s.screen == Screen::Cover && s.shown && s.mode != Mode::None && s.locksOut == 0) {
                s.screen = Screen::Armed;
            }
            return s;
        case Event::ArmTimeout:
            if (s.screen == Screen::Armed) {
                s.screen = Screen::Cover;
            }
            return s;
        case Event::SubmitPin:
            if (s.screen == Screen::Armed) {
                s.screen = Screen::Cover;
                if (s.pinChecks < kMaxPinChecks) {
                    ++s.pinChecks;
                }
            }
            return s;
        case Event::PinMatch:
            if (s.pinChecks == 0) {
                return s;
            }
            --s.pinChecks;
            if (s.screen != Screen::Cover && s.screen != Screen::Armed) {
                return s;
            }
            if (s.mode == Mode::Unlocked) {
                s.screen = Screen::Messenger;
            } else if (AsksPassphrase(s.mode)) {
                s.screen = Screen::PassphraseWindow;
            }
            return s;
        case Event::PinMiss:
            if (s.pinChecks > 0) {
                --s.pinChecks;
            }
            return s;
        case Event::SubmitPassphrase:
            if (s.screen == Screen::PassphraseWindow) {
                s.screen = Screen::Unlocking;
            }
            return s;
        case Event::WrongPassphrase:
            if (s.screen != Screen::Unlocking) {
                return s;
            }
            if (s.strikes + 1 >= kMaxStrikes) {
                s.screen = Screen::Cover;
                s.strikes = 0;
                return s;
            }
            s.screen = Screen::PassphraseWindow;
            ++s.strikes;
            return s;
        case Event::UnlockRefused:
            if (s.screen == Screen::Unlocking) {
                s.screen = Screen::PassphraseWindow;
            }
            return s;
        case Event::PassphraseTimeout:
        case Event::ClosePassphrase:
            if (s.screen == Screen::PassphraseWindow) {
                s.screen = Screen::Cover;
                s.strikes = 0;
            }
            return s;
        case Event::CloseWindow:
            s.shown = false;
            return Locked(s);
        case Event::SecondLaunch:
            s.shown = !s.quitting;
            return Locked(s);
        case Event::FileQuit:
            s.shown = false;
            s.quitting = true;
            return Locked(s);
        case Event::Idle:
        case Event::TripleEscape:
            return Locked(s);
        case Event::LockSent:
            ++s.locksOut;
            return Locked(s);
        case Event::LockAnswered:
            if (s.locksOut > 0) {
                --s.locksOut;
            }
            return s;
    }
    return s;
}

}  
