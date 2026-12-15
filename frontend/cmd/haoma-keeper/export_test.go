//go:build unix

package main

import (
	"archive/zip"
	"bytes"
	"context"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"syscall"
	"testing"
	"time"

	"haoma-frontend/internal/vault"
)

func fakeLogs() int {
	ctl := os.Getenv(ctlEnv)
	if len(os.Args) > 1 && os.Args[1] == "hold" {
		for i := 0; i < 600 && !exists(filepath.Join(ctl, logsBinName+".release")); i++ {
			time.Sleep(100 * time.Millisecond)
		}
		return 0
	}
	hold := exists(filepath.Join(ctl, logsBinName+".hold"))
	if hold {
		c := exec.Command(os.Args[0], "hold")
		c.Stdout, c.Stderr = os.Stdout, os.Stderr
		_ = c.Start()
	}
	_ = os.WriteFile(filepath.Join(ctl, logsBinName+".started"), []byte(strings.Join(os.Args[1:], "\n")), 0o600)
	if exists(filepath.Join(ctl, logsBinName+".fail")) {
		fmt.Fprintln(os.Stderr, logsBinName+": told to fail")
		return 1
	}
	if hold || exists(filepath.Join(ctl, logsBinName+".block")) {
		time.Sleep(time.Hour)
	}
	return 0
}

const (
	exportServiceID = "abcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrstuvwx"
	exportOnion     = exportServiceID + ".onion"
)

var onionRe = regexp.MustCompile(`[a-z2-7]{56}`)

func writeLog(t *testing.T, path, body string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(body), 0o600); err != nil {
		t.Fatal(err)
	}
}

func emptyDir(t *testing.T, dir string) {
	t.Helper()
	entries, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	if len(entries) != 0 {
		t.Fatalf("%s is not empty: %v", dir, entries)
	}
}

func exportTemps(t *testing.T, root string) []string {
	t.Helper()
	entries, err := os.ReadDir(root)
	if err != nil {
		t.Fatal(err)
	}
	var s []string
	for _, e := range entries {
		if strings.HasPrefix(e.Name(), exportTmpPrefix) {
			s = append(s, e.Name())
		}
	}
	return s
}

func waitNoExportTemp(t *testing.T, root string) {
	t.Helper()
	deadline := time.Now().Add(10 * time.Second)
	for len(exportTemps(t, root)) != 0 {
		if time.Now().After(deadline) {
			t.Fatalf("an export temp dir stayed: %v", exportTemps(t, root))
		}
		time.Sleep(10 * time.Millisecond)
	}
}

func TestExportLogsRedactsAndZips(t *testing.T) {
	bin := filepath.Join(t.TempDir(), logsBinName)
	build := exec.Command("go", "build", "-o", bin, "haoma-frontend/cmd/haoma-logs")
	if out, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build haoma-logs: %v: %s", err, out)
	}
	home, config := t.TempDir(), t.TempDir()
	t.Setenv("HOME", home)
	t.Setenv("XDG_CONFIG_HOME", config)
	root, state, keeperDir, outDir, elsewhere := t.TempDir(), t.TempDir(), t.TempDir(), t.TempDir(), t.TempDir()
	line := "time=2026-12-02T10:00:00Z level=INFO msg=\"dial\" peer=" + exportOnion + " id=" + exportServiceID + "\n"
	writeLog(t, filepath.Join(state, "haoma-notes.log"), line)
	writeLog(t, filepath.Join(state, "haoma-notes.log.1"), line)

	writeLog(t, filepath.Join(state, "haoma-keeper.log"), "decoy\n")
	keeperLog := filepath.Join(keeperDir, "haoma-keeper.log")
	writeLog(t, keeperLog, line)
	writeLog(t, keeperLog+rotatedLogSuffix, line)
	writeLog(t, filepath.Join(root, haomadLogName), line)
	writeLog(t, filepath.Join(root, haomaStderrName+".prev"), line)
	writeLog(t, filepath.Join(root, torDirName, "tor.log"), line)
	writeLog(t, filepath.Join(root, "vault.enc"), line)
	secret := filepath.Join(elsewhere, "secret.log")
	writeLog(t, secret, "decoy\n")
	if err := os.Symlink(secret, filepath.Join(root, haomaLogName)); err != nil {
		t.Fatal(err)
	}
	if err := syscall.Mkfifo(filepath.Join(root, haomadStderrName), 0o600); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(outDir, "logs.zip")
	if err := os.Symlink(secret, path); err != nil {
		t.Fatal(err)
	}

	r := runExport(context.Background(), "t-1", bin, root, exportSources(root, state, keeperLog), path)
	if r.code != "" || r.files != 7 {
		t.Fatalf("export: %+v, want 7 files", r)
	}
	fi, err := os.Lstat(path)
	if err != nil {
		t.Fatal(err)
	}
	if !fi.Mode().IsRegular() || fi.Mode().Perm() != 0o600 {
		t.Fatalf("zip mode %v, want a regular file 0600", fi.Mode())
	}
	zr, err := zip.OpenReader(path)
	if err != nil {
		t.Fatal(err)
	}
	defer func() { _ = zr.Close() }()
	var names []string
	for _, f := range zr.File {
		names = append(names, f.Name)
		rc, err := f.Open()
		if err != nil {
			t.Fatal(err)
		}
		b, err := io.ReadAll(rc)
		_ = rc.Close()
		if err != nil {
			t.Fatal(err)
		}
		if onionRe.Match(b) || !bytes.Contains(b, []byte("dial")) {
			t.Fatalf("%s: an onion is left, or the line is gone: %q", f.Name, b)
		}
	}
	want := []string{"haoma-keeper.log", "haoma-keeper.log.prev", "haoma-notes.1.log", "haoma-notes.log",
		haomaStderrName + ".prev", haomadLogName, "tor.log"}
	slices.Sort(names)
	slices.Sort(want)
	if !slices.Equal(names, want) {
		t.Fatalf("zip entries %v, want %v", names, want)
	}
	if b, err := os.ReadFile(secret); err != nil || string(b) != "decoy\n" {
		t.Fatalf("the file behind the link at the path changed: %q, %v", b, err)
	}
	out, err := os.ReadDir(outDir)
	if err != nil || len(out) != 1 {
		t.Fatalf("the target folder holds %v, want the zip only", out)
	}
	if s := exportTemps(t, root); len(s) != 0 {
		t.Fatalf("export temp dirs left: %v", s)
	}
	emptyDir(t, home)
	emptyDir(t, config)
}

func TestExportLogsNoLogs(t *testing.T) {
	root := t.TempDir()
	path := filepath.Join(t.TempDir(), "logs.zip")
	r := runExport(context.Background(), "t-1", "/nonexistent", root, exportSources(t.TempDir(), "", ""), path)
	if r.code != codeNoLogs || exists(path) {
		t.Fatalf("export: %+v, want no_logs and no zip", r)
	}
	emptyDir(t, root)
}

func exportStarted(t *testing.T, h *harness, id, ctlFile string) string {
	t.Helper()
	writeLog(t, filepath.Join(h.root, haomadLogName), "a line\n")
	h.touch(ctlFile)
	path := filepath.Join(t.TempDir(), "logs.zip")
	h.send(id, "export_logs", map[string]any{"path": path})
	deadline := time.Now().Add(10 * time.Second)
	for !exists(filepath.Join(h.ctl, logsBinName+".started")) {
		if time.Now().After(deadline) {
			t.Fatal("the redactor did not start")
		}
		time.Sleep(10 * time.Millisecond)
	}
	return path
}

func TestExportLogsLockStopsIt(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	path := exportStarted(t, h, "e-1", logsBinName+".block")
	h.send("l-1", "lock", map[string]any{"mode": "hard-lock"})
	h.expectFail("e-1", codeLocked)
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("l-1")
	waitNoExportTemp(t, h.root)
	emptyDir(t, filepath.Dir(path))
}

func TestExportLogsLockDoesNotWait(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	t.Cleanup(func() { h.touch(logsBinName + ".release") })
	exportStarted(t, h, "e-1", logsBinName+".hold")
	start := time.Now()
	h.send("l-1", "lock", map[string]any{"mode": "hard-lock"})
	h.expectFail("e-1", codeLocked)
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("l-1")
	if d := time.Since(start); d > 3*time.Second {
		t.Fatalf("the lock took %v", d)
	}

	if s := exportTemps(t, h.root); len(s) != 1 {
		t.Fatalf("export temp dirs in the cfg-dir: %v, want the held one", s)
	}
}

func TestExportLogsRefusedWhileLocked(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.IdleAction = "soft-lock" }})
	h.started()
	writeLog(t, filepath.Join(h.root, haomadLogName), "a line\n")
	path := filepath.Join(t.TempDir(), "logs.zip")
	h.send("e-1", "export_logs", map[string]any{"path": path})
	h.expectFail("e-1", codeLocked)
	h.unlock("k-1")
	h.send("i-1", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("i-1")
	h.send("e-2", "export_logs", map[string]any{"path": path})
	h.expectFail("e-2", codeLocked)
	if exists(filepath.Join(h.ctl, logsBinName+".started")) || exists(path) {
		t.Fatal("a refused export ran the redactor or wrote the zip")
	}
}

func TestExportLogsResetTorFailedStopsIt(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	exportStarted(t, h, "e-1", logsBinName+".block")
	h.touch("haoma.fail")
	h.send("k-2", "reset_tor", nil)
	h.expectFail("e-1", codeLocked)
	h.expectModeChanged("hard-lock", reasonDaemonFailed)
	h.expectFail("k-2", codeDaemonFailed)
	waitNoExportTemp(t, h.root)
}

func TestExportLogsSelfDestructWaitsForIt(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PanicAction = panicSelfDestruct }})
	h.started()
	h.unlock("k-1")
	t.Cleanup(func() { h.touch(logsBinName + ".release") })
	exportStarted(t, h, "e-1", logsBinName+".hold")
	h.send("p-1", "panic", nil)
	h.expectFail("e-1", codeLocked)
	h.expectModeChanged("hard-lock", reasonPanic)
	h.expectOK("p-1")
	h.quiet(500 * time.Millisecond)
	h.touch(logsBinName + ".release")
	h.expectEvent("erased", map[string]any{"complete": true, "self_destruct": true})
	if s := exportTemps(t, h.root); len(s) != 0 {
		t.Fatalf("export temp dirs left after the erase: %v", s)
	}
}

func TestExportLogsEraseStopsIt(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	exportStarted(t, h, "e-1", logsBinName+".block")
	h.send("k-2", "erase", nil)
	h.expectFail("e-1", codeLocked)
	h.expectModeChanged("hard-lock", reasonErase)
	h.expectOK("k-2")
	waitNoExportTemp(t, h.root)
}

func TestExportLogsRedactFails(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	path := exportStarted(t, h, "e-1", logsBinName+".fail")
	h.expectFail("e-1", codeRedactFailed)
	emptyDir(t, filepath.Dir(path))
	waitNoExportTemp(t, h.root)
}

func TestExportTempsSweptAtStart(t *testing.T) {
	h := newHarness(t, setup{before: func(root string) {
		writeLog(t, filepath.Join(root, exportTmpPrefix+"old", "logs", haomadLogName), "a line\n")
	}})
	h.started()
	if s := exportTemps(t, h.root); len(s) != 0 {
		t.Fatalf("export temp dirs left: %v", s)
	}
}

func TestExportLogsBusy(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	path := exportStarted(t, h, "e-1", logsBinName+".block")
	h.send("e-2", "export_logs", map[string]any{"path": path})
	h.expectFail("e-2", codeBusy)
	h.send("l-1", "lock", map[string]any{"mode": "hard-lock"})
	h.expectFail("e-1", codeLocked)
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("l-1")
}

func TestExportLogsBadPath(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("e-1", "export_logs", map[string]any{"path": "logs.zip"})
	h.expectFail("e-1", codeBadRequest)
	h.send("e-2", "export_logs", map[string]any{"path": filepath.Join(t.TempDir(), "no", "logs.zip")})
	h.expectFail("e-2", codeBadRequest)

	h.send("e-3", "export_logs", map[string]any{"path": filepath.Join(h.root, haomadLogName)})
	h.expectFail("e-3", codeBadRequest)
	state := t.TempDir()
	h.send("e-4", "export_logs", map[string]any{"path": filepath.Join(state, "haoma-notes.log"), "state_dir": state})
	h.expectFail("e-4", codeBadRequest)
}
