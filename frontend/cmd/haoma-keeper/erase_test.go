//go:build unix

package main

import (
	"log/slog"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"syscall"
	"testing"
	"time"

	"haoma-frontend/internal/disguise"
	"haoma-frontend/internal/logging"
	"haoma-frontend/internal/vault"
)

func (h *harness) simulateHaomadErase() {
	h.t.Helper()
	entries, err := os.ReadDir(h.root)
	if err != nil {
		h.t.Fatal(err)
	}
	for _, e := range entries {
		if err := os.RemoveAll(filepath.Join(h.root, e.Name())); err != nil {
			h.t.Fatal(err)
		}
	}
}

func (h *harness) rootNames() []string {
	h.t.Helper()
	entries, err := os.ReadDir(h.root)
	if err != nil {
		h.t.Fatal(err)
	}
	var names []string
	for _, e := range entries {
		names = append(names, e.Name())
	}
	slices.Sort(names)
	return names
}

func (h *harness) startedOver(id string) {
	h.t.Helper()
	want := []string{disguise.FileName, vaultLockName}
	slices.Sort(want)
	if got := h.rootNames(); !slices.Equal(got, want) {
		h.t.Fatalf("the cfg-dir holds %v after the erase, want %v", got, want)
	}
	h.send(id, "check_pin", map[string]any{"pin": factoryUnlockPIN})
	if m := h.expectOK(id); m["match"] != true {
		h.t.Fatalf("the factory unlock PIN does not match after the erase: %v", m)
	}
}

func TestEraseWaitsForHaomadThenStartsOver(t *testing.T) {
	logFile := writeKeeperLogs(t)
	h := newHarness(t, setup{logFile: logFile})
	h.started()
	h.unlock("k-1")
	pass, out := h.sessionBuffers()
	h.send("k-2", "erase", nil)
	h.expectModeChanged("hard-lock", reasonErase)
	if m := h.expectOK("k-2"); m["mode"] != "hard-lock" {
		t.Fatalf("erase reply %v", m)
	}
	h.sessionZeroed(pass, out, "the erase")
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop")

	h.send("k-3", "lock", map[string]any{"mode": "hard-lock"})
	h.expectOK("k-3")
	h.send("k-4", "panic", nil)
	h.expectOK("k-4")
	h.quiet(300 * time.Millisecond)
	if !h.alive("haomad") {
		t.Fatalf("haomad was stopped while it erased")
	}
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start", "haoma_stop"}) {
		t.Fatalf("order %v", got)
	}
	h.send("k-5", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-5", codeErasing)
	h.send("k-6", "erase", nil)
	h.expectOK("k-6")

	h.simulateHaomadErase()
	h.kill("haomad")
	h.expectEvent("erased", map[string]any{"first_run": true, "vault_exists": false, "mode": "hard-lock",
		"arm_keys": "", "complete": true, "system_tor": false, "self_destruct": false})

	expectKeeperLogs(t, logFile, true)
	h.startedOver("k-7")

	h.send("k-8", "erase", nil)
	h.expectOK("k-8")
	h.quiet(200 * time.Millisecond)
	if !strings.Contains(h.log.String(), "erase after the erase finished") {
		t.Fatalf("the late erase was not logged as done")
	}
}

func TestEraseWaitsForAnAttachedHaomadsPid(t *testing.T) {
	h := newHarness(t, setup{preHaomad: true})
	h.startedAs(false, true, "safe-lock")
	h.unlock("k-1")
	h.send("k-2", "erase", nil)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-2")
	if err := os.Remove(filepath.Join(h.root, runtimeFileName)); err != nil {
		t.Fatal(err)
	}
	h.quiet(500 * time.Millisecond)
	if !h.k.erasing {
		t.Fatalf("the erase ended with haomad's pid alive")
	}
	h.simulateHaomadErase()
	h.kill("haomad")
	h.expectEvent("erased", map[string]any{"first_run": true, "vault_exists": false, "complete": true})
	h.startedOver("k-3")
}

func TestEraseRunsPastAPassedDeadline(t *testing.T) {
	h := softLocked(t, 600, time.Hour)
	h.skew.Store(int64(601 * time.Second))
	h.send("k-3", "erase", nil)
	h.expectModeChanged("safe-lock", reasonPinValidity)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-3")
	if !h.k.erasing {
		t.Fatalf("the erase was not taken")
	}
}

func TestShutdownWaitsForTheErase(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "erase", nil)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-2")
	pid := h.pid("haomad")
	go func() {
		time.Sleep(300 * time.Millisecond)
		entries, _ := os.ReadDir(h.root)
		for _, e := range entries {
			_ = os.RemoveAll(filepath.Join(h.root, e.Name()))
		}
		_ = syscall.Kill(pid, syscall.SIGKILL)
	}()
	h.closeInput()
	want := []string{disguise.FileName, vaultLockName}
	slices.Sort(want)
	if got := h.rootNames(); !slices.Equal(got, want) {
		t.Fatalf("the cfg-dir holds %v after the shutdown, want %v", got, want)
	}
	if !strings.Contains(h.log.String(), "waiting for the haomad that erases") {
		t.Fatalf("the shutdown did not wait")
	}
}

func TestEraseStuckHaomadIsStoppedAndErased(t *testing.T) {
	h := newHarness(t, setup{ignoreTerm: true, stopTimeout: 400 * time.Millisecond, eraseExit: 300 * time.Millisecond})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "erase", nil)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-2")
	h.expectEvent("erased", map[string]any{"first_run": true, "vault_exists": false, "complete": true})
	if h.alive("haomad") {
		t.Fatalf("the stuck haomad still runs")
	}
	h.startedOver("k-3")
}

func TestEraseRefusedWithNoHaomadAndAVault(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-1", "erase", nil)
	h.expectFail("k-1", codeNotErasing)
	if !exists(filepath.Join(h.root, vaultFileName)) {
		t.Fatalf("the vault went")
	}
}

func TestEraseAfterHaomadEnded(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonPerson)
	h.expectOK("k-2")
	h.simulateHaomadErase()
	h.kill("haomad")

	h.expectEvent("daemon_died", map[string]any{"name": "haomad"})
	h.expectModeChanged("hard-lock", reasonDaemonDied)
	h.expectEvent("erased", map[string]any{"first_run": true, "vault_exists": false, "complete": true})
	h.send("k-3", "erase", nil)
	h.expectOK("k-3")
	h.startedOver("k-4")
}

func TestEraseLineAfterHaomadEndedFinishes(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("k-2")
	if err := os.Remove(filepath.Join(h.root, vaultFileName)); err != nil {
		t.Fatal(err)
	}
	h.send("k-3", "erase", nil)
	h.expectEvent("erased", map[string]any{"first_run": true, "vault_exists": false, "complete": true})
	h.expectOK("k-3")
	h.startedOver("k-4")
}

func TestHaomadDiedWithTheVaultErasesNothing(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.kill("haomad")
	h.expectEvent("daemon_died", map[string]any{"name": "haomad"})
	h.expectModeChanged("hard-lock", reasonDaemonDied)
	h.quiet(300 * time.Millisecond)
	if !exists(filepath.Join(h.root, vaultFileName)) {
		t.Fatalf("the vault went")
	}
}

func TestSelfDestructFromHardLock(t *testing.T) {
	logFile := writeKeeperLogs(t)
	h := newHarness(t, setup{logFile: logFile, payload: func(p *vault.Payload) { p.PanicAction = panicSelfDestruct }})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("k-2")
	h.send("k-3", "panic", nil)

	if m := h.expectOK("k-3"); m["mode"] != "hard-lock" {
		t.Fatalf("panic reply %v", m)
	}
	h.expectEvent("erased", map[string]any{"first_run": true, "vault_exists": false, "mode": "hard-lock",
		"complete": true, "self_destruct": true})
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop", "haomad_stop")
	h.startedOver("k-4")

	expectKeeperLogs(t, logFile, false)

	h.send("k-5", "panic", nil)
	h.expectOK("k-5")
	h.quiet(200 * time.Millisecond)
}

func TestPanicBeforeUnlockErasesNothing(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PanicAction = panicSelfDestruct }})
	h.started()
	h.send("k-1", "panic", nil)
	h.expectOK("k-1")
	h.quiet(200 * time.Millisecond)
	if !exists(filepath.Join(h.root, vaultFileName)) {
		t.Fatalf("the vault went")
	}
}

func TestEraseRootRefuses(t *testing.T) {
	file := filepath.Join(t.TempDir(), "f")
	if err := os.WriteFile(file, nil, 0o600); err != nil {
		t.Fatal(err)
	}
	home, err := os.UserHomeDir()
	if err != nil {
		t.Fatal(err)
	}
	for _, root := range []string{"", "relative/dir", "/", home, file, filepath.Join(t.TempDir(), "missing")} {
		if err := eraseRoot(root); err == nil {
			t.Errorf("eraseRoot(%q) erased", root)
		}
	}
}

func TestEraseRootEmptiesTheRoot(t *testing.T) {
	root := t.TempDir()
	outside := filepath.Join(t.TempDir(), "kept")
	if err := os.WriteFile(outside, []byte("x"), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(root, "backend", "deep"), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(root, "vault.enc"), []byte("x"), 0o600); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(outside, filepath.Join(root, "link")); err != nil {
		t.Fatal(err)
	}
	if err := eraseRoot(root); err != nil {
		t.Fatal(err)
	}
	entries, err := os.ReadDir(root)
	if err != nil || len(entries) != 0 {
		t.Fatalf("the root holds %v (%v)", entries, err)
	}
	if !exists(outside) {
		t.Fatalf("the link's target went")
	}

	locked := filepath.Join(root, "secret-name")
	if err := os.MkdirAll(filepath.Join(locked, "inner"), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(locked, 0o500); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = os.Chmod(locked, 0o700) })
	err = eraseRoot(root)
	if err == nil {
		if os.Geteuid() == 0 {
			t.Skip("root removes a read-only directory")
		}
		t.Fatalf("a read-only directory was emptied")
	}
	if strings.Contains(err.Error(), "secret-name") || strings.Contains(err.Error(), "inner") {
		t.Fatalf("the error names an entry: %v", err)
	}
}

func writeKeeperLogs(t *testing.T) string {
	t.Helper()
	logFile := filepath.Join(t.TempDir(), "haoma-keeper.log")
	for _, p := range []string{logFile, logFile + rotatedLogSuffix} {
		if err := os.WriteFile(p, []byte("a line before\n"), 0o600); err != nil {
			t.Fatal(err)
		}
	}
	return logFile
}

func expectKeeperLogs(t *testing.T, logFile string, kept bool) {
	t.Helper()
	b, err := os.ReadFile(logFile)
	if err != nil {
		t.Fatalf("the log: %v", err)
	}
	_, prevErr := os.Stat(logFile + rotatedLogSuffix)
	if kept {
		if len(b) == 0 || prevErr != nil {
			t.Fatalf("the logs went: log %d bytes, rotated copy %v", len(b), prevErr)
		}
		return
	}
	if len(b) != 0 || !os.IsNotExist(prevErr) {
		t.Fatalf("the logs stayed: log %q, rotated copy %v", b, prevErr)
	}
}

func TestSelfDestructWhileHaomadErasesClearsTheLog(t *testing.T) {
	logFile := writeKeeperLogs(t)
	h := newHarness(t, setup{logFile: logFile, payload: func(p *vault.Payload) { p.PanicAction = panicSelfDestruct }})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "erase", nil)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-2")
	h.send("k-3", "panic", nil)
	h.expectOK("k-3")
	expectKeeperLogs(t, logFile, true)
	h.simulateHaomadErase()
	h.kill("haomad")
	h.expectEvent("erased", map[string]any{"complete": true, "self_destruct": true})

	h.startedOver("k-4")
	expectKeeperLogs(t, logFile, false)
}

func TestSelfDestructLeavesNoLineInTheLog(t *testing.T) {
	logFile := writeKeeperLogs(t)
	h := newHarness(t, setup{logFile: logFile, payload: func(p *vault.Payload) { p.PanicAction = panicSelfDestruct }})
	f, err := os.OpenFile(logFile, os.O_APPEND|os.O_WRONLY, 0o600)
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = f.Close() }()
	slog.SetDefault(slog.New(slog.NewTextHandler(f, &slog.HandlerOptions{Level: slog.LevelDebug})))
	h.started()
	h.unlock("k-1")
	h.send("k-2", "panic", nil)
	h.expectModeChanged("hard-lock", reasonPanic)
	h.expectOK("k-2")
	h.expectEvent("erased", map[string]any{"self_destruct": true})

	h.startedOver("k-3")
	b, err := os.ReadFile(logFile)
	if err != nil {
		t.Fatal(err)
	}
	for _, word := range []string{"panic", "erase", "destruct", "k-2"} {
		if strings.Contains(strings.ToLower(string(b)), word) {
			t.Fatalf("the log names %q after self-destruct:\n%s", word, b)
		}
	}
}

func TestClearLogKeepsTheWriterAppending(t *testing.T) {
	logFile := filepath.Join(t.TempDir(), "haoma-keeper.log")

	logger, closeLog, err := logging.New(logging.Config{Level: "info", File: logFile, Service: "t", MaxBytes: 200})
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = closeLog() }()
	logger.Info("before the clear, one line long enough to fill most of the cap of this test's log file, " +
		"and a little more")
	if got := clearLog(logFile); got != logCleared {
		t.Fatalf("clearLog = %q", got)
	}
	logger.Info("after")
	if _, err := os.Stat(logFile + rotatedLogSuffix); err != nil {
		t.Fatalf("the line after the clear did not rotate the log: %v", err)
	}
	for _, p := range []string{logFile, logFile + rotatedLogSuffix} {
		b, err := os.ReadFile(p)
		if err != nil && !os.IsNotExist(err) {
			t.Fatal(err)
		}
		if strings.Contains(string(b), "before") {
			t.Fatalf("%s holds a line from before the clear:\n%s", filepath.Base(p), b)
		}
	}
	if b, _ := os.ReadFile(logFile); !strings.Contains(string(b), "after") {
		t.Fatalf("the line after the clear is not in the log: %q", b)
	}
	if got := clearLog("-"); got != logStderr {
		t.Fatalf("clearLog(-) = %q", got)
	}
}

func TestSelfDestructThenQuitClearsTheLogAtShutdown(t *testing.T) {
	logFile := writeKeeperLogs(t)
	h := newHarness(t, setup{logFile: logFile, eraseExit: 300 * time.Millisecond,
		payload: func(p *vault.Payload) { p.PanicAction = panicSelfDestruct }})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "erase", nil)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-2")
	h.send("k-3", "panic", nil)
	h.expectOK("k-3")
	expectKeeperLogs(t, logFile, true)
	h.closeInput()
	if !strings.Contains(h.log.String(), "it is left to finish") {
		t.Fatalf("the shutdown finished the erase; this test wants haomad left to finish")
	}
	expectKeeperLogs(t, logFile, false)
}
