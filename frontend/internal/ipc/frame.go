package ipc

import (
	"encoding/json"
	"fmt"
)

type FrameType string

const (
	FrameHello FrameType = "hello" //haoma:dir to-server

	FrameWelcome FrameType = "system.welcome" //haoma:dir to-client

	FramePing FrameType = "ping" //haoma:dir both

	FramePong FrameType = "pong" //haoma:dir both

	FrameError FrameType = "system.error" //haoma:dir to-client

	FrameStatusEvent FrameType = "status_event" //haoma:dir to-client

	FrameInboxEntry FrameType = "inbox_entry" //haoma:dir to-client

	FrameInviteCreate FrameType = "invite_create" //haoma:dir to-server

	FrameInviteCreated FrameType = "invite_created" //haoma:dir to-client

	FrameInviteAccept FrameType = "invite_accept" //haoma:dir to-server

	FrameInviteAccepted FrameType = "invite_accepted" //haoma:dir to-client

	FrameSendText FrameType = "send_text" //haoma:dir to-server

	FrameTextSent FrameType = "text_sent" //haoma:dir to-client

	FrameSendEdit FrameType = "send_edit" //haoma:dir to-server

	FrameEditSent FrameType = "edit_sent" //haoma:dir to-client

	FrameSendDelete FrameType = "send_delete" //haoma:dir to-server

	FrameDeleteSent FrameType = "delete_sent" //haoma:dir to-client

	FrameSendReaction FrameType = "send_reaction" //haoma:dir to-server

	FrameReactionSent FrameType = "reaction_sent" //haoma:dir to-client

	FrameReadSent FrameType = "msg.read-receipt-sent" //haoma:dir to-client

	FrameTimelineEvent FrameType = "msg.timeline-event" //haoma:dir to-client

	FrameDeliveryStatus FrameType = "delivery.state-changed" //haoma:dir to-client

	FrameTorInfo FrameType = "tor_info" //haoma:dir to-server

	FrameTorInfoResponse FrameType = "tor_info_response" //haoma:dir to-client

	FrameSystemInfo FrameType = "system_info" //haoma:dir to-server

	FrameSystemInfoResponse FrameType = "system_info_response" //haoma:dir to-client

	FrameListPeers FrameType = "list_peers" //haoma:dir to-server

	FramePeersListed FrameType = "peers_listed" //haoma:dir to-client

	FrameListTimeline FrameType = "list_timeline" //haoma:dir to-server

	FrameTimelinePage FrameType = "timeline_page" //haoma:dir to-client

	FrameSetAlias FrameType = "set_alias" //haoma:dir to-server

	FrameAliasUpdated FrameType = "alias_updated" //haoma:dir to-client

	FrameSetPeerVerified FrameType = "set_peer_verified" //haoma:dir to-server

	FramePeerVerified FrameType = "peer_verified" //haoma:dir to-client

	FramePeerUpdated FrameType = "peer.updated" //haoma:dir to-client

	FrameChatUpdated FrameType = "chat.updated" //haoma:dir to-client

	FramePeerDeleted FrameType = "peer.deleted" //haoma:dir to-client

	FrameChatCleared FrameType = "chat.cleared" //haoma:dir to-client

	FrameChatDeleted FrameType = "chat.deleted" //haoma:dir to-client

	FrameChatActivityChanged FrameType = "chat.activity-changed" //haoma:dir to-client

	FrameChatUnreadChanged FrameType = "chat.unread-changed" //haoma:dir to-client

	FrameEnsureChat FrameType = "ensure_chat" //haoma:dir to-server

	FrameChatEnsured FrameType = "chat_ensured" //haoma:dir to-client

	FramePeerAction FrameType = "peer_action" //haoma:dir to-server

	FramePeerActionApplied FrameType = "peer_action_applied" //haoma:dir to-client

	FrameInspectEvent FrameType = "inspect_event" //haoma:dir to-server

	FrameEventInspected FrameType = "event_inspected" //haoma:dir to-client

	FrameGetPeerFingerprint FrameType = "get_peer_fingerprint" //haoma:dir to-server

	FramePeerFingerprint FrameType = "peer_fingerprint" //haoma:dir to-client

	FrameGetChatSettings FrameType = "get_chat_settings" //haoma:dir to-server

	FrameChatSettings FrameType = "chat.settings-changed" //haoma:dir to-client

	FrameSetChatSettings FrameType = "set_chat_settings" //haoma:dir to-server

	FrameMarkRead FrameType = "mark_read" //haoma:dir to-server

	FrameMarkedRead FrameType = "marked_read" //haoma:dir to-client

	FrameClientFocus FrameType = "client_focus" //haoma:dir to-server

	FrameTimelineEventDeleted FrameType = "msg.deleted" //haoma:dir to-client

	FrameListChats FrameType = "list_chats" //haoma:dir to-server

	FrameChatsListed FrameType = "chats_listed" //haoma:dir to-client

	FrameChatAction        FrameType = "chat_action"         //haoma:dir to-server
	FrameChatActionApplied FrameType = "chat_action_applied" //haoma:dir to-client

	FrameBackendStatus FrameType = "backend_status" //haoma:dir to-client

	FrameInviteDHT FrameType = "invite_dht" //haoma:dir to-server

	FrameInvitedDHT FrameType = "invited_dht" //haoma:dir to-client

	FrameAcceptDHT FrameType = "accept_dht" //haoma:dir to-server

	FrameAcceptedDHT FrameType = "pair.dht-accepted" //haoma:dir to-client

	FrameCancelDHT FrameType = "cancel_dht" //haoma:dir to-server

	FrameCancelledDHT FrameType = "cancelled_dht" //haoma:dir to-client

	FramePairOnionInvite FrameType = "pair_onion_invite" //haoma:dir to-server

	FramePairOnionStarted FrameType = "pair_onion_started" //haoma:dir to-client

	FramePairOnionProbe FrameType = "pair.onion-probe" //haoma:dir to-client

	FramePairOnionCompleted FrameType = "pair.onion-completed" //haoma:dir to-client

	FramePairOnionFailed FrameType = "pair.onion-failed" //haoma:dir to-client

	FramePairOnionAccept FrameType = "pair_onion_accept" //haoma:dir to-server

	FramePairOnionAccepted FrameType = "pair_onion_accepted" //haoma:dir to-client

	FramePairOnionCancel FrameType = "pair_onion_cancel" //haoma:dir to-server

	FramePairOnionCancelled FrameType = "pair_onion_cancelled" //haoma:dir to-client

	FrameDeviceLinkOffer FrameType = "devicelink_offer" //haoma:dir to-server

	FrameDeviceLinkStarted FrameType = "devicelink_started" //haoma:dir to-client

	FrameDeviceLinkProbe FrameType = "devicelink.probe" //haoma:dir to-client

	FrameDeviceLinkAccept FrameType = "devicelink_accept" //haoma:dir to-server

	FrameDeviceLinkAccepted FrameType = "devicelink_accepted" //haoma:dir to-client

	FrameDeviceLinkCompleted FrameType = "devicelink.completed" //haoma:dir to-client

	FrameDeviceLinkFailed FrameType = "devicelink.failed" //haoma:dir to-client

	FrameDeviceLinkCancel FrameType = "devicelink_cancel" //haoma:dir to-server

	FrameDeviceLinkCancelled FrameType = "devicelink_cancelled" //haoma:dir to-client

	FrameDeviceLinksList FrameType = "devicelinks_list" //haoma:dir to-server

	FrameDeviceLinksListed FrameType = "devicelinks_listed" //haoma:dir to-client

	FrameGetDestroyPIN FrameType = "get_destroy_pin" //haoma:dir to-server

	FrameDestroyPINListed FrameType = "destroy_pin_listed" //haoma:dir to-client

	FrameSetDestroyPIN FrameType = "set_destroy_pin" //haoma:dir to-server

	FrameDestroyPINSet FrameType = "destroy_pin_set" //haoma:dir to-client

	FrameVerifyDestroyPIN FrameType = "verify_destroy_pin" //haoma:dir to-server

	FrameDestroyPINVerified FrameType = "destroy_pin_verified" //haoma:dir to-client

	FrameUnlinkDevice FrameType = "unlink_device" //haoma:dir to-server

	FrameDeviceUnlinked FrameType = "device_unlinked" //haoma:dir to-client

	FrameWipeDevice FrameType = "wipe_device" //haoma:dir to-server

	FrameDeviceWiping FrameType = "device_wiping" //haoma:dir to-client

	FrameStopDestroyWaiting    FrameType = "stop_destroy_waiting"    //haoma:dir to-server
	FrameDestroyWaitingStopped FrameType = "destroy_waiting_stopped" //haoma:dir to-client

	FrameDeviceSync FrameType = "devicesync" //haoma:dir to-server

	FrameDeviceSyncSent FrameType = "devicesync_sent" //haoma:dir to-client

	FrameDeviceSyncFinished FrameType = "devicesync.finished" //haoma:dir to-client

	FrameInvitationOffer FrameType = "invitation_offer" //haoma:dir to-server

	FrameInvitationOffered FrameType = "invitation_offered" //haoma:dir to-client

	FrameInvitationAccept FrameType = "invitation_accept" //haoma:dir to-server

	FrameInvitationAccepted FrameType = "invitation_accepted" //haoma:dir to-client

	FrameInvitationsList FrameType = "invitations_list" //haoma:dir to-server

	FrameInvitationsListed FrameType = "invitations_listed" //haoma:dir to-client

	FrameListInheritedContacts FrameType = "list_inherited_contacts" //haoma:dir to-server

	FrameInheritedContactsListed FrameType = "inherited_contacts_listed" //haoma:dir to-client

	FrameInheritedContactsChanged FrameType = "inherited_contacts.changed" //haoma:dir to-client

	FrameSetPresenceOverride FrameType = "set_presence_override" //haoma:dir to-server

	FramePushPresence FrameType = "push_presence" //haoma:dir to-server

	FramePresenceChanged FrameType = "presence_changed" //haoma:dir to-client

	FrameChatPresenceChanged FrameType = "chat_presence_changed" //haoma:dir to-client

	FramePeerLastSeenChanged FrameType = "peer.last-seen-changed" //haoma:dir to-client

	FrameSetNick FrameType = "set_nick" //haoma:dir to-server

	FrameNick FrameType = "system.self-nick-changed" //haoma:dir to-client

	FrameSetChatFontScale FrameType = "set_chat_font_scale" //haoma:dir to-server

	FrameChatFontScale FrameType = "system.chat-font-scale-changed" //haoma:dir to-client

	FrameSetChatDefaults FrameType = "set_chat_defaults" //haoma:dir to-server

	FrameChatDefaultsChanged FrameType = "system.chat-defaults-changed" //haoma:dir to-client

	FramePeerPaired FrameType = "pair.completed" //haoma:dir to-client

	FrameSubscribe FrameType = "subscribe" //haoma:dir to-server

	FrameSubscribed FrameType = "subscribed" //haoma:dir to-client

	FrameSetTorPassword FrameType = "set_tor_password" //haoma:dir to-server

	FrameTorPasswordAccepted FrameType = "tor_password_accepted" //haoma:dir to-client

	FrameGetSettings FrameType = "get_settings" //haoma:dir to-server

	FrameSettingsListed FrameType = "settings_listed" //haoma:dir to-client

	FrameSyncSettings FrameType = "sync_settings" //haoma:dir to-server

	FrameSettingsChanged FrameType = "system.settings-changed" //haoma:dir to-client

	FrameClientLockState FrameType = "client_lock_state" //haoma:dir to-server

	FrameNotificationEmitted FrameType = "system.notification-emitted" //haoma:dir to-client

	FrameDestroyAttemptsSeen FrameType = "destroy_attempts_seen" //haoma:dir to-client

	FrameDestroyDevice FrameType = "destroy_device" //haoma:dir to-client

	FrameFileProgress FrameType = "msg.file-progress" //haoma:dir to-client

	FrameSendFile FrameType = "send_file" //haoma:dir to-server

	FrameFileSent FrameType = "file_sent" //haoma:dir to-client

	FrameListFiles FrameType = "list_files" //haoma:dir to-server

	FrameFilesList FrameType = "files_list" //haoma:dir to-client

	FrameSaveFile FrameType = "save_file" //haoma:dir to-server

	FrameFileSaved FrameType = "file_saved" //haoma:dir to-client

	FrameOpenFile FrameType = "open_file" //haoma:dir to-server

	FrameFileOpenReady FrameType = "file_open_ready" //haoma:dir to-client

	FrameImageStream FrameType = "image_stream" //haoma:dir to-server

	FrameImageStreamReady FrameType = "image_stream_ready" //haoma:dir to-client

	FrameWipeOpenTransient FrameType = "wipe_open_transient" //haoma:dir to-server

	FrameOpenTransientWiped FrameType = "open_transient_wiped" //haoma:dir to-client

	FrameRetryFiles FrameType = "retry_files" //haoma:dir to-server

	FrameRetryFilesResponse FrameType = "retry_files_result" //haoma:dir to-client

	FrameStartCall FrameType = "start_call" //haoma:dir to-server

	FrameCallStarted FrameType = "call_started" //haoma:dir to-client

	FrameRespondCall FrameType = "respond_call" //haoma:dir to-server

	FrameCallResponded FrameType = "call_responded" //haoma:dir to-client

	FrameCallStateChanged FrameType = "call.state-changed" //haoma:dir to-client

	FrameCallStreamEvent FrameType = "call.stream-event" //haoma:dir to-client

	FrameCallStreamRawTransport FrameType = "call.stream-raw-transport" //haoma:dir to-client

	FrameCallClockSample FrameType = "call.clock-sample" //haoma:dir to-client

	FrameCallControl FrameType = "call_control" //haoma:dir to-server

	FrameCallControlled FrameType = "call_controlled" //haoma:dir to-client

	FrameNewCircuitForPeer FrameType = "new_circuit_for_peer" //haoma:dir to-server

	FrameNewCircuitClosed FrameType = "new_circuit_closed" //haoma:dir to-client

	FramePeerSelfProbe FrameType = "peer_self_probe" //haoma:dir to-server

	FramePeerSelfProbed FrameType = "peer_self_probed" //haoma:dir to-client

	FramePeerSelfReachChanged FrameType = "peer.self-reach-changed" //haoma:dir to-client

	FrameExternalProbeBurst FrameType = "external_probe_burst" //haoma:dir to-server

	FrameExternalProbeAccepted FrameType = "external_probe_accepted" //haoma:dir to-client

	FrameExternalReachChanged FrameType = "health.external-reach-changed" //haoma:dir to-client

	FrameNetworkChanged FrameType = "network_changed" //haoma:dir to-server

	FrameNetworkChangeHandled FrameType = "network_change_handled" //haoma:dir to-client

	FrameRotateBegin FrameType = "rotate_begin" //haoma:dir to-server

	FrameRotateBegun FrameType = "rotate_begun" //haoma:dir to-client

	FrameRotateUserAccept FrameType = "rotate_user_accept" //haoma:dir to-server

	FrameRotateUserDecline FrameType = "rotate_user_decline" //haoma:dir to-server

	FrameRotateRequested FrameType = "rotate.requested" //haoma:dir to-client

	FrameRotateLifecycle FrameType = "rotate.lifecycle" //haoma:dir to-client

	FrameChatSearch FrameType = "chat_search" //haoma:dir to-server

	FrameChatSearched FrameType = "chat_searched" //haoma:dir to-client
)

type Frame struct {
	Type    FrameType       `json:"type"`
	ID      string          `json:"id,omitempty"`
	Payload json.RawMessage `json:"payload,omitempty"`
}

func Decode(b []byte) (Frame, error) {
	var f Frame
	if err := json.Unmarshal(b, &f); err != nil {
		return Frame{}, fmt.Errorf("ipc: decode frame: %w", err)
	}
	if f.Type == "" {
		return Frame{}, fmt.Errorf("ipc: frame missing type")
	}
	return f, nil
}

func Encode(f Frame) ([]byte, error) {
	if f.Type == "" {
		return nil, fmt.Errorf("ipc: encode frame: missing type")
	}
	b, err := json.Marshal(f)
	if err != nil {
		return nil, fmt.Errorf("ipc: encode frame: %w", err)
	}
	return b, nil
}

func NewFrame(t FrameType, id string, v any) (Frame, error) {
	if v == nil {
		return Frame{Type: t, ID: id}, nil
	}
	b, err := json.Marshal(v)
	if err != nil {
		return Frame{}, fmt.Errorf("ipc: marshal payload for %s: %w", t, err)
	}
	return Frame{Type: t, ID: id, Payload: b}, nil
}

type HelloPayload struct {
	ClientName    string `json:"client_name"`
	ClientVersion string `json:"client_version,omitempty"`
}

type WelcomePayload struct {
	DaemonVersion     string  `json:"daemon_version"`
	ProtocolVersion   int     `json:"protocol_version"`
	SelfNick          string  `json:"self_nick,omitempty"`
	SelfNickIsDefault bool    `json:"self_nick_is_default,omitempty"`
	ChatFontScale     float64 `json:"chat_font_scale,omitempty"`

	DefaultRetentionSec uint64 `json:"default_retention_sec"`
	DefaultSendReceipts bool   `json:"default_send_receipts"`
}

const ProtocolVersion = 54

type ErrorPayload struct {
	Code    string `json:"code"`
	Message string `json:"message"`
}

const (
	ReasonNotReady    = "not_ready"
	ReasonBadRequest  = "bad_request"
	ReasonBackendDown = "backend_unavailable"
	ReasonBuildFailed = "build_failed"
	ReasonBadPayload  = "bad_payload"
	ReasonEncodeFrame = "encode_frame"

	ReasonDestroyNotNarrowed = "destroy_not_narrowed"

	ReasonUnknownContact = "unknown_contact"
	ReasonAlreadyPaired  = "already_paired"
	ReasonNoSibling      = "no_sibling"
	ReasonTagFailed      = "tag_failed"
	ReasonNotInherited   = "not_inherited"
	ReasonInviteFailed   = "invite_failed"
	ReasonRailSendFailed = "rail_send_failed"
	ReasonPersistFailed  = "persist_failed"
	ReasonKeyStashFailed = "key_stash_failed"

	ReasonOfferInProgress = "offer_in_progress"

	ReasonSelfCheckFailed = "self_check_failed"

	ReasonContactOffers = "contact_offers"

	ReasonInvitationFromContact = "invitation_from_contact"

	ReasonNothingOpen = "nothing_open"

	ReasonUnknownInvitation     = "unknown_invitation"
	ReasonInvitationNotLive     = "invitation_not_live"
	ReasonInvitationLapsed      = "invitation_lapsed"
	ReasonRendezvousRefused     = "rendezvous_refused"
	ReasonRendezvousUnreachable = "rendezvous_unreachable"
	ReasonFingerprintMismatch   = "fingerprint_mismatch"
	ReasonImportFailed          = "import_failed"
	ReasonStoreReadFailed       = "store_read_failed"
)

const ReasonNoAnswer = "no_answer"

var ClientMintedReasons = []string{ReasonNoAnswer}

var InvitationOfferReasons = []string{
	ReasonNotReady, ReasonBadRequest, ReasonBackendDown, ReasonBuildFailed, ReasonEncodeFrame,
	ReasonUnknownContact, ReasonAlreadyPaired, ReasonNoSibling, ReasonTagFailed,
	ReasonNotInherited, ReasonInviteFailed, ReasonRailSendFailed, ReasonPersistFailed,
	ReasonKeyStashFailed, ReasonOfferInProgress, ReasonSelfCheckFailed,
	ReasonContactOffers, ReasonInvitationFromContact, ReasonNothingOpen,
}

var InvitationAcceptReasons = []string{
	ReasonNotReady, ReasonBadRequest, ReasonBackendDown, ReasonBuildFailed,
	ReasonBadPayload, ReasonEncodeFrame,
	ReasonUnknownInvitation, ReasonInvitationNotLive, ReasonInvitationLapsed,
	ReasonRendezvousRefused, ReasonRendezvousUnreachable, ReasonFingerprintMismatch,
	ReasonImportFailed, ReasonStoreReadFailed,
}

var InvitationsListReasons = []string{
	ReasonStoreReadFailed, ReasonEncodeFrame,
}

type StatusEventPayload struct {
	Event   json.RawMessage `json:"event"`
	Actions json.RawMessage `json:"actions,omitempty"`
}

type InboxEntryPayload struct {
	ArrivalAt int64           `json:"arrival_at"`
	PeerID    string          `json:"peer_id"`
	Envelope  json.RawMessage `json:"envelope"`
}

type InviteCreateRequest struct {
	Nick string `json:"nick,omitempty"`
}

type InviteCreatedResponse struct {
	InviteJSON string `json:"invite_json"`
}

type InviteAcceptRequest struct {
	InviteJSON string `json:"invite_json"`
}

type InviteAcceptedResponse struct {
	PeerID              string `json:"peer_id"`
	Nick                string `json:"nick,omitempty"`
	IdentityFingerprint string `json:"identity_fingerprint"`
}

type SendTextRequest struct {
	PeerID       string `json:"peer_id"`
	Text         string `json:"text"`
	ReplyToMsgID string `json:"reply_to_msg_id,omitempty"`
}

type SendTextResponse struct {
	EnvelopeID string `json:"envelope_id"`
	MsgID      string `json:"msg_id"`
	SenderSeq  uint64 `json:"sender_seq"`
}

type SendFileRequest struct {
	PeerID    string `json:"peer_id"`
	Path      string `json:"path"`
	ImageMode string `json:"image_mode,omitempty"`
	Caption   string `json:"caption,omitempty"`
}

type SendFileResponse struct {
	EnvelopeID string `json:"envelope_id"`
	MsgID      string `json:"msg_id"`
	SenderSeq  uint64 `json:"sender_seq"`
	Name       string `json:"name"`
	Size       uint64 `json:"size"`
	Mime       string `json:"mime,omitempty"`
}

type SendEditRequest struct {
	PeerID      string `json:"peer_id"`
	TargetMsgID string `json:"target_msg_id"`
	Text        string `json:"text"`
}

type SendEditResponse struct {
	EnvelopeID  string `json:"envelope_id"`
	MsgID       string `json:"msg_id"`
	SenderSeq   uint64 `json:"sender_seq"`
	TargetMsgID string `json:"target_msg_id"`
}

type SendDeleteRequest struct {
	PeerID      string `json:"peer_id"`
	TargetMsgID string `json:"target_msg_id"`
}

type SendDeleteResponse struct {
	EnvelopeID  string `json:"envelope_id"`
	MsgID       string `json:"msg_id"`
	SenderSeq   uint64 `json:"sender_seq"`
	TargetMsgID string `json:"target_msg_id"`
}

type SendReactionRequest struct {
	PeerID      string `json:"peer_id"`
	TargetMsgID string `json:"target_msg_id"`
	Emoji       string `json:"emoji"`
}

type SendReactionResponse struct {
	EnvelopeID  string `json:"envelope_id"`
	MsgID       string `json:"msg_id"`
	SenderSeq   uint64 `json:"sender_seq"`
	TargetMsgID string `json:"target_msg_id"`
}

type ReadSentPayload struct {
	ChatID     string   `json:"chat_id"`
	EnvelopeID string   `json:"envelope_id"`
	MsgID      string   `json:"msg_id"`
	SenderSeq  uint64   `json:"sender_seq"`
	Targets    []string `json:"targets"`
}

type TimelineEventPayload struct {
	Event json.RawMessage `json:"event"`
}

type DeliveryStatusPayload struct {
	EnvelopeID string `json:"envelope_id"`
	State      string `json:"state"`
	At         int64  `json:"at"`
	Attempts   int    `json:"attempts"`
	LastError  string `json:"last_error,omitempty"`
}

type TorSlot struct {
	Slot      int    `json:"slot"`
	ServiceID string `json:"service_id"`
	URL       string `json:"url"`
}

type TorHealth struct {
	Bootstrap   int  `json:"bootstrap"`
	Ready       bool `json:"ready"`
	Unreachable bool `json:"unreachable"`
}

type TorInfoResponsePayload struct {
	Slots  []TorSlot `json:"slots"`
	Health TorHealth `json:"health"`
}

type SystemInfoComponent struct {
	Version   string `json:"version"`
	StartedAt string `json:"started_at"`
}

type SystemInfoResponsePayload struct {
	Haoma  SystemInfoComponent `json:"haoma"`
	Haomad SystemInfoComponent `json:"haomad"`
	Tor    SystemInfoComponent `json:"tor"`
}

type PeerEntry struct {
	ID            string `json:"id"`
	ChatID        string `json:"chat_id,omitempty"`
	Nick          string `json:"nick,omitempty"`
	Alias         string `json:"alias,omitempty"`
	Label         string `json:"label,omitempty"`
	LastActiveAt  int64  `json:"last_active_at,omitempty"`
	LastPassiveAt int64  `json:"last_passive_at,omitempty"`
	RetiredAt     int64  `json:"retired_at,omitempty"`
	Accepting     bool   `json:"accepting,omitempty"`
	Sending       bool   `json:"sending,omitempty"`
	Chatty        string `json:"chatty,omitempty"`
	Effective     string `json:"effective,omitempty"`

	Verified bool `json:"verified,omitempty"`
	Blocked  bool `json:"blocked,omitempty"`

	Sibling bool `json:"sibling,omitempty"`

	Fingerprint string `json:"fingerprint,omitempty"`

	Unreachable bool `json:"unreachable,omitempty"`
}

type PeersListedResponse struct {
	Peers []PeerEntry `json:"peers"`
}

type SetAliasRequest struct {
	PeerID string `json:"peer_id"`
	Alias  string `json:"alias"`
}

type AliasUpdatedResponse struct {
	Peer PeerEntry `json:"peer"`
}

type SetPeerVerifiedRequest struct {
	PeerID   string `json:"peer_id"`
	Verified bool   `json:"verified"`
}

type PeerVerifiedResponse struct {
	Peer PeerEntry `json:"peer"`
}

type PeerUpdatedPayload struct {
	Peer PeerEntry `json:"peer"`
}

type ChatUpdatedPayload struct {
	Chat ChatEntry `json:"chat"`
}

type PeerDeletedPayload struct {
	PeerID string `json:"peer_id"`
}

type ChatClearedPayload struct {
	ChatID       string `json:"chat_id"`
	DeletedCount int    `json:"deleted_count,omitempty"`
}

type ChatDeletedPayload struct {
	ChatID       string `json:"chat_id"`
	DeletedCount int    `json:"deleted_count,omitempty"`
}

type ChatActivityChangedPayload struct {
	ChatID         string `json:"chat_id"`
	LastActivityAt int64  `json:"last_activity_at"`
}

type ChatUnreadChangedPayload struct {
	ChatID      string `json:"chat_id"`
	UnreadCount uint32 `json:"unread_count"`
}

type EnsureChatRequest struct {
	PeerID string `json:"peer_id"`
}

type ChatEnsuredResponse struct {
	Peer PeerEntry `json:"peer"`
	Chat ChatEntry `json:"chat"`
}

type PeerAction string

const (
	PeerActionRetire PeerAction = "retire"
	PeerActionDelete PeerAction = "delete"
)

type PeerActionRequest struct {
	PeerID string     `json:"peer_id"`
	Action PeerAction `json:"action"`
}

type InspectEventRequest struct {
	MsgID string `json:"msg_id"`
}

type EventInspectedResponse struct {
	Event json.RawMessage `json:"event"`
}

type ChatSearchRequest struct {
	ChatID string `json:"chat_id"`
	Query  string `json:"query"`
}

type ChatSearchMatch struct {
	MsgID      string `json:"msg_id"`
	DisplayTs  int64  `json:"display_ts"`
	BodyOffset int    `json:"body_offset"`
}

type ChatSearchResponse struct {
	ChatID    string            `json:"chat_id"`
	Query     string            `json:"query"`
	Matches   []ChatSearchMatch `json:"matches"`
	Truncated bool              `json:"truncated,omitempty"`
}

type PeerActionAppliedResponse struct {
	Peer         PeerEntry  `json:"peer"`
	Action       PeerAction `json:"action"`
	DeletedCount int        `json:"deleted_count,omitempty"`
}

type ListTimelineRequest struct {
	PeerID          string `json:"peer_id"`
	Limit           int    `json:"limit,omitempty"`
	BeforeDisplayTs int64  `json:"before_display_ts,omitempty"`
}

type TimelinePageResponse struct {
	PeerID  string            `json:"peer_id"`
	Events  []json.RawMessage `json:"events"`
	HasMore bool              `json:"has_more"`
}

type InviteDHTRequest struct{}

type InvitedDHTResponse struct {
	GUID            string   `json:"guid"`
	IDWords         []string `json:"id_words"`
	PassphraseWords []string `json:"passphrase_words"`
	ExpiresAt       int64    `json:"expires_at"`
}

type AcceptDHTRequest struct {
	IDWords         []string `json:"id_words"`
	PassphraseWords []string `json:"passphrase_words"`
}

type AcceptedDHTResponse struct {
	PeerID              string `json:"peer_id"`
	Nick                string `json:"nick,omitempty"`
	IdentityFingerprint string `json:"identity_fingerprint"`
}

type CancelDHTRequest struct {
	GUID string `json:"guid"`
}

type PairOnionInviteRequest struct {
	Nick  string `json:"nick,omitempty"`
	Alias string `json:"alias,omitempty"`
}

type PairOnionStartedResponse struct {
	HandleID  string   `json:"handle_id"`
	Words     []string `json:"words"`
	ExpiresAt int64    `json:"expires_at"`
}

type PairOnionCompletedPush struct {
	HandleID            string `json:"handle_id"`
	PeerID              string `json:"peer_id"`
	Nick                string `json:"nick,omitempty"`
	IdentityFingerprint string `json:"identity_fingerprint"`
}

type PairOnionFailedPush struct {
	HandleID string `json:"handle_id"`
	Reason   string `json:"reason"`
	Detail   string `json:"detail,omitempty"`
}

type PairOnionAcceptRequest struct {
	Words []string `json:"words"`
	Nick  string   `json:"nick,omitempty"`
	Alias string   `json:"alias,omitempty"`
}

type PairOnionAcceptedResponse struct {
	PeerID              string `json:"peer_id"`
	Nick                string `json:"nick,omitempty"`
	IdentityFingerprint string `json:"identity_fingerprint"`
}

type PairOnionCancelRequest struct {
	HandleID string `json:"handle_id"`
}

type DeviceLinkOfferRequest struct{}

type DeviceLinkStartedResponse struct {
	HandleID  string   `json:"handle_id"`
	Words     []string `json:"words"`
	ExpiresAt int64    `json:"expires_at"`
}

type DeviceLinkProbePush struct {
	HandleID string `json:"handle_id"`
	Attempt  int    `json:"attempt"`
	Ready    bool   `json:"ready"`
	Error    string `json:"error,omitempty"`
	At       int64  `json:"at"`
}

type DeviceLinkAcceptRequest struct {
	Words []string `json:"words"`
}

type DeviceLinkAcceptedResponse struct {
	PeerID             string `json:"peer_id"`
	AdoptedFingerprint string `json:"adopted_fingerprint"`
	ContactsCleared    bool   `json:"contacts_cleared,omitempty"`
}

type DeviceLinkCompletedPush struct {
	HandleID string `json:"handle_id"`
	PeerID   string `json:"peer_id"`
}

type DeviceLinkFailedPush struct {
	HandleID string `json:"handle_id"`
	Reason   string `json:"reason"`
	Detail   string `json:"detail,omitempty"`
}

type DeviceLinkCancelRequest struct {
	HandleID string `json:"handle_id"`
}

type DeviceLinksListRequest struct{}

type DeviceLinkEntry struct {
	PeerID   string `json:"peer_id"`
	LinkedAt int64  `json:"linked_at"`
}

type DeviceLinksListedResponse struct {
	Devices []DeviceLinkEntry `json:"devices"`
}

type GetDestroyPINRequest struct{}

type DestroyPINSiblingEntry struct {
	PeerID     string `json:"peer_id"`
	SaltHeld   bool   `json:"salt_held"`
	ReceivedAt int64  `json:"received_at,omitempty"`
}

type DestroyPINListedResponse struct {
	Set      bool                     `json:"set"`
	SetAt    int64                    `json:"set_at,omitempty"`
	Siblings []DestroyPINSiblingEntry `json:"siblings"`

	Waiting *DestroyWaiting `json:"waiting,omitempty"`
}

type DestroyWaiting struct {
	PeerID    string `json:"peer_id"`
	Deadline  int64  `json:"deadline"`
	StartedAt int64  `json:"started_at,omitempty"`
}

type SetDestroyPINRequest struct {
	New string `json:"new"`
}

const (
	DestroyPINRefusedAlreadySet = "already_set"

	DestroyPINRefusedShape = "bad_pin_shape"

	DestroyPINRefusedWrong = "wrong_destroy_pin"

	DestroyPINRefusedNoSibling = "no_linked_device"
)

type DestroyPINSetResponse struct {
	Accepted   bool   `json:"accepted"`
	Reason     string `json:"reason,omitempty"`
	SaltPushed int    `json:"salt_pushed"`
	Siblings   int    `json:"siblings"`
}

type VerifyDestroyPINRequest struct {
	PeerID string `json:"peer_id"`
	PIN    string `json:"pin"`
}

const (
	DestroyPINVerifyNoSalt = "no_salt_for_sibling"

	DestroyPINVerifyUnknownSibling = "not_my_device"

	DestroyPINVerifyAnswerBad = "answer_did_not_check_out"
)

type DestroyPINVerifiedResponse struct {
	Answered bool   `json:"answered"`
	Verified bool   `json:"verified"`
	Reason   string `json:"reason,omitempty"`
}

type DeviceSyncRequest struct {
	Full bool `json:"full,omitempty"`
}

type DeviceSyncSentResponse struct {
	Siblings       int  `json:"siblings"`
	Full           bool `json:"full,omitempty"`
	AlreadyRunning bool `json:"already_running,omitempty"`
}

type DeviceSyncFinishedPush struct {
	Full            bool `json:"full,omitempty"`
	Siblings        int  `json:"siblings"`
	Answered        int  `json:"answered"`
	Unreachable     int  `json:"unreachable,omitempty"`
	RowsApplied     int  `json:"rows_applied"`
	SnapshotApplied int  `json:"snapshot_applied"`
	Held            int  `json:"held"`
	TimedOut        bool `json:"timed_out,omitempty"`
}

type InvitationOfferRequest struct {
	Fingerprint string `json:"fingerprint"`
	Force       bool   `json:"force,omitempty"`
	OpenOnly    bool   `json:"open_only,omitempty"`
}

type InvitationOfferedResponse struct {
	MsgID     string `json:"msg_id"`
	ExpiresAt int64  `json:"expires_at"`
	Siblings  int    `json:"siblings"`
}

type InvitationAcceptRequest struct {
	MsgID string `json:"msg_id"`
}

type InvitationAcceptedResponse struct {
	MsgID               string `json:"msg_id"`
	PeerID              string `json:"peer_id"`
	ChatID              string `json:"chat_id"`
	IdentityFingerprint string `json:"identity_fingerprint"`
}

type InvitationsListRequest struct{}

const (
	InvitationOfferedToMe = "in"

	InvitationOfferedByMe = "out"
)

type InvitationEntry struct {
	MsgID       string `json:"msg_id"`
	Label       string `json:"label,omitempty"`
	Direction   string `json:"direction"`
	ExpiresAt   int64  `json:"expires_at"`
	State       string `json:"state"`
	Fingerprint string `json:"fingerprint,omitempty"`
}

type InvitationsListedResponse struct {
	Invitations []InvitationEntry `json:"invitations"`
}

type InheritedContactEntry struct {
	Fingerprint string `json:"fingerprint"`
	Nick        string `json:"nick,omitempty"`
	Alias       string `json:"alias,omitempty"`
	Label       string `json:"label,omitempty"`
	Devices     int    `json:"devices,omitempty"`
	Paired      int    `json:"paired,omitempty"`
	Offers      int    `json:"offers,omitempty"`
	Waiting     bool   `json:"waiting,omitempty"`
	Invited     bool   `json:"invited,omitempty"`

	Open int `json:"open,omitempty"`
}

type InheritedContactsListedResponse struct {
	Contacts []InheritedContactEntry `json:"contacts"`
	Linked   bool                    `json:"linked"`
}

type InheritedContactsChangedPayload struct {
	Contacts []InheritedContactEntry `json:"contacts"`
	Linked   bool                    `json:"linked"`
}

var InheritedContactsListReasons = []string{
	ReasonStoreReadFailed, ReasonEncodeFrame,
}

type ChatKind string

const (
	ChatKindDirect ChatKind = "direct"
	ChatKindGroup  ChatKind = "group"
)

type ChatEntry struct {
	ChatID              string   `json:"chat_id"`
	Kind                ChatKind `json:"kind"`
	PeerID              string   `json:"peer_id,omitempty"`
	Fingerprint         string   `json:"fingerprint,omitempty"`
	GroupName           string   `json:"group_name,omitempty"`
	GroupAlias          string   `json:"group_alias,omitempty"`
	Label               string   `json:"label,omitempty"`
	RetentionTTL        uint32   `json:"retention_ttl"`
	DisableReadReceipts bool     `json:"disable_read_receipts,omitempty"`
	NotificationsMuted  bool     `json:"notifications_muted,omitempty"`
	NickOverride        string   `json:"nick_override,omitempty"`
	Members             []string `json:"members,omitempty"`
	CreatedAt           int64    `json:"created_at"`
	LastActivityAt      int64    `json:"last_activity_at,omitempty"`
	UnreadCount         uint32   `json:"unread_count,omitempty"`
	LastReadAt          int64    `json:"last_read_at,omitempty"`
	LastTimerChangeTs   int64    `json:"last_timer_change_ts,omitempty"`

	WaitingForSession bool  `json:"waiting_for_session,omitempty"`
	WaitingForContact bool  `json:"waiting_for_contact,omitempty"`
	ChatStartedAt     int64 `json:"chat_started_at,omitempty"`

	Accepting bool   `json:"accepting,omitempty"`
	Sending   bool   `json:"sending,omitempty"`
	Chatty    string `json:"chatty,omitempty"`
	Effective string `json:"effective,omitempty"`
}

type ChatsListedResponse struct {
	Chats []ChatEntry `json:"chats"`
}

type ChatAction string

const (
	ChatActionClear  ChatAction = "clear"
	ChatActionDelete ChatAction = "delete"
)

type ChatActionRequest struct {
	ChatID string     `json:"chat_id"`
	Action ChatAction `json:"action"`
}

type ChatActionAppliedResponse struct {
	Chat         ChatEntry  `json:"chat"`
	Action       ChatAction `json:"action"`
	DeletedCount int        `json:"deleted_count,omitempty"`
}

type GetPeerFingerprintRequest struct {
	PeerID string `json:"peer_id"`
}

type PeerFingerprintPayload struct {
	PeerID      string `json:"peer_id"`
	Fingerprint string `json:"fingerprint"`
}

type GetChatSettingsRequest struct {
	ChatID string `json:"chat_id"`
}

type ChatSettingsPayload struct {
	ChatID              string `json:"chat_id"`
	RetentionTTL        uint32 `json:"retention_ttl"`
	DisableReadReceipts bool   `json:"disable_read_receipts,omitempty"`

	NotificationsMuted bool `json:"notifications_muted,omitempty"`

	NickOverride string `json:"nick_override,omitempty"`
}

type SetChatSettingsRequest struct {
	ChatID              string `json:"chat_id"`
	RetentionTTL        uint32 `json:"retention_ttl"`
	DisableReadReceipts bool   `json:"disable_read_receipts,omitempty"`
	NotificationsMuted  bool   `json:"notifications_muted,omitempty"`

	NickOverride string `json:"nick_override,omitempty"`
}

type ClientFocusRequest struct {
	ChatID         string `json:"chat_id"`
	ScrollPosition int    `json:"scroll_position"`
}

type MarkReadRequest struct {
	ChatID string `json:"chat_id"`
}

type MarkedReadResponse struct {
	ChatID      string `json:"chat_id"`
	MarkedCount int    `json:"marked_count"`
}

type RetryFilesResponse struct {
	Enqueued int `json:"enqueued"`
}

type TimelineEventDeletedPayload struct {
	ChatID  string `json:"chat_id"`
	RecvSeq uint64 `json:"recv_seq"`
}

type BackendStatusPayload struct {
	BackendReachable bool      `json:"backend_reachable"`
	Tor              TorHealth `json:"tor"`

	OnionCount int `json:"onion_count"`

	ClockSkew ClockSkew `json:"clock_skew"`
}

type ClockSkew struct {
	Seconds int `json:"seconds"`

	Known bool `json:"known"`

	OverLimit    bool `json:"over_limit"`
	LimitSeconds int  `json:"limit_seconds"`
}

type SetPresenceOverrideRequest struct {
	State string `json:"state"`
}

type PushPresenceRequest struct {
	Target string `json:"target,omitempty"`
}

type PresenceChangedPayload struct {
	PeerID    string `json:"peer_id"`
	Accepting bool   `json:"accepting"`
	Sending   bool   `json:"sending"`
	Chatty    string `json:"chatty,omitempty"`
	Effective string `json:"effective"`
}

type ChatPresenceChangedPayload struct {
	ChatID    string `json:"chat_id"`
	Accepting bool   `json:"accepting"`
	Sending   bool   `json:"sending"`
	Chatty    string `json:"chatty,omitempty"`
	Effective string `json:"effective"`
}

type PeerLastSeenChangedPayload struct {
	PeerID        string `json:"peer_id"`
	LastActiveAt  int64  `json:"last_active_at"`
	LastPassiveAt int64  `json:"last_passive_at"`
}

type SetNickRequest struct {
	Nick string `json:"nick"`
}

type SetChatFontScaleRequest struct {
	Scale float64 `json:"scale"`
}

type ChatFontScalePayload struct {
	Scale float64 `json:"scale"`
}

type SetChatDefaultsRequest struct {
	RetentionSec uint64 `json:"retention_sec"`
	SendReceipts bool   `json:"send_receipts"`
}

type ChatDefaultsPayload struct {
	RetentionSec uint64 `json:"retention_sec"`
	SendReceipts bool   `json:"send_receipts"`
}

type FileProgressPayload struct {
	ChatID        string `json:"chat_id"`
	MsgID         string `json:"msg_id"`
	BytesReceived uint64 `json:"bytes_received"`
	TotalBytes    uint64 `json:"total_bytes,omitempty"`
}

type ListFilesRequest struct {
	ChatID string `json:"chat_id"`
}

type FilesListResponse struct {
	ChatID string      `json:"chat_id"`
	Files  []FileEntry `json:"files"`
}

type FileEntry struct {
	MsgID         string `json:"msg_id"`
	Direction     string `json:"direction"`
	OriginalName  string `json:"original_name"`
	Mime          string `json:"mime,omitempty"`
	Size          uint64 `json:"size"`
	DisplayTs     int64  `json:"display_ts"`
	State         string `json:"state"`
	DeliveryState string `json:"delivery_state,omitempty"`

	Deletable bool `json:"deletable"`
}

type SaveFileRequest struct {
	ChatID  string `json:"chat_id"`
	MsgID   string `json:"msg_id"`
	DestDir string `json:"dest_dir"`
}

type SaveFileResponse struct {
	FullPath string `json:"full_path"`
}

type OpenFileRequest struct {
	ChatID string `json:"chat_id"`
	MsgID  string `json:"msg_id"`
}

type OpenFileReadyResponse struct {
	FullPath    string `json:"full_path"`
	SniffedMIME string `json:"sniffed_mime"`
	MIMEMatches bool   `json:"mime_matches"`
}

type ImageStreamRequest struct {
	ChatID string `json:"chat_id"`
	MsgID  string `json:"msg_id"`
}

type ImageStreamReadyResponse struct {
	BytesB64    string `json:"bytes_b64"`
	SniffedMIME string `json:"sniffed_mime"`
	MIMEMatches bool   `json:"mime_matches"`
}

type WipeOpenTransientRequest struct {
	MsgID string `json:"msg_id"`
}

type OpenTransientWipedResponse struct{}

type SetTorPasswordRequest struct {
	Password string `json:"password"`
}

type Settings struct {
	IdleAction         string `json:"idle_action,omitempty"`
	IdleTimeoutSeconds int    `json:"idle_timeout_seconds,omitempty"`
	PinValiditySec     int    `json:"pin_validity_sec"`

	NotifyShellEnabled  bool `json:"notify_shell_enabled"`
	NotifyShowSender    bool `json:"notify_show_sender"`
	NotifyShowBody      bool `json:"notify_show_body"`
	NotificationsOnLock bool `json:"notifications_on_lock"`

	NotifyPersistUntilOpen bool `json:"notify_persist_until_open,omitempty"`
	NotifyDeepLink         bool `json:"notify_deep_link,omitempty"`

	ShowFailedDestroyAttempts bool `json:"show_failed_destroy_attempts,omitempty"`

	ThreatProfile    string   `json:"threat_profile,omitempty"`
	PanicAction      string   `json:"panic_action,omitempty"`
	SecurityWarnings []string `json:"security_warnings,omitempty"`

	HasTorPassword bool `json:"has_tor_password"`

	DefaultSaveDir        string `json:"default_save_dir,omitempty"`
	DefaultAttachStartDir string `json:"default_attach_start_dir,omitempty"`
}

type SettingsDomain string

const (
	SettingsDomainAll           SettingsDomain = ""
	SettingsDomainIdentity      SettingsDomain = "identity"
	SettingsDomainLock          SettingsDomain = "lock"
	SettingsDomainTor           SettingsDomain = "tor"
	SettingsDomainNotifications SettingsDomain = "notifications"
	SettingsDomainAdvanced      SettingsDomain = "advanced"
	SettingsDomainFiles         SettingsDomain = "files"
)

type GetSettingsRequest struct {
	Domain SettingsDomain `json:"domain,omitempty"`
}

type SettingsListedResponse struct {
	Settings Settings `json:"settings"`
}

type SyncSettingsRequest struct {
	Settings Settings `json:"settings"`
}

type SettingsChangedPayload struct {
	Settings Settings `json:"settings"`
}

type NickPayload struct {
	Nick      string `json:"nick"`
	IsDefault bool   `json:"is_default,omitempty"`
}

type PairOnionProbePush struct {
	HandleID string `json:"handle_id"`
	Attempt  int    `json:"attempt"`
	Ready    bool   `json:"ready"`
	Error    string `json:"error,omitempty"`
	At       int64  `json:"at"`
}

type PeerPairedPush struct {
	PeerID string `json:"peer_id"`
	Source string `json:"source"`
}

type SubscribeRequest struct {
	Topics []string `json:"topics,omitempty"`
}

type SubscribedResponse struct {
	Topics []string `json:"topics,omitempty"`
}

type ClientLockStateRequest struct {
	SoftLocked bool `json:"soft_locked"`
}

type NotificationEmittedPayload struct {
	ChatID         string `json:"chat_id"`
	PeerLabel      string `json:"peer_label,omitempty"`
	Title          string `json:"title"`
	Body           string `json:"body"`
	RedactedSender bool   `json:"redacted_sender,omitempty"`
	RedactedBody   bool   `json:"redacted_body,omitempty"`
}

type UnlinkDeviceRequest struct {
	PeerID string `json:"peer_id"`

	PIN string `json:"pin,omitempty"`
}

type DeviceUnlinkedResponse struct {
	Unlinked  bool   `json:"unlinked"`
	Sent      bool   `json:"sent,omitempty"`
	Receipted bool   `json:"receipted,omitempty"`
	Deadline  int64  `json:"deadline,omitempty"`
	Reason    string `json:"reason,omitempty"`
}

type DeviceWipingResponse struct {
	Started bool `json:"started"`
}

type DestroyDevicePush struct {
	Reason  string `json:"reason"`
	EraseID string `json:"erase_id,omitempty"`
}

type DestroyAttemptsSeenPush struct {
	Count  int   `json:"count"`
	LastAt int64 `json:"last_at,omitempty"`
}

const (
	CallActionAccept = "accept"
	CallActionReject = "reject"
	CallActionEnd    = "end"
)

type StartCallRequest struct {
	ChatID string `json:"chat_id"`

	Modalities []string `json:"modalities,omitempty"`
}

type CallStartedResponse struct {
	CallID string    `json:"call_id"`
	Call   CallEntry `json:"call"`
}

type RespondCallRequest struct {
	CallID string `json:"call_id"`
	Action string `json:"action"`
	Reason string `json:"reason,omitempty"`
}

type CallRespondedResponse struct {
	CallID string `json:"call_id"`
	Status string `json:"status"`
}

type CallStateChangedPayload struct {
	Call CallEntry `json:"call"`
}

type CallEntry struct {
	CallID     string   `json:"call_id"`
	ChatID     string   `json:"chat_id"`
	PeerID     string   `json:"peer_id"`
	Direction  string   `json:"direction"`
	Status     string   `json:"status"`
	Modalities []string `json:"modalities"`
	StartedAt  int64    `json:"started_at"`
	UpdatedAt  int64    `json:"updated_at,omitempty"`
	EndedAt    int64    `json:"ended_at,omitempty"`
	FailReason string   `json:"fail_reason,omitempty"`
}

const (
	CallControlMute        = "mute"
	CallControlUnmute      = "unmute"
	CallControlVideoMute   = "video_mute"
	CallControlVideoUnmute = "video_unmute"
)

type CallStreamEventPayload struct {
	CallID string `json:"call_id"`
	Side   string `json:"side"`
	Type   string `json:"type"`

	BytesIn       uint64  `json:"bytes_in,omitempty"`
	BytesOut      uint64  `json:"bytes_out,omitempty"`
	FramesIn      uint64  `json:"frames_in,omitempty"`
	FramesOut     uint64  `json:"frames_out,omitempty"`
	FramesDropped uint64  `json:"frames_dropped,omitempty"`
	JitterMs      float64 `json:"jitter_ms,omitempty"`
	CpuPct        float64 `json:"cpu_pct,omitempty"`

	Counter uint64 `json:"counter,omitempty"`
	Bytes   uint64 `json:"bytes,omitempty"`
	Muted   bool   `json:"muted,omitempty"`

	Reason string `json:"reason,omitempty"`
}

type CallStreamRawTransportPayload struct {
	CallID  string `json:"call_id"`
	Side    string `json:"side"`
	RawUnix string `json:"raw_unix"`
}

type CallStreamClockSamplePayload struct {
	CallID      string `json:"call_id"`
	LocalNs     int64  `json:"local_ns"`
	SenderPtsNs int64  `json:"sender_pts_ns"`
}

type CallControlRequest struct {
	CallID string `json:"call_id"`
	Action string `json:"action"`
}

type CallControlledResponse struct {
	CallID string `json:"call_id"`
	Action string `json:"action"`
}

type NewCircuitForPeerRequest struct {
	PeerID string `json:"peer_id"`
}

type NewCircuitClosedResponse struct {
	PeerID string `json:"peer_id"`
	Closed int    `json:"closed"`
}

type PeerSelfProbeRequest struct {
	PeerID string `json:"peer_id"`
}

type PeerSelfReachPayload struct {
	PeerID string `json:"peer_id"`
	Ok     bool   `json:"ok"`
	At     int64  `json:"at"`
}

type ExternalProbeBurstRequest struct{}

type ExternalProbeAcceptedResponse struct{}

type NetworkChangedRequest struct{}

type NetworkChangeHandledResponse struct {
	Dropped      bool `json:"dropped"`
	Rows         int  `json:"rows"`
	Destinations int  `json:"destinations"`
	Fetches      int  `json:"fetches"`
}

type ExternalReachPayload struct {
	Ok         bool   `json:"ok"`
	LastTarget string `json:"last_target,omitempty"`
	At         int64  `json:"at"`
}

type RotateBeginRequest struct {
	PeerID string `json:"peer_id"`
}

type RotateBegunResponse struct {
	RotationID string `json:"rotation_id"`
	PeerID     string `json:"peer_id"`
	DeadlineAt int64  `json:"deadline_at"`
}

type RotateUserAcceptRequest struct {
	RotationID string `json:"rotation_id"`
}

type RotateUserDeclineRequest struct {
	RotationID string `json:"rotation_id"`
	Reason     string `json:"reason,omitempty"`
}

type RotateRequestedPush struct {
	RotationID string `json:"rotation_id"`
	PeerID     string `json:"peer_id"`
	StartedAt  int64  `json:"started_at"`
	DeadlineAt int64  `json:"deadline_at"`
}

type RotateLifecyclePush struct {
	RotationID string `json:"rotation_id"`
	PeerID     string `json:"peer_id"`
	Role       string `json:"role"`
	State      string `json:"state"`
	Reason     string `json:"reason,omitempty"`
}
