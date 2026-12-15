package drive

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strconv"
	"sync"
	"time"
)

type WireLog struct {
	mu sync.Mutex
	f  *os.File
}

func OpenWireLog(path string) (*WireLog, error) {
	f, err := os.OpenFile(path, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o600)
	if err != nil {
		return nil, err
	}
	return &WireLog{f: f}, nil
}

func (w *WireLog) Write(who, dir, s string) {
	if dir == ">" {
		s = MaskLine(s)
	}
	w.mu.Lock()
	defer w.mu.Unlock()
	fmt.Fprintf(w.f, "%s %s %s %s\n", time.Now().UTC().Format("15:04:05.000"), who, dir, s)
}

func (w *WireLog) Close() { _ = w.f.Close() }

type Keeper struct {
	name   string
	cmd    *exec.Cmd
	stdin  io.WriteCloser
	lines  chan string
	exited chan struct{}
	wire   *WireLog
	n      int
}

func KeeperArgs(binDir, cfgDir, logFile, torBin string) []string {
	return []string{
		"--cfg-dir", cfgDir,
		"--log-level", "debug",
		"--log-file", logFile,
		"--haomad-bin", BinPath(binDir, "haomad"),
		"--haoma-bin", BinPath(binDir, "haoma"),
		"--haoma-vault-bin", BinPath(binDir, "haoma-vault"),
		"--tor-bin", torBin,
	}
}

func StartKeeper(name, binDir, cfgDir, logFile, torBin string, wire *WireLog) (*Keeper, error) {
	cmd := exec.Command(BinPath(binDir, "haoma-keeper"), KeeperArgs(binDir, cfgDir, logFile, torBin)...)
	stdin, err := cmd.StdinPipe()
	if err != nil {
		return nil, err
	}
	stdout, err := cmd.StdoutPipe()
	if err != nil {
		return nil, err
	}

	cmd.Stderr = os.Stderr
	if err := cmd.Start(); err != nil {
		return nil, err
	}
	k := &Keeper{
		name: name, cmd: cmd, stdin: stdin,
		lines: make(chan string, 256), exited: make(chan struct{}), wire: wire,
	}
	go func() {
		sc := bufio.NewScanner(stdout)
		sc.Buffer(make([]byte, 64*1024), 1024*1024)
		for sc.Scan() {
			s := sc.Text()
			wire.Write(name, "<", s)
			k.lines <- s
		}
		close(k.lines)

		_ = cmd.Wait()
		close(k.exited)
	}()
	return k, nil
}

func (k *Keeper) Send(verb string, args map[string]any) (string, error) {
	k.n++
	id := k.name + "-" + strconv.Itoa(k.n)
	req := map[string]any{"id": id, "verb": verb}
	if args != nil {
		req["args"] = args
	}
	b, err := json.Marshal(req)
	if err != nil {
		return "", err
	}
	k.wire.Write(k.name, ">", string(b))
	if _, err := k.stdin.Write(append(b, '\n')); err != nil {
		return "", fmt.Errorf("write to the keeper: %w", err)
	}
	return id, nil
}

var ErrKeeperGone = errors.New("the keeper's output ended")

func (k *Keeper) Next(timeout time.Duration) (Line, error) {
	t := time.NewTimer(timeout)
	defer t.Stop()
	select {
	case s, ok := <-k.lines:
		if !ok {
			return nil, ErrKeeperGone
		}
		return ParseLine(s)
	case <-t.C:
		return nil, fmt.Errorf("no line from the keeper within %s", timeout)
	}
}

func (k *Keeper) ExpectEvent(timeout time.Duration, name string, fields map[string]any) (Line, error) {
	l, err := k.Next(timeout)
	if err != nil {
		return nil, err
	}
	return l, MatchEvent(l, name, fields)
}

func (k *Keeper) ExpectReply(timeout time.Duration, id string) (Line, error) {
	l, err := k.Next(timeout)
	if err != nil {
		return nil, err
	}
	return l, MatchReply(l, id)
}

func (k *Keeper) Request(timeout time.Duration, verb string, args map[string]any, events ...Event) (Line, error) {
	id, err := k.Send(verb, args)
	if err != nil {
		return nil, err
	}
	for _, e := range events {
		if _, err := k.ExpectEvent(timeout, e.Name, e.Fields); err != nil {
			return nil, err
		}
	}
	return k.ExpectReply(timeout, id)
}

func (k *Keeper) SkipToReply(timeout time.Duration, id string) error {
	deadline := time.Now().Add(timeout)
	for {
		l, err := k.Next(time.Until(deadline))
		if err != nil {
			return err
		}
		if l["id"] == id {
			return nil
		}
	}
}

type Event struct {
	Name   string
	Fields map[string]any
}

func ModeChanged(mode, reason string) Event {
	return Event{Name: "mode_changed", Fields: map[string]any{"mode": mode, "reason": reason}}
}

func (k *Keeper) CloseInput(timeout time.Duration) error {
	k.CloseStdin()
	return k.WaitExit(timeout)
}

func (k *Keeper) CloseStdin() {
	_ = k.stdin.Close()
}

func (k *Keeper) WaitExit(timeout time.Duration) error {
	t := time.NewTimer(timeout)
	defer t.Stop()
	for {
		select {
		case <-k.exited:
			return nil
		case _, ok := <-k.lines:
			if !ok {

				select {
				case <-k.exited:
					return nil
				case <-t.C:
					return fmt.Errorf("the keeper did not exit within %s", timeout)
				}
			}
		case <-t.C:
			return fmt.Errorf("the keeper did not exit within %s", timeout)
		}
	}
}

func (k *Keeper) Running() bool {
	select {
	case <-k.exited:
		return false
	default:
		return true
	}
}

func (k *Keeper) Kill() {
	if k.Running() {
		_ = k.cmd.Process.Kill()
		for range k.lines {

		}
		<-k.exited
	}
}

func (k *Keeper) ExitCode() int {
	if k.cmd.ProcessState == nil {
		return -1
	}
	return k.cmd.ProcessState.ExitCode()
}

func BinPath(dir, name string) string {
	if runtime.GOOS == "windows" {
		name += ".exe"
	}
	return filepath.Join(dir, name)
}
