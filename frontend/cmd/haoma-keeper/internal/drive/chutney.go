package drive

import (
	"bufio"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"sort"
	"strings"
)

const TorrcMarker = "# written by a haoma-keeper driver from -chutney"

const TestingNetworkLogLine = "TestingTorNetwork is set"

func ChutneyTorrc(netDir string) (string, error) {
	entries, err := os.ReadDir(netDir)
	if err != nil {
		return "", fmt.Errorf("-chutney: %w", err)
	}
	var names []string
	for _, e := range entries {
		names = append(names, e.Name())
	}
	sort.Strings(names)

	var want []string
	wantFrom := ""
	for _, name := range names {
		path := filepath.Join(netDir, name, "torrc")
		st, err := os.Stat(path)
		if err != nil || !st.Mode().IsRegular() {
			continue
		}
		lines, client, err := chutneyClientLines(path)
		if err != nil {
			return "", fmt.Errorf("-chutney: %w", err)
		}
		if !client {
			continue
		}
		if wantFrom == "" {
			want, wantFrom = lines, path
			continue
		}
		if !slices.Equal(lines, want) {
			return "", fmt.Errorf("-chutney: %s and %s give different network lines; configure the network again", wantFrom, path)
		}
	}
	if wantFrom == "" {
		return "", fmt.Errorf("-chutney: no client or onion service torrc under %s (want the Chutney nodes dir, e.g. tmp/chutney-net/nodes)", netDir)
	}
	auths, testing := 0, false
	for _, l := range want {
		key := strings.ToLower(torrcKey(l))
		switch {
		case key == "dirauthority":
			auths++
		case key == "testingtornetwork" && strings.TrimSpace(l[len(key):]) == "1":
			testing = true
		}
	}
	if auths == 0 {
		return "", fmt.Errorf("-chutney: %s has no DirAuthority line", wantFrom)
	}
	if !testing {
		return "", fmt.Errorf("-chutney: %s does not set TestingTorNetwork 1", wantFrom)
	}

	var b strings.Builder
	fmt.Fprintf(&b, "%s from %s; do not edit\n", TorrcMarker, wantFrom)
	for _, l := range want {
		b.WriteString(l + "\n")
	}
	b.WriteString("UseDefaultFallbackDirs 0\n")
	return b.String(), nil
}

func chutneyClientLines(path string) (lines []string, client bool, err error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, false, err
	}
	defer f.Close()
	client = true
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		l := strings.TrimSpace(sc.Text())
		if l == "" || strings.HasPrefix(l, "#") {
			continue
		}
		key := strings.ToLower(torrcKey(l))
		switch {
		case key == "orport" || key == "authoritativedirectory":
			client = false
		case key == "dirauthority" || strings.HasPrefix(key, "testing"):
			lines = append(lines, l)
		}
	}
	if err := sc.Err(); err != nil {
		return nil, false, fmt.Errorf("%s: %w", path, err)
	}
	return lines, client, nil
}

func torrcKey(line string) string {
	if i := strings.IndexAny(line, " \t"); i >= 0 {
		return line[:i]
	}
	return line
}
