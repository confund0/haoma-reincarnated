
#pragma once

#include <QString>

#include "src/core/store.h"

namespace haoma::desktop::panic_consent {

inline constexpr const char* kTitle = "Panic will erase this device";
inline constexpr const char* kSign = "☠";  
inline constexpr const char* kGoes =
    "With self-destruct, three quick Escapes or Ctrl+Shift+P ERASE EVERYTHING in the messenger "
    "on this device: identity, contacts, chats, attachments, passphrase and PIN.";
inline constexpr const char* kNoQuestion =
    "No question is asked first. It cannot be undone. There is no backup. "
    "One Escape too many is enough.";
inline constexpr const char* kStays = "Your notes stay. Your other devices stay intact.";
inline constexpr const char* kFieldUnlock = "Unlock PIN";
inline constexpr const char* kHintUnlock = "The PIN you type on the cover. Without it nothing changes.";
inline constexpr const char* kAction = "Turn on self-destruct";
inline constexpr const char* kWrongPin = "Not turned on. Wrong PIN.";
inline constexpr const char* kNoUnlockCheck = "Not turned on. This device cannot check the PIN just now.";
inline constexpr const char* kDraftBusy = "Not turned on. Settings are busy just now. Try again.";

bool Open(Store& store);
bool Cancel(Store& store);
bool Press(Store& store);
bool PinSent(Store& store, const QString& requestId);
bool PinChecked(Store& store, const QString& requestId, bool match);
bool PinRefused(Store& store, const QString& requestId);
bool End(Store& store);

}  
