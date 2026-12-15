package main

import (
	"context"
	"flag"
	"fmt"
	"io"
	"os"
	"os/signal"
	"path/filepath"
	"syscall"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
	"haoma-frontend/internal/ipcclient"
)

func main() {
	runDir := flag.String("run-dir", "", "absolute run dir: bin/ with the built binaries; cfg/ must not exist yet")
	chutney := flag.String("chutney", "", "absolute path to the Chutney network's nodes dir")
	testBin := flag.String("test-bin", "", "absolute path to the built haoma_desktop_e2e_test binary")
	torBin := flag.String("tor-bin", "/usr/bin/tor", "the tor binary the test's keeper starts")
	function := flag.String("function", "", "run only this test function")
	flag.Parse()

	for name, v := range map[string]string{"-run-dir": *runDir, "-chutney": *chutney, "-test-bin": *testBin} {
		if v == "" {
			fmt.Fprintf(os.Stderr, "desktopdrive: %s is required\n", name)
			os.Exit(2)
		}
		if !filepath.IsAbs(v) {
			fmt.Fprintf(os.Stderr, "desktopdrive: %s must be absolute\n", name)
			os.Exit(2)
		}
	}

	d := &driver{
		runDir:     *runDir,
		binDir:     filepath.Join(*runDir, "bin"),
		cfgDir:     filepath.Join(*runDir, "cfg"),
		xdgConfig:  filepath.Join(*runDir, "xdg", "config"),
		xdgData:    filepath.Join(*runDir, "xdg", "data"),
		xdgState:   filepath.Join(*runDir, "xdg", "state"),
		chutneyDir: *chutney,
		torBin:     *torBin,
		testBin:    *testBin,
		function:   *function,
		out:        os.Stdout,
	}

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)

	ss := steps()
	failed, interrupted := d.walk(ctx, ss)

	if interrupted || (failed != 0 && failed < len(ss)) {

		d.cleanupOrSkip()
	}
	if interrupted {
		fmt.Fprintln(d.out, "RESULT FAIL interrupted (signal)")
	} else {
		fmt.Fprintln(d.out, drive.ResultLine(failed))
	}
	d.printLogs()

	stop()
	if interrupted || failed != 0 {
		os.Exit(1)
	}
}

type side struct {
	name   string
	dir    string
	cfg    string
	wire   *drive.WireLog
	keeper *drive.Keeper
	client *ipcclient.Client
	reach  drive.Reach
	hub    *drive.Hub
}

func sideDir(runDir, name string) string    { return filepath.Join(runDir, name) }
func sideCfgDir(runDir, name string) string { return filepath.Join(runDir, name, "cfg") }

func (s *side) end() {
	if s == nil {
		return
	}
	if s.client != nil {
		s.client.Close()
		s.client = nil
	}
	if s.keeper != nil && s.keeper.Running() {
		s.keeper.Kill()
	}
}

type driver struct {
	runDir, binDir, cfgDir                string
	xdgConfig, xdgData, xdgState          string
	chutneyDir, torBin, testBin, function string
	out                                   io.Writer

	cfgMade bool

	peer *side
	sib  *side

	peerSeesApp string
}

func (d *driver) setCfgMade(v bool) {
	d.cfgMade = v
}

func (d *driver) endSides() {
	d.sib.end()
	d.peer.end()
}

func (d *driver) cleanupOrSkip() {
	d.endSides()
	if !d.cfgMade {
		fmt.Fprintln(d.out, "cleanup: skipped, this run started nothing")
		return
	}
	_, _ = cleanupLeftover(d)
}

type step struct {
	name string
	run  func(ctx context.Context, d *driver) (string, error)
}

func (d *driver) walk(ctx context.Context, ss []step) (failedStep int, interrupted bool) {
	for i, s := range ss {
		if ctx.Err() != nil {
			return i + 1, true
		}
		detail, err := s.run(ctx, d)
		if err != nil {
			if err == errInterrupted {
				return i + 1, true
			}
			fmt.Fprintln(d.out, drive.StepLine(i+1, s.name, false, err.Error()))
			return i + 1, false
		}
		fmt.Fprintln(d.out, drive.StepLine(i+1, s.name, true, detail))
	}
	return 0, false
}

func (d *driver) printLogs() {
	paths := []string{
		filepath.Join(d.runDir, "test.out"),
		filepath.Join(d.xdgState, "haoma-notes", "haoma-notes.log"),
		filepath.Join(d.xdgState, "haoma-notes", "haoma-keeper.log"),
		filepath.Join(d.cfgDir, "haomad.log"),
		filepath.Join(d.cfgDir, "haomad.stderr"),
		filepath.Join(d.cfgDir, "haoma.log"),
		filepath.Join(d.cfgDir, "haoma.stderr"),
		filepath.Join(d.cfgDir, "tor", "tor.log"),
	}
	for _, name := range []string{"peer", "sib"} {
		dir, cfg := sideDir(d.runDir, name), sideCfgDir(d.runDir, name)
		paths = append(paths,
			filepath.Join(dir, "wire.log"),
			filepath.Join(dir, "haoma-keeper.log"),
			filepath.Join(cfg, "haomad.log"),
			filepath.Join(cfg, "haoma.log"),
			filepath.Join(cfg, "tor", "tor.log"),
		)
	}
	for _, p := range paths {
		fmt.Fprintln(d.out, "LOG", p)
	}
}
