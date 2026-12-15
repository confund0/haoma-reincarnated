
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>

namespace haoma::desktop::theme {

enum class Role : std::uint8_t {
    BgBase,       
    BgBar,        
    BgBanner,     
    BgField,      
    BgHover,      
    Divider,      
    SelBg,        
    SelFg,        
    FgPrimary,    
    FgSecondary,  
    FgDim,        
    FgLink,       
    BtnPrimary,   
    FgOnPrimary,  
    COk,          
    CWarn,
    CAttention,
    CDanger,
    FgOnStatus,    
    FgTreeHint,    
    COkBg,
    CWarnBg,
    CDangerBg,
    COkObj,
    BgDiffAdd,
    BgDiffDel,
    CArmed,
    FgUnread,
    CPresenceArrowOn,
    CPresenceArrowOff,
    CPresenceAvailable,
    CPresenceAway,
    CPresenceBusy,
    BgBarSelected,
    BgBubbleIn,
    BgBubbleOut,
    BgBubbleFailed,
    FgOk,
    FgMirrored,
    FgBad,
    FgAccent,
    BgSend,
    BgRowOpen,
    FgHeading,
    FgLinkBubble,
    FgAttention,
    FgInherited,
    FgFresh,
    BgReplyChipIn,
    BgReplyChipOut,
    BgCallPill,
    FgCallPill,
    CCallRed,
    FgOnCallRed,
    FgCallMode,
    BgPopupRow,
    DividerPopupRow,
    FgCallPeer,
    FgCallAnswer,
    FgCallAccent,
    BgCallPopup,
    FgCallOk,
    FgCallWarn,
    FgCallBad,
    BgUnreadCount,
};

inline constexpr auto kRoles = std::to_array<Role>({
    Role::BgBase, Role::BgBar, Role::BgBanner, Role::BgField, Role::BgHover, Role::Divider, Role::SelBg,
    Role::SelFg, Role::FgPrimary, Role::FgSecondary, Role::FgDim, Role::FgLink, Role::BtnPrimary,
    Role::FgOnPrimary, Role::COk, Role::CWarn, Role::CAttention, Role::CDanger, Role::FgOnStatus,
    Role::FgTreeHint, Role::COkBg, Role::CWarnBg, Role::CDangerBg, Role::COkObj,
    Role::BgDiffAdd, Role::BgDiffDel, Role::CArmed, Role::FgUnread, Role::CPresenceArrowOn,
    Role::CPresenceArrowOff, Role::CPresenceAvailable, Role::CPresenceAway, Role::CPresenceBusy,
    Role::BgBarSelected, Role::BgBubbleIn, Role::BgBubbleOut, Role::BgBubbleFailed, Role::FgOk,
    Role::FgMirrored, Role::FgBad, Role::FgAccent, Role::BgSend, Role::BgRowOpen,
    Role::FgHeading, Role::FgLinkBubble, Role::FgAttention, Role::FgInherited, Role::FgFresh,
    Role::BgReplyChipIn, Role::BgReplyChipOut, Role::BgCallPill, Role::FgCallPill, Role::CCallRed,
    Role::FgOnCallRed, Role::FgCallMode, Role::BgPopupRow, Role::DividerPopupRow, Role::FgCallPeer,
    Role::FgCallAnswer, Role::FgCallAccent, Role::BgCallPopup, Role::FgCallOk, Role::FgCallWarn, Role::FgCallBad,
    Role::BgUnreadCount,
});
inline constexpr std::size_t kRoleCount = kRoles.size();

inline constexpr auto kRoleNames = std::to_array<std::string_view>({
    "bg_base", "bg_bar", "bg_banner", "bg_field", "bg_hover", "divider", "sel_bg",
    "sel_fg", "fg_primary", "fg_secondary", "fg_dim", "fg_link", "btn_primary",
    "fg_on_primary", "c_ok", "c_warn", "c_attention", "c_danger", "fg_on_status",
    "fg_tree_hint", "c_ok_bg", "c_warn_bg", "c_danger_bg", "c_ok_obj",
    "bg_diff_add", "bg_diff_del", "c_armed", "fg_unread", "c_presence_arrow_on",
    "c_presence_arrow_off", "c_presence_available", "c_presence_away", "c_presence_busy",
    "bg_bar_selected", "bg_bubble_in", "bg_bubble_out", "bg_bubble_failed", "fg_ok",
    "fg_mirrored", "fg_bad", "fg_accent", "bg_send", "bg_row_open",
    "fg_heading", "fg_link_bubble", "fg_attention", "fg_inherited", "fg_fresh",
    "bg_reply_chip_in", "bg_reply_chip_out", "bg_call_pill", "fg_call_pill", "c_call_red",
    "fg_on_call_red", "fg_call_mode", "bg_popup_row", "divider_popup_row", "fg_call_peer",
    "fg_call_answer", "fg_call_accent", "bg_call_popup", "fg_call_ok", "fg_call_warn", "fg_call_bad",
    "bg_unread_count",
});
static_assert(kRoleNames.size() == kRoleCount);

constexpr std::string_view RoleName(Role role) { return kRoleNames.at(static_cast<std::size_t>(role)); }

constexpr bool RolesInOrder() {
    for (std::size_t i = 0; i < kRoleCount; ++i) {
        if (static_cast<std::size_t>(kRoles.at(i)) != i) {
            return false;
        }
    }
    return true;
}
static_assert(RolesInOrder(), "kRoles must list Role in its order");

inline constexpr auto kTextPairs = std::to_array<std::pair<Role, Role>>({
    {Role::FgPrimary, Role::BgBase},     {Role::FgPrimary, Role::BgBar},     {Role::FgPrimary, Role::BgBanner},
    {Role::FgPrimary, Role::BgField},    {Role::FgPrimary, Role::BgHover},   {Role::FgSecondary, Role::BgBase},
    {Role::FgSecondary, Role::BgBar},    {Role::FgSecondary, Role::BgField}, {Role::FgDim, Role::BgBase},
    {Role::FgDim, Role::BgBar},          {Role::FgDim, Role::BgField},       {Role::FgLink, Role::BgBase},
    {Role::FgLink, Role::BgField},       {Role::SelFg, Role::SelBg},         {Role::FgOnPrimary, Role::BtnPrimary},
    {Role::FgOnStatus, Role::COk},       {Role::FgOnStatus, Role::CWarn},    {Role::FgOnStatus, Role::CAttention},
    {Role::FgOnStatus, Role::CDanger},   {Role::FgTreeHint, Role::BgBar},
    {Role::FgPrimary, Role::COkBg},     {Role::FgPrimary, Role::CWarnBg},    {Role::FgPrimary, Role::CDangerBg},
    {Role::FgPrimary, Role::BgDiffAdd}, {Role::FgPrimary, Role::BgDiffDel},
    {Role::FgSecondary, Role::BgHover}, {Role::FgUnread, Role::BgBar}, {Role::FgUnread, Role::BgHover},
    {Role::CPresenceAvailable, Role::BgBar}, {Role::CPresenceAvailable, Role::BgHover},
    {Role::CPresenceAway, Role::BgBar}, {Role::CPresenceAway, Role::BgHover},
    {Role::CPresenceBusy, Role::BgBar}, {Role::CPresenceBusy, Role::BgHover},
    {Role::BgBase, Role::FgUnread},
    {Role::FgPrimary, Role::BgRowOpen}, {Role::FgSecondary, Role::BgRowOpen}, {Role::FgUnread, Role::BgRowOpen},
    {Role::CPresenceAvailable, Role::BgRowOpen}, {Role::CPresenceAway, Role::BgRowOpen},
    {Role::CPresenceBusy, Role::BgRowOpen},
    {Role::FgPrimary, Role::BgBubbleIn}, {Role::FgPrimary, Role::BgBubbleOut}, {Role::FgPrimary, Role::BgBubbleFailed},
    {Role::FgSecondary, Role::BgBubbleIn}, {Role::FgSecondary, Role::BgBubbleOut},
    {Role::FgSecondary, Role::BgBubbleFailed}, {Role::FgAccent, Role::BgBubbleIn}, {Role::FgAccent, Role::BgBubbleOut},
    {Role::FgBad, Role::BgBubbleIn}, {Role::FgBad, Role::BgBubbleOut}, {Role::FgBad, Role::BgBubbleFailed},
    {Role::FgDim, Role::BgBase}, {Role::FgOk, Role::BgBase}, {Role::FgMirrored, Role::BgBase},
    {Role::FgBad, Role::BgBase}, {Role::FgAccent, Role::BgBase},
    {Role::FgHeading, Role::BgBase},
    {Role::FgLinkBubble, Role::BgBubbleIn}, {Role::FgLinkBubble, Role::BgBubbleOut},
    {Role::FgPrimary, Role::BgBarSelected},
    {Role::FgAttention, Role::BgBase}, {Role::FgAttention, Role::BgHover},
    {Role::CPresenceAvailable, Role::BgBase}, {Role::CPresenceAway, Role::BgBase},
    {Role::CPresenceBusy, Role::BgBase}, {Role::FgDim, Role::BgHover}, {Role::FgLink, Role::BgHover},
    {Role::FgInherited, Role::BgBase},
    {Role::FgFresh, Role::BgBase}, {Role::FgFresh, Role::BgHover},
    {Role::FgSecondary, Role::BgReplyChipIn}, {Role::FgSecondary, Role::BgReplyChipOut},
    {Role::FgDim, Role::BgPopupRow}, {Role::FgPrimary, Role::BgCallPopup}, {Role::FgSecondary, Role::BgCallPopup},
    {Role::FgSecondary, Role::BgBubbleIn},
});

inline constexpr double kMinTextContrast = 4.5;

inline constexpr auto kMarkPairs = std::to_array<std::pair<Role, Role>>({
    {Role::CPresenceArrowOn, Role::BgBar},
    {Role::CPresenceArrowOn, Role::BgHover},
    {Role::CPresenceArrowOff, Role::BgBar},
    {Role::CPresenceArrowOff, Role::BgHover},
    {Role::FgDim, Role::BgBar},
    {Role::FgDim, Role::BgHover},
    {Role::CPresenceArrowOn, Role::BgRowOpen},
    {Role::CPresenceArrowOff, Role::BgRowOpen},
    {Role::FgDim, Role::BgRowOpen},
    {Role::FgPrimary, Role::BgBarSelected},
    {Role::FgPrimary, Role::BgHover},
    {Role::FgSecondary, Role::BgBubbleOut},
    {Role::FgOk, Role::BgBubbleOut},
    {Role::FgMirrored, Role::BgBubbleOut},
    {Role::FgBad, Role::BgBubbleOut},
    {Role::FgPrimary, Role::BgBubbleIn},
    {Role::FgOnStatus, Role::CAttention},
    {Role::FgSecondary, Role::BgBubbleIn},
    {Role::FgSecondary, Role::Divider},
    {Role::FgSecondary, Role::BgBase},
    {Role::FgOnStatus, Role::BgSend},
    {Role::FgAccent, Role::BgBubbleIn},
    {Role::FgAccent, Role::BgHover},
    {Role::FgSecondary, Role::BgHover},
    {Role::BgSend, Role::BgBubbleIn},
    {Role::FgAccent, Role::BgReplyChipIn},
    {Role::FgAccent, Role::BgReplyChipOut},
    {Role::FgOnCallRed, Role::CCallRed},
    {Role::FgCallMode, Role::BgPopupRow},
});

inline constexpr double kMinMarkContrast = 3.0;

}  
