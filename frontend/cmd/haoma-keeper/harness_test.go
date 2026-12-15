//go:build unix

package main

import (
	"bufio"
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/json"
	"encoding/pem"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"math/big"
	"net"
	"net/http"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"testing"
	"time"

	"haoma-frontend/internal/backuparchive"
	"haoma-frontend/internal/disguise"
	"haoma-frontend/internal/secrets"
	"haoma-frontend/internal/supervisor"
	"haoma-frontend/internal/vault"
)

const (
	ctlEnv        = "HAOMA_KEEPER_TEST_CTL"
	fakeHaomaAddr = "127.0.0.1:2"
	testPass      = "correct horse battery"
	testPIN       = "q7w3e9"
	testTorPass   = "tor-control-secret"
)

var fastParams = vault.KDFParams{Time: 1, Memory: 8 * 1024, Threads: 1, KeyLen: 32}

var vaultBinDir string

func TestMain(m *testing.M) {
	switch filepath.Base(os.Args[0]) {
	case "haomad", "haoma":
		os.Exit(fakeDaemon(filepath.Base(os.Args[0])))
	case logsBinName:
		os.Exit(fakeLogs())
	case "tor":
		fakeTor()
	case "haoma-keeper":

		main()
		os.Exit(0)
	}
	code := m.Run()
	if vaultBinDir != "" {
		_ = os.RemoveAll(vaultBinDir)
	}
	os.Exit(code)
}

func fakeDaemon(name string) int {
	ctl := os.Getenv(ctlEnv)
	in, _ := io.ReadAll(os.Stdin)
	_ = os.WriteFile(filepath.Join(ctl, name+".args"), []byte(strings.Join(os.Args[1:], "\n")), 0o600)
	_ = os.WriteFile(filepath.Join(ctl, name+".stdin"), in, 0o600)
	if exists(filepath.Join(ctl, name+".fail")) {
		fmt.Fprintln(os.Stderr, name+": told to fail")
		return 1
	}
	sig := make(chan os.Signal, 1)
	if exists(filepath.Join(ctl, name+".ignore-term")) {

		signal.Ignore(syscall.SIGTERM)
		signal.Notify(sig, syscall.SIGINT)
	} else {
		signal.Notify(sig, syscall.SIGTERM, syscall.SIGINT)
	}
	addr := fakeHaomaAddr
	runtimePath := ""
	if name == "haomad" {
		var err error
		if addr, err = serveFakeHaomad(argAfter(os.Args[1:], "--cfg-dir"), in); err != nil {
			fmt.Fprintln(os.Stderr, "haomad:", err)
			return 1
		}
		runtimePath = argAfter(os.Args[1:], "--runtime-file")
		b, _ := json.Marshal(supervisor.RuntimeInfo{PID: os.Getpid(), APIAddr: addr, StartedAt: time.Now().UTC()})
		_ = os.WriteFile(runtimePath, b, 0o600)
	}
	_ = os.WriteFile(filepath.Join(ctl, name+".pid"), []byte(strconv.Itoa(os.Getpid())), 0o600)
	appendOrder(ctl, name+" start")
	fmt.Printf("{\"status\":\"ready\",\"api_addr\":%q}\n", addr)
	<-sig
	appendOrder(ctl, name+" stop")
	if runtimePath != "" {
		_ = os.Remove(runtimePath)
	}
	return 0
}

func serveFakeHaomad(root string, stdin []byte) (string, error) {
	backend := filepath.Join(root, "backend")
	if err := os.MkdirAll(backend, 0o700); err != nil {
		return "", err
	}
	certPath, keyPath := filepath.Join(backend, "cert.pem"), filepath.Join(backend, "cert.key")
	if !exists(certPath) {
		if err := writeSelfSignedCert(certPath, keyPath); err != nil {
			return "", err
		}
	}
	pair, err := tls.LoadX509KeyPair(certPath, keyPath)
	if err != nil {
		return "", err
	}
	var s secrets.Secrets
	if err := json.Unmarshal(stdin, &s); err != nil {
		return "", err
	}
	ln, err := tls.Listen("tcp", "127.0.0.1:0", &tls.Config{Certificates: []tls.Certificate{pair}, MinVersion: tls.VersionTLS13})
	if err != nil {
		return "", err
	}
	go func() {
		_ = http.Serve(ln, http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {

			if exists(filepath.Join(os.Getenv(ctlEnv), "haomad.hang-tor")) {
				time.Sleep(time.Minute)
				return
			}
			if r.Header.Get("Authorization") != "Bearer "+s.HaomadToken {
				w.WriteHeader(http.StatusUnauthorized)
				return
			}
			_, _ = w.Write([]byte("{}"))
		}))
	}()
	return ln.Addr().String(), nil
}

func writeSelfSignedCert(certPath, keyPath string) error {
	key, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if err != nil {
		return err
	}
	tmpl := &x509.Certificate{
		SerialNumber: big.NewInt(time.Now().UnixNano()),
		Subject:      pkix.Name{CommonName: "haoma-backend"},
		DNSNames:     []string{"haoma-backend"},
		IPAddresses:  []net.IP{net.ParseIP("127.0.0.1")},
		NotBefore:    time.Now().Add(-time.Hour),
		NotAfter:     time.Now().Add(24 * time.Hour),
		KeyUsage:     x509.KeyUsageDigitalSignature,
		ExtKeyUsage:  []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth},
	}
	der, err := x509.CreateCertificate(rand.Reader, tmpl, tmpl, &key.PublicKey, key)
	if err != nil {
		return err
	}
	keyDER, err := x509.MarshalPKCS8PrivateKey(key)
	if err != nil {
		return err
	}
	if err := os.WriteFile(certPath, pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: der}), 0o600); err != nil {
		return err
	}
	if keyPath == "" {
		return nil
	}
	return os.WriteFile(keyPath, pem.EncodeToMemory(&pem.Block{Type: "PRIVATE KEY", Bytes: keyDER}), 0o600)
}

func fakeTor() {
	mode := os.Getenv("HAOMA_KEEPER_FAKE_TOR")
	if len(os.Args) < 3 {
		os.Exit(2)
	}
	torrc := os.Args[2]
	if mode != "no-lock" {
		f, err := os.OpenFile(filepath.Join(filepath.Dir(torrc), "lock"), os.O_CREATE|os.O_RDWR, 0o600)
		if err != nil {
			os.Exit(3)
		}
		if err := syscall.Flock(int(f.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); err != nil {
			os.Exit(4)
		}
		switch mode {
		case "ignore":
			signal.Ignore(syscall.SIGTERM)
		case "drop-lock":
			ch := make(chan os.Signal, 1)
			signal.Notify(ch, syscall.SIGTERM)
			go func() {
				<-ch
				_ = syscall.Flock(int(f.Fd()), syscall.LOCK_UN)
			}()
		}
	}
	time.Sleep(30 * time.Second)
	os.Exit(0)
}

func exists(p string) bool {
	_, err := os.Stat(p)
	return err == nil
}

func argAfter(args []string, name string) string {
	for i := 0; i+1 < len(args); i++ {
		if args[i] == name {
			return args[i+1]
		}
	}
	return ""
}

func appendOrder(ctl, line string) {
	f, err := os.OpenFile(filepath.Join(ctl, "order.log"), os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0o600)
	if err != nil {
		return
	}
	defer f.Close()
	_, _ = f.WriteString(line + "\n")
}

var (
	vaultBinOnce sync.Once
	vaultBinPath string
	vaultBinErr  error
)

func haomaVaultBin(t *testing.T) string {
	t.Helper()
	vaultBinOnce.Do(func() {
		dir, err := os.MkdirTemp("", "haoma-keeper-vault-*")
		if err != nil {
			vaultBinErr = err
			return
		}
		vaultBinDir = dir
		out := filepath.Join(dir, "haoma-vault")
		cmd := exec.Command("go", "build", "-o", out, "haoma-frontend/cmd/haoma-vault")
		var stderr bytes.Buffer
		cmd.Stderr = &stderr
		if err := cmd.Run(); err != nil {
			vaultBinErr = fmt.Errorf("%w: %s", err, stderr.String())
			return
		}
		vaultBinPath = out
	})
	if vaultBinErr != nil {
		t.Fatalf("build haoma-vault: %v", vaultBinErr)
	}
	return vaultBinPath
}

type syncBuffer struct {
	mu sync.Mutex
	b  bytes.Buffer
}

func (s *syncBuffer) Write(p []byte) (int, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.b.Write(p)
}

func (s *syncBuffer) String() string {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.b.String()
}

type setup struct {
	noVault      bool
	noSidecar    bool
	vaultPass    string
	payload      func(*vault.Payload)
	root, ctl    string
	preHaomad    bool
	foreignCert  bool
	ignoreTerm   bool
	systemTor    bool
	callStats    bool
	torBin       string
	stopTimeout  time.Duration
	deadlineTick time.Duration
	watchEvery   time.Duration
	before       func(root string)
	noKeeper     bool
	eraseExit    time.Duration
	logFile      string
}

type harness struct {
	t       *testing.T
	root    string
	ctl     string
	binDir  string
	torBin  string
	payload vault.Payload
	k       *keeper
	in      *io.PipeWriter
	lines   chan map[string]any
	done    chan struct{}
	skew    atomic.Int64
	log     *syncBuffer
	syncs   int
}

func newHarness(t *testing.T, s setup) *harness {
	t.Helper()
	h := &harness{
		t:     t,
		lines: make(chan map[string]any, 1000),
		done:  make(chan struct{}),
		log:   &syncBuffer{},
	}
	h.root = s.root
	if h.root == "" {
		h.root = t.TempDir()
		if err := os.Chmod(h.root, 0o700); err != nil {
			t.Fatal(err)
		}
		p, err := vault.MintFreshPayload()
		if err != nil {
			t.Fatal(err)
		}
		p.TorPassword = testTorPass
		if s.payload != nil {
			s.payload(&p)
		}
		h.payload = p
		pass := s.vaultPass
		if pass == "" {
			pass = testPass
		}
		if !s.noVault {
			if err := vault.Create(filepath.Join(h.root, "vault.enc"), []byte(pass), p, fastParams); err != nil {
				t.Fatal(err)
			}
		}
		if !s.noSidecar {
			if err := disguise.Init(disguise.Path(h.root), testPIN); err != nil {
				t.Fatal(err)
			}
		}
	}
	h.ctl = s.ctl
	if h.ctl == "" {
		h.ctl = t.TempDir()
	}
	t.Setenv(ctlEnv, h.ctl)

	self, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	h.binDir = t.TempDir()
	for _, name := range []string{"haomad", "haoma", "tor", "haoma-keeper", logsBinName} {
		if err := os.Symlink(self, filepath.Join(h.binDir, name)); err != nil {
			t.Fatal(err)
		}
	}

	torBin := s.torBin
	if torBin == "" {
		torBin = filepath.Join(h.binDir, "haoma")
	}
	h.torBin = torBin
	if s.ignoreTerm {
		h.touch("haomad.ignore-term")
	}
	if s.preHaomad {
		h.startFakeHaomad(h.secretsBlob(""))
		if s.foreignCert {
			if err := writeSelfSignedCert(filepath.Join(h.root, "backend", "cert.pem"), ""); err != nil {
				t.Fatal(err)
			}
		}
	}
	if s.before != nil {
		s.before(h.root)
	}

	prev := slog.Default()
	slog.SetDefault(slog.New(slog.NewTextHandler(h.log, &slog.HandlerOptions{Level: slog.LevelDebug})))
	t.Cleanup(func() { slog.SetDefault(prev) })

	if s.noKeeper {
		t.Cleanup(h.killLeftovers)
		return h
	}
	stopTimeout := s.stopTimeout
	if stopTimeout == 0 {
		stopTimeout = 10 * time.Second
	}
	watchEvery := s.watchEvery
	if watchEvery == 0 {
		watchEvery = 50 * time.Millisecond
	}
	cfg := config{
		root:             h.root,
		haomadBin:        filepath.Join(h.binDir, "haomad"),
		haomaBin:         filepath.Join(h.binDir, "haoma"),
		vaultBin:         haomaVaultBin(t),
		logsBin:          filepath.Join(h.binDir, logsBinName),
		logLevel:         "debug",
		logFile:          s.logFile,
		torBin:           torBin,
		systemTor:        s.systemTor,
		callStats:        s.callStats,
		readyTimeout:     10 * time.Second,
		stopTimeout:      stopTimeout,
		vaultTimeout:     60 * time.Second,
		watchInterval:    watchEvery,
		deadlineTick:     s.deadlineTick,
		eraseExitTimeout: s.eraseExit,
		now:              func() time.Time { return time.Now().Add(time.Duration(h.skew.Load())) },
	}
	inR, inW := io.Pipe()
	outR, outW := io.Pipe()
	h.in = inW
	h.k = newKeeper(cfg, outW)
	go func() {
		if err := h.k.run(context.Background(), inR); err != nil {
			t.Errorf("run: %v", err)
		}
		_ = outW.Close()
		close(h.done)
	}()
	go func() {
		sc := bufio.NewScanner(outR)
		for sc.Scan() {
			var m map[string]any
			if err := json.Unmarshal(sc.Bytes(), &m); err != nil {
				m = map[string]any{"not_json": sc.Text()}
			}
			h.lines <- m
		}
		close(h.lines)
	}()
	t.Cleanup(func() {
		h.closeInput()
		h.killLeftovers()
	})
	return h
}

func (h *harness) touch(name string) {
	h.t.Helper()
	if err := os.WriteFile(filepath.Join(h.ctl, name), nil, 0o600); err != nil {
		h.t.Fatal(err)
	}
}

func (h *harness) secretsBlob(bearer string) []byte {
	h.t.Helper()
	s := h.payload.Secrets
	if bearer != "" {
		s.HaomadToken = bearer
	}
	b, err := json.Marshal(s)
	if err != nil {
		h.t.Fatal(err)
	}
	return b
}

func (h *harness) startFakeHaomad(blob []byte) {
	h.t.Helper()
	cmd := exec.Command(filepath.Join(h.binDir, "haomad"),
		"--cfg-dir", h.root, "--runtime-file", filepath.Join(h.root, runtimeFileName))
	cmd.Stdin = bytes.NewReader(blob)
	out, err := cmd.StdoutPipe()
	if err != nil {
		h.t.Fatal(err)
	}
	if err := cmd.Start(); err != nil {
		h.t.Fatal(err)
	}
	ready := make(chan error, 1)
	go func() {
		_, err := bufio.NewReader(out).ReadString('\n')
		ready <- err
	}()
	select {
	case err := <-ready:
		if err != nil {
			h.t.Fatalf("fake haomad: %v", err)
		}
	case <-time.After(10 * time.Second):
		h.t.Fatalf("fake haomad sent no ready line")
	}
	go func() { _ = cmd.Wait() }()
}

func (h *harness) closeInput() {
	_ = h.in.Close()
	select {
	case <-h.done:
	case <-time.After(30 * time.Second):
		h.t.Errorf("the keeper did not shut down after its input closed")
	}
}

func (h *harness) killLeftovers() {
	for _, name := range []string{"haoma", "haomad"} {
		if pid := h.pid(name); pid > 0 {
			_ = syscall.Kill(pid, syscall.SIGKILL)
		}
	}
}

func (h *harness) pid(name string) int {
	b, err := os.ReadFile(filepath.Join(h.ctl, name+".pid"))
	if err != nil {
		return 0
	}
	pid, _ := strconv.Atoi(string(b))
	return pid
}

func (h *harness) haomadAddr() string {
	h.t.Helper()
	info, err := supervisor.ReadRuntimeFile(filepath.Join(h.root, runtimeFileName))
	if err != nil {
		h.t.Fatal(err)
	}
	return info.APIAddr
}

func (h *harness) sync() {
	h.t.Helper()
	h.syncs++
	id := "sync-" + strconv.Itoa(h.syncs)
	h.send(id, "fly", nil)
	h.expectFail(id, codeUnknownVerb)
}

func (h *harness) kill(name string) {
	h.t.Helper()
	h.sync()
	pid := h.pid(name)
	if pid <= 0 {
		h.t.Fatalf("no pid for %s", name)
	}
	if err := syscall.Kill(pid, syscall.SIGKILL); err != nil {
		h.t.Fatalf("kill %s: %v", name, err)
	}
}

func (h *harness) send(id, verb string, args map[string]any) {
	h.t.Helper()
	req := map[string]any{"id": id, "verb": verb}
	if args != nil {
		req["args"] = args
	}
	b, err := json.Marshal(req)
	if err != nil {
		h.t.Fatal(err)
	}
	h.sendRaw(string(b))
}

func (h *harness) sendRaw(line string) {
	h.t.Helper()
	done := make(chan error, 1)
	go func() {
		_, err := h.in.Write([]byte(line + "\n"))
		done <- err
	}()
	select {
	case err := <-done:
		if err != nil {
			h.t.Fatalf("write to the keeper: %v", err)
		}
	case <-time.After(30 * time.Second):
		h.t.Fatalf("the keeper did not read %.80q", line)
	}
}

func (h *harness) next() map[string]any {
	h.t.Helper()
	select {
	case m, ok := <-h.lines:
		if !ok {
			h.t.Fatalf("the keeper's output closed")
		}
		return m
	case <-time.After(30 * time.Second):
		h.t.Fatalf("no line from the keeper")
	}
	return nil
}

func (h *harness) quiet(d time.Duration) {
	h.t.Helper()
	select {
	case m := <-h.lines:
		h.t.Fatalf("unexpected line from the keeper: %v", m)
	case <-time.After(d):
	}
}

func (h *harness) expectEvent(name string, fields map[string]any) map[string]any {
	h.t.Helper()
	m := h.next()
	if m["event"] != name {
		h.t.Fatalf("want event %q, got %v", name, m)
	}
	for f, want := range fields {
		if m[f] != want {
			h.t.Fatalf("event %q: %s = %v, want %v (line %v)", name, f, m[f], want, m)
		}
	}
	return m
}

func (h *harness) expectModeChanged(mode, reason string) {
	h.t.Helper()
	h.expectEvent("mode_changed", map[string]any{"mode": mode, "reason": reason})
}

func (h *harness) expectOK(id string) map[string]any {
	h.t.Helper()
	m := h.next()
	if m["id"] != id || m["ok"] != true {
		h.t.Fatalf("want ok reply to %q, got %v", id, m)
	}
	if _, has := m["event"]; has {
		h.t.Fatalf("a reply carries an event field: %v", m)
	}
	return m
}

func (h *harness) expectFail(id, code string) {
	h.t.Helper()
	m := h.next()
	if m["id"] != id || m["ok"] != false || m["code"] != code {
		h.t.Fatalf("want failed reply to %q with code %q, got %v", id, code, m)
	}
}

func (h *harness) startedAs(firstRun, vaultExists bool, mode string) {
	h.t.Helper()
	h.expectEvent("started", map[string]any{"first_run": firstRun, "vault_exists": vaultExists, "mode": mode,
		"system_tor": h.k.cfg.systemTor})
}

func (h *harness) started() {
	h.t.Helper()
	h.startedAs(false, true, "hard-lock")
}

func (h *harness) unlock(id string) map[string]any {
	h.t.Helper()
	h.send(id, "unlock", map[string]any{"passphrase": testPass})
	h.expectModeChanged("unlocked", reasonPerson)
	return h.expectOK(id)
}

func (h *harness) order() []string {
	b, err := os.ReadFile(filepath.Join(h.ctl, "order.log"))
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		h.t.Fatal(err)
	}
	return strings.Fields(strings.ReplaceAll(strings.TrimSpace(string(b)), " ", "_"))
}

func (h *harness) waitOrder(want ...string) {
	h.t.Helper()
	deadline := time.Now().Add(15 * time.Second)
	for {
		got := h.order()
		if strings.Join(got, ",") == strings.Join(want, ",") {
			return
		}
		if time.Now().After(deadline) {
			h.t.Fatalf("order: got %v, want %v", got, want)
		}
		time.Sleep(20 * time.Millisecond)
	}
}

func (h *harness) args(name string) []string {
	h.t.Helper()
	b, err := os.ReadFile(filepath.Join(h.ctl, name+".args"))
	if err != nil {
		h.t.Fatalf("%s args: %v", name, err)
	}
	return strings.Split(string(b), "\n")
}

func (h *harness) alive(name string) bool {
	pid := h.pid(name)
	return pid > 0 && syscall.Kill(pid, 0) == nil
}

func (h *harness) sessionBuffers() (pass, out []byte) {
	h.t.Helper()
	if h.k.sess == nil {
		h.t.Fatalf("no vault session held")
	}
	return h.k.sess.passphrase, h.k.sess.vault.buf[:cap(h.k.sess.vault.buf)]
}

func (h *harness) sessionZeroed(pass, out []byte, when string) {
	h.t.Helper()
	if !allZero(pass) {
		h.t.Fatalf("%s left the passphrase", when)
	}
	if !allZero(out) {
		h.t.Fatalf("%s left haoma-vault's output (secrets and payload)", when)
	}
	if h.k.sess != nil {
		h.t.Fatalf("%s kept the vault session", when)
	}
}

func (h *harness) vaultSecrets() []string {
	s := h.payload.Secrets
	return []string{testPass, s.HaomadToken, s.HaomadStorePassphrase, s.FrontendStorePassphrase, testTorPass}
}

func (h *harness) checkNoSecretInLog(secrets ...string) {
	h.t.Helper()
	logText := h.log.String()
	for _, s := range secrets {
		if s == "" {
			h.t.Fatalf("an empty secret in the log check")
		}
		if strings.Contains(logText, s) {
			h.t.Fatalf("the log holds a secret %q", s)
		}
	}
}

func writeMarker(t *testing.T, root string) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(root, backuparchive.MarkerFile), []byte(`{"staging":".staging-x"}`), 0o600); err != nil {
		t.Fatal(err)
	}
}
