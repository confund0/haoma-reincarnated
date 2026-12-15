package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"io"
	"strings"
	"testing"
	"time"
)

func allZero(b []byte) bool {
	for _, c := range b {
		if c != 0 {
			return false
		}
	}
	return true
}

func TestUnquoteBytesMatchesEncodingJSON(t *testing.T) {
	for _, s := range []string{
		"",
		"plain",
		"with space and tab\t",
		`quote " and backslash \ and slash /`,
		"line\nend\r",
		"\b\f",
		"é ü ß",
		"日本語",
		"emoji 😀 pair",
		"\x01 control",
	} {
		raw, err := json.Marshal(s)
		if err != nil {
			t.Fatal(err)
		}
		got, err := unquoteBytes(raw)
		if err != nil {
			t.Fatalf("%q: %v", s, err)
		}
		if string(got) != s {
			t.Fatalf("%q decoded as %q", s, got)
		}
	}

	u := func(hex string) string { return `\` + "u" + hex }
	for _, c := range []struct{ raw, want string }{
		{`"` + u("00e9") + `"`, "é"},
		{`"\/"`, "/"},
		{`"` + u("d83d") + u("de00") + `"`, "\U0001F600"},
		{`"` + u("D83D") + u("DE00") + `"`, "\U0001F600"},
		{`"` + u("d83d") + `"`, "�"},
		{`"` + u("d83d") + `x"`, "�x"},
		{`"` + u("d83d") + u("0041") + `"`, "�A"},
		{`"` + u("0041") + u("0042") + `"`, "AB"},
		{`"tab` + u("0009") + `end"`, "tab\tend"},
	} {
		raw, want := c.raw, c.want
		if !strings.Contains(raw, `\`) {
			t.Fatalf("test input %q lost its escape", raw)
		}
		got, err := unquoteBytes([]byte(raw))
		if err != nil {
			t.Fatalf("%s: %v", raw, err)
		}
		var std string
		if err := json.Unmarshal([]byte(raw), &std); err != nil {
			t.Fatal(err)
		}
		if string(got) != want || std != want {
			t.Fatalf("%s: got %q, encoding/json %q, want %q", raw, got, std, want)
		}
	}
	for _, raw := range []string{`1234`, `null`, `"open`, `"\x"`, `"\u12"`, `"\`} {
		if _, err := unquoteBytes([]byte(raw)); err == nil {
			t.Fatalf("%s decoded without an error", raw)
		}
	}
}

func TestLineReaderZeroesItsBuffer(t *testing.T) {
	lr := newLineReader(strings.NewReader("first secret\r\nsecond\npart"))
	line, err := lr.next()
	if err != nil || string(line) != "first secret" {
		t.Fatalf("line %q err %v", line, err)
	}
	if strings.Contains(string(lr.buf), "secret") {
		t.Fatalf("the first line is still in the reader's buffer")
	}
	line, err = lr.next()
	if err != nil || string(line) != "second" {
		t.Fatalf("line %q err %v", line, err)
	}
	if _, err := lr.next(); !errors.Is(err, io.EOF) {
		t.Fatalf("want EOF, got %v", err)
	}
	if !allZero(lr.buf) {
		t.Fatalf("text after the last line end is still in the buffer")
	}
}

func TestLineReaderDropsLongLine(t *testing.T) {
	in := strings.Repeat("y", maxLineBytes+10) + "\nnext\n"
	lr := newLineReader(strings.NewReader(in))
	if _, err := lr.next(); !errors.Is(err, errLineTooLong) {
		t.Fatalf("want errLineTooLong, got %v", err)
	}
	line, err := lr.next()
	if err != nil || string(line) != "next" {
		t.Fatalf("line %q err %v", line, err)
	}
}

func TestRequestArgsLiveInTheLine(t *testing.T) {
	line := []byte(` {"id":"k-1", "verb" : "unlock","args":{"passphrase":"s3cret","mode":"soft-lock","n":[1,{"a":"}"}]}} `)
	req, err := parseRequest(line)
	if err != nil {
		t.Fatal(err)
	}
	if req.ID != "k-1" || req.Verb != "unlock" || len(req.Args) != 3 {
		t.Fatalf("request %+v", req)
	}
	pass, err := secretArg(req.Args, "passphrase")
	if err != nil || string(pass) != "s3cret" {
		t.Fatalf("pass %q err %v", pass, err)
	}
	if m, err := stringArg(req.Args, "mode"); err != nil || m != "soft-lock" {
		t.Fatalf("mode %q err %v", m, err)
	}
	if _, err := secretArg(req.Args, "pin"); !errors.Is(err, errNoArg) {
		t.Fatalf("want errNoArg, got %v", err)
	}
	raw, _ := field(req.Args, "passphrase")
	clear(line)
	if !allZero(raw) {
		t.Fatalf("an argument is not a part of the line")
	}
}

func TestUnquoteBytesKeepsRawBytes(t *testing.T) {
	got, err := unquoteBytes([]byte("\"a\xff\xfeb\""))
	if err != nil || string(got) != "a\xff\xfeb" {
		t.Fatalf("got %q err %v", got, err)
	}
	req, err := parseRequest([]byte("{\"id\":\"k\",\"verb\":\"unlock\",\"args\":{\"passphrase\":\"p\xffq\"}}"))
	if err != nil {
		t.Fatal(err)
	}
	pass, err := secretArg(req.Args, "passphrase")
	if err != nil || string(pass) != "p\xffq" {
		t.Fatalf("pass %q err %v", pass, err)
	}
}

func TestParseRequestKeepsTheID(t *testing.T) {
	for _, line := range []string{
		`{"id":"k-7","verb":"idle","args":[1]}`,
		`{"args":{"a":1,"a":2},"id":"k-7","verb":"idle"}`,
		`{"id":"k-7","verb":3}`,
		"{\"id\":\"k-7\",\"verb\":\"id\xffle\"}",
	} {
		req, err := parseRequest([]byte(line))
		if err == nil || req.ID != "k-7" {
			t.Fatalf("%s: id %q err %v", line, req.ID, err)
		}
	}
}

func TestParseRequestRefuses(t *testing.T) {
	for _, line := range []string{
		`not json`,
		`[1]`,
		`{"id":"a","id":"b","verb":"idle"}`,
		`{"id":"k","verb":"unlock","args":{"passphrase":"a","passphrase":"b"}}`,
		"{\"id\":\"k\",\"verb\":\"id\xffle\"}",
		"{\"id\":\"\xff\",\"verb\":\"idle\"}",
		`{"id":"k","verb":"idle","args":[1]}`,
		`{"id":1,"verb":"idle"}`,
	} {
		if _, err := parseRequest([]byte(line)); err == nil {
			t.Fatalf("%s parsed", line)
		}
	}
	for _, line := range []string{`{"id":"k","verb":"idle"}`, `{"id":"k","verb":"idle","args":null}`, `{}`} {
		if _, err := parseRequest([]byte(line)); err != nil {
			t.Fatalf("%s: %v", line, err)
		}
	}

	_, err := parseRequest([]byte(`{"id":"k",x}`))
	if off := jsonErrOffset(err); off <= 0 {
		t.Fatalf("no offset for %v", err)
	}
}

func TestSpawnBlob(t *testing.T) {
	type sec struct {
		A   string `json:"haomad_store_passphrase"`
		Tor string `json:"tor_password,omitempty"`
		N   int    `json:"idle_timeout_seconds,omitempty"`
	}
	full, _ := json.Marshal(sec{A: `x"y\z`, Tor: "t,}", N: 5})
	cut, _ := json.Marshal(sec{A: `x"y\z`, N: 5})
	got, err := spawnBlob(full, false)
	if err != nil || string(got) != string(cut) {
		t.Fatalf("own tor: got %s want %s (%v)", got, cut, err)
	}
	got, err = spawnBlob(full, true)
	if err != nil || string(got) != string(full) {
		t.Fatalf("system tor: got %s want %s (%v)", got, full, err)
	}
}

func TestSetFields(t *testing.T) {
	for _, c := range []struct{ in, want string }{
		{`{}`, `{"idle_action":"x"}`},
		{`{"a":{"b":"}"},"idle_action":"old","c":[1]}`, `{"a":{"b":"}"},"idle_action":"x","c":[1]}`},
		{`{"a":"p\"q"}`, `{"a":"p\"q","idle_action":"x"}`},
		{`{"idle_action":""}`, `{"idle_action":"x"}`},
		{`{ }`, `{ "idle_action":"x"}`},
		{`{"a":1 }`, `{"a":1 ,"idle_action":"x"}`},
		{` { "idle_action" : "old" } `, ` { "idle_action" : "x" } `},

		{`{"mobile_notice_snooze":{"idle_action":{}}}`, `{"mobile_notice_snooze":{"idle_action":{}},"idle_action":"x"}`},
		{`{"mobile_notice_snooze":{"idle_action":{}},"idle_action":"a"}`, `{"mobile_notice_snooze":{"idle_action":{}},"idle_action":"x"}`},
	} {
		if !json.Valid([]byte(c.want)) {
			t.Fatalf("test case %s is not JSON", c.want)
		}
		got, err := setFields([]byte(c.in), map[string][]byte{"idle_action": []byte(`"x"`)})
		if err != nil || string(got) != c.want {
			t.Fatalf("%s: got %s want %s (%v)", c.in, got, c.want, err)
		}
	}
	got, err := setFields([]byte(`{"pin":"0000","idle_action":"a"}`),
		map[string][]byte{"idle_action": []byte(`"b"`), "pin_validity_sec": []byte(`5`), "threat_profile": []byte(`"power"`)})
	want := `{"pin":"0000","idle_action":"b","threat_profile":"power","pin_validity_sec":5}`
	if err != nil || string(got) != want {
		t.Fatalf("got %s want %s (%v)", got, want, err)
	}
}

func TestValueOffsetGuard(t *testing.T) {
	obj := []byte(`{"a":"bc"}`)
	if off, err := valueOffset(obj, obj[5:9]); err != nil || off != 5 {
		t.Fatalf("off %d err %v", off, err)
	}

	other := bytes.Clone(obj)
	if _, err := valueOffset(obj, other[5:9]); err == nil {
		t.Fatalf("a value from another buffer was taken")
	}
	if _, err := valueOffset(obj, nil); err == nil {
		t.Fatalf("an empty value was taken")
	}
}

func TestDecodePolicy(t *testing.T) {
	p, err := decodePolicy([]byte(`{"haomad_token":"t","idle_action":"soft-lock","panic_action":"hard-lock","pin_validity_sec":300,"pin":"0000"}`))
	if err != nil || p.idleAction != "soft-lock" || p.panicAction != "hard-lock" || p.pinValidity != 300*time.Second || !p.known {
		t.Fatalf("%+v %v", p, err)
	}
	p, err = decodePolicy([]byte(`{"haomad_token":"t"}`))
	if err != nil || p.idleAction != "" || p.pinValidity != 0 {
		t.Fatalf("%+v %v", p, err)
	}
	if _, err := decodePolicy([]byte(`{"pin_validity_sec":-1}`)); err == nil {
		t.Fatalf("a negative validity was taken")
	}
}
