package drive

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestStepAndResultLines(t *testing.T) {
	if got := StepLine(3, "start", true, "mode=hard-lock"); got != "STEP 3 start PASS mode=hard-lock" {
		t.Fatalf("got %q", got)
	}
	if got := StepLine(5, "unlock", false, "no line\nfrom the keeper"); got != "STEP 5 unlock FAIL no line from the keeper" {
		t.Fatalf("got %q", got)
	}
	if got := StepLine(1, "build", true, ""); got != "STEP 1 build PASS" {
		t.Fatalf("got %q", got)
	}
	if ResultLine(0) != "RESULT PASS" || ResultLine(7) != "RESULT FAIL step 7" {
		t.Fatalf("result lines %q %q", ResultLine(0), ResultLine(7))
	}
}

func TestChutneyTorrc(t *testing.T) {
	nodes := t.TempDir()
	write := func(name, body string) {
		dir := filepath.Join(nodes, name)
		if err := os.MkdirAll(dir, 0o700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(dir, "torrc"), []byte(body), 0o600); err != nil {
			t.Fatal(err)
		}
	}
	client := "TestingTorNetwork 1\nDirAuthority test000a orport=5000 127.0.0.1:7000 AAAA\nSocksPort 9008\n"
	write("000a", "AuthoritativeDirectory 1\nOrPort 5000\n"+client)
	write("004c", client)
	write("005h", client+"HiddenServiceDir x\n")
	body, err := ChutneyTorrc(nodes)
	if err != nil {
		t.Fatal(err)
	}
	for _, want := range []string{TorrcMarker, "TestingTorNetwork 1", "DirAuthority test000a", "UseDefaultFallbackDirs 0"} {
		if !strings.Contains(body, want) {
			t.Fatalf("torrc.local lacks %q:\n%s", want, body)
		}
	}
	if strings.Contains(body, "SocksPort") {
		t.Fatalf("a client's own port reached torrc.local:\n%s", body)
	}

	bad := t.TempDir()
	if err := os.MkdirAll(filepath.Join(bad, "004c"), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(bad, "004c", "torrc"), []byte("DirAuthority x\n"), 0o600); err != nil {
		t.Fatal(err)
	}
	if _, err := ChutneyTorrc(bad); err == nil {
		t.Fatal("a network without TestingTorNetwork was taken")
	}
}

func TestWriteFreshConfig(t *testing.T) {
	nodes := t.TempDir()
	dir := filepath.Join(nodes, "000a")
	if err := os.MkdirAll(dir, 0o700); err != nil {
		t.Fatal(err)
	}
	client := "TestingTorNetwork 1\nDirAuthority test000a orport=5000 127.0.0.1:7000 AAAA\n"
	if err := os.WriteFile(filepath.Join(dir, "torrc"), []byte(client), 0o600); err != nil {
		t.Fatal(err)
	}

	run := t.TempDir()
	cfgDir := filepath.Join(run, "cfg")
	torrcPath, err := WriteFreshConfig(cfgDir, nodes)
	if err != nil {
		t.Fatal(err)
	}
	if torrcPath != filepath.Join(cfgDir, "tor", "torrc.local") {
		t.Fatalf("torrc path %q", torrcPath)
	}
	body, err := os.ReadFile(torrcPath)
	if err != nil {
		t.Fatal(err)
	}
	if !strings.HasPrefix(string(body), TorrcMarker) {
		t.Fatalf("torrc.local does not start with the marker:\n%s", body)
	}

	cfgSt, err := os.Stat(cfgDir)
	if err != nil {
		t.Fatal(err)
	}
	if mode := cfgSt.Mode().Perm(); mode != 0o700 {
		t.Fatalf("cfgDir mode %o, want 0700", mode)
	}
	torrcSt, err := os.Stat(torrcPath)
	if err != nil {
		t.Fatal(err)
	}
	if mode := torrcSt.Mode().Perm(); mode != 0o600 {
		t.Fatalf("torrc.local mode %o, want 0600", mode)
	}

	if _, err := WriteFreshConfig(cfgDir, nodes); err == nil {
		t.Fatal("an existing cfgDir was accepted")
	}
}
