
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string_view>

#include "build/generated/haoma_wire_frames.h"

namespace haoma::desktop {

inline constexpr int kReadAgainstProtocolVersion = 54;

enum class Source : std::uint8_t {
    Haoma,   
    Keeper,  
    System,  
    Person,  
    Disk,    
};

enum class Kind : std::uint8_t {
    Push,     
    Reply,    
    Request,  
    Action,   
    Unused,   
};

enum class Part : std::uint8_t {
    Session,        
    Lock,           
    Chats,          
    Timeline,       
    Contacts,       
    LinkedDevices,  
    Invites,        
    Settings,       
    Status,         
    Files,          
    Calls,          
    CoverNotes,     
    Drafts,         
    Links,          
    Clipboard,      
    Erase,          
};

enum class View : std::uint8_t {
    Cover,
    PassphraseWindow,
    LandingPage,
    ChatList,
    Timeline,
    ContactsTab,
    ContactPage,
    AddContact,
    Settings,
    Details,
    StatusLight,
    StatusTab,
    Notifications,
};

template <typename E>
class FlagSet {
   public:
    constexpr FlagSet() = default;
    constexpr FlagSet(E value) : bits_(Bit(value)) {}

    constexpr FlagSet operator|(E value) const {
        FlagSet out = *this;
        out.bits_ |= Bit(value);
        return out;
    }
    [[nodiscard]] constexpr bool Has(E value) const { return (bits_ & Bit(value)) != 0U; }
    [[nodiscard]] constexpr bool Empty() const { return bits_ == 0U; }

   private:
    static constexpr std::uint32_t Bit(E value) {
        return std::uint32_t{1} << static_cast<std::uint32_t>(value);
    }

    std::uint32_t bits_ = 0;
};

using PartSet = FlagSet<Part>;
using ViewSet = FlagSet<View>;

constexpr PartSet operator|(Part a, Part b) { return PartSet(a) | b; }
constexpr ViewSet operator|(View a, View b) { return ViewSet(a) | b; }

inline constexpr ViewSet kAllViews = View::Cover | View::PassphraseWindow | View::LandingPage |
                                     View::ChatList | View::Timeline | View::ContactsTab |
                                     View::ContactPage | View::AddContact | View::Settings | View::Details |
                                     View::StatusLight | View::StatusTab | View::Notifications;

struct Link {
    Source source;
    std::string_view name;
};

template <std::size_t Cap>
class LinkSet {
   public:
    constexpr LinkSet() = default;
    constexpr LinkSet(std::initializer_list<Link> links) {
        for (const Link& link : links) {
            if (size_ == Cap) {
                overflow_ = true;
                break;
            }
            links_.at(size_) = link;
            ++size_;
        }
    }
    [[nodiscard]] constexpr std::span<const Link> Items() const {
        return std::span<const Link>(links_).first(size_);
    }
    [[nodiscard]] constexpr bool Empty() const { return size_ == 0; }
    [[nodiscard]] constexpr bool Overflow() const { return overflow_; }

   private:
    std::array<Link, Cap> links_{};
    std::size_t size_ = 0;
    bool overflow_ = false;
};

inline constexpr std::size_t kMaxLinks = 4;
inline constexpr std::size_t kMaxThen = 16;

struct Row {
    Source source;
    Kind kind;
    std::string_view name;  
    PartSet state;          
    ViewSet views;          
    LinkSet<kMaxLinks> links;
    LinkSet<kMaxThen> then;
};

namespace keeper {

inline constexpr std::string_view kCheckPin = "check_pin";
inline constexpr std::string_view kUnlock = "unlock";
inline constexpr std::string_view kIdle = "idle";
inline constexpr std::string_view kLock = "lock";
inline constexpr std::string_view kPanic = "panic";
inline constexpr std::string_view kResetTor = "reset_tor";
inline constexpr std::string_view kReadSettings = "read_settings";
inline constexpr std::string_view kWriteSettings = "write_settings";
inline constexpr std::string_view kChangePin = "change_pin";
inline constexpr std::string_view kChangePassphrase = "change_passphrase";
inline constexpr std::string_view kWriteUnlockKeys = "write_unlock_keys";
inline constexpr std::string_view kWriteTorPassword = "write_tor_password";
inline constexpr std::string_view kApplyPreset = "apply_preset";
inline constexpr std::string_view kErase = "erase";
inline constexpr std::string_view kExportLogs = "export_logs";
inline constexpr std::string_view kWriteNoticeSnooze = "write_notice_snooze";
inline constexpr auto kVerbs = std::to_array<std::string_view>({
    kCheckPin, kUnlock, kIdle, kLock, kPanic, kResetTor, kReadSettings, kWriteSettings, kChangePin,
    kChangePassphrase, kWriteUnlockKeys, kWriteTorPassword, kApplyPreset, kErase, kExportLogs,
    kWriteNoticeSnooze,
});

inline constexpr std::string_view kStarted = "started";
inline constexpr std::string_view kModeChanged = "mode_changed";
inline constexpr std::string_view kDaemonDied = "daemon_died";
inline constexpr std::string_view kErased = "erased";
inline constexpr auto kEvents = std::to_array<std::string_view>({
    kStarted, kModeChanged, kDaemonDied, kErased,
});

inline constexpr std::string_view kErrorReply = "error";

inline constexpr std::string_view kCodeBadRequest = "bad_request";
inline constexpr std::string_view kCodeUnknownVerb = "unknown_verb";
inline constexpr std::string_view kCodeWrongPassphrase = "wrong_passphrase";
inline constexpr std::string_view kCodeVaultLocked = "vault_locked";
inline constexpr std::string_view kCodeDaemonFailed = "daemon_failed";
inline constexpr std::string_view kCodeLocked = "locked";
inline constexpr std::string_view kCodeDeadlinePassed = "deadline_passed";
inline constexpr std::string_view kCodeAlreadyUnlocked = "already_unlocked";
inline constexpr std::string_view kCodeVaultFailed = "vault_failed";
inline constexpr std::string_view kCodeRestorePending = "restore_pending";
inline constexpr std::string_view kCodeInvalidValue = "invalid_value";
inline constexpr std::string_view kCodeResealFailed = "reseal_failed";
inline constexpr std::string_view kCodeWrongPin = "wrong_pin";
inline constexpr std::string_view kCodeErasing = "erasing";
inline constexpr std::string_view kCodeNotErasing = "not_erasing";
inline constexpr std::string_view kCodeNoLogs = "no_logs";
inline constexpr std::string_view kCodeRedactFailed = "redact_failed";
inline constexpr std::string_view kCodeWriteFailed = "write_failed";
inline constexpr std::string_view kCodeBusy = "busy";
inline constexpr auto kCodes = std::to_array<std::string_view>({
    kCodeBadRequest, kCodeUnknownVerb, kCodeWrongPassphrase, kCodeVaultLocked,
    kCodeDaemonFailed, kCodeLocked, kCodeDeadlinePassed, kCodeAlreadyUnlocked,
    kCodeVaultFailed, kCodeRestorePending, kCodeInvalidValue, kCodeResealFailed, kCodeWrongPin,
    kCodeErasing, kCodeNotErasing, kCodeNoLogs, kCodeRedactFailed, kCodeWriteFailed, kCodeBusy,
});

inline constexpr std::string_view kBadFieldInvalidValue = "invalid_value";
inline constexpr std::string_view kBadFieldUnknownField = "unknown_field";

inline constexpr std::string_view kModeUnlocked = "unlocked";
inline constexpr std::string_view kModeSoftLock = "soft-lock";
inline constexpr std::string_view kModeSafeLock = "safe-lock";
inline constexpr std::string_view kModeHardLock = "hard-lock";
inline constexpr auto kModes = std::to_array<std::string_view>({
    kModeUnlocked, kModeSoftLock, kModeSafeLock, kModeHardLock,
});

inline constexpr std::string_view kPanicActionSelfDestruct = "self-destruct";

inline constexpr std::string_view kReasonIdle = "idle";
inline constexpr std::string_view kReasonPinValidity = "pin_validity";
inline constexpr std::string_view kReasonPinAttempts = "pin_attempts";
inline constexpr std::string_view kReasonPanic = "panic";
inline constexpr std::string_view kReasonDaemonDied = "daemon_died";
inline constexpr std::string_view kReasonDaemonFailed = "daemon_failed";
inline constexpr std::string_view kReasonPerson = "person";
inline constexpr auto kReasons = std::to_array<std::string_view>({
    kReasonIdle, kReasonPinValidity, kReasonPinAttempts, kReasonPanic,
    kReasonDaemonDied, kReasonDaemonFailed, kReasonPerson,
});

}  

namespace system_events {

inline constexpr std::string_view kIdleTimer = "idle_timer";
inline constexpr std::string_view kScreensaver = "screensaver";
inline constexpr std::string_view kScreenLock = "screen_lock";
inline constexpr std::string_view kLidClosed = "lid_closed";
inline constexpr std::string_view kSessionEnding = "session_ending";
inline constexpr std::string_view kSuspend = "suspend";
inline constexpr std::string_view kResume = "resume";
inline constexpr std::string_view kArmKeys = "arm_keys";
inline constexpr std::string_view kArmTimeout = "arm_timeout";
inline constexpr std::string_view kPassphraseTimeout = "passphrase_timeout";
inline constexpr std::string_view kTripleEscape = "triple_escape";
inline constexpr std::string_view kCloseWindow = "close_window";
inline constexpr std::string_view kSecondLaunch = "second_launch";
inline constexpr std::string_view kWindowShown = "window_shown";
inline constexpr std::string_view kWindowHidden = "window_hidden";
inline constexpr std::string_view kWindowActive = "window_active";
inline constexpr std::string_view kWindowInactive = "window_inactive";
inline constexpr std::string_view kClipboardTimer = "clipboard_timer";
inline constexpr std::string_view kNetworkChange = "network_change";
inline constexpr std::string_view kHaomaConnectionLost = "haoma_connection_lost";
inline constexpr std::string_view kHaomaConnectionMade = "haoma_connection_made";
inline constexpr std::string_view kKeeperGone = "keeper_gone";
inline constexpr std::string_view kLocalSettingsRead = "local_settings_read";
inline constexpr std::string_view kNotesStart = "notes_start";
inline constexpr std::string_view kNotesScanTimer = "notes_scan_timer";
inline constexpr std::string_view kNotesTrashAge = "notes_trash_age";
inline constexpr std::string_view kPairingTimer = "pairing_timer";
inline constexpr std::string_view kLinkTimer = "link_timer";
inline constexpr std::string_view kBinariesHashed = "binaries_hashed";
inline constexpr std::string_view kCallHoldTimeout = "call_hold_timeout";
inline constexpr std::string_view kCallWatchTick = "call_watch_tick";
inline constexpr std::string_view kAudioDevices = "audio_devices";
inline constexpr std::string_view kMissingParts = "missing_parts";
inline constexpr auto kAll = std::to_array<std::string_view>({
    kIdleTimer, kScreensaver, kScreenLock, kLidClosed, kSessionEnding, kSuspend, kResume, kArmKeys, kArmTimeout,
    kPassphraseTimeout, kTripleEscape, kCloseWindow, kSecondLaunch, kWindowShown, kWindowHidden,
    kWindowActive, kWindowInactive, kClipboardTimer, kNetworkChange, kHaomaConnectionLost, kHaomaConnectionMade, kKeeperGone,
    kLocalSettingsRead, kNotesStart, kNotesScanTimer, kNotesTrashAge, kPairingTimer, kLinkTimer,
    kBinariesHashed, kCallHoldTimeout, kCallWatchTick, kAudioDevices, kMissingParts,
});

}  

namespace person_actions {

inline constexpr std::string_view kChooseTheme = "choose_theme";
inline constexpr std::string_view kChangeZoom = "change_zoom";
inline constexpr std::string_view kChangeNoteWidth = "change_note_width";
inline constexpr std::string_view kChangeNoteFont = "change_note_font";
inline constexpr std::string_view kSetRevealOpenNote = "set_reveal_open_note";
inline constexpr std::string_view kSetRestoreTabs = "set_restore_tabs";
inline constexpr std::string_view kNewNote = "new_note";
inline constexpr std::string_view kEditNote = "edit_note";
inline constexpr std::string_view kSearchNotes = "search_notes";
inline constexpr std::string_view kNewFolder = "new_folder";
inline constexpr std::string_view kSaveNote = "save_note";
inline constexpr std::string_view kDiscardEdits = "discard_edits";
inline constexpr std::string_view kRenameFolder = "rename_folder";
inline constexpr std::string_view kSortFolder = "sort_folder";
inline constexpr std::string_view kMove = "move";
inline constexpr std::string_view kTrash = "trash";
inline constexpr std::string_view kRestore = "restore";
inline constexpr std::string_view kDeleteForever = "delete_forever";
inline constexpr std::string_view kEmptyTrash = "empty_trash";
inline constexpr std::string_view kDuplicate = "duplicate";
inline constexpr std::string_view kRemoveGone = "remove_gone";
inline constexpr std::string_view kWriteBack = "write_back";
inline constexpr std::string_view kCloseNote = "close_note";
inline constexpr std::string_view kReloadNote = "reload_note";
inline constexpr std::string_view kSubmitUnlockPin = "submit_unlock_pin";
inline constexpr std::string_view kSubmitPassphrase = "submit_passphrase";
inline constexpr std::string_view kClosePassphrase = "close_passphrase";
inline constexpr std::string_view kFileQuit = "file_quit";
inline constexpr std::string_view kSelectChat = "select_chat";
inline constexpr std::string_view kLoadOlder = "load_older";
inline constexpr std::string_view kScrollToBottom = "scroll_to_bottom";
inline constexpr std::string_view kScrollUp = "scroll_up";
inline constexpr std::string_view kTypeMessage = "type_message";
inline constexpr std::string_view kSend = "send";
inline constexpr std::string_view kEditMessage = "edit_message";
inline constexpr std::string_view kDeleteMessage = "delete_message";
inline constexpr std::string_view kReact = "react";
inline constexpr std::string_view kStartReply = "start_reply";
inline constexpr std::string_view kCancelReply = "cancel_reply";
inline constexpr std::string_view kOpenReply = "open_reply";
inline constexpr std::string_view kStartEdit = "start_edit";
inline constexpr std::string_view kCancelEdit = "cancel_edit";
inline constexpr std::string_view kOpenChatSearch = "open_chat_search";
inline constexpr std::string_view kSearchChat = "search_chat";
inline constexpr std::string_view kCloseChatSearch = "close_chat_search";
inline constexpr std::string_view kMuteChat = "mute_chat";
inline constexpr std::string_view kSaveChatSettings = "save_chat_settings";
inline constexpr std::string_view kClearChat = "clear_chat";
inline constexpr std::string_view kDeleteChat = "delete_chat";
inline constexpr std::string_view kOpenDetails = "open_details";
inline constexpr std::string_view kClickLink = "click_link";
inline constexpr std::string_view kOpenLink = "open_link";
inline constexpr std::string_view kCloseLinkDialog = "close_link_dialog";
inline constexpr std::string_view kBrowserTor = "tor";
inline constexpr std::string_view kBrowserDefault = "default";
inline constexpr std::string_view kCopy = "copy";
inline constexpr std::string_view kNewTorCircuit = "new_tor_circuit";
inline constexpr std::string_view kRotate = "rotate";
inline constexpr std::string_view kInspectMessage = "inspect_message";
inline constexpr std::string_view kOpenContacts = "open_contacts";
inline constexpr std::string_view kOpenAddContact = "open_add_contact";
inline constexpr std::string_view kSwitchTab = "switch_tab";
inline constexpr std::string_view kChatSection = "chat";
inline constexpr std::string_view kCloseTab = "close_tab";
inline constexpr std::string_view kOpenSettings = "open_settings";
inline constexpr std::string_view kEditSetting = "edit_setting";
inline constexpr std::string_view kResetSetting = "reset_setting";
inline constexpr std::string_view kRevertSettings = "revert_settings";
inline constexpr std::string_view kSaveSettings = "save_settings";
inline constexpr std::string_view kCloseSettingsTab = "close_settings_tab";
inline constexpr std::string_view kChangePassphrase = "change_passphrase";
inline constexpr std::string_view kChangeUnlockPin = "change_unlock_pin";
inline constexpr std::string_view kChangeUnlockKeys = "change_unlock_keys";
inline constexpr std::string_view kChangeTorPassword = "change_tor_password";
inline constexpr std::string_view kOpenContactChat = "open_contact_chat";
inline constexpr std::string_view kOpenContactPage = "open_contact_page";
inline constexpr std::string_view kSaveAlias = "save_alias";
inline constexpr std::string_view kVerifyContact = "verify_contact";
inline constexpr std::string_view kUnpair = "unpair";
inline constexpr std::string_view kDeletePeer = "delete_peer";
inline constexpr std::string_view kSetPresence = "set_presence";
inline constexpr std::string_view kSync = "sync";
inline constexpr std::string_view kShownPeer = "shown_peer";
inline constexpr std::string_view kPair = "pair";
inline constexpr std::string_view kPairAnyway = "pair_anyway";
inline constexpr std::string_view kPairAll = "pair_all";
inline constexpr std::string_view kStop = "stop";
inline constexpr std::string_view kReadAgain = "read_again";
inline constexpr std::string_view kInvite = "invite";
inline constexpr std::string_view kRemoveInvite = "remove_invite";
inline constexpr std::string_view kAccept = "accept";
inline constexpr std::string_view kRenameInvite = "rename_invite";
inline constexpr std::string_view kDismissInvite = "dismiss_invite";
inline constexpr std::string_view kEditJoinWords = "edit_join_words";
inline constexpr std::string_view kAcceptInvitation = "accept_invitation";
inline constexpr std::string_view kReadInvitationsAgain = "read_invitations_again";
inline constexpr std::string_view kDismissAcceptOutcome = "dismiss_accept_outcome";
inline constexpr std::string_view kOpenLinkedDevices = "open_linked_devices";
inline constexpr std::string_view kLinkInvite = "link_invite";
inline constexpr std::string_view kLinkJoin = "link_join";
inline constexpr std::string_view kLinkCancel = "link_cancel";
inline constexpr std::string_view kLinkTab = "link_tab";
inline constexpr std::string_view kLinkPins = "link_pins";
inline constexpr std::string_view kLinkWords = "link_words";
inline constexpr std::string_view kLinkProceed = "link_proceed";
inline constexpr std::string_view kLinkClose = "link_close";
inline constexpr std::string_view kLinkRetryPin = "link_retry_pin";
inline constexpr std::string_view kSetDestroyPin = "set_destroy_pin";
inline constexpr std::string_view kVerifyDestroyPin = "verify_destroy_pin";
inline constexpr std::string_view kUnlink = "unlink";
inline constexpr std::string_view kDestroy = "destroy";
inline constexpr std::string_view kStopWaiting = "stop_waiting";
inline constexpr std::string_view kWipe = "wipe";
inline constexpr std::string_view kOpenPanicConsent = "open_panic_consent";
inline constexpr std::string_view kTurnOnSelfDestruct = "turn_on_self_destruct";
inline constexpr std::string_view kCancelPanicConsent = "cancel_panic_consent";
inline constexpr std::string_view kOpenStatus = "open_status";
inline constexpr std::string_view kResetTor = "reset_tor";
inline constexpr std::string_view kExportLogs = "export_logs";
inline constexpr std::string_view kSnoozeNotices = "snooze_notices";
inline constexpr std::string_view kSendFile = "send_file";
inline constexpr std::string_view kViewFiles = "view_files";
inline constexpr std::string_view kSaveFile = "save_file";
inline constexpr std::string_view kOpenFile = "open_file";
inline constexpr std::string_view kRetryDownload = "retry_download";
inline constexpr std::string_view kCancelOpen = "cancel_open";
inline constexpr std::string_view kTimelineInView = "timeline_in_view";
inline constexpr std::string_view kViewImage = "view_image";
inline constexpr std::string_view kCloseImage = "close_image";
inline constexpr std::string_view kCopyImage = "copy_image";
inline constexpr std::string_view kBackup = "backup";
inline constexpr std::string_view kRestoreBackup = "restore_backup";
inline constexpr std::string_view kCall = "call";
inline constexpr std::string_view kAnswer = "answer";
inline constexpr std::string_view kDecline = "decline";
inline constexpr std::string_view kHangUp = "hang_up";
inline constexpr std::string_view kMute = "mute";
inline constexpr std::string_view kCamera = "camera";
inline constexpr std::string_view kRoute = "route";
inline constexpr std::string_view kAudioVolume = "audio_volume";
inline constexpr std::string_view kSoundLevels = "sound_levels";
inline constexpr std::string_view kSilence = "silence";

inline constexpr auto kAll = std::to_array<std::string_view>({
    kChooseTheme, kChangeZoom, kChangeNoteWidth, kChangeNoteFont, kSetRevealOpenNote, kSetRestoreTabs, kNewNote, kEditNote, kSearchNotes, kSubmitUnlockPin,
    kSubmitPassphrase, kClosePassphrase, kFileQuit,
    kNewFolder, kSaveNote, kDiscardEdits, kRenameFolder, kSortFolder, kMove, kTrash, kRestore,
    kDeleteForever, kEmptyTrash, kDuplicate, kRemoveGone, kWriteBack, kCloseNote, kReloadNote,
    kSelectChat, kLoadOlder, kScrollToBottom, kScrollUp, kTypeMessage, kSend, kEditMessage,
    kDeleteMessage, kReact, kStartReply, kCancelReply, kOpenReply, kStartEdit, kCancelEdit, kOpenChatSearch, kSearchChat, kCloseChatSearch, kMuteChat, kSaveChatSettings, kClearChat,
    kDeleteChat, kOpenDetails, kClickLink, kOpenLink, kCloseLinkDialog, kCopy, kNewTorCircuit, kRotate, kInspectMessage,
    kOpenContacts, kOpenAddContact, kSwitchTab, kCloseTab, kOpenSettings, kEditSetting,
    kResetSetting, kRevertSettings, kSaveSettings, kCloseSettingsTab, kChangePassphrase,
    kChangeUnlockPin, kChangeUnlockKeys, kChangeTorPassword,
    kOpenContactChat, kOpenContactPage, kSaveAlias, kVerifyContact, kUnpair, kDeletePeer,
    kSetPresence, kSync, kShownPeer, kPair, kPairAnyway, kPairAll, kStop, kReadAgain, kInvite,
    kRemoveInvite, kAccept, kRenameInvite, kDismissInvite, kEditJoinWords, kAcceptInvitation,
    kReadInvitationsAgain, kDismissAcceptOutcome,
    kOpenLinkedDevices, kLinkInvite, kLinkJoin, kLinkCancel, kLinkTab, kLinkPins, kLinkWords,
    kLinkProceed, kLinkClose, kLinkRetryPin, kSetDestroyPin,
    kVerifyDestroyPin, kUnlink, kDestroy, kStopWaiting, kWipe,
    kOpenPanicConsent, kTurnOnSelfDestruct, kCancelPanicConsent,
    kOpenStatus, kResetTor, kExportLogs, kSnoozeNotices, kSendFile, kViewFiles, kSaveFile, kOpenFile,
    kRetryDownload, kCancelOpen, kTimelineInView, kViewImage, kCloseImage, kCopyImage,
    kBackup, kRestoreBackup, kCall, kAnswer, kDecline, kHangUp, kMute, kCamera, kRoute, kAudioVolume, kSoundLevels,
    kSilence,
});

}  

namespace disk {

inline constexpr std::string_view kScan = "scan";
inline constexpr std::string_view kCreateNote = "create_note";
inline constexpr std::string_view kCreateFolder = "create_folder";
inline constexpr std::string_view kOpenNote = "open_note";
inline constexpr std::string_view kReadNote = "read_note";
inline constexpr std::string_view kSearchNotes = "search_notes";
inline constexpr std::string_view kRenameFolder = "rename_folder";
inline constexpr std::string_view kSortFolder = "sort_folder";
inline constexpr std::string_view kMove = "move";
inline constexpr std::string_view kTrash = "trash";
inline constexpr std::string_view kRestore = "restore";
inline constexpr std::string_view kDeleteForever = "delete_forever";
inline constexpr std::string_view kEmptyTrash = "empty_trash";
inline constexpr std::string_view kDuplicate = "duplicate";
inline constexpr std::string_view kDiscardDraft = "discard_draft";
inline constexpr std::string_view kDeleteNew = "delete_new";
inline constexpr std::string_view kSaveNote = "save_note";
inline constexpr std::string_view kWriteDraft = "write_draft";
inline constexpr std::string_view kWriteBack = "write_back";
inline constexpr std::string_view kAttachFile = "attach_file";
inline constexpr std::string_view kFindAttachment = "find_attachment";
inline constexpr auto kRequests = std::to_array<std::string_view>({
    kScan, kCreateNote, kCreateFolder, kOpenNote, kReadNote, kSearchNotes, kRenameFolder, kSortFolder, kMove, kTrash,
    kRestore, kDeleteForever, kEmptyTrash, kDuplicate, kDiscardDraft, kDeleteNew, kSaveNote,
    kWriteDraft, kWriteBack, kAttachFile, kFindAttachment,
});

inline constexpr std::string_view kErrorReply = "error";

inline constexpr std::string_view kCodeNotFound = "not_found";
inline constexpr std::string_view kCodeTaken = "taken";
inline constexpr std::string_view kCodeReadOnly = "read_only";
inline constexpr std::string_view kCodeTooLarge = "too_large";
inline constexpr std::string_view kCodeIo = "io";
inline constexpr std::string_view kCodeChanged = "changed";
inline constexpr std::string_view kCodeNotSupported = "not_supported";
inline constexpr auto kCodes = std::to_array<std::string_view>({
    kCodeNotFound, kCodeTaken, kCodeReadOnly, kCodeTooLarge, kCodeIo, kCodeChanged, kCodeNotSupported,
});

inline constexpr std::string_view kReasonTooLarge = "too_large";
inline constexpr std::string_view kReasonEncoding = "encoding";
inline constexpr std::string_view kReasonNoDirectory = "no_directory";

inline constexpr std::string_view kKindNote = "note";
inline constexpr std::string_view kKindFolder = "folder";
inline constexpr std::string_view kKindImported = "imported";

inline constexpr std::string_view kSortName = "name";
inline constexpr std::string_view kSortCreated = "created";
inline constexpr std::string_view kSortModified = "modified";
inline constexpr std::string_view kSortSize = "size";
inline constexpr auto kSorts = std::to_array<std::string_view>({kSortName, kSortCreated, kSortModified, kSortSize});
inline constexpr std::string_view kOrderAsc = "asc";
inline constexpr std::string_view kOrderDesc = "desc";
inline constexpr auto kOrders = std::to_array<std::string_view>({kOrderAsc, kOrderDesc});

inline constexpr std::string_view kNotesArea = "notes";
inline constexpr std::string_view kTrashArea = "trash";

inline constexpr int kTrashTtlDaysMax = 36500;

}  

inline constexpr auto kEventsMap = std::to_array<Row>({
    {Source::Haoma, Kind::Request, wire::kHello, {}, {}, {{Source::Haoma, wire::kWelcome}}, {}},
    {Source::Haoma, Kind::Reply, wire::kWelcome,
     Part::Session | Part::Settings | Part::Status | Part::Timeline | Part::LinkedDevices,
     View::Settings | View::AddContact | View::Timeline | View::StatusTab, {},
     {{Source::Haoma, wire::kSubscribe}, {Source::Haoma, wire::kClientLockState},
      {Source::Haoma, wire::kSyncSettings}, {Source::Haoma, wire::kListPeers},
      {Source::Haoma, wire::kListChats},
      {Source::Haoma, wire::kSystemInfo}, {Source::Haoma, wire::kListInheritedContacts},
      {Source::Haoma, wire::kInvitationsList}, {Source::Haoma, wire::kListTimeline},
      {Source::Haoma, wire::kExternalProbeBurst},
      {Source::Haoma, wire::kDeviceLinksList}, {Source::Haoma, wire::kGetDestroyPIN},
      {Source::Haoma, wire::kMarkRead}, {Source::Haoma, wire::kClientFocus},
      {Source::Haoma, wire::kWipeOpenTransient}}},
    {Source::Haoma, Kind::Push, wire::kPing, {}, {}, {}, {{Source::Haoma, wire::kPong}}},
    {Source::Haoma, Kind::Request, wire::kPong, {}, {}, {}, {}},
    {Source::Haoma, Kind::Reply, wire::kError,
     Part::Timeline | Part::Drafts | Part::Contacts | Part::LinkedDevices | Part::Invites | Part::Erase | Part::Files |
         Part::Calls,
     View::Timeline | View::Settings | View::ContactPage | View::ContactsTab | View::AddContact, {},
     {{Source::Haoma, wire::kListTimeline}, {Source::Haoma, wire::kInvitationOffer},
      {Source::Haoma, wire::kInvitationsList}, {Source::Haoma, wire::kListInheritedContacts},
      {Source::Haoma, wire::kDeviceSync}, {Source::Haoma, wire::kImageStream}}},
    {Source::Haoma, Kind::Push, wire::kError, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kStatusEvent, Part::Status, View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kInboxEntry, {}, {}, {}, {}},
    {Source::Haoma, Kind::Unused, wire::kInviteCreate, {}, {}, {{Source::Haoma, wire::kInviteCreated}}, {}},
    {Source::Haoma, Kind::Unused, wire::kInviteCreated, {}, {}, {}, {}},
    {Source::Haoma, Kind::Unused, wire::kInviteAccept, {}, {}, {{Source::Haoma, wire::kInviteAccepted}}, {}},
    {Source::Haoma, Kind::Unused, wire::kInviteAccepted, {}, {}, {}, {}},

    {Source::Haoma, Kind::Request, wire::kSendText, {}, {}, {{Source::Haoma, wire::kTextSent}}, {}},
    {Source::Haoma, Kind::Reply, wire::kTextSent, Part::Timeline, View::Timeline, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSendEdit, {}, {}, {{Source::Haoma, wire::kEditSent}}, {}},
    {Source::Haoma, Kind::Reply, wire::kEditSent, Part::Drafts, View::Timeline,
     {{Source::Haoma, wire::kTimelineEvent}}, {}},
    {Source::Haoma, Kind::Request, wire::kSendDelete, {}, {}, {{Source::Haoma, wire::kDeleteSent}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeleteSent, {}, {}, {{Source::Haoma, wire::kTimelineEvent}}, {}},
    {Source::Haoma, Kind::Request, wire::kSendReaction, {}, {}, {{Source::Haoma, wire::kReactionSent}}, {}},
    {Source::Haoma, Kind::Reply, wire::kReactionSent, {}, {}, {{Source::Haoma, wire::kTimelineEvent}}, {}},
    {Source::Haoma, Kind::Push, wire::kReadSent, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kTimelineEvent, Part::Timeline | Part::Drafts | Part::Files, View::Timeline, {},
     {{Source::Haoma, wire::kInvitationsList}, {Source::Haoma, wire::kWipeOpenTransient},
      {Source::Haoma, wire::kImageStream}}},
    {Source::Haoma, Kind::Push, wire::kDeliveryStatus, Part::Timeline, View::Timeline, {}, {}},

    {Source::Haoma, Kind::Unused, wire::kTorInfo, {}, {}, {{Source::Haoma, wire::kTorInfoResponse}}, {}},
    {Source::Haoma, Kind::Unused, wire::kTorInfoResponse, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSystemInfo, {}, {}, {{Source::Haoma, wire::kSystemInfoResponse}}, {}},
    {Source::Haoma, Kind::Reply, wire::kSystemInfoResponse, Part::Status, View::StatusTab, {}, {}},

    {Source::Haoma, Kind::Request, wire::kListPeers, {}, {}, {{Source::Haoma, wire::kPeersListed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPeersListed, Part::Contacts,
     View::ContactsTab | View::ContactPage | View::Settings, {}, {{Source::Haoma, wire::kPeerSelfProbe}}},
    {Source::Haoma, Kind::Request, wire::kListTimeline, {}, {}, {{Source::Haoma, wire::kTimelinePage}}, {}},
    {Source::Haoma, Kind::Reply, wire::kTimelinePage, Part::Timeline | Part::Files, View::Timeline, {},
     {{Source::Haoma, wire::kListTimeline}, {Source::Haoma, wire::kWipeOpenTransient},
      {Source::Haoma, wire::kImageStream}}},
    {Source::Haoma, Kind::Request, wire::kSetAlias, {}, {}, {{Source::Haoma, wire::kAliasUpdated}}, {}},
    {Source::Haoma, Kind::Reply, wire::kAliasUpdated, Part::Contacts,
     View::ContactsTab | View::ContactPage, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSetPeerVerified, {}, {}, {{Source::Haoma, wire::kPeerVerified}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPeerVerified, Part::Contacts,
     View::ContactsTab | View::ContactPage, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPeerUpdated, Part::Contacts,
     View::ContactsTab | View::ContactPage, {}, {}},
    {Source::Haoma, Kind::Push, wire::kChatUpdated, Part::Chats, View::ChatList | View::Timeline, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPeerDeleted,
     Part::Contacts | Part::Chats | Part::Timeline | Part::Drafts | Part::Files,
     View::ContactsTab | View::ContactPage | View::ChatList | View::Timeline, {},
     {{Source::Haoma, wire::kClientFocus}, {Source::Haoma, wire::kWipeOpenTransient}}},
    {Source::Haoma, Kind::Push, wire::kChatCleared, Part::Timeline | Part::Drafts | Part::Files, View::Timeline, {},
     {{Source::Haoma, wire::kWipeOpenTransient}}},
    {Source::Haoma, Kind::Push, wire::kChatDeleted, Part::Chats | Part::Timeline | Part::Drafts | Part::Files,
     View::ChatList | View::Timeline | View::Details, {},
     {{Source::Haoma, wire::kClientFocus}, {Source::Haoma, wire::kWipeOpenTransient}}},
    {Source::Haoma, Kind::Push, wire::kChatActivityChanged, Part::Chats, View::ChatList, {}, {}},
    {Source::Haoma, Kind::Push, wire::kChatUnreadChanged, Part::Chats, View::ChatList, {}, {}},
    {Source::Haoma, Kind::Request, wire::kEnsureChat, {}, {}, {{Source::Haoma, wire::kChatEnsured}}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatEnsured, Part::Chats | Part::Timeline | Part::Contacts,
     View::ChatList | View::Timeline | View::StatusLight, {},
     {{Source::Haoma, wire::kListTimeline}, {Source::Haoma, wire::kClientFocus}}},
    {Source::Haoma, Kind::Request, wire::kPeerAction, {}, {}, {{Source::Haoma, wire::kPeerActionApplied}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPeerActionApplied, {}, {},
     {{Source::Haoma, wire::kPeerUpdated}, {Source::Haoma, wire::kPeerDeleted},
      {Source::Haoma, wire::kChatUpdated}, {Source::Haoma, wire::kChatDeleted}},
     {}},
    {Source::Haoma, Kind::Request, wire::kInspectEvent, {}, {}, {{Source::Haoma, wire::kEventInspected}}, {}},
    {Source::Haoma, Kind::Reply, wire::kEventInspected, {}, View::Timeline, {}, {}},
    {Source::Haoma, Kind::Request, wire::kGetPeerFingerprint, {}, {},
     {{Source::Haoma, wire::kPeerFingerprint}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPeerFingerprint, Part::Contacts, View::ContactPage, {}, {}},
    {Source::Haoma, Kind::Unused, wire::kGetChatSettings, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kChatSettings, Part::Chats, View::ChatList | View::Timeline | View::Details,
     {}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatSettings, {}, {}, {{Source::Haoma, wire::kChatSettings}}, {}},
    {Source::Haoma, Kind::Request, wire::kSetChatSettings, {}, {}, {{Source::Haoma, wire::kChatSettings}}, {}},
    {Source::Haoma, Kind::Request, wire::kMarkRead, {}, {}, {{Source::Haoma, wire::kMarkedRead}}, {}},
    {Source::Haoma, Kind::Reply, wire::kMarkedRead, {}, {}, {{Source::Haoma, wire::kChatUnreadChanged}}, {}},
    {Source::Haoma, Kind::Request, wire::kClientFocus, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kTimelineEventDeleted, Part::Timeline | Part::Drafts | Part::Files,
     View::Timeline, {}, {{Source::Haoma, wire::kWipeOpenTransient}, {Source::Haoma, wire::kImageStream}}},
    {Source::Haoma, Kind::Request, wire::kListChats, {}, {}, {{Source::Haoma, wire::kChatsListed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatsListed, Part::Chats | Part::Timeline | Part::Drafts | Part::Files,
     View::ChatList | View::Timeline, {}, {{Source::Haoma, wire::kClientFocus}, {Source::Haoma, wire::kWipeOpenTransient}}},
    {Source::Haoma, Kind::Request, wire::kChatAction, {}, {}, {{Source::Haoma, wire::kChatActionApplied}}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatActionApplied, {}, {},
     {{Source::Haoma, wire::kChatCleared}, {Source::Haoma, wire::kChatDeleted}}, {}},
    {Source::Haoma, Kind::Push, wire::kBackendStatus, Part::Status,
     View::StatusLight | View::StatusTab, {}, {{Source::Haoma, wire::kSystemInfo}}},

    {Source::Haoma, Kind::Unused, wire::kInviteDHT, {}, {}, {{Source::Haoma, wire::kInvitedDHT}}, {}},
    {Source::Haoma, Kind::Unused, wire::kInvitedDHT, {}, {}, {}, {}},
    {Source::Haoma, Kind::Unused, wire::kAcceptDHT, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kAcceptedDHT, {}, {}, {}, {}},
    {Source::Haoma, Kind::Unused, wire::kCancelDHT, {}, {}, {{Source::Haoma, wire::kCancelledDHT}}, {}},
    {Source::Haoma, Kind::Unused, wire::kCancelledDHT, {}, {}, {}, {}},

    {Source::Haoma, Kind::Request, wire::kPairOnionInvite, {}, {}, {{Source::Haoma, wire::kPairOnionStarted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPairOnionStarted, Part::Invites, View::AddContact, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPairOnionProbe, Part::Invites, View::AddContact, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPairOnionCompleted, Part::Invites | Part::Contacts,
     View::AddContact | View::ContactsTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPairOnionFailed, Part::Invites, View::AddContact, {}, {}},
    {Source::Haoma, Kind::Request, wire::kPairOnionAccept, {}, {}, {{Source::Haoma, wire::kPairOnionAccepted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPairOnionAccepted, Part::Invites | Part::Contacts,
     View::AddContact | View::ContactsTab, {}, {}},
    {Source::Haoma, Kind::Request, wire::kPairOnionCancel, {}, {}, {{Source::Haoma, wire::kPairOnionCancelled}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPairOnionCancelled, Part::Invites, View::AddContact, {}, {}},

    {Source::Haoma, Kind::Request, wire::kDeviceLinkOffer, {}, {}, {{Source::Haoma, wire::kDeviceLinkStarted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinkStarted, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kDeviceLinkCancel}}},
    {Source::Haoma, Kind::Push, wire::kDeviceLinkProbe, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Haoma, Kind::Request, wire::kDeviceLinkAccept, {}, {}, {{Source::Haoma, wire::kDeviceLinkAccepted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinkAccepted, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kSetDestroyPIN}}},
    {Source::Haoma, Kind::Push, wire::kDeviceLinkCompleted, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kSetDestroyPIN}, {Source::Haoma, wire::kDeviceLinksList}}},
    {Source::Haoma, Kind::Push, wire::kDeviceLinkFailed, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Haoma, Kind::Request, wire::kDeviceLinkCancel, {}, {}, {{Source::Haoma, wire::kDeviceLinkCancelled}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinkCancelled, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kDeviceLinksList, {}, {}, {{Source::Haoma, wire::kDeviceLinksListed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceLinksListed, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kSetDestroyPIN}, {Source::Haoma, wire::kVerifyDestroyPIN}}},
    {Source::Haoma, Kind::Request, wire::kGetDestroyPIN, {}, {}, {{Source::Haoma, wire::kDestroyPINListed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDestroyPINListed, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kVerifyDestroyPIN}, {Source::Haoma, wire::kDeviceSync},
      {Source::Haoma, wire::kSetDestroyPIN}}},
    {Source::Haoma, Kind::Request, wire::kSetDestroyPIN, {}, {}, {{Source::Haoma, wire::kDestroyPINSet}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDestroyPINSet, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kGetDestroyPIN}}},
    {Source::Haoma, Kind::Request, wire::kVerifyDestroyPIN, {}, {}, {{Source::Haoma, wire::kDestroyPINVerified}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDestroyPINVerified, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Haoma, Kind::Request, wire::kUnlinkDevice, {}, {}, {{Source::Haoma, wire::kDeviceUnlinked}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceUnlinked, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kDeviceLinksList}, {Source::Haoma, wire::kGetDestroyPIN}}},
    {Source::Haoma, Kind::Request, wire::kWipeDevice, {}, {}, {{Source::Haoma, wire::kDeviceWiping}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceWiping, Part::Erase, View::Settings, {}, {}},
    {Source::Haoma, Kind::Request, wire::kStopDestroyWaiting, {}, {},
     {{Source::Haoma, wire::kDestroyWaitingStopped}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDestroyWaitingStopped, Part::LinkedDevices, View::Settings, {},
     {{Source::Haoma, wire::kDeviceLinksList}, {Source::Haoma, wire::kGetDestroyPIN}}},
    {Source::Haoma, Kind::Request, wire::kDeviceSync, {}, {}, {{Source::Haoma, wire::kDeviceSyncSent}}, {}},
    {Source::Haoma, Kind::Reply, wire::kDeviceSyncSent, Part::LinkedDevices, View::ContactsTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kDeviceSyncFinished, Part::LinkedDevices, View::ContactsTab, {}, {}},

    {Source::Haoma, Kind::Request, wire::kInvitationOffer, {}, {}, {{Source::Haoma, wire::kInvitationOffered}}, {}},
    {Source::Haoma, Kind::Reply, wire::kInvitationOffered, Part::Contacts, View::ContactsTab, {},
     {{Source::Haoma, wire::kInvitationOffer}, {Source::Haoma, wire::kInvitationsList},
      {Source::Haoma, wire::kListInheritedContacts}}},
    {Source::Haoma, Kind::Request, wire::kInvitationAccept, {}, {}, {{Source::Haoma, wire::kInvitationAccepted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kInvitationAccepted, Part::Invites, View::ContactsTab, {},
     {{Source::Haoma, wire::kInvitationsList}}},
    {Source::Haoma, Kind::Request, wire::kInvitationsList, {}, {}, {{Source::Haoma, wire::kInvitationsListed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kInvitationsListed, Part::Invites | Part::Contacts,
     View::AddContact | View::ContactsTab, {}, {{Source::Haoma, wire::kInvitationOffer}}},
    {Source::Haoma, Kind::Request, wire::kListInheritedContacts, {}, {},
     {{Source::Haoma, wire::kInheritedContactsListed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kInheritedContactsListed, Part::Contacts, View::ContactsTab, {},
     {{Source::Haoma, wire::kInvitationOffer}}},
    {Source::Haoma, Kind::Push, wire::kInheritedContactsChanged, Part::Contacts, View::ContactsTab, {},
     {{Source::Haoma, wire::kInvitationOffer}}},

    {Source::Haoma, Kind::Request, wire::kSetPresenceOverride, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kPushPresence, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPresenceChanged, Part::Contacts,
     View::ContactsTab | View::ContactPage, {}, {}},
    {Source::Haoma, Kind::Push, wire::kChatPresenceChanged, Part::Chats,
     View::ChatList | View::Timeline, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPeerLastSeenChanged, Part::Contacts, View::ContactsTab, {}, {}},

    {Source::Haoma, Kind::Request, wire::kSetNick, {}, {}, {{Source::Haoma, wire::kNick}}, {}},
    {Source::Haoma, Kind::Push, wire::kNick, Part::Settings | Part::Drafts,
     View::Settings | View::AddContact | View::Details, {}, {}},
    {Source::Haoma, Kind::Reply, wire::kNick, Part::Settings | Part::Drafts,
     View::Settings | View::AddContact | View::Details, {{Source::Haoma, wire::kNick}}, {}},
    {Source::Haoma, Kind::Request, wire::kSetChatFontScale, {}, {}, {{Source::Haoma, wire::kChatFontScale}}, {}},
    {Source::Haoma, Kind::Push, wire::kChatFontScale, Part::Settings, {}, {}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatFontScale, {}, {}, {{Source::Haoma, wire::kChatFontScale}}, {}},
    {Source::Haoma, Kind::Request, wire::kSetChatDefaults, {}, {}, {{Source::Haoma, wire::kChatDefaultsChanged}}, {}},
    {Source::Haoma, Kind::Push, wire::kChatDefaultsChanged, Part::Settings | Part::Drafts, View::Settings, {}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatDefaultsChanged, Part::Settings | Part::Drafts, View::Settings,
     {{Source::Haoma, wire::kChatDefaultsChanged}}, {}},
    {Source::Haoma, Kind::Push, wire::kPeerPaired, {}, {}, {},
     {{Source::Haoma, wire::kListChats},
      {Source::Haoma, wire::kListInheritedContacts},
      {Source::Haoma, wire::kInvitationsList}}},
    {Source::Haoma, Kind::Request, wire::kSubscribe, {}, {}, {{Source::Haoma, wire::kSubscribed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kSubscribed, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSetTorPassword, {}, {}, {{Source::Haoma, wire::kTorPasswordAccepted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kTorPasswordAccepted, {}, {}, {{Source::Haoma, wire::kBackendStatus}}, {}},
    {Source::Haoma, Kind::Unused, wire::kGetSettings, {}, {}, {{Source::Haoma, wire::kSettingsListed}}, {}},
    {Source::Haoma, Kind::Unused, wire::kSettingsListed, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSyncSettings, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kSettingsChanged, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kClientLockState, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kNotificationEmitted, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kDestroyAttemptsSeen, Part::Status,
     View::StatusLight | View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kDestroyDevice, Part::Session | Part::Erase | Part::Clipboard, View::Cover, {},
     {{Source::Keeper, keeper::kErase}}},

    {Source::Haoma, Kind::Push, wire::kFileProgress, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSendFile, {}, {}, {{Source::Haoma, wire::kFileSent}}, {}},
    {Source::Haoma, Kind::Reply, wire::kFileSent, Part::Timeline | Part::Files, View::Timeline, {}, {}},
    {Source::Haoma, Kind::Request, wire::kListFiles, {}, {}, {{Source::Haoma, wire::kFilesList}}, {}},
    {Source::Haoma, Kind::Reply, wire::kFilesList, Part::Files, View::Timeline, {}, {}},
    {Source::Haoma, Kind::Request, wire::kSaveFile, {}, {}, {{Source::Haoma, wire::kFileSaved}}, {}},
    {Source::Haoma, Kind::Reply, wire::kFileSaved, Part::Files, View::Timeline, {}, {}},
    {Source::Haoma, Kind::Request, wire::kOpenFile, {}, {}, {{Source::Haoma, wire::kFileOpenReady}}, {}},
    {Source::Haoma, Kind::Reply, wire::kFileOpenReady, Part::Files, View::Timeline, {},
     {{Source::Haoma, wire::kWipeOpenTransient}}},
    {Source::Haoma, Kind::Request, wire::kImageStream, {}, {}, {{Source::Haoma, wire::kImageStreamReady}}, {}},
    {Source::Haoma, Kind::Reply, wire::kImageStreamReady, Part::Files | Part::Clipboard, View::Timeline, {},
     {{Source::Haoma, wire::kImageStream}}},
    {Source::Haoma, Kind::Request, wire::kWipeOpenTransient, {}, {}, {{Source::Haoma, wire::kOpenTransientWiped}}, {}},
    {Source::Haoma, Kind::Reply, wire::kOpenTransientWiped, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kRetryFiles, {}, {}, {{Source::Haoma, wire::kRetryFilesResponse}}, {}},
    {Source::Haoma, Kind::Reply, wire::kRetryFilesResponse, Part::Files, {}, {{Source::Haoma, wire::kTimelineEvent}}, {}},

    {Source::Haoma, Kind::Request, wire::kStartCall, {}, {}, {{Source::Haoma, wire::kCallStarted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kCallStarted, Part::Calls, View::Timeline, {}, {}},
    {Source::Haoma, Kind::Request, wire::kRespondCall, {}, {}, {{Source::Haoma, wire::kCallResponded}}, {}},
    {Source::Haoma, Kind::Reply, wire::kCallResponded, Part::Calls, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kCallStateChanged, Part::Calls,
     View::Timeline | View::ChatList | View::ContactsTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kCallStreamEvent, Part::Calls, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kCallStreamRawTransport, Part::Calls, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kCallClockSample, Part::Calls, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kCallControl, {}, {}, {{Source::Haoma, wire::kCallControlled}}, {}},
    {Source::Haoma, Kind::Reply, wire::kCallControlled, Part::Calls, View::Timeline, {}, {}},

    {Source::Haoma, Kind::Request, wire::kNewCircuitForPeer, {}, {}, {{Source::Haoma, wire::kNewCircuitClosed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kNewCircuitClosed, Part::Status, View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Request, wire::kPeerSelfProbe, {}, {}, {{Source::Haoma, wire::kPeerSelfProbed}}, {}},
    {Source::Haoma, Kind::Reply, wire::kPeerSelfProbed, Part::Status,
     View::StatusLight | View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kPeerSelfReachChanged, Part::Status,
     View::StatusLight | View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Request, wire::kExternalProbeBurst, {}, {},
     {{Source::Haoma, wire::kExternalProbeAccepted}}, {}},
    {Source::Haoma, Kind::Reply, wire::kExternalProbeAccepted, {}, {}, {{Source::Haoma, wire::kExternalReachChanged}}, {}},
    {Source::Haoma, Kind::Push, wire::kExternalReachChanged, Part::Status,
     View::StatusLight | View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Request, wire::kNetworkChanged, {}, {}, {{Source::Haoma, wire::kNetworkChangeHandled}}, {}},
    {Source::Haoma, Kind::Reply, wire::kNetworkChangeHandled, {}, {}, {}, {}},
    {Source::Haoma, Kind::Request, wire::kRotateBegin, {}, {}, {{Source::Haoma, wire::kRotateBegun}}, {}},
    {Source::Haoma, Kind::Reply, wire::kRotateBegun, {}, {}, {{Source::Haoma, wire::kRotateLifecycle}}, {}},
    {Source::Haoma, Kind::Unused, wire::kRotateUserAccept, {}, {}, {}, {}},
    {Source::Haoma, Kind::Unused, wire::kRotateUserDecline, {}, {}, {}, {}},
    {Source::Haoma, Kind::Push, wire::kRotateRequested, Part::Status, View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Push, wire::kRotateLifecycle, Part::Status, View::StatusTab, {}, {}},
    {Source::Haoma, Kind::Request, wire::kChatSearch, {}, {}, {{Source::Haoma, wire::kChatSearched}}, {}},
    {Source::Haoma, Kind::Reply, wire::kChatSearched, Part::Timeline, View::Timeline, {},
     {{Source::Haoma, wire::kListTimeline}}},

    {Source::Keeper, Kind::Request, keeper::kCheckPin, {}, {}, {{Source::Keeper, keeper::kCheckPin}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kCheckPin, Part::Lock | Part::CoverNotes | Part::Erase | Part::Drafts,
     View::Cover | View::PassphraseWindow | View::LandingPage | View::Settings, {},
     {{Source::Haoma, wire::kClientFocus}, {Source::Haoma, wire::kWipeDevice}}},
    {Source::Keeper, Kind::Request, keeper::kUnlock, {}, {}, {{Source::Keeper, keeper::kUnlock}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kUnlock, Part::Session | Part::Lock | Part::Status,
     View::PassphraseWindow | View::LandingPage | View::StatusLight | View::StatusTab, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kIdle, {}, {}, {{Source::Keeper, keeper::kIdle}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kIdle, Part::Lock, View::Cover, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kLock, {}, {}, {{Source::Keeper, keeper::kLock}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kLock, Part::Lock, View::Cover, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kPanic, {}, {}, {{Source::Keeper, keeper::kPanic}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kPanic, Part::Lock, View::Cover, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kResetTor, {}, {}, {{Source::Keeper, keeper::kResetTor}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kResetTor, Part::Session | Part::Status, View::StatusLight, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kReadSettings, {}, {}, {{Source::Keeper, keeper::kReadSettings}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kReadSettings, Part::Settings | Part::Drafts | Part::Status,
     View::Settings | View::StatusLight | View::StatusTab, {}, {{Source::Haoma, wire::kSyncSettings}}},
    {Source::Keeper, Kind::Request, keeper::kWriteSettings, {}, {}, {{Source::Keeper, keeper::kWriteSettings}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kWriteSettings, Part::Settings | Part::Drafts | Part::Status,
     View::Settings | View::StatusLight | View::StatusTab, {},
     {{Source::Haoma, wire::kSyncSettings}, {Source::Haoma, wire::kSetNick},
      {Source::Haoma, wire::kSetChatDefaults}}},
    {Source::Keeper, Kind::Request, keeper::kChangePin, {}, {}, {{Source::Keeper, keeper::kChangePin}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kChangePin, Part::Settings, View::Settings, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kChangePassphrase, {}, {}, {{Source::Keeper, keeper::kChangePassphrase}},
     {}},
    {Source::Keeper, Kind::Reply, keeper::kChangePassphrase, Part::Settings | Part::Status,
     View::Settings | View::StatusLight | View::StatusTab, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kWriteUnlockKeys, {}, {}, {{Source::Keeper, keeper::kWriteUnlockKeys}},
     {}},
    {Source::Keeper, Kind::Reply, keeper::kWriteUnlockKeys, Part::Lock | Part::Settings, View::Cover | View::Settings,
     {}, {}},
    {Source::Keeper, Kind::Request, keeper::kWriteTorPassword, {}, {},
     {{Source::Keeper, keeper::kWriteTorPassword}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kWriteTorPassword, Part::Settings, View::Settings, {},
     {{Source::Haoma, wire::kSyncSettings}, {Source::Haoma, wire::kSetTorPassword}}},
    {Source::Keeper, Kind::Request, keeper::kApplyPreset, {}, {}, {{Source::Keeper, keeper::kApplyPreset}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kApplyPreset, Part::Settings | Part::Drafts | Part::Status,
     View::Settings | View::StatusLight | View::StatusTab, {},
     {{Source::Keeper, keeper::kWriteSettings}, {Source::Haoma, wire::kSyncSettings},
      {Source::Haoma, wire::kSetNick}, {Source::Haoma, wire::kSetChatDefaults}}},
    {Source::Keeper, Kind::Request, keeper::kErase, {}, {}, {{Source::Keeper, keeper::kErase}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kErase, Part::Erase, View::Cover, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kExportLogs, {}, {}, {{Source::Keeper, keeper::kExportLogs}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kExportLogs, Part::Status, View::StatusTab, {}, {}},
    {Source::Keeper, Kind::Request, keeper::kWriteNoticeSnooze, {}, {},
     {{Source::Keeper, keeper::kWriteNoticeSnooze}}, {}},
    {Source::Keeper, Kind::Reply, keeper::kWriteNoticeSnooze, Part::Status, View::StatusLight | View::StatusTab,
     {}, {}},
    {Source::Keeper, Kind::Reply, keeper::kErrorReply,
     Part::Lock | Part::Settings | Part::Drafts | Part::Erase | Part::Status,
     View::Cover | View::PassphraseWindow | View::Settings, {},
     {{Source::Haoma, wire::kSetNick}, {Source::Haoma, wire::kSetChatDefaults},
      {Source::Keeper, keeper::kReadSettings}}},
    {Source::Keeper, Kind::Push, keeper::kStarted, Part::Lock, View::Cover | View::PassphraseWindow, {}, {}},
    {Source::Keeper, Kind::Push, keeper::kModeChanged, Part::Lock | Part::Session | Part::Chats | Part::Contacts |
     Part::LinkedDevices | Part::Invites | Part::Status | Part::Timeline | Part::Drafts | Part::CoverNotes | Part::Links | Part::Clipboard | Part::Erase | Part::Files | Part::Calls, kAllViews, {},
     {{Source::Haoma, wire::kClientFocus}, {Source::Haoma, wire::kClientLockState},
      {Source::Haoma, wire::kWipeOpenTransient}, {Source::Keeper, keeper::kReadSettings}}},
    {Source::Keeper, Kind::Push, keeper::kDaemonDied, Part::Session, View::StatusLight, {}, {}},
    {Source::Keeper, Kind::Push, keeper::kErased, Part::Lock | Part::Session | Part::Settings | Part::Erase,
     View::Cover | View::PassphraseWindow, {}, {}},

    {Source::System, Kind::Action, system_events::kIdleTimer, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kScreensaver, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kScreenLock, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kLidClosed, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kSessionEnding, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kSuspend, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kResume, {}, {}, {}, {}},
    {Source::System, Kind::Action, system_events::kArmKeys, Part::Lock, View::Cover, {}, {}},
    {Source::System, Kind::Action, system_events::kArmTimeout, Part::Lock, View::Cover, {}, {}},
    {Source::System, Kind::Action, system_events::kCallHoldTimeout, {}, {}, {}, {}},
    {Source::System, Kind::Action, system_events::kCallWatchTick, Part::Calls, View::Timeline, {}, {}},
    {Source::System, Kind::Action, system_events::kAudioDevices, Part::Calls, View::Timeline, {}, {}},
    {Source::System, Kind::Action, system_events::kPassphraseTimeout, Part::Lock,
     View::Cover | View::PassphraseWindow, {}, {}},
    {Source::System, Kind::Action, system_events::kTripleEscape, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kPanic}}, {}},
    {Source::System, Kind::Action, system_events::kCloseWindow, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kIdle}}, {}},
    {Source::System, Kind::Action, system_events::kSecondLaunch, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}}, {}},
    {Source::System, Kind::Action, system_events::kWindowShown, {}, {},
     {{Source::Haoma, wire::kExternalProbeBurst}, {Source::Haoma, wire::kPeerSelfProbe}}, {}},
    {Source::System, Kind::Action, system_events::kWindowHidden, {}, {}, {}, {}},
    {Source::System, Kind::Action, system_events::kWindowActive, Part::Lock, {},
     {{Source::Haoma, wire::kMarkRead}, {Source::Haoma, wire::kClientFocus}}, {}},
    {Source::System, Kind::Action, system_events::kWindowInactive, Part::Lock, {},
     {{Source::Haoma, wire::kClientFocus}}, {}},
    {Source::System, Kind::Action, system_events::kClipboardTimer, Part::Clipboard, {}, {}, {}},
    {Source::System, Kind::Action, system_events::kPairingTimer,
     Part::Contacts | Part::LinkedDevices | Part::Invites, View::ContactsTab | View::AddContact,
     {{Source::Haoma, wire::kInvitationOffer}, {Source::Haoma, wire::kInvitationsList},
      {Source::Haoma, wire::kListInheritedContacts}},
     {}},
    {Source::System, Kind::Action, system_events::kLinkTimer, Part::LinkedDevices | Part::Erase, View::Settings,
     {{Source::Haoma, wire::kGetDestroyPIN}, {Source::Haoma, wire::kDeviceLinksList},
      {Source::Haoma, wire::kDeviceSync}},
     {}},
    {Source::System, Kind::Action, system_events::kNetworkChange, {}, {}, {{Source::Haoma, wire::kNetworkChanged}}, {}},
    {Source::System, Kind::Action, system_events::kHaomaConnectionLost,
     Part::Session | Part::Timeline | Part::Settings | Part::Drafts | Part::Contacts | Part::LinkedDevices |
         Part::Invites | Part::Erase | Part::Files | Part::Calls,
     View::StatusLight | View::Timeline | View::Settings | View::ContactPage | View::ContactsTab | View::AddContact,
     {}, {}},
    {Source::System, Kind::Action, system_events::kHaomaConnectionMade,
     Part::Session | Part::Timeline | Part::Settings | Part::Drafts | Part::Contacts,
     View::StatusLight | View::Settings | View::ContactsTab, {{Source::Haoma, wire::kHello}}, {}},
    {Source::System, Kind::Action, system_events::kKeeperGone,
     Part::Session | Part::Lock | Part::Links | Part::Clipboard | Part::Drafts | Part::Erase | Part::Files |
         Part::Status | Part::Calls,
     View::Cover | View::Settings,
     {{Source::Haoma, wire::kClientFocus}, {Source::Haoma, wire::kWipeOpenTransient}}, {}},
    {Source::System, Kind::Action, system_events::kLocalSettingsRead, Part::Settings | Part::Status, kAllViews, {},
     {}},
    {Source::System, Kind::Action, system_events::kBinariesHashed, Part::Status, View::StatusTab, {}, {}},
    {Source::System, Kind::Action, system_events::kMissingParts, Part::Status, View::StatusLight | View::StatusTab,
     {}, {}},
    {Source::System, Kind::Action, system_events::kNotesStart, Part::CoverNotes, View::Cover,
     {{Source::Disk, disk::kScan}}, {}},
    {Source::System, Kind::Action, system_events::kNotesScanTimer, {}, {}, {{Source::Disk, disk::kScan}}, {}},
    {Source::System, Kind::Action, system_events::kNotesTrashAge, Part::CoverNotes, View::Cover, {}, {}},

    {Source::Person, Kind::Action, person_actions::kChooseTheme, Part::Settings, kAllViews, {}, {}},
    {Source::Person, Kind::Action, person_actions::kChangeZoom, Part::Settings, kAllViews, {}, {}},
    {Source::Person, Kind::Action, person_actions::kChangeNoteWidth, Part::Settings, kAllViews, {}, {}},
    {Source::Person, Kind::Action, person_actions::kChangeNoteFont, Part::Settings, kAllViews, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSetRevealOpenNote, Part::Settings, kAllViews, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSetRestoreTabs, Part::Settings, kAllViews, {}, {}},
    {Source::Person, Kind::Action, person_actions::kNewNote, Part::CoverNotes, View::Cover,
     {{Source::Disk, disk::kCreateNote}, {Source::Disk, disk::kOpenNote}}, {}},
    {Source::Person, Kind::Action, person_actions::kEditNote, Part::CoverNotes, View::Cover,
     {{Source::Disk, disk::kOpenNote}}, {}},
    {Source::Person, Kind::Action, person_actions::kCloseNote, Part::CoverNotes, View::Cover,
     {{Source::Disk, disk::kDeleteNew}}, {}},
    {Source::Person, Kind::Action, person_actions::kReloadNote, {}, {}, {{Source::Disk, disk::kOpenNote}}, {}},
    {Source::Person, Kind::Action, person_actions::kSearchNotes, {}, View::Cover, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSubmitUnlockPin, Part::Lock, View::Cover,
     {{Source::Keeper, keeper::kCheckPin}}, {}},
    {Source::Person, Kind::Action, person_actions::kSubmitPassphrase, Part::Lock, View::PassphraseWindow,
     {{Source::Keeper, keeper::kUnlock}}, {}},
    {Source::Person, Kind::Action, person_actions::kClosePassphrase, Part::Lock,
     View::Cover | View::PassphraseWindow, {}, {}},
    {Source::Person, Kind::Action, person_actions::kFileQuit, Part::Lock, View::Cover,
     {{Source::Haoma, wire::kClientFocus}, {Source::Keeper, keeper::kLock}}, {}},

    {Source::Person, Kind::Action, person_actions::kNewFolder, {}, {}, {{Source::Disk, disk::kCreateFolder}}, {}},
    {Source::Person, Kind::Action, person_actions::kSaveNote, {}, {}, {{Source::Disk, disk::kSaveNote}}, {}},
    {Source::Person, Kind::Action, person_actions::kDiscardEdits, {}, {}, {{Source::Disk, disk::kDiscardDraft}}, {}},
    {Source::Person, Kind::Action, person_actions::kRenameFolder, {}, {},
     {{Source::Disk, disk::kRenameFolder}}, {}},
    {Source::Person, Kind::Action, person_actions::kSortFolder, {}, {}, {{Source::Disk, disk::kSortFolder}}, {}},
    {Source::Person, Kind::Action, person_actions::kMove, {}, {}, {{Source::Disk, disk::kMove}}, {}},
    {Source::Person, Kind::Action, person_actions::kTrash, {}, {}, {{Source::Disk, disk::kTrash}}, {}},
    {Source::Person, Kind::Action, person_actions::kRestore, {}, {}, {{Source::Disk, disk::kRestore}}, {}},
    {Source::Person, Kind::Action, person_actions::kDeleteForever, {}, {},
     {{Source::Disk, disk::kDeleteForever}}, {}},
    {Source::Person, Kind::Action, person_actions::kEmptyTrash, {}, {}, {{Source::Disk, disk::kEmptyTrash}}, {}},
    {Source::Person, Kind::Action, person_actions::kDuplicate, Part::CoverNotes, View::Cover,
     {{Source::Disk, disk::kDuplicate}, {Source::Disk, disk::kOpenNote}}, {}},
    {Source::Person, Kind::Action, person_actions::kRemoveGone, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Person, Kind::Action, person_actions::kWriteBack, {}, {}, {{Source::Disk, disk::kWriteBack}}, {}},

    {Source::Person, Kind::Action, person_actions::kSelectChat, Part::Timeline | Part::Contacts | Part::Files,
     View::Timeline | View::ChatList | View::StatusLight,
     {{Source::Haoma, wire::kListTimeline}, {Source::Haoma, wire::kClientFocus},
      {Source::Haoma, wire::kWipeOpenTransient}},
     {}},
    {Source::Person, Kind::Action, person_actions::kLoadOlder, Part::Timeline, View::Timeline,
     {{Source::Haoma, wire::kListTimeline}}, {}},
    {Source::Person, Kind::Action, person_actions::kScrollToBottom, Part::Timeline, {},
     {{Source::Haoma, wire::kMarkRead}, {Source::Haoma, wire::kClientFocus}}, {}},
    {Source::Person, Kind::Action, person_actions::kScrollUp, Part::Timeline, {},
     {{Source::Haoma, wire::kClientFocus}}, {}},
    {Source::Person, Kind::Action, person_actions::kTypeMessage, Part::Drafts, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSend, Part::Timeline | Part::Drafts, View::Timeline,
     {{Source::Haoma, wire::kSendText}}, {}},
    {Source::Person, Kind::Action, person_actions::kEditMessage, Part::Drafts, View::Timeline,
     {{Source::Haoma, wire::kSendEdit}}, {}},
    {Source::Person, Kind::Action, person_actions::kDeleteMessage, {}, {}, {{Source::Haoma, wire::kSendDelete}}, {}},
    {Source::Person, Kind::Action, person_actions::kReact, {}, {}, {{Source::Haoma, wire::kSendReaction}}, {}},
    {Source::Person, Kind::Action, person_actions::kStartReply, Part::Drafts, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kCancelReply, Part::Drafts, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kStartEdit, Part::Drafts, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kCancelEdit, Part::Drafts, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenReply, Part::Timeline, View::Timeline,
     {{Source::Haoma, wire::kListTimeline}}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenChatSearch, Part::Timeline, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSearchChat, Part::Timeline, View::Timeline,
     {{Source::Haoma, wire::kChatSearch}, {Source::Haoma, wire::kListTimeline}}, {}},
    {Source::Person, Kind::Action, person_actions::kCloseChatSearch, Part::Timeline, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kMuteChat, {}, {}, {{Source::Haoma, wire::kSetChatSettings}}, {}},
    {Source::Person, Kind::Action, person_actions::kSaveChatSettings, {}, {},
     {{Source::Haoma, wire::kSetChatSettings}}, {}},
    {Source::Person, Kind::Action, person_actions::kClearChat, {}, View::Details | View::Timeline,
     {{Source::Haoma, wire::kChatAction}}, {}},
    {Source::Person, Kind::Action, person_actions::kDeleteChat, {}, View::Details,
     {{Source::Haoma, wire::kChatAction}}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenDetails, {}, View::Details, {}, {}},
    {Source::Person, Kind::Action, person_actions::kClickLink, Part::Links, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenLink, Part::Links, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kCloseLinkDialog, Part::Links, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kCopy, Part::Clipboard, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kNewTorCircuit, {}, {}, {{Source::Haoma, wire::kNewCircuitForPeer}}, {}},
    {Source::Person, Kind::Action, person_actions::kRotate, {}, {}, {{Source::Haoma, wire::kRotateBegin}}, {}},
    {Source::Person, Kind::Action, person_actions::kInspectMessage, {}, {}, {{Source::Haoma, wire::kInspectEvent}}, {}},

    {Source::Person, Kind::Action, person_actions::kOpenContacts, {}, View::ContactsTab, {}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenAddContact, {}, View::AddContact, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSwitchTab, Part::Timeline,
     View::Timeline | View::ContactsTab | View::AddContact | View::Settings | View::Details | View::StatusTab,
     {{Source::Haoma, wire::kMarkRead}, {Source::Haoma, wire::kClientFocus}}, {}},
    {Source::Person, Kind::Action, person_actions::kCloseTab, {},
     View::ContactsTab | View::AddContact | View::Details | View::StatusTab, {}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenSettings, {}, View::Settings,
     {{Source::Keeper, keeper::kReadSettings}}, {}},
    {Source::Person, Kind::Action, person_actions::kEditSetting, Part::Drafts, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kResetSetting, Part::Drafts, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kRevertSettings, Part::Drafts, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSaveSettings, Part::Drafts, View::Settings,
     {{Source::Keeper, keeper::kApplyPreset}, {Source::Keeper, keeper::kWriteSettings},
      {Source::Haoma, wire::kSetNick}, {Source::Haoma, wire::kSetChatDefaults}},
     {}},
    {Source::Person, Kind::Action, person_actions::kCloseSettingsTab, Part::Drafts, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kChangePassphrase, {}, {},
     {{Source::Keeper, keeper::kChangePassphrase}}, {}},
    {Source::Person, Kind::Action, person_actions::kChangeUnlockPin, {}, {}, {{Source::Keeper, keeper::kChangePin}},
     {}},
    {Source::Person, Kind::Action, person_actions::kChangeUnlockKeys, {}, {},
     {{Source::Keeper, keeper::kWriteUnlockKeys}}, {}},
    {Source::Person, Kind::Action, person_actions::kChangeTorPassword, {}, {},
     {{Source::Keeper, keeper::kWriteTorPassword}}, {}},

    {Source::Person, Kind::Action, person_actions::kOpenContactChat, Part::Timeline | Part::Contacts,
     View::Timeline | View::ChatList | View::StatusLight | View::ContactsTab,
     {{Source::Haoma, wire::kEnsureChat}, {Source::Haoma, wire::kListTimeline}, {Source::Haoma, wire::kClientFocus}},
     {}},
    {Source::Person, Kind::Action, person_actions::kOpenContactPage, Part::Contacts,
     View::ContactPage | View::ContactsTab,
     {{Source::Haoma, wire::kGetPeerFingerprint}}, {}},
    {Source::Person, Kind::Action, person_actions::kShownPeer, Part::Status, View::StatusLight,
     {{Source::Haoma, wire::kPeerSelfProbe}, {Source::Haoma, wire::kExternalProbeBurst}}, {}},
    {Source::Person, Kind::Action, person_actions::kSaveAlias, {}, {}, {{Source::Haoma, wire::kSetAlias}}, {}},
    {Source::Person, Kind::Action, person_actions::kVerifyContact, {}, {}, {{Source::Haoma, wire::kSetPeerVerified}}, {}},
    {Source::Person, Kind::Action, person_actions::kUnpair, {}, {}, {{Source::Haoma, wire::kPeerAction}}, {}},
    {Source::Person, Kind::Action, person_actions::kDeletePeer, {}, {}, {{Source::Haoma, wire::kPeerAction}}, {}},
    {Source::Person, Kind::Action, person_actions::kSetPresence, Part::Session, View::ChatList | View::Timeline,
     {{Source::Haoma, wire::kSetPresenceOverride}, {Source::Haoma, wire::kPushPresence}}, {}},
    {Source::Person, Kind::Action, person_actions::kSync, Part::LinkedDevices, View::ContactsTab,
     {{Source::Haoma, wire::kDeviceSync}}, {}},
    {Source::Person, Kind::Action, person_actions::kPair, Part::Contacts, View::ContactsTab,
     {{Source::Haoma, wire::kInvitationOffer}}, {}},
    {Source::Person, Kind::Action, person_actions::kPairAnyway, Part::Contacts, View::ContactsTab,
     {{Source::Haoma, wire::kInvitationOffer}}, {}},
    {Source::Person, Kind::Action, person_actions::kPairAll, Part::Contacts, View::ContactsTab,
     {{Source::Haoma, wire::kInvitationOffer}}, {}},
    {Source::Person, Kind::Action, person_actions::kStop, Part::Contacts, View::ContactsTab, {}, {}},
    {Source::Person, Kind::Action, person_actions::kReadAgain, Part::Contacts, View::ContactsTab,
     {{Source::Haoma, wire::kListInheritedContacts}}, {}},
    {Source::Person, Kind::Action, person_actions::kReadInvitationsAgain, Part::Invites, View::ContactsTab,
     {{Source::Haoma, wire::kInvitationsList}}, {}},
    {Source::Person, Kind::Action, person_actions::kDismissAcceptOutcome, Part::Invites, View::ContactsTab, {},
     {}},
    {Source::Person, Kind::Action, person_actions::kInvite, {}, {}, {{Source::Haoma, wire::kPairOnionInvite}}, {}},
    {Source::Person, Kind::Action, person_actions::kRemoveInvite, {}, {}, {{Source::Haoma, wire::kPairOnionCancel}}, {}},
    {Source::Person, Kind::Action, person_actions::kAccept, Part::Invites, View::AddContact,
     {{Source::Haoma, wire::kPairOnionAccept}}, {}},
    {Source::Person, Kind::Action, person_actions::kRenameInvite, Part::Invites, View::AddContact, {}, {}},
    {Source::Person, Kind::Action, person_actions::kDismissInvite, Part::Invites, View::AddContact, {}, {}},
    {Source::Person, Kind::Action, person_actions::kEditJoinWords, Part::Invites, View::AddContact, {}, {}},
    {Source::Person, Kind::Action, person_actions::kAcceptInvitation, Part::Invites, View::ContactsTab,
     {{Source::Haoma, wire::kInvitationAccept}}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenLinkedDevices, {}, View::Settings,
     {{Source::Haoma, wire::kDeviceLinksList}, {Source::Haoma, wire::kGetDestroyPIN}}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkInvite, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kDeviceLinkOffer}}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkJoin, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kDeviceLinkAccept}}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkProceed, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kDeviceLinkOffer}, {Source::Haoma, wire::kDeviceLinkAccept},
      {Source::Haoma, wire::kSetDestroyPIN}},
     {}},
    {Source::Person, Kind::Action, person_actions::kLinkCancel, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kDeviceLinkCancel}}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkClose, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kDeviceLinksList}, {Source::Haoma, wire::kGetDestroyPIN}}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkRetryPin, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kSetDestroyPIN}}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkTab, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkPins, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kLinkWords, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSetDestroyPin, Part::LinkedDevices, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kVerifyDestroyPin, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kVerifyDestroyPIN}}, {}},
    {Source::Person, Kind::Action, person_actions::kUnlink, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kUnlinkDevice}}, {}},
    {Source::Person, Kind::Action, person_actions::kDestroy, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kUnlinkDevice}}, {}},
    {Source::Person, Kind::Action, person_actions::kStopWaiting, Part::LinkedDevices, View::Settings,
     {{Source::Haoma, wire::kStopDestroyWaiting}}, {}},
    {Source::Person, Kind::Action, person_actions::kWipe, Part::Erase, View::Settings,
     {{Source::Keeper, keeper::kCheckPin}}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenPanicConsent, Part::Erase, View::Settings, {}, {}},
    {Source::Person, Kind::Action, person_actions::kTurnOnSelfDestruct, Part::Erase, View::Settings,
     {{Source::Keeper, keeper::kCheckPin}}, {}},
    {Source::Person, Kind::Action, person_actions::kCancelPanicConsent, Part::Erase, View::Settings, {}, {}},

    {Source::Person, Kind::Action, person_actions::kOpenStatus, Part::Status, View::StatusTab,
     {{Source::Haoma, wire::kSystemInfo}}, {}},
    {Source::Person, Kind::Action, person_actions::kResetTor, Part::Status, View::StatusLight | View::StatusTab,
     {{Source::Keeper, keeper::kResetTor}}, {}},
    {Source::Person, Kind::Action, person_actions::kExportLogs, Part::Status, View::StatusTab,
     {{Source::Keeper, keeper::kExportLogs}}, {}},
    {Source::Person, Kind::Action, person_actions::kSnoozeNotices, Part::Status, View::StatusTab,
     {{Source::Keeper, keeper::kWriteNoticeSnooze}}, {}},
    {Source::Person, Kind::Action, person_actions::kSendFile, Part::Timeline | Part::Files, View::Timeline,
     {{Source::Haoma, wire::kSendFile}}, {}},
    {Source::Person, Kind::Action, person_actions::kViewFiles, Part::Files, View::Timeline,
     {{Source::Haoma, wire::kListFiles}}, {}},
    {Source::Person, Kind::Action, person_actions::kSaveFile, {}, {}, {{Source::Haoma, wire::kSaveFile}}, {}},
    {Source::Person, Kind::Action, person_actions::kOpenFile, {}, {}, {{Source::Haoma, wire::kOpenFile}}, {}},
    {Source::Person, Kind::Action, person_actions::kRetryDownload, {}, {}, {{Source::Haoma, wire::kRetryFiles}}, {}},
    {Source::Person, Kind::Action, person_actions::kCancelOpen, Part::Files, {},
     {{Source::Haoma, wire::kWipeOpenTransient}}, {}},
    {Source::Person, Kind::Action, person_actions::kTimelineInView, Part::Files, {},
     {{Source::Haoma, wire::kImageStream}}, {}},
    {Source::Person, Kind::Action, person_actions::kViewImage, Part::Files, View::Timeline,
     {{Source::Haoma, wire::kImageStream}}, {}},
    {Source::Person, Kind::Action, person_actions::kCloseImage, Part::Files, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kCopyImage, Part::Files, {},
     {{Source::Haoma, wire::kImageStream}}, {}},

    {Source::Person, Kind::Action, person_actions::kBackup, {}, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kRestoreBackup, {}, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kCall, Part::Calls, {}, {{Source::Haoma, wire::kStartCall}}, {}},
    {Source::Person, Kind::Action, person_actions::kAnswer, {}, {}, {{Source::Haoma, wire::kRespondCall}}, {}},
    {Source::Person, Kind::Action, person_actions::kDecline, {}, {}, {{Source::Haoma, wire::kRespondCall}}, {}},
    {Source::Person, Kind::Action, person_actions::kHangUp, {}, {}, {{Source::Haoma, wire::kRespondCall}}, {}},
    {Source::Person, Kind::Action, person_actions::kMute, {}, {}, {{Source::Haoma, wire::kCallControl}}, {}},
    {Source::Person, Kind::Action, person_actions::kCamera, {}, {}, {{Source::Haoma, wire::kCallControl}}, {}},
    {Source::Person, Kind::Action, person_actions::kRoute, Part::Calls, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kAudioVolume, Part::Calls, {}, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSoundLevels, Part::Calls, View::Timeline, {}, {}},
    {Source::Person, Kind::Action, person_actions::kSilence, Part::Calls, View::Timeline, {}, {}},

    {Source::Disk, Kind::Request, disk::kScan, {}, {}, {{Source::Disk, disk::kScan}}, {}},
    {Source::Disk, Kind::Reply, disk::kScan, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kCreateNote, {}, {}, {{Source::Disk, disk::kCreateNote}}, {}},
    {Source::Disk, Kind::Reply, disk::kCreateNote, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kCreateFolder, {}, {}, {{Source::Disk, disk::kCreateFolder}}, {}},
    {Source::Disk, Kind::Reply, disk::kCreateFolder, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kOpenNote, {}, {}, {{Source::Disk, disk::kOpenNote}}, {}},
    {Source::Disk, Kind::Reply, disk::kOpenNote, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kReadNote, {}, {}, {{Source::Disk, disk::kReadNote}}, {}},
    {Source::Disk, Kind::Reply, disk::kReadNote, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kSearchNotes, {}, {}, {{Source::Disk, disk::kSearchNotes}}, {}},
    {Source::Disk, Kind::Reply, disk::kSearchNotes, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kRenameFolder, {}, {}, {{Source::Disk, disk::kRenameFolder}}, {}},
    {Source::Disk, Kind::Reply, disk::kRenameFolder, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kSortFolder, {}, {}, {{Source::Disk, disk::kSortFolder}}, {}},
    {Source::Disk, Kind::Reply, disk::kSortFolder, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kMove, {}, {}, {{Source::Disk, disk::kMove}}, {}},
    {Source::Disk, Kind::Reply, disk::kMove, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kTrash, {}, {}, {{Source::Disk, disk::kTrash}}, {}},
    {Source::Disk, Kind::Reply, disk::kTrash, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kRestore, {}, {}, {{Source::Disk, disk::kRestore}}, {}},
    {Source::Disk, Kind::Reply, disk::kRestore, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kDeleteForever, {}, {}, {{Source::Disk, disk::kDeleteForever}}, {}},
    {Source::Disk, Kind::Reply, disk::kDeleteForever, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kEmptyTrash, {}, {}, {{Source::Disk, disk::kEmptyTrash}}, {}},
    {Source::Disk, Kind::Reply, disk::kEmptyTrash, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kDuplicate, {}, {}, {{Source::Disk, disk::kDuplicate}}, {}},
    {Source::Disk, Kind::Reply, disk::kDuplicate, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kDiscardDraft, {}, {}, {{Source::Disk, disk::kDiscardDraft}}, {}},
    {Source::Disk, Kind::Reply, disk::kDiscardDraft, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kDeleteNew, {}, {}, {{Source::Disk, disk::kDeleteNew}}, {}},
    {Source::Disk, Kind::Reply, disk::kDeleteNew, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kSaveNote, {}, {}, {{Source::Disk, disk::kSaveNote}}, {}},
    {Source::Disk, Kind::Reply, disk::kSaveNote, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kWriteDraft, {}, {}, {{Source::Disk, disk::kWriteDraft}}, {}},
    {Source::Disk, Kind::Reply, disk::kWriteDraft, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kWriteBack, {}, {}, {{Source::Disk, disk::kWriteBack}}, {}},
    {Source::Disk, Kind::Reply, disk::kWriteBack, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kAttachFile, {}, {}, {{Source::Disk, disk::kAttachFile}}, {}},
    {Source::Disk, Kind::Reply, disk::kAttachFile, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Request, disk::kFindAttachment, {}, {}, {{Source::Disk, disk::kFindAttachment}}, {}},
    {Source::Disk, Kind::Reply, disk::kFindAttachment, Part::CoverNotes, View::Cover, {}, {}},
    {Source::Disk, Kind::Reply, disk::kErrorReply, Part::CoverNotes, View::Cover, {}, {}},
});

struct NameOrder {
    constexpr bool operator()(const Row& a, const Row& b) const {
        if (a.source != b.source) {
            return a.source < b.source;
        }
        return a.name < b.name;
    }
};

struct RowOrder {
    constexpr bool operator()(const Row& a, const Row& b) const {
        if (a.source != b.source || a.name != b.name) {
            return NameOrder{}(a, b);
        }
        return a.kind < b.kind;
    }
};

inline constexpr auto kRowOf = [](const Row* row) -> const Row& { return *row; };

template <std::size_t N>
struct Index {
    std::span<const Row, N> rows;
    std::array<const Row*, N> sorted;
};

template <std::size_t N>
constexpr Index<N> MakeIndex(const std::array<Row, N>& rows) {
    std::array<const Row*, N> sorted{};
    std::ranges::transform(rows, sorted.begin(), [](const Row& row) { return &row; });
    std::ranges::sort(sorted, RowOrder{}, kRowOf);
    return Index<N>{std::span<const Row, N>(rows), sorted};
}

constexpr Row Key(Source source, Kind kind, std::string_view name) {
    return Row{source, kind, name, {}, {}, {}, {}};
}

template <std::size_t N>
constexpr bool HasRow(const Index<N>& index, Source source, Kind kind, std::string_view name) {
    return std::ranges::binary_search(index.sorted, Key(source, kind, name), RowOrder{}, kRowOf);
}

template <std::size_t N>
constexpr std::optional<std::size_t> PlaceOf(const Index<N>& index, Source source, Kind kind,
                                             std::string_view name) {
    const Row key = Key(source, kind, name);
    const auto found = std::ranges::lower_bound(index.sorted, key, RowOrder{}, kRowOf);
    if (found == index.sorted.end() || RowOrder{}(key, **found)) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(*found - index.rows.data());
}

struct FrameKinds {
    bool taken = false;   
    bool sent = false;    
    bool unused = false;  
    [[nodiscard]] constexpr bool Any() const { return taken || sent || unused; }
};

template <std::size_t N>
constexpr FrameKinds KindsOfFrame(const Index<N>& index, std::string_view frame) {
    FrameKinds kinds;
    for (const Row* row : std::ranges::equal_range(
             index.sorted, Key(Source::Haoma, Kind::Push, frame), NameOrder{}, kRowOf)) {
        switch (row->kind) {
            case Kind::Push:
            case Kind::Reply:
                kinds.taken = true;
                break;
            case Kind::Request:
                kinds.sent = true;
                break;
            case Kind::Unused:
                kinds.unused = true;
                break;
            case Kind::Action:
                break;
        }
    }
    return kinds;
}

template <std::size_t N>
constexpr std::array<std::string_view, N> SortedNames(std::array<std::string_view, N> names) {
    std::ranges::sort(names);
    return names;
}

inline constexpr auto kFramesByName = [] {
    std::array<wire::FrameInfo, wire::kFrames.size()> frames = wire::kFrames;
    std::ranges::sort(frames, {}, &wire::FrameInfo::name);
    return frames;
}();
inline constexpr auto kKeeperVerbsSorted = SortedNames(keeper::kVerbs);
inline constexpr auto kKeeperEventsSorted = SortedNames(keeper::kEvents);
inline constexpr auto kSystemEventsSorted = SortedNames(system_events::kAll);
inline constexpr auto kPersonActionsSorted = SortedNames(person_actions::kAll);
inline constexpr auto kDiskRequestsSorted = SortedNames(disk::kRequests);

template <std::size_t N>
constexpr bool InSorted(const std::array<std::string_view, N>& sorted, std::string_view name) {
    return std::ranges::binary_search(sorted, name);
}

constexpr std::optional<wire::Direction> FrameDirection(std::string_view name) {
    const auto found = std::ranges::lower_bound(kFramesByName, name, {}, &wire::FrameInfo::name);
    if (found == kFramesByName.end() || found->name != name) {
        return std::nullopt;
    }
    return found->direction;
}

constexpr std::optional<Kind> LinkTarget(Kind kind) {
    switch (kind) {
        case Kind::Request:
            return Kind::Reply;
        case Kind::Reply:
            return Kind::Push;
        case Kind::Action:
            return Kind::Request;
        case Kind::Unused:
            return Kind::Unused;
        case Kind::Push:
            return std::nullopt;
    }
    return std::nullopt;
}

template <std::size_t N>
constexpr bool LinkedFromUnused(const Index<N>& index, std::string_view frame) {
    for (const Row& row : index.rows) {
        if (row.kind != Kind::Unused || row.source != Source::Haoma) {
            continue;
        }
        for (const Link& link : row.links.Items()) {
            if (link.source == Source::Haoma && link.name == frame) {
                return true;
            }
        }
    }
    return false;
}

template <std::size_t N, typename Report>
constexpr bool EveryFrameHasARow(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const wire::FrameInfo& frame : wire::kFrames) {
        if (!KindsOfFrame(index, frame.name).Any()) {
            report(frame.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool FrameRowsNameRealFrames(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const Row& row : index.rows) {
        if (row.source == Source::Haoma && !FrameDirection(row.name).has_value()) {
            report(row.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool FramesHaveTheRightKind(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const wire::FrameInfo& frame : wire::kFrames) {
        const FrameKinds kinds = KindsOfFrame(index, frame.name);
        bool fits = true;
        switch (frame.direction) {
            case wire::Direction::ToClient:
                fits = (kinds.taken ||
                        (kinds.unused && LinkedFromUnused(index, frame.name))) &&
                       !kinds.sent;
                break;
            case wire::Direction::ToServer:
                fits = (kinds.sent || kinds.unused) && !kinds.taken;
                break;
            case wire::Direction::Both:
                fits = kinds.taken || kinds.sent;
                break;
        }
        if (!fits) {
            report(frame.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool UnusedFramesStandAlone(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const wire::FrameInfo& frame : wire::kFrames) {
        const FrameKinds kinds = KindsOfFrame(index, frame.name);
        if (kinds.unused && (kinds.taken || kinds.sent)) {
            report(frame.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool SourcesFitKinds(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const Row& row : index.rows) {
        bool fits = true;
        switch (row.source) {
            case Source::Haoma:
                fits = row.kind != Kind::Action;
                break;
            case Source::Keeper:
                if (InSorted(kKeeperVerbsSorted, row.name)) {
                    fits = row.kind == Kind::Request || row.kind == Kind::Reply;
                } else if (InSorted(kKeeperEventsSorted, row.name)) {
                    fits = row.kind == Kind::Push;
                } else if (row.name == keeper::kErrorReply) {
                    fits = row.kind == Kind::Reply;
                }
                break;
            case Source::System:
            case Source::Person:
                fits = row.kind == Kind::Action;
                break;
            case Source::Disk:
                if (InSorted(kDiskRequestsSorted, row.name)) {
                    fits = row.kind == Kind::Request || row.kind == Kind::Reply;
                } else if (row.name == disk::kErrorReply) {
                    fits = row.kind == Kind::Reply;
                }
                break;
        }
        if (!fits) {
            report(row.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool NoDuplicateRows(const Index<N>& index, const Report& report) {
    bool ok = true;
    bool first = true;
    const Row* previous = nullptr;
    for (const Row* row : index.sorted) {
        if (!first && !RowOrder{}(*previous, *row)) {
            report(row->name);
            ok = false;
        }
        first = false;
        previous = row;
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool LinksNameRows(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const Row& row : index.rows) {
        bool fits = true;
        const std::optional<Kind> target = LinkTarget(row.kind);
        const bool sameSource = row.kind != Kind::Action;
        for (const Link& link : row.links.Items()) {
            if (!target.has_value() || (sameSource && link.source != row.source) ||
                !HasRow(index, link.source, *target, link.name)) {
                fits = false;
            }
        }
        const bool thenAllowed = row.kind == Kind::Push || row.kind == Kind::Reply;
        for (const Link& link : row.then.Items()) {
            if (!thenAllowed || !HasRow(index, link.source, Kind::Request, link.name)) {
                fits = false;
            }
        }
        if (!fits) {
            report(row.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool LinksFit(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const Row& row : index.rows) {
        if (row.links.Overflow() || row.then.Overflow()) {
            report(row.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool RepliesAreLinked(const Index<N>& index, const Report& report) {
    std::array<bool, N> linked{};
    for (const Row& request : index.rows) {
        if (request.kind != Kind::Request) {
            continue;
        }
        for (const Link& link : request.links.Items()) {
            const std::optional<std::size_t> place = PlaceOf(index, link.source, Kind::Reply, link.name);
            if (place.has_value()) {
                linked.at(*place) = true;
            }
        }
    }
    bool ok = true;
    std::size_t place = 0;
    for (const Row& reply : index.rows) {
        const bool isLinked = linked.at(place);
        ++place;
        if (reply.kind != Kind::Reply ||
            (reply.source == Source::Keeper && reply.name == keeper::kErrorReply) ||
            (reply.source == Source::Disk && reply.name == disk::kErrorReply) ||
            (reply.source == Source::Haoma && reply.name == wire::kError)) {
            continue;
        }
        if (!isLinked) {
            report(reply.name);
            ok = false;
        }
    }
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool NamedEventsHaveRows(const Index<N>& index, const Report& report) {
    bool ok = true;
    const auto expect = [&ok, &report, &index](Source source, Kind kind, std::string_view name) {
        if (!HasRow(index, source, kind, name)) {
            report(name);
            ok = false;
        }
    };
    for (const std::string_view verb : keeper::kVerbs) {
        expect(Source::Keeper, Kind::Request, verb);
        expect(Source::Keeper, Kind::Reply, verb);
    }
    for (const std::string_view event : keeper::kEvents) {
        expect(Source::Keeper, Kind::Push, event);
    }
    expect(Source::Keeper, Kind::Reply, keeper::kErrorReply);
    for (const std::string_view name : system_events::kAll) {
        expect(Source::System, Kind::Action, name);
    }
    for (const std::string_view name : person_actions::kAll) {
        expect(Source::Person, Kind::Action, name);
    }
    for (const std::string_view name : disk::kRequests) {
        expect(Source::Disk, Kind::Request, name);
        expect(Source::Disk, Kind::Reply, name);
    }
    expect(Source::Disk, Kind::Reply, disk::kErrorReply);
    return ok;
}

template <std::size_t N, typename Report>
constexpr bool RowsNameKnownEvents(const Index<N>& index, const Report& report) {
    bool ok = true;
    for (const Row& row : index.rows) {
        bool known = true;
        switch (row.source) {
            case Source::Haoma:
                break;
            case Source::Keeper:
                known = InSorted(kKeeperVerbsSorted, row.name) ||
                        InSorted(kKeeperEventsSorted, row.name) || row.name == keeper::kErrorReply;
                break;
            case Source::System:
                known = InSorted(kSystemEventsSorted, row.name);
                break;
            case Source::Person:
                known = InSorted(kPersonActionsSorted, row.name);
                break;
            case Source::Disk:
                known = InSorted(kDiskRequestsSorted, row.name) || row.name == disk::kErrorReply;
                break;
        }
        if (!known) {
            report(row.name);
            ok = false;
        }
    }
    return ok;
}

}  
