package drive

import (
	"encoding/json"
	"fmt"
)

var maskedArgs = []string{"passphrase", "pin"}

func MaskLine(line string) string {
	var m map[string]json.RawMessage
	if err := json.Unmarshal([]byte(line), &m); err != nil {
		return "<not JSON>"
	}
	rawArgs, ok := m["args"]
	if !ok {
		return line
	}
	var args map[string]json.RawMessage
	if err := json.Unmarshal(rawArgs, &args); err != nil {
		return line
	}
	changed := false
	for _, k := range maskedArgs {
		if _, ok := args[k]; ok {
			args[k] = json.RawMessage(`"***"`)
			changed = true
		}
	}
	if !changed {
		return line
	}
	b, err := json.Marshal(args)
	if err != nil {
		return "<not JSON>"
	}
	m["args"] = b
	out, err := json.Marshal(m)
	if err != nil {
		return "<not JSON>"
	}
	return string(out)
}

type Line map[string]any

func ParseLine(s string) (Line, error) {
	var l Line
	if err := json.Unmarshal([]byte(s), &l); err != nil {
		return nil, fmt.Errorf("not JSON: %q", s)
	}
	return l, nil
}

func MatchEvent(l Line, name string, fields map[string]any) error {
	if l["event"] != name {
		return fmt.Errorf("want event %s, got %s", name, l.Short())
	}
	for k, want := range fields {
		if l[k] != want {
			return fmt.Errorf("event %s: %s = %v, want %v (%s)", name, k, l[k], want, l.Short())
		}
	}
	return nil
}

func MatchReply(l Line, id string) error {
	if l["id"] != id {
		return fmt.Errorf("want the reply to %s, got %s", id, l.Short())
	}
	if l["ok"] != true {
		return fmt.Errorf("reply to %s refused: code %v (%s)", id, l["code"], l.Short())
	}
	return nil
}

func (l Line) Short() string {
	b, _ := json.Marshal(l)
	s := string(b)
	if len(s) > 300 {
		s = s[:300] + "…"
	}
	return s
}
