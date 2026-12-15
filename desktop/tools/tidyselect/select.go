package main

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"time"
)

const (
	depsHeader  = "# ninjadeps\n"
	depsVersion = 4

	depsRecordFlag = 0x80000000

	maxRecordSize = 1<<19 - 1
)

func ReadDeps(path string) (map[string][]string, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if !bytes.HasPrefix(data, []byte(depsHeader)) || len(data) < len(depsHeader)+4 {
		return nil, fmt.Errorf("%s: not a ninja deps log", path)
	}
	version := binary.LittleEndian.Uint32(data[len(depsHeader):])
	if version != depsVersion {
		return nil, fmt.Errorf("%s: deps log version %d, want %d", path, version, depsVersion)
	}
	buildDir := filepath.Dir(path)
	var paths []string
	deps := map[string][]string{}
	rest := data[len(depsHeader)+4:]
	for len(rest) > 0 {
		if len(rest) < 4 {
			return nil, fmt.Errorf("%s: cut record at the end", path)
		}
		size := binary.LittleEndian.Uint32(rest)
		isDeps := size&depsRecordFlag != 0
		size &^= depsRecordFlag
		if size > maxRecordSize || size%4 != 0 || int(size) > len(rest)-4 {
			return nil, fmt.Errorf("%s: broken record of size %d", path, size)
		}
		record := rest[4 : 4+size]
		rest = rest[4+size:]
		if isDeps {
			out, inputs, err := readDepsRecord(record, paths)
			if err != nil {
				return nil, fmt.Errorf("%s: %w", path, err)
			}
			deps[out] = inputs
			continue
		}
		name, err := readPathRecord(record, len(paths))
		if err != nil {
			return nil, fmt.Errorf("%s: %w", path, err)
		}
		paths = append(paths, absolute(buildDir, name))
	}
	return deps, nil
}

func readPathRecord(record []byte, id int) (string, error) {
	if len(record) < 8 {
		return "", errors.New("path record too short")
	}
	checksum := binary.LittleEndian.Uint32(record[len(record)-4:])
	if checksum != ^uint32(id) {
		return "", fmt.Errorf("path record %d: checksum does not match", id)
	}
	name := bytes.TrimRight(record[:len(record)-4], "\x00")
	if len(name) == 0 {
		return "", fmt.Errorf("path record %d: empty name", id)
	}
	return string(name), nil
}

func readDepsRecord(record []byte, paths []string) (string, []string, error) {
	if len(record) < 12 {
		return "", nil, errors.New("deps record too short")
	}
	lookup := func(word []byte) (string, error) {
		id := binary.LittleEndian.Uint32(word)
		if int(id) >= len(paths) {
			return "", fmt.Errorf("deps record names unknown path id %d", id)
		}
		return paths[id], nil
	}
	out, err := lookup(record)
	if err != nil {
		return "", nil, err
	}
	inputs := make([]string, 0, (len(record)-12)/4)
	for i := 12; i < len(record); i += 4 {
		input, err := lookup(record[i:])
		if err != nil {
			return "", nil, err
		}
		inputs = append(inputs, input)
	}
	return out, inputs, nil
}

func absolute(dir, name string) string {
	if filepath.IsAbs(name) {
		return filepath.Clean(name)
	}
	return filepath.Join(dir, name)
}

func Select(depsPath string, since time.Time, sources []string) ([]string, error) {
	deps, err := ReadDeps(depsPath)
	if err != nil {
		return nil, err
	}
	wanted := map[string]string{}
	for _, source := range sources {
		abs, err := filepath.Abs(source)
		if err != nil {
			return nil, err
		}
		wanted[abs] = source
	}
	inputsOf := map[string][][]string{}
	for out, inputs := range deps {

		if filepath.Ext(out) != ".o" {
			continue
		}
		for _, input := range inputs {
			if _, ok := wanted[input]; ok {
				inputsOf[input] = append(inputsOf[input], inputs)
			}
		}
	}
	changed := map[string]bool{}
	isChanged := func(path string) bool {
		if result, ok := changed[path]; ok {
			return result
		}
		info, err := os.Stat(path)
		result := err != nil || !info.ModTime().Before(since)
		changed[path] = result
		return result
	}
	var selected []string
	for _, source := range sources {
		abs, _ := filepath.Abs(source)
		if pick(abs, inputsOf[abs], isChanged) {
			selected = append(selected, source)
		}
	}
	return selected, nil
}

func pick(source string, inputLists [][]string, isChanged func(string) bool) bool {
	if len(inputLists) == 0 || isChanged(source) {
		return true
	}
	for _, inputs := range inputLists {
		for _, input := range inputs {
			if isChanged(input) {
				return true
			}
		}
	}
	return false
}
