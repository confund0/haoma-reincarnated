package main

import (
	"archive/zip"
	"context"
	"errors"
	"io"
	"io/fs"
	"log/slog"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
)

const logsBinName = "haoma-logs"

const exportTmpPrefix = "export-tmp-"

const exportStopWait = 10 * time.Second

type exportSource struct {
	path, name string
}

func exportSources(root, stateDir, keeperLog string) []exportSource {
	var s []exportSource
	if stateDir != "" {
		s = append(s,
			exportSource{filepath.Join(stateDir, "haoma-notes.log"), "haoma-notes.log"},

			exportSource{filepath.Join(stateDir, "haoma-notes.log.1"), "haoma-notes.1.log"})
	}
	if keeperLog != "" && keeperLog != "-" {
		s = append(s,
			exportSource{keeperLog, "haoma-keeper.log"},
			exportSource{keeperLog + rotatedLogSuffix, "haoma-keeper.log" + rotatedLogSuffix})
	}
	for _, n := range []string{haomadLogName, haomaLogName, haomadStderrName, haomaStderrName} {
		s = append(s,
			exportSource{filepath.Join(root, n), n},
			exportSource{filepath.Join(root, n+".prev"), n + ".prev"})
	}
	return append(s, exportSource{filepath.Join(root, torDirName, "tor.log"), "tor.log"})
}

type exportJob struct {
	id     string
	cancel context.CancelFunc
	done   chan exportResult
}

type exportResult struct {
	files int
	code  string
}

func (k *keeper) exportLogs(id string, args []jsonField) {

	if k.mode != modeUnlocked {
		slog.Debug("keeper: decided: export_logs refused, not unlocked", slog.String("req", id),
			slog.String("mode", k.mode.String()))
		k.fail(id, codeLocked)
		return
	}
	if k.export != nil {
		slog.Debug("keeper: decided: export_logs refused; an export runs", slog.String("req", id))
		k.fail(id, codeBusy)
		return
	}
	path, err := stringArg(args, "path")
	stateDir, stateErr := stringArg(args, "state_dir")
	if errors.Is(stateErr, errNoArg) {
		stateErr = nil
	}
	if err != nil || stateErr != nil || !filepath.IsAbs(path) || (stateDir != "" && !filepath.IsAbs(stateDir)) {
		slog.Debug("keeper: export_logs without an absolute path", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}

	if insideDir(k.cfg.root, path) || (stateDir != "" && insideDir(stateDir, path)) {
		slog.Debug("keeper: export_logs: the path is inside the cfg or state dir", slog.String("req", id))
		k.fail(id, codeBadRequest)
		return
	}
	ctx, cancel := context.WithCancel(context.Background())
	job := &exportJob{id: id, cancel: cancel, done: make(chan exportResult, 1)}
	k.export = job
	slog.Debug("keeper: decided: export_logs starts", slog.String("req", id), slog.Bool("state_dir", stateDir != ""))
	sources := exportSources(k.cfg.root, stateDir, k.cfg.logFile)
	root, logsBin := k.cfg.root, k.cfg.logsBin
	go func() {
		job.done <- runExport(ctx, id, logsBin, root, sources, path)
	}()
}

func insideDir(dir, path string) bool {
	if dir == "" {
		return false
	}
	resolve := func(p string) string {
		if r, err := filepath.EvalSymlinks(p); err == nil {
			return r
		}
		return filepath.Clean(p)
	}
	folder := filepath.Join(resolve(filepath.Dir(path)), filepath.Base(path))
	for _, d := range []string{filepath.Clean(dir), resolve(dir)} {
		rel, err := filepath.Rel(d, folder)
		if err == nil && rel != ".." && !strings.HasPrefix(rel, ".."+string(filepath.Separator)) {
			return true
		}
		rel, err = filepath.Rel(d, filepath.Clean(path))
		if err == nil && rel != ".." && !strings.HasPrefix(rel, ".."+string(filepath.Separator)) {
			return true
		}
	}
	return false
}

func (k *keeper) exportEnded(r exportResult) {
	id := k.export.id
	k.export.cancel()
	k.export = nil
	slog.Debug("keeper: export_logs ended", slog.String("req", id), slog.Int("files", r.files), slog.String("code", r.code))
	if r.code != "" {
		k.fail(id, r.code)
		return
	}
	k.reply(id, map[string]any{"files": r.files})
}

func (k *keeper) stopExport(id string, wait time.Duration) {
	if k.export == nil {
		if done := k.exportDone; done != nil && wait > 0 {
			k.exportDone = nil
			t := time.NewTimer(wait)
			select {
			case <-done:
			case <-t.C:
				slog.Debug("keeper: the stopped export did not end in time; going on", slog.String("req", id))
			}
			t.Stop()
		}
		return
	}
	slog.Debug("keeper: decided: stop the export", slog.String("req", id), slog.String("export", k.export.id),
		slog.Duration("wait", wait))
	k.export.cancel()
	r := exportResult{code: codeLocked}
	select {
	case r = <-k.export.done:
	default:
		if wait > 0 {
			t := time.NewTimer(wait)
			select {
			case r = <-k.export.done:
			case <-t.C:
				slog.Debug("keeper: the export did not end in time; going on", slog.String("req", id))
			}
			t.Stop()
		} else {
			k.exportDone = k.export.done
		}
	}
	k.exportEnded(r)
}

func sweepExportTemps(root string) {
	entries, err := os.ReadDir(root)
	if err != nil {
		slog.Debug("keeper: export temp dirs: read the cfg-dir", slog.Any("err", withoutPath(err)))
		return
	}
	for _, e := range entries {
		if !strings.HasPrefix(e.Name(), exportTmpPrefix) {
			continue
		}
		err := os.RemoveAll(filepath.Join(root, e.Name()))
		slog.Debug("keeper: removed an old export temp dir", slog.Any("err", withoutPath(err)))
	}
}

func runExport(ctx context.Context, id, logsBin, root string, sources []exportSource, path string) exportResult {
	if fi, err := os.Stat(filepath.Dir(path)); err != nil || !fi.IsDir() {
		slog.Debug("keeper: export_logs: the target folder is not there", slog.String("req", id))
		return exportResult{code: codeBadRequest}
	}
	tmp, err := os.MkdirTemp(root, exportTmpPrefix)
	if err != nil {
		slog.Debug("keeper: export_logs: no temp dir", slog.String("req", id), slog.Any("err", err))
		return exportResult{code: codeWriteFailed}
	}
	defer func() {
		if err := os.RemoveAll(tmp); err != nil {
			slog.Debug("keeper: export_logs: the temp dir stayed", slog.String("req", id), slog.Any("err", err))
		}
	}()

	logs := filepath.Join(tmp, "logs")
	if err := os.Mkdir(logs, 0o700); err != nil {
		slog.Debug("keeper: export_logs: no logs dir", slog.String("req", id), slog.Any("err", err))
		return exportResult{code: codeWriteFailed}
	}
	n := 0
	for _, src := range sources {
		if ctx.Err() != nil {
			return exportResult{code: codeLocked}
		}
		copied, err := copyLog(id, src.path, filepath.Join(logs, src.name))
		if err != nil {
			slog.Debug("keeper: export_logs: a copy failed", slog.String("req", id), slog.Any("err", err))
			return exportResult{code: codeWriteFailed}
		}
		if copied {
			n++
		}
	}
	slog.Debug("keeper: export_logs: copied", slog.String("req", id), slog.Int("files", n))
	if n == 0 {
		return exportResult{code: codeNoLogs}
	}

	args := []string{"redact", "-key", filepath.Join(tmp, "redact.key"), logs}
	out, err := exec.CommandContext(ctx, logsBin, args...).CombinedOutput()
	if ctx.Err() != nil {
		return exportResult{code: codeLocked}
	}
	if err != nil {
		slog.Debug("keeper: export_logs: redact failed", slog.String("req", id), slog.Any("err", err),
			slog.String("output", string(out)))
		return exportResult{code: codeRedactFailed}
	}
	if err := writeZip(ctx, logs, path); err != nil {
		if ctx.Err() != nil {
			return exportResult{code: codeLocked}
		}
		slog.Debug("keeper: export_logs: the zip failed", slog.String("req", id), slog.Any("err", err))
		return exportResult{code: codeWriteFailed}
	}
	return exportResult{files: n}
}

func copyLog(id, src, dst string) (bool, error) {
	fi, err := os.Lstat(src)
	if errors.Is(err, fs.ErrNotExist) {
		return false, nil
	}
	if err != nil {
		return false, err
	}
	if !fi.Mode().IsRegular() {
		slog.Debug("keeper: export_logs: skipped a log that is not a regular file", slog.String("req", id),
			slog.String("name", filepath.Base(dst)), slog.String("type", fi.Mode().Type().String()))
		return false, nil
	}
	in, err := os.Open(src)
	if err != nil {
		return false, err
	}
	defer func() { _ = in.Close() }()
	out, err := os.OpenFile(dst, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return false, err
	}
	_, err = io.Copy(out, in)
	if cerr := out.Close(); err == nil {
		err = cerr
	}
	return err == nil, err
}

func writeZip(ctx context.Context, dir, path string) error {
	f, err := os.CreateTemp(filepath.Dir(path), ".haoma-export-*")
	if err != nil {
		return err
	}
	part := f.Name()
	err = zipDir(ctx, f, dir)
	if err == nil {
		err = f.Sync()
	}
	if err == nil {
		err = f.Chmod(0o600)
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}

	if err == nil {
		err = ctx.Err()
	}
	if err == nil {
		err = os.Rename(part, path)
	}
	if err != nil {
		_ = os.Remove(part)
	}
	return err
}

func zipDir(ctx context.Context, w io.Writer, dir string) error {
	entries, err := os.ReadDir(dir)
	if err != nil {
		return err
	}
	zw := zip.NewWriter(w)
	for _, e := range entries {
		if err := ctx.Err(); err != nil {
			return err
		}
		if !e.Type().IsRegular() {
			continue
		}
		if err := zipFile(zw, filepath.Join(dir, e.Name()), e.Name()); err != nil {
			return err
		}
	}
	return zw.Close()
}

func zipFile(zw *zip.Writer, src, name string) error {
	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer func() { _ = in.Close() }()
	w, err := zw.Create(name)
	if err != nil {
		return err
	}
	_, err = io.Copy(w, in)
	return err
}
