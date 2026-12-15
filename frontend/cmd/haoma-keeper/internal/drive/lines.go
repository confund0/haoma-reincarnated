package drive

import (
	"fmt"
	"strings"
)

func StepLine(n int, name string, ok bool, detail string) string {
	verdict := "PASS"
	if !ok {
		verdict = "FAIL"
	}
	detail = strings.ReplaceAll(strings.TrimSpace(detail), "\n", " ")
	if detail == "" {
		return fmt.Sprintf("STEP %d %s %s", n, name, verdict)
	}
	return fmt.Sprintf("STEP %d %s %s %s", n, name, verdict, detail)
}

func ResultLine(failedStep int) string {
	if failedStep == 0 {
		return "RESULT PASS"
	}
	return fmt.Sprintf("RESULT FAIL step %d", failedStep)
}
