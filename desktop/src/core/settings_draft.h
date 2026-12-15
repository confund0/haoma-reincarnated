
#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "src/core/store.h"

namespace haoma::desktop::settings_draft {

enum class Section : std::uint8_t {
    Profile,
    ChatDefaults,
    Notifications,
    Security,
    Appearance,
    Files,     
    Tor,       
    LinkedDevices,
    Advanced,  
};
inline constexpr std::array kSections{Section::Profile,    Section::ChatDefaults,  Section::Notifications,
                                      Section::Security,   Section::Appearance,    Section::Files,
                                      Section::Tor,        Section::LinkedDevices, Section::Advanced};

enum class Where : std::uint8_t {
    Preset,        
    Vault,         
    Nick,          
    ChatDefaults,  
};
inline constexpr std::array kParts{Where::Preset, Where::Vault, Where::Nick, Where::ChatDefaults};
static_assert(kParts.size() == std::tuple_size_v<decltype(SettingsDraft::parts)>);

enum class Control : std::uint8_t {
    Switch,     
    Text,       
    Retention,  
    Choice,     
    Seconds,    
    Folder,     
};

struct Field {
    std::string_view key;
    Section section;
    Where where;
    Control control;
    const char* label;
    const char* hint;
    const char* group;
};

inline constexpr std::string_view kNickKey = "self_nick";
inline constexpr std::string_view kRetentionKey = "default_retention_sec";
inline constexpr std::string_view kReceiptsKey = "default_send_receipts";

inline constexpr std::string_view kIdleActionKey = "idle_action";
inline constexpr std::string_view kIdleTimeoutKey = "idle_timeout_seconds";
inline constexpr std::string_view kPinValidityKey = "pin_validity_sec";
inline constexpr std::string_view kPanicActionKey = "panic_action";
inline constexpr std::string_view kThreatProfileKey = "threat_profile";

inline constexpr int kDefaultIdleSeconds = 1800;

struct Choice {
    std::string_view value;
    const char* label;
    const char* hint = nullptr;
};

inline constexpr std::array kPresets{
    Choice{"", "(not picked yet)"},
    Choice{"nobody", "No one", "nobody else uses this device"},
    Choice{"domestic", "People at home", "somebody here picks it up and looks"},
    Choice{"power", "People with power", "they can dig, but cannot make you open it"},
    Choice{"force", "People with force", "they can make you unlock it"},
};

inline constexpr std::array kIdleActions{Choice{"safe-lock", "safe-lock"}, Choice{"soft-lock", "soft-lock"},
                                         Choice{"hard-lock", "hard-lock"}};
inline constexpr std::array kPanicActions{Choice{"", "soft-lock"}, Choice{"safe-lock", "safe-lock"},
                                          Choice{"hard-lock", "hard-lock"}, Choice{"self-destruct", "self-destruct"}};

inline constexpr std::array kFields{
    Field{kNickKey, Section::Profile, Where::Nick, Control::Text, "Self nick", "The name paired peers see for you.",
          nullptr},
    Field{kRetentionKey, Section::ChatDefaults, Where::ChatDefaults, Control::Retention, "Disappearing messages",
          "Applies to chats created after saving. Existing chats keep their per-chat retention + receipts "
          "settings.",
          nullptr},
    Field{kReceiptsKey, Section::ChatDefaults, Where::ChatDefaults, Control::Switch,
          "Send read receipts by default", "Tells the other side when you read their messages.", "Read receipts"},
    Field{"notify_shell_enabled", Section::Notifications, Where::Vault, Control::Switch,
          "Enable per-OS notifications", "Master switch. Off = no system tray banners at all.", "General"},
    Field{"notifications_on_lock", Section::Notifications, Where::Vault, Control::Switch,
          "Allow notifications while UI is locked", "Off = soft-locked sessions stay silent.", "Banner posture"},
    Field{"notify_noisy", Section::Notifications, Where::Vault, Control::Switch, "Noisy notifications",
          "Incoming calls ring until answered. Off = calls sound once. No ring and no banner while the "
          "tier disguises notifications.",
          nullptr},
    Field{"notify_show_sender", Section::Notifications, Where::Vault, Control::Switch,
          "Show sender name in notifications", "Off = banners hide who sent the message.", "Unrestricted"},
    Field{"notify_show_body", Section::Notifications, Where::Vault, Control::Switch,
          "Show message body in notifications", "Off = banners hide the message text.", nullptr},
    Field{"notify_persist_until_open", Section::Notifications, Where::Vault, Control::Switch,
          "Keep notification until I open that chat",
          "Banner stays in the tray until you actually enter the chat.", nullptr},
    Field{"notify_deep_link", Section::Notifications, Where::Vault, Control::Switch,
          "Tap notification → open that chat",
          "Navigates directly to the chat the message came from (after unlock if needed).", nullptr},
    Field{"show_failed_destroy_attempts", Section::Notifications, Where::Vault, Control::Switch,
          "Show failed destroy attempts",
          "Says when a wrong destroy PIN reached this device. Off by default: if somebody else is "
          "holding the device, the notice tells them you are trying to destroy it.",
          "Destroy"},
    Field{kThreatProfileKey, Section::Security, Where::Preset, Control::Choice, "Who is after you?", nullptr,
          "Threat model"},
    Field{kIdleActionKey, Section::Security, Where::Vault, Control::Choice, "Idle action", nullptr, "Idle"},
    Field{kIdleTimeoutKey, Section::Security, Where::Vault, Control::Seconds, "Idle timeout (seconds)", nullptr,
          nullptr},
    Field{kPinValidityKey, Section::Security, Where::Vault, Control::Seconds,
          "PIN validity (seconds, 0 = no escalation)", nullptr, "PIN"},
    Field{kPanicActionKey, Section::Security, Where::Vault, Control::Choice, "Panic action", nullptr, "Panic"},
    Field{"default_save_dir", Section::Files, Where::Vault, Control::Folder, "Default save folder",
          "Empty: your home folder (Desktop on Windows).", "Folders"},
    Field{"default_attach_start_dir", Section::Files, Where::Vault, Control::Folder, "Default attach folder",
          "Empty: your home folder (Desktop on Windows).", nullptr},
    Field{"url_force_chooser", Section::Advanced, Where::Vault, Control::Switch, "Always choose how to open links",
          "Show the full address and choose the browser, instead of opening the link at once.", "Links"},
};

struct Info {
    Section section;
    const char* title;
    const char* text;
    bool afterActions = false;
};

inline constexpr std::array kInfos{
    Info{Section::Appearance, "Text size",
         "View → Zoom in: Ctrl++\nView → Zoom out: Ctrl+-\nView → Reset zoom: Ctrl+0"},
    Info{Section::Appearance, "Colours", "View → Theme"},
    Info{Section::Advanced, "Calls",
         "Pick the microphone, the speaker and the camera with the Devices button during a call. The system "
         "keeps the pick for the next call."},
    Info{Section::Tor, "Privacy posture",
         "haomad starts its own tor, which uses cookie authentication. The password override is used only "
         "when haoma-notes runs with --system-tor. It is stored in the vault; with a system tor, the running "
         "haomad takes a change at once.",
         true},
};

enum class ActionKind : std::uint8_t {
    UnlockKeys,
    ChangePin,
    ChangePassphrase,
    TorPassword,  
};

struct Action {
    Section section;
    ActionKind kind;
    const char* group;
    const char* label;
    const char* hint;
};

inline constexpr std::array kActions{
    Action{Section::Security, ActionKind::UnlockKeys, "Credentials", "Unlock keys…",
           "Pick the keys that start entering the unlock PIN in the cover's search field."},
    Action{Section::Security, ActionKind::ChangePin, nullptr, "Change PIN…",
           "The digit secret that reveals the messenger from the cover."},
    Action{Section::Security, ActionKind::ChangePassphrase, nullptr, "Change passphrase…",
           "The master key your vault is encrypted with. Required at every cold-boot unseal. No recovery if "
           "forgotten — vault contents are permanently lost."},
    Action{Section::Tor, ActionKind::TorPassword, "Tor authentication", "Change password override…", nullptr},
};

struct TorStatus {
    const char* head;
    const char* line;
    bool warn = false;
};
[[nodiscard]] TorStatus TorStatusOf(const Store& store);

inline constexpr auto kSyncKeys = std::to_array<std::string_view>({
    "idle_action",
    "idle_timeout_seconds",
    "pin_validity_sec",
    "notify_shell_enabled",
    "notify_show_sender",
    "notify_show_body",
    "notifications_on_lock",
    "notify_persist_until_open",
    "notify_deep_link",
    "show_failed_destroy_attempts",
    "threat_profile",
    "panic_action",
    "default_save_dir",
    "default_attach_start_dir",
});

inline constexpr std::string_view kWithRefused = "with_refused";
inline constexpr std::string_view kNotSent = "not_sent";

[[nodiscard]] const Field* FindField(const QString& key);
[[nodiscard]] QString SectionWord(Section section);
[[nodiscard]] std::span<const Choice> Choices(const Field& field);
[[nodiscard]] int Least(const Field& field);

[[nodiscard]] bool Known(const Store& store, const Field& field);
[[nodiscard]] QString PresetStatus(const Store& store);
[[nodiscard]] QJsonValue Saved(const Store& store, const Field& field);
[[nodiscard]] QJsonValue Value(const Store& store, const Field& field);
[[nodiscard]] bool Changed(const Store& store, const Field& field);
[[nodiscard]] int ChangedCount(const Store& store);
[[nodiscard]] bool Saveable(const Store& store);
[[nodiscard]] bool SectionChanged(const Store& store, Section section);
[[nodiscard]] QStringList ChangedFields(const Store& store);
[[nodiscard]] bool Waiting(const SettingsDraft& draft);
[[nodiscard]] QString Refused(const Store& store, const Field& field);
[[nodiscard]] QStringList BarReasons(const Store& store);
[[nodiscard]] QString Reason(const QString& code);

bool Edit(Store& store, const QJsonObject& args);
bool Reset(Store& store, const QJsonObject& args);
bool Revert(Store& store);
bool StartSave(Store& store);
bool Follow(Store& store);
bool HoldSelfDestruct(Store& store);
bool KeeperSaved(Store& store, const QString& id);
struct KeeperRefusal {
    QString id;
    QString code;
    QJsonObject badFields;
};
bool KeeperRefused(Store& store, const KeeperRefusal& refusal);
bool HaomaSaved(Store& store, Where part, const QString& id);
struct HaomaRefusal {
    QString request;
    QString id;
    QString code;
};
bool HaomaRefused(Store& store, const HaomaRefusal& refusal);
bool HaomaConnection(Store& store);
bool KeeperGone(Store& store);
bool TakeLock(Store& store, bool haomaStops);

[[nodiscard]] std::optional<QJsonObject> PresetArgs(const Store& store);
[[nodiscard]] std::optional<QJsonObject> WriteArgs(const Store& store);
[[nodiscard]] std::optional<QJsonObject> NickArgs(const Store& store);
[[nodiscard]] std::optional<QJsonObject> ChatDefaultsArgs(const Store& store);
[[nodiscard]] std::optional<QJsonObject> SyncArgs(const Store& store);
bool Sent(Store& store, std::string_view request, const QString& id);

}  
