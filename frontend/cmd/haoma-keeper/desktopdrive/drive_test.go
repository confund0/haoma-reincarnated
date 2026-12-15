package main

import (
	"context"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

func TestStepTable(t *testing.T) {
	want := []string{"fresh-config", "peer-up", "sib-up", "test", "sib-down", "peer-down", "on-chutney", "nothing-left"}
	ss := steps()
	if len(ss) != len(want) {
		t.Fatalf("got %d steps, want %d", len(ss), len(want))
	}
	for i, s := range ss {
		if s.name != want[i] {
			t.Fatalf("step %d name %q, want %q", i, s.name, want[i])
		}
		if s.run == nil {
			t.Fatalf("step %q has no run func", s.name)
		}
		if strings.Contains(s.name, " ") {
			t.Fatalf("step name %q has a space", s.name)
		}
	}
}

func TestTestEnv(t *testing.T) {
	base := []string{
		"PATH=/bin",
		"XDG_DATA_HOME=/home/x",
		"QT_QPA_PLATFORM=xcb",
		"HOME=/home/x",
	}
	env := buildTestEnv(base, "/run", "/usr/bin/tor", "/run/xdg/config", "/run/xdg/data", "/run/xdg/state", "")

	counts := map[string]int{}
	for _, kv := range env {
		i := strings.IndexByte(kv, '=')
		counts[kv[:i]]++
	}

	for _, kv := range env {
		if kv == "XDG_DATA_HOME=/home/x" || kv == "QT_QPA_PLATFORM=xcb" {
			t.Fatalf("inherited value %q survived", kv)
		}
	}

	want := map[string]string{
		"QT_QPA_PLATFORM":   "offscreen",
		"XDG_CONFIG_HOME":   "/run/xdg/config",
		"XDG_DATA_HOME":     "/run/xdg/data",
		"XDG_STATE_HOME":    "/run/xdg/state",
		"HAOMA_E2E_RUN_DIR": "/run",
		"HAOMA_E2E_TOR_BIN": "/usr/bin/tor",
	}
	for key, val := range want {
		if counts[key] != 1 {
			t.Fatalf("%s: found %d times, want 1", key, counts[key])
		}
		found := false
		for _, kv := range env {
			if kv == key+"="+val {
				found = true
			}
		}
		if !found {
			t.Fatalf("%s=%s not in env", key, val)
		}
	}
	if counts["PATH"] != 1 || counts["HOME"] != 1 {
		t.Fatalf("an untouched entry was dropped: %v", counts)
	}
}

func TestTestEnvPeerFDs(t *testing.T) {
	base := []string{"PATH=/bin"}

	env := buildTestEnv(base, "/run", "/usr/bin/tor", "/run/xdg/config", "/run/xdg/data", "/run/xdg/state", "3,4")
	found := false
	for _, kv := range env {
		if kv == "HAOMA_E2E_PEER_FDS=3,4" {
			found = true
		}
	}
	if !found {
		t.Fatalf("HAOMA_E2E_PEER_FDS=3,4 not in env: %v", env)
	}

	env = buildTestEnv(base, "/run", "/usr/bin/tor", "/run/xdg/config", "/run/xdg/data", "/run/xdg/state", "")
	for _, kv := range env {
		if strings.HasPrefix(kv, "HAOMA_E2E_PEER_FDS=") {
			t.Fatalf("HAOMA_E2E_PEER_FDS set with no peerFDs: %v", env)
		}
	}
}

func TestTestDetail(t *testing.T) {
	ok, detail := parseTestResult("********* Start *********\nTotals: 3 passed, 0 failed\n", 0)
	if !ok || detail != "Totals: 3 passed, 0 failed" {
		t.Fatalf("got ok=%v detail=%q", ok, detail)
	}

	ok, detail = parseTestResult("nothing useful here\n", 0)
	if ok || detail != "exit 0: no Totals line" {
		t.Fatalf("got ok=%v detail=%q", ok, detail)
	}

	ok, detail = parseTestResult("FAIL!  : Suite::case() some mismatch\nTotals: 2 passed, 1 failed\n", 1)
	if ok || detail != "exit 1: FAIL!  : Suite::case() some mismatch" {
		t.Fatalf("got ok=%v detail=%q", ok, detail)
	}
}

func TestProcsUnder(t *testing.T) {
	root := t.TempDir()
	bin := filepath.Join(root, "bin")
	binSibling := filepath.Join(root, "binx")
	torBin := "/usr/bin/tor"
	if err := os.MkdirAll(bin, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(binSibling, 0o700); err != nil {
		t.Fatal(err)
	}

	mkProc := func(pid int, link string, cmdline string) {
		dir := filepath.Join(root, "proc", strconv.Itoa(pid))
		if err := os.MkdirAll(dir, 0o700); err != nil {
			t.Fatal(err)
		}
		if cmdline != "" {
			if err := os.WriteFile(filepath.Join(dir, "cmdline"), []byte(cmdline), 0o600); err != nil {
				t.Fatal(err)
			}
		}
		if link == "" {
			return
		}
		if err := os.Symlink(link, filepath.Join(dir, "exe")); err != nil {
			t.Fatal(err)
		}
	}

	mkProc(1, filepath.Join(bin, "haoma-keeper"), "")
	mkProc(2, filepath.Join(bin, "haomad")+" (deleted)", "")
	mkProc(3, filepath.Join(root, "other", "thing"), "")
	mkProc(4, filepath.Join(binSibling, "foo"), "")
	mkProc(5, "", "")
	mkProc(6, torBin, "tor\x00-f\x00"+filepath.Join(root, "cfg", "tor", "torrc"))
	mkProc(7, torBin, "tor\x00-f\x00"+filepath.Join(root, "cfgx", "tor", "torrc"))
	mkProc(8, "/usr/bin/tail", "tail\x00-f\x00"+filepath.Join(root, "cfg", "haomad.log"))
	mkProc(9, torBin, "tor\x00-f\x00"+filepath.Join(root, "peer", "cfg", "tor", "torrc"))
	mkProc(10, torBin, "tor\x00-f\x00"+filepath.Join(root, "otherrun", "peer", "cfg", "tor", "torrc"))
	if err := os.MkdirAll(filepath.Join(root, "proc", "not-a-pid"), 0o700); err != nil {
		t.Fatal(err)
	}

	got, err := procsUnder(filepath.Join(root, "proc"), bin, root, torBin)
	if err != nil {
		t.Fatal(err)
	}
	pids := map[int]bool{}
	for _, p := range got {
		pids[p.pid] = true
	}
	if len(got) != 4 || !pids[1] || !pids[2] || !pids[6] || !pids[9] {
		t.Fatalf("got %+v, want pids 1, 2, 6 and 9 only", got)
	}
	for _, p := range got {
		if p.pid == 2 && strings.Contains(p.exe, "(deleted)") {
			t.Fatalf("pid 2 exe %q keeps the deleted suffix", p.exe)
		}
	}
}

func TestProcsUnderSymlinkedBinDir(t *testing.T) {
	root := t.TempDir()
	real := filepath.Join(root, "real-bin")
	if err := os.MkdirAll(real, 0o700); err != nil {
		t.Fatal(err)
	}
	link := filepath.Join(root, "bin")
	if err := os.Symlink(real, link); err != nil {
		t.Fatal(err)
	}

	dir := filepath.Join(root, "proc", "9")
	if err := os.MkdirAll(dir, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(real, "haoma-keeper"), filepath.Join(dir, "exe")); err != nil {
		t.Fatal(err)
	}

	got, err := procsUnder(filepath.Join(root, "proc"), link, root, "/usr/bin/tor")
	if err != nil {
		t.Fatal(err)
	}
	if len(got) != 1 || got[0].pid != 9 {
		t.Fatalf("got %+v, want pid 9 via the symlinked bin dir", got)
	}
}

func TestProcsUnderCfgSymlink(t *testing.T) {
	root := t.TempDir()
	real := filepath.Join(root, "real-run")
	bin := filepath.Join(real, "bin")
	cfg := filepath.Join(real, "cfg")
	if err := os.MkdirAll(bin, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(cfg, 0o700); err != nil {
		t.Fatal(err)
	}
	runLink := filepath.Join(root, "run")
	if err := os.Symlink(real, runLink); err != nil {
		t.Fatal(err)
	}
	torBin := "/usr/bin/tor"

	mkTor := func(pid int, cmdline string) {
		dir := filepath.Join(root, "proc", strconv.Itoa(pid))
		if err := os.MkdirAll(dir, 0o700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(dir, "cmdline"), []byte(cmdline), 0o600); err != nil {
			t.Fatal(err)
		}
		if err := os.Symlink(torBin, filepath.Join(dir, "exe")); err != nil {
			t.Fatal(err)
		}
	}

	mkTor(10, "tor\x00-f\x00"+filepath.Join(runLink, "cfg", "tor", "torrc"))
	mkTor(11, "tor\x00-f\x00"+filepath.Join(real, "cfg", "tor", "torrc"))

	got, err := procsUnder(filepath.Join(root, "proc"), bin, runLink, torBin)
	if err != nil {
		t.Fatal(err)
	}
	pids := map[int]bool{}
	for _, p := range got {
		pids[p.pid] = true
	}
	if len(got) != 2 || !pids[10] || !pids[11] {
		t.Fatalf("got %+v, want pids 10 and 11 (raw and resolved cfg path)", got)
	}
}

func TestOnChutney(t *testing.T) {
	cfg := t.TempDir()
	ok, detail := onChutneyDetail(cfg)
	if !ok || detail != "no tor started" {
		t.Fatalf("no tor.log: got ok=%v detail=%q", ok, detail)
	}

	haomadRanCfg := t.TempDir()
	if err := os.WriteFile(filepath.Join(haomadRanCfg, "haomad.log"), []byte("haomad started\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	ok, detail = onChutneyDetail(haomadRanCfg)
	wantDetail := fmt.Sprintf("haomad ran but tor's log is not at %s", filepath.Join(haomadRanCfg, "tor", "tor.log"))
	if ok || detail != wantDetail {
		t.Fatalf("haomad.log, no tor.log: got ok=%v detail=%q, want FAIL %q", ok, detail, wantDetail)
	}

	torDir := filepath.Join(cfg, "tor")
	if err := os.MkdirAll(torDir, 0o700); err != nil {
		t.Fatal(err)
	}
	logPath := filepath.Join(torDir, "tor.log")

	if err := os.WriteFile(logPath, []byte("Nov 16 TestingTorNetwork is set\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	ok, _ = onChutneyDetail(cfg)
	if !ok {
		t.Fatal("tor.log with the testing-network line should pass")
	}

	if err := os.WriteFile(logPath, []byte("Nov 16 Bootstrapped 100%\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	ok, detail = onChutneyDetail(cfg)
	if ok || !strings.Contains(detail, "TestingTorNetwork is set") {
		t.Fatalf("tor.log without the line should FAIL, got ok=%v detail=%q", ok, detail)
	}
}

func TestPeerOnChutney(t *testing.T) {
	missing := t.TempDir()
	ok, detail := peerOnChutneyDetail(missing)
	if ok || !strings.Contains(detail, "tor.log") {
		t.Fatalf("missing peer tor.log should FAIL, got ok=%v detail=%q", ok, detail)
	}

	withLine := t.TempDir()
	torDir := filepath.Join(withLine, "tor")
	if err := os.MkdirAll(torDir, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(torDir, "tor.log"), []byte("Nov 20 TestingTorNetwork is set\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	ok, _ = peerOnChutneyDetail(withLine)
	if !ok {
		t.Fatal("peer tor.log with the testing-network line should pass")
	}

	withoutLine := t.TempDir()
	torDir = filepath.Join(withoutLine, "tor")
	if err := os.MkdirAll(torDir, 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(torDir, "tor.log"), []byte("Nov 20 Bootstrapped 100%\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	ok, detail = peerOnChutneyDetail(withoutLine)
	if ok || !strings.Contains(detail, "TestingTorNetwork is set") {
		t.Fatalf("peer tor.log without the line should FAIL, got ok=%v detail=%q", ok, detail)
	}
}

func TestWalkStopsWhenCancelled(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	cancel()

	ran := false
	ss := []step{{"only", func(ctx context.Context, d *driver) (string, error) {
		ran = true
		return "", nil
	}}}
	d := &driver{out: io.Discard}

	failed, interrupted := d.walk(ctx, ss)
	if ran {
		t.Fatal("walk ran a step after ctx was already cancelled")
	}
	if !interrupted || failed != 1 {
		t.Fatalf("got failed=%d interrupted=%v, want 1 true", failed, interrupted)
	}
}

func TestTestNotStartedWhenCancelled(t *testing.T) {
	scriptDir := t.TempDir()
	marker := filepath.Join(scriptDir, "marker")
	script := filepath.Join(scriptDir, "would-run.sh")
	body := "#!/bin/sh\ntouch " + marker + "\n"
	if err := os.WriteFile(script, []byte(body), 0o700); err != nil {
		t.Fatal(err)
	}

	runDir := t.TempDir()
	d := &driver{
		runDir:    runDir,
		xdgConfig: filepath.Join(runDir, "xdg", "config"),
		xdgData:   filepath.Join(runDir, "xdg", "data"),
		xdgState:  filepath.Join(runDir, "xdg", "state"),
		torBin:    "/usr/bin/tor",
		testBin:   script,
		out:       io.Discard,
	}

	ctx, cancel := context.WithCancel(context.Background())
	cancel()

	_, err := stepTest(ctx, d)
	if err != errInterrupted {
		t.Fatalf("got err=%v, want errInterrupted", err)
	}
	if _, statErr := os.Stat(marker); !os.IsNotExist(statErr) {
		t.Fatal("the test binary ran after ctx was already cancelled")
	}
}
