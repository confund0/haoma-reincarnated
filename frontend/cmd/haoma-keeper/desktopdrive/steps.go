package main

import (
	"context"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
	"haoma-frontend/internal/ipcclient"
	"haoma-frontend/internal/vault"
)

const testCap = 15 * time.Minute

const peerUpTimeout = 180 * time.Second

const peerDownTimeout = 30 * time.Second

const peerFactoryPIN = "78963"

var errInterrupted = errors.New("interrupted")

func steps() []step {
	return []step{
		{"fresh-config", stepFreshConfig},
		{"peer-up", stepPeerUp},
		{"sib-up", stepSibUp},
		{"test", stepTest},
		{"sib-down", stepSibDown},
		{"peer-down", stepPeerDown},
		{"on-chutney", stepOnChutney},
		{"nothing-left", stepNothingLeft},
	}
}

func stepFreshConfig(ctx context.Context, d *driver) (string, error) {
	detail, err := drive.WriteFreshConfig(d.cfgDir, d.chutneyDir)
	if err == nil {
		d.setCfgMade(true)
	}
	return detail, err
}

func startSide(ctx context.Context, d *driver, name, clientName string) (*side, string, error) {
	start := time.Now()
	pctx, cancel := context.WithTimeout(ctx, peerUpTimeout)
	defer cancel()

	dir, cfg := sideDir(d.runDir, name), sideCfgDir(d.runDir, name)
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, "", err
	}
	if _, err := drive.WriteFreshConfig(cfg, d.chutneyDir); err != nil {
		return nil, "", err
	}
	wire, err := drive.OpenWireLog(filepath.Join(dir, "wire.log"))
	if err != nil {
		return nil, "", err
	}
	s := &side{name: name, dir: dir, cfg: cfg, wire: wire}
	k, err := drive.StartKeeper(name, d.binDir, cfg, filepath.Join(dir, "haoma-keeper.log"), d.torBin, wire)
	if err != nil {
		return s, "", err
	}
	s.keeper = k

	defer context.AfterFunc(ctx, k.CloseStdin)()
	deadline := start.Add(peerUpTimeout)
	stopped := func(err error) error {
		if ctx.Err() != nil {
			return errInterrupted
		}
		return err
	}
	if _, err := k.ExpectEvent(time.Until(deadline), "started",
		map[string]any{"first_run": true, "vault_exists": false, "mode": "hard-lock"}); err != nil {
		return s, "", stopped(err)
	}
	pin, err := k.Request(time.Until(deadline), "check_pin", map[string]any{"pin": peerFactoryPIN})
	if err != nil {
		return s, "", stopped(err)
	}
	if pin["match"] != true {
		return s, "", stopped(fmt.Errorf("the factory PIN does not match: %s", pin.Short()))
	}
	l, err := k.Request(time.Until(deadline), "unlock", map[string]any{"passphrase": vault.InsecureDefaultPassphrase},
		drive.ModeChanged("unlocked", "person"))
	if err != nil {
		return s, "", stopped(err)
	}
	reach, err := drive.ReachOf(l)
	if err != nil {
		return s, "", err
	}
	s.reach = reach

	if filepath.Dir(reach.Token) != filepath.Dir(reach.Cert) {
		return s, "", fmt.Errorf("%s cert and token are in different dirs: %s vs %s", name, filepath.Dir(reach.Cert), filepath.Dir(reach.Token))
	}
	c, err := ipcclient.New(ipcclient.Config{
		FrontendDir: filepath.Dir(reach.Cert),
		Addr:        reach.Addr,
		ClientName:  clientName,
	})
	if err != nil {
		return s, "", err
	}
	s.client = c
	go c.Run()
	s.hub = drive.NewHub(c)

	for {
		if c.IsConnected() {
			break
		}
		if pctx.Err() != nil {
			return s, "", stopped(fmt.Errorf("the %s's haoma did not connect within %s", name, peerUpTimeout))
		}
		time.Sleep(200 * time.Millisecond)
	}
	return s, fmt.Sprintf("unlocked and connected in %s", time.Since(start).Round(100*time.Millisecond)), nil
}

func stepPeerUp(ctx context.Context, d *driver) (string, error) {
	s, detail, err := startSide(ctx, d, "peer", "desktopdrive-peer")
	d.peer = s
	if err != nil {
		return "", err
	}
	return detail, nil
}

func stepSibUp(ctx context.Context, d *driver) (string, error) {
	s, detail, err := startSide(ctx, d, "sib", "desktopdrive-sib")
	d.sib = s
	if err != nil {
		return "", err
	}
	return detail, nil
}

func lockAndExit(ctx context.Context, s *side, timeout time.Duration) (string, error) {
	if s.client != nil {
		s.client.Close()
		s.client = nil
	}

	defer context.AfterFunc(ctx, s.keeper.CloseStdin)()
	stopped := func(err error) error {
		if ctx.Err() != nil {
			return errInterrupted
		}
		return err
	}
	l, err := s.keeper.Request(timeout, "lock", map[string]any{"mode": "hard-lock"},
		drive.ModeChanged("hard-lock", "person"))
	if err != nil {
		return "", stopped(err)
	}
	if l["mode"] != "hard-lock" {
		return "", fmt.Errorf("%s lock gave %v, want hard-lock", s.name, l["mode"])
	}
	if err := s.keeper.CloseInput(timeout); err != nil {
		return "", stopped(err)
	}
	if code := s.keeper.ExitCode(); code != 0 {
		return "", fmt.Errorf("the %s's keeper exited %d, want 0", s.name, code)
	}
	return "exit 0", nil
}

func stepSibDown(ctx context.Context, d *driver) (string, error) {
	return lockAndExit(ctx, d.sib, peerDownTimeout)
}

func stepPeerDown(ctx context.Context, d *driver) (string, error) {
	return lockAndExit(ctx, d.peer, peerDownTimeout)
}

func stepTest(ctx context.Context, d *driver) (string, error) {
	for _, dir := range []string{d.xdgConfig, d.xdgData, d.xdgState} {
		if err := os.MkdirAll(dir, 0o700); err != nil {
			return "", err
		}
	}
	var args []string
	if d.function != "" {
		args = append(args, d.function)
	}

	testCtx, cancel := context.WithTimeout(ctx, testCap)
	defer cancel()
	cmd := exec.CommandContext(testCtx, d.testBin, args...)

	var peerFDs string
	if d.peer != nil && d.peer.client != nil {
		pipes, err := openAskPipes()
		if err != nil {
			return "", err
		}
		defer pipes.stop()
		cmd.ExtraFiles = pipes.childEnds()
		peerFDs = "3,4"
		pipes.serve(ctx, d.logPeerAsk, d.handlePeerAsk)
	}

	cmd.Env = buildTestEnv(os.Environ(), d.runDir, d.torBin, d.xdgConfig, d.xdgData, d.xdgState, peerFDs)

	outPath := filepath.Join(d.runDir, "test.out")
	outFile, err := os.Create(outPath)
	if err != nil {
		return "", err
	}
	defer outFile.Close()
	cmd.Stdout = outFile
	cmd.Stderr = outFile

	if err := cmd.Start(); err != nil {
		if ctx.Err() != nil {
			return "", errInterrupted
		}
		return "", err
	}

	for _, f := range cmd.ExtraFiles {
		f.Close()
	}
	waitErr := cmd.Wait()
	if ctx.Err() != nil {
		return "", errInterrupted
	}
	if testCtx.Err() == context.DeadlineExceeded {
		return "", fmt.Errorf("no exit within %s", testCap)
	}

	exitCode := 0
	if waitErr != nil {
		exitErr, ok := waitErr.(*exec.ExitError)
		if !ok {
			return "", waitErr
		}
		exitCode = exitErr.ExitCode()
	}

	out, err := os.ReadFile(outPath)
	if err != nil {
		return "", err
	}
	ok, detail := parseTestResult(string(out), exitCode)
	if !ok {
		return "", errors.New(detail)
	}
	return detail, nil
}

func stepOnChutney(ctx context.Context, d *driver) (string, error) {
	appOK, appDetail := onChutneyDetail(d.cfgDir)
	peerOK, peerDetail := peerOnChutneyDetail(sideCfgDir(d.runDir, "peer"))
	sibOK, sibDetail := peerOnChutneyDetail(sideCfgDir(d.runDir, "sib"))
	detail := fmt.Sprintf("app: %s; peer: %s; sib: %s", appDetail, peerDetail, sibDetail)
	if !appOK || !peerOK || !sibOK {
		return "", errors.New(detail)
	}
	return detail, nil
}

func peerOnChutneyDetail(peerCfgDir string) (ok bool, detail string) {
	torLog := filepath.Join(peerCfgDir, "tor", "tor.log")
	b, err := os.ReadFile(torLog)
	if err != nil {

		return false, err.Error()
	}
	if strings.Contains(string(b), drive.TestingNetworkLogLine) {
		return true, "ok"
	}
	return false, fmt.Sprintf("tor.log lacks %q", drive.TestingNetworkLogLine)
}

func onChutneyDetail(cfgDir string) (ok bool, detail string) {
	torLog := filepath.Join(cfgDir, "tor", "tor.log")
	b, err := os.ReadFile(torLog)
	if err != nil {
		if os.IsNotExist(err) {
			haomadLog := filepath.Join(cfgDir, "haomad.log")
			if _, statErr := os.Stat(haomadLog); statErr != nil {
				if os.IsNotExist(statErr) {
					return true, "no tor started"
				}
				return false, statErr.Error()
			}
			return false, fmt.Sprintf("haomad ran but tor's log is not at %s", torLog)
		}
		return false, err.Error()
	}
	if strings.Contains(string(b), drive.TestingNetworkLogLine) {
		return true, ""
	}
	return false, fmt.Sprintf("tor.log lacks %q", drive.TestingNetworkLogLine)
}

func stepNothingLeft(ctx context.Context, d *driver) (string, error) {
	left, err := cleanupLeftover(d)
	if err != nil {
		return "", err
	}
	if len(left) == 0 {
		return "", nil
	}
	names := make([]string, len(left))
	for i, p := range left {
		names[i] = fmt.Sprintf("%s(%d)", filepath.Base(p.exe), p.pid)
	}
	return "", fmt.Errorf("left running: %s", strings.Join(names, ", "))
}
