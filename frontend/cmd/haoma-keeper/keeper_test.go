//go:build unix

package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"

	"haoma-frontend/internal/disguise"
	"haoma-frontend/internal/ipc"
	"haoma-frontend/internal/lockfile"
	"haoma-frontend/internal/paths"
	"haoma-frontend/internal/vault"
)

func TestFirstRunCreatesSidecarAndVault(t *testing.T) {
	h := newHarness(t, setup{noVault: true, noSidecar: true})
	h.startedAs(true, false, "hard-lock")
	if _, err := os.Stat(disguise.Path(h.root)); err != nil {
		t.Fatalf("no sidecar after the first run: %v", err)
	}
	h.send("k-1", "check_pin", map[string]any{"pin": factoryUnlockPIN})
	if m := h.expectOK("k-1"); m["match"] != true {
		t.Fatalf("the factory unlock PIN does not match: %v", m)
	}
	h.send("k-2", "check_pin", map[string]any{"pin": "0000"})
	if m := h.expectOK("k-2"); m["match"] != false {
		t.Fatalf("a wrong PIN matches: %v", m)
	}
	h.send("k-3", "unlock", map[string]any{"passphrase": vault.InsecureDefaultPassphrase})
	h.expectModeChanged("unlocked", reasonPerson)
	h.expectOK("k-3")
	if _, err := os.Stat(filepath.Join(h.root, "vault.enc")); err != nil {
		t.Fatalf("no vault after the first unlock: %v", err)
	}
	pass, out := h.sessionBuffers()
	if string(pass) != vault.InsecureDefaultPassphrase {
		t.Fatalf("held passphrase is not the default")
	}

	var p vault.Payload
	if err := json.Unmarshal(h.k.sess.vault.payload, &p); err != nil {
		t.Fatal(err)
	}
	if p.ThreatProfile != "" {
		t.Fatalf("a tier was applied on first run: %q", p.ThreatProfile)
	}
	root, ctl := h.root, h.ctl
	h.closeInput()
	h.sessionZeroed(pass, out, "the shutdown")

	h2 := newHarness(t, setup{root: root, ctl: ctl})
	h2.startedAs(false, true, "safe-lock")
}

func TestEmptyPassphraseIsDefault(t *testing.T) {
	h := newHarness(t, setup{vaultPass: vault.InsecureDefaultPassphrase})
	h.started()
	h.send("k-1", "unlock", map[string]any{"passphrase": ""})
	h.expectModeChanged("unlocked", reasonPerson)
	h.expectOK("k-1")
	if pass, _ := h.sessionBuffers(); string(pass) != vault.InsecureDefaultPassphrase {
		t.Fatalf("held passphrase is not the default")
	}
}

func TestStartCleansRestoreLeftovers(t *testing.T) {
	staging := ""
	h := newHarness(t, setup{before: func(root string) {
		staging = filepath.Join(root, ".staging-20260101-000000")
		if err := os.MkdirAll(staging, 0o700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(staging, "x"), []byte("x"), 0o600); err != nil {
			t.Fatal(err)
		}
	}})
	h.started()
	if _, err := os.Stat(staging); !os.IsNotExist(err) {
		t.Fatalf("the staging dir of an earlier restore is still there: %v", err)
	}
}

func TestUnlockRestorePending(t *testing.T) {
	h := newHarness(t, setup{before: func(root string) { writeMarker(t, root) }})
	h.started()
	h.send("k-1", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-1", codeRestorePending)
	if got := h.order(); got != nil {
		t.Fatalf("a daemon started: %v", got)
	}
}

func TestUnlockStartsDaemons(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	reply := h.unlock("k-1")
	front := paths.FrontendDir(h.root)
	if reply["api_addr"] != fakeHaomaAddr {
		t.Fatalf("api_addr %v, want haoma's %s", reply["api_addr"], fakeHaomaAddr)
	}
	if reply["cert_path"] != ipc.CertPath(front) || reply["token_path"] != ipc.TokenPath(front) {
		t.Fatalf("cert_path %v token_path %v, want %s %s", reply["cert_path"], reply["token_path"],
			ipc.CertPath(front), ipc.TokenPath(front))
	}
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start"}) {
		t.Fatalf("start order %v", got)
	}

	wantHaomad := []string{
		"--cfg-dir", h.root, "--secrets-stdin", "--api-addr", "127.0.0.1:0",
		"--runtime-file", filepath.Join(h.root, "haomad.runtime.json"),
		"--log-level", "debug", "--log-file", filepath.Join(h.root, "haomad.log"),
		"--manage-tor", h.k.cfg.torBin, "--tor-data-dir", filepath.Join(h.root, "tor"),
	}
	if got := h.args("haomad"); !slices.Equal(got, wantHaomad) {
		t.Fatalf("haomad args\n got %q\nwant %q", got, wantHaomad)
	}
	wantHaoma := []string{
		"--cfg-dir", h.root, "--secrets-stdin", "--addr", "127.0.0.1:0",
		"--backend-addr", "https://" + h.haomadAddr(),
		"--log-level", "debug", "--log-file", filepath.Join(h.root, "haoma.log"),
	}
	if got := h.args("haoma"); !slices.Equal(got, wantHaoma) {
		t.Fatalf("haoma args\n got %q\nwant %q", got, wantHaoma)
	}
	for _, dir := range []string{paths.BackendDir(h.root), paths.FrontendDir(h.root)} {
		st, err := os.Stat(dir)
		if err != nil || st.Mode().Perm() != 0o700 {
			t.Fatalf("%s not made at 0700: %v %v", dir, st, err)
		}
	}

	s := h.payload.Secrets
	s.TorPassword = ""
	want, err := json.Marshal(s)
	if err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"haomad", "haoma"} {
		got, err := os.ReadFile(filepath.Join(h.ctl, name+".stdin"))
		if err != nil {
			t.Fatal(err)
		}
		if string(got) != string(want) {
			t.Fatalf("%s stdin\n got %s\nwant %s", name, got, want)
		}
	}

	h.quiet(300 * time.Millisecond)
	h.checkNoSecretInLog(h.vaultSecrets()...)
}

func TestCallStatsReachesBothDaemons(t *testing.T) {
	for mode, on := range map[string]bool{"on": true, "off": false} {
		t.Run(mode, func(t *testing.T) {
			h := newHarness(t, setup{callStats: on})
			h.started()
			h.unlock("k-1")
			for _, name := range []string{"haomad", "haoma"} {
				if got := slices.Contains(h.args(name), "--call-stats"); got != on {
					t.Fatalf("%s: --call-stats in args = %v, want %v: %q", name, got, on, h.args(name))
				}
			}
		})
	}
}

func TestSystemTorKeepsTorPassword(t *testing.T) {
	h := newHarness(t, setup{systemTor: true})
	h.started()
	h.unlock("k-1")
	want, err := json.Marshal(h.payload.Secrets)
	if err != nil {
		t.Fatal(err)
	}
	got, err := os.ReadFile(filepath.Join(h.ctl, "haomad.stdin"))
	if err != nil {
		t.Fatal(err)
	}
	if string(got) != string(want) || !strings.Contains(string(got), testTorPass) {
		t.Fatalf("haomad stdin\n got %s\nwant %s", got, want)
	}
	if slices.Contains(h.args("haomad"), "--manage-tor") {
		t.Fatalf("haomad got --manage-tor with the system tor")
	}
	h.checkNoSecretInLog(h.vaultSecrets()...)
}

func TestTorBinNotExecutable(t *testing.T) {
	plain := filepath.Join(t.TempDir(), "tor")
	if err := os.WriteFile(plain, []byte("x"), 0o600); err != nil {
		t.Fatal(err)
	}
	h := newHarness(t, setup{torBin: plain})
	h.started()
	h.send("k-1", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-1", codeDaemonFailed)
	if got := h.order(); got != nil {
		t.Fatalf("a daemon started: %v", got)
	}
}

func TestUnlockWrongPassphrase(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-1", "unlock", map[string]any{"passphrase": "not it"})
	h.expectFail("k-1", codeWrongPassphrase)
	if h.k.sess != nil || h.k.mode != modeHardLock {
		t.Fatalf("state after a wrong passphrase: session %v mode %v", h.k.sess != nil, h.k.mode)
	}
	if got := h.order(); got != nil {
		t.Fatalf("a daemon started after a wrong passphrase: %v", got)
	}
	h.unlock("k-2")
	h.checkNoSecretInLog(append(h.vaultSecrets(), "not it")...)
}

func TestVaultLockHeldFromStart(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	if lk, err := lockfile.Acquire(filepath.Join(h.root, "vault.lock")); err == nil {
		_ = lk.Release()
		t.Fatalf("the keeper does not hold vault.lock after its start")
	}
}

func TestVaultLockedAtStart(t *testing.T) {
	var holder *lockfile.Lock
	staging := ""
	h := newHarness(t, setup{preHaomad: true, before: func(root string) {
		var err error
		if holder, err = lockfile.Acquire(filepath.Join(root, "vault.lock")); err != nil {
			t.Fatal(err)
		}
		staging = filepath.Join(root, ".staging-20260101-000000")
		if err := os.MkdirAll(staging, 0o700); err != nil {
			t.Fatal(err)
		}
	}})
	h.started()
	if _, err := os.Stat(staging); err != nil {
		t.Fatalf("the keeper cleaned the other client's restore: %v", err)
	}
	h.send("k-1", "lock", map[string]any{"mode": "hard-lock"})
	if m := h.expectOK("k-1"); m["mode"] != "hard-lock" {
		t.Fatalf("lock reply %v", m)
	}
	h.send("k-2", "panic", nil)
	h.expectOK("k-2")
	h.quiet(200 * time.Millisecond)
	if !h.alive("haomad") || strings.Contains(strings.Join(h.order(), ","), "haomad_stop") {
		t.Fatalf("the keeper stopped the other client's haomad: %v", h.order())
	}
	h.send("k-3", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-3", codeVaultLocked)
	if got := h.order(); !slices.Equal(got, []string{"haomad_start"}) {
		t.Fatalf("a daemon started while another client holds the vault: %v", got)
	}
	h.sync()
	if err := holder.Release(); err != nil {
		t.Fatal(err)
	}

	h.unlock("k-4")
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start"}) {
		t.Fatalf("order %v", got)
	}

	if _, err := os.Stat(staging); !os.IsNotExist(err) {
		t.Fatalf("the clean of restore leftovers did not run at unlock: %v", err)
	}
}

func TestUnlockHaomadFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.touch("haomad.fail")
	h.send("k-1", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-1", codeDaemonFailed)
	if h.k.sess != nil || h.k.mode != modeHardLock || h.k.haomad != nil || h.k.haoma != nil {
		t.Fatalf("state after haomad failed: session %v mode %v", h.k.sess != nil, h.k.mode)
	}

	if !strings.Contains(h.log.String(), "haomad ended before its ready line: exit status 1") {
		t.Fatalf("the exit status is not in the log")
	}
}

func TestUnlockHaomaFailed(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.touch("haoma.fail")
	h.send("k-1", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-1", codeDaemonFailed)
	h.waitOrder("haomad_start", "haomad_stop")
	if h.k.sess != nil || h.k.mode != modeHardLock || h.k.haomad != nil {
		t.Fatalf("state after haoma failed: session %v mode %v", h.k.sess != nil, h.k.mode)
	}
	h.quiet(200 * time.Millisecond)
}

func TestUnlockAttachesAndKeepsAttachedOnFailure(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.startFakeHaomad(h.secretsBlob(""))
	h.touch("haoma.fail")
	h.send("k-1", "unlock", map[string]any{"passphrase": testPass})
	h.expectModeChanged("safe-lock", reasonDaemonFailed)
	h.expectFail("k-1", codeDaemonFailed)
	if !h.alive("haomad") || h.k.haomad == nil || !h.k.haomad.attached() {
		t.Fatalf("the attached haomad was stopped or let go")
	}
	if strings.Contains(strings.Join(h.order(), ","), "haomad_stop") {
		t.Fatalf("order %v", h.order())
	}
	if err := os.Remove(filepath.Join(h.ctl, "haoma.fail")); err != nil {
		t.Fatal(err)
	}
	h.unlock("k-2")
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start"}) {
		t.Fatalf("order %v: the keeper started a second haomad", got)
	}
	if !strings.Contains(h.log.String(), "keeper: haomad answered the health check") {
		t.Fatalf("the health check did not run")
	}
	h.checkNoSecretInLog(h.vaultSecrets()...)
}

func TestUnlockRefusedBearer(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.startFakeHaomad(h.secretsBlob(strings.Repeat("ab", 32)))
	h.send("k-1", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-1", codeDaemonFailed)
	if !h.alive("haomad") || h.k.haomad != nil || h.k.mode != modeHardLock {
		t.Fatalf("a haomad of another bearer was taken or stopped")
	}
	if !strings.Contains(h.log.String(), "status=401") {
		t.Fatalf("no 401 in the log")
	}
}

func TestStartKeepsOwnHaomad(t *testing.T) {
	h := newHarness(t, setup{preHaomad: true})
	h.startedAs(false, true, "safe-lock")
	h.unlock("k-1")
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start"}) {
		t.Fatalf("order %v", got)
	}
	h.send("k-2", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("k-2")
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop", "haomad_stop")
}

func TestStartFoundHaomadFailsBearerCheckAtUnlock(t *testing.T) {
	for _, c := range []struct {
		name   string
		bearer string
		hang   bool
		inLog  string
	}{
		{"401", strings.Repeat("cd", 32), false, "status=401"},
		{"timeout", "", true, "did not pass the bearer check"},
	} {
		t.Run(c.name, func(t *testing.T) {
			h := newHarness(t, setup{noKeeper: true})
			h.startFakeHaomad(h.secretsBlob(c.bearer))
			if c.hang {
				h.touch("haomad.hang-tor")
			}
			h2 := newHarness(t, setup{root: h.root, ctl: h.ctl})
			h2.startedAs(false, true, "safe-lock")
			h2.send("k-1", "unlock", map[string]any{"passphrase": testPass})

			h2.expectFail("k-1", codeDaemonFailed)
			if h2.k.haomad == nil || h2.k.mode != modeSafeLock || !h2.alive("haomad") {
				t.Fatalf("the keeper let go of, or stopped, the haomad its certificate proved")
			}
			if !strings.Contains(h2.log.String(), c.inLog) {
				t.Fatalf("no %q in the log", c.inLog)
			}

			h2.send("k-2", "lock", map[string]any{"mode": "hard-lock"})
			h2.expectModeChanged("hard-lock", reasonPerson)
			h2.expectOK("k-2")
			h2.waitOrder("haomad_start", "haomad_stop")
		})
	}
}

func TestStartPanicStopsFoundHaomad(t *testing.T) {
	h := newHarness(t, setup{preHaomad: true})
	h.startedAs(false, true, "safe-lock")
	h.send("k-1", "panic", nil)
	h.expectModeChanged("hard-lock", reasonPanic)
	h.expectOK("k-1")
	h.waitOrder("haomad_start", "haomad_stop")
}

func TestStartLeavesForeignHaomad(t *testing.T) {
	h := newHarness(t, setup{preHaomad: true, foreignCert: true})
	h.started()
	if !strings.Contains(h.log.String(), "it is left alone") {
		t.Fatalf("no warning for a haomad not shown to be this install's")
	}
	h.send("k-1", "lock", map[string]any{"mode": "hard-lock"})
	h.expectOK("k-1")
	h.send("k-2", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-2", codeDaemonFailed)
	if !h.alive("haomad") {
		t.Fatalf("the keeper stopped a haomad it could not prove")
	}
}

func TestLockStopNotShownWithinTimeout(t *testing.T) {
	h := newHarness(t, setup{preHaomad: true, ignoreTerm: true, stopTimeout: 300 * time.Millisecond})
	h.startedAs(false, true, "safe-lock")
	h.send("k-1", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonDaemonFailed)
	h.expectOK("k-1")
}

func TestStopNotShownKeepsHandle(t *testing.T) {
	h := newHarness(t, setup{stopTimeout: 300 * time.Millisecond})
	h.started()
	h.touch("haoma.ignore-term")
	h.unlock("k-1")
	h.sync()
	killChild = func(*os.Process) error { return nil }
	t.Cleanup(func() { killChild = func(p *os.Process) error { return p.Kill() } })

	h.send("k-2", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonDaemonFailed)
	if m := h.expectOK("k-2"); m["mode"] != "safe-lock" {
		t.Fatalf("lock reply %v", m)
	}
	if h.k.haoma == nil || !h.alive("haoma") {
		t.Fatalf("the keeper let go of a haoma not shown to stop")
	}
	if h.k.sess != nil {
		t.Fatalf("the session was kept")
	}
	h.send("k-3", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-3", codeDaemonFailed)
	if n := strings.Count(strings.Join(h.order(), ","), "haoma_start"); n != 1 {
		t.Fatalf("a second haoma was started: %v", h.order())
	}

	h.sync()
	killChild = func(p *os.Process) error { return p.Kill() }
	h.send("k-4", "lock", map[string]any{"mode": "safe-lock"})
	if m := h.expectOK("k-4"); m["mode"] != "safe-lock" {
		t.Fatalf("lock reply %v", m)
	}
	if h.k.haoma != nil {
		t.Fatalf("the second stop did not let go of haoma")
	}
	deadline := time.Now().Add(5 * time.Second)
	for h.alive("haoma") {
		if time.Now().After(deadline) {
			t.Fatalf("haoma still runs after the second stop")
		}
		time.Sleep(20 * time.Millisecond)
	}
	h.quiet(200 * time.Millisecond)
}

func TestOwnHaomadDeathByExitChannel(t *testing.T) {
	h := newHarness(t, setup{watchEvery: time.Hour})
	h.started()
	h.unlock("k-1")
	h.kill("haomad")
	h.expectEvent("daemon_died", map[string]any{"name": "haomad"})
	h.expectModeChanged("hard-lock", reasonDaemonDied)
}

func TestIdleRunsIdleAction(t *testing.T) {
	cases := []struct {
		action      string
		mode        string
		order       []string
		sessionHeld bool
	}{
		{"soft-lock", "soft-lock", []string{"haomad_start", "haoma_start"}, true},
		{"safe-lock", "safe-lock", []string{"haomad_start", "haoma_start", "haoma_stop"}, false},
		{"hard-lock", "hard-lock", []string{"haomad_start", "haoma_start", "haoma_stop", "haomad_stop"}, false},
		{"", "safe-lock", []string{"haomad_start", "haoma_start", "haoma_stop"}, false},
	}
	for _, c := range cases {
		t.Run("action="+c.action, func(t *testing.T) {
			h := newHarness(t, setup{payload: func(p *vault.Payload) { p.IdleAction = c.action }})
			h.started()
			h.unlock("k-1")
			pass, out := h.sessionBuffers()
			h.send("k-2", "idle", nil)
			h.expectModeChanged(c.mode, reasonIdle)
			if m := h.expectOK("k-2"); m["mode"] != c.mode {
				t.Fatalf("idle reply %v, want mode %s", m, c.mode)
			}
			h.waitOrder(c.order...)
			if c.sessionHeld {
				if h.k.sess == nil {
					t.Fatalf("soft-lock dropped the vault session")
				}
			} else {
				h.sessionZeroed(pass, out, c.mode)
			}

			h.send("k-3", "idle", nil)
			if m := h.expectOK("k-3"); m["mode"] != c.mode {
				t.Fatalf("second idle reply %v", m)
			}
		})
	}
}

func TestSafeLockZeroesSessionBuffers(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	pass, out := h.sessionBuffers()
	if !strings.Contains(string(out), h.payload.HaomadToken) {
		t.Fatalf("the session does not hold the secrets; the check would prove nothing")
	}
	h.send("k-2", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonPerson)
	h.expectOK("k-2")
	h.sessionZeroed(pass, out, "safe-lock")
	h.checkNoSecretInLog(h.vaultSecrets()...)
}

func TestLockOnlyLocksMore(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "lock", map[string]any{"mode": "soft-lock"})
	h.expectModeChanged("soft-lock", reasonPerson)
	h.expectOK("k-2")
	h.send("k-3", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonPerson)
	h.expectOK("k-3")
	h.send("k-4", "lock", map[string]any{"mode": "soft-lock"})
	if m := h.expectOK("k-4"); m["mode"] != "safe-lock" {
		t.Fatalf("lock to a lower mode changed it: %v", m)
	}
	h.send("k-5", "lock", map[string]any{"mode": "hard-lock"})
	h.expectModeChanged("hard-lock", reasonPerson)
	h.expectOK("k-5")
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop", "haomad_stop")
	h.send("k-6", "lock", map[string]any{"mode": "unlocked"})
	h.expectFail("k-6", codeBadRequest)
	h.send("k-7", "lock", nil)
	h.expectFail("k-7", codeBadRequest)
}

func TestPanicRunsPanicAction(t *testing.T) {
	cases := []struct {
		action, mode string
		keepsSession bool
	}{
		{"", "soft-lock", true},
		{"safe-lock", "safe-lock", false},
		{"hard-lock", "hard-lock", false},
		{"self-destruct", "hard-lock", false},
	}
	for _, c := range cases {
		t.Run("action="+c.action, func(t *testing.T) {
			h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PanicAction = c.action }})
			h.started()
			h.unlock("k-1")
			h.send("k-2", "panic", nil)
			h.expectModeChanged(c.mode, reasonPanic)
			if m := h.expectOK("k-2"); m["mode"] != c.mode {
				t.Fatalf("panic reply %v", m)
			}
			if c.action == panicSelfDestruct {
				h.expectEvent("erased", nil)
			}
			if kept := h.k.sess != nil; kept != c.keepsSession {
				t.Fatalf("panic kept the vault session: %v, want %v", kept, c.keepsSession)
			}
		})
	}
}

func TestPanicWithNoActionUnlocksByPIN(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.PanicAction = "" }})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "panic", nil)
	h.expectModeChanged("soft-lock", reasonPanic)
	h.expectOK("k-2")
	h.send("k-3", "panic", nil)
	if m := h.expectOK("k-3"); m["mode"] != "soft-lock" {
		t.Fatalf("second panic reply %v", m)
	}
	h.send("k-4", "check_pin", map[string]any{"pin": testPIN})
	h.expectModeChanged("unlocked", reasonPerson)
	if m := h.expectOK("k-4"); m["match"] != true {
		t.Fatalf("the PIN did not match: %v", m)
	}
}

func TestPanicFromSafeLockReachesHardLock(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) {
		p.IdleAction = "safe-lock"
		p.PanicAction = "hard-lock"
	}})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "idle", nil)
	h.expectModeChanged("safe-lock", reasonIdle)
	h.expectOK("k-2")
	h.send("k-3", "panic", nil)
	h.expectModeChanged("hard-lock", reasonPanic)
	h.expectOK("k-3")
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop", "haomad_stop")
}

func softLocked(t *testing.T, validitySec int, tick time.Duration) *harness {
	t.Helper()
	h := newHarness(t, setup{deadlineTick: tick, payload: func(p *vault.Payload) {
		p.IdleAction = "soft-lock"
		p.PinValiditySec = validitySec
	}})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("k-2")
	return h
}

func TestCheckPinAtSoftLockUnlocks(t *testing.T) {
	h := softLocked(t, 600, 0)
	if h.k.pinTimer == nil {
		t.Fatalf("soft-lock did not arm the PIN validity timer")
	}
	h.send("k-3", "check_pin", map[string]any{"pin": "wrong"})
	if m := h.expectOK("k-3"); m["match"] != false {
		t.Fatalf("a wrong PIN matched: %v", m)
	}
	h.send("k-4", "check_pin", map[string]any{"pin": testPIN})
	h.expectModeChanged("unlocked", reasonPerson)
	if m := h.expectOK("k-4"); m["match"] != true {
		t.Fatalf("the PIN did not match: %v", m)
	}
	if h.k.pinTimer != nil || h.k.pinTick != nil || !h.k.pinDeadline.IsZero() {
		t.Fatalf("a soft-lock match did not stop the PIN validity timer")
	}

	h.send("k-5", "check_pin", map[string]any{"pin": vault.InsecureDefaultPIN})
	if m := h.expectOK("k-5"); m["match"] != false {
		t.Fatalf("the vault PIN field matched: %v", m)
	}
	h.checkNoSecretInLog(append(h.vaultSecrets(), testPIN)...)
}

func TestThreeWrongPINsRunSafeLock(t *testing.T) {
	h := softLocked(t, 0, 0)
	for i, id := range []string{"k-3", "k-4"} {
		h.send(id, "check_pin", map[string]any{"pin": "wrong"})
		if m := h.expectOK(id); m["match"] != false {
			t.Fatalf("attempt %d: %v", i+1, m)
		}
	}
	h.send("k-5", "check_pin", map[string]any{"pin": ""})
	h.expectModeChanged("safe-lock", reasonPinAttempts)
	if m := h.expectOK("k-5"); m["match"] != false {
		t.Fatalf("third attempt: %v", m)
	}
	if h.k.sess != nil {
		t.Fatalf("three wrong PINs left the session")
	}
}

func TestPINAttemptsResetOnMatch(t *testing.T) {
	h := softLocked(t, 0, 0)
	h.send("k-3", "check_pin", map[string]any{"pin": "wrong"})
	h.expectOK("k-3")
	h.send("k-4", "check_pin", map[string]any{"pin": "wrong"})
	h.expectOK("k-4")
	h.send("k-5", "check_pin", map[string]any{"pin": testPIN})
	h.expectModeChanged("unlocked", reasonPerson)
	h.expectOK("k-5")
	h.send("k-6", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("k-6")
	h.send("k-7", "check_pin", map[string]any{"pin": "wrong"})
	h.expectOK("k-7")
	h.send("k-8", "check_pin", map[string]any{"pin": "wrong"})
	h.expectOK("k-8")
	h.quiet(200 * time.Millisecond)
	if h.k.mode != modeSoftLock {
		t.Fatalf("mode %v", h.k.mode)
	}
}

func TestCheckPinAtHardLockKeepsMode(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.send("k-1", "check_pin", map[string]any{"pin": testPIN})
	if m := h.expectOK("k-1"); m["match"] != true {
		t.Fatalf("no match: %v", m)
	}
	for _, id := range []string{"k-2", "k-3", "k-4"} {
		h.send(id, "check_pin", map[string]any{"pin": ""})
		if m := h.expectOK(id); m["match"] != false {
			t.Fatalf("an empty PIN matched: %v", m)
		}
	}
	h.quiet(200 * time.Millisecond)
	if h.k.mode != modeHardLock {
		t.Fatalf("mode %v", h.k.mode)
	}
}

func TestPinValidityEndsInSafeLock(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) {
		p.IdleAction = "soft-lock"
		p.PinValiditySec = 1
	}})
	h.started()
	h.unlock("k-1")
	pass, out := h.sessionBuffers()
	h.send("k-2", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("k-2")
	h.expectModeChanged("safe-lock", reasonPinValidity)
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop")
	h.sessionZeroed(pass, out, "the PIN validity timer")
	h.send("k-3", "check_pin", map[string]any{"pin": testPIN})
	if m := h.expectOK("k-3"); m["match"] != true {
		t.Fatalf("no match: %v", m)
	}
	h.quiet(200 * time.Millisecond)
}

func TestDeadlinePassedSendsModeChangeFirst(t *testing.T) {
	h := softLocked(t, 600, time.Hour)
	h.skew.Store(int64(601 * time.Second))
	h.send("k-3", "check_pin", map[string]any{"pin": testPIN})
	h.expectModeChanged("safe-lock", reasonPinValidity)
	h.expectFail("k-3", codeDeadlinePassed)
	if h.k.sess != nil || h.k.mode != modeSafeLock {
		t.Fatalf("after the deadline: session %v mode %v", h.k.sess != nil, h.k.mode)
	}
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop")
	h.send("k-4", "check_pin", map[string]any{"pin": testPIN})
	if m := h.expectOK("k-4"); m["match"] != true {
		t.Fatalf("no match: %v", m)
	}
}

func TestDeadlinePassedOnBadLine(t *testing.T) {
	h := softLocked(t, 600, time.Hour)
	h.skew.Store(int64(601 * time.Second))
	h.sendRaw("not json")
	h.expectModeChanged("safe-lock", reasonPinValidity)
	h.expectFail("", codeBadRequest)
}

func TestDeadlineTickWithoutRequest(t *testing.T) {
	h := softLocked(t, 600, 50*time.Millisecond)
	h.skew.Store(int64(601 * time.Second))
	h.expectModeChanged("safe-lock", reasonPinValidity)
}

func TestDeadlinePassedPanicStillRuns(t *testing.T) {
	h := newHarness(t, setup{deadlineTick: time.Hour, payload: func(p *vault.Payload) {
		p.IdleAction = "soft-lock"
		p.PinValiditySec = 600
		p.PanicAction = "hard-lock"
	}})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("k-2")
	h.skew.Store(int64(601 * time.Second))
	h.send("k-3", "panic", nil)
	h.expectModeChanged("safe-lock", reasonPinValidity)
	h.expectModeChanged("hard-lock", reasonPanic)
	if m := h.expectOK("k-3"); m["mode"] != "hard-lock" {
		t.Fatalf("panic reply %v", m)
	}
}

func TestHaomaDiedEndsSession(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	pass, out := h.sessionBuffers()
	h.quiet(300 * time.Millisecond)
	h.kill("haoma")
	h.expectEvent("daemon_died", map[string]any{"name": "haoma"})
	h.expectModeChanged("safe-lock", reasonDaemonDied)
	h.sessionZeroed(pass, out, "haoma's death")
	if !h.alive("haomad") {
		t.Fatalf("haomad was stopped when haoma died")
	}
	h.quiet(500 * time.Millisecond)
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start"}) {
		t.Fatalf("order %v", got)
	}
	h.unlock("k-2")
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start", "haoma_start"}) {
		t.Fatalf("order %v", got)
	}
}

func TestHaomadDiedStopsHaoma(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	pass, out := h.sessionBuffers()
	h.kill("haomad")
	h.expectEvent("daemon_died", map[string]any{"name": "haomad"})
	h.expectModeChanged("hard-lock", reasonDaemonDied)
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop")
	h.sessionZeroed(pass, out, "haomad's death")
	h.quiet(500 * time.Millisecond)
}

func TestHaomadDiedAtSafeLock(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonPerson)
	h.expectOK("k-2")
	h.waitOrder("haomad_start", "haoma_start", "haoma_stop")
	h.kill("haomad")
	h.expectEvent("daemon_died", map[string]any{"name": "haomad"})
	h.expectModeChanged("hard-lock", reasonDaemonDied)
}

func TestResetTorRestartsBoth(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.send("k-2", "reset_tor", nil)
	m := h.expectOK("k-2")
	if m["api_addr"] != fakeHaomaAddr {
		t.Fatalf("reset_tor reply %v", m)
	}
	want := []string{"haomad_start", "haoma_start", "haoma_stop", "haomad_stop", "haomad_start", "haoma_start"}
	if got := h.order(); !slices.Equal(got, want) {
		t.Fatalf("order\n got %v\nwant %v", got, want)
	}
	if h.k.sess == nil || h.k.mode != modeUnlocked {
		t.Fatalf("Reset Tor changed the state: session %v mode %v", h.k.sess != nil, h.k.mode)
	}
	h.quiet(300 * time.Millisecond)
	h.kill("haoma")
	h.expectEvent("daemon_died", map[string]any{"name": "haoma"})
	h.expectModeChanged("safe-lock", reasonDaemonDied)
}

func TestResetTorLocked(t *testing.T) {
	h := newHarness(t, setup{payload: func(p *vault.Payload) { p.IdleAction = "soft-lock" }})
	h.started()
	h.send("k-1", "reset_tor", nil)
	h.expectFail("k-1", codeLocked)
	h.unlock("k-2")
	h.send("k-3", "idle", nil)
	h.expectModeChanged("soft-lock", reasonIdle)
	h.expectOK("k-3")
	h.send("k-4", "reset_tor", nil)
	h.expectFail("k-4", codeLocked)
	h.send("k-5", "lock", map[string]any{"mode": "safe-lock"})
	h.expectModeChanged("safe-lock", reasonPerson)
	h.expectOK("k-5")
	h.send("k-6", "reset_tor", nil)
	h.expectFail("k-6", codeLocked)
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start", "haoma_stop"}) {
		t.Fatalf("order %v", got)
	}
}

func TestResetTorFailedGoesToHardLock(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	h.touch("haoma.fail")
	h.send("k-2", "reset_tor", nil)
	h.expectModeChanged("hard-lock", reasonDaemonFailed)
	h.expectFail("k-2", codeDaemonFailed)
	if h.k.sess != nil || h.k.haomad != nil {
		t.Fatalf("a failed Reset Tor left a session or haomad")
	}
}

func TestResetTorOldHaomadNotShownToStop(t *testing.T) {
	h := newHarness(t, setup{preHaomad: true, ignoreTerm: true, stopTimeout: 300 * time.Millisecond})
	h.startedAs(false, true, "safe-lock")
	h.unlock("k-1")
	h.send("k-2", "reset_tor", nil)
	h.expectModeChanged("hard-lock", reasonDaemonFailed)
	h.expectFail("k-2", codeDaemonFailed)
	got := h.order()
	if n := strings.Count(strings.Join(got, ","), "haomad_start"); n != 1 {
		t.Fatalf("order %v: a second haomad was started", got)
	}
}

func TestInputCloseIsSafeLock(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.unlock("k-1")
	pass, out := h.sessionBuffers()
	h.closeInput()
	if got := h.order(); !slices.Equal(got, []string{"haomad_start", "haoma_start", "haoma_stop"}) {
		t.Fatalf("shutdown order %v", got)
	}
	if !h.alive("haomad") {
		t.Fatalf("haomad was stopped at the shutdown")
	}
	h.sessionZeroed(pass, out, "the shutdown")
	lk, err := lockfile.Acquire(filepath.Join(h.root, "vault.lock"))
	if err != nil {
		t.Fatalf("the vault lock is still held after shutdown: %v", err)
	}
	_ = lk.Release()

	h2 := newHarness(t, setup{root: h.root, ctl: h.ctl})
	h2.startedAs(false, true, "safe-lock")
	h2.unlock("k-1")
	h2.send("k-2", "lock", map[string]any{"mode": "hard-lock"})
	h2.expectModeChanged("hard-lock", reasonPerson)
	h2.expectOK("k-2")
	h2.waitOrder("haomad_start", "haoma_start", "haoma_stop", "haoma_start", "haoma_stop", "haomad_stop")
}

func TestEveryRequestGetsOneReply(t *testing.T) {
	h := newHarness(t, setup{})
	h.started()
	h.sendRaw("not json")
	h.expectFail("", codeBadRequest)
	h.sendRaw(`{"verb":"idle"}`)
	h.expectFail("", codeBadRequest)

	h.sendRaw(`{"id":"k-1","verb":"idle","args":[1]}`)
	h.expectFail("k-1", codeBadRequest)
	h.sendRaw(`{"id":"k-1b","verb":"unlock","args":{"passphrase":"a","passphrase":"b"}}`)
	h.expectFail("k-1b", codeBadRequest)
	h.sendRaw(`{"args":[1],"id":"k-1d","verb":"idle"}`)
	h.expectFail("k-1d", codeBadRequest)
	h.sendRaw("{\"id\":\"k-1e\",\"verb\":\"id\xffle\"}")
	h.expectFail("k-1e", codeBadRequest)

	h.sendRaw(`{"id":"k-1c","verb":"idle","args":{},"args":{}}`)
	h.expectFail("", codeBadRequest)
	h.sendRaw("{\"id\":\"k-\xff\",\"verb\":\"idle\"}")
	h.expectFail("", codeBadRequest)
	h.send("k-2", "fly", nil)
	h.expectFail("k-2", codeUnknownVerb)
	h.send("k-3", "read_settings", nil)
	h.expectFail("k-3", codeLocked)
	h.send("k-4", "write_settings", map[string]any{"fields": map[string]any{"idle_action": "safe-lock"}})
	h.expectFail("k-4", codeLocked)
	h.send("k-5", "check_pin", nil)
	h.expectFail("k-5", codeBadRequest)
	h.send("k-6", "check_pin", map[string]any{"pin": 1234})
	h.expectFail("k-6", codeBadRequest)
	h.send("k-7", "unlock", nil)
	h.expectFail("k-7", codeBadRequest)
	h.send("k-8", "unlock", map[string]any{"passphrase": "two\nlines"})
	h.expectFail("k-8", codeBadRequest)
	h.send("k-9", "idle", nil)
	if m := h.expectOK("k-9"); m["mode"] != "hard-lock" {
		t.Fatalf("idle reply %v", m)
	}
	h.send("k-10", "panic", nil)
	if m := h.expectOK("k-10"); m["mode"] != "hard-lock" {
		t.Fatalf("panic reply %v", m)
	}
	h.unlock("k-11")
	h.send("k-12", "unlock", map[string]any{"passphrase": testPass})
	h.expectFail("k-12", codeAlreadyUnlocked)
	h.sendRaw(`{"id":"k-13","verb":"idle","pad":"` + strings.Repeat("x", maxLineBytes) + `"}`)
	h.expectFail("", codeBadRequest)
	h.send("k-14", "fly", nil)
	h.expectFail("k-14", codeUnknownVerb)
	h.quiet(200 * time.Millisecond)

	if !strings.Contains(h.log.String(), "offset=") || strings.Contains(h.log.String(), "invalid character") {
		t.Fatalf("a JSON error was not logged by its offset only")
	}
}

func TestHaomaFileNamesMatchIPC(t *testing.T) {
	dir := t.TempDir()
	if filepath.Join(dir, haomaCertName) != ipc.CertPath(dir) {
		t.Fatalf("cert name %q is not ipc.CertPath's", haomaCertName)
	}
	if filepath.Join(dir, haomaTokenName) != ipc.TokenPath(dir) {
		t.Fatalf("token name %q is not ipc.TokenPath's", haomaTokenName)
	}
}
