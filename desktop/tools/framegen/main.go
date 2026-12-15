package main

import (
	"bytes"
	"flag"
	"fmt"
	"os"
	"path/filepath"
)

func main() {
	frameGo := flag.String("frame-go", "frontend/internal/ipc/frame.go",
		"path to frame.go, default relative to the repo root")
	out := flag.String("out", "", "path to write the generated C++ header")
	flag.Parse()

	if *out == "" {
		fmt.Fprintln(os.Stderr, "framegen: -out is required")
		os.Exit(1)
	}

	parsed, err := ParseFrameGo(*frameGo)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}

	header, err := RenderHeader(parsed)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}

	if dir := filepath.Dir(*out); dir != "." {
		if err := os.MkdirAll(dir, 0o755); err != nil {
			fmt.Fprintf(os.Stderr, "framegen: %v\n", err)
			os.Exit(1)
		}
	}

	if old, err := os.ReadFile(*out); err == nil && bytes.Equal(old, header) {
		fmt.Printf("framegen: %s unchanged\n", *out)
		return
	}
	if err := os.WriteFile(*out, header, 0o644); err != nil {
		fmt.Fprintf(os.Stderr, "framegen: %v\n", err)
		os.Exit(1)
	}

	fmt.Printf("framegen: wrote %d frames (protocol version %d) to %s\n",
		len(parsed.Frames), parsed.ProtocolVersion, *out)
}
