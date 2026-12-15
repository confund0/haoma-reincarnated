package main

import (
	"encoding/json"
	"log/slog"

	"haoma-frontend/internal/vault"
)

var presets = map[string]vault.ThreatPresetBundle{
	vault.PresetNobody: {
		ShowLoginForm:          false,
		SayPassphraseIsDefault: false,
		BypassSlotEnabled:      true,

		IdleAction:         "soft-lock",
		IdleTimeoutSeconds: 900,
		PinValiditySec:     0,
		PanicAction:        "",

		DefaultRetentionSec: 28 * 24 * 3600,

		NotifyShellEnabled:     true,
		NotifyShowSender:       true,
		NotifyShowBody:         false,
		NotifyDisguiseEnabled:  false,
		NotifyNoisy:            true,
		NotifyPersistUntilOpen: true,
		NotifyDeepLink:         true,
		NotificationsOnLock:    true,

		ShareTargetEnabled:        true,
		ShowFailedDestroyAttempts: true,
	},
	vault.PresetDomestic: {
		ShowLoginForm:          true,
		SayPassphraseIsDefault: true,
		BypassSlotEnabled:      true,

		IdleAction:         "soft-lock",
		IdleTimeoutSeconds: 300,
		PinValiditySec:     86400,
		PanicAction:        "safe-lock",

		DefaultRetentionSec: 7 * 24 * 3600,

		NotifyShellEnabled:     true,
		NotifyShowSender:       false,
		NotifyShowBody:         false,
		NotifyDisguiseEnabled:  true,
		NotifyNoisy:            false,
		NotifyPersistUntilOpen: true,
		NotifyDeepLink:         false,
		NotificationsOnLock:    true,

		ShareTargetEnabled:        false,
		ShowFailedDestroyAttempts: false,
	},
	vault.PresetPower: {
		ShowLoginForm:          true,
		SayPassphraseIsDefault: true,
		BypassSlotEnabled:      false,

		IdleAction:         "safe-lock",
		IdleTimeoutSeconds: 60,
		PinValiditySec:     300,
		PanicAction:        "hard-lock",

		DefaultRetentionSec: 24 * 3600,

		NotifyShellEnabled:     true,
		NotifyShowSender:       false,
		NotifyShowBody:         false,
		NotifyDisguiseEnabled:  true,
		NotifyNoisy:            false,
		NotifyPersistUntilOpen: false,
		NotifyDeepLink:         false,
		NotificationsOnLock:    false,

		ShareTargetEnabled:        false,
		ShowFailedDestroyAttempts: false,
	},
	vault.PresetForce: {
		ShowLoginForm:          true,
		SayPassphraseIsDefault: true,
		BypassSlotEnabled:      false,

		IdleAction:         "hard-lock",
		IdleTimeoutSeconds: 30,
		PinValiditySec:     30,
		PanicAction:        "hard-lock",

		DefaultRetentionSec: 3600,

		NotifyShellEnabled:     false,
		NotifyShowSender:       false,
		NotifyShowBody:         false,
		NotifyDisguiseEnabled:  true,
		NotifyNoisy:            false,
		NotifyPersistUntilOpen: false,
		NotifyDeepLink:         false,
		NotificationsOnLock:    false,

		ShareTargetEnabled:        false,
		ShowFailedDestroyAttempts: false,
	},
}

const presetRetentionKey = "default_retention_sec"

func presetFields(b vault.ThreatPresetBundle) map[string]any {
	return map[string]any{
		"show_login_form":              b.ShowLoginForm,
		"say_passphrase_is_default":    b.SayPassphraseIsDefault,
		"idle_action":                  b.IdleAction,
		"idle_timeout_seconds":         b.IdleTimeoutSeconds,
		"pin_validity_sec":             b.PinValiditySec,
		"panic_action":                 b.PanicAction,
		"notify_shell_enabled":         b.NotifyShellEnabled,
		"notify_show_sender":           b.NotifyShowSender,
		"notify_show_body":             b.NotifyShowBody,
		"notify_disguise_enabled":      b.NotifyDisguiseEnabled,
		"notify_noisy":                 b.NotifyNoisy,
		"notify_persist_until_open":    b.NotifyPersistUntilOpen,
		"notify_deep_link":             b.NotifyDeepLink,
		"notifications_on_lock":        b.NotificationsOnLock,
		"share_target_enabled":         b.ShareTargetEnabled,
		"show_failed_destroy_attempts": b.ShowFailedDestroyAttempts,
	}
}

func presetTable() map[string]any {
	out := make(map[string]any, len(presets))
	for tier, b := range presets {
		fields := presetFields(b)
		fields[presetRetentionKey] = b.DefaultRetentionSec
		out[tier] = fields
	}
	return out
}

func (k *keeper) applyPreset(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: apply_preset refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	raw, ok := field(args, "preset")
	if !ok {
		slog.Debug("keeper: decided: apply_preset refused, no preset", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	tier, err := textValue(raw)
	if err != nil {
		slog.Debug("keeper: decided: apply_preset refused, preset is not a string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	fields := map[string]any{}
	if tier != "" {
		b, known := presets[tier]
		if !known {
			slog.Debug("keeper: decided: apply_preset refused, no such preset", slog.String("req", id))
			k.fail(id, codeInvalidValue)
			return
		}
		fields = presetFields(b)
	}
	fields["threat_profile"] = tier
	values := make(map[string][]byte, len(fields))
	for key, v := range fields {
		b, err := json.Marshal(v)
		if err != nil {
			slog.Error("keeper: a preset value does not encode", slog.String("req", id), slog.String("key", key),
				slog.Any("err", err))
			k.fail(id, codeVaultFailed)
			return
		}
		values[key] = b
	}

	slog.Debug("keeper: decided: apply_preset", slog.String("req", id), slog.Bool("tier", tier != ""),
		slog.Int("fields", len(values)))
	k.writeValues(id, values)
}
