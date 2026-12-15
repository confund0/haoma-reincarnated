//go:build unix

package main

import (
	"bytes"
	"encoding/json"
	"os"
	"path/filepath"
	"reflect"
	"slices"
	"testing"

	"haoma-frontend/internal/vault"
)

func TestPresetsDifferFromVaultOnlyAsDecided(t *testing.T) {
	want := []string{"force.PanicAction", "force.PinValiditySec", "nobody.PanicAction"}
	var got []string
	if len(presets) != len(vault.ThreatPresetBundles) {
		t.Fatalf("%d tiers here, %d in the vault's table", len(presets), len(vault.ThreatPresetBundles))
	}
	for tier, theirs := range vault.ThreatPresetBundles {
		ours, ok := presets[tier]
		if !ok {
			t.Fatalf("no preset %q here", tier)
		}
		a, b := reflect.ValueOf(ours), reflect.ValueOf(theirs)
		for i := range a.NumField() {
			if a.Field(i).Interface() != b.Field(i).Interface() {
				got = append(got, tier+"."+a.Type().Field(i).Name)
			}
		}
	}
	slices.Sort(got)
	if !slices.Equal(got, want) {
		t.Fatalf("differences %v, want %v", got, want)
	}
}

func TestPresetFieldsCoverTheBundle(t *testing.T) {
	notWritten := 2
	if got, want := len(presetFields(presets[vault.PresetForce])), reflect.TypeFor[vault.ThreatPresetBundle]().NumField()-notWritten; got != want {
		t.Fatalf("%d fields written, want %d", got, want)
	}
}

func bundleOnDisk(p vault.Payload, idleTimeout int) vault.ThreatPresetBundle {
	return vault.ThreatPresetBundle{
		ShowLoginForm:             p.ShowLoginForm,
		SayPassphraseIsDefault:    p.SayPassphraseIsDefault,
		IdleAction:                p.IdleAction,
		IdleTimeoutSeconds:        idleTimeout,
		PinValiditySec:            p.PinValiditySec,
		PanicAction:               p.PanicAction,
		NotifyShellEnabled:        p.NotifyShellEnabled,
		NotifyShowSender:          p.NotifyShowSender,
		NotifyShowBody:            p.NotifyShowBody,
		NotifyDisguiseEnabled:     p.NotifyDisguiseEnabled,
		NotifyNoisy:               p.NotifyNoisy,
		NotifyPersistUntilOpen:    p.NotifyPersistUntilOpen,
		NotifyDeepLink:            p.NotifyDeepLink,
		NotificationsOnLock:       p.NotificationsOnLock,
		ShareTargetEnabled:        p.ShareTargetEnabled,
		ShowFailedDestroyAttempts: p.ShowFailedDestroyAttempts,
	}
}

func TestApplyPresetWritesTheBundle(t *testing.T) {
	kept := []string{"haomad_store_passphrase", "frontend_store_passphrase", "haomad_token", "tor_password", "pin",
		"security_warnings", "mobile_notice_snooze", "default_save_dir"}
	for tier, b := range presets {
		t.Run(tier, func(t *testing.T) {
			h := newHarness(t, setup{payload: func(p *vault.Payload) {
				phoneOnly(p)
				p.DefaultSaveDir = t.TempDir()

				p.ShowLoginForm = !b.ShowLoginForm
				p.NotifyShellEnabled = !b.NotifyShellEnabled
				p.NotifyShowSender = !b.NotifyShowSender
				p.NotifyShowBody = !b.NotifyShowBody
				p.NotifyDisguiseEnabled = !b.NotifyDisguiseEnabled
				p.NotifyNoisy = !b.NotifyNoisy
				p.NotifyPersistUntilOpen = !b.NotifyPersistUntilOpen
				p.NotifyDeepLink = !b.NotifyDeepLink
				p.NotificationsOnLock = !b.NotificationsOnLock
				p.ShareTargetEnabled = !b.ShareTargetEnabled
				p.ShowFailedDestroyAttempts = !b.ShowFailedDestroyAttempts
			}})
			h.started()
			h.unlock("k-1")
			_, diskBefore, _ := h.vaultOnDisk()
			h.send("k-2", "apply_preset", map[string]any{"preset": tier})
			m := h.expectOK("k-2")
			fields := m["fields"].(map[string]any)
			if fields["threat_profile"] != tier || fields["idle_action"] != b.IdleAction ||
				fields["idle_timeout_seconds"] != float64(b.IdleTimeoutSeconds) {
				t.Fatalf("reply fields %v", fields)
			}
			secretsLine, diskAfter, p := h.vaultOnDisk()
			if p.ThreatProfile != tier {
				t.Fatalf("vault threat_profile %q", p.ThreatProfile)
			}
			var timeout int
			if err := json.Unmarshal(secretsLine["idle_timeout_seconds"], &timeout); err != nil {
				t.Fatalf("idle_timeout_seconds in the secrets line: %s", secretsLine["idle_timeout_seconds"])
			}
			want := b
			want.BypassSlotEnabled = false
			want.DefaultRetentionSec = 0
			if got := bundleOnDisk(p, timeout); got != want {
				t.Fatalf("vault holds\n%+v\nwant\n%+v", got, want)
			}
			for _, key := range kept {
				if !bytes.Equal(diskBefore[key], diskAfter[key]) || diskBefore[key] == nil {
					t.Fatalf("%s: before %s, after %s", key, diskBefore[key], diskAfter[key])
				}
			}
			h.checkNoSecretInLog(h.vaultSecrets()...)
		})
	}
}

func TestApplyPresetTakesEffectAtOnce(t *testing.T) {
	cases := []struct {
		tier, mode string
	}{{vault.PresetNobody, "soft-lock"}, {vault.PresetForce, "hard-lock"}}
	for _, c := range cases {
		t.Run(c.tier, func(t *testing.T) {
			h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PanicAction = "safe-lock" }})
			h.started()
			h.unlock("k-1")
			h.send("k-2", "apply_preset", map[string]any{"preset": c.tier})
			h.expectOK("k-2")
			h.send("k-3", "panic", nil)
			h.expectModeChanged(c.mode, reasonPanic)
			h.expectOK("k-3")
			if !exists(filepath.Join(h.root, vaultFileName)) {
				t.Fatalf("a preset's panic erased the vault")
			}
		})
	}
}

func TestApplyPresetEmptyClearsTheWordOnly(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) {
		p.ThreatProfile = vault.PresetPower
		p.IdleAction = "soft-lock"
		p.NotifyDeepLink = true
	}})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "apply_preset", map[string]any{"preset": ""})
	if m := h.expectOK("k-2"); m["fields"].(map[string]any)["threat_profile"] != "" {
		t.Fatalf("reply %v", m)
	}
	if _, _, p := h.vaultOnDisk(); p.ThreatProfile != "" || p.IdleAction != "soft-lock" || !p.NotifyDeepLink {
		t.Fatalf("vault after: %q %q %v", p.ThreatProfile, p.IdleAction, p.NotifyDeepLink)
	}
}

func TestApplyPresetRefused(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-0", "apply_preset", map[string]any{"preset": vault.PresetForce})
	h.expectFail("k-0", codeLocked)
	h.unlock("k-1")
	file, _ := os.ReadFile(filepath.Join(h.root, "vault.enc"))
	cases := []struct {
		args map[string]any
		code string
	}{
		{map[string]any{"preset": "activist"}, codeInvalidValue},
		{map[string]any{"preset": 3}, codeBadRequest},
		{map[string]any{}, codeBadRequest},
	}
	for i, c := range cases {
		id := "r-" + string(rune('a'+i))
		h.send(id, "apply_preset", c.args)
		h.expectFail(id, c.code)
	}
	if after, _ := os.ReadFile(filepath.Join(h.root, "vault.enc")); !bytes.Equal(file, after) {
		t.Fatalf("the vault file changed")
	}
}

func TestReadSettingsPresets(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "read_settings", nil)
	m := h.expectOK("k-2")
	got := m["presets"]
	raw, err := json.Marshal(presetTable())
	if err != nil {
		t.Fatal(err)
	}
	var want any
	if err := json.Unmarshal(raw, &want); err != nil {
		t.Fatal(err)
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("presets %v", got)
	}
	force := got.(map[string]any)[vault.PresetForce].(map[string]any)
	if force["pin_validity_sec"] != float64(30) || force[presetRetentionKey] != float64(3600) || len(force) != 17 {
		t.Fatalf("force %v", force)
	}
}
