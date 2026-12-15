//go:build unix

package main

import (
	"bytes"
	"encoding/base64"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"haoma-frontend/internal/vault"
)

const testNewPIN = "482915"

func (h *harness) checkPIN(id, pin string) bool {
	h.t.Helper()
	h.send(id, "check_pin", map[string]any{"pin": pin})
	return h.expectOK(id)["match"] == true
}

func TestChangePinRekeysAndCopies(t *testing.T) {
	h := newHarness(t, setup{payload: phoneOnly})
	h.started()
	h.unlock("k-1")
	secretsBefore, diskBefore, _ := h.vaultOnDisk()
	h.send("k-2", "change_pin", map[string]any{"old": testPIN, "new": testNewPIN})
	if m := h.expectOK("k-2"); m["vault_copy"] != true {
		t.Fatalf("change_pin reply %v, want vault_copy true", m)
	}
	if !h.checkPIN("k-3", testNewPIN) {
		t.Fatalf("the new PIN does not match")
	}
	if h.checkPIN("k-4", testPIN) {
		t.Fatalf("the old PIN still matches")
	}
	secretsAfter, diskAfter, p := h.vaultOnDisk()
	if p.PIN != testNewPIN {
		t.Fatalf("the vault's pin is %q, want %q", p.PIN, testNewPIN)
	}
	if got := string(h.sessionPayload()["pin"]); got != `"`+testNewPIN+`"` {
		t.Fatalf("the session's pin is %s", got)
	}
	for key, before := range diskBefore {
		if key != "pin" && !bytes.Equal(before, diskAfter[key]) {
			t.Fatalf("%s changed: before %s, after %s", key, before, diskAfter[key])
		}
	}
	for key, before := range secretsBefore {
		if !bytes.Equal(before, secretsAfter[key]) {
			t.Fatalf("secret %s changed", key)
		}
	}
	h.checkNoSecretInLog(append(h.vaultSecrets(), testPIN, testNewPIN)...)
}

func TestChangePinReplacesVaultPin(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PIN = "1111" }})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "change_pin", map[string]any{"old": testPIN, "new": testNewPIN})
	h.expectOK("k-2")
	if n := strings.Count(string(h.k.sess.vault.payload), `"pin"`); n != 1 {
		t.Fatalf("the payload has %d pin keys", n)
	}
	if _, _, p := h.vaultOnDisk(); p.PIN != testNewPIN {
		t.Fatalf("the vault's pin is %q", p.PIN)
	}
}

func TestChangePinRefused(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-1", "change_pin", map[string]any{"old": testPIN, "new": testNewPIN})
	h.expectFail("k-1", codeLocked)
	h.unlock("k-2")
	for i, c := range []struct {
		args map[string]any
		code string
	}{
		{map[string]any{"old": "wrong1", "new": testNewPIN}, codeWrongPIN},
		{map[string]any{"old": "", "new": testNewPIN}, codeWrongPIN},
		{map[string]any{"old": testPIN + "\n", "new": testNewPIN}, codeBadRequest},
		{map[string]any{"old": testPIN + "\r", "new": testNewPIN}, codeBadRequest},
		{map[string]any{"old": testPIN, "new": "123"}, codeInvalidValue},
		{map[string]any{"old": testPIN, "new": "12a45"}, codeInvalidValue},
		{map[string]any{"old": testPIN, "new": " 1234"}, codeInvalidValue},
		{map[string]any{"old": testPIN, "new": strings.Repeat("1", pinMost+1)}, codeInvalidValue},
		{map[string]any{"old": testPIN}, codeBadRequest},
		{map[string]any{"new": testNewPIN}, codeBadRequest},
		{map[string]any{"old": testPIN, "new": 1234}, codeBadRequest},
	} {
		id := "c-" + string(rune('a'+i))
		h.send(id, "change_pin", c.args)
		h.expectFail(id, c.code)
	}
	if !h.checkPIN("k-3", testPIN) {
		t.Fatalf("a refused change_pin changed the sidecar")
	}
	if _, _, p := h.vaultOnDisk(); p.PIN != vault.InsecureDefaultPIN {
		t.Fatalf("a refused change_pin wrote the vault's pin")
	}
}

func TestChangePinVaultCopyFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	if err := os.WriteFile(filepath.Join(h.root, "vault.enc"), []byte("not a vault"), 0o600); err != nil {
		t.Fatal(err)
	}
	h.send("k-2", "change_pin", map[string]any{"old": testPIN, "new": testNewPIN})
	if m := h.expectOK("k-2"); m["vault_copy"] != false {
		t.Fatalf("change_pin reply %v, want vault_copy false", m)
	}
	if !h.checkPIN("k-3", testNewPIN) {
		t.Fatalf("the new PIN does not match")
	}
	if got := string(h.sessionPayload()["pin"]); got != `"`+vault.InsecureDefaultPIN+`"` {
		t.Fatalf("the session took a pin the vault did not save: %s", got)
	}
}

func TestChangePassphrase(t *testing.T) {
	const typed, held = "a new passphrase \t", "a new passphrase"
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	_, diskBefore, _ := h.vaultOnDisk()
	oldPass, oldBuf := h.sessionBuffers()
	h.send("k-2", "change_passphrase", map[string]any{"old": testPass, "new": typed})
	h.expectOK("k-2")
	if string(h.k.sess.passphrase) != held {
		t.Fatalf("the session holds %q", h.k.sess.passphrase)
	}
	if !allZero(oldPass) || !allZero(oldBuf) {
		t.Fatalf("the old passphrase or session bytes were not zeroed")
	}
	if _, err := h.k.vault.unseal("test", []byte(testPass)); !errors.Is(err, errWrongPassphrase) {
		t.Fatalf("the old passphrase still opens the vault: %v", err)
	}
	u, err := h.k.vault.unseal("test", []byte(held))
	if err != nil {
		t.Fatalf("the new passphrase does not open the vault: %v", err)
	}
	var diskAfter map[string]json.RawMessage
	if err := json.Unmarshal(u.payload, &diskAfter); err != nil {
		t.Fatal(err)
	}
	for key, before := range diskBefore {
		if !bytes.Equal(before, diskAfter[key]) {
			t.Fatalf("%s changed", key)
		}
	}
	h.send("k-3", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("k-3")
	h.send("k-4", "unlock", map[string]any{"passphrase": typed})
	h.expectModeChanged("unlocked", reasonPerson)
	h.expectOK("k-4")
	h.checkNoSecretInLog(append(h.vaultSecrets(), held)...)
}

func TestChangePassphraseRefused(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-1", "change_passphrase", map[string]any{"old": testPass, "new": "x"})
	h.expectFail("k-1", codeLocked)
	h.unlock("k-2")
	for i, c := range []struct {
		args map[string]any
		code string
	}{
		{map[string]any{"old": "wrong", "new": "x"}, codeWrongPassphrase},
		{map[string]any{"old": testPass + "x", "new": "x"}, codeWrongPassphrase},
		{map[string]any{"old": testPass, "new": ""}, codeInvalidValue},
		{map[string]any{"old": testPass, "new": " \t "}, codeInvalidValue},
		{map[string]any{"old": testPass, "new": "two\nlines"}, codeInvalidValue},
		{map[string]any{"old": testPass}, codeBadRequest},
		{map[string]any{"new": "x"}, codeBadRequest},
	} {
		id := "c-" + string(rune('a'+i))
		h.send(id, "change_passphrase", c.args)
		h.expectFail(id, c.code)
	}
	if string(h.k.sess.passphrase) != testPass {
		t.Fatalf("a refused change changed the session's passphrase")
	}
	if _, err := h.k.vault.unseal("test", []byte(testPass)); err != nil {
		t.Fatalf("a refused change resealed the vault: %v", err)
	}
}

func TestChangePassphraseCurrentForm(t *testing.T) {
	h := newHarness(t, setup{vaultPass: vault.InsecureDefaultPassphrase})
	h.started()
	h.send("k-1", "unlock", map[string]any{"passphrase": ""})
	h.expectModeChanged("unlocked", reasonPerson)
	h.expectOK("k-1")
	h.send("k-2", "change_passphrase", map[string]any{"old": "  ", "new": testPass})
	h.expectOK("k-2")
	h.send("k-3", "change_passphrase", map[string]any{"old": testPass + "\n", "new": "next"})
	h.expectOK("k-3")
}

func TestChangePassphraseResealFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	before := bytes.Clone(h.k.sess.vault.buf)
	if err := os.WriteFile(filepath.Join(h.root, "vault.enc"), []byte("not a vault"), 0o600); err != nil {
		t.Fatal(err)
	}
	h.send("k-2", "change_passphrase", map[string]any{"old": testPass, "new": "x"})
	h.expectFail("k-2", codeResealFailed)
	if string(h.k.sess.passphrase) != testPass || !bytes.Equal(h.k.sess.vault.buf, before) {
		t.Fatalf("a failed reseal changed the session")
	}
	writeMarker(t, h.root)
	h.send("k-3", "change_passphrase", map[string]any{"old": testPass, "new": "x"})
	h.expectFail("k-3", codeRestorePending)
}

func writePhoneKeys(t *testing.T, root, json string) {
	t.Helper()
	text := base64.StdEncoding.EncodeToString([]byte(json))
	text = text[:8] + "\n" + text[8:] + "\n"
	if err := os.WriteFile(filepath.Join(root, unlockKeysFileName), []byte(text), 0o600); err != nil {
		t.Fatal(err)
	}
}

func readKeysFile(t *testing.T, root string) map[string]string {
	t.Helper()
	raw, err := os.ReadFile(filepath.Join(root, unlockKeysFileName))
	if err != nil {
		t.Fatal(err)
	}
	plain, err := base64.StdEncoding.DecodeString(string(raw))
	if err != nil {
		t.Fatalf("the file is not plain base64: %v", err)
	}
	var obj map[string]string
	if err := json.Unmarshal(plain, &obj); err != nil {
		t.Fatal(err)
	}
	return obj
}

func TestWriteUnlockKeys(t *testing.T) {
	const phone = `{"a":"7","b":"3","c":"9"}`
	h := newHarness(t, setup{before: func(root string) { writePhoneKeys(t, root, phone) }})
	if m := h.expectEvent("started", map[string]any{"mode": "hard-lock"}); m["arm_keys"] != "" {
		t.Fatalf("started arm_keys %v with no key d", m["arm_keys"])
	}
	h.send("k-1", "write_unlock_keys", map[string]any{"arm_keys": "Ctrl+Alt+K"})
	h.expectFail("k-1", codeLocked)
	h.unlock("k-2")
	h.send("k-3", "write_unlock_keys", map[string]any{"arm_keys": "Ctrl+Alt+K"})
	if m := h.expectOK("k-3"); m["arm_keys"] != "Ctrl+Alt+K" {
		t.Fatalf("reply %v", m)
	}
	got := readKeysFile(t, h.root)
	want := map[string]string{"a": "7", "b": "3", "c": "9", "d": "Ctrl+Alt+K"}
	if len(got) != len(want) {
		t.Fatalf("file holds %v", got)
	}
	for k, v := range want {
		if got[k] != v {
			t.Fatalf("file holds %v, want %v", got, want)
		}
	}
	if st, err := os.Stat(filepath.Join(h.root, unlockKeysFileName)); err != nil || st.Mode().Perm() != 0o600 {
		t.Fatalf("file mode %v, %v", st.Mode(), err)
	}
	h.checkNoSecretInLog("Ctrl+Alt+K")

	root, ctl := h.root, h.ctl
	h.closeInput()
	h2 := newHarness(t, setup{root: root, ctl: ctl})

	if m := h2.expectEvent("started", map[string]any{"mode": "safe-lock"}); m["arm_keys"] != "Ctrl+Alt+K" {
		t.Fatalf("started arm_keys %v at the next start", m["arm_keys"])
	}

	h2.checkNoSecretInLog("Ctrl+Alt+K")
	if !strings.Contains(h2.log.String(), "arm_keys_set:true") {
		t.Fatalf("started's log line does not say the arm keys are set")
	}
	h2.unlock("k-1")
	h2.send("k-2", "write_unlock_keys", map[string]any{"arm_keys": ""})
	h2.expectOK("k-2")
	if got := readKeysFile(t, root); len(got) != 3 || got["d"] != "" || got["a"] != "7" {
		t.Fatalf("file holds %v after the default", got)
	}
}

func TestWriteUnlockKeysRefused(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	for i, args := range []map[string]any{
		{"arm_keys": "Ctrl+\x01"},
		{"arm_keys": "Ctrl+\nK"},
		{"arm_keys": strings.Repeat("K", maxArmKeys+1)},
	} {
		id := "c-" + string(rune('a'+i))
		h.send(id, "write_unlock_keys", args)
		h.expectFail(id, codeInvalidValue)
	}
	h.send("k-2", "write_unlock_keys", map[string]any{"arm_keys": 5})
	h.expectFail("k-2", codeBadRequest)
	if _, err := os.Stat(filepath.Join(h.root, unlockKeysFileName)); !errors.Is(err, os.ErrNotExist) {
		t.Fatalf("a refused write made the file: %v", err)
	}
}

func TestUnlockKeysFileBroken(t *testing.T) {
	for _, content := range []string{"not base64 !!", base64.StdEncoding.EncodeToString([]byte("[1,2]")),
		base64.StdEncoding.EncodeToString([]byte(`{"d":5}`))} {
		h := newHarness(t, setup{before: func(root string) {
			if err := os.WriteFile(filepath.Join(root, unlockKeysFileName), []byte(content), 0o600); err != nil {
				t.Fatal(err)
			}
		}})
		if m := h.expectEvent("started", map[string]any{"mode": "hard-lock"}); m["arm_keys"] != "" {
			t.Fatalf("%q: started arm_keys %v", content, m["arm_keys"])
		}
		h.unlock("k-1")
		h.send("k-2", "write_unlock_keys", map[string]any{"arm_keys": "Alt+U"})
		h.expectOK("k-2")
		if got := readKeysFile(t, h.root); got["d"] != "Alt+U" {
			t.Fatalf("%q: file holds %v after a write", content, got)
		}
	}
}

func (h *harness) torPasswordSet(id string) bool {
	h.t.Helper()
	h.send(id, "read_settings", nil)
	return h.expectOK(id)["tor_password_set"] == true
}

func TestWriteTorPassword(t *testing.T) {
	const newPass = `a "new" one \ with ünïcode`
	h := newHarness(t, setup{payload: phoneOnly})
	h.started()
	h.unlock("k-1")
	if !h.torPasswordSet("k-2") {
		t.Fatalf("tor_password_set false with a password in the vault")
	}
	secretsBefore, diskBefore, _ := h.vaultOnDisk()
	h.send("k-3", "write_tor_password", map[string]any{"password": newPass})
	if m := h.expectOK("k-3"); m["tor_password_set"] != true {
		t.Fatalf("write_tor_password reply %v", m)
	}
	secretsAfter, diskAfter, p := h.vaultOnDisk()
	if p.TorPassword != newPass {
		t.Fatalf("the vault's tor_password is %q", p.TorPassword)
	}
	if !jsonEqual(newPass, secretsAfter["tor_password"]) {
		t.Fatalf("the vault's secrets line holds %s", secretsAfter["tor_password"])
	}
	var session map[string]json.RawMessage
	if err := json.Unmarshal(h.k.sess.vault.secrets, &session); err != nil {
		t.Fatal(err)
	}
	if !jsonEqual(newPass, session["tor_password"]) || !jsonEqual(newPass, h.sessionPayload()["tor_password"]) {
		t.Fatalf("the session does not hold the new password")
	}
	for key, before := range diskBefore {
		if key != "tor_password" && !bytes.Equal(before, diskAfter[key]) {
			t.Fatalf("%s changed: before %s, after %s", key, before, diskAfter[key])
		}
	}
	for key, before := range secretsBefore {
		if key != "tor_password" && !bytes.Equal(before, secretsAfter[key]) {
			t.Fatalf("secret %s changed", key)
		}
	}
	if !h.torPasswordSet("k-4") {
		t.Fatalf("tor_password_set false after a write")
	}

	h.send("k-5", "write_tor_password", map[string]any{"password": ""})
	if m := h.expectOK("k-5"); m["tor_password_set"] != false {
		t.Fatalf("write_tor_password of empty: reply %v", m)
	}
	if _, _, p := h.vaultOnDisk(); p.TorPassword != "" {
		t.Fatalf("an empty write left %q", p.TorPassword)
	}
	if h.torPasswordSet("k-6") {
		t.Fatalf("tor_password_set true after the clear")
	}
	h.checkNoSecretInLog(append(h.vaultSecrets(), newPass, "ünïcode")...)
}

func TestWriteTorPasswordRefused(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-1", "write_tor_password", map[string]any{"password": "x"})
	h.expectFail("k-1", codeLocked)
	h.unlock("k-2")
	for i, c := range []struct {
		args map[string]any
		code string
	}{
		{map[string]any{"password": "a\nb"}, codeInvalidValue},
		{map[string]any{"password": "a\rb"}, codeInvalidValue},
		{map[string]any{"password": "a\x00b"}, codeInvalidValue},
		{map[string]any{"password": "a\x7fb"}, codeInvalidValue},
		{map[string]any{"password": "a\u0085b"}, codeInvalidValue},
		{map[string]any{"password": strings.Repeat("p", maxTorPassword+1)}, codeInvalidValue},
		{map[string]any{}, codeBadRequest},
		{map[string]any{"password": 5}, codeBadRequest},
	} {
		id := "c-" + string(rune('a'+i))
		h.send(id, "write_tor_password", c.args)
		h.expectFail(id, c.code)
	}
	h.send("k-3", "write_tor_password", map[string]any{"password": strings.Repeat("p", maxTorPassword)})
	h.expectOK("k-3")
}

func TestWriteTorPasswordResealFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	buf := h.k.sess.vault.buf
	copyBefore := bytes.Clone(buf)
	if err := os.WriteFile(filepath.Join(h.root, "vault.enc"), []byte("not a vault"), 0o600); err != nil {
		t.Fatal(err)
	}
	h.send("k-2", "write_tor_password", map[string]any{"password": "other"})
	h.expectFail("k-2", codeResealFailed)
	if &h.k.sess.vault.buf[0] != &buf[0] || !bytes.Equal(buf, copyBefore) {
		t.Fatalf("a failed reseal changed the session's bytes")
	}
}
