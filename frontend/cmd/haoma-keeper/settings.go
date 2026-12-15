package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"log/slog"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
)

type fieldKind int

const (
	kindString fieldKind = iota
	kindBool
	kindInt
)

type setting struct {
	key  string
	kind fieldKind

	check func(string) (string, bool)
	minIn int

	inSecrets bool
}

func oneOf(words ...string) func(string) (string, bool) {
	return func(s string) (string, bool) {
		for _, w := range words {
			if s == w {
				return s, true
			}
		}
		return "", false
	}
}

func emptyOrFolder(s string) (string, bool) {
	if s == "" {
		return "", true
	}
	if !filepath.IsAbs(s) {
		return "", false
	}
	st, err := os.Stat(s)
	if err != nil || !st.IsDir() {
		return "", false
	}
	return filepath.Clean(s), true
}

var threatProfiles = oneOf("", "nobody", "domestic", "power", "force")

var settings = []setting{

	{key: "threat_profile", kind: kindString, check: oneOf("")},
	{key: "show_login_form", kind: kindBool},
	{key: "say_passphrase_is_default", kind: kindBool},

	{key: "idle_action", kind: kindString, check: oneOf("", "soft-lock", "safe-lock", "hard-lock")},

	{key: "idle_timeout_seconds", kind: kindInt, minIn: 1, inSecrets: true},
	{key: "pin_validity_sec", kind: kindInt, minIn: 0},
	{key: "panic_action", kind: kindString, check: oneOf("", "safe-lock", "hard-lock", "self-destruct")},
	{key: "notifications_on_lock", kind: kindBool},
	{key: "rotation_interval_sec", kind: kindInt, minIn: 0},
	{key: "notify_shell_enabled", kind: kindBool},
	{key: "notify_show_sender", kind: kindBool},
	{key: "notify_show_body", kind: kindBool},
	{key: "notify_persist_until_open", kind: kindBool},
	{key: "notify_deep_link", kind: kindBool},

	{key: "notify_disguise_enabled", kind: kindBool},
	{key: "notify_noisy", kind: kindBool},
	{key: "show_failed_destroy_attempts", kind: kindBool},
	{key: "default_save_dir", kind: kindString, check: emptyOrFolder},
	{key: "default_attach_start_dir", kind: kindString, check: emptyOrFolder},

	{key: "url_force_chooser", kind: kindBool},
}

func settingOf(key string) (setting, bool) {
	for _, s := range settings {
		if s.key == key {
			return s, true
		}
	}
	return setting{}, false
}

const (
	fieldInvalid = "invalid_value"
	fieldUnknown = "unknown_field"
)

func encodeValue(s setting, raw []byte) ([]byte, bool) {
	switch s.kind {
	case kindBool:
		switch string(raw) {
		case "true", "false":
			return []byte(string(raw)), true
		}
		return nil, false
	case kindInt:
		n, err := strconv.Atoi(string(raw))
		if err != nil || n < s.minIn {
			return nil, false
		}
		return []byte(strconv.Itoa(n)), true
	}
	v, err := textValue(raw)
	if err != nil {
		return nil, false
	}
	if s.check != nil {
		var ok bool
		if v, ok = s.check(v); !ok {
			return nil, false
		}
	}
	b, err := json.Marshal(v)
	if err != nil {
		return nil, false
	}
	return b, true
}

func decodeValue(s setting, raw []byte, present bool) (any, error) {
	switch s.kind {
	case kindBool:
		if !present {
			return false, nil
		}
		switch string(raw) {
		case "true":
			return true, nil
		case "false":
			return false, nil
		}
		return nil, fmt.Errorf("%s is not a bool", s.key)
	case kindInt:
		if !present {
			return 0, nil
		}
		n, err := strconv.Atoi(string(raw))
		if err != nil {
			return nil, fmt.Errorf("%s is not a whole number", s.key)
		}
		return n, nil
	}
	if !present {
		return "", nil
	}
	return textValue(raw)
}

func readFields(payload []byte) (map[string]any, error) {
	fields, err := objectFields(payload)
	if err != nil {
		return nil, err
	}
	out := make(map[string]any, len(settings))
	for _, s := range settings {
		raw, present := field(fields, s.key)
		v, err := decodeValue(s, raw, present)
		if err != nil {
			return nil, err
		}
		out[s.key] = v
	}

	if _, present := field(fields, "say_passphrase_is_default"); !present {
		out["say_passphrase_is_default"] = out["threat_profile"] != "nobody"
	}
	return out, nil
}

func setFields(obj []byte, values map[string][]byte) ([]byte, error) {
	fields, err := objectFields(obj)
	if err != nil {
		return nil, err
	}
	size := len(obj)
	for k, v := range values {
		size += len(k) + len(v) + 4
	}
	out := make([]byte, 0, size)
	done := make(map[string]bool, len(values))
	last := 0
	for _, f := range fields {
		name, err := fieldName(f)
		if err != nil {
			clear(out[:cap(out)])
			return nil, err
		}
		v, ok := values[name]
		if !ok {
			continue
		}
		start, err := valueOffset(obj, f.val)
		if err != nil {
			clear(out[:cap(out)])
			return nil, err
		}
		out = append(out, obj[last:start]...)
		out = append(out, v...)
		last = start + len(f.val)
		done[name] = true
	}
	end := bytes.LastIndexByte(obj, '}')
	out = append(out, obj[last:end]...)

	added := make([]string, 0, len(values))
	for _, s := range settings {
		if _, ok := values[s.key]; ok {
			added = append(added, s.key)
		}
	}
	var others []string
	for key := range values {
		if _, known := settingOf(key); !known {
			others = append(others, key)
		}
	}
	sort.Strings(others)
	added = append(added, others...)
	empty := len(fields) == 0
	for _, key := range added {
		if done[key] {
			continue
		}
		if !empty {
			out = append(out, ',')
		}
		empty = false
		out = append(out, '"')
		out = append(out, key...)
		out = append(out, '"', ':')
		out = append(out, values[key]...)
	}
	out = append(out, obj[end:]...)
	return out, nil
}

func valueOffset(obj, val []byte) (int, error) {
	off := cap(obj) - cap(val)
	if len(val) == 0 || off < 0 || off+len(val) > len(obj) || &obj[off] != &val[0] {
		return 0, errors.New("a field value is not a part of the object it was read from")
	}
	return off, nil
}

func (k *keeper) storedThreatProfileValid(id string) bool {
	fields, err := objectFields(k.sess.vault.payload)
	if err != nil {
		return false
	}
	raw, ok := field(fields, "threat_profile")
	if !ok {
		return true
	}
	v, err := textValue(raw)
	if err == nil {
		_, ok = threatProfiles(v)
	}
	if !ok {
		slog.Debug("keeper: the vault holds a threat_profile this build does not know", slog.String("req", id))
	}
	return err == nil && ok
}

func (k *keeper) readSettings(id string) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: read_settings refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	fields, err := readFields(k.sess.vault.payload)
	if err != nil {
		slog.Error("keeper: the settings in the vault session cannot be read", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	pin := []byte(factoryUnlockPIN)
	res, err := k.vault.verifyPIN(id, pin)
	clear(pin)
	if err != nil {
		slog.Error("keeper: the unlock PIN sidecar could not be checked", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	pinSet := res == pinMismatch
	torSet, err := torPasswordSet(k.sess.vault.secrets)
	if err != nil {
		slog.Error("keeper: the secrets in the vault session cannot be read", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	slog.Debug("keeper: decided: read_settings", slog.String("req", id), slog.Bool("pin_set", pinSet),
		slog.Bool("tor_password_set", torSet))
	k.reply(id, map[string]any{"fields": fields, "pin_set": pinSet, "tor_password_set": torSet,
		"presets": presetTable(), "notice_snooze": noticeSnoozeReply(readNoticeSnooze(id, k.sess.vault.payload))})
}

func torPasswordSet(secretsLine []byte) (bool, error) {
	fields, err := objectFields(secretsLine)
	if err != nil {
		return false, err
	}
	raw, ok := field(fields, "tor_password")
	return ok && !bytes.Equal(raw, []byte(`""`)), nil
}

func (k *keeper) writeSettings(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: write_settings refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	raw, ok := field(args, "fields")
	if !ok {
		slog.Debug("keeper: decided: write_settings refused, no fields", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	in, err := objectFields(raw)
	if err != nil || len(in) == 0 || checkUnique(in) != nil {
		slog.Debug("keeper: decided: write_settings refused, fields is not an object of one key each, or is empty", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	values := make(map[string][]byte, len(in))
	bad := map[string]any{}
	for _, f := range in {
		name, err := fieldName(f)
		if err != nil {
			slog.Debug("keeper: decided: write_settings refused, a key does not decode", slog.String("req", id))
			k.fail(id, codeBadRequest)
			return
		}
		s, known := settingOf(name)
		if !known {
			bad[name] = fieldUnknown
			continue
		}
		v, ok := encodeValue(s, f.val)
		if !ok {
			bad[name] = fieldInvalid
			continue
		}
		values[name] = v
	}

	if _, sets := values["threat_profile"]; !sets && bad["threat_profile"] == nil {
		if !k.storedThreatProfileValid(id) {
			bad["threat_profile"] = fieldInvalid
		}
	}
	if len(bad) > 0 {

		slog.Debug("keeper: decided: write_settings refused", slog.String("req", id), slog.Any("bad_fields", bad))
		k.failWith(id, codeInvalidValue, map[string]any{"bad_fields": bad})
		return
	}

	slog.Debug("keeper: decided: write_settings", slog.String("req", id), slog.Any("keys", sortedKeys(values)))
	k.writeValues(id, values)
}

func sortedKeys(values map[string][]byte) []string {
	keys := make([]string, 0, len(values))
	for key := range values {
		keys = append(keys, key)
	}
	sort.Strings(keys)
	return keys
}

func (k *keeper) writeValues(id string, values map[string][]byte) {
	keys := sortedKeys(values)
	old := k.sess.vault
	payload, err := setFields(old.payload, values)
	if err != nil {
		slog.Error("keeper: the settings could not be set in the session", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	defer clear(payload)
	secretsLine := old.secrets
	var editedSecrets []byte
	inSecrets := map[string][]byte{}
	for _, s := range settings {
		if v, ok := values[s.key]; ok && s.inSecrets {
			inSecrets[s.key] = v
		}
	}
	if len(inSecrets) > 0 {
		if editedSecrets, err = setFields(old.secrets, inSecrets); err != nil {
			slog.Error("keeper: the settings could not be set in the session", slog.String("req", id), slog.Any("err", err))
			k.fail(id, codeVaultFailed)
			return
		}
		defer clear(editedSecrets)
		secretsLine = editedSecrets
	}
	if code := k.reseal(id, k.sess.passphrase, secretsLine, payload); code != "" {
		k.fail(id, code)
		return
	}

	if pol, err := decodePolicy(k.sess.vault.payload); err == nil {
		k.pol = pol
	} else {
		slog.Error("keeper: the lock fields could not be read after the write", slog.String("req", id), slog.Any("err", err))
	}
	fields, err := readFields(k.sess.vault.payload)
	if err != nil {
		slog.Error("keeper: the settings could not be read after the write", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	slog.Info("keeper: settings written", slog.String("req", id), slog.Any("keys", keys))
	k.reply(id, map[string]any{"fields": fields})
}

func (k *keeper) reseal(id string, pass, secretsLine, payload []byte) string {

	stdin := make([]byte, 0, len(pass)+1+len(payload))
	stdin = append(stdin, pass...)
	stdin = append(stdin, '\n')
	stdin = append(stdin, payload...)
	exit, _, stderr, err := k.vault.run(id, "write", []string{"-w"}, stdin, nil)
	clear(stdin)
	switch {
	case err != nil:
		slog.Error("keeper: the reseal did not run", slog.String("req", id), slog.Any("err", err))
		return codeResealFailed
	case exit == vaultRestorePendingExit:
		slog.Error("keeper: no reseal; a restore did not finish", slog.String("req", id))
		return codeRestorePending
	case exit != 0:
		slog.Error("keeper: the reseal failed", slog.String("req", id), slog.Int("exit", exit),
			slog.String("stderr", strings.TrimSpace(stderr)))
		return codeResealFailed
	}

	old := k.sess.vault
	buf := make([]byte, 0, len(secretsLine)+1+len(payload)+1)
	buf = append(buf, secretsLine...)
	buf = append(buf, '\n')
	buf = append(buf, payload...)
	buf = append(buf, '\n')
	k.sess.vault = unsealed{
		buf:     buf,
		secrets: buf[:len(secretsLine)],
		payload: buf[len(secretsLine)+1 : len(secretsLine)+1+len(payload)],
	}
	clear(old.buf[:cap(old.buf)])
	return ""
}
