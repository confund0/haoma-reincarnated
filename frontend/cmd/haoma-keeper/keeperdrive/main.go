package main

import (
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"time"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
)

func main() {
	runDir := flag.String("run-dir", "", "directory for this run: bin/, cfg/, keeper.log, keeper2.log, wire.log. cfg/ must not exist yet.")
	chutney := flag.String("chutney", "", "the Chutney network's nodes dir, e.g. tmp/chutney-net/nodes")
	torBin := flag.String("tor-bin", "/usr/bin/tor", "the tor binary haomad starts")
	flag.Parse()
	if *runDir == "" || *chutney == "" {
		fmt.Fprintln(os.Stderr, "keeperdrive: -run-dir and -chutney are required")
		os.Exit(2)
	}
	abs, err := filepath.Abs(*runDir)
	if err != nil {
		fmt.Fprintln(os.Stderr, "keeperdrive:", err)
		os.Exit(2)
	}
	d := &driver{
		runDir:     abs,
		binDir:     filepath.Join(abs, "bin"),
		cfgDir:     filepath.Join(abs, "cfg"),
		chutneyDir: *chutney,
		torBin:     *torBin,
		out:        os.Stdout,
	}
	if err := os.MkdirAll(abs, 0o700); err != nil {
		fmt.Fprintln(os.Stderr, "keeperdrive:", err)
		os.Exit(2)
	}
	if d.wire, err = drive.OpenWireLog(filepath.Join(abs, "wire.log")); err != nil {
		fmt.Fprintln(os.Stderr, "keeperdrive:", err)
		os.Exit(2)
	}
	failed := d.walk(steps())
	d.shutdown()
	d.wire.Close()
	fmt.Fprintln(d.out, drive.ResultLine(failed))
	d.printLogs()
	if failed != 0 {
		os.Exit(1)
	}
}

type driver struct {
	runDir, binDir, cfgDir string
	chutneyDir, torBin     string
	wire                   *drive.WireLog
	out                    io.Writer

	k          *drive.Keeper
	r          drive.Reach
	torLogFrom int64
}

func (d *driver) walk(ss []step) int {
	for i, s := range ss {
		detail, err := s.run(d, s.timeout)
		if err != nil {
			if detail != "" {
				detail += ": "
			}
			fmt.Fprintln(d.out, drive.StepLine(i+1, s.name, false, detail+err.Error()))
			return i + 1
		}
		fmt.Fprintln(d.out, drive.StepLine(i+1, s.name, true, detail))
	}
	return 0
}

func (d *driver) shutdown() {
	if d.k == nil || !d.k.Running() {
		if _, up, _ := drive.HaomadRunning(d.cfgDir); !up {
			return
		}
		k, err := drive.StartKeeper("cleanup", d.binDir, d.cfgDir, filepath.Join(d.runDir, "keeper-cleanup.log"), d.torBin, d.wire)
		if err != nil {
			fmt.Fprintln(d.out, "cleanup: a haomad is left running, and no keeper could start to stop it:", err)
			return
		}
		d.k = k
		if _, err := k.Next(30 * time.Second); err != nil {
			fmt.Fprintln(d.out, "cleanup: the cleanup keeper did not start:", err)
		}
	}
	if id, err := d.k.Send("lock", map[string]any{"mode": "hard-lock"}); err != nil {
		fmt.Fprintln(d.out, "cleanup: lock hard-lock:", err)
	} else if err := d.k.SkipToReply(30*time.Second, id); err != nil && !errors.Is(err, drive.ErrKeeperGone) {
		fmt.Fprintln(d.out, "cleanup: lock hard-lock:", err)
	}
	if err := d.k.CloseInput(30 * time.Second); err != nil {
		fmt.Fprintln(d.out, "cleanup:", err, "- killing it")
		d.k.Kill()
	}
	if pid, up, _ := drive.HaomadRunning(d.cfgDir); up {
		fmt.Fprintf(d.out, "cleanup: haomad pid %d still runs\n", pid)
	}
}

func (d *driver) printLogs() {
	for _, p := range []string{
		filepath.Join(d.runDir, "keeper.log"),
		filepath.Join(d.runDir, "keeper2.log"),
		filepath.Join(d.runDir, "wire.log"),
		filepath.Join(d.cfgDir, "haomad.log"),
		filepath.Join(d.cfgDir, "haomad.stderr"),
		filepath.Join(d.cfgDir, "haoma.log"),
		filepath.Join(d.cfgDir, "haoma.stderr"),
		filepath.Join(d.cfgDir, "tor", "tor.log"),
	} {
		fmt.Fprintln(d.out, "LOG", p)
	}
}
