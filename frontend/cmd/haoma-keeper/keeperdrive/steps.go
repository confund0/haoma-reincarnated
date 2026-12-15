package main

import (
	"archive/zip"
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
	"haoma-frontend/internal/vault"
)

type step struct {
	name    string
	timeout time.Duration
	run     func(d *driver, timeout time.Duration) (string, error)
}

const (
	tQuick   = 30 * time.Second
	tUnlock  = 90 * time.Second
	tResetTo = 120 * time.Second
	tTor     = 3 * time.Minute
)

const factoryPIN = "78963"

func steps() []step {
	return []step{
		{"binaries", tQuick, stepBinaries},
		{"fresh-config", tQuick, stepFreshConfig},
		{"start", tQuick, stepStart("k1", "keeper.log", true, false, "hard-lock")},
		{"check-pin-factory", tQuick, stepCheckPIN("")},
		{"unlock", tUnlock, stepUnlock},
		{"dial-haoma", tQuick, stepDial},
		{"read-settings", tQuick, stepReadSettings},
		{"write-settings", tQuick, stepWriteSettings},
		{"write-notice-snooze", tQuick, stepWriteNoticeSnooze},
		{"idle-soft-lock", tQuick, stepIdle("soft-lock")},
		{"check-pin-unlocks", tQuick, stepCheckPIN("unlocked")},
		{"idle-soft-lock-again", tQuick, stepIdle("soft-lock")},
		{"pin-validity-safe-lock", tQuick, stepWaitPinValidity},
		{"unlock-from-safe-lock", tUnlock, stepUnlock},
		{"dial-haoma-again", tQuick, stepDial},
		{"export-logs", tQuick, stepExportLogs},
		{"reset-tor", tResetTo, stepResetTor},
		{"dial-new-haoma", tQuick, stepDial},
		{"tor-bootstrapped-on-chutney", tTor, stepTorReady},
		{"panic-default", tQuick, stepPanic},
		{"check-pin-after-panic", tQuick, stepCheckPIN("unlocked")},
		{"lock-hard-lock", tQuick, stepLock("hard-lock", "hard-lock")},
		{"daemons-gone", tQuick, stepDaemonsGone},
		{"unlock-from-hard-lock", tUnlock, stepUnlock},
		{"close-input-haomad-stays", tQuick, stepCloseInput(true)},
		{"start-second-keeper", tQuick, stepStart("k2", "keeper2.log", false, true, "safe-lock")},
		{"unlock-second-keeper", tUnlock, stepUnlockFoundHaomad("keeper2.log")},
		{"second-lock-hard-lock", tQuick, stepLock("hard-lock", "hard-lock")},
		{"haomad-gone", tQuick, stepHaomadGone},
		{"close-input-second", tQuick, stepCloseInput(false)},
	}
}

func stepBinaries(d *driver, _ time.Duration) (string, error) {
	var missing []string
	for _, name := range []string{"haoma-keeper", "haoma", "haoma-vault", "haomad", "haoma-logs"} {
		st, err := os.Stat(drive.BinPath(d.binDir, name))
		if err != nil || st.Mode()&0o111 == 0 {
			missing = append(missing, name)
		}
	}
	if len(missing) > 0 {
		return "", fmt.Errorf("missing or not executable in %s: %s; built by `make -f desktop/top.mk keeperdrive CHUTNEY=<nodes dir>`",
			d.binDir, strings.Join(missing, ", "))
	}
	return d.binDir, nil
}

func stepFreshConfig(d *driver, _ time.Duration) (string, error) {
	return drive.WriteFreshConfig(d.cfgDir, d.chutneyDir)
}

func stepStart(name, logName string, firstRun, vaultExists bool, mode string) func(*driver, time.Duration) (string, error) {
	return func(d *driver, timeout time.Duration) (string, error) {
		k, err := drive.StartKeeper(name, d.binDir, d.cfgDir, filepath.Join(d.runDir, logName), d.torBin, d.wire)
		if err != nil {
			return "", err
		}
		d.k = k
		if _, err := k.ExpectEvent(timeout, "started",
			map[string]any{"first_run": firstRun, "vault_exists": vaultExists, "mode": mode}); err != nil {
			return "", err
		}
		return fmt.Sprintf("first_run=%v vault_exists=%v mode=%s", firstRun, vaultExists, mode), nil
	}
}

func stepCheckPIN(mode string) func(*driver, time.Duration) (string, error) {
	return func(d *driver, timeout time.Duration) (string, error) {
		var events []drive.Event
		if mode != "" {
			events = append(events, drive.ModeChanged(mode, "person"))
		}
		l, err := d.k.Request(timeout, "check_pin", map[string]any{"pin": factoryPIN}, events...)
		if err != nil {
			return "", err
		}
		if l["match"] != true {
			return "", fmt.Errorf("the factory PIN does not match: %s", l.Short())
		}
		return "match=true", nil
	}
}

func stepUnlock(d *driver, timeout time.Duration) (string, error) {
	l, err := d.k.Request(timeout, "unlock", map[string]any{"passphrase": vault.InsecureDefaultPassphrase},
		drive.ModeChanged("unlocked", "person"))
	if err != nil {
		return "", err
	}
	r, err := drive.ReachOf(l)
	if err != nil {
		return "", err
	}
	d.r = r
	return "api_addr=" + r.Addr, nil
}

const healthCheckLogLine = "keeper: haomad answered the health check"

func stepUnlockFoundHaomad(logName string) func(*driver, time.Duration) (string, error) {
	return func(d *driver, timeout time.Duration) (string, error) {
		pidBefore, up, err := drive.HaomadRunning(d.cfgDir)
		if err != nil || !up {
			return "", fmt.Errorf("no haomad running before the unlock (err %v)", err)
		}
		start := time.Now()
		detail, err := stepUnlock(d, timeout)
		if err != nil {
			return "", err
		}
		logText, err := os.ReadFile(filepath.Join(d.runDir, logName))
		if err != nil {
			return "", err
		}
		if !healthCheckRan(string(logText)) {
			return "", fmt.Errorf("%s has no %q line: the bearer check did not run", logName, healthCheckLogLine)
		}
		pidAfter, up, err := drive.HaomadRunning(d.cfgDir)
		if err != nil || !up || pidAfter != pidBefore {
			return "", fmt.Errorf("haomad pid %d before, pid %d (running %v) after: the keeper did not keep the haomad it found", pidBefore, pidAfter, up)
		}
		left := timeout - time.Since(start)
		dial, err := stepDial(d, left)
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("%s, bearer check ran, haomad pid %d kept, %s", detail, pidAfter, dial), nil
	}
}

func stepDial(d *driver, timeout time.Duration) (string, error) {
	ctx, cancel := context.WithTimeout(context.Background(), timeout)
	defer cancel()
	v, err := drive.DialHaoma(ctx, d.r)
	if err != nil {
		return "", err
	}
	return fmt.Sprintf("system.welcome protocol_version=%d", v), nil
}

func stepReadSettings(d *driver, timeout time.Duration) (string, error) {
	l, err := d.k.Request(timeout, "read_settings", nil)
	if err != nil {
		return "", err
	}
	fields, ok := l["fields"].(map[string]any)
	if !ok || len(fields) != settingsFields {
		return "", fmt.Errorf("want %d fields: %s", settingsFields, l.Short())
	}
	if l["pin_set"] != false {
		return "", fmt.Errorf("pin_set with the factory PIN: %s", l.Short())
	}
	return fmt.Sprintf("%d fields, pin_set=false, idle_action=%q", settingsFields, fields["idle_action"]), nil
}

const settingsFields = 20

func stepWriteSettings(d *driver, timeout time.Duration) (string, error) {
	l, err := d.k.Request(timeout, "write_settings",
		map[string]any{"fields": map[string]any{"idle_action": "soft-lock", "pin_validity_sec": 5}})
	if err != nil {
		return "", err
	}
	fields, _ := l["fields"].(map[string]any)
	if fields["idle_action"] != "soft-lock" || fields["pin_validity_sec"] != float64(5) {
		return "", fmt.Errorf("the reply does not hold the written values: %s", l.Short())
	}
	return "idle_action=soft-lock pin_validity_sec=5", nil
}

func stepWriteNoticeSnooze(d *driver, timeout time.Duration) (string, error) {
	const notice = "missing_part_pipewire"
	until := time.Now().Add(24 * time.Hour).UnixMilli()
	l, err := d.k.Request(timeout, "write_notice_snooze",
		map[string]any{"notices": []string{notice}, "until": until, "step": 0})
	if err != nil {
		return "", err
	}
	snooze, _ := l["notice_snooze"].(map[string]any)
	entry, _ := snooze[notice].(map[string]any)
	if entry["until"] != float64(until) || entry["step"] != float64(0) {
		return "", fmt.Errorf("the reply does not hold the written entry: %s", l.Short())
	}
	l, err = d.k.Request(timeout, "read_settings", nil)
	if err != nil {
		return "", err
	}
	snooze, _ = l["notice_snooze"].(map[string]any)
	if _, ok := snooze[notice]; !ok {
		return "", fmt.Errorf("read_settings does not show the snoozed notice: %s", l.Short())
	}
	return fmt.Sprintf("%s until=%d step=0", notice, until), nil
}

func stepIdle(mode string) func(*driver, time.Duration) (string, error) {
	return func(d *driver, timeout time.Duration) (string, error) {
		l, err := d.k.Request(timeout, "idle", nil, drive.ModeChanged(mode, "idle"))
		if err != nil {
			return "", err
		}
		if l["mode"] != mode {
			return "", fmt.Errorf("idle ran %v, want %s", l["mode"], mode)
		}
		return "mode=" + mode, nil
	}
}

func stepWaitPinValidity(d *driver, timeout time.Duration) (string, error) {
	start := time.Now()
	if _, err := d.k.ExpectEvent(timeout, "mode_changed",
		map[string]any{"mode": "safe-lock", "reason": "pin_validity"}); err != nil {
		return "", err
	}
	return fmt.Sprintf("after %s", time.Since(start).Round(100*time.Millisecond)), nil
}

var plantedServiceID = strings.Repeat("exportid", 7)

func stepExportLogs(d *driver, timeout time.Duration) (string, error) {
	dir := filepath.Join(d.runDir, "export")
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return "", fmt.Errorf("no export folder: %w", err)
	}

	if err := appendLine(filepath.Join(d.cfgDir, "haoma.stderr.prev"),
		"keeperdrive: planted peer="+plantedServiceID+".onion\n"); err != nil {
		return "", fmt.Errorf("plant the service id: %w", err)
	}
	path := filepath.Join(dir, "haoma-logs-test.zip")
	l, err := d.k.Request(timeout, "export_logs", map[string]any{"path": path})
	if err != nil {
		return "", err
	}
	files, _ := l["files"].(float64)
	if files < 1 {
		return "", fmt.Errorf("want files >= 1: %s", l.Short())
	}
	entries, err := checkExportZip(path, plantedServiceID)
	if err != nil {
		return "", err
	}
	return fmt.Sprintf("files=%d entries=%d", int(files), entries), nil
}

func appendLine(path, line string) error {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_APPEND|os.O_CREATE, 0o600)
	if err != nil {
		return err
	}
	_, err = f.WriteString(line)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return err
}

var bareServiceID = regexp.MustCompile(`[a-z2-7]{56}`)

func redactedOnion(id string) string { return id[:8] + "…" + ".onion" }

func checkExportZip(path, planted string) (int, error) {
	st, err := os.Stat(path)
	if err != nil {
		return 0, errors.New("the export zip is not there")
	}
	if st.Mode().Perm() != 0o600 {
		return 0, fmt.Errorf("the export zip has mode %o, want 600", st.Mode().Perm())
	}
	zr, err := zip.OpenReader(path)
	if err != nil {
		return 0, errors.New("the export zip does not open")
	}
	defer zr.Close()
	if len(zr.File) == 0 {
		return 0, errors.New("the export zip has no entry")
	}
	redacted := false
	for i, f := range zr.File {
		if f.Name == "" || strings.ContainsAny(f.Name, `/\`) || f.Name == "." || f.Name == ".." {
			return 0, fmt.Errorf("entry %d is not a base name", i+1)
		}
		rc, err := f.Open()
		if err != nil {
			return 0, fmt.Errorf("entry %s does not open", f.Name)
		}
		b, err := io.ReadAll(rc)
		rc.Close()
		if err != nil {
			return 0, fmt.Errorf("entry %s does not read", f.Name)
		}
		if bareServiceID.Match(b) {
			return 0, fmt.Errorf("entry %s holds a service id", f.Name)
		}
		if bytes.Contains(b, []byte(redactedOnion(planted))) {
			redacted = true
		}
	}
	if !redacted {
		return 0, errors.New("no entry holds the planted onion, redacted")
	}
	return len(zr.File), nil
}

func stepResetTor(d *driver, timeout time.Duration) (string, error) {
	d.torLogFrom = fileSize(d.torLog())
	l, err := d.k.Request(timeout, "reset_tor", nil)
	if err != nil {
		return "", err
	}
	r, err := drive.ReachOf(l)
	if err != nil {
		return "", err
	}
	old := d.r.Addr
	d.r = r
	return fmt.Sprintf("api_addr %s -> %s", old, r.Addr), nil
}

func (d *driver) torLog() string { return filepath.Join(d.cfgDir, "tor", "tor.log") }

func fileSize(path string) int64 {
	st, err := os.Stat(path)
	if err != nil {
		return 0
	}
	return st.Size()
}

func stepTorReady(d *driver, timeout time.Duration) (string, error) {
	deadline := time.Now().Add(timeout)
	for {
		b, err := os.ReadFile(d.torLog())
		testing, boot := false, false
		if err == nil && int64(len(b)) >= d.torLogFrom {
			testing, boot = torLogReady(string(b[d.torLogFrom:]))
		}
		if testing && boot {
			return "TestingTorNetwork is set, Bootstrapped 100%", nil
		}
		if time.Now().After(deadline) {
			return "", fmt.Errorf("after %s: TestingTorNetwork=%v Bootstrapped100=%v in %s", timeout, testing, boot, d.torLog())
		}
		time.Sleep(2 * time.Second)
	}
}

func stepPanic(d *driver, timeout time.Duration) (string, error) {
	l, err := d.k.Request(timeout, "panic", nil, drive.ModeChanged("soft-lock", "panic"))
	if err != nil {
		return "", err
	}
	if l["mode"] != "soft-lock" {
		return "", fmt.Errorf("panic ran %v, want soft-lock", l["mode"])
	}
	return "mode=soft-lock", nil
}

func stepLock(mode, want string) func(*driver, time.Duration) (string, error) {
	return func(d *driver, timeout time.Duration) (string, error) {
		l, err := d.k.Request(timeout, "lock", map[string]any{"mode": mode}, drive.ModeChanged(want, "person"))
		if err != nil {
			return "", err
		}
		if l["mode"] != want {
			return "", fmt.Errorf("lock gave %v, want %s", l["mode"], want)
		}
		return "mode=" + want, nil
	}
}

func stepDaemonsGone(d *driver, timeout time.Duration) (string, error) {
	deadline := time.Now().Add(timeout)
	for {
		pid, up, err := drive.HaomadRunning(d.cfgDir)
		haomaDown := haomaGone(d.r.Addr)
		if err == nil && !up && haomaDown {
			return "haomad and haoma are gone", nil
		}
		if time.Now().After(deadline) {
			return "", fmt.Errorf("haomad running=%v (pid %d, err %v), haoma answers=%v", up, pid, err, !haomaDown)
		}
		time.Sleep(200 * time.Millisecond)
	}
}

func stepHaomadGone(d *driver, timeout time.Duration) (string, error) {
	deadline := time.Now().Add(timeout)
	for {
		pid, up, err := drive.HaomadRunning(d.cfgDir)
		if err == nil && !up {
			return "haomad is gone", nil
		}
		if time.Now().After(deadline) {
			return "", fmt.Errorf("haomad running=%v (pid %d, err %v)", up, pid, err)
		}
		time.Sleep(200 * time.Millisecond)
	}
}

func stepCloseInput(haomadStays bool) func(*driver, time.Duration) (string, error) {
	return func(d *driver, timeout time.Duration) (string, error) {
		if err := d.k.CloseInput(timeout); err != nil {
			return "", err
		}
		if !haomaGone(d.r.Addr) {
			return "", fmt.Errorf("haoma still answers on %s after the keeper exited", d.r.Addr)
		}
		pid, up, err := drive.HaomadRunning(d.cfgDir)
		if err != nil {
			return "", err
		}
		if up != haomadStays {
			return "", fmt.Errorf("haomad running=%v, want %v", up, haomadStays)
		}
		if up {
			return fmt.Sprintf("keeper exited, haoma gone, haomad pid %d up", pid), nil
		}
		return "keeper exited, nothing left running", nil
	}
}
