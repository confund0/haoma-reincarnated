//go:build unix

package main

import (
	"bytes"
	"encoding/json"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"

	"haoma-frontend/internal/disguise"
	"haoma-frontend/internal/vault"
)

func (h *harness) readSettings(id string) (map[string]any, bool) {
	h.t.Helper()
	h.send(id, "read_settings", nil)
	m := h.expectOK(id)
	fields, ok := m["fields"].(map[string]any)
	if !ok || len(fields) != len(settings) {
		h.t.Fatalf("read_settings fields %v", m["fields"])
	}
	return fields, m["pin_set"] == true
}

func (h *harness) vaultOnDisk() (secretsLine, payload map[string]json.RawMessage, p vault.Payload) {
	h.t.Helper()
	u, err := h.k.vault.unseal("test", []byte(testPass))
	if err != nil {
		h.t.Fatalf("haoma-vault read: %v", err)
	}
	if err := json.Unmarshal(u.secrets, &secretsLine); err != nil {
		h.t.Fatal(err)
	}
	if err := json.Unmarshal(u.payload, &payload); err != nil {
		h.t.Fatal(err)
	}
	if err := json.Unmarshal(u.payload, &p); err != nil {
		h.t.Fatal(err)
	}
	return secretsLine, payload, p
}

func (h *harness) sessionPayload() map[string]json.RawMessage {
	h.t.Helper()
	var m map[string]json.RawMessage
	if err := json.Unmarshal(h.k.sess.vault.payload, &m); err != nil {
		h.t.Fatal(err)
	}
	return m
}

func jsonEqual(got any, raw json.RawMessage) bool {
	var want any
	if err := json.Unmarshal(raw, &want); err != nil {
		return false
	}
	return reflect.DeepEqual(got, want)
}

func phoneOnly(p *vault.Payload) {
	p.ShareTargetEnabled = true
	p.MobileNoticeSnooze = map[string]vault.NoticeSnoozeState{"passphrase_is_default": {Until: 5, Step: 1}}
	p.SecurityWarnings = []string{"pin_validity_exceeds_recommended"}
}

var keptKeys = []string{
	"haomad_store_passphrase", "frontend_store_passphrase", "haomad_token", "tor_password", "pin",
	"security_warnings", "share_target_enabled", "mobile_notice_snooze",
}

func TestWriteSettingsRoundTrip(t *testing.T) {

	h := newHarness(t, setup{payload: func(p *vault.Payload) {
		phoneOnly(p)
		p.ThreatProfile = vault.PresetPower
	}})
	h.started()
	h.unlock("k-1")
	before, _ := h.readSettings("k-2")
	_, diskBefore, _ := h.vaultOnDisk()
	sessBefore := h.sessionPayload()

	values := map[string]any{
		"threat_profile":           "",
		"idle_action":              "hard-lock",
		"idle_timeout_seconds":     77,
		"pin_validity_sec":         120,
		"panic_action":             "self-destruct",
		"rotation_interval_sec":    3600,
		"default_save_dir":         t.TempDir(),
		"default_attach_start_dir": t.TempDir(),
	}
	for _, s := range settings {
		if s.kind == kindBool {
			values[s.key] = before[s.key] != true
		}
	}
	if len(values) != len(settings) {
		t.Fatalf("the test misses a field: %d of %d", len(values), len(settings))
	}
	n := 0
	for key, v := range values {
		n++
		id := "w-" + key
		h.send(id, "write_settings", map[string]any{"fields": map[string]any{key: v}})
		m := h.expectOK(id)
		want, _ := json.Marshal(v)
		got := m["fields"].(map[string]any)[key]
		if !jsonEqual(got, want) {
			t.Fatalf("%s: reply %v, want %s", key, got, want)
		}
		fields, _ := h.readSettings("r-" + key)
		if !jsonEqual(fields[key], want) {
			t.Fatalf("%s: read_settings %v, want %s", key, fields[key], want)
		}
		secretsLine, disk, _ := h.vaultOnDisk()
		onDisk := disk[key]
		if onDisk == nil && key == "threat_profile" {

			onDisk = json.RawMessage(`""`)
		}
		if !jsonEqual(mustAny(t, onDisk), want) {
			t.Fatalf("%s: vault holds %s, want %s", key, onDisk, want)
		}
		if key == "idle_timeout_seconds" && !jsonEqual(mustAny(t, secretsLine[key]), want) {
			t.Fatalf("idle_timeout_seconds not in the secrets line: %s", secretsLine[key])
		}
	}
	_, diskAfter, _ := h.vaultOnDisk()
	sessAfter := h.sessionPayload()
	for _, key := range keptKeys {
		if !bytes.Equal(diskBefore[key], diskAfter[key]) || diskBefore[key] == nil {
			t.Fatalf("%s in the vault: before %s, after %s", key, diskBefore[key], diskAfter[key])
		}
		if !bytes.Equal(sessBefore[key], sessAfter[key]) {
			t.Fatalf("%s in the session: before %s, after %s", key, sessBefore[key], sessAfter[key])
		}
	}
	h.checkNoSecretInLog(h.vaultSecrets()...)
}

func mustAny(t *testing.T, raw json.RawMessage) any {
	t.Helper()
	var v any
	if err := json.Unmarshal(raw, &v); err != nil {
		t.Fatalf("%s: %v", raw, err)
	}
	return v
}

func TestWriteSettingsOneBadRefusesAll(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	file, err := os.ReadFile(filepath.Join(h.root, "vault.enc"))
	if err != nil {
		t.Fatal(err)
	}
	sessBuf := bytes.Clone(h.k.sess.vault.buf)
	h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{
		"idle_action":          "soft-lock",
		"pin_validity_sec":     -1,
		"threat_profile":       "nope",
		"default_save_dir":     "/no/such/folder",
		"show_login_form":      "yes",
		"idle_timeout_seconds": 1.5,
		"haomad_token":         "x",
		"pin":                  "1",
		"share_target_enabled": true,
		"something":            1,
	}})
	m := h.next()
	if m["id"] != "k-2" || m["ok"] != false || m["code"] != codeInvalidValue {
		t.Fatalf("reply %v", m)
	}
	want := map[string]any{
		"pin_validity_sec": fieldInvalid, "threat_profile": fieldInvalid, "default_save_dir": fieldInvalid,
		"show_login_form": fieldInvalid, "idle_timeout_seconds": fieldInvalid,
		"haomad_token": fieldUnknown, "pin": fieldUnknown, "share_target_enabled": fieldUnknown, "something": fieldUnknown,
	}
	if !reflect.DeepEqual(m["bad_fields"], want) {
		t.Fatalf("bad_fields\n got %v\nwant %v", m["bad_fields"], want)
	}
	after, err := os.ReadFile(filepath.Join(h.root, "vault.enc"))
	if err != nil || !bytes.Equal(file, after) {
		t.Fatalf("the vault file changed")
	}
	if !bytes.Equal(sessBuf, h.k.sess.vault.buf) {
		t.Fatalf("the session changed")
	}

	if h.k.pol.idleAction == "soft-lock" {
		t.Fatalf("a field of a refused write took effect")
	}

	h.checkNoSecretInLog(h.vaultSecrets()...)
	h.send("k-3", "write_settings", map[string]any{"fields": map[string]any{}})
	h.expectFail("k-3", codeBadRequest)
	h.send("k-4", "write_settings", nil)
	h.expectFail("k-4", codeBadRequest)
}

func TestWriteSettingsRefusedValues(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	rel, err := filepath.Rel(mustGetwd(t), t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	for i, c := range []struct {
		key string
		val any
	}{
		{"threat_profile", "force"},
		{"threat_profile", "nobody"},
		{"idle_timeout_seconds", 0},
		{"idle_timeout_seconds", -1},
		{"default_save_dir", rel},
		{"default_attach_start_dir", "."},
	} {
		id := "k-r" + string(rune('a'+i))
		h.send(id, "write_settings", map[string]any{"fields": map[string]any{c.key: c.val}})
		m := h.next()
		if m["id"] != id || m["code"] != codeInvalidValue ||
			!reflect.DeepEqual(m["bad_fields"], map[string]any{c.key: fieldInvalid}) {
			t.Fatalf("%s=%v: reply %v", c.key, c.val, m)
		}
	}
	dir := t.TempDir()
	h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"default_save_dir": dir + "/./"}})
	m := h.expectOK("k-2")
	if got := m["fields"].(map[string]any)["default_save_dir"]; got != dir {
		t.Fatalf("the folder was not stored cleaned: %v, want %s", got, dir)
	}
}

func mustGetwd(t *testing.T) string {
	t.Helper()
	wd, err := os.Getwd()
	if err != nil {
		t.Fatal(err)
	}
	return wd
}

func TestWriteSettingsRetiredThreatProfile(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	old := h.k.sess.vault
	payload, err := setFields(old.payload, map[string][]byte{"threat_profile": []byte(`"activist"`)})
	if err != nil {
		t.Fatal(err)
	}
	buf := append(append(append(append([]byte{}, old.secrets...), '\n'), payload...), '\n')
	h.k.sess.vault = unsealed{buf: buf, secrets: buf[:len(old.secrets)], payload: buf[len(old.secrets)+1 : len(buf)-1]}
	file, _ := os.ReadFile(filepath.Join(h.root, "vault.enc"))

	h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"notify_deep_link": true}})
	m := h.next()
	if m["code"] != codeInvalidValue || !reflect.DeepEqual(m["bad_fields"], map[string]any{"threat_profile": fieldInvalid}) {
		t.Fatalf("reply %v", m)
	}
	if after, _ := os.ReadFile(filepath.Join(h.root, "vault.enc")); !bytes.Equal(file, after) {
		t.Fatalf("the vault file changed")
	}
	h.send("k-3", "write_settings", map[string]any{"fields": map[string]any{"threat_profile": "", "notify_deep_link": true}})
	if m := h.expectOK("k-3"); m["fields"].(map[string]any)["threat_profile"] != "" {
		t.Fatalf("reply %v", m)
	}
	if _, _, p := h.vaultOnDisk(); p.ThreatProfile != "" || !p.NotifyDeepLink {
		t.Fatalf("vault after the write: %q %v", p.ThreatProfile, p.NotifyDeepLink)
	}
}

func TestSettingsLockedUnlessUnlocked(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.IdleAction = "soft-lock" }})
	h.started()
	try := func(prefix string) {
		t.Helper()
		h.send(prefix+"-r", "read_settings", nil)
		h.expectFail(prefix+"-r", codeLocked)
		h.send(prefix+"-w", "write_settings", map[string]any{"fields": map[string]any{"notify_deep_link": true}})
		h.expectFail(prefix+"-w", codeLocked)
	}
	try("hard")
	h.unlock("k-1")
	h.readSettings("k-2")
	h.send("k-3", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("k-3")
	try("soft")
	h.send("k-4", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonPerson)
	h.expectOK("k-4")
	try("safe")
}

func TestWriteSettingsResealFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	buf := h.k.sess.vault.buf
	copyBefore := bytes.Clone(buf)

	if err := os.WriteFile(filepath.Join(h.root, "vault.enc"), []byte("not a vault"), 0o600); err != nil {
		t.Fatal(err)
	}
	h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"notify_deep_link": true}})
	h.expectFail("k-2", codeResealFailed)
	if &h.k.sess.vault.buf[0] != &buf[0] || !bytes.Equal(buf, copyBefore) {
		t.Fatalf("a failed reseal changed the session's bytes")
	}
	if b, _ := os.ReadFile(filepath.Join(h.root, "vault.enc")); string(b) != "not a vault" {
		t.Fatalf("the vault file changed")
	}
}

func TestWriteSettingsRestorePending(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	copyBefore := bytes.Clone(h.k.sess.vault.buf)
	writeMarker(t, h.root)
	h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"notify_deep_link": true}})
	h.expectFail("k-2", codeRestorePending)
	if !bytes.Equal(h.k.sess.vault.buf, copyBefore) {
		t.Fatalf("the session changed")
	}
}

func TestWriteSettingsZeroesOldBytes(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	old := h.k.sess.vault.buf[:cap(h.k.sess.vault.buf)]
	if !bytes.Contains(old, []byte(h.payload.HaomadToken)) {
		t.Fatalf("the session does not hold the secrets; the check would prove nothing")
	}
	h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"idle_timeout_seconds": 600}})
	h.expectOK("k-2")

	if !strings.Contains(h.log.String(), `msg="keeper: decided: write_settings" req=k-2 keys=[idle_timeout_seconds]`) {
		t.Fatalf("no decision line for write_settings in the log")
	}
	if !allZero(old) {
		t.Fatalf("the old session bytes were not zeroed")
	}
	if !bytes.Contains(h.k.sess.vault.secrets, []byte(h.payload.HaomadToken)) {
		t.Fatalf("the new session lost the secrets")
	}

	h.send("k-3", "reset_tor", nil)
	h.expectOK("k-3")
	got, err := os.ReadFile(filepath.Join(h.ctl, "haoma.stdin"))
	if err != nil || !strings.Contains(string(got), `"idle_timeout_seconds":600`) {
		t.Fatalf("haoma's stdin after the write: %s", got)
	}
}

func TestWriteSettingsTakeEffectAtOnce(t *testing.T) {
	t.Run("idle and pin validity", func(t *testing.T) {
		h := newHarness(t, setup{payload: func(p *vault.Payload) { p.IdleAction = "safe-lock" }})
		h.started()
		h.unlock("k-1")
		h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"idle_action": "soft-lock", "pin_validity_sec": 1}})
		h.expectOK("k-2")
		h.send("k-3", "idle", nil)
		h.expectModeChanged("soft-lock", reasonIdle)
		h.expectOK("k-3")
		h.expectModeChanged("safe-lock", reasonPinValidity)
	})
	t.Run("panic", func(t *testing.T) {
		h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PanicAction = "safe-lock" }})
		h.started()
		h.unlock("k-1")
		h.send("k-2", "write_settings", map[string]any{"fields": map[string]any{"panic_action": "hard-lock"}})
		h.expectOK("k-2")
		h.send("k-3", "panic", nil)
		h.expectModeChanged("hard-lock", reasonPanic)
		h.expectOK("k-3")
	})
}

func TestReadSettingsPinSet(t *testing.T) {
	h := newHarness(t, setup{noSidecar: true})
	h.startedAs(true, true, "hard-lock")
	h.unlock("k-1")
	if _, pinSet := h.readSettings("k-2"); pinSet {
		t.Fatalf("pin_set with the factory unlock PIN")
	}
	if err := disguise.Rekey(disguise.Path(h.root), factoryUnlockPIN, "q1w2e3"); err != nil {
		t.Fatal(err)
	}
	if _, pinSet := h.readSettings("k-3"); !pinSet {
		t.Fatalf("pin_set false after the unlock PIN changed")
	}
	h.quiet(100 * time.Millisecond)
}
