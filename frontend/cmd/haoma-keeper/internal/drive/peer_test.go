package drive

import (
	"context"
	"crypto/tls"
	"encoding/json"
	"net"
	"net/http"
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"haoma-frontend/internal/ipc"
	"haoma-frontend/internal/ipcclient"
)

func TestAwaitFrame_Matches(t *testing.T) {
	sub := make(chan ipc.Frame, 1)
	sub <- ipc.Frame{Type: ipc.FrameWelcome}
	f, err := AwaitFrame(context.Background(), sub, time.Second, func(f ipc.Frame) bool {
		return f.Type == ipc.FrameWelcome
	})
	if err != nil {
		t.Fatalf("got error %v", err)
	}
	if f.Type != ipc.FrameWelcome {
		t.Fatalf("got %q, want welcome", f.Type)
	}
}

func TestAwaitFrame_Timeout(t *testing.T) {
	sub := make(chan ipc.Frame)
	_, err := AwaitFrame(context.Background(), sub, 20*time.Millisecond, func(ipc.Frame) bool { return false })
	if err == nil {
		t.Fatal("want a timeout error, got nil")
	}
}

func TestAwaitFrame_CtxCancel(t *testing.T) {
	sub := make(chan ipc.Frame)
	ctx, cancel := context.WithCancel(context.Background())
	go func() {
		time.Sleep(20 * time.Millisecond)
		cancel()
	}()
	start := time.Now()
	_, err := AwaitFrame(ctx, sub, 10*time.Second, func(ipc.Frame) bool { return false })
	if err == nil {
		t.Fatal("want ctx.Err(), got nil")
	}
	if time.Since(start) > time.Second {
		t.Fatalf("AwaitFrame outlived the cancel by %s, want it to stop at once", time.Since(start))
	}
}

func TestAwaitFrame_ClosedSub(t *testing.T) {
	sub := make(chan ipc.Frame)
	close(sub)
	_, err := AwaitFrame(context.Background(), sub, time.Second, func(ipc.Frame) bool { return false })
	if err == nil {
		t.Fatal("want an error on a closed subscription, got nil")
	}
}

func spinDaemon(t *testing.T) (dataDir, addr string, cancel func()) {
	t.Helper()
	dir := t.TempDir()
	tlsCfg, err := ipc.LoadOrCreateTLS(dir)
	if err != nil {
		t.Fatal(err)
	}
	tok, err := ipc.LoadOrCreateToken(dir)
	if err != nil {
		t.Fatal(err)
	}
	srv := ipc.NewServer(tok)
	httpSrv := &http.Server{Handler: srv.Handler(), TLSConfig: tlsCfg}
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	go func() {
		tlsLn := tls.NewListener(ln, tlsCfg)
		_ = httpSrv.Serve(tlsLn)
	}()
	cancel = func() {
		shutdownCtx, c := context.WithTimeout(context.Background(), time.Second)
		defer c()
		_ = httpSrv.Shutdown(shutdownCtx)
	}
	return dir, ln.Addr().String(), cancel
}

func spinDaemonOn(t *testing.T, onSession func(ctx context.Context, sess *ipc.Session)) (dataDir, addr string, cancel func()) {
	t.Helper()
	dir := t.TempDir()
	tlsCfg, err := ipc.LoadOrCreateTLS(dir)
	if err != nil {
		t.Fatal(err)
	}
	tok, err := ipc.LoadOrCreateToken(dir)
	if err != nil {
		t.Fatal(err)
	}
	srv := ipc.NewServer(tok)
	srv.OnSession = onSession
	httpSrv := &http.Server{Handler: srv.Handler(), TLSConfig: tlsCfg}
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	go func() {
		tlsLn := tls.NewListener(ln, tlsCfg)
		_ = httpSrv.Serve(tlsLn)
	}()
	cancel = func() {
		shutdownCtx, c := context.WithTimeout(context.Background(), time.Second)
		defer c()
		_ = httpSrv.Shutdown(shutdownCtx)
	}
	return dir, ln.Addr().String(), cancel
}

func connectHub(t *testing.T, dir, addr string) *Hub {
	t.Helper()
	c, err := ipcclient.New(ipcclient.Config{FrontendDir: dir, Addr: addr, ClientName: "test"})
	if err != nil {
		t.Fatal(err)
	}
	go func() { _ = c.Run() }()
	h := NewHub(c)
	deadline := time.Now().Add(5 * time.Second)
	for !c.IsConnected() {
		if time.Now().After(deadline) {
			t.Fatal("client never connected")
		}
		time.Sleep(10 * time.Millisecond)
	}
	return h
}

func sendInspectReply(t *testing.T, sess *ipc.Session, deliveryState string) (msgID string) {
	t.Helper()
	f, err := sess.Recv()
	if err != nil {
		t.Fatalf("recv inspect_event: %v", err)
	}
	var req ipc.InspectEventRequest
	if err := json.Unmarshal(f.Payload, &req); err != nil {
		t.Fatalf("decode inspect_event: %v", err)
	}
	raw, err := json.Marshal(map[string]string{"msg_id": req.MsgID, "delivery_state": deliveryState})
	if err != nil {
		t.Fatal(err)
	}
	reply, err := ipc.NewFrame(ipc.FrameEventInspected, f.ID, ipc.EventInspectedResponse{Event: raw})
	if err != nil {
		t.Fatal(err)
	}
	if err := sess.Send(reply); err != nil {
		t.Fatalf("send event_inspected: %v", err)
	}
	return req.MsgID
}

func sendTimelinePush(t *testing.T, sess *ipc.Session, msgID, deliveryState string) {
	t.Helper()
	raw, err := json.Marshal(map[string]string{"msg_id": msgID, "delivery_state": deliveryState})
	if err != nil {
		t.Fatal(err)
	}
	push, err := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: raw})
	if err != nil {
		t.Fatal(err)
	}
	if err := sess.Send(push); err != nil {
		t.Fatalf("send timeline push: %v", err)
	}
}

func TestAwaitRead_AlreadyRead(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		sendInspectReply(t, sess, "read")
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitRead(ctx, h, "msg-1", 5*time.Second); err != nil {
		t.Fatalf("got %v, want nil", err)
	}
}

func TestAwaitRead_WatchesUntilRead(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		msgID := sendInspectReply(t, sess, "sent")
		sendTimelinePush(t, sess, "other-msg", "read")
		sendTimelinePush(t, sess, msgID, "delivered")
		sendTimelinePush(t, sess, msgID, "read")
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitRead(ctx, h, "msg-1", 5*time.Second); err != nil {
		t.Fatalf("got %v, want nil", err)
	}
}

func TestAwaitRead_Timeout(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		sendInspectReply(t, sess, "sent")
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitRead(ctx, h, "msg-1", 50*time.Millisecond); err == nil {
		t.Fatal("want a timeout error, got nil")
	}
}

func TestAwaitRead_DeliveredIsNotRead(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		msgID := sendInspectReply(t, sess, "sent")
		sendTimelinePush(t, sess, msgID, "delivered")
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitRead(ctx, h, "msg-1", 200*time.Millisecond); err == nil {
		t.Fatal("want a timeout error, got nil")
	}
}

func TestAwaitRead_InspectRefused(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		f, err := sess.Recv()
		if err != nil {
			return
		}
		reply, _ := ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "not_found"})
		_ = sess.Send(reply)
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	start := time.Now()
	if err := awaitRead(ctx, h, "msg-1", 3*time.Second); err == nil {
		t.Fatal("want an error, got nil")
	}
	if took := time.Since(start); took > time.Second {
		t.Fatalf("took %s; an error reply ends the wait at once", took)
	}
}

func TestAwaitRead_OtherPushesKeepTheTimeout(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		sendInspectReply(t, sess, "sent")
		raw, _ := json.Marshal(map[string]string{"msg_id": "other-msg", "delivery_state": "read"})
		push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: raw})
		tick := time.NewTicker(20 * time.Millisecond)
		defer tick.Stop()
		for {
			select {
			case <-ctx.Done():
				return
			case <-tick.C:

				if sess.Send(push) != nil {
					return
				}
			}
		}
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	start := time.Now()
	if err := awaitRead(ctx, h, "msg-1", 200*time.Millisecond); err == nil {
		t.Fatal("want a timeout error, got nil")
	}
	if took := time.Since(start); took > 2*time.Second {
		t.Fatalf("took %s; the timeout was 200ms", took)
	}
}

func eventJSON(t *testing.T, msgID, chatID, direction string) json.RawMessage {
	t.Helper()
	raw, err := json.Marshal(map[string]string{"msg_id": msgID, "chat_id": chatID, "direction": direction})
	if err != nil {
		t.Fatal(err)
	}
	return raw
}

func answerMarkRead(sess *ipc.Session, code string, asked chan<- string) {
	f, err := sess.Recv()
	if err != nil {
		return
	}
	var req ipc.MarkReadRequest
	_ = json.Unmarshal(f.Payload, &req)
	asked <- string(f.Type) + " " + req.ChatID
	var reply ipc.Frame
	if code == "" {
		reply, _ = ipc.NewFrame(ipc.FrameMarkedRead, f.ID, map[string]any{"chat_id": req.ChatID})
	} else {
		reply, _ = ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: code})
	}
	_ = sess.Send(reply)
}

func TestAwaitInbound_AlreadyThere(t *testing.T) {
	asked := make(chan string, 1)
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		f, err := sess.Recv()
		if err != nil {
			return
		}
		reply, _ := ipc.NewFrame(ipc.FrameEventInspected, f.ID,
			ipc.EventInspectedResponse{Event: eventJSON(t, "msg-1", "chat-a", "in")})
		_ = sess.Send(reply)
		answerMarkRead(sess, "", asked)
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitInbound(ctx, h, "msg-1", "", 5*time.Second); err != nil {
		t.Fatalf("got %v, want nil", err)
	}
	if got := <-asked; got != "mark_read chat-a" {
		t.Fatalf("asked %q", got)
	}
}

func TestAwaitInbound_WatchesUntilInbound(t *testing.T) {
	asked := make(chan string, 1)
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		f, err := sess.Recv()
		if err != nil {
			return
		}
		refused, _ := ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "not_found"})
		_ = sess.Send(refused)
		for _, ev := range []json.RawMessage{
			eventJSON(t, "other", "chat-x", "in"),
			eventJSON(t, "msg-1", "chat-y", "out"),
			eventJSON(t, "msg-1", "chat-b", "in"),
		} {
			push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: ev})
			_ = sess.Send(push)
		}
		answerMarkRead(sess, "", asked)
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitInbound(ctx, h, "msg-1", "", 5*time.Second); err != nil {
		t.Fatalf("got %v, want nil", err)
	}
	if got := <-asked; got != "mark_read chat-b" {
		t.Fatalf("asked %q", got)
	}
}

func TestAwaitInbound_Timeout(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		f, err := sess.Recv()
		if err != nil {
			return
		}
		refused, _ := ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "not_found"})
		_ = sess.Send(refused)
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitInbound(ctx, h, "msg-1", "", 100*time.Millisecond); err == nil {
		t.Fatal("want a timeout error, got nil")
	}
}

func TestAwaitInbound_MarkRefused(t *testing.T) {
	asked := make(chan string, 1)
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		f, err := sess.Recv()
		if err != nil {
			return
		}
		reply, _ := ipc.NewFrame(ipc.FrameEventInspected, f.ID,
			ipc.EventInspectedResponse{Event: eventJSON(t, "msg-1", "chat-a", "in")})
		_ = sess.Send(reply)
		answerMarkRead(sess, "internal", asked)
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	if err := awaitInbound(ctx, h, "msg-1", "", 5*time.Second); err == nil {
		t.Fatal("want an error, got nil")
	}
}

func replyEventJSON(t *testing.T, msgID, chatID, target string) json.RawMessage {
	t.Helper()
	raw, err := json.Marshal(map[string]any{
		"msg_id": msgID, "chat_id": chatID, "direction": "in",
		"body": map[string]any{"text": "a reply", "reply_to": map[string]string{"msg_id": target, "text": "orig"}},
	})
	if err != nil {
		t.Fatal(err)
	}
	return raw
}

func TestAwaitInbound_ReplyTo(t *testing.T) {
	for _, tc := range []struct {
		name  string
		event func(t *testing.T) json.RawMessage
		ok    bool
	}{
		{"right", func(t *testing.T) json.RawMessage { return replyEventJSON(t, "msg-1", "chat-a", "orig-1") }, true},
		{"other", func(t *testing.T) json.RawMessage { return replyEventJSON(t, "msg-1", "chat-a", "orig-2") }, false},
		{"none", func(t *testing.T) json.RawMessage { return eventJSON(t, "msg-1", "chat-a", "in") }, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			asked := make(chan string, 1)
			dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
				f, err := sess.Recv()
				if err != nil {
					return
				}
				reply, _ := ipc.NewFrame(ipc.FrameEventInspected, f.ID,
					ipc.EventInspectedResponse{Event: tc.event(t)})
				_ = sess.Send(reply)
				answerMarkRead(sess, "", asked)
				<-ctx.Done()
			})
			defer cancel()
			h := connectHub(t, dir, addr)

			ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancelCtx()
			err := awaitInbound(ctx, h, "msg-1", "orig-1", 5*time.Second)
			if tc.ok && err != nil {
				t.Fatalf("got %v, want nil", err)
			}
			if !tc.ok && err == nil {
				t.Fatal("want an error, got nil")
			}
			if len(asked) != 0 {
				t.Fatalf("a reply sent %q", <-asked)
			}
		})
	}
}

func editEventJSON(t *testing.T, msgID, text string, editedAt int64) json.RawMessage {
	t.Helper()
	raw, err := json.Marshal(map[string]any{
		"msg_id": msgID, "chat_id": "chat-a", "direction": "in", "edited_at": editedAt,
		"body": map[string]any{"text": text},
	})
	if err != nil {
		t.Fatal(err)
	}
	return raw
}

func outJSON(t *testing.T, raw json.RawMessage) json.RawMessage {
	t.Helper()
	var ev map[string]any
	if err := json.Unmarshal(raw, &ev); err != nil {
		t.Fatal(err)
	}
	ev["direction"] = "out"
	out, err := json.Marshal(ev)
	if err != nil {
		t.Fatal(err)
	}
	return out
}

func TestAwaitRow_OtherRefusalFails(t *testing.T) {
	dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
		f, err := sess.Recv()
		if err != nil {
			return
		}
		refused, _ := ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "internal"})
		_ = sess.Send(refused)
		<-ctx.Done()
	})
	defer cancel()
	h := connectHub(t, dir, addr)

	ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancelCtx()
	start := time.Now()
	err := awaitEdit(ctx, h, "msg-1", "new", 3*time.Second)
	if err == nil || !strings.Contains(err.Error(), "internal") {
		t.Fatalf("got %v, want a refusal with its code", err)
	}
	if took := time.Since(start); took > time.Second {
		t.Fatalf("took %s; a refusal fails at once", took)
	}
}

func TestAwaitEdit(t *testing.T) {
	for _, tc := range []struct {
		name    string
		inspect json.RawMessage
		push    json.RawMessage
		ok      bool
	}{
		{"inspected", editEventJSON(t, "msg-1", "new", 7), nil, true},
		{"pushed", editEventJSON(t, "msg-1", "old", 0), editEventJSON(t, "msg-1", "new", 7), true},
		{"other text", editEventJSON(t, "msg-1", "old", 0), editEventJSON(t, "msg-1", "else", 7), false},
		{"not edited", editEventJSON(t, "msg-1", "new", 0), nil, false},
		{"out", outJSON(t, editEventJSON(t, "msg-1", "new", 7)), nil, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
				f, err := sess.Recv()
				if err != nil {
					return
				}
				reply, _ := ipc.NewFrame(ipc.FrameEventInspected, f.ID, ipc.EventInspectedResponse{Event: tc.inspect})
				_ = sess.Send(reply)
				if tc.push != nil {
					push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: tc.push})
					_ = sess.Send(push)
				}
				<-ctx.Done()
			})
			defer cancel()
			h := connectHub(t, dir, addr)

			ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancelCtx()
			err := awaitEdit(ctx, h, "msg-1", "new", 500*time.Millisecond)
			if tc.ok && err != nil {
				t.Fatalf("got %v, want nil", err)
			}
			if !tc.ok && err == nil {
				t.Fatal("want an error, got nil")
			}
		})
	}
}

func deleteEventJSON(t *testing.T, msgID string, deletedAt int64) json.RawMessage {
	t.Helper()
	ev := map[string]any{"msg_id": msgID, "chat_id": "chat-a", "direction": "in"}
	if deletedAt > 0 {
		ev["deleted_at"] = deletedAt
	}
	raw, err := json.Marshal(ev)
	if err != nil {
		t.Fatal(err)
	}
	return raw
}

func TestAwaitDelete(t *testing.T) {
	for _, tc := range []struct {
		name    string
		inspect json.RawMessage
		push    json.RawMessage
		ok      bool
	}{
		{"inspected", deleteEventJSON(t, "msg-1", 7), nil, true},
		{"pushed", deleteEventJSON(t, "msg-1", 0), deleteEventJSON(t, "msg-1", 7), true},
		{"other row", deleteEventJSON(t, "msg-1", 0), deleteEventJSON(t, "msg-2", 7), false},
		{"not deleted", deleteEventJSON(t, "msg-1", 0), nil, false},
		{"out", outJSON(t, deleteEventJSON(t, "msg-1", 7)), nil, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
				f, err := sess.Recv()
				if err != nil {
					return
				}
				reply, _ := ipc.NewFrame(ipc.FrameEventInspected, f.ID, ipc.EventInspectedResponse{Event: tc.inspect})
				_ = sess.Send(reply)
				if tc.push != nil {
					push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: tc.push})
					_ = sess.Send(push)
				}
				<-ctx.Done()
			})
			defer cancel()
			h := connectHub(t, dir, addr)

			ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancelCtx()
			err := awaitDelete(ctx, h, "msg-1", 500*time.Millisecond)
			if tc.ok && err != nil {
				t.Fatalf("got %v, want nil", err)
			}
			if !tc.ok && err == nil {
				t.Fatal("want an error, got nil")
			}
		})
	}
}

func reactionEventJSON(t *testing.T, msgID, kind, target, emoji string) json.RawMessage {
	t.Helper()
	ev := map[string]any{"msg_id": msgID, "chat_id": "chat-a", "direction": "in", "kind": kind}
	if target != "" {
		ev["body"] = map[string]any{"target_msg_id": target, "emoji": emoji, "at": 7}
	}
	raw, err := json.Marshal(ev)
	if err != nil {
		t.Fatal(err)
	}
	return raw
}

func TestAwaitReaction(t *testing.T) {
	want := reactionEventJSON(t, "rx-1", "reaction", "msg-1", "👍")
	for _, tc := range []struct {
		name    string
		inspect json.RawMessage
		push    json.RawMessage
		ok      bool
	}{
		{"inspected", want, nil, true},
		{"pushed", nil, want, true},
		{"other target", reactionEventJSON(t, "rx-1", "reaction", "msg-2", "👍"), nil, false},
		{"other emoji", nil, reactionEventJSON(t, "rx-1", "reaction", "msg-1", "❤"), false},
		{"other row", nil, reactionEventJSON(t, "rx-2", "reaction", "msg-1", "👍"), false},
		{"not a reaction", reactionEventJSON(t, "rx-1", "text", "msg-1", "👍"), nil, false},
		{"out", outJSON(t, want), nil, false},
		{"none", nil, nil, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
				f, err := sess.Recv()
				if err != nil {
					return
				}
				reply, _ := ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "not_found"})
				if tc.inspect != nil {
					reply, _ = ipc.NewFrame(ipc.FrameEventInspected, f.ID, ipc.EventInspectedResponse{Event: tc.inspect})
				}
				_ = sess.Send(reply)
				if tc.push != nil {
					push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: tc.push})
					_ = sess.Send(push)
				}
				<-ctx.Done()
			})
			defer cancel()
			h := connectHub(t, dir, addr)

			ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancelCtx()
			err := awaitReaction(ctx, h, "rx-1", "msg-1", "👍", 500*time.Millisecond)
			if tc.ok && err != nil {
				t.Fatalf("got %v, want nil", err)
			}
			if !tc.ok && err == nil {
				t.Fatal("want an error, got nil")
			}
		})
	}
}

func fileEventJSON(t *testing.T, msgID, state, caption string) json.RawMessage {
	t.Helper()
	raw, err := json.Marshal(map[string]any{
		"msg_id": msgID, "chat_id": "chat-a", "direction": "in", "kind": "file",
		"body": map[string]any{"name": "a.txt", "size": 9, "state": state, "caption": caption},
	})
	if err != nil {
		t.Fatal(err)
	}
	return raw
}

func TestAwaitFile(t *testing.T) {
	want := fileEventJSON(t, "msg-1", "ready", "e2e caption")
	for _, tc := range []struct {
		name    string
		inspect json.RawMessage
		push    json.RawMessage
		ok      bool
	}{
		{"inspected", want, nil, true},
		{"pushed", fileEventJSON(t, "msg-1", "receiving", "e2e caption"), want, true},
		{"other row", nil, fileEventJSON(t, "msg-2", "ready", "e2e caption"), false},
		{"not ready", fileEventJSON(t, "msg-1", "receiving", "e2e caption"), nil, false},
		{"out", outJSON(t, want), nil, false},
		{"none", nil, nil, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
				f, err := sess.Recv()
				if err != nil {
					return
				}
				reply, _ := ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "not_found"})
				if tc.inspect != nil {
					reply, _ = ipc.NewFrame(ipc.FrameEventInspected, f.ID, ipc.EventInspectedResponse{Event: tc.inspect})
				}
				_ = sess.Send(reply)
				if tc.push != nil {
					push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: tc.push})
					_ = sess.Send(push)
				}
				<-ctx.Done()
			})
			defer cancel()
			h := connectHub(t, dir, addr)

			ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancelCtx()
			caption, err := awaitFile(ctx, h, "msg-1", 500*time.Millisecond)
			if tc.ok && (err != nil || caption != "e2e caption") {
				t.Fatalf("got %q, %v; want the caption", caption, err)
			}
			if !tc.ok && err == nil {
				t.Fatal("want an error, got nil")
			}
		})
	}
}

func TestAwaitFile_RetriesFailed(t *testing.T) {
	gap, most := fileRetryGap, fileRetryMax
	t.Cleanup(func() { fileRetryGap, fileRetryMax = gap, most })
	fileRetryGap, fileRetryMax = 20*time.Millisecond, 5

	failed := fileEventJSON(t, "msg-1", "failed_transient", "e2e caption")
	ready := fileEventJSON(t, "msg-1", "ready", "e2e caption")
	for _, tc := range []struct {
		name    string
		recover bool
		retries int32
	}{
		{"recovers", true, 1},
		{"stays failed", false, 5},
	} {
		t.Run(tc.name, func(t *testing.T) {
			var retries atomic.Int32
			dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
				f, err := sess.Recv()
				if err != nil {
					return
				}
				reply, _ := ipc.NewFrame(ipc.FrameEventInspected, f.ID, ipc.EventInspectedResponse{Event: failed})
				_ = sess.Send(reply)
				for {
					f, err := sess.Recv()
					if err != nil {
						return
					}
					if f.Type != ipc.FrameRetryFiles {
						continue
					}
					retries.Add(1)
					res, _ := ipc.NewFrame(ipc.FrameRetryFilesResponse, f.ID, ipc.RetryFilesResponse{Enqueued: 1})
					_ = sess.Send(res)
					next := failed
					if tc.recover {
						next = ready
					}
					push, _ := ipc.NewFrame(ipc.FrameTimelineEvent, "", ipc.TimelineEventPayload{Event: next})
					_ = sess.Send(push)
				}
			})
			defer cancel()
			h := connectHub(t, dir, addr)

			ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancelCtx()
			caption, err := awaitFile(ctx, h, "msg-1", 500*time.Millisecond)
			if tc.recover && (err != nil || caption != "e2e caption") {
				t.Fatalf("got %q, %v; want the caption", caption, err)
			}
			if !tc.recover && (err == nil || !strings.Contains(err.Error(), "timeout")) {
				t.Fatalf("got %v, want the timeout error", err)
			}
			if got := retries.Load(); got != tc.retries {
				t.Fatalf("retry_files sent %d times, want %d", got, tc.retries)
			}
		})
	}
}

func TestHub_FanOutToSubscribers(t *testing.T) {
	dir, addr, cancel := spinDaemon(t)
	defer cancel()

	c, err := ipcclient.New(ipcclient.Config{FrontendDir: dir, Addr: addr, ClientName: "test"})
	if err != nil {
		t.Fatal(err)
	}
	defer c.Close()
	go func() { _ = c.Run() }()
	h := NewHub(c)

	sub1, cancel1 := h.Subscribe()
	defer cancel1()
	sub2, cancel2 := h.Subscribe()
	defer cancel2()

	for i, sub := range []<-chan ipc.Frame{sub1, sub2} {
		select {
		case f := <-sub:
			if f.Type != ipc.FrameWelcome {
				t.Fatalf("subscriber %d got %q, want welcome", i, f.Type)
			}
		case <-time.After(5 * time.Second):
			t.Fatalf("subscriber %d: no frame within 5s", i)
		}
	}
}

func TestHub_SendRefusedWhenNotConnected(t *testing.T) {
	dir := t.TempDir()
	if _, err := ipc.LoadOrCreateTLS(dir); err != nil {
		t.Fatal(err)
	}
	if _, err := ipc.LoadOrCreateToken(dir); err != nil {
		t.Fatal(err)
	}
	c, err := ipcclient.New(ipcclient.Config{FrontendDir: dir, Addr: "127.0.0.1:1", ClientName: "test"})
	if err != nil {
		t.Fatal(err)
	}
	h := NewHub(c)
	if _, err := h.Send(ipc.FrameSendText, ipc.SendTextRequest{PeerID: "x", Text: "hi"}); err == nil {
		t.Fatal("want a refusal, got nil (client was never connected)")
	}
}

func TestReplyToMatchesOnlyItsID(t *testing.T) {
	cases := []struct {
		name string
		f    ipc.Frame
		want bool
	}{
		{"own reply", ipc.Frame{Type: ipc.FrameTextSent, ID: "peer-2"}, true},
		{"own error", ipc.Frame{Type: ipc.FrameError, ID: "peer-2"}, true},
		{"late reply to an earlier send", ipc.Frame{Type: ipc.FrameTextSent, ID: "peer-1"}, false},
		{"late error to an earlier send", ipc.Frame{Type: ipc.FrameError, ID: "peer-1"}, false},
		{"other type, own id", ipc.Frame{Type: ipc.FramePairOnionStarted, ID: "peer-2"}, false},
	}
	for _, c := range cases {
		if got := replyTo(c.f, "peer-2", ipc.FrameTextSent); got != c.want {
			t.Errorf("%s: replyTo = %v, want %v", c.name, got, c.want)
		}
	}
}
