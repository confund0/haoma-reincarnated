package drive

import (
	"fmt"
	"os"
	"path/filepath"
)

func WriteFreshConfig(cfgDir, chutneyDir string) (torrcPath string, err error) {
	if _, err := os.Stat(cfgDir); err == nil {
		return "", fmt.Errorf("%s exists; use a new run dir", cfgDir)
	}
	body, err := ChutneyTorrc(chutneyDir)
	if err != nil {
		return "", err
	}
	torDir := filepath.Join(cfgDir, "tor")
	if err := os.MkdirAll(torDir, 0o700); err != nil {
		return "", err
	}
	if err := os.Chmod(cfgDir, 0o700); err != nil {
		return "", err
	}
	torrcPath = filepath.Join(torDir, "torrc.local")
	if err := os.WriteFile(torrcPath, []byte(body), 0o600); err != nil {
		return "", err
	}
	return torrcPath, nil
}
