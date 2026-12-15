package main

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"log/slog"
	"os"
	"path/filepath"
	"time"

	"haoma-frontend/internal/lockfile"
	"haoma-frontend/internal/paths"
	"haoma-frontend/internal/vault"
)

type mode int

const (
	modeUnlocked mode = iota
	modeSoftLock
	modeSafeLock
	modeHardLock
)

func (m mode) String() string {
	switch m {
	case modeUnlocked:
		return "unlocked"
	case modeSoftLock:
		return "soft-lock"
	case modeSafeLock:
		return "safe-lock"
	}
	return "hard-lock"
}

func parseLockMode(s string) (mode, bool) {
	switch s {
	case "soft-lock":
		return modeSoftLock, true
	case "safe-lock":
		return modeSafeLock, true
	case "hard-lock":
		return modeHardLock, true
	}
	return 0, false
}

func idleMode(action string) mode {
	switch action {
	case "soft-lock":
		return modeSoftLock
	case "hard-lock":
		return modeHardLock
	}
	return modeSafeLock
}

func panicMode(action string) mode {
	switch action {
	case "":
		return modeSoftLock
	case "hard-lock", panicSelfDestruct:
		return modeHardLock
	}
	return modeSafeLock
}

const panicSelfDestruct = "self-destruct"

const pinMaxAttempts = 3

type session struct {
	passphrase []byte
	vault      unsealed
}

func (s *session) zero() {
	clear(s.passphrase)
	clear(s.vault.buf[:cap(s.vault.buf)])
	s.passphrase = nil
	s.vault = unsealed{}
}

type policy struct {
	known       bool
	idleAction  string
	panicAction string
	pinValidity time.Duration
}

type config struct {
	root          string
	haomadBin     string
	haomaBin      string
	vaultBin      string
	logsBin       string
	logLevel      string
	callStats     bool
	logFile       string
	torBin        string
	systemTor     bool
	readyTimeout  time.Duration
	stopTimeout   time.Duration
	vaultTimeout  time.Duration
	watchInterval time.Duration
	deadlineTick  time.Duration

	eraseExitTimeout time.Duration
	now              func() time.Time
}

type keeper struct {
	cfg   config
	vault vaultTool
	out   io.Writer

	mode        mode
	sess        *session
	pol         policy
	lock        *lockfile.Lock
	lockInUse   bool
	haomad      *haomadProc
	haoma       *haomaProc
	died        chan daemonExit
	outGone     bool
	pinAttempts int

	pinDeadline time.Time
	pinTimer    *time.Timer
	pinTick     *time.Ticker

	erasing    bool
	eraseTimer *time.Timer

	erased bool

	destructing bool

	export *exportJob

	exportDone chan exportResult
}

func newKeeper(cfg config, out io.Writer) *keeper {
	if cfg.now == nil {
		cfg.now = time.Now
	}
	if cfg.deadlineTick <= 0 {
		cfg.deadlineTick = 5 * time.Second
	}
	if cfg.eraseExitTimeout <= 0 {
		cfg.eraseExitTimeout = eraseExitTimeout
	}
	return &keeper{
		cfg:   cfg,
		vault: vaultTool{bin: cfg.vaultBin, root: cfg.root, timeout: cfg.vaultTimeout},
		out:   out,
		mode:  modeHardLock,
		died:  make(chan daemonExit),
	}
}

type inLine struct {
	b       []byte
	tooLong bool
}

func (k *keeper) run(ctx context.Context, in io.Reader) (err error) {
	defer func() {
		if r := recover(); r != nil {
			slog.Error("keeper: the loop failed; shutting down", slog.String("recovered", fmt.Sprint(r)))
			k.shutdown("the loop failed")
			err = fmt.Errorf("keeper loop: %v", r)
		}
	}()
	lines := make(chan inLine)
	ended := make(chan error, 1)
	go readLines(newLineReader(in), lines, ended, ctx.Done())

	if k.takeVaultLock("start") {
		k.vault.cleanRestoreLeftovers()
		sweepExportTemps(k.cfg.root)
	}
	firstRun := k.checkSidecar()
	_, statErr := os.Stat(filepath.Join(k.cfg.root, vaultFileName))
	vaultExists := statErr == nil
	if k.lock != nil {
		if p := k.findHaomadAtStart(); p != nil {
			k.haomad = p
			k.mode = modeSafeLock
		}
	}
	k.event("started", map[string]any{"first_run": firstRun, "vault_exists": vaultExists, "mode": k.mode.String(),
		"arm_keys": readArmKeys(k.cfg.root), "system_tor": k.cfg.systemTor})

	for !k.outGone {
		var pinC, tickC, eraseC <-chan time.Time
		var exportC <-chan exportResult
		if k.export != nil {
			exportC = k.export.done
		}
		if k.pinTimer != nil {
			pinC = k.pinTimer.C
		}
		if k.pinTick != nil {
			tickC = k.pinTick.C
		}
		if k.eraseTimer != nil {
			eraseC = k.eraseTimer.C
		}
		select {
		case l := <-lines:
			k.handleLine(l)
			clear(l.b)
		case err := <-ended:
			slog.Debug("keeper: input closed", slog.Any("err", err))
			k.shutdown("input closed")
			return nil
		case d := <-k.died:
			k.escalateIfDeadlinePassed("")
			k.onDaemonExit(d)
		case <-pinC:
			k.pinTimer = nil
			k.escalateIfDeadlinePassed("")
		case <-tickC:
			k.escalateIfDeadlinePassed("")
		case <-eraseC:
			k.eraseTimedOut()
		case r := <-exportC:
			k.exportEnded(r)
		case <-ctx.Done():
			k.shutdown("signal")
			return nil
		}
	}
	k.shutdown("output closed")
	return nil
}

func readLines(lr *lineReader, lines chan<- inLine, ended chan<- error, done <-chan struct{}) {
	for {
		b, err := lr.next()
		var l inLine
		switch {
		case errors.Is(err, errLineTooLong):
			l.tooLong = true
		case err != nil:
			ended <- err
			return
		default:
			l.b = b
		}
		select {
		case lines <- l:
		case <-done:
			clear(b)
			return
		}
	}
}

func (k *keeper) takeVaultLock(id string) bool {
	lk, err := lockfile.Acquire(filepath.Join(k.cfg.root, vaultLockName))
	k.lockInUse = errors.Is(err, lockfile.ErrInUse)
	switch {
	case k.lockInUse:
		slog.Info("keeper: the vault is in use by another client", slog.String("req", id))
		return false
	case err != nil:
		slog.Error("keeper: the vault lock could not be taken", slog.String("req", id), slog.Any("err", err))
		return false
	}
	k.lock = lk
	slog.Debug("keeper: vault lock taken", slog.String("req", id))
	return true
}

func (k *keeper) checkSidecar() bool {
	pin := []byte(factoryUnlockPIN)
	defer clear(pin)
	res, err := k.vault.verifyPIN("start", pin)
	if err != nil {
		slog.Error("keeper: the unlock PIN sidecar could not be checked", slog.Any("err", err))
		return false
	}
	slog.Debug("keeper: sidecar check", slog.String("result", res.String()))
	if res != pinSidecarMissing {
		return false
	}
	if err := k.vault.initSidecar("start", pin); err != nil {
		slog.Error("keeper: the unlock PIN sidecar could not be created", slog.Any("err", err))
		return false
	}
	slog.Info("keeper: first run; the unlock PIN sidecar was created with the factory unlock PIN")
	return true
}

func (k *keeper) escalateIfDeadlinePassed(id string) bool {
	if k.pinDeadline.IsZero() || k.cfg.now().Round(0).Before(k.pinDeadline) {
		return false
	}
	slog.Debug("keeper: decided: the PIN validity deadline passed; safe-lock", slog.String("req", id))
	k.lockTo(modeSafeLock, reasonPinValidity, id)
	return true
}

func (k *keeper) handleLine(l inLine) {

	passed := k.escalateIfDeadlinePassed("")
	if l.tooLong {
		slog.Debug("keeper: request line too long; dropped")
		k.fail("", codeBadRequest)
		return
	}
	req, err := parseRequest(l.b)
	if err != nil {
		slog.Debug("keeper: the line is not a request", slog.String("req", req.ID), slog.Int64("offset", jsonErrOffset(err)))
		k.fail(req.ID, codeBadRequest)
		return
	}
	slog.Debug("keeper: request", slog.String("req", req.ID), slog.String("verb", req.Verb))
	if req.ID == "" {
		k.fail("", codeBadRequest)
		return
	}

	if passed && req.Verb != "panic" && req.Verb != "erase" {
		k.fail(req.ID, codeDeadlinePassed)
		return
	}

	switch req.Verb {
	case "check_pin":
		k.checkPIN(req.ID, req.Args)
	case "unlock":
		k.unlock(req.ID, req.Args)
	case "idle":
		k.idle(req.ID)
	case "lock":
		k.lockVerb(req.ID, req.Args)
	case "panic":
		k.panicVerb(req.ID)
	case "reset_tor":
		k.resetTor(req.ID)
	case "read_settings":
		k.readSettings(req.ID)
	case "write_settings":
		k.writeSettings(req.ID, req.Args)
	case "change_pin":
		k.changePIN(req.ID, req.Args)
	case "change_passphrase":
		k.changePassphrase(req.ID, req.Args)
	case "write_unlock_keys":
		k.writeUnlockKeys(req.ID, req.Args)
	case "write_tor_password":
		k.writeTorPassword(req.ID, req.Args)
	case "apply_preset":
		k.applyPreset(req.ID, req.Args)
	case "write_notice_snooze":
		k.writeNoticeSnooze(req.ID, req.Args)
	case "erase":
		k.eraseVerb(req.ID)
	case "export_logs":
		k.exportLogs(req.ID, req.Args)
	default:
		k.fail(req.ID, codeUnknownVerb)
	}
}

func (k *keeper) checkPIN(id string, args []jsonField) {
	pin, err := secretArg(args, "pin")
	if err != nil {
		slog.Debug("keeper: check_pin without a pin string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(pin)
	match := false
	if len(pin) > 0 {
		res, err := k.vault.verifyPIN(id, pin)
		if err != nil {
			slog.Error("keeper: the unlock PIN could not be checked", slog.String("req", id), slog.Any("err", err))
			k.fail(id, codeVaultFailed)
			return
		}
		if res == pinSidecarMissing {
			slog.Warn("keeper: the unlock PIN sidecar is missing; no PIN matches until the keeper starts again and creates it",
				slog.String("req", id))
		}
		match = res == pinMatch
	}
	slog.Debug("keeper: decided: check_pin", slog.String("req", id), slog.Bool("match", match),
		slog.String("mode", k.mode.String()))
	if k.mode == modeSoftLock {
		if match {
			k.clearPinValidity()
			k.setMode(modeUnlocked, reasonPerson)
		} else {
			k.pinAttempts++
			slog.Debug("keeper: wrong PIN at soft-lock", slog.String("req", id), slog.Int("attempts", k.pinAttempts))
			if k.pinAttempts >= pinMaxAttempts {
				k.lockTo(modeSafeLock, reasonPinAttempts, id)
			}
		}
	}
	k.reply(id, map[string]any{"match": match})
}

func (k *keeper) unlock(id string, args []jsonField) {
	typed, err := secretArg(args, "passphrase")
	if err != nil {
		slog.Debug("keeper: unlock without a passphrase string", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	defer clear(typed)
	if k.sess != nil {
		slog.Debug("keeper: decided: unlock refused, a vault session is held", slog.String("req", id))
		k.fail(id, codeAlreadyUnlocked)
		return
	}

	if k.erasing {
		slog.Debug("keeper: decided: unlock refused, haomad erases this device", slog.String("req", id))
		k.fail(id, codeErasing)
		return
	}

	if !k.retryStops(id) {
		k.fail(id, codeDaemonFailed)
		return
	}

	if bytes.ContainsAny(typed, "\r\n") {
		slog.Debug("keeper: decided: unlock refused, the passphrase has a line end", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	if k.lock == nil {
		if !k.takeVaultLock(id) {
			if k.lockInUse {
				k.fail(id, codeVaultLocked)
			} else {
				k.fail(id, codeVaultFailed)
			}
			return
		}

		k.vault.cleanRestoreLeftovers()
	}

	pass := bytes.TrimRight(typed, "\r\n\t ")
	var held []byte
	if len(pass) == 0 {
		held = []byte(vault.InsecureDefaultPassphrase)
	} else {
		held = bytes.Clone(pass)
	}
	u, err := k.vault.unseal(id, held)
	if err != nil {
		clear(held)
		code := codeVaultFailed
		switch {
		case errors.Is(err, errWrongPassphrase):
			code = codeWrongPassphrase
		case errors.Is(err, errRestorePending):
			code = codeRestorePending
		}
		slog.Debug("keeper: decided: unlock failed", slog.String("req", id), slog.String("code", code))
		if code != codeWrongPassphrase {
			slog.Error("keeper: the vault did not open", slog.String("req", id), slog.Any("err", err))
		}
		k.fail(id, code)
		return
	}
	sess := &session{passphrase: held, vault: u}
	pol, err := decodePolicy(u.payload)
	if err != nil {
		sess.zero()
		slog.Error("keeper: the lock fields of the vault cannot be read", slog.String("req", id), slog.Any("err", err))
		k.fail(id, codeVaultFailed)
		return
	}
	addr, err := k.startDaemons(id, sess)
	if err != nil {
		sess.zero()
		slog.Error("keeper: the daemons did not start", slog.String("req", id), slog.Any("err", err))

		if k.haomad != nil && k.mode == modeHardLock {
			k.setMode(modeSafeLock, reasonDaemonFailed)
		}
		k.fail(id, codeDaemonFailed)
		return
	}
	k.sess = sess
	k.pol = pol
	k.erased = false
	slog.Debug("keeper: decided: unlocked", slog.String("req", id),
		slog.String("idle_action", pol.idleAction), slog.String("panic_action", pol.panicAction),
		slog.Duration("pin_validity", pol.pinValidity))
	k.setMode(modeUnlocked, reasonPerson)

	reply := k.reach(addr)
	reply["passphrase_is_default"] = k.sess.passphraseIsDefault()
	k.reply(id, reply)
}

func (k *keeper) reach(addr string) map[string]any {
	dir := paths.FrontendDir(k.cfg.root)
	return map[string]any{
		"api_addr":   addr,
		"cert_path":  filepath.Join(dir, haomaCertName),
		"token_path": filepath.Join(dir, haomaTokenName),
	}
}

func (k *keeper) startDaemons(id string, sess *session) (string, error) {
	blob, err := spawnBlob(sess.vault.secrets, k.cfg.systemTor)
	if err != nil {
		return "", err
	}

	defer clear(blob)
	bearer, err := bearerOf(sess.vault.secrets)
	if err != nil {
		return "", err
	}
	defer clear(bearer)
	madeHere := false
	if k.haomad == nil {
		p, err := k.startHaomad(id, blob, bearer)
		if err != nil {
			return "", err
		}
		k.haomad = p
		madeHere = true
	} else if !k.haomad.bearerTaken {

		ctx, cancel := context.WithTimeout(context.Background(), k.cfg.readyTimeout)
		err := k.haomadHealthCheck(id, bearer)(ctx, k.haomad.addr)
		cancel()
		if err != nil {
			slog.Warn("keeper: the haomad found at start did not pass the bearer check; the keeper keeps it",
				slog.String("req", id), slog.Int("pid", k.haomad.pid), slog.Any("err", err))
			return "", fmt.Errorf("%w: %v", errBearerCheck, err)
		}
		k.haomad.bearerTaken = true
	}
	h, err := k.startHaoma(id, blob, k.haomad.addr)
	if err != nil {
		if madeHere && !k.haomad.attached() {
			k.stopHaomad(id)
		}
		return "", err
	}
	k.haoma = h
	return h.addr, nil
}

func (k *keeper) idle(id string) {
	target := k.mode
	if k.pol.known {
		target = idleMode(k.pol.idleAction)
	}
	slog.Debug("keeper: decided: idle", slog.String("req", id),
		slog.String("action", k.pol.idleAction), slog.String("target", target.String()))
	k.reply(id, map[string]any{"mode": k.lockTo(target, reasonIdle, id).String()})
}

func (k *keeper) lockVerb(id string, args []jsonField) {
	s, err := stringArg(args, "mode")
	target, ok := parseLockMode(s)
	if err != nil || !ok {
		slog.Debug("keeper: lock with no valid mode", slog.String("req", id), slog.String("mode", s))
		k.fail(id, codeBadRequest)
		return
	}
	slog.Debug("keeper: decided: lock", slog.String("req", id), slog.String("target", target.String()))
	k.reply(id, map[string]any{"mode": k.lockTo(target, reasonPerson, id).String()})
}

func (k *keeper) panicVerb(id string) {
	target := modeHardLock
	if k.pol.known {
		target = panicMode(k.pol.panicAction)
	}
	destroy := k.pol.known && k.pol.panicAction == panicSelfDestruct
	slog.Debug("keeper: decided: panic", slog.String("req", id),
		slog.String("action", k.pol.panicAction), slog.String("target", target.String()),
		slog.Bool("erase", destroy))
	after := k.lockTo(target, reasonPanic, id)
	k.reply(id, map[string]any{"mode": after.String()})
	if destroy {
		k.selfDestruct(id)
	}
}

func (k *keeper) resetTor(id string) {
	if k.mode != modeUnlocked || k.sess == nil {
		slog.Debug("keeper: decided: reset_tor refused, not unlocked", slog.String("req", id),
			slog.String("mode", k.mode.String()))
		k.fail(id, codeLocked)
		return
	}
	slog.Debug("keeper: decided: reset_tor", slog.String("req", id))
	stoppedHaoma := k.stopHaoma(id)
	stoppedHaomad := k.stopHaomad(id)
	if !stoppedHaoma || !stoppedHaomad || !k.haomadGone(id) {
		k.resetTorFailed(id)
		return
	}
	addr, err := k.startDaemons(id, k.sess)
	if err != nil {
		slog.Error("keeper: Reset Tor could not start the daemons", slog.String("req", id), slog.Any("err", err))
		k.resetTorFailed(id)
		return
	}
	k.reply(id, k.reach(addr))
}

func (k *keeper) resetTorFailed(id string) {
	k.stopExport(id, 0)
	k.stopHaoma(id)
	k.stopHaomad(id)
	k.clearPinValidity()
	k.dropSession(id)
	k.setMode(modeHardLock, reasonDaemonFailed)
	k.fail(id, codeDaemonFailed)
}

func (k *keeper) lockTo(target mode, reason, id string) mode {
	if target <= k.mode {
		slog.Debug("keeper: decided: mode stays", slog.String("req", id),
			slog.String("mode", k.mode.String()), slog.String("asked", target.String()))
		k.retryStops(id)
		return k.mode
	}
	k.stopExport(id, 0)
	stopped := true
	switch target {
	case modeSoftLock:

		k.armPinValidity(id)
	case modeSafeLock:
		k.clearPinValidity()
		stopped = k.stopHaoma(id)
		k.dropSession(id)
	case modeHardLock:
		k.clearPinValidity()
		stopped = k.stopHaoma(id)
		stopped = k.stopHaomad(id) && stopped
		k.dropSession(id)
	}
	if !stopped {
		reason = reasonDaemonFailed
	}
	k.setMode(target, reason)
	return target
}

func (k *keeper) retryStops(id string) bool {
	ok := true
	if k.mode >= modeSafeLock && k.haoma != nil {
		slog.Debug("keeper: decided: stop haoma again; an earlier stop failed", slog.String("req", id))
		ok = k.stopHaoma(id) && ok
	}
	if k.mode == modeHardLock && k.haomad != nil {
		slog.Debug("keeper: decided: stop haomad again; an earlier stop failed", slog.String("req", id))
		ok = k.stopHaomad(id) && ok
	}
	return ok
}

func (k *keeper) dropSession(id string) {
	if k.sess == nil {
		return
	}
	k.sess.zero()
	k.sess = nil
	slog.Debug("keeper: vault session zeroed", slog.String("req", id))
}

func (k *keeper) setMode(m mode, reason string) {
	k.mode = m
	k.pinAttempts = 0
	slog.Info("keeper: mode changed", slog.String("mode", m.String()), slog.String("reason", reason))
	k.event("mode_changed", map[string]any{"mode": m.String(), "reason": reason})
}

func (k *keeper) armPinValidity(id string) {
	if k.pol.pinValidity <= 0 || !k.pinDeadline.IsZero() {
		return
	}

	k.pinDeadline = k.cfg.now().Round(0).Add(k.pol.pinValidity)
	k.pinTimer = time.NewTimer(k.pol.pinValidity)
	k.pinTick = time.NewTicker(k.cfg.deadlineTick)
	slog.Debug("keeper: PIN validity timer armed", slog.String("req", id),
		slog.Duration("validity", k.pol.pinValidity))
}

func (k *keeper) clearPinValidity() {
	if k.pinTimer != nil {
		k.pinTimer.Stop()
		k.pinTimer = nil
	}
	if k.pinTick != nil {
		k.pinTick.Stop()
		k.pinTick = nil
	}
	k.pinDeadline = time.Time{}
}

func (k *keeper) onDaemonExit(d daemonExit) {
	if d.haomad != nil && d.haomad == k.haomad && k.erasing {
		k.haomad = nil
		close(d.haomad.quit)
		k.haomadErased()
		return
	}
	switch {
	case d.haoma != nil:
		if d.haoma != k.haoma {
			return
		}
		k.haoma = nil
		close(d.haoma.quit)
		slog.Warn("keeper: haoma ended on its own; not started again")
		k.event("daemon_died", map[string]any{"name": "haoma"})
		k.lockTo(modeSafeLock, reasonDaemonDied, "")

		k.dropSession("")
	case d.haomad != nil:
		if d.haomad != k.haomad {
			return
		}
		k.haomad = nil
		close(d.haomad.quit)
		slog.Warn("keeper: haomad ended on its own; not started again")
		k.event("daemon_died", map[string]any{"name": "haomad"})
		k.lockTo(modeHardLock, reasonDaemonDied, "")

		if _, err := os.Stat(filepath.Join(k.cfg.root, vaultFileName)); errors.Is(err, fs.ErrNotExist) && !k.erased {
			slog.Info("keeper: erase: haomad ended and the vault is gone; finishing the erase")
			k.finishErase("")
		}
	}
}

func (k *keeper) shutdown(why string) {
	slog.Info("keeper: shutting down", slog.String("why", why))
	k.stopExport("", exportStopWait)
	k.clearPinValidity()

	k.waitEraseAtShutdown()
	if k.eraseTimer != nil {
		k.eraseTimer.Stop()
		k.eraseTimer = nil
	}
	k.stopHaoma("")
	k.releaseHaomad()
	k.dropSession("")
	if k.lock != nil {
		if err := k.lock.Release(); err != nil {
			slog.Warn("keeper: release the vault lock", slog.Any("err", err))
		}
		k.lock = nil
	}
	slog.Debug("keeper: shutdown done")

	if k.destructing {
		k.destructing = false
		traceSelfDestruct(false, clearLog(k.cfg.logFile))
	}
}

func (k *keeper) reply(id string, fields map[string]any) {
	obj := map[string]any{"id": id, "ok": true}
	for name, v := range fields {
		obj[name] = v
	}
	slog.Debug("keeper: reply", slog.String("req", id), slog.Bool("ok", true))
	k.write(obj)
}

func (k *keeper) fail(id, code string) {
	k.failWith(id, code, nil)
}

func (k *keeper) failWith(id, code string, fields map[string]any) {
	slog.Debug("keeper: reply", slog.String("req", id), slog.Bool("ok", false), slog.String("code", code))
	obj := map[string]any{"id": id, "ok": false, "code": code}
	for name, v := range fields {
		obj[name] = v
	}
	k.write(obj)
}

func (k *keeper) event(name string, fields map[string]any) {
	obj := map[string]any{"event": name}
	logged := make(map[string]any, len(fields))
	for f, v := range fields {
		obj[f] = v
		logged[f] = v
	}

	if keys, ok := fields["arm_keys"].(string); ok {
		delete(logged, "arm_keys")
		logged["arm_keys_set"] = keys != ""
	}
	slog.Debug("keeper: event", slog.String("event", name), slog.Any("fields", logged))
	k.write(obj)
}

func (k *keeper) write(obj map[string]any) {
	if k.outGone {
		return
	}
	b, err := json.Marshal(obj)
	if err != nil {
		slog.Error("keeper: encode a line for the client", slog.Any("err", err))
		return
	}
	if _, err := k.out.Write(append(b, '\n')); err != nil {
		slog.Warn("keeper: the client stopped reading", slog.Any("err", err))
		k.outGone = true
	}
}
