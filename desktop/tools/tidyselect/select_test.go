package main

import (
	"encoding/binary"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
)

type depsLog struct {
	data []byte
	ids  map[string]uint32
}

func newDepsLog(version uint32) *depsLog {
	log := &depsLog{data: []byte(depsHeader), ids: map[string]uint32{}}
	log.data = binary.LittleEndian.AppendUint32(log.data, version)
	return log
}

func (l *depsLog) id(path string) uint32 {
	if id, ok := l.ids[path]; ok {
		return id
	}
	id := uint32(len(l.ids))
	l.ids[path] = id
	name := []byte(path)
	for len(name)%4 != 0 {
		name = append(name, 0)
	}
	l.data = binary.LittleEndian.AppendUint32(l.data, uint32(len(name)+4))
	l.data = append(l.data, name...)
	l.data = binary.LittleEndian.AppendUint32(l.data, ^id)
	return id
}

func (l *depsLog) add(out string, inputs ...string) {
	words := []uint32{l.id(out), 1, 0}
	for _, input := range inputs {
		words = append(words, l.id(input))
	}
	l.data = binary.LittleEndian.AppendUint32(l.data, uint32(4*len(words))|depsRecordFlag)
	for _, word := range words {
		l.data = binary.LittleEndian.AppendUint32(l.data, word)
	}
}

func (l *depsLog) write(t *testing.T, path string) {
	t.Helper()
	if err := os.WriteFile(path, l.data, 0o600); err != nil {
		t.Fatal(err)
	}
}

func tree(t *testing.T, files ...string) (string, time.Time) {
	t.Helper()
	root := t.TempDir()
	old := time.Now().Add(-time.Hour)
	for _, name := range append(files, "build/x") {
		path := filepath.Join(root, name)
		if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(path, []byte(name), 0o600); err != nil {
			t.Fatal(err)
		}
		if err := os.Chtimes(path, old, old); err != nil {
			t.Fatal(err)
		}
	}
	return root, old.Add(30 * time.Minute)
}

func touch(t *testing.T, path string) {
	t.Helper()
	now := time.Now()
	if err := os.Chtimes(path, now, now); err != nil {
		t.Fatal(err)
	}
}

func selectIn(t *testing.T, root string, since time.Time, sources ...string) []string {
	t.Helper()
	t.Chdir(root)
	got, err := Select(filepath.Join(root, "build/.ninja_deps"), since, sources)
	if err != nil {
		t.Fatal(err)
	}
	return got
}

func TestSelect(t *testing.T) {
	root, since := tree(t, "src/a.cpp", "src/a.h", "src/b.cpp", "src/c.cpp", "qt/QObject")
	abs := func(name string) string { return filepath.Join(root, name) }
	log := newDepsLog(depsVersion)
	log.add("a.o", abs("src/a.cpp"), abs("src/a.h"), abs("qt/QObject"))
	log.add("b.o", abs("src/b.cpp"), abs("qt/QObject"))
	log.add("b_test.o", abs("src/b.cpp"), abs("src/a.h"))
	log.write(t, abs("build/.ninja_deps"))
	sources := []string{"src/a.cpp", "src/b.cpp", "src/c.cpp"}

	cases := []struct {
		name  string
		touch []string
		want  []string
	}{

		{"nothing changed", nil, []string{"src/c.cpp"}},
		{"source changed", []string{"src/b.cpp"}, []string{"src/b.cpp", "src/c.cpp"}},

		{"own header changed", []string{"src/a.h"}, []string{"src/a.cpp", "src/b.cpp", "src/c.cpp"}},
		{"outside header changed", []string{"qt/QObject"}, []string{"src/a.cpp", "src/b.cpp", "src/c.cpp"}},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			old := since.Add(-30 * time.Minute)
			for _, name := range []string{"src/a.cpp", "src/a.h", "src/b.cpp", "src/c.cpp", "qt/QObject"} {
				if err := os.Chtimes(abs(name), old, old); err != nil {
					t.Fatal(err)
				}
			}
			for _, name := range c.touch {
				touch(t, abs(name))
			}
			if got := selectIn(t, root, since, sources...); !slices.Equal(got, c.want) {
				t.Errorf("got %v, want %v", got, c.want)
			}
		})
	}
}

func TestSelectRemovedHeader(t *testing.T) {
	root, since := tree(t, "src/a.cpp")
	log := newDepsLog(depsVersion)
	log.add("a.o", filepath.Join(root, "src/a.cpp"), filepath.Join(root, "src/gone.h"))
	log.write(t, filepath.Join(root, "build/.ninja_deps"))
	if got := selectIn(t, root, since, "src/a.cpp"); !slices.Equal(got, []string{"src/a.cpp"}) {
		t.Errorf("got %v, want src/a.cpp", got)
	}
}

func TestSelectLaterRecordWins(t *testing.T) {
	root, since := tree(t, "src/a.cpp", "src/old.h")
	log := newDepsLog(depsVersion)
	log.add("a.o", filepath.Join(root, "src/a.cpp"), filepath.Join(root, "src/old.h"))
	log.add("a.o", filepath.Join(root, "src/a.cpp"))
	log.write(t, filepath.Join(root, "build/.ninja_deps"))
	touch(t, filepath.Join(root, "src/old.h"))
	if got := selectIn(t, root, since, "src/a.cpp"); len(got) != 0 {
		t.Errorf("got %v, want nothing", got)
	}
}

func TestSelectObjectsOnly(t *testing.T) {
	root, since := tree(t, "src/a.cpp", "src/b.cpp", "src/b.h")
	abs := func(name string) string { return filepath.Join(root, name) }
	log := newDepsLog(depsVersion)
	log.add("core_autogen/timestamp", abs("src/a.cpp"), abs("src/b.cpp"), abs("src/b.h"))
	log.add("a.o", abs("src/a.cpp"))
	log.add("b.o", abs("src/b.cpp"), abs("src/b.h"))
	log.write(t, abs("build/.ninja_deps"))
	touch(t, abs("src/b.h"))
	if got := selectIn(t, root, since, "src/a.cpp", "src/b.cpp"); !slices.Equal(got, []string{"src/b.cpp"}) {
		t.Errorf("got %v, want src/b.cpp", got)
	}
}

func TestSelectRelativePath(t *testing.T) {
	root, since := tree(t, "src/a.cpp", "build/generated/frames.h")
	log := newDepsLog(depsVersion)
	log.add("a.o", filepath.Join(root, "src/a.cpp"), "generated/frames.h")
	log.write(t, filepath.Join(root, "build/.ninja_deps"))
	if got := selectIn(t, root, since, "src/a.cpp"); len(got) != 0 {
		t.Fatalf("got %v before the change, want nothing", got)
	}
	touch(t, filepath.Join(root, "build/generated/frames.h"))
	if got := selectIn(t, root, since, "src/a.cpp"); !slices.Equal(got, []string{"src/a.cpp"}) {
		t.Errorf("got %v, want src/a.cpp", got)
	}
}

func TestReadDepsRefuses(t *testing.T) {
	good := newDepsLog(depsVersion)
	good.add("a.o", "/src/a.cpp")
	badChecksum := slices.Clone(good.data)

	binary.LittleEndian.PutUint32(badChecksum[len(depsHeader)+4+4+4:], 7)

	cases := []struct {
		name string
		data []byte
		want string
	}{
		{"other version", newDepsLog(3).data, "version 3"},
		{"no header", []byte("not a deps log at all"), "not a ninja deps log"},
		{"cut record", good.data[:len(good.data)-2], "broken record"},
		{"cut size word", append(slices.Clone(good.data), 1, 2), "cut record"},
		{"bad checksum", badChecksum, "checksum"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			path := filepath.Join(t.TempDir(), ".ninja_deps")
			if err := os.WriteFile(path, c.data, 0o600); err != nil {
				t.Fatal(err)
			}
			_, err := ReadDeps(path)
			if err == nil || !strings.Contains(err.Error(), c.want) {
				t.Errorf("got %v, want an error with %q", err, c.want)
			}
		})
	}
}
