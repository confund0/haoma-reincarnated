package main

import (
	"bufio"
	"bytes"
	"context"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"

	"haoma-frontend/cmd/haoma-keeper/internal/drive"
	"haoma-frontend/internal/destroypin"
)

const wordsInAnInvite = 7

type askPipes struct {
	asksR, asksW, answersR, answersW *os.File
	cancel                           context.CancelFunc
	done                             chan struct{}
}

func openAskPipes() (*askPipes, error) {
	asksR, asksW, err := os.Pipe()
	if err != nil {
		return nil, err
	}
	answersR, answersW, err := os.Pipe()
	if err != nil {
		asksR.Close()
		asksW.Close()
		return nil, err
	}
	return &askPipes{asksR: asksR, asksW: asksW, answersR: answersR, answersW: answersW}, nil
}

func (p *askPipes) childEnds() []*os.File { return []*os.File{p.asksW, p.answersR} }

func (p *askPipes) serve(ctx context.Context, log func(dir, line string), handle askHandler) {
	var serveCtx context.Context
	serveCtx, p.cancel = context.WithCancel(ctx)
	p.done = make(chan struct{})
	go func() {
		defer close(p.done)
		serveAsks(serveCtx, p.asksR, p.answersW, log, handle)
	}()
}

func (p *askPipes) stop() {
	if p.cancel != nil {
		p.cancel()
	}
	p.asksR.Close()
	if p.done != nil {
		<-p.done
	}
	p.answersW.Close()
	p.asksW.Close()
	p.answersR.Close()
}

type askHandler func(ctx context.Context, verb, rest string) string

func serveAsks(ctx context.Context, asks io.Reader, answers io.Writer, log func(dir, line string), handle askHandler) {
	sc := bufio.NewScanner(asks)
	sc.Buffer(make([]byte, 4096), 64*1024)
	for sc.Scan() {
		line := sc.Text()
		log("<", line)
		verb, rest := splitAsk(line)
		var answer string
		if verb == "" {
			answer = "fail " + line + " bad ask"
		} else {
			answer = handle(ctx, verb, rest)
		}
		log(">", answer)
		if _, err := io.WriteString(answers, answer+"\n"); err != nil {
			return
		}
	}
}

func splitAsk(line string) (verb, rest string) {
	line = strings.TrimSpace(line)
	if line == "" {
		return "", ""
	}
	i := strings.IndexByte(line, ' ')
	if i < 0 {
		return line, ""
	}
	return line[:i], strings.TrimSpace(line[i+1:])
}

func (d *driver) logPeerAsk(_, line string) {
	masked := maskAsk(line)
	if d.peer != nil && d.peer.wire != nil {
		d.peer.wire.Write("test", "<", masked)
	}
	if verb, _ := splitAsk(line); verb == "link" && d.sib != nil && d.sib.wire != nil {
		d.sib.wire.Write("test", "<", masked)
	}
}

func maskAsk(line string) string {
	switch verb, rest := splitAsk(line); verb {
	case "join":
		return "join <words>"
	case "link":
		return "link <pins> <words>"
	case "gotfile":

		return "gotfile <caption>"
	case "gotedit":

		if msgID, text, _ := strings.Cut(strings.TrimSpace(rest), " "); strings.TrimSpace(text) != "" {
			return "gotedit " + msgID + " <text>"
		}
	}
	return line
}

func (d *driver) handlePeerAsk(ctx context.Context, verb, rest string) string {
	switch verb {
	case "join":
		return d.askJoin(ctx, rest)
	case "send":
		return d.askSend(ctx, rest)
	case "read":
		return d.askRead(ctx, rest)
	case "got":
		return d.askGot(ctx, rest)
	case "gotreply":
		return d.askGotReply(ctx, rest)
	case "gotedit":
		return d.askGotEdit(ctx, rest)
	case "gotdelete":
		return d.askGotDelete(ctx, rest)
	case "gotreaction":
		return d.askGotReaction(ctx, rest)
	case "link":
		return d.askLink(ctx, rest)
	case "send-file":
		return d.askSendFile(ctx, rest)
	case "send-image":
		return d.askSendImage(ctx, rest)
	case "got-file":
		return d.askGotFile(ctx, rest)
	case "ringing":
		return d.askRinging(ctx, rest)
	case "decline":
		return d.askDecline(ctx, rest)
	case "answer":
		return d.askAnswer(ctx, rest)
	case "ended":
		return d.askEnded(ctx, rest)
	default:
		return fmt.Sprintf("fail %s unknown ask", verb)
	}
}

func (d *driver) askJoin(ctx context.Context, rest string) string {
	words := strings.Fields(rest)
	if len(words) != wordsInAnInvite {
		return "fail join bad ask"
	}
	peerSeesApp, err := drive.Join(ctx, d.peer.hub, words)
	if err != nil {
		return fmt.Sprintf("fail join %s", err)
	}
	d.peerSeesApp = peerSeesApp
	return "joined " + peerSeesApp
}

func (d *driver) askLink(ctx context.Context, rest string) string {
	fields := strings.Fields(rest)
	if len(fields) != 2+wordsInAnInvite {
		return "fail link bad ask"
	}
	appPin, sibPin, words := fields[0], fields[1], fields[2:]
	if destroypin.ValidatePIN(appPin) != nil || destroypin.ValidatePIN(sibPin) != nil {
		return "fail link bad pin"
	}
	if d.sib == nil || d.sib.hub == nil {
		return "fail link the sibling is not up"
	}
	sibSeesApp, err := drive.LinkJoin(ctx, d.sib.hub, words, sibPin, appPin)
	if err != nil {
		return fmt.Sprintf("fail link %s", err)
	}
	return "linked " + sibSeesApp
}

func (d *driver) askSend(ctx context.Context, rest string) string {
	n, err := strconv.Atoi(strings.TrimSpace(rest))
	if err != nil || n <= 0 {
		return "fail send bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail send not paired"
	}
	msgID, err := sendToApp(ctx, d.peer.hub, d.peerSeesApp, n)
	if err != nil {
		return fmt.Sprintf("fail send %s", err)
	}
	return "sent " + msgID
}

func (d *driver) askRinging(ctx context.Context, rest string) string {
	callID := strings.TrimSpace(rest)
	if callID == "" {
		return "fail ringing bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail ringing not paired"
	}
	if err := drive.AwaitRinging(ctx, d.peer.hub, callID); err != nil {
		return fmt.Sprintf("fail ringing %s", err)
	}
	return "ringing " + callID
}

func (d *driver) askDecline(ctx context.Context, rest string) string {
	callID := strings.TrimSpace(rest)
	if callID == "" {
		return "fail decline bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail decline not paired"
	}
	if err := drive.Decline(ctx, d.peer.hub, callID); err != nil {
		return fmt.Sprintf("fail decline %s", err)
	}
	return "declined " + callID
}

func (d *driver) askAnswer(ctx context.Context, rest string) string {
	callID := strings.TrimSpace(rest)
	if callID == "" {
		return "fail answer bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail answer not paired"
	}
	if err := drive.Answer(ctx, d.peer.hub, callID); err != nil {
		return fmt.Sprintf("fail answer %s", err)
	}
	return "answered " + callID
}

func (d *driver) askEnded(ctx context.Context, rest string) string {
	callID := strings.TrimSpace(rest)
	if callID == "" {
		return "fail ended bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail ended not paired"
	}
	if err := drive.AwaitEnded(ctx, d.peer.hub, callID); err != nil {
		return fmt.Sprintf("fail ended %s", err)
	}
	return "ended " + callID
}

func (d *driver) askRead(ctx context.Context, rest string) string {
	msgID := strings.TrimSpace(rest)
	if msgID == "" {
		return "fail read bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail read not paired"
	}
	if err := drive.AwaitRead(ctx, d.peer.hub, msgID); err != nil {
		return fmt.Sprintf("fail read %s", err)
	}
	return "read " + msgID
}

func (d *driver) askGot(ctx context.Context, rest string) string {
	msgID := strings.TrimSpace(rest)
	if msgID == "" {
		return "fail got bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail got not paired"
	}
	if err := drive.AwaitInbound(ctx, d.peer.hub, msgID); err != nil {
		return fmt.Sprintf("fail got %s", err)
	}
	return "got " + msgID
}

func (d *driver) askGotReply(ctx context.Context, rest string) string {
	ids := strings.Fields(rest)
	if len(ids) != 2 {
		return "fail gotreply bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail gotreply not paired"
	}
	if err := drive.AwaitReply(ctx, d.peer.hub, ids[0], ids[1]); err != nil {
		return fmt.Sprintf("fail gotreply %s", err)
	}
	return "gotreply " + ids[0]
}

func (d *driver) askGotEdit(ctx context.Context, rest string) string {
	msgID, text, _ := strings.Cut(strings.TrimSpace(rest), " ")
	text = strings.TrimSpace(text)
	if msgID == "" || text == "" {
		return "fail gotedit bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail gotedit not paired"
	}
	if err := drive.AwaitEdit(ctx, d.peer.hub, msgID, text); err != nil {
		return fmt.Sprintf("fail gotedit %s", err)
	}
	return "gotedit " + msgID
}

func (d *driver) askGotDelete(ctx context.Context, rest string) string {
	ids := strings.Fields(rest)
	if len(ids) != 1 {
		return "fail gotdelete bad ask"
	}
	msgID := ids[0]
	if d.peerSeesApp == "" {
		return "fail gotdelete not paired"
	}
	if err := drive.AwaitDelete(ctx, d.peer.hub, msgID); err != nil {
		return fmt.Sprintf("fail gotdelete %s", err)
	}
	return "gotdelete " + msgID
}

func (d *driver) askGotReaction(ctx context.Context, rest string) string {
	fields := strings.Fields(rest)
	if len(fields) != 3 {
		return "fail gotreaction bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail gotreaction not paired"
	}
	if err := drive.AwaitReaction(ctx, d.peer.hub, fields[0], fields[1], fields[2]); err != nil {
		return fmt.Sprintf("fail gotreaction %s", err)
	}
	return "gotreaction " + fields[0]
}

func (d *driver) askGotFile(ctx context.Context, rest string) string {
	ids := strings.Fields(rest)
	if len(ids) != 1 {
		return "fail got-file bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail got-file not paired"
	}
	caption, err := drive.AwaitFile(ctx, d.peer.hub, ids[0])
	if err != nil {
		return fmt.Sprintf("fail got-file %s", err)
	}
	return "gotfile " + caption
}

const (
	e2eFileName    = "e2e-note.txt"
	e2eFileLine    = "haoma e2e file 0123456789\n"
	e2eFileRepeats = 160
)

const (
	e2eImageName   = "e2e-image.png"
	e2eImageWidth  = 64
	e2eImageHeight = 48
)

func e2eImagePNG() ([]byte, error) {
	img := image.NewRGBA(image.Rect(0, 0, e2eImageWidth, e2eImageHeight))
	bands := []color.RGBA{{200, 40, 40, 255}, {40, 160, 60, 255}, {40, 80, 200, 255}, {230, 200, 50, 255}}
	for y := range e2eImageHeight {
		for x := range e2eImageWidth {
			img.SetRGBA(x, y, bands[x*len(bands)/e2eImageWidth])
		}
	}
	var buf bytes.Buffer
	if err := png.Encode(&buf, img); err != nil {
		return nil, err
	}
	return buf.Bytes(), nil
}

func (d *driver) askSendFile(ctx context.Context, rest string) string {
	return d.sendKnownFile(ctx, "send-file", rest, e2eFileName, []byte(strings.Repeat(e2eFileLine, e2eFileRepeats)))
}

func (d *driver) askSendImage(ctx context.Context, rest string) string {
	data, err := e2eImagePNG()
	if err != nil {
		return "fail send-image encode"
	}
	return d.sendKnownFile(ctx, "send-image", rest, e2eImageName, data)
}

func (d *driver) sendKnownFile(ctx context.Context, verb, rest, name string, data []byte) string {
	if strings.TrimSpace(rest) != "" {
		return "fail " + verb + " bad ask"
	}
	if d.peerSeesApp == "" {
		return "fail " + verb + " not paired"
	}
	path := filepath.Join(d.peer.dir, name)
	if err := os.WriteFile(path, data, 0o600); err != nil {
		return "fail " + verb + " write"
	}
	msgID, err := drive.SendFile(ctx, d.peer.hub, d.peerSeesApp, path)
	if err != nil {
		return fmt.Sprintf("fail %s %s", verb, err)
	}
	return "sentfile " + msgID
}

func sendToApp(ctx context.Context, peerHub *drive.Hub, toPeerID string, n int) (string, error) {
	return drive.SendText(ctx, peerHub, toPeerID, fmt.Sprintf("peer text %d", n))
}
