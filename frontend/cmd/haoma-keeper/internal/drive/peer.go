package drive

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"log/slog"
	"sync"
	"time"

	"haoma-frontend/internal/ipc"
	"haoma-frontend/internal/ipcclient"
)

const (
	peerJoinTimeout = 180 * time.Second

	peerTextSentTimeout = 70 * time.Second
	peerSendAttempts    = 3
	peerSendRetryWait   = 3 * time.Second
	peerReadTimeout     = 60 * time.Second

	peerInboundTimeout  = 170 * time.Second
	peerMarkReadTimeout = 5 * time.Second
)

const (
	linkAcceptTimeout = 390 * time.Second

	linkSetPINTimeout = 90 * time.Second

	linkSaltWaitTimeout  = 90 * time.Second
	linkSaltPollInterval = 2 * time.Second

	linkVerifyTimeout = 180 * time.Second
)

type Hub struct {
	c *ipcclient.Client

	mu   sync.Mutex
	subs []chan ipc.Frame
}

func NewHub(c *ipcclient.Client) *Hub {
	h := &Hub{c: c}
	go h.pump()
	return h
}

func (h *Hub) pump() {
	for f := range h.c.Incoming() {
		h.mu.Lock()
		for _, ch := range h.subs {
			select {
			case ch <- f:
			default:
			}
		}
		h.mu.Unlock()
	}
}

func (h *Hub) Subscribe() (<-chan ipc.Frame, func()) {
	ch := make(chan ipc.Frame, 256)
	h.mu.Lock()
	h.subs = append(h.subs, ch)
	h.mu.Unlock()
	cancel := func() {
		h.mu.Lock()
		for i, c := range h.subs {
			if c == ch {
				h.subs = append(h.subs[:i], h.subs[i+1:]...)
				break
			}
		}
		h.mu.Unlock()
	}
	return ch, cancel
}

func (h *Hub) Send(t ipc.FrameType, payload any) (string, error) {
	if !h.c.IsConnected() {
		return "", fmt.Errorf("%s: the client is not connected, nothing was sent", t)
	}
	id := nextPeerCorrID()
	f, err := ipc.NewFrame(t, id, payload)
	if err != nil {
		return "", err
	}
	h.c.Send(f)
	return id, nil
}

func replyTo(f ipc.Frame, id string, t ipc.FrameType) bool {
	return f.ID == id && (f.Type == t || f.Type == ipc.FrameError)
}

var peerCorrCounter int

func nextPeerCorrID() string {
	peerCorrCounter++
	return fmt.Sprintf("peer-%d", peerCorrCounter)
}

func AwaitFrame(ctx context.Context, sub <-chan ipc.Frame, timeout time.Duration, pred func(ipc.Frame) bool) (ipc.Frame, error) {
	timer := time.NewTimer(timeout)
	defer timer.Stop()
	for {
		select {
		case f, ok := <-sub:
			if !ok {
				return ipc.Frame{}, fmt.Errorf("subscription closed")
			}
			if pred(f) {
				return f, nil
			}
		case <-timer.C:
			return ipc.Frame{}, fmt.Errorf("timeout after %s", timeout)
		case <-ctx.Done():
			return ipc.Frame{}, ctx.Err()
		}
	}
}

func peerFrameErr(stage string, f ipc.Frame) error {
	return fmt.Errorf("%s: %s frame", stage, f.Type)
}

func Join(ctx context.Context, peer *Hub, words []string) (peerSeesApp string, err error) {
	sub, cancel := peer.Subscribe()
	defer cancel()

	acceptID, err := peer.Send(ipc.FramePairOnionAccept, ipc.PairOnionAcceptRequest{Words: words, Nick: "peer"})
	if err != nil {
		return "", fmt.Errorf("accept: %w", err)
	}
	af, err := AwaitFrame(ctx, sub, peerJoinTimeout, func(f ipc.Frame) bool {
		return replyTo(f, acceptID, ipc.FramePairOnionAccepted)
	})
	if err != nil {
		return "", fmt.Errorf("accepted: %w", err)
	}
	if af.Type == ipc.FrameError {
		return "", peerFrameErr("accept", af)
	}
	var accepted ipc.PairOnionAcceptedResponse
	if err := json.Unmarshal(af.Payload, &accepted); err != nil {
		return "", fmt.Errorf("accepted: decode")
	}
	return accepted.PeerID, nil
}

func SendText(ctx context.Context, peer *Hub, toPeerID, text string) (msgID string, err error) {
	sub, cancel := peer.Subscribe()
	defer cancel()

	var lastErr error
	for attempt := 1; attempt <= peerSendAttempts; attempt++ {
		sendID, err := peer.Send(ipc.FrameSendText, ipc.SendTextRequest{PeerID: toPeerID, Text: text})
		if err != nil {
			return "", fmt.Errorf("send: %w", err)
		}
		f, err := AwaitFrame(ctx, sub, peerTextSentTimeout, func(f ipc.Frame) bool {
			return replyTo(f, sendID, ipc.FrameTextSent)
		})
		if err != nil {
			return "", fmt.Errorf("send: %w", err)
		}
		if f.Type == ipc.FrameError {
			lastErr = peerFrameErr("send", f)
			select {
			case <-time.After(peerSendRetryWait):
			case <-ctx.Done():
				return "", ctx.Err()
			}
			continue
		}
		var resp ipc.SendTextResponse
		if err := json.Unmarshal(f.Payload, &resp); err != nil {
			return "", fmt.Errorf("send: decode")
		}
		if resp.MsgID == "" {
			return "", fmt.Errorf("send: empty msg_id")
		}
		return resp.MsgID, nil
	}
	return "", fmt.Errorf("send: no msg_id after %d attempts: %w", peerSendAttempts, lastErr)
}

const peerFileSentTimeout = 30 * time.Second

func SendFile(ctx context.Context, peer *Hub, toPeerID, path string) (msgID string, err error) {
	sub, cancel := peer.Subscribe()
	defer cancel()

	sendID, err := peer.Send(ipc.FrameSendFile, ipc.SendFileRequest{PeerID: toPeerID, Path: path})
	if err != nil {
		return "", fmt.Errorf("send_file: %w", err)
	}
	f, err := AwaitFrame(ctx, sub, peerFileSentTimeout, func(f ipc.Frame) bool {
		return replyTo(f, sendID, ipc.FrameFileSent)
	})
	if err != nil {
		return "", fmt.Errorf("send_file: %w", err)
	}
	if f.Type == ipc.FrameError {
		return "", peerFrameErr("send_file", f)
	}
	var resp ipc.SendFileResponse
	if err := json.Unmarshal(f.Payload, &resp); err != nil {
		return "", fmt.Errorf("send_file: decode")
	}
	if resp.MsgID == "" {
		return "", fmt.Errorf("send_file: empty msg_id")
	}
	return resp.MsgID, nil
}

type eventMsgState struct {
	MsgID         string `json:"msg_id"`
	DeliveryState string `json:"delivery_state"`
}

func eventIsReadFor(raw json.RawMessage, msgID string) bool {
	var ev eventMsgState
	if err := json.Unmarshal(raw, &ev); err != nil {
		return false
	}
	return ev.MsgID == msgID && ev.DeliveryState == "read"
}

func AwaitRead(ctx context.Context, peer *Hub, msgID string) error {
	return awaitRead(ctx, peer, msgID, peerReadTimeout)
}

func awaitRead(ctx context.Context, peer *Hub, msgID string, timeout time.Duration) error {
	sub, cancel := peer.Subscribe()
	defer cancel()

	inspectID, err := peer.Send(ipc.FrameInspectEvent, ipc.InspectEventRequest{MsgID: msgID})
	if err != nil {
		return fmt.Errorf("inspect: %w", err)
	}
	deadline := time.Now().Add(timeout)

	f, err := AwaitFrame(ctx, sub, timeout, func(f ipc.Frame) bool {
		return replyTo(f, inspectID, ipc.FrameEventInspected)
	})
	if err != nil {
		return fmt.Errorf("inspect: %w", err)
	}
	if f.Type == ipc.FrameError {
		return peerFrameErr("inspect", f)
	}
	var inspected ipc.EventInspectedResponse
	if err := json.Unmarshal(f.Payload, &inspected); err != nil {
		return fmt.Errorf("inspect: decode")
	}
	if eventIsReadFor(inspected.Event, msgID) {
		return nil
	}

	for {
		left := time.Until(deadline)
		if left <= 0 {
			return fmt.Errorf("read: timeout after %s", timeout)
		}
		pf, err := AwaitFrame(ctx, sub, left, func(f ipc.Frame) bool {
			return f.Type == ipc.FrameTimelineEvent
		})
		if err != nil {
			return fmt.Errorf("read: %w", err)
		}
		var push ipc.TimelineEventPayload
		if err := json.Unmarshal(pf.Payload, &push); err != nil {
			continue
		}
		if eventIsReadFor(push.Event, msgID) {
			return nil
		}
	}
}

type eventInbound struct {
	MsgID     string `json:"msg_id"`
	ChatID    string `json:"chat_id"`
	Direction string `json:"direction"`
	Kind      string `json:"kind"`
	EditedAt  int64  `json:"edited_at"`
	DeletedAt int64  `json:"deleted_at"`
	Body      struct {
		Text    string `json:"text"`
		ReplyTo struct {
			MsgID string `json:"msg_id"`
		} `json:"reply_to"`
		TargetMsgID string `json:"target_msg_id"`
		Emoji       string `json:"emoji"`
		State       string `json:"state"`
		Caption     string `json:"caption"`
	} `json:"body"`
}

func inboundChat(raw json.RawMessage, msgID string) (chatID, quoted string) {
	var ev eventInbound
	if err := json.Unmarshal(raw, &ev); err != nil {
		return "", ""
	}
	if ev.MsgID != msgID || ev.Direction != "in" {
		return "", ""
	}
	return ev.ChatID, ev.Body.ReplyTo.MsgID
}

func AwaitInbound(ctx context.Context, peer *Hub, msgID string) error {
	return awaitInbound(ctx, peer, msgID, "", peerInboundTimeout)
}

func AwaitReply(ctx context.Context, peer *Hub, msgID, target string) error {
	return awaitInbound(ctx, peer, msgID, target, peerInboundTimeout)
}

func awaitInbound(ctx context.Context, peer *Hub, msgID, wantReply string, timeout time.Duration) error {
	chatID, quoted := "", ""
	if err := awaitRow(ctx, peer, rowWait{msgID: msgID, what: "got", timeout: timeout},
		func(raw json.RawMessage) bool {
			chatID, quoted = inboundChat(raw, msgID)
			return chatID != ""
		}); err != nil {
		return err
	}
	if wantReply != "" {
		if quoted != wantReply {
			return fmt.Errorf("got: reply_to %q, want %q", quoted, wantReply)
		}
		return nil
	}

	sub, cancel := peer.Subscribe()
	defer cancel()
	markID, err := peer.Send(ipc.FrameMarkRead, ipc.MarkReadRequest{ChatID: chatID})
	if err != nil {
		return fmt.Errorf("mark: %w", err)
	}
	mf, err := AwaitFrame(ctx, sub, peerMarkReadTimeout, func(f ipc.Frame) bool {
		return replyTo(f, markID, ipc.FrameMarkedRead)
	})
	if err != nil {
		return fmt.Errorf("mark: %w", err)
	}
	if mf.Type == ipc.FrameError {
		return peerFrameErr("mark", mf)
	}
	return nil
}

func editedTo(raw json.RawMessage, msgID, text string) bool {
	var ev eventInbound
	if err := json.Unmarshal(raw, &ev); err != nil {
		return false
	}
	return ev.MsgID == msgID && ev.Direction == "in" && ev.EditedAt > 0 && ev.Body.Text == text
}

func AwaitEdit(ctx context.Context, peer *Hub, msgID, text string) error {
	return awaitEdit(ctx, peer, msgID, text, peerInboundTimeout)
}

func awaitEdit(ctx context.Context, peer *Hub, msgID, text string, timeout time.Duration) error {
	return awaitRow(ctx, peer, rowWait{msgID: msgID, what: "edit", timeout: timeout},
		func(raw json.RawMessage) bool { return editedTo(raw, msgID, text) })
}

func deletedIn(raw json.RawMessage, msgID string) bool {
	var ev eventInbound
	if err := json.Unmarshal(raw, &ev); err != nil {
		return false
	}
	return ev.MsgID == msgID && ev.Direction == "in" && ev.DeletedAt > 0
}

func AwaitDelete(ctx context.Context, peer *Hub, msgID string) error {
	return awaitDelete(ctx, peer, msgID, peerInboundTimeout)
}

func awaitDelete(ctx context.Context, peer *Hub, msgID string, timeout time.Duration) error {
	return awaitRow(ctx, peer, rowWait{msgID: msgID, what: "delete", timeout: timeout},
		func(raw json.RawMessage) bool { return deletedIn(raw, msgID) })
}

func reactionIn(raw json.RawMessage, msgID, target, emoji string) bool {
	var ev eventInbound
	if err := json.Unmarshal(raw, &ev); err != nil {
		return false
	}
	return ev.MsgID == msgID && ev.Direction == "in" && ev.Kind == "reaction" &&
		ev.Body.TargetMsgID == target && ev.Body.Emoji == emoji
}

func AwaitReaction(ctx context.Context, peer *Hub, msgID, target, emoji string) error {
	return awaitReaction(ctx, peer, msgID, target, emoji, peerInboundTimeout)
}

func awaitReaction(ctx context.Context, peer *Hub, msgID, target, emoji string, timeout time.Duration) error {
	return awaitRow(ctx, peer, rowWait{msgID: msgID, what: "reaction", timeout: timeout},
		func(raw json.RawMessage) bool { return reactionIn(raw, msgID, target, emoji) })
}

func fileReadyIn(raw json.RawMessage, msgID string) (caption string, ok bool) {
	var ev eventInbound
	if err := json.Unmarshal(raw, &ev); err != nil {
		return "", false
	}
	if ev.MsgID != msgID || ev.Direction != "in" || ev.Kind != "file" || ev.Body.State != "ready" {
		return "", false
	}
	return ev.Body.Caption, true
}

func AwaitFile(ctx context.Context, peer *Hub, msgID string) (string, error) {
	return awaitFile(ctx, peer, msgID, peerInboundTimeout)
}

var (
	fileRetryGap = 20 * time.Second
	fileRetryMax = 5
)

func fileFailedIn(raw json.RawMessage, msgID string) bool {
	var ev eventInbound
	if err := json.Unmarshal(raw, &ev); err != nil {
		return false
	}
	return ev.MsgID == msgID && ev.Direction == "in" && ev.Kind == "file" && ev.Body.State == "failed_transient"
}

func awaitFile(ctx context.Context, peer *Hub, msgID string, timeout time.Duration) (string, error) {
	caption := ""
	deadline := time.Now().Add(timeout)
	retries := 0
	var lastRetry time.Time
	err := awaitRow(ctx, peer, rowWait{msgID: msgID, what: "file", timeout: timeout},
		func(raw json.RawMessage) bool {
			if fileFailedIn(raw, msgID) && retries < fileRetryMax {
				wait := min(time.Until(lastRetry.Add(fileRetryGap)), time.Until(deadline))
				if wait > 0 {
					select {
					case <-time.After(wait):
					case <-ctx.Done():
						return false
					}
				}
				if time.Now().Before(deadline) {
					retries++
					lastRetry = time.Now()
					if _, err := peer.Send(ipc.FrameRetryFiles, struct{}{}); err != nil {
						slog.Info("peer file retry not sent", "msg_id", msgID, "err", err)
					} else {
						slog.Info("peer file retry sent", "msg_id", msgID, "retry", retries)
					}
				}
			}
			c, ok := fileReadyIn(raw, msgID)
			caption = c
			return ok
		})
	return caption, err
}

type rowWait struct {
	msgID   string
	what    string
	timeout time.Duration
}

func awaitRow(ctx context.Context, peer *Hub, w rowWait, match func(json.RawMessage) bool) error {
	msgID, timeout := w.msgID, w.timeout
	sub, cancel := peer.Subscribe()
	defer cancel()

	inspectID, err := peer.Send(ipc.FrameInspectEvent, ipc.InspectEventRequest{MsgID: msgID})
	if err != nil {
		return fmt.Errorf("inspect: %w", err)
	}
	deadline := time.Now().Add(timeout)
	f, err := AwaitFrame(ctx, sub, timeout, func(f ipc.Frame) bool {
		return replyTo(f, inspectID, ipc.FrameEventInspected)
	})
	if err != nil {
		return fmt.Errorf("inspect: %w", err)
	}
	if f.Type == ipc.FrameError {
		if code := errorCode(f); code != "not_found" {
			return fmt.Errorf("inspect: refused %s", code)
		}
	}
	if f.Type == ipc.FrameEventInspected {
		var inspected ipc.EventInspectedResponse
		if err := json.Unmarshal(f.Payload, &inspected); err != nil {
			return fmt.Errorf("inspect: decode")
		}
		if match(inspected.Event) {
			return nil
		}
	}
	for {
		left := time.Until(deadline)
		if left <= 0 {
			return fmt.Errorf("%s: timeout after %s", w.what, timeout)
		}
		pf, err := AwaitFrame(ctx, sub, left, func(f ipc.Frame) bool {
			return f.Type == ipc.FrameTimelineEvent
		})
		if err != nil {
			return fmt.Errorf("%s: %w", w.what, err)
		}
		var push ipc.TimelineEventPayload
		if err := json.Unmarshal(pf.Payload, &push); err != nil {
			continue
		}
		if match(push.Event) {
			return nil
		}
	}
}

func errorCode(f ipc.Frame) string {
	var ep ipc.ErrorPayload
	if err := json.Unmarshal(f.Payload, &ep); err != nil {
		return "decode"
	}
	return ep.Code
}

func linkStageErr(stage, detail string) error {
	return fmt.Errorf("%s %s", stage, detail)
}

func LinkJoin(ctx context.Context, sib *Hub, words []string, sibPin, appPin string) (sibSeesApp string, err error) {
	sub, cancel := sib.Subscribe()
	defer cancel()

	acceptID, err := sib.Send(ipc.FrameDeviceLinkAccept, ipc.DeviceLinkAcceptRequest{Words: words})
	if err != nil {
		return "", linkStageErr("accept", err.Error())
	}
	af, err := AwaitFrame(ctx, sub, linkAcceptTimeout, func(f ipc.Frame) bool {
		return replyTo(f, acceptID, ipc.FrameDeviceLinkAccepted)
	})
	if err != nil {
		return "", linkStageErr("accept", err.Error())
	}
	if af.Type == ipc.FrameError {
		return "", linkStageErr("accept", errorCode(af))
	}
	var accepted ipc.DeviceLinkAcceptedResponse
	if err := json.Unmarshal(af.Payload, &accepted); err != nil {
		return "", linkStageErr("accept", "decode")
	}
	peerID := accepted.PeerID

	setID, err := sib.Send(ipc.FrameSetDestroyPIN, ipc.SetDestroyPINRequest{New: sibPin})
	if err != nil {
		return "", linkStageErr("set_pin", err.Error())
	}
	sf, err := AwaitFrame(ctx, sub, linkSetPINTimeout, func(f ipc.Frame) bool {
		return replyTo(f, setID, ipc.FrameDestroyPINSet)
	})
	if err != nil {
		return "", linkStageErr("set_pin", err.Error())
	}
	if sf.Type == ipc.FrameError {
		return "", linkStageErr("set_pin", errorCode(sf))
	}
	var set ipc.DestroyPINSetResponse
	if err := json.Unmarshal(sf.Payload, &set); err != nil {
		return "", linkStageErr("set_pin", "decode")
	}
	if !set.Accepted {
		return "", linkStageErr("set_pin", set.Reason)
	}

	if err := awaitSaltHeld(ctx, sib, peerID); err != nil {
		return "", linkStageErr("salt", err.Error())
	}

	verifyID, err := sib.Send(ipc.FrameVerifyDestroyPIN, ipc.VerifyDestroyPINRequest{PeerID: peerID, PIN: appPin})
	if err != nil {
		return "", linkStageErr("verify", err.Error())
	}
	vf, err := AwaitFrame(ctx, sub, linkVerifyTimeout, func(f ipc.Frame) bool {
		return replyTo(f, verifyID, ipc.FrameDestroyPINVerified)
	})
	if err != nil {
		return "", linkStageErr("verify", err.Error())
	}
	if vf.Type == ipc.FrameError {
		return "", linkStageErr("verify", errorCode(vf))
	}
	var verified ipc.DestroyPINVerifiedResponse
	if err := json.Unmarshal(vf.Payload, &verified); err != nil {
		return "", linkStageErr("verify", "decode")
	}
	if !verified.Answered {
		return "", linkStageErr("verify", "not_answered")
	}
	if !verified.Verified {
		reason := verified.Reason
		if reason == "" {
			reason = "not_verified"
		}
		return "", linkStageErr("verify", reason)
	}
	return peerID, nil
}

func awaitSaltHeld(ctx context.Context, sib *Hub, peerID string) error {
	sub, cancel := sib.Subscribe()
	defer cancel()
	deadline := time.Now().Add(linkSaltWaitTimeout)
	for {
		if time.Now().After(deadline) {
			return fmt.Errorf("timeout after %s", linkSaltWaitTimeout)
		}
		id, err := sib.Send(ipc.FrameGetDestroyPIN, ipc.GetDestroyPINRequest{})
		if err != nil {
			return err
		}
		f, err := AwaitFrame(ctx, sub, time.Until(deadline), func(f ipc.Frame) bool {
			return replyTo(f, id, ipc.FrameDestroyPINListed)
		})
		if err != nil {
			return err
		}
		if f.Type == ipc.FrameError {
			return errors.New(errorCode(f))
		}
		var listed ipc.DestroyPINListedResponse
		if err := json.Unmarshal(f.Payload, &listed); err != nil {
			return errors.New("decode")
		}
		for _, s := range listed.Siblings {
			if s.PeerID == peerID && s.SaltHeld {
				return nil
			}
		}
		select {
		case <-time.After(linkSaltPollInterval):
		case <-ctx.Done():
			return ctx.Err()
		}
	}
}

const (
	peerRingTimeout    = 35 * time.Second
	peerRespondTimeout = 15 * time.Second
	peerEndTimeout     = 30 * time.Second
)

func AwaitRinging(ctx context.Context, peer *Hub, callID string) error {
	sub, cancel := peer.Subscribe()
	defer cancel()
	return awaitRinging(ctx, sub, callID, peerRingTimeout)
}

func awaitRinging(ctx context.Context, sub <-chan ipc.Frame, callID string, timeout time.Duration) error {
	_, err := AwaitFrame(ctx, sub, timeout, func(f ipc.Frame) bool {
		if f.Type != ipc.FrameCallStateChanged {
			return false
		}
		var p ipc.CallStateChangedPayload
		if json.Unmarshal(f.Payload, &p) != nil {
			return false
		}
		return p.Call.CallID == callID && p.Call.Direction == "in" && p.Call.Status == "ringing"
	})
	if err != nil {
		return fmt.Errorf("ringing: %w", err)
	}
	return nil
}

func AwaitEnded(ctx context.Context, peer *Hub, callID string) error {
	sub, cancel := peer.Subscribe()
	defer cancel()
	return awaitEnded(ctx, sub, callID, peerEndTimeout)
}

func awaitEnded(ctx context.Context, sub <-chan ipc.Frame, callID string, timeout time.Duration) error {
	_, err := AwaitFrame(ctx, sub, timeout, func(f ipc.Frame) bool {
		if f.Type != ipc.FrameCallStateChanged {
			return false
		}
		var p ipc.CallStateChangedPayload
		if json.Unmarshal(f.Payload, &p) != nil {
			return false
		}
		return p.Call.CallID == callID && p.Call.Status == "ended"
	})
	if err != nil {
		return fmt.Errorf("ended: %w", err)
	}
	return nil
}

func Decline(ctx context.Context, peer *Hub, callID string) error {
	return respondCall(ctx, peer, callID, ipc.CallActionReject)
}

func Answer(ctx context.Context, peer *Hub, callID string) error {
	return respondCall(ctx, peer, callID, ipc.CallActionAccept)
}

func respondCall(ctx context.Context, peer *Hub, callID, action string) error {
	sub, cancel := peer.Subscribe()
	defer cancel()
	id, err := peer.Send(ipc.FrameRespondCall, ipc.RespondCallRequest{CallID: callID, Action: action})
	if err != nil {
		return fmt.Errorf("%s: %w", action, err)
	}
	f, err := AwaitFrame(ctx, sub, peerRespondTimeout, func(f ipc.Frame) bool {
		return replyTo(f, id, ipc.FrameCallResponded)
	})
	if err != nil {
		return fmt.Errorf("%s: %w", action, err)
	}
	if f.Type == ipc.FrameError {
		return peerFrameErr(action, f)
	}
	return nil
}
