package main

import (
	"bufio"
	"bytes"
	"context"
	"fmt"
	"image/png"
	"io"
	"os"
	"strings"
	"testing"
	"time"
)

type askRig struct {
	asksW   *os.File
	answers *bufio.Scanner
	done    chan struct{}
}

func startAskRig(t *testing.T, handle askHandler) (*askRig, context.CancelFunc) {
	t.Helper()
	asksR, asksW, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	answersR, answersW, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithCancel(context.Background())
	r := &askRig{asksW: asksW, answers: bufio.NewScanner(answersR), done: make(chan struct{})}
	go func() {
		defer close(r.done)
		serveAsks(ctx, asksR, answersW, func(string, string) {}, handle)
	}()
	return r, cancel
}

func (r *askRig) ask(t *testing.T, line string) string {
	t.Helper()
	if _, err := io.WriteString(r.asksW, line+"\n"); err != nil {
		t.Fatal(err)
	}
	if !r.answers.Scan() {
		t.Fatalf("no answer to %q", line)
	}
	return r.answers.Text()
}

func TestSplitAsk(t *testing.T) {
	cases := []struct{ line, verb, rest string }{
		{"pair a b c", "pair", "a b c"},
		{"send 1", "send", "1"},
		{"ping", "ping", ""},
		{"", "", ""},
		{"  ", "", ""},
	}
	for _, c := range cases {
		verb, rest := splitAsk(c.line)
		if verb != c.verb || rest != c.rest {
			t.Errorf("splitAsk(%q) = %q, %q; want %q, %q", c.line, verb, rest, c.verb, c.rest)
		}
	}
}

func TestServeAsks_AskAnswer(t *testing.T) {
	r, cancel := startAskRig(t, func(_ context.Context, verb, rest string) string {
		return fmt.Sprintf("%s-ok %s", verb, rest)
	})
	defer cancel()

	if got := r.ask(t, "pair a b c"); got != "pair-ok a b c" {
		t.Fatalf("got %q", got)
	}
}

func TestServeAsks_UnknownAndBadAsk(t *testing.T) {
	r, cancel := startAskRig(t, func(_ context.Context, verb, _ string) string {
		return fmt.Sprintf("fail %s unknown ask", verb)
	})
	defer cancel()

	if got := r.ask(t, "frobnicate"); got != "fail frobnicate unknown ask" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_JoinBadAsk(t *testing.T) {
	d := &driver{}
	for _, rest := range []string{"", "acid bolt cleat", "a b c d e f g h"} {
		if got := d.handlePeerAsk(context.Background(), "join", rest); got != "fail join bad ask" {
			t.Fatalf("join %q: got %q", rest, got)
		}
	}
}

func TestMaskAsk(t *testing.T) {
	cases := []struct{ line, want string }{
		{"join acid bolt cleat dent fable gown junky", "join <words>"},
		{"  join acid", "join <words>"},
		{"joined peer-1", "joined peer-1"},
		{"send 1", "send 1"},
		{"fail join bad ask", "fail join bad ask"},

		{"link 2468 1357 acid bolt cleat dent fable gown junky", "link <pins> <words>"},
		{"linked peer-2", "linked peer-2"},

		{"gotedit msg-1 new words here", "gotedit msg-1 <text>"},
		{"gotedit msg-1 x", "gotedit msg-1 <text>"},

		{"gotedit msg-1", "gotedit msg-1"},

		{"gotfile e2e caption", "gotfile <caption>"},
		{"got-file msg-1", "got-file msg-1"},
	}
	for _, c := range cases {
		if got := maskAsk(c.line); got != c.want {
			t.Errorf("maskAsk(%q) = %q; want %q", c.line, got, c.want)
		}
	}
}

func TestHandlePeerAsk_LinkBadAsk(t *testing.T) {
	d := &driver{}
	words := "acid bolt cleat dent fable gown junky"
	cases := []struct{ rest, want string }{
		{"", "fail link bad ask"},
		{"2468 1357 acid bolt", "fail link bad ask"},
		{"2468 " + words, "fail link bad ask"},
		{"24x8 1357 " + words, "fail link bad pin"},
		{"2468 135 " + words, "fail link bad pin"},
		{"2468 1357 " + words, "fail link the sibling is not up"},
	}
	for _, c := range cases {
		if got := d.handlePeerAsk(context.Background(), "link", c.rest); got != c.want {
			t.Fatalf("link %q: got %q, want %q", c.rest, got, c.want)
		}
	}
}

func TestHandlePeerAsk_SendNotPaired(t *testing.T) {
	d := &driver{}
	got := d.handlePeerAsk(context.Background(), "send", "1")
	if got != "fail send not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_ReadBadAsk(t *testing.T) {
	d := &driver{}
	got := d.handlePeerAsk(context.Background(), "read", "  ")
	if got != "fail read bad ask" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_ReadNotPaired(t *testing.T) {
	d := &driver{}
	got := d.handlePeerAsk(context.Background(), "read", "msg-1")
	if got != "fail read not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_GotBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	if got := d.handlePeerAsk(context.Background(), "got", "  "); got != "fail got bad ask" {
		t.Fatalf("got %q", got)
	}
	if got := d.handlePeerAsk(context.Background(), "got", "msg-1"); got != "fail got not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_GotReplyBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	for _, rest := range []string{"", "msg-1", "msg-1 orig extra"} {
		if got := d.handlePeerAsk(context.Background(), "gotreply", rest); got != "fail gotreply bad ask" {
			t.Fatalf("%q: got %q", rest, got)
		}
	}
	if got := d.handlePeerAsk(context.Background(), "gotreply", "msg-1 orig"); got != "fail gotreply not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_GotEditBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	for _, rest := range []string{"", "msg-1", "  msg-1   "} {
		if got := d.handlePeerAsk(context.Background(), "gotedit", rest); got != "fail gotedit bad ask" {
			t.Fatalf("%q: got %q", rest, got)
		}
	}
	if got := d.handlePeerAsk(context.Background(), "gotedit", "msg-1 notes edit 1"); got != "fail gotedit not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_GotDeleteBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	for _, rest := range []string{"", "   ", "msg-1 more", "msg-1\tmore"} {
		if got := d.handlePeerAsk(context.Background(), "gotdelete", rest); got != "fail gotdelete bad ask" {
			t.Fatalf("%q: got %q", rest, got)
		}
	}
	if got := d.handlePeerAsk(context.Background(), "gotdelete", " msg-1 "); got != "fail gotdelete not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_GotReactionBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	for _, rest := range []string{"", "   ", "rx-1", "rx-1 msg-1", "rx-1 msg-1 👍 more"} {
		if got := d.handlePeerAsk(context.Background(), "gotreaction", rest); got != "fail gotreaction bad ask" {
			t.Fatalf("%q: got %q", rest, got)
		}
	}
	if got := d.handlePeerAsk(context.Background(), "gotreaction", " rx-1 msg-1 👍 "); got != "fail gotreaction not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_SendFileBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	if got := d.handlePeerAsk(context.Background(), "send-file", "x"); got != "fail send-file bad ask" {
		t.Fatalf("got %q", got)
	}
	if got := d.handlePeerAsk(context.Background(), "send-file", " "); got != "fail send-file not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_SendImageBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	if got := d.handlePeerAsk(context.Background(), "send-image", "x"); got != "fail send-image bad ask" {
		t.Fatalf("got %q", got)
	}
	if got := d.handlePeerAsk(context.Background(), "send-image", " "); got != "fail send-image not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestHandlePeerAsk_GotFileBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	for _, rest := range []string{"", "   ", "msg-1 more"} {
		if got := d.handlePeerAsk(context.Background(), "got-file", rest); got != "fail got-file bad ask" {
			t.Fatalf("%q: got %q", rest, got)
		}
	}
	if got := d.handlePeerAsk(context.Background(), "got-file", " msg-1 "); got != "fail got-file not paired" {
		t.Fatalf("got %q", got)
	}
}

func TestE2eImagePNG_Decodes(t *testing.T) {
	data, err := e2eImagePNG()
	if err != nil {
		t.Fatal(err)
	}
	img, err := png.Decode(bytes.NewReader(data))
	if err != nil {
		t.Fatal(err)
	}
	if b := img.Bounds(); b.Dx() != e2eImageWidth || b.Dy() != e2eImageHeight {
		t.Fatalf("size %dx%d", b.Dx(), b.Dy())
	}
}

func TestHandlePeerAsk_Unknown(t *testing.T) {
	d := &driver{}
	got := d.handlePeerAsk(context.Background(), "frobnicate", "")
	if got != "fail frobnicate unknown ask" {
		t.Fatalf("got %q", got)
	}
}

func TestServeAsks_EOFEndsLoop(t *testing.T) {
	r, cancel := startAskRig(t, func(context.Context, string, string) string { return "ok" })
	defer cancel()
	r.asksW.Close()
	select {
	case <-r.done:
	case <-time.After(2 * time.Second):
		t.Fatal("serveAsks did not end on EOF")
	}
}

func TestServeAsks_CtxCancelEndsBlockedHandler(t *testing.T) {
	unblocked := make(chan struct{})
	asksR, asksW, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	answersR, answersW, err := os.Pipe()
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan struct{})
	go func() {
		defer close(done)
		serveAsks(ctx, asksR, answersW, func(string, string) {}, func(ctx context.Context, _, _ string) string {
			<-ctx.Done()
			close(unblocked)
			return "fail x interrupted"
		})
	}()

	if _, err := io.WriteString(asksW, "pair a b c\n"); err != nil {
		t.Fatal(err)
	}
	time.Sleep(20 * time.Millisecond)
	cancel()

	select {
	case <-unblocked:
	case <-time.After(2 * time.Second):
		t.Fatal("the blocked handler did not see ctx cancellation")
	}

	asksW.Close()
	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatal("serveAsks did not end after its handler returned")
	}

	b := make([]byte, 64)
	answersR.SetReadDeadline(time.Now().Add(time.Second))
	n, _ := answersR.Read(b)
	if got := strings.TrimSpace(string(b[:n])); got != "fail x interrupted" {
		t.Fatalf("answer = %q", got)
	}
}

func TestAskPipesStopWithTheWriteEndHeld(t *testing.T) {
	p, err := openAskPipes()
	if err != nil {
		t.Fatal(err)
	}
	p.serve(context.Background(), func(string, string) {}, func(_ context.Context, verb, _ string) string {
		return verb + " ok"
	})
	stopped := make(chan struct{})
	go func() {
		p.stop()
		close(stopped)
	}()
	select {
	case <-stopped:
	case <-time.After(2 * time.Second):
		t.Fatal("stop did not end the serve loop while the asks' write end was held")
	}
}

func TestHandlePeerAsk_CallAsksBadAskAndNotPaired(t *testing.T) {
	d := &driver{}
	for _, verb := range []string{"ringing", "decline", "answer", "ended"} {
		if got := d.handlePeerAsk(context.Background(), verb, "  "); got != "fail "+verb+" bad ask" {
			t.Errorf("%s with no call_id: got %q", verb, got)
		}
		if got := d.handlePeerAsk(context.Background(), verb, "call-1"); got != "fail "+verb+" not paired" {
			t.Errorf("%s before a pair: got %q", verb, got)
		}
	}
}
