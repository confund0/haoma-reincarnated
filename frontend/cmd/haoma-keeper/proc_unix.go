//go:build unix

package main

import (
	"errors"
	"os"
	"os/exec"
	"syscall"
)

func terminateChild(p *os.Process) error { return p.Signal(syscall.SIGTERM) }

func processAlive(pid int) bool {
	if pid <= 0 {
		return false
	}
	err := syscall.Kill(pid, 0)
	return err == nil || errors.Is(err, syscall.EPERM)
}

func applyDetach(cmd *exec.Cmd) {
	if cmd.SysProcAttr == nil {
		cmd.SysProcAttr = &syscall.SysProcAttr{}
	}
	cmd.SysProcAttr.Setsid = true
}
