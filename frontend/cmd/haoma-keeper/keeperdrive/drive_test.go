package main

import (
	"archive/zip"
	"bytes"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
)

func TestStepTable(t *testing.T) {
	ss := steps()
	var names []string
	seen := map[string]bool{}
	for _, s := range ss {
		if seen[s.name] {
			t.Fatalf("step %s is there twice", s.name)
		}
		seen[s.name] = true
		if s.timeout <= 0 || s.run == nil {
			t.Fatalf("step %s has no timeout or no run", s.name)
		}
		if strings.ContainsAny(s.name, " \t") {
			t.Fatalf("step name %q has a space; the STEP line splits on spaces", s.name)
		}
		names = append(names, s.name)
	}
	want := []string{
		"binaries", "fresh-config", "start", "check-pin-factory", "unlock", "dial-haoma",
		"read-settings", "write-settings", "write-notice-snooze", "idle-soft-lock", "check-pin-unlocks",
		"idle-soft-lock-again", "pin-validity-safe-lock", "unlock-from-safe-lock",
		"dial-haoma-again", "export-logs", "reset-tor", "dial-new-haoma", "tor-bootstrapped-on-chutney",
		"panic-default", "check-pin-after-panic", "lock-hard-lock", "daemons-gone",
		"unlock-from-hard-lock", "close-input-haomad-stays", "start-second-keeper",
		"unlock-second-keeper", "second-lock-hard-lock", "haomad-gone", "close-input-second",
	}
	if !slices.Equal(names, want) {
		t.Fatalf("steps\n got %v\nwant %v", names, want)
	}
}

func TestTorLogReady(t *testing.T) {
	log := "Oct 09 [notice] TestingTorNetwork is set. This will make your node almost unusable\n" +
		"Oct 09 [notice] Bootstrapped 90% (ap_handshake_done)\n"
	if testing, boot := torLogReady(log); !testing || boot {
		t.Fatalf("got %v %v", testing, boot)
	}
	log += "Oct 09 [notice] Bootstrapped 100% (done): Done\n"
	if testing, boot := torLogReady(log); !testing || !boot {
		t.Fatalf("got %v %v", testing, boot)
	}
	if testing, boot := torLogReady("Bootstrapped 100% (done): Done\n"); testing || !boot {
		t.Fatalf("public tor read as the private network: %v %v", testing, boot)
	}
}

func TestHealthCheckRan(t *testing.T) {
	ok := `time=x level=DEBUG msg="keeper: haomad answered the health check" service=haoma-keeper req=k2-1 status=200` + "\n"
	refused := `time=x level=DEBUG msg="keeper: haomad answered the health check" service=haoma-keeper req=k2-1 status=401` + "\n"
	other := `time=x level=DEBUG msg="keeper: call haomad: health check" req=k2-1` + "\n"
	if !healthCheckRan(other + ok) {
		t.Fatal("a 200 answer was not counted")
	}
	if healthCheckRan(other + refused) {
		t.Fatal("a 401 answer was counted")
	}
	if healthCheckRan(other) {
		t.Fatal("the call alone was counted")
	}
}

func TestStepBinaries(t *testing.T) {
	binDir := t.TempDir()
	for _, name := range []string{"haoma-keeper", "haoma"} {
		if err := os.WriteFile(drive.BinPath(binDir, name), []byte("x"), 0o755); err != nil {
			t.Fatal(err)
		}
	}

	d := &driver{binDir: binDir}
	_, err := stepBinaries(d, 0)
	if err == nil {
		t.Fatal("a run dir missing binaries passed")
	}
	if !strings.Contains(err.Error(), "haoma-vault") || !strings.Contains(err.Error(), "haomad") {
		t.Fatalf("the error does not name the missing binaries: %v", err)
	}
	if strings.Contains(err.Error(), "haoma-keeper,") || strings.Contains(err.Error(), "haoma,") {
		t.Fatalf("the error names a binary that is present: %v", err)
	}

	for _, name := range []string{"haoma-vault", "haomad", "haoma-logs"} {
		if err := os.WriteFile(drive.BinPath(binDir, name), []byte("x"), 0o755); err != nil {
			t.Fatal(err)
		}
	}
	if _, err := stepBinaries(d, 0); err != nil {
		t.Fatalf("all five binaries present: %v", err)
	}
}

func writeZip(t *testing.T, mode os.FileMode, entries map[string]string) string {
	t.Helper()
	var buf bytes.Buffer
	zw := zip.NewWriter(&buf)
	for name, text := range entries {
		w, err := zw.Create(name)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := w.Write([]byte(text)); err != nil {
			t.Fatal(err)
		}
	}
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(t.TempDir(), "secretdir", "x.zip")
	if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, buf.Bytes(), mode); err != nil {
		t.Fatal(err)
	}
	return path
}

func TestCheckExportZip(t *testing.T) {
	id := strings.Repeat("abcdefg2", 7)
	marker := "peer=abcdefg2….onion\n"
	good := map[string]string{"haomad.log": "ts=1 msg=ready\n" + marker, "tor.log": "Bootstrapped 100%\n"}
	if n, err := checkExportZip(writeZip(t, 0o600, good), id); err != nil || n != 2 {
		t.Fatalf("a clean zip: n=%d err=%v", n, err)
	}
	bad := []struct {
		name    string
		mode    os.FileMode
		entries map[string]string
		want    string
	}{
		{"onion", 0o600, map[string]string{"haoma.log": marker + "peer=" + id + ".onion\n"}, "service id"},
		{"bare id", 0o600, map[string]string{"haoma.log": marker + "peer=" + id + "\n"}, "service id"},
		{"not redacted", 0o600, map[string]string{"haoma.log": "peer=[onion-1]\n"}, "planted onion"},
		{"dir entry", 0o600, map[string]string{"logs/haoma.log": marker}, "not a base name"},
		{"mode", 0o644, good, "mode 644"},
		{"empty", 0o600, map[string]string{}, "no entry"},
	}
	for _, c := range bad {
		path := writeZip(t, c.mode, c.entries)
		_, err := checkExportZip(path, id)
		if err == nil || !strings.Contains(err.Error(), c.want) {
			t.Fatalf("%s: want %q, got %v", c.name, c.want, err)
		}
		if strings.Contains(err.Error(), "secretdir") {
			t.Fatalf("%s: the error names the path: %v", c.name, err)
		}
	}
	if _, err := checkExportZip(filepath.Join(t.TempDir(), "secretdir", "none.zip"), id); err == nil || strings.Contains(err.Error(), "secretdir") {
		t.Fatalf("a missing zip: %v", err)
	}
}
