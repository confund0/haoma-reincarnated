package drive

import (
	"context"
	"encoding/json"
	"testing"
	"time"

	"haoma-frontend/internal/ipc"
)

func callPush(t *testing.T, callID, direction, status string) ipc.Frame {
	t.Helper()
	f, err := ipc.NewFrame(ipc.FrameCallStateChanged, "", ipc.CallStateChangedPayload{
		Call: ipc.CallEntry{CallID: callID, Direction: direction, Status: status},
	})
	if err != nil {
		t.Fatal(err)
	}
	return f
}

func TestAwaitRinging_WatchesUntilRinging(t *testing.T) {
	sub := make(chan ipc.Frame, 4)
	sub <- callPush(t, "other", "in", "ringing")
	sub <- callPush(t, "call-1", "out", "ringing")
	sub <- callPush(t, "call-1", "in", "offered")
	sub <- callPush(t, "call-1", "in", "ringing")
	if err := awaitRinging(context.Background(), sub, "call-1", time.Second); err != nil {
		t.Fatalf("got %v, want nil", err)
	}
	if len(sub) != 0 {
		t.Fatalf("%d pushes left, want the wait to read up to the ringing one", len(sub))
	}
}

func TestAwaitRinging_Timeout(t *testing.T) {
	sub := make(chan ipc.Frame, 1)
	sub <- callPush(t, "call-1", "in", "rejected")
	if err := awaitRinging(context.Background(), sub, "call-1", 50*time.Millisecond); err == nil {
		t.Fatal("want a timeout error, got nil")
	}
}

func TestAwaitEnded_WatchesUntilEnded(t *testing.T) {
	sub := make(chan ipc.Frame, 3)
	sub <- callPush(t, "other", "in", "ended")
	sub <- callPush(t, "call-1", "in", "accepted")
	sub <- callPush(t, "call-1", "in", "ended")
	if err := awaitEnded(context.Background(), sub, "call-1", time.Second); err != nil {
		t.Fatalf("got %v, want nil", err)
	}
	if len(sub) != 0 {
		t.Fatalf("%d pushes left, want the wait to read up to the ended one", len(sub))
	}
}

func TestAwaitEnded_Timeout(t *testing.T) {
	sub := make(chan ipc.Frame, 1)
	sub <- callPush(t, "other", "in", "ended")
	if err := awaitEnded(context.Background(), sub, "call-1", 50*time.Millisecond); err == nil {
		t.Fatal("want a timeout error, got nil")
	}
}

func TestDeclineAndAnswer(t *testing.T) {
	for _, tc := range []struct {
		action string
		call   func(context.Context, *Hub, string) error
	}{
		{ipc.CallActionReject, Decline},
		{ipc.CallActionAccept, Answer},
	} {
		testRespondCall(t, tc.action, tc.call)
	}
}

func testRespondCall(t *testing.T, action string, call func(context.Context, *Hub, string) error) {
	t.Helper()
	for _, refuse := range []bool{false, true} {
		reqs := make(chan ipc.RespondCallRequest, 1)
		dir, addr, cancel := spinDaemonOn(t, func(ctx context.Context, sess *ipc.Session) {
			f, err := sess.Recv()
			if err != nil || f.Type != ipc.FrameRespondCall {
				return
			}
			var req ipc.RespondCallRequest
			_ = json.Unmarshal(f.Payload, &req)
			reqs <- req
			var reply ipc.Frame
			if refuse {
				reply, err = ipc.NewFrame(ipc.FrameError, f.ID, ipc.ErrorPayload{Code: "unknown_call"})
			} else {
				reply, err = ipc.NewFrame(ipc.FrameCallResponded, f.ID,
					ipc.CallRespondedResponse{CallID: req.CallID, Status: req.Action})
			}
			if err == nil {
				_ = sess.Send(reply)
			}
			<-ctx.Done()
		})
		h := connectHub(t, dir, addr)
		ctx, cancelCtx := context.WithTimeout(context.Background(), 5*time.Second)
		err := call(ctx, h, "call-1")
		cancelCtx()
		cancel()
		if refuse {
			if err == nil {
				t.Fatalf("%s, an error frame: want an error, got nil", action)
			}
			continue
		}
		if err != nil {
			t.Fatalf("%s: got %v, want nil", action, err)
		}
		if req := <-reqs; req.CallID != "call-1" || req.Action != action {
			t.Fatalf("sent %+v, want call-1 %s", req, action)
		}
	}
}
