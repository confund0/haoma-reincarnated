package main

import (
	"encoding/json"
	"log/slog"
	"strconv"

	"haoma-frontend/internal/vault"
)

func (s *session) passphraseIsDefault() bool {
	return vault.IsInsecureDefaultPassphrase(s.passphrase)
}

func readNoticeSnooze(id string, payload []byte) map[string]vault.NoticeSnoozeState {
	empty := map[string]vault.NoticeSnoozeState{}
	fields, err := objectFields(payload)
	if err != nil {
		slog.Error("keeper: the vault session cannot be read for mobile_notice_snooze", slog.String("req", id), slog.Any("err", err))
		return empty
	}
	raw, ok := field(fields, "mobile_notice_snooze")
	if !ok {
		return empty
	}
	var out map[string]vault.NoticeSnoozeState
	if err := json.Unmarshal(raw, &out); err != nil {
		slog.Error("keeper: mobile_notice_snooze does not decode", slog.String("req", id), slog.Any("err", err))
		return empty
	}
	if out == nil {
		out = empty
	}
	return out
}

func validNoticeID(s string) bool {
	if len(s) < 1 || len(s) > 64 {
		return false
	}
	for _, r := range s {
		switch {
		case r >= 'a' && r <= 'z', r >= '0' && r <= '9', r == '_', r == '-':
		default:
			return false
		}
	}
	return true
}

const maxSnoozedNotices = 32

func (k *keeper) writeNoticeSnooze(id string, args []jsonField) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: write_notice_snooze refused, not unlocked", slog.String("req", id))
		k.fail(id, codeLocked)
		return
	}
	noticesRaw, ok := field(args, "notices")
	var notices []string
	if !ok || json.Unmarshal(noticesRaw, &notices) != nil || len(notices) == 0 {
		slog.Debug("keeper: write_notice_snooze without a list of notice strings", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	untilRaw, ok := field(args, "until")
	if !ok {
		slog.Debug("keeper: write_notice_snooze without until", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	until, err := strconv.ParseInt(string(untilRaw), 10, 64)
	if err != nil {
		slog.Debug("keeper: write_notice_snooze's until is not a whole number", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	stepRaw, ok := field(args, "step")
	if !ok {
		slog.Debug("keeper: write_notice_snooze without step", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	step, err := strconv.Atoi(string(stepRaw))
	if err != nil {
		slog.Debug("keeper: write_notice_snooze's step is not a whole number", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	valid := len(notices) <= maxSnoozedNotices && until > 0 && step >= 0 && step <= 4
	for _, notice := range notices {
		valid = valid && validNoticeID(notice)
	}
	if !valid {
		slog.Debug("keeper: decided: write_notice_snooze refused, a value is out of range", slog.String("req", id))
		k.fail(id, codeInvalidValue)
		return
	}

	snooze := readNoticeSnooze(id, k.sess.vault.payload)
	for _, notice := range notices {
		snooze[notice] = vault.NoticeSnoozeState{Until: until, Step: step}
	}
	encoded, err := json.Marshal(snooze)
	if err != nil {
		slog.Error("keeper: mobile_notice_snooze could not be encoded", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	old := k.sess.vault
	payload, err := setFields(old.payload, map[string][]byte{"mobile_notice_snooze": encoded})
	if err != nil {
		slog.Error("keeper: mobile_notice_snooze could not be set in the session", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	defer clear(payload)
	if code := k.reseal(id, k.sess.passphrase, old.secrets, payload); code != "" {
		k.fail(id, code)
		return
	}
	slog.Info("keeper: notices snoozed", slog.String("req", id), slog.Any("notices", notices), slog.Int("step", step))
	k.reply(id, map[string]any{"notice_snooze": noticeSnoozeReply(readNoticeSnooze(id, k.sess.vault.payload))})
}

func noticeSnoozeReply(m map[string]vault.NoticeSnoozeState) map[string]any {
	out := make(map[string]any, len(m))
	for id, s := range m {
		out[id] = map[string]any{"until": s.Until, "step": s.Step}
	}
	return out
}
