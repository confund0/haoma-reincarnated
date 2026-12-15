package main

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"os/exec"
	"strconv"
	"strings"
	"time"

	"haoma-frontend/internal/backuparchive"
	"haoma-frontend/internal/vault"
)

const (
	vaultRestorePendingExit = 7

	sidecarMissingExit = 2

	factoryUnlockPIN = "78963"

	unsealOutBytes = 256 * 1024
)

var (
	errWrongPassphrase = errors.New("the passphrase does not open the vault")
	errRestorePending  = errors.New("a restore did not finish")
	errOutputTooLong   = errors.New("haoma-vault wrote more than the keeper reads")
)

type pinResult int

const (
	pinMismatch pinResult = iota
	pinMatch
	pinSidecarMissing
)

func (r pinResult) String() string {
	switch r {
	case pinMatch:
		return "match"
	case pinSidecarMissing:
		return "sidecar_missing"
	}
	return "mismatch"
}

type vaultTool struct {
	bin     string
	root    string
	timeout time.Duration
}

func (v vaultTool) run(req, mode string, flags []string, stdin, out []byte) (exit, n int, stderr string, err error) {
	args := append([]string{"--cfg-dir", v.root}, flags...)
	ctx, cancel := context.WithTimeout(context.Background(), v.timeout)
	defer cancel()
	cmd := exec.CommandContext(ctx, v.bin, args...)
	cmd.Stdin = bytes.NewReader(stdin)
	var errBuf bytes.Buffer
	cmd.Stderr = &errBuf
	var pipe io.ReadCloser
	if out != nil {
		if pipe, err = cmd.StdoutPipe(); err != nil {
			return -1, 0, "", err
		}
	}
	slog.Debug("keeper: call haoma-vault", slog.String("req", req), slog.String("mode", mode))
	start := time.Now()
	if err := cmd.Start(); err != nil {
		return -1, 0, "", fmt.Errorf("haoma-vault %s: %w", mode, err)
	}
	overflow := false
	if pipe != nil {
		n, overflow = readAllInto(pipe, out)
	}
	err = cmd.Wait()
	var ee *exec.ExitError
	switch {
	case errors.As(err, &ee) && ee.ExitCode() >= 0:
		exit = ee.ExitCode()
	case err != nil:
		slog.Debug("keeper: haoma-vault did not run to its end",
			slog.String("req", req), slog.String("mode", mode), slog.Any("err", err))
		return -1, n, errBuf.String(), fmt.Errorf("haoma-vault %s: %w", mode, err)
	}

	slog.Debug("keeper: haoma-vault answered",
		slog.String("req", req), slog.String("mode", mode), slog.Int("exit", exit),
		slog.Duration("dur", time.Since(start)),
		slog.String("stderr", strings.TrimSpace(errBuf.String())))
	if overflow {
		return exit, n, errBuf.String(), errOutputTooLong
	}
	return exit, n, errBuf.String(), nil
}

func readAllInto(r io.Reader, out []byte) (int, bool) {
	n := 0
	overflow := false
	var spill [512]byte
	for {
		var m int
		var err error
		if n < len(out) {
			m, err = r.Read(out[n:])
			n += m
		} else {
			m, err = r.Read(spill[:])
			if m > 0 {
				overflow = true
			}
			clear(spill[:])
		}
		if err != nil {
			return n, overflow
		}
	}
}

type unsealed struct {
	buf     []byte
	secrets []byte
	payload []byte
}

func (v vaultTool) unseal(req string, pass []byte) (unsealed, error) {
	buf := make([]byte, unsealOutBytes)
	exit, n, stderr, err := v.run(req, "read", nil, pass, buf)
	fail := func(e error) (unsealed, error) {
		clear(buf)
		return unsealed{}, e
	}
	if err != nil {
		return fail(err)
	}
	switch {
	case exit == vaultRestorePendingExit:
		return fail(errRestorePending)
	case exit == 1 && strings.Contains(stderr, vault.ErrUnseal.Error()):
		return fail(errWrongPassphrase)
	case exit != 0:
		return fail(fmt.Errorf("haoma-vault read: exit %d: %s", exit, strings.TrimSpace(stderr)))
	}
	out := buf[:n]
	i := bytes.IndexByte(out, '\n')
	if i <= 0 {
		return fail(errors.New("haoma-vault read: no secrets line"))
	}
	rest := out[i+1:]
	j := bytes.IndexByte(rest, '\n')
	if j <= 0 {
		return fail(errors.New("haoma-vault read: no payload line"))
	}
	u := unsealed{buf: buf, secrets: out[:i], payload: rest[:j]}
	if _, err := objectFields(u.secrets); err != nil {
		return fail(errors.New("haoma-vault read: the secrets line is not an object"))
	}
	if _, err := objectFields(u.payload); err != nil {
		return fail(errors.New("haoma-vault read: the payload line is not an object"))
	}
	return u, nil
}

func decodePolicy(payload []byte) (policy, error) {
	fields, err := objectFields(payload)
	if err != nil {
		return policy{}, err
	}
	p := policy{known: true}
	if v, ok := field(fields, "idle_action"); ok {
		if p.idleAction, err = stringValue(v); err != nil {
			return policy{}, fmt.Errorf("idle_action: %w", err)
		}
	}
	if v, ok := field(fields, "panic_action"); ok {
		if p.panicAction, err = stringValue(v); err != nil {
			return policy{}, fmt.Errorf("panic_action: %w", err)
		}
	}
	if v, ok := field(fields, "pin_validity_sec"); ok {
		sec, err := strconv.Atoi(string(v))
		if err != nil || sec < 0 {
			return policy{}, errors.New("pin_validity_sec is not a whole number of seconds")
		}
		p.pinValidity = time.Duration(sec) * time.Second
	}
	return p, nil
}

func spawnBlob(secretsLine []byte, systemTor bool) ([]byte, error) {
	fields, err := objectFields(secretsLine)
	if err != nil {
		return nil, err
	}
	out := make([]byte, 0, len(secretsLine)+2)
	out = append(out, '{')
	first := true
	for _, f := range fields {
		if !systemTor && bytes.Equal(f.key, []byte("tor_password")) {
			continue
		}
		if !first {
			out = append(out, ',')
		}
		first = false
		out = append(out, '"')
		out = append(out, f.key...)
		out = append(out, '"', ':')
		out = append(out, f.val...)
	}
	return append(out, '}'), nil
}

func bearerOf(secretsLine []byte) ([]byte, error) {
	fields, err := objectFields(secretsLine)
	if err != nil {
		return nil, err
	}
	v, ok := field(fields, "haomad_token")
	if !ok {
		return nil, errors.New("no haomad_token in the secrets line")
	}
	return unquoteBytes(v)
}

func (v vaultTool) verifyPIN(req string, pin []byte) (pinResult, error) {
	exit, _, _, err := v.run(req, "disguise-verify", []string{"--disguise-verify"}, pin, nil)
	if err != nil {
		return pinMismatch, err
	}
	switch exit {
	case 0:
		return pinMatch, nil
	case 1:
		return pinMismatch, nil
	case sidecarMissingExit:
		return pinSidecarMissing, nil
	}
	return pinMismatch, fmt.Errorf("haoma-vault disguise-verify: exit %d", exit)
}

func (v vaultTool) rekeyPIN(req string, oldPIN, newPIN []byte) error {
	stdin := make([]byte, 0, len(oldPIN)+1+len(newPIN))
	stdin = append(stdin, oldPIN...)
	stdin = append(stdin, '\n')
	stdin = append(stdin, newPIN...)
	exit, _, stderr, err := v.run(req, "disguise-rekey", []string{"--disguise-rekey"}, stdin, nil)
	clear(stdin)
	if err != nil {
		return err
	}
	if exit != 0 {
		return fmt.Errorf("haoma-vault disguise-rekey: exit %d: %s", exit, strings.TrimSpace(stderr))
	}
	return nil
}

func (v vaultTool) initSidecar(req string, pin []byte) error {
	exit, _, stderr, err := v.run(req, "disguise-init", []string{"--disguise-init"}, pin, nil)
	if err != nil {
		return err
	}
	if exit != 0 {
		return fmt.Errorf("haoma-vault disguise-init: exit %d: %s", exit, strings.TrimSpace(stderr))
	}
	return nil
}

func (v vaultTool) cleanRestoreLeftovers() {
	if p, err := backuparchive.PendingCommit(v.root); err != nil || p != nil {
		slog.Debug("keeper: no clean of restore leftovers; a restore did not finish or cannot be read")
		return
	}
	exit, _, stderr, err := v.run("start", "clean-restore-leftovers", []string{"--clean-restore-leftovers"}, nil, nil)
	for _, line := range strings.Split(strings.TrimSpace(stderr), "\n") {
		if line = strings.TrimSpace(line); line != "" {
			slog.Info("keeper: " + strings.TrimPrefix(line, "haoma-vault: "))
		}
	}
	if err != nil || exit != 0 {
		slog.Warn("keeper: the leftovers of an earlier restore could not all be deleted",
			slog.Int("exit", exit), slog.Any("err", err))
	}
}
