package main

import (
	"fmt"
	"strings"
)

func buildTestEnv(base []string, runDir, torBin, xdgConfig, xdgData, xdgState, peerFDs string) []string {
	env := make([]string, 0, len(base)+7)
	for _, kv := range base {
		key := kv
		if i := strings.IndexByte(kv, '='); i >= 0 {
			key = kv[:i]
		}
		if strings.HasPrefix(key, "XDG_") || key == "QT_QPA_PLATFORM" {
			continue
		}
		env = append(env, kv)
	}
	env = append(env,
		"QT_QPA_PLATFORM=offscreen",
		"XDG_CONFIG_HOME="+xdgConfig,
		"XDG_DATA_HOME="+xdgData,
		"XDG_STATE_HOME="+xdgState,
		"HAOMA_E2E_RUN_DIR="+runDir,
		"HAOMA_E2E_TOR_BIN="+torBin,
	)
	if peerFDs != "" {
		env = append(env, "HAOMA_E2E_PEER_FDS="+peerFDs)
	}
	return env
}

func parseTestResult(output string, exitCode int) (ok bool, detail string) {
	totals := firstLineWithPrefix(output, "Totals:")
	if exitCode == 0 && totals != "" {
		return true, totals
	}
	reason := firstLineWithPrefix(output, "FAIL!")
	if reason == "" {
		reason = "no Totals line"
	}
	return false, fmt.Sprintf("exit %d: %s", exitCode, reason)
}

func firstLineWithPrefix(text, prefix string) string {
	for _, line := range strings.Split(text, "\n") {
		line = strings.TrimSpace(line)
		if strings.HasPrefix(line, prefix) {
			return line
		}
	}
	return ""
}
