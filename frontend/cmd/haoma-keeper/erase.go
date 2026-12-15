package main

import (
	"errors"
	"fmt"
	"io/fs"
	"log/slog"
	"os"
	"path/filepath"
	"time"
)

const eraseExitTimeout = 45 * time.Second

func (k *keeper) eraseVerb(id string) {
	k.stopExport(id, exportStopWait)
	if k.erasing {
		slog.Debug("keeper: decided: erase again; the erase already runs", slog.String("req", id))
		k.reply(id, map[string]any{"mode": k.mode.String()})
		return
	}
	if k.haomad == nil {

		if k.erased {
			slog.Debug("keeper: decided: erase after the erase finished; nothing to do", slog.String("req", id))
			k.reply(id, map[string]any{"mode": k.mode.String()})
			return
		}

		if _, err := os.Stat(filepath.Join(k.cfg.root, vaultFileName)); err == nil {
			slog.Debug("keeper: decided: erase refused; no haomad and the vault is still there", slog.String("req", id))
			k.fail(id, codeNotErasing)
			return
		}
		slog.Info("keeper: erase: haomad has ended already; finishing the erase", slog.String("req", id))
		k.clearPinValidity()
		k.stopHaoma(id)
		k.dropSession(id)
		if k.mode != modeHardLock {
			k.setMode(modeHardLock, reasonErase)
		}
		k.finishErase(id)
		k.reply(id, map[string]any{"mode": k.mode.String()})
		return
	}
	slog.Info("keeper: erase: this device is being erased; haoma stops, haomad is waited for",
		slog.String("req", id), slog.Int("pid", k.haomad.pid))
	k.erasing = true
	k.eraseTimer = time.NewTimer(k.cfg.eraseExitTimeout)
	k.clearPinValidity()
	k.stopHaoma(id)
	k.dropSession(id)
	if k.mode != modeHardLock {
		k.setMode(modeHardLock, reasonErase)
	}
	k.reply(id, map[string]any{"mode": k.mode.String()})
}

func (k *keeper) eraseTimedOut() {
	k.eraseTimer = nil
	if !k.erasing {
		return
	}
	slog.Warn("keeper: erase: haomad did not end within the timeout; stopping it and erasing in its place",
		slog.Duration("waited", k.cfg.eraseExitTimeout))
	k.erasing = false
	if !k.stopHaomad("") {
		slog.Error("keeper: erase: haomad was not shown to stop; erasing anyway")
	}
	k.finishErase("")
}

const shutdownEraseWait = 20 * time.Second

func (k *keeper) waitEraseAtShutdown() {
	if !k.erasing || k.haomad == nil {
		return
	}
	slog.Info("keeper: shutdown: waiting for the haomad that erases", slog.Duration("at_most", shutdownEraseWait))
	limit := time.NewTimer(shutdownEraseWait)
	defer limit.Stop()
	var capC <-chan time.Time
	if k.eraseTimer != nil {
		capC = k.eraseTimer.C
	}
	for {
		select {
		case d := <-k.died:
			if d.haomad == nil || d.haomad != k.haomad {
				continue
			}
			k.haomad = nil
			close(d.haomad.quit)
			k.haomadErased()
			return
		case <-capC:
			slog.Warn("keeper: shutdown: haomad did not end within the erase's wait; it is left to finish")
			return
		case <-limit.C:
			slog.Warn("keeper: shutdown: haomad still erases; it is left to finish")
			return
		}
	}
}

func (k *keeper) haomadErased() {
	slog.Info("keeper: erase: haomad has ended")
	k.erasing = false
	if k.eraseTimer != nil {
		k.eraseTimer.Stop()
		k.eraseTimer = nil
	}
	k.finishErase("")
}

func (k *keeper) selfDestruct(id string) {

	k.destructing = true
	if k.erasing {

		slog.Debug("keeper: decided: self-destruct while haomad erases; its end finishes the erase", slog.String("req", id))
		return
	}
	if k.haomad != nil {
		slog.Error("keeper: self-destruct: haomad was not shown to stop; erasing anyway", slog.String("req", id))
	}
	slog.Info("keeper: self-destruct: erasing this device", slog.String("req", id))
	k.finishErase(id)
}

func (k *keeper) finishErase(id string) {
	k.stopExport(id, exportStopWait)

	if k.lock != nil {
		if err := k.lock.Release(); err != nil {
			slog.Warn("keeper: erase: release the vault lock", slog.String("req", id), slog.Any("err", err))
		}
		k.lock = nil
	}

	complete := k.haomad == nil
	if err := eraseRoot(k.cfg.root); err != nil {
		complete = false
		slog.Error("keeper: erase: the cfg-dir did not empty fully", slog.String("req", id), slog.Any("err", err))
	} else {
		slog.Info("keeper: erase: the cfg-dir is empty", slog.String("req", id), slog.Bool("haomad_held", !complete))
	}
	destruct := k.destructing
	k.destructing = false
	k.pol = policy{}
	k.erased = true
	k.takeVaultLock(id)
	firstRun := k.checkSidecar()
	_, statErr := os.Stat(filepath.Join(k.cfg.root, vaultFileName))
	k.event("erased", map[string]any{"first_run": firstRun, "vault_exists": statErr == nil, "mode": k.mode.String(),
		"arm_keys": readArmKeys(k.cfg.root), "system_tor": k.cfg.systemTor, "complete": complete,
		"self_destruct": destruct})

	if destruct {
		logState := clearLog(k.cfg.logFile)
		traceSelfDestruct(complete, logState)
	}
}

const rotatedLogSuffix = ".prev"

const (
	logCleared = "cleared"
	logStderr  = "stderr"
	logFailed  = "failed"
)

func clearLog(path string) string {
	if path == "" || path == "-" {
		return logStderr
	}
	err := os.Truncate(path, 0)
	if rmErr := os.Remove(path + rotatedLogSuffix); rmErr != nil && !errors.Is(rmErr, fs.ErrNotExist) {
		err = errors.Join(err, rmErr)
	}
	if err != nil {
		slog.Error("keeper: the log file could not be cleared", slog.Any("err", withoutPath(err)))
		return logFailed
	}
	return logCleared
}

func eraseRoot(root string) error {
	if err := checkEraseRoot(root); err != nil {
		return err
	}
	entries, err := os.ReadDir(root)
	if err != nil {
		return fmt.Errorf("erase: read the cfg-dir: %w", withoutPath(err))
	}
	var firstErr error
	removed, failed := 0, 0
	for _, e := range entries {

		if rmErr := os.RemoveAll(filepath.Join(root, e.Name())); rmErr != nil {
			if firstErr == nil {
				firstErr = withoutPath(rmErr)
			}
			failed++
			continue
		}
		removed++
	}
	slog.Debug("keeper: erase: entries removed", slog.Int("removed", removed), slog.Int("failed", failed))
	if firstErr != nil {
		return fmt.Errorf("erase: removed %d entries, %d failed, the first with: %w", removed, failed, firstErr)
	}
	return nil
}

func checkEraseRoot(root string) error {
	if root == "" {
		return errors.New("erase: no cfg-dir was given")
	}
	if !filepath.IsAbs(root) {
		return errors.New("erase: the cfg-dir is not an absolute path")
	}
	clean := filepath.Clean(root)
	if clean == filepath.VolumeName(clean)+string(filepath.Separator) {
		return errors.New("erase: refusing to erase the filesystem root")
	}
	if home, err := os.UserHomeDir(); err == nil && home != "" && clean == filepath.Clean(home) {
		return errors.New("erase: refusing to erase the home directory itself")
	}
	info, err := os.Stat(clean)
	if err != nil {
		return fmt.Errorf("erase: the cfg-dir: %w", withoutPath(err))
	}
	if !info.IsDir() {
		return errors.New("erase: the cfg-dir is not a directory")
	}
	return nil
}

func withoutPath(err error) error {
	var pe *fs.PathError
	if errors.As(err, &pe) {
		return fmt.Errorf("%s: %w", pe.Op, pe.Err)
	}
	return err
}
