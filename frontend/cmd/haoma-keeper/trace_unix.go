//go:build debugtrace && !windows

package main

import (
	"fmt"
	"log/syslog"
	"os"
)

func traceSelfDestruct(cfgEmpty bool, logState string) {
	w, err := syslog.New(syslog.LOG_NOTICE|syslog.LOG_USER, "haoma-keeper")
	if err != nil {
		fmt.Fprintln(os.Stderr, "haoma-keeper: debug trace: no system log:", err)
		return
	}
	defer func() { _ = w.Close() }()
	if err := w.Notice(fmt.Sprintf("self-destruct cfg_empty=%t log=%s", cfgEmpty, logState)); err != nil {
		fmt.Fprintln(os.Stderr, "haoma-keeper: debug trace: the system log refused the line:", err)
	}
}
