
#include "src/core/ring.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QLatin1StringView>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "src/core/calls.h"
#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/core/store.h"

namespace haoma::desktop::ring {

namespace {

bool VaultBool(const Store& store, const char* key) {
    return store.settings.vaultFields.value(QLatin1StringView(key)).toBool();
}

}  

Decision Decide(const Store& store) {
    const CallEntry* call = calls::RingingIn(store.calls);
    if (call == nullptr) {
        return {};
    }
    Decision out{.callId = call->callId, .plan = std::nullopt, .skip = nullptr};
    const bool softLocked = store.lock.mode == QLatin1StringView(keeper::kModeSoftLock);
    const auto chat = std::ranges::find(store.chats.rows, call->chatId, &ChatEntry::chatId);
    if (!store.settings.vaultFieldsRead) {
        out.skip = "no-settings";
    } else if (!VaultBool(store, "notify_shell_enabled")) {
        out.skip = "notifications-off";
    } else if (softLocked && !VaultBool(store, "notifications_on_lock")) {
        out.skip = "soft-locked+notifications_on_lock=false";
    } else if (chat != store.chats.rows.cend() && chat->notificationsMuted) {
        out.skip = "chat-muted";
    } else if (VaultBool(store, "notify_disguise_enabled")) {
        out.skip = "disguised";
    }
    if (out.skip != nullptr) {
        return out;
    }
    const bool busy = calls::AnyAccepted(store);
    Plan plan{.callId = call->callId,
              .video = call->modalities.contains(QLatin1StringView(calls::kModalityVideo)),
              .label = {},
              .buttons = !softLocked,
              .declineOnly = busy,
              .loop = !busy && VaultBool(store, "notify_noisy")};
    if (VaultBool(store, "notify_show_sender")) {
        const auto peer = std::ranges::find(store.contacts.rows, call->peerId, &PeerEntry::id);
        plan.label = peer == store.contacts.rows.cend() ? contacts::ShortId(call->peerId) : contacts::Label(*peer);
    }
    out.plan = plan;
    return out;
}

std::vector<std::int16_t> Tone(int rate) {
    constexpr double kNoteSeconds = 0.4;
    constexpr double kFadeSeconds = 0.01;
    constexpr double kQuietSeconds = 1.2;
    constexpr double kLevel = 0.25 * 32767.0;
    const auto note = static_cast<std::size_t>(kNoteSeconds * rate);
    const auto fade = static_cast<std::size_t>(kFadeSeconds * rate);
    std::vector<std::int16_t> out(2 * note + static_cast<std::size_t>(kQuietSeconds * rate), 0);
    for (const auto& [first, hz] : {std::pair<std::size_t, double>{0, 880.0}, {note, 659.0}}) {
        for (std::size_t i = 0; i < note; ++i) {
            const std::size_t toEnd = std::min(i, note - 1 - i);
            const double gain = toEnd < fade ? static_cast<double>(toEnd) / static_cast<double>(fade) : 1.0;
            const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate;
            out[first + i] = static_cast<std::int16_t>(std::lround(kLevel * gain * std::sin(phase)));
        }
    }
    return out;
}

}  
