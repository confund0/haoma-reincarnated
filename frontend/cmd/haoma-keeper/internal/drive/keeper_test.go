package drive

import (
	"slices"
	"strings"
	"testing"
)

func TestMaskLine(t *testing.T) {
	in := `{"args":{"passphrase":"good-girls-go-to-heaven"},"id":"k1-3","verb":"unlock"}`
	got := MaskLine(in)
	if strings.Contains(got, "good-girls") || !strings.Contains(got, `"passphrase":"***"`) || !strings.Contains(got, `"verb":"unlock"`) {
		t.Fatalf("masked %s", got)
	}
	got = MaskLine(`{"args":{"pin":"78963"},"id":"k1-2","verb":"check_pin"}`)
	if strings.Contains(got, "78963") || !strings.Contains(got, `"pin":"***"`) {
		t.Fatalf("masked %s", got)
	}
	plain := `{"args":{"mode":"hard-lock"},"id":"k1-9","verb":"lock"}`
	if got := MaskLine(plain); got != plain {
		t.Fatalf("a line with no secret changed: %s", got)
	}
	if got := MaskLine("garbage 78963"); got != "<not JSON>" {
		t.Fatalf("a line that is not JSON reached the log: %s", got)
	}
}

func TestMatch(t *testing.T) {
	ev, err := ParseLine(`{"event":"mode_changed","mode":"soft-lock","reason":"idle"}`)
	if err != nil {
		t.Fatal(err)
	}
	if err := MatchEvent(ev, "mode_changed", map[string]any{"mode": "soft-lock", "reason": "idle"}); err != nil {
		t.Fatal(err)
	}
	if err := MatchEvent(ev, "mode_changed", map[string]any{"mode": "safe-lock"}); err == nil {
		t.Fatal("a wrong mode matched")
	}
	if err := MatchEvent(ev, "started", nil); err == nil {
		t.Fatal("a wrong event matched")
	}
	ok, _ := ParseLine(`{"id":"k1-1","ok":true,"match":true}`)
	if err := MatchReply(ok, "k1-1"); err != nil {
		t.Fatal(err)
	}
	if err := MatchReply(ok, "k1-2"); err == nil {
		t.Fatal("a reply to another id matched")
	}
	refused, _ := ParseLine(`{"id":"k1-1","ok":false,"code":"locked"}`)
	if err := MatchReply(refused, "k1-1"); err == nil || !strings.Contains(err.Error(), "locked") {
		t.Fatalf("a refusal matched or lost its code: %v", err)
	}

	if err := MatchReply(ev, "k1-1"); err == nil {
		t.Fatal("an event matched as a reply")
	}
	if _, err := ParseLine("not json"); err == nil {
		t.Fatal("a line that is not JSON parsed")
	}
}

func TestKeeperArgs(t *testing.T) {
	got := KeeperArgs("/r/bin", "/r/cfg", "/r/keeper.log", "/usr/bin/tor")
	want := []string{
		"--cfg-dir", "/r/cfg", "--log-level", "debug", "--log-file", "/r/keeper.log",
		"--haomad-bin", BinPath("/r/bin", "haomad"), "--haoma-bin", BinPath("/r/bin", "haoma"),
		"--haoma-vault-bin", BinPath("/r/bin", "haoma-vault"), "--tor-bin", "/usr/bin/tor",
	}
	if !slices.Equal(got, want) {
		t.Fatalf("got %q", got)
	}
}

func TestReachOf(t *testing.T) {
	l, _ := ParseLine(`{"id":"k1-4","ok":true,"api_addr":"127.0.0.1:4000","cert_path":"/c","token_path":"/t"}`)
	r, err := ReachOf(l)
	if err != nil || r != (Reach{"127.0.0.1:4000", "/c", "/t"}) {
		t.Fatalf("%+v %v", r, err)
	}
	l, _ = ParseLine(`{"id":"k1-4","ok":true}`)
	if _, err := ReachOf(l); err == nil {
		t.Fatal("a reply without an address was taken")
	}
}
