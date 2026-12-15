package main

import (
	"context"
	"flag"
	"fmt"
	"log/slog"
	"os"
	"os/signal"
	"path/filepath"
	"syscall"
	"time"

	"haoma-frontend/internal/logging"
	"haoma-frontend/internal/paths"
)

var version = "dev"

func main() {
	var (
		cfgDir      string
		haomadBin   string
		haomaBin    string
		vaultBin    string
		logLevel    string
		logFile     string
		logFormat   string
		torBin      string
		systemTor   bool
		showVersion bool
		callStats   bool
	)
	flag.StringVar(&cfgDir, "cfg-dir", "", "data root: anchors vault.enc, vault.lock and the daemon dirs. Empty = the platform per-user dir (Linux ~/.haoma, Windows %AppData%/haoma), as haoma-text.")
	flag.StringVar(&haomadBin, "haomad-bin", "", "path to the haomad binary; default = the same directory as haoma-keeper.")
	flag.StringVar(&haomaBin, "haoma-bin", "", "path to the haoma binary; default = the same directory as haoma-keeper.")
	flag.StringVar(&vaultBin, "haoma-vault-bin", "", "path to the haoma-vault binary; default = the same directory as haoma-keeper.")
	flag.StringVar(&logLevel, "log-level", "warn", "log level: debug|info|warn|error. Passed on to haomad and haoma.")
	flag.BoolVar(&callStats, "call-stats", false, "write 1 s call-media summaries to haomad-media.log and haoma-media.log (off by default). Passed on to haomad and haoma.")
	flag.StringVar(&logFile, "log-file", "-", "the keeper's log: \"-\" = standard error, else a file path (created with 0600). Standard output is the protocol and never holds a log line.")
	flag.StringVar(&logFormat, "log-format", "text", "log format: text|json")
	flag.StringVar(&torBin, "tor-bin", "tor", "tor binary haomad starts as a tor of its own, with its data dir in <cfg-dir>/tor; a bare name is looked up on PATH. Not used with --system-tor.")
	flag.BoolVar(&systemTor, "system-tor", false, "use the tor already running on 127.0.0.1:9050 and 9051 instead of a tor of haomad's own.")
	flag.BoolVar(&showVersion, "version", false, "print version and exit")
	flag.Parse()

	if showVersion {
		fmt.Println("haoma-keeper", version)
		return
	}
	torBinSet := false
	flag.Visit(func(f *flag.Flag) {
		if f.Name == "tor-bin" {
			torBinSet = true
		}
	})
	if systemTor && torBinSet {
		fmt.Fprintln(os.Stderr, "haoma-keeper: --tor-bin names the tor haomad starts; --system-tor uses a tor that is already running. Pass one or the other")
		os.Exit(2)
	}

	root, err := paths.RootFromFlag(cfgDir)
	if err != nil {
		fmt.Fprintf(os.Stderr, "haoma-keeper: resolve --cfg-dir: %v\n", err)
		os.Exit(2)
	}
	if _, err := paths.BootstrapAt(root); err != nil {
		fmt.Fprintf(os.Stderr, "haoma-keeper: bootstrap cfg-dir %s: %v\n", root, err)
		os.Exit(2)
	}
	logger, closeLog, err := logging.New(logging.Config{
		Level: logLevel, File: logFile, Format: logFormat, Service: "haoma-keeper",
	})
	if err != nil {
		fmt.Fprintf(os.Stderr, "haoma-keeper: logging: %v\n", err)
		os.Exit(2)
	}
	defer func() { _ = closeLog() }()
	slog.SetDefault(logger)

	signal.Ignore(syscall.SIGPIPE)

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM, syscall.SIGHUP)
	defer stop()

	selfDir := ""
	if exe, err := os.Executable(); err == nil {
		selfDir = filepath.Dir(exe)
	}
	cfg := config{
		root:          root,
		haomadBin:     binOrSibling(haomadBin, selfDir, "haomad"),
		haomaBin:      binOrSibling(haomaBin, selfDir, "haoma"),
		logsBin:       binOrSibling("", selfDir, logsBinName),
		vaultBin:      binOrSibling(vaultBin, selfDir, "haoma-vault"),
		logLevel:      logLevel,
		callStats:     callStats,
		logFile:       logFile,
		torBin:        torBin,
		systemTor:     systemTor,
		readyTimeout:  30 * time.Second,
		stopTimeout:   10 * time.Second,
		vaultTimeout:  60 * time.Second,
		watchInterval: time.Second,
	}
	slog.Info("keeper: started", slog.String("version", version), slog.String("cfg_dir", root))
	if err := newKeeper(cfg, os.Stdout).run(ctx, os.Stdin); err != nil {
		slog.Error("keeper: ended after a failure", slog.Any("err", err))
		_ = closeLog()
		stop()
		os.Exit(1)
	}
}

func binOrSibling(flagValue, selfDir, name string) string {
	if flagValue != "" {
		return flagValue
	}
	if selfDir == "" {
		return name
	}
	return filepath.Join(selfDir, name)
}
