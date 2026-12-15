package drive

import (
	"context"
	"crypto/tls"
	"crypto/x509"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"os"
	"path/filepath"

	"github.com/coder/websocket"

	"haoma-frontend/internal/ipc"
	"haoma-frontend/internal/supervisor"
)

func HaomadRunning(cfgDir string) (int, bool, error) {
	d, err := supervisor.FindRunning("haomad", filepath.Join(cfgDir, "haomad.runtime.json"))
	if err != nil {
		return 0, false, err
	}
	if d == nil {
		return 0, false, nil
	}
	return d.PID, true, nil
}

type Reach struct {
	Addr, Cert, Token string
}

func ReachOf(l Line) (Reach, error) {
	r := Reach{}
	var ok1, ok2, ok3 bool
	r.Addr, ok1 = l["api_addr"].(string)
	r.Cert, ok2 = l["cert_path"].(string)
	r.Token, ok3 = l["token_path"].(string)
	if !ok1 || !ok2 || !ok3 || r.Addr == "" {
		return Reach{}, fmt.Errorf("no api_addr, cert_path or token_path in %s", l.Short())
	}
	return r, nil
}

func DialHaoma(ctx context.Context, r Reach) (int, error) {
	certPEM, err := os.ReadFile(r.Cert)
	if err != nil {
		return 0, fmt.Errorf("read the certificate: %w", err)
	}
	pool := x509.NewCertPool()
	if !pool.AppendCertsFromPEM(certPEM) {
		return 0, errors.New("the certificate file holds no certificate")
	}
	token, err := ipc.ReadSensitive(r.Token)
	if err != nil {
		return 0, fmt.Errorf("read the token: %w", err)
	}
	hdr := http.Header{}
	hdr.Set("Authorization", "Bearer "+token)
	conn, _, err := websocket.Dial(ctx, "wss://"+r.Addr+"/ws", &websocket.DialOptions{
		HTTPClient: &http.Client{Transport: &http.Transport{TLSClientConfig: &tls.Config{
			RootCAs: pool, ServerName: "localhost", MinVersion: tls.VersionTLS13,
		}}},
		HTTPHeader: hdr,
	})
	if err != nil {
		return 0, fmt.Errorf("dial: %w", err)
	}
	defer conn.Close(websocket.StatusNormalClosure, "")
	hello, err := ipc.NewFrame(ipc.FrameHello, "keeperdrive-hello", ipc.HelloPayload{ClientName: "keeperdrive"})
	if err != nil {
		return 0, err
	}
	b, err := ipc.Encode(hello)
	if err != nil {
		return 0, err
	}
	if err := conn.Write(ctx, websocket.MessageText, b); err != nil {
		return 0, fmt.Errorf("send hello: %w", err)
	}
	_, data, err := conn.Read(ctx)
	if err != nil {
		return 0, fmt.Errorf("read welcome: %w", err)
	}
	f, err := ipc.Decode(data)
	if err != nil {
		return 0, err
	}
	if f.Type != ipc.FrameWelcome {
		return 0, fmt.Errorf("got %s, want %s", f.Type, ipc.FrameWelcome)
	}
	var w ipc.WelcomePayload
	if err := json.Unmarshal(f.Payload, &w); err != nil {
		return 0, fmt.Errorf("welcome payload: %w", err)
	}
	return w.ProtocolVersion, nil
}
