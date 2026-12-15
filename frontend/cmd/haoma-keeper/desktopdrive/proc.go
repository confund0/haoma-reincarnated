package main

import (
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"
)

type proc struct {
	pid int
	exe string
}

func resolvedPrefix(dir string) string {
	return resolvedPath(dir) + string(filepath.Separator)
}

func resolvedPath(path string) string {
	resolved, err := filepath.EvalSymlinks(path)
	if err != nil {
		return path
	}
	return resolved
}

func cmdlineHasCfgArg(procRoot, pidName string, cfgPrefixes []string) bool {
	b, err := os.ReadFile(filepath.Join(procRoot, pidName, "cmdline"))
	if err != nil {
		return false
	}
	for _, arg := range strings.Split(string(b), "\x00") {
		for _, prefix := range cfgPrefixes {
			if strings.Contains(arg, prefix) {
				return true
			}
		}
	}
	return false
}

func procsUnder(procRoot, binDir, runDir, torBin string) ([]proc, error) {
	entries, err := os.ReadDir(procRoot)
	if err != nil {
		return nil, err
	}
	binPrefix := resolvedPrefix(binDir)
	resolvedTorBin := resolvedPath(torBin)
	var cfgPrefixes []string

	cfgDirs := []string{filepath.Join(runDir, "cfg"), filepath.Join(runDir, "peer", "cfg"),
		filepath.Join(runDir, "sib", "cfg"), filepath.Join(runDir, "cfg-erase")}
	for _, cfgDir := range cfgDirs {
		cfgPrefixes = append(cfgPrefixes, cfgDir+string(filepath.Separator))
		if _, statErr := os.Stat(cfgDir); statErr == nil {
			cfgPrefixes = append(cfgPrefixes, resolvedPrefix(cfgDir))
		}
	}
	var out []proc
	for _, e := range entries {
		pid, err := strconv.Atoi(e.Name())
		if err != nil {
			continue
		}
		target, err := os.Readlink(filepath.Join(procRoot, e.Name(), "exe"))
		if err != nil {
			continue
		}
		target = strings.TrimSuffix(target, " (deleted)")
		isTorBin := target == resolvedTorBin
		if strings.HasPrefix(target, binPrefix) || (isTorBin && cmdlineHasCfgArg(procRoot, e.Name(), cfgPrefixes)) {
			out = append(out, proc{pid: pid, exe: target})
		}
	}
	return out, nil
}

func cleanupLeftover(d *driver) ([]proc, error) {
	self := os.Getpid()
	var found []proc
	reported := map[int]bool{}
	for round := 0; round < 3; round++ {
		procs, err := procsUnder("/proc", d.binDir, d.runDir, d.torBin)
		if err != nil {
			return found, err
		}
		var left []proc
		for _, p := range procs {
			if p.pid == self {
				continue
			}
			left = append(left, p)
		}
		if len(left) == 0 {
			break
		}
		for _, p := range left {
			if !reported[p.pid] {
				reported[p.pid] = true
				found = append(found, p)
			}
			fmt.Fprintf(d.out, "cleanup: pid %d %s left; SIGTERM\n", p.pid, filepath.Base(p.exe))
			_ = syscall.Kill(p.pid, syscall.SIGTERM)
		}
		deadline := time.Now().Add(10 * time.Second)
		for time.Now().Before(deadline) {
			anyAlive := false
			for _, p := range left {
				if processAlive(p.pid) {
					anyAlive = true
					break
				}
			}
			if !anyAlive {
				break
			}
			time.Sleep(200 * time.Millisecond)
		}
		for _, p := range left {
			if processAlive(p.pid) {
				fmt.Fprintf(d.out, "cleanup: pid %d SIGKILL\n", p.pid)
				_ = syscall.Kill(p.pid, syscall.SIGKILL)
			}
		}
	}
	return found, nil
}

func processAlive(pid int) bool {
	return syscall.Kill(pid, 0) == nil
}
