package main

import (
	"bufio"
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"strings"
	"time"
)

type child struct {
	name    string
	cmd     *exec.Cmd
	ready   chan readyResult
	read    chan struct{}
	done    chan struct{}
	waitErr error
}

type readyResult struct {
	addr string
	err  error
}

type childOptions struct {
	detach     bool
	deathTerm  bool
	stderrPath string
}

var killChild = func(p *os.Process) error { return p.Kill() }

func spawnChild(name, bin string, args []string, stdin []byte, o childOptions) (*child, error) {
	if err := rotateCaptureFile(o.stderrPath); err != nil {
		return nil, fmt.Errorf("rotate stderr log %q: %w", o.stderrPath, err)
	}
	logFile, err := os.OpenFile(o.stderrPath, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o600)
	if err != nil {
		return nil, fmt.Errorf("open stderr log %q: %w", o.stderrPath, err)
	}
	cmd := exec.Command(bin, args...)
	cmd.Stdin = bytes.NewReader(stdin)
	cmd.Stderr = logFile
	if o.detach {
		applyDetach(cmd)
	}
	if o.deathTerm {
		setDeathSignal(cmd)
	}

	stdoutR, stdoutW, err := os.Pipe()
	if err != nil {
		_ = logFile.Close()
		return nil, fmt.Errorf("stdout pipe: %w", err)
	}
	cmd.Stdout = stdoutW
	if err := cmd.Start(); err != nil {
		_ = logFile.Close()
		_ = stdoutR.Close()
		_ = stdoutW.Close()
		return nil, fmt.Errorf("start %q: %w", bin, err)
	}

	_ = stdoutW.Close()
	c := &child{name: name, cmd: cmd, ready: make(chan readyResult, 1), read: make(chan struct{}), done: make(chan struct{})}
	go c.readStdout(stdoutR)
	go func() {
		c.waitErr = cmd.Wait()
		_ = logFile.Close()
		close(c.done)
	}()
	return c, nil
}

func (c *child) readStdout(stdout *os.File) {
	defer stdout.Close()
	br := bufio.NewReader(stdout)
	line, _ := br.ReadBytes('\n')
	if len(line) > 0 {
		trimmed := bytes.TrimRight(line, "\r\n")
		addr, perr := parseReadyLine(trimmed)
		if perr != nil {
			perr = fmt.Errorf("%s stdout: expected the ready line: %w", c.name, perr)
		}
		c.ready <- readyResult{addr: addr, err: perr}
	}
	close(c.read)
	_, _ = io.Copy(io.Discard, br)
}

const readAfterExit = 2 * time.Second

func (c *child) waitReady(ctx context.Context) (string, error) {
	select {
	case r := <-c.ready:
		return r.addr, r.err
	case <-c.done:

		timer := time.NewTimer(readAfterExit)
		defer timer.Stop()
		select {
		case <-c.read:
		case <-timer.C:
		}
		select {
		case r := <-c.ready:
			return r.addr, r.err
		default:
		}
		return "", fmt.Errorf("%s ended before its ready line: %v", c.name, c.exitStatus())
	case <-ctx.Done():
		return "", ctx.Err()
	}
}

func (c *child) exitStatus() string {
	if c.waitErr == nil {
		return "exit status 0"
	}
	return c.waitErr.Error()
}

func (c *child) pid() int { return c.cmd.Process.Pid }

func (c *child) stop(timeout time.Duration) error {
	select {
	case <-c.done:
		return nil
	default:
	}
	deadline := time.Now().Add(timeout)
	if err := terminateChild(c.cmd.Process); err != nil && !errors.Is(err, os.ErrProcessDone) {
		return fmt.Errorf("%s: signal: %w", c.name, err)
	}
	if c.waitUntil(time.Now().Add(timeout * 3 / 4)) {
		return nil
	}
	if err := killChild(c.cmd.Process); err != nil && !errors.Is(err, os.ErrProcessDone) {
		return fmt.Errorf("%s: kill: %w", c.name, err)
	}
	if c.waitUntil(deadline) {
		return nil
	}
	return fmt.Errorf("%s (pid %d) did not end within %s", c.name, c.pid(), timeout)
}

func (c *child) waitUntil(t time.Time) bool {
	d := time.Until(t)
	if d < 0 {
		d = 0
	}
	timer := time.NewTimer(d)
	defer timer.Stop()
	select {
	case <-c.done:
		return true
	case <-timer.C:
		return false
	}
}

func parseReadyLine(line []byte) (string, error) {
	trimmed := bytes.TrimLeft(line, " \t")
	if len(trimmed) == 0 {
		return "", errors.New("empty line")
	}
	if trimmed[0] != '{' {
		return "", errors.New("not a JSON object")
	}
	var rl struct {
		Status  string `json:"status"`
		APIAddr string `json:"api_addr"`
	}
	if err := json.Unmarshal(trimmed, &rl); err != nil {
		return "", fmt.Errorf("decode: %w", err)
	}
	if rl.Status != "ready" {
		return "", fmt.Errorf("status=%q (want %q)", rl.Status, "ready")
	}
	if strings.TrimSpace(rl.APIAddr) == "" {
		return "", errors.New("api_addr empty")
	}
	return rl.APIAddr, nil
}

func rotateCaptureFile(path string) error {
	if _, err := os.Stat(path); err != nil {
		if errors.Is(err, os.ErrNotExist) {
			return nil
		}
		return fmt.Errorf("stat %q: %w", path, err)
	}
	prev := path + ".prev"
	if err := os.Remove(prev); err != nil && !errors.Is(err, os.ErrNotExist) {
		return fmt.Errorf("remove previous generation %q: %w", prev, err)
	}
	if err := os.Rename(path, prev); err != nil {
		return fmt.Errorf("rename %q to %q: %w", path, prev, err)
	}
	return nil
}
