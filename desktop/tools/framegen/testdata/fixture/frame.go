package fixture

type FrameType string

const (
	FrameHello FrameType = "hello" //haoma:dir to-server

	FrameWelcome FrameType = "welcome" //haoma:dir to-client

	FramePing FrameType = "ping" //haoma:dir both
	FramePong FrameType = "pong" //haoma:dir both

	FrameSync FrameType = "sync" //haoma:dir to-server

	FramePush FrameType = "push" //haoma:dir to-client

	FrameBackendStatus FrameType = "backend_status" //haoma:dir to-client
)

const ProtocolVersion = 7
