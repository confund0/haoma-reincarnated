package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

func TestParseFixtureCoversEveryDirection(t *testing.T) {
	pf, err := ParseFrameGo("testdata/fixture/frame.go")
	if err != nil {
		t.Fatalf("ParseFrameGo: %v", err)
	}
	if pf.ProtocolVersion != 7 {
		t.Fatalf("ProtocolVersion = %d, want 7", pf.ProtocolVersion)
	}

	want := []Frame{
		{"FrameHello", "hello", ToServer},
		{"FrameWelcome", "welcome", ToClient},
		{"FramePing", "ping", Both},
		{"FramePong", "pong", Both},
		{"FrameSync", "sync", ToServer},
		{"FramePush", "push", ToClient},
		{"FrameBackendStatus", "backend_status", ToClient},
	}
	if len(pf.Frames) != len(want) {
		t.Fatalf("got %d frames, want %d: %+v", len(pf.Frames), len(want), pf.Frames)
	}
	for i, f := range pf.Frames {
		if f != want[i] {
			t.Errorf("frame %d = %+v, want %+v", i, f, want[i])
		}
	}
}

func TestGoldenHeader(t *testing.T) {
	pf, err := ParseFrameGo("testdata/fixture/frame.go")
	if err != nil {
		t.Fatalf("ParseFrameGo: %v", err)
	}
	got, err := RenderHeader(pf)
	if err != nil {
		t.Fatalf("RenderHeader: %v", err)
	}
	want, err := os.ReadFile("testdata/fixture/golden/frame_fixture.h")
	if err != nil {
		t.Fatalf("read golden file: %v", err)
	}
	if string(got) != string(want) {
		t.Errorf("header does not match golden file.\n--- got ---\n%s\n--- want ---\n%s", got, want)
	}
}

func TestRenderIsByteStable(t *testing.T) {
	pf, err := ParseFrameGo("testdata/fixture/frame.go")
	if err != nil {
		t.Fatalf("ParseFrameGo: %v", err)
	}
	first, err := RenderHeader(pf)
	if err != nil {
		t.Fatalf("RenderHeader: %v", err)
	}
	second, err := RenderHeader(pf)
	if err != nil {
		t.Fatalf("RenderHeader: %v", err)
	}
	if string(first) != string(second) {
		t.Errorf("RenderHeader is not byte-stable across calls")
	}
}

func TestMissingDirectionIsAnError(t *testing.T) {
	_, err := ParseFrameGo("testdata/missingdirection/frame.go")
	if err == nil {
		t.Fatal("ParseFrameGo: want error for a frame with no direction, got nil")
	}
	if !strings.Contains(err.Error(), "FrameMystery") {
		t.Errorf("error %q does not name the frame FrameMystery", err.Error())
	}
}

func TestBadDirectiveIsAnError(t *testing.T) {
	cases := map[string]string{
		"unknown value":     `FrameMystery FrameType = "mystery" //haoma:dir sideways`,
		"spaced form":       `FrameMystery FrameType = "mystery" // haoma:dir to-server`,
		"on the line above": "//haoma:dir to-server\n\tFrameMystery FrameType = \"mystery\"",
	}
	for name, spec := range cases {
		t.Run(name, func(t *testing.T) {
			path := filepath.Join(t.TempDir(), "frame.go")
			src := "package bad\n\ntype FrameType string\n\nconst (\n\t" + spec + "\n)\n\nconst ProtocolVersion = 1\n"
			if err := os.WriteFile(path, []byte(src), 0o600); err != nil {
				t.Fatal(err)
			}
			_, err := ParseFrameGo(path)
			if err == nil || !strings.Contains(err.Error(), "FrameMystery") {
				t.Errorf("ParseFrameGo: got %v, want an error naming FrameMystery", err)
			}
		})
	}
}

func TestRepeatedConstSpecIsAnError(t *testing.T) {
	_, err := ParseFrameGo("testdata/repeat/frame.go")
	if err == nil {
		t.Fatal("ParseFrameGo: want error for a const spec that repeats a FrameType spec, got nil")
	}
	if !strings.Contains(err.Error(), "FrameOops") {
		t.Errorf("error %q does not name the repeating spec FrameOops", err.Error())
	}
}

var frameTypeConstPattern = regexp.MustCompile(`\bFrameType\s*=\s*"`)

func TestRealFrameGoEveryFrameGetsARow(t *testing.T) {
	const path = "../../../frontend/internal/ipc/frame.go"
	source, err := os.ReadFile(path)
	if err != nil {
		t.Fatalf("read %s: %v", path, err)
	}
	wantCount := len(frameTypeConstPattern.FindAllString(string(source), -1))
	if wantCount == 0 {
		t.Fatalf("found no FrameType constants in %s; the test fixture pattern may be stale", path)
	}

	pf, err := ParseFrameGo(path)
	if err != nil {
		t.Fatalf("ParseFrameGo(%s): %v", path, err)
	}
	if len(pf.Frames) != wantCount {
		t.Errorf("ParseFrameGo found %d frames, independent count found %d", len(pf.Frames), wantCount)
	}

	seen := map[string]bool{}
	for _, f := range pf.Frames {
		if seen[f.GoName] {
			t.Errorf("frame %s appears twice", f.GoName)
		}
		seen[f.GoName] = true
	}

	header, err := RenderHeader(pf)
	if err != nil {
		t.Fatalf("RenderHeader on the real frame.go: %v", err)
	}
	if len(header) == 0 {
		t.Error("RenderHeader on the real frame.go produced an empty header")
	}
}
