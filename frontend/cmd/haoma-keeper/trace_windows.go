//go:build debugtrace && windows

package main

import (
	"fmt"
	"syscall"
	"unsafe"
)

func traceSelfDestruct(cfgEmpty bool, logState string) {
	line, err := syscall.UTF16PtrFromString(fmt.Sprintf("haoma-keeper: self-destruct cfg_empty=%t log=%s", cfgEmpty, logState))
	if err != nil {
		return
	}
	proc := syscall.NewLazyDLL("kernel32.dll").NewProc("OutputDebugStringW")
	_, _, _ = proc.Call(uintptr(unsafe.Pointer(line)))
}
