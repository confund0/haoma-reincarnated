package main

import (
	"bufio"
	"encoding/json"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
)

func TestUnlockSweepsLeftoverTor(t *testing.T) {
	var torrc string
	h := newHarness(t, setup{before: func(root string) {
		dir := filepath.Join(root, "tor")
		if err := os.MkdirAll(dir, 0o700); err != nil {
			t.Fatal(err)
		}
		torrc = filepath.Join(dir, "torrc")
	}})
	h.started()
	tor := startFakeTor(t, torrc, "")
	awaitLock(t, torrc, tor.Process.Pid)
	h.unlock("k-1")
	if procAlive(tor.Process.Pid) {
		t.Fatalf("the leftover tor still runs after the unlock")
	}
	if !strings.Contains(h.log.String(), "keeper: sweep for a tor left by an earlier haomad") {
		t.Fatalf("the sweep is not in the log")
	}
}

func TestKeeperKilledStopsHaoma(t *testing.T) {
	h := newHarness(t, setup{noKeeper: true})
	cmd := exec.Command(filepath.Join(h.binDir, "haoma-keeper"),
		"--cfg-dir", h.root,
		"--haomad-bin", filepath.Join(h.binDir, "haomad"),
		"--haoma-bin", filepath.Join(h.binDir, "haoma"),
		"--haoma-vault-bin", haomaVaultBin(t),
		"--tor-bin", h.torBin,
		"--log-level", "debug",
		"--log-file", filepath.Join(h.ctl, "keeper.log"))
	in, err := cmd.StdinPipe()
	if err != nil {
		t.Fatal(err)
	}
	outPipe, err := cmd.StdoutPipe()
	if err != nil {
		t.Fatal(err)
	}
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		_ = cmd.Process.Kill()
		_ = cmd.Wait()
	})
	lines := make(chan map[string]any, 10)
	go func() {
		sc := bufio.NewScanner(outPipe)
		for sc.Scan() {
			var m map[string]any
			_ = json.Unmarshal(sc.Bytes(), &m)
			lines <- m
		}
		close(lines)
	}()
	next := func() map[string]any {
		t.Helper()
		select {
		case m := <-lines:
			return m
		case <-time.After(30 * time.Second):
			t.Fatalf("no line from the keeper process")
		}
		return nil
	}
	if m := next(); m["event"] != "started" {
		t.Fatalf("first line %v", m)
	}
	if _, err := io.WriteString(in, `{"id":"k-1","verb":"unlock","args":{"passphrase":"`+testPass+`"}}`+"\n"); err != nil {
		t.Fatal(err)
	}
	if m := next(); m["event"] != "mode_changed" || m["mode"] != "unlocked" {
		t.Fatalf("line %v", m)
	}
	if m := next(); m["id"] != "k-1" || m["ok"] != true {
		t.Fatalf("line %v", m)
	}
	if !h.alive("haoma") {
		t.Fatalf("haoma does not run")
	}

	if err := cmd.Process.Kill(); err != nil {
		t.Fatal(err)
	}
	_ = cmd.Wait()
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop")
	if !h.alive("haomad") {
		t.Fatalf("haomad ended with the keeper")
	}
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start", "haoma_stop"}) {
		t.Fatalf("order %v", got)
	}
}
