package main

import (
	"bytes"
	"crypto/subtle"
	"encoding/base64"
	"encoding/json"
	"errors"
	"log/slog"
	"os"
	"path/filepath"
	"strings"
	"unicode"
	"unicode/utf8"

	"haoma-frontend/internal/vault"
)

const (
	unlockKeysFileName = "calc-help.txt"

	armKeysKey = "d"

	maxArmKeys = 64

	pinLeast = 4
	pinMost  = 64

	maxTorPassword = 512
)

func validNewPIN(pin []byte) bool {
	if len(pin) < pinLeast || len(pin) > pinMost {
		return false
	}
	for _, c := range pin {
		if c < '0' || c > '9' {
			return false
		}
	}
	return true
}

func (k *keeper) changePIN(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: change_pin refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	oldPIN, err := secretArg(args, "old")
	if err != nil {
		slog.Debug("keeper: change_pin without an old string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(oldPIN)
	newPIN, err := secretArg(args, "new")
	if err != nil {
		slog.Debug("keeper: change_pin without a new string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(newPIN)
	if !validNewPIN(newPIN) {
		slog.Debug("keeper: decided: change_pin refused, the new PIN is not 4 or more digits", slog.String("req", id))
		k.fail(id, codeInvalidValue)
		return
	}
	if len(oldPIN) == 0 {
		slog.Debug("keeper: decided: change_pin refused, no current PIN", slog.String("req", id))
		k.fail(id, codeWrongPIN)
		return
	}

	if bytes.ContainsAny(oldPIN, "\r\n") {
		slog.Debug("keeper: decided: change_pin refused, the current PIN has a line end", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	res, err := k.vault.verifyPIN(id, oldPIN)
	if err != nil {
		slog.Error("keeper: the unlock PIN could not be checked", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	switch res {
	case pinSidecarMissing:
		slog.Warn("keeper: the unlock PIN sidecar is missing; the PIN cannot be changed until the keeper starts again and creates it",
			slog.String("req", id))
		k.fail(id, codeVaultFailed)
		return
	case pinMismatch:
		slog.Debug("keeper: decided: change_pin refused, the current PIN does not match", slog.String("req", id))
		k.fail(id, codeWrongPIN)
		return
	}
	if err := k.vault.rekeyPIN(id, oldPIN, newPIN); err != nil {
		slog.Error("keeper: the unlock PIN sidecar could not be rekeyed", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	slog.Info("keeper: unlock PIN changed", slog.String("req", id))

	value := make([]byte, 0, len(newPIN)+2)
	value = append(value, '"')
	value = append(value, newPIN...)
	value = append(value, '"')
	defer clear(value)
	vaultCopy := false
	payload, err := setFields(k.sess.vault.payload, map[string][]byte{"pin": value})
	if err != nil {
		slog.Error("keeper: the PIN could not be set in the session", slog.String("req", id), slog.Any("err", err))
	} else {
		code := k.reseal(id, k.sess.passphrase, k.sess.vault.secrets, payload)
		clear(payload)
		vaultCopy = code == ""
	}
	if vaultCopy {
		slog.Info("keeper: the vault's copy of the PIN updated", slog.String("req", id))
	} else {
		slog.Error("keeper: the vault's copy of the PIN was not updated; the sidecar holds the new PIN", slog.String("req", id))
	}
	k.reply(id, map[string]any{"vault_copy": vaultCopy})
}

func passphraseForm(typed []byte) []byte {
	pass := bytes.TrimRight(typed, "\r\n\t ")
	if len(pass) == 0 {
		return []byte(vault.InsecureDefaultPassphrase)
	}
	return bytes.Clone(pass)
}

func (k *keeper) changePassphrase(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: change_passphrase refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	oldTyped, err := secretArg(args, "old")
	if err != nil {
		slog.Debug("keeper: change_passphrase without an old string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(oldTyped)
	newTyped, err := secretArg(args, "new")
	if err != nil {
		slog.Debug("keeper: change_passphrase without a new string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(newTyped)

	if bytes.ContainsAny(newTyped, "\r\n") {
		slog.Debug("keeper: decided: change_passphrase refused, the new passphrase has a line end", slog.String("req", id))
		k.fail(id, codeInvalidValue)
		return
	}

	if len(bytes.TrimRight(newTyped, "\r\n\t ")) == 0 {
		slog.Debug("keeper: decided: change_passphrase refused, the new passphrase is empty", slog.String("req", id))
		k.fail(id, codeInvalidValue)
		return
	}
	current := passphraseForm(oldTyped)
	match := subtle.ConstantTimeCompare(current, k.sess.passphrase) == 1
	clear(current)
	if !match {
		slog.Debug("keeper: decided: change_passphrase refused, the current passphrase does not match", slog.String("req", id))
		k.fail(id, codeWrongPassphrase)
		return
	}
	held := passphraseForm(newTyped)
	if code := k.reseal(id, held, k.sess.vault.secrets, k.sess.vault.payload); code != "" {
		clear(held)
		k.fail(id, code)
		return
	}
	clear(k.sess.passphrase)
	k.sess.passphrase = held
	slog.Info("keeper: passphrase changed", slog.String("req", id))
	k.reply(id, map[string]any{"passphrase_is_default": k.sess.passphraseIsDefault()})
}

func validArmKeys(s string) bool {
	if len(s) > maxArmKeys || !utf8.ValidString(s) {
		return false
	}
	return strings.IndexFunc(s, func(r rune) bool { return !unicode.IsPrint(r) }) < 0
}

func (k *keeper) writeUnlockKeys(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: write_unlock_keys refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	keys, err := stringArg(args, "arm_keys")
	if err != nil {
		slog.Debug("keeper: write_unlock_keys without an arm_keys string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	if !validArmKeys(keys) {
		slog.Debug("keeper: decided: write_unlock_keys refused, arm_keys is not a short printable line", slog.String("req", id))
		k.fail(id, codeInvalidValue)
		return
	}
	if err := writeArmKeys(k.cfg.root, keys); err != nil {
		slog.Error("keeper: the unlock keys file could not be written", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}

	slog.Info("keeper: unlock keys written", slog.String("req", id), slog.Bool("arm_keys_set", keys != ""))
	k.reply(id, map[string]any{"arm_keys": keys})
}

func validTorPassword(pwd []byte) bool {
	if len(pwd) > maxTorPassword || !utf8.Valid(pwd) {
		return false
	}
	return bytes.IndexFunc(pwd, unicode.IsControl) < 0
}

func quoteSecret(pwd []byte) []byte {
	size := len(pwd) + 2
	for _, c := range pwd {
		if c == '"' || c == '\\' {
			size++
		}
	}
	out := make([]byte, 0, size)
	out = append(out, '"')
	for _, c := range pwd {
		if c == '"' || c == '\\' {
			out = append(out, '\\')
		}
		out = append(out, c)
	}
	return append(out, '"')
}

func (k *keeper) writeTorPassword(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: write_tor_password refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	pwd, err := secretArg(args, "password")
	if err != nil {
		slog.Debug("keeper: write_tor_password without a password string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(pwd)
	if !validTorPassword(pwd) {
		slog.Debug("keeper: decided: write_tor_password refused, a control character, not UTF-8 or too long",
			slog.String("req", id))
		k.fail(id, codeInvalidValue)
		return
	}
	value := quoteSecret(pwd)
	defer clear(value)
	values := map[string][]byte{"tor_password": value}
	payload, err := setFields(k.sess.vault.payload, values)
	if err != nil {
		slog.Error("keeper: the Tor password could not be set in the session", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	defer clear(payload)
	secretsLine, err := setFields(k.sess.vault.secrets, values)
	if err != nil {
		slog.Error("keeper: the Tor password could not be set in the session", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	defer clear(secretsLine)
	if code := k.reseal(id, k.sess.passphrase, secretsLine, payload); code != "" {
		k.fail(id, code)
		return
	}
	set := len(pwd) > 0

	slog.Info("keeper: Tor password written", slog.String("req", id), slog.Bool("tor_password_set", set))
	k.reply(id, map[string]any{"tor_password_set": set})
}

func readUnlockKeys(root string) (map[string]json.RawMessage, error) {
	raw, err := os.ReadFile(filepath.Join(root, unlockKeysFileName))
	if errors.Is(err, os.ErrNotExist) {
		return map[string]json.RawMessage{}, nil
	}
	if err != nil {
		return nil, err
	}

	text := strings.Map(func(r rune) rune {
		if unicode.IsSpace(r) {
			return -1
		}
		return r
	}, string(raw))
	plain, err := base64.StdEncoding.DecodeString(text)
	if err != nil {
		return nil, errors.New("the unlock keys file is not base64")
	}
	obj := map[string]json.RawMessage{}
	if err := json.Unmarshal(plain, &obj); err != nil || obj == nil {

		return nil, errors.New("the unlock keys file holds no JSON object")
	}
	return obj, nil
}

func readArmKeys(root string) string {
	obj, err := readUnlockKeys(root)
	if err != nil {
		slog.Debug("keeper: the unlock keys file could not be read; the default arm keys hold", slog.Any("err", err))
		return ""
	}
	raw, ok := obj[armKeysKey]
	if !ok {
		slog.Debug("keeper: no arm keys in the unlock keys file; the default holds")
		return ""
	}
	var keys string
	if err := json.Unmarshal(raw, &keys); err != nil || !validArmKeys(keys) {
		slog.Debug("keeper: the arm keys in the unlock keys file are not a short line; the default holds")
		return ""
	}
	slog.Debug("keeper: arm keys read", slog.Bool("arm_keys_set", keys != ""))
	return keys
}

func writeArmKeys(root, keys string) error {
	obj, err := readUnlockKeys(root)
	if err != nil {
		slog.Debug("keeper: the unlock keys file could not be read; it is written anew", slog.Any("err", err))
		obj = map[string]json.RawMessage{}
	}
	if keys == "" {
		delete(obj, armKeysKey)
	} else {
		v, err := json.Marshal(keys)
		if err != nil {
			return err
		}
		obj[armKeysKey] = v
	}
	plain, err := json.Marshal(obj)
	if err != nil {
		return err
	}
	text := base64.StdEncoding.EncodeToString(plain)
	path := filepath.Join(root, unlockKeysFileName)
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, []byte(text), 0o600); err != nil {
		return err
	}
	if err := os.Rename(tmp, path); err != nil {
		if rmErr := os.Remove(tmp); rmErr != nil {
			slog.Debug("keeper: the temporary unlock keys file could not be deleted", slog.Any("err", rmErr))
		}
		return err
	}
	return nil
}
