package main

import (
	"bufio"
	"context"
	"crypto/tls"
	"errors"
	"fmt"
	"log/slog"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"time"

	"haoma-frontend/internal/backendapi"
	"haoma-frontend/internal/paths"
	"haoma-frontend/internal/supervisor"
)

const (
	vaultFileName    = "vault.enc"
	vaultLockName    = "vault.lock"
	runtimeFileName  = "haomad.runtime.json"
	haomadLogName    = "haomad.log"
	haomaLogName     = "haoma.log"
	haomadStderrName = "haomad.stderr"
	haomaStderrName  = "haoma.stderr"
	torDirName       = "tor"

	haomaCertName  = "cert.pem"
	haomaTokenName = "token"

	healthDial = 3 * time.Second
)

type torSetup struct {
	system bool
	bin    string
	dir    string
}

func (t torSetup) String() string {
	if t.system {
		return "the system tor"
	}
	return fmt.Sprintf("its own tor (%s, data dir %s)", t.bin, t.dir)
}

func resolveTor(system bool, bin, root string) (torSetup, error) {
	if system {
		return torSetup{system: true}, nil
	}
	if !strings.ContainsRune(bin, '/') && !strings.ContainsRune(bin, filepath.Separator) {
		found, err := exec.LookPath(bin)
		if err != nil {
			return torSetup{}, fmt.Errorf("no %q found on PATH: %w", bin, err)
		}
		bin = found
	}
	abs, err := filepath.Abs(bin)
	if err != nil {
		return torSetup{}, err
	}
	st, err := os.Stat(abs)
	if err != nil {
		return torSetup{}, fmt.Errorf("tor binary: %w", err)
	}

	if st.IsDir() || (runtime.GOOS != "windows" && st.Mode().Perm()&0o111 == 0) {
		return torSetup{}, fmt.Errorf("tor binary %s is not an executable file", abs)
	}
	return torSetup{bin: abs, dir: filepath.Join(root, torDirName)}, nil
}

func torOfRuntime(d *supervisor.Detached) torSetup {
	if d.ManageTor == "" {
		return torSetup{system: true}
	}
	return torSetup{bin: d.ManageTor, dir: d.TorDataDir}
}

func (k *keeper) warnOtherTor(req string, d *supervisor.Detached) {
	if !d.Attached() {
		return
	}
	running := torOfRuntime(d)
	wanted, err := resolveTor(k.cfg.systemTor, k.cfg.torBin, k.cfg.root)
	if err != nil {
		slog.Debug("keeper: the tor asked for cannot be resolved", slog.String("req", req), slog.Any("err", err))
		return
	}
	if running != wanted {
		slog.Warn("keeper: haomad was already running with another tor, and keeps it until it restarts",
			slog.String("req", req), slog.Int("pid", d.PID),
			slog.String("tor", running.String()), slog.String("tor_asked", wanted.String()))
	}
}

func haomadArgs(root, logLevel string, callStats bool, tor torSetup) []string {
	args := []string{
		"--cfg-dir", root,
		"--secrets-stdin",
		"--api-addr", "127.0.0.1:0",
		"--runtime-file", filepath.Join(root, runtimeFileName),
		"--log-level", logLevel,
		"--log-file", filepath.Join(root, haomadLogName),
	}
	if callStats {
		args = append(args, "--call-stats")
	}
	if tor.system {
		return args
	}
	return append(args, "--manage-tor", tor.bin, "--tor-data-dir", tor.dir)
}

func haomaArgs(root, logLevel, haomadAddr string, callStats bool) []string {
	args := []string{
		"--cfg-dir", root,
		"--secrets-stdin",
		"--addr", "127.0.0.1:0",
		"--backend-addr", "https://" + haomadAddr,
		"--log-level", logLevel,
		"--log-file", filepath.Join(root, haomaLogName),
	}
	if callStats {
		args = append(args, "--call-stats")
	}
	return args
}

type daemonExit struct {
	haomad *haomadProc
	haoma  *haomaProc
}

type haomadProc struct {
	pid   int
	addr  string
	own   *child
	found *supervisor.Detached
	quit  chan struct{}

	bearerTaken bool
}

var errBearerCheck = errors.New("the haomad found at start did not pass the bearer check")

func (p *haomadProc) attached() bool { return p.found != nil }

type haomaProc struct {
	child *child
	addr  string
	quit  chan struct{}
}

func (k *keeper) certPath() string {
	return filepath.Join(paths.BackendDir(k.cfg.root), "cert.pem")
}

func (k *keeper) findHaomadAtStart() *haomadProc {
	runtimePath := filepath.Join(k.cfg.root, runtimeFileName)
	d, err := supervisor.FindRunning("haomad", runtimePath)
	if err != nil {
		slog.Warn("keeper: haomad's runtime file cannot be read; a haomad that may run is left alone", slog.Any("err", err))
		return nil
	}
	if d == nil {
		slog.Debug("keeper: no haomad running at start")
		return nil
	}
	slog.Debug("keeper: call haomad: pinned handshake", slog.String("req", "start"), slog.Int("pid", d.PID))
	if err := k.proveHaomad(d.APIAddr); err != nil {
		slog.Warn("keeper: a haomad runs, but it is not shown to be this install's; it is left alone",
			slog.Int("pid", d.PID), slog.Any("err", err))
		return nil
	}
	slog.Info("keeper: a haomad from an earlier run is this install's; it is kept", slog.Int("pid", d.PID))
	k.warnOtherTor("start", d)
	p := &haomadProc{pid: d.PID, addr: d.APIAddr, found: d, quit: make(chan struct{})}
	go k.watchHaomad(p)
	return p
}

func (k *keeper) proveHaomad(addr string) error {
	cfg, err := backendapi.PinnedTLSConfig(k.certPath())
	if err != nil {
		return err
	}
	conn, err := tls.DialWithDialer(&net.Dialer{Timeout: healthDial}, "tcp", addr, cfg)
	if err != nil {
		return err
	}
	return conn.Close()
}

func (k *keeper) startHaomad(req string, blob, bearer []byte) (*haomadProc, error) {
	root := k.cfg.root
	backendDir := paths.BackendDir(root)

	if _, err := paths.BootstrapAt(backendDir); err != nil {
		return nil, fmt.Errorf("bootstrap %s: %w", backendDir, err)
	}
	if _, err := paths.BootstrapAt(paths.FrontendDir(root)); err != nil {
		return nil, fmt.Errorf("bootstrap frontend dir: %w", err)
	}
	tor, err := resolveTor(k.cfg.systemTor, k.cfg.torBin, root)
	if err != nil {
		return nil, err
	}
	runtimePath := filepath.Join(root, runtimeFileName)
	ctx, cancel := context.WithTimeout(context.Background(), k.cfg.readyTimeout)
	defer cancel()

	cur, err := supervisor.FindRunning("haomad", runtimePath)
	if err != nil {
		return nil, err
	}
	if cur != nil {
		if err := k.haomadHealthCheck(req, bearer)(ctx, cur.APIAddr); err != nil {
			return nil, fmt.Errorf("haomad pid %d runs, but is not this vault's: %w", cur.PID, err)
		}
		p := &haomadProc{pid: cur.PID, addr: cur.APIAddr, found: cur, quit: make(chan struct{}), bearerTaken: true}
		slog.Debug("keeper: haomad attached", slog.String("req", req), slog.Int("pid", cur.PID))
		k.warnOtherTor(req, cur)
		go k.watchHaomad(p)
		return p, nil
	}
	if err := os.Remove(runtimePath); err != nil && !errors.Is(err, os.ErrNotExist) {
		return nil, fmt.Errorf("remove a stale runtime file: %w", err)
	}

	torrc := filepath.Join(root, torDirName, "torrc")
	sweep := endLeftoverTors(runtimePath, torrc, 5*time.Second)
	switch {
	case sweep.skipped != "":
		slog.Debug("keeper: no sweep for a leftover tor", slog.String("req", req), slog.String("why", sweep.skipped))
	case len(sweep.ended)+len(sweep.refused)+len(sweep.changed)+len(sweep.stuck) > 0:
		slog.Warn("keeper: sweep for a tor left by an earlier haomad",
			slog.String("req", req), slog.String("torrc", torrc),
			slog.String("ended", describeProcs(sweep.ended)),
			slog.String("refused", describeProcs(sweep.refused)),
			slog.String("changed", describeProcs(sweep.changed)),
			slog.String("still_running", describeProcs(sweep.stuck)))
	default:
		slog.Debug("keeper: no leftover tor", slog.String("req", req))
	}

	slog.Debug("keeper: start haomad", slog.String("req", req),
		slog.String("bin", k.cfg.haomadBin), slog.Bool("system_tor", tor.system))
	c, err := spawnChild("haomad", k.cfg.haomadBin, haomadArgs(root, k.cfg.logLevel, k.cfg.callStats, tor), blob,
		childOptions{detach: true, stderrPath: filepath.Join(root, haomadStderrName)})
	if err != nil {
		return nil, err
	}
	addr, err := c.waitReady(ctx)
	if err != nil {
		if serr := c.stop(k.cfg.stopTimeout); serr != nil {
			slog.Error("keeper: a haomad that sent no ready line was not shown to stop within the timeout", slog.String("req", req), slog.Any("err", serr))
		}
		return nil, fmt.Errorf("haomad: ready line: %w", err)
	}
	p := &haomadProc{pid: c.pid(), addr: addr, own: c, quit: make(chan struct{}), bearerTaken: true}
	slog.Debug("keeper: haomad up", slog.String("req", req), slog.Int("pid", p.pid))
	go k.watchHaomad(p)
	return p, nil
}

func (k *keeper) watchHaomad(p *haomadProc) {
	if p.own != nil {
		select {
		case <-p.own.done:
		case <-p.quit:
			return
		}
		select {
		case k.died <- daemonExit{haomad: p}:
		case <-p.quit:
		}
		return
	}
	t := time.NewTicker(k.cfg.watchInterval)
	defer t.Stop()
	runtimePath := filepath.Join(k.cfg.root, runtimeFileName)
	fileGone := false
	for {
		select {
		case <-p.quit:
			return
		case <-t.C:
		}
		cur, err := supervisor.FindRunning("haomad", runtimePath)
		if err != nil {

			slog.Debug("keeper: haomad runtime file unreadable", slog.Any("err", err))
			continue
		}
		if cur != nil && cur.PID == p.pid {
			continue
		}

		if processAlive(p.pid) {
			if !fileGone {
				slog.Debug("keeper: haomad's runtime file went and its pid still runs; waiting for its end",
					slog.Int("pid", p.pid))
				fileGone = true
			}
			continue
		}
		select {
		case k.died <- daemonExit{haomad: p}:
		case <-p.quit:
		}
		return
	}
}

func (k *keeper) stopHaomad(req string) bool {
	p := k.haomad
	if p == nil {
		return true
	}
	if k.erasing {
		slog.Debug("keeper: decided: haomad not stopped; it erases this device", slog.String("req", req))
		return true
	}
	slog.Debug("keeper: stop haomad", slog.String("req", req), slog.Int("pid", p.pid), slog.Bool("attached", p.attached()))
	var err error
	if p.own != nil {
		err = p.own.stop(k.cfg.stopTimeout)
	} else {
		ctx, cancel := context.WithTimeout(context.Background(), k.cfg.stopTimeout)
		err = p.found.Stop(ctx)
		cancel()
	}
	if err != nil {
		slog.Error("keeper: haomad was not shown to stop within the timeout; the keeper keeps it and tries again at the next lock",
			slog.String("req", req), slog.Int("pid", p.pid), slog.Any("err", err))
		return false
	}
	k.haomad = nil
	close(p.quit)
	if p.own != nil {

		_ = os.Remove(filepath.Join(k.cfg.root, runtimeFileName))
	}
	slog.Debug("keeper: haomad stopped", slog.String("req", req))
	return true
}

func (k *keeper) releaseHaomad() {
	if k.haomad == nil {
		return
	}
	close(k.haomad.quit)
	slog.Debug("keeper: haomad left running", slog.Int("pid", k.haomad.pid))
	k.haomad = nil
}

func (k *keeper) haomadGone(req string) bool {
	cur, err := supervisor.FindRunning("haomad", filepath.Join(k.cfg.root, runtimeFileName))
	if err != nil || cur != nil {
		slog.Error("keeper: a haomad still runs, or its runtime file cannot be read",
			slog.String("req", req), slog.Bool("running", cur != nil), slog.Any("err", err))
		return false
	}
	return true
}

func (k *keeper) startHaoma(req string, blob []byte, haomadAddr string) (*haomaProc, error) {
	root := k.cfg.root
	slog.Debug("keeper: start haoma", slog.String("req", req), slog.String("bin", k.cfg.haomaBin))

	c, err := spawnChild("haoma", k.cfg.haomaBin, haomaArgs(root, k.cfg.logLevel, haomadAddr, k.cfg.callStats), blob,
		childOptions{deathTerm: true, stderrPath: filepath.Join(root, haomaStderrName)})
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(context.Background(), k.cfg.readyTimeout)
	addr, err := c.waitReady(ctx)
	cancel()
	if err != nil {
		if serr := c.stop(k.cfg.stopTimeout); serr != nil {
			slog.Error("keeper: a haoma that sent no ready line was not shown to stop within the timeout", slog.String("req", req), slog.Any("err", serr))
		}
		return nil, fmt.Errorf("haoma: ready line: %w", err)
	}
	p := &haomaProc{child: c, addr: addr, quit: make(chan struct{})}
	slog.Debug("keeper: haoma up", slog.String("req", req), slog.Int("pid", c.pid()), slog.String("api_addr", addr))
	go k.watchHaoma(p)
	return p, nil
}

func (k *keeper) watchHaoma(p *haomaProc) {
	select {
	case <-p.child.done:
	case <-p.quit:
		return
	}
	select {
	case k.died <- daemonExit{haoma: p}:
	case <-p.quit:
	}
}

func (k *keeper) stopHaoma(req string) bool {
	p := k.haoma
	if p == nil {
		return true
	}
	slog.Debug("keeper: stop haoma", slog.String("req", req), slog.Int("pid", p.child.pid()))
	if err := p.child.stop(k.cfg.stopTimeout); err != nil {
		slog.Error("keeper: haoma was not shown to stop within the timeout; the keeper keeps it and tries again at the next lock",
			slog.String("req", req), slog.Any("err", err))
		return false
	}
	k.haoma = nil
	close(p.quit)
	slog.Debug("keeper: haoma stopped", slog.String("req", req), slog.Any("exit", p.child.waitErr))
	return true
}

func (k *keeper) haomadHealthCheck(req string, bearer []byte) supervisor.HealthCheckFunc {
	return func(ctx context.Context, addr string) error {
		slog.Debug("keeper: call haomad: health check", slog.String("req", req))
		cfg, err := backendapi.PinnedTLSConfig(k.certPath())
		if err != nil {
			return fmt.Errorf("pin haomad cert: %w", err)
		}
		dialer := &tls.Dialer{NetDialer: &net.Dialer{Timeout: healthDial}, Config: cfg}
		dialCtx, cancel := context.WithTimeout(ctx, healthDial)
		defer cancel()
		conn, err := dialer.DialContext(dialCtx, "tcp", addr)
		if err != nil {
			return err
		}
		defer conn.Close()
		_ = conn.SetDeadline(time.Now().Add(healthDial))

		head := "GET /tor HTTP/1.1\r\nHost: " + addr + "\r\nAuthorization: Bearer "
		tail := "\r\nConnection: close\r\n\r\n"
		buf := make([]byte, 0, len(head)+len(bearer)+len(tail))
		buf = append(buf, head...)
		buf = append(buf, bearer...)
		buf = append(buf, tail...)
		_, werr := conn.Write(buf)
		clear(buf)
		if werr != nil {
			return werr
		}
		status, err := bufio.NewReaderSize(conn, 256).ReadSlice('\n')
		if err != nil {
			return fmt.Errorf("no status line: %w", err)
		}

		parts := strings.Fields(string(status))
		if len(parts) < 2 || !strings.HasPrefix(parts[0], "HTTP/") {
			return errors.New("not an HTTP answer")
		}
		slog.Debug("keeper: haomad answered the health check", slog.String("req", req), slog.String("status", parts[1]))
		if parts[1] == "401" {
			return errors.New("the running haomad refused this vault's bearer")
		}
		return nil
	}
}
