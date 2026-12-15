//go:build unix

package main

import (
	"bytes"
	"os"
	"path/filepath"
	"testing"

	"haoma-frontend/internal/vault"
)

func (h *harness) readNoticeSnoozeReply(id string) map[string]any {
	h.t.Helper()
	h.send(id, "read_settings", nil)
	m := h.expectOK(id)
	got, ok := m["notice_snooze"].(map[string]any)
	if !ok {
		h.t.Fatalf("read_settings notice_snooze %v", m["notice_snooze"])
	}
	return got
}

func (h *harness) writeNoticeSnoozeOK(id string, notices []string, until, step int) map[string]any {
	h.t.Helper()
	h.send(id, "write_notice_snooze", map[string]any{"notices": notices, "until": until, "step": step})
	m := h.expectOK(id)
	got, ok := m["notice_snooze"].(map[string]any)
	if !ok {
		h.t.Fatalf("write_notice_snooze reply %v", m)
	}
	return got
}

func entry(m map[string]any, notice string) (until, step float64) {
	e, ok := m[notice].(map[string]any)
	if !ok {
		return -1, -1
	}
	u, _ := e["until"].(float64)
	s, _ := e["step"].(float64)
	return u, s
}

func TestWriteNoticeSnoozeRoundTrip(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")

	got := h.writeNoticeSnoozeOK("k-2", []string{"low-battery", "no-disk"}, 1000, 2)
	for _, notice := range []string{"low-battery", "no-disk"} {
		if u, s := entry(got, notice); u != 1000 || s != 2 {
			t.Fatalf("reply entry %s %v %v, want 1000 2", notice, u, s)
		}
	}

	read := h.readNoticeSnoozeReply("k-3")
	if u, s := entry(read, "low-battery"); u != 1000 || s != 2 {
		t.Fatalf("read_settings entry %v %v, want 1000 2", u, s)
	}

	got2 := h.writeNoticeSnoozeOK("k-4", []string{"no-tor"}, 2000, 1)
	if u, s := entry(got2, "low-battery"); u != 1000 || s != 2 {
		t.Fatalf("second write lost the first entry: %v %v", u, s)
	}
	if u, s := entry(got2, "no-tor"); u != 2000 || s != 1 {
		t.Fatalf("second entry %v %v, want 2000 1", u, s)
	}
}

func TestWriteNoticeSnoozeSurvivesLock(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.writeNoticeSnoozeOK("k-2", []string{"low-battery"}, 1000, 2)

	h.send("k-3", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("k-3")
	h.unlock("k-4")

	read := h.readNoticeSnoozeReply("k-5")
	if u, s := entry(read, "low-battery"); u != 1000 || s != 2 {
		t.Fatalf("entry after lock/unlock %v %v, want 1000 2", u, s)
	}
}

func TestWriteNoticeSnoozeRefused(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.IdleAction = "soft-lock" }})
	h.started()
	h.send("k-1", "write_notice_snooze", map[string]any{"notices": []string{"low-battery"}, "until": 1000, "step": 1})
	h.expectFail("k-1", codeLocked)

	h.unlock("k-2")

	one := []string{"low-battery"}
	many := make([]string, maxSnoozedNotices+1)
	for i := range many {
		many[i] = "n" + string(rune('a'+i%26)) + string(rune('a'+i/26))
	}
	for i, c := range []struct {
		args map[string]any
		code string
	}{
		{map[string]any{"until": 1000, "step": 1}, codeBadRequest},
		{map[string]any{"notices": "low-battery", "until": 1000, "step": 1}, codeBadRequest},
		{map[string]any{"notices": []any{5}, "until": 1000, "step": 1}, codeBadRequest},
		{map[string]any{"notices": []string{}, "until": 1000, "step": 1}, codeBadRequest},
		{map[string]any{"notices": one, "step": 1}, codeBadRequest},
		{map[string]any{"notices": one, "until": 1000}, codeBadRequest},
		{map[string]any{"notices": []string{"low-battery", "A B"}, "until": 1000, "step": 1}, codeInvalidValue},
		{map[string]any{"notices": many, "until": 1000, "step": 1}, codeInvalidValue},
		{map[string]any{"notices": one, "until": 0, "step": 1}, codeInvalidValue},
		{map[string]any{"notices": one, "until": 1000, "step": 5}, codeInvalidValue},
	} {
		id := "r-" + string(rune('a'+i))
		h.send(id, "write_notice_snooze", c.args)
		h.expectFail(id, c.code)
	}

	read := h.readNoticeSnoozeReply("k-3")
	if len(read) != 0 {
		t.Fatalf("a refused write_notice_snooze stored an entry: %v", read)
	}
}

func TestWriteNoticeSnoozeResealFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	buf := h.k.sess.vault.buf
	copyBefore := bytes.Clone(buf)
	if err := os.WriteFile(filepath.Join(h.root, "vault.enc"), []byte("not a vault"), 0o600); err != nil {
		t.Fatal(err)
	}
	h.send("k-2", "write_notice_snooze", map[string]any{"notices": []string{"low-battery"}, "until": 1000, "step": 1})
	h.expectFail("k-2", codeResealFailed)
	if &h.k.sess.vault.buf[0] != &buf[0] || !bytes.Equal(buf, copyBefore) {
		t.Fatalf("a failed reseal changed the session's bytes")
	}
	if b, _ := os.ReadFile(filepath.Join(h.root, "vault.enc")); string(b) != "not a vault" {
		t.Fatalf("the vault file changed")
	}
}

func TestUnlockPassphraseIsDefault(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	if m := h.unlock("k-1"); m["passphrase_is_default"] != false {
		t.Fatalf("unlock reply with a set passphrase: %v, want passphrase_is_default false", m)
	}

	h2 := newHarness(t, setup{vaultPass: vault.InsecureDefaultPassphrase})
	h2.started()
	h2.send("k-1", "unlock", map[string]any{"passphrase": vault.InsecureDefaultPassphrase})
	h2.expectModeChanged("unlocked", reasonPerson)
	if m := h2.expectOK("k-1"); m["passphrase_is_default"] != true {
		t.Fatalf("unlock reply with the default passphrase: %v, want passphrase_is_default true", m)
	}
}

func TestChangePassphrasePassphraseIsDefault(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")

	h.send("k-2", "change_passphrase", map[string]any{"old": testPass, "new": "x"})
	if m := h.expectOK("k-2"); m["passphrase_is_default"] != false {
		t.Fatalf("change_passphrase to a set passphrase: %v, want passphrase_is_default false", m)
	}

	h.send("k-3", "change_passphrase", map[string]any{"old": "x", "new": vault.InsecureDefaultPassphrase})
	if m := h.expectOK("k-3"); m["passphrase_is_default"] != true {
		t.Fatalf("change_passphrase to the default passphrase: %v, want passphrase_is_default true", m)
	}
}

func TestReadFieldsSayPassphraseIsDefaultTierRule(t *testing.T) {
	for _, c := range []struct {
		payload string
		want    bool
	}{
		{`{}`, true},
		{`{"threat_profile":"power"}`, true},
		{`{"threat_profile":"nobody"}`, false},
		{`{"threat_profile":"power","say_passphrase_is_default":false}`, false},
		{`{"threat_profile":"nobody","say_passphrase_is_default":true}`, true},
	} {
		fields, err := readFields([]byte(c.payload))
		if err != nil {
			t.Fatalf("%s: %v", c.payload, err)
		}
		if fields["say_passphrase_is_default"] != c.want {
			t.Fatalf("%s: say_passphrase_is_default %v, want %v", c.payload, fields["say_passphrase_is_default"], c.want)
		}
	}
}
