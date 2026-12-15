package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"io"
	"unicode/utf16"
	"unicode/utf8"
)

const (
	codeBadRequest      = "bad_request"
	codeUnknownVerb     = "unknown_verb"
	codeWrongPassphrase = "wrong_passphrase"
	codeVaultLocked     = "vault_locked"
	codeDaemonFailed    = "daemon_failed"
	codeLocked          = "locked"
	codeDeadlinePassed  = "deadline_passed"
	codeAlreadyUnlocked = "already_unlocked"
	codeVaultFailed     = "vault_failed"
	codeRestorePending  = "restore_pending"
	codeInvalidValue    = "invalid_value"
	codeResealFailed    = "reseal_failed"
	codeWrongPIN        = "wrong_pin"
	codeErasing         = "erasing"
	codeNotErasing      = "not_erasing"
	codeNoLogs          = "no_logs"
	codeRedactFailed    = "redact_failed"
	codeWriteFailed     = "write_failed"
	codeBusy            = "busy"
)

const (
	reasonIdle         = "idle"
	reasonPinValidity  = "pin_validity"
	reasonPinAttempts  = "pin_attempts"
	reasonPanic        = "panic"
	reasonDaemonDied   = "daemon_died"
	reasonDaemonFailed = "daemon_failed"
	reasonPerson       = "person"
	reasonErase        = "erase"
)

type request struct {
	ID   string
	Verb string
	Args []jsonField
}

type jsonField struct {
	key []byte
	val []byte
}

var (
	errNoArg       = errors.New("argument missing")
	errNotString   = errors.New("value is not a JSON string")
	errBadEscape   = errors.New("bad escape in a JSON string")
	errNotObject   = errors.New("not a JSON object")
	errDuplicate   = errors.New("a key is there twice")
	errBadRequest  = errors.New("not a request")
	errOutOfBounds = errors.New("JSON ends early")
	errNotUTF8     = errors.New("not valid UTF-8")
)

func jsonErrOffset(err error) int64 {
	var se *json.SyntaxError
	if errors.As(err, &se) {
		return se.Offset
	}
	var te *json.UnmarshalTypeError
	if errors.As(err, &te) {
		return te.Offset
	}
	return -1
}

func parseRequest(line []byte) (request, error) {
	var discard struct{}
	if err := json.Unmarshal(line, &discard); err != nil {
		return request{}, err
	}
	fields, err := objectFields(line)
	if err != nil {
		return request{}, err
	}
	if err := checkUnique(fields); err != nil {
		return request{}, err
	}
	var req request
	if v, ok := field(fields, "id"); ok {
		id, err := textValue(v)
		if err != nil {
			return request{}, errBadRequest
		}
		req.ID = id
	}
	if v, ok := field(fields, "verb"); ok {
		if req.Verb, err = textValue(v); err != nil {
			return req, errBadRequest
		}
	}
	if v, ok := field(fields, "args"); ok && !bytes.Equal(v, []byte("null")) {
		if req.Args, err = objectFields(v); err != nil {
			return req, err
		}
		if err := checkUnique(req.Args); err != nil {
			return req, err
		}
	}
	return req, nil
}

func textValue(raw []byte) (string, error) {
	s, err := stringValue(raw)
	if err != nil {
		return "", err
	}
	if !utf8.ValidString(s) {
		return "", errNotUTF8
	}
	return s, nil
}

func fieldName(f jsonField) (string, error) {
	k, err := unescape(f.key)
	if err != nil {
		return "", err
	}
	return string(k), nil
}

func checkUnique(fields []jsonField) error {
	seen := make(map[string]bool, len(fields))
	for _, f := range fields {
		name, err := fieldName(f)
		if err != nil {
			return err
		}
		if seen[name] {
			return errDuplicate
		}
		seen[name] = true
	}
	return nil
}

func field(fields []jsonField, name string) ([]byte, bool) {
	for _, f := range fields {
		if n, err := fieldName(f); err == nil && n == name {
			return f.val, true
		}
	}
	return nil, false
}

func stringArg(args []jsonField, name string) (string, error) {
	v, ok := field(args, name)
	if !ok {
		return "", errNoArg
	}
	return textValue(v)
}

func stringValue(raw []byte) (string, error) {
	b, err := unquoteBytes(raw)
	if err != nil {
		return "", err
	}
	return string(b), nil
}

func secretArg(args []jsonField, name string) ([]byte, error) {
	v, ok := field(args, name)
	if !ok {
		return nil, errNoArg
	}
	return unquoteBytes(v)
}

func objectFields(b []byte) ([]jsonField, error) {
	i := skipSpace(b, 0)
	if i >= len(b) || b[i] != '{' {
		return nil, errNotObject
	}
	i = skipSpace(b, i+1)
	var out []jsonField
	if i < len(b) && b[i] == '}' {
		return out, nil
	}
	for {
		if i >= len(b) || b[i] != '"' {
			return nil, errNotObject
		}
		kEnd, err := stringEnd(b, i)
		if err != nil {
			return nil, err
		}
		key := b[i+1 : kEnd-1]
		i = skipSpace(b, kEnd)
		if i >= len(b) || b[i] != ':' {
			return nil, errNotObject
		}
		i = skipSpace(b, i+1)
		vEnd, err := valueEnd(b, i)
		if err != nil {
			return nil, err
		}
		out = append(out, jsonField{key: key, val: b[i:vEnd]})
		i = skipSpace(b, vEnd)
		if i >= len(b) {
			return nil, errOutOfBounds
		}
		switch b[i] {
		case ',':
			i = skipSpace(b, i+1)
		case '}':
			return out, nil
		default:
			return nil, errNotObject
		}
	}
}

func skipSpace(b []byte, i int) int {
	for i < len(b) && (b[i] == ' ' || b[i] == '\t' || b[i] == '\n' || b[i] == '\r') {
		i++
	}
	return i
}

func stringEnd(b []byte, i int) (int, error) {
	for j := i + 1; j < len(b); j++ {
		switch b[j] {
		case '\\':
			j++
		case '"':
			return j + 1, nil
		}
	}
	return 0, errOutOfBounds
}

func valueEnd(b []byte, i int) (int, error) {
	if i >= len(b) {
		return 0, errOutOfBounds
	}
	switch b[i] {
	case '"':
		return stringEnd(b, i)
	case '{', '[':
		depth := 0
		for j := i; j < len(b); j++ {
			switch b[j] {
			case '"':
				end, err := stringEnd(b, j)
				if err != nil {
					return 0, err
				}
				j = end - 1
			case '{', '[':
				depth++
			case '}', ']':
				depth--
				if depth == 0 {
					return j + 1, nil
				}
			}
		}
		return 0, errOutOfBounds
	}
	j := i
	for j < len(b) && !bytes.ContainsRune([]byte(",}] \t\r\n"), rune(b[j])) {
		j++
	}
	if j == i {
		return 0, errNotObject
	}
	return j, nil
}

func unquoteBytes(raw []byte) ([]byte, error) {
	raw = bytes.TrimSpace(raw)
	if len(raw) < 2 || raw[0] != '"' || raw[len(raw)-1] != '"' {
		return nil, errNotString
	}
	return unescape(raw[1 : len(raw)-1])
}

func unescape(in []byte) ([]byte, error) {
	out := make([]byte, 0, len(in))
	fail := func() ([]byte, error) {
		clear(out[:cap(out)])
		return nil, errBadEscape
	}
	for i := 0; i < len(in); i++ {
		c := in[i]
		if c != '\\' {
			out = append(out, c)
			continue
		}
		i++
		if i >= len(in) {
			return fail()
		}
		switch in[i] {
		case '"', '\\', '/':
			out = append(out, in[i])
		case 'b':
			out = append(out, '\b')
		case 'f':
			out = append(out, '\f')
		case 'n':
			out = append(out, '\n')
		case 'r':
			out = append(out, '\r')
		case 't':
			out = append(out, '\t')
		case 'u':
			r, ok := hex4(in[i+1:])
			if !ok {
				return fail()
			}
			i += 4
			if utf16.IsSurrogate(r) {

				if i+2 < len(in) && in[i+1] == '\\' && in[i+2] == 'u' {
					if r2, ok := hex4(in[i+3:]); ok {
						if d := utf16.DecodeRune(r, r2); d != utf8.RuneError {
							out = utf8.AppendRune(out, d)
							i += 6
							continue
						}
					}
				}
				r = utf8.RuneError
			}
			out = utf8.AppendRune(out, r)
		default:
			return fail()
		}
	}
	return out, nil
}

func hex4(b []byte) (rune, bool) {
	if len(b) < 4 {
		return 0, false
	}
	var r rune
	for _, c := range b[:4] {
		r <<= 4
		switch {
		case c >= '0' && c <= '9':
			r |= rune(c - '0')
		case c >= 'a' && c <= 'f':
			r |= rune(c - 'a' + 10)
		case c >= 'A' && c <= 'F':
			r |= rune(c - 'A' + 10)
		default:
			return 0, false
		}
	}
	return r, true
}

const maxLineBytes = 64 * 1024

var errLineTooLong = errors.New("request line too long")

type lineReader struct {
	r        io.Reader
	buf      []byte
	n        int
	skipping bool
	err      error
}

func newLineReader(r io.Reader) *lineReader {
	return &lineReader{r: r, buf: make([]byte, maxLineBytes)}
}

func (lr *lineReader) next() ([]byte, error) {
	for {
		if i := bytes.IndexByte(lr.buf[:lr.n], '\n'); i >= 0 {
			return lr.take(i)
		}
		if lr.err != nil {
			clear(lr.buf[:lr.n])
			lr.n = 0
			return nil, lr.err
		}
		if lr.n == len(lr.buf) {
			clear(lr.buf)
			lr.n = 0
			lr.skipping = true
		}
		m, err := lr.r.Read(lr.buf[lr.n:])
		lr.n += m
		lr.err = err
	}
}

func (lr *lineReader) take(i int) ([]byte, error) {
	skipping := lr.skipping
	lr.skipping = false
	var line []byte
	if !skipping {
		line = make([]byte, i)
		copy(line, lr.buf[:i])
	}
	rest := copy(lr.buf, lr.buf[i+1:lr.n])
	clear(lr.buf[rest:lr.n])
	lr.n = rest
	if skipping {
		return nil, errLineTooLong
	}
	if len(line) > 0 && line[len(line)-1] == '\r' {
		line[len(line)-1] = 0
		line = line[:len(line)-1]
	}
	return line, nil
}
