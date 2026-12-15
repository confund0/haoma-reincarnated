package main

import (
	"strings"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
)

func torLogReady(sinceStart string) (testing, bootstrapped bool) {
	return strings.Contains(sinceStart, drive.TestingNetworkLogLine),
		strings.Contains(sinceStart, "Bootstrapped 100%")
}

func healthCheckRan(keeperLog string) bool {
	for _, l := range strings.Split(keeperLog, "\n") {
		if strings.Contains(l, healthCheckLogLine) && !strings.Contains(l, "status=401") {
			return true
		}
	}
	return false
}
