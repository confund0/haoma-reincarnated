# desktop/top.mk — the desktop client's targets that need the whole tree.
# Run from the repository root: make -f desktop/top.mk <target>.
# It includes the top Makefile and adds only the notes parts.

include Makefile

.PHONY: rig-notes keeperdrive notes-release _notes-release

# The shipping haoma-notes and haoma-keeper into BINS, beside
# linux-release's binaries. No LUMOS_DIR in a fresh copy: lumos comes
# from its pinned release.
notes-release: ## the release build of haoma-notes and haoma-keeper into BINS
	@$(QUIET) $(MAKE) --no-print-directory -f desktop/top.mk _notes-release

_notes-release:
	mkdir -p $(BINS)
	cd frontend && go build $(GO_BUILD_FLAGS) -o $(BINS)/haoma-keeper ./cmd/haoma-keeper
	$(MAKE) -C desktop build BUILD_TARGET=haoma-notes VERSION=$(VERSION)
	cp desktop/build/release/haoma-notes $(BINS)/haoma-notes

# One run dir per run, named by its UTC start time. Absolute: Qt ignores
# a relative XDG path, and the drivers run from frontend/.
RUN_STAMP := $(shell date -u +%Y%m%dT%H%M%SZ)
RIG_NOTES_DIR := $(ROOT)/tmp/rig-notes/$(RUN_STAMP)
KEEPERDRIVE_DIR := $(ROOT)/tmp/keeperdrive/$(RUN_STAMP)
E2E_TEST_BIN := $(ROOT)/desktop/build/gcc-dev/haoma_desktop_e2e_test
NOTES_CHUTNEY = $(if $(RIG_CHUTNEY),$(abspath $(RIG_CHUTNEY)))

# The five binaries a driver run needs, into $(1); haoma-logs is the
# redactor export_logs runs beside the keeper. Not `linux`: its
# streams build writes to tmp/bins whatever BINS says. GOMAXPROCS=8 holds
# go build to the 8 cores of desktop/Makefile's caps (its -p follows it).
# The keeper is a debug build: debugtrace sends its self-destruct line to
# the system log.
define notes-run-bins
	mkdir -p $(1)
	cd frontend && GOMAXPROCS=8 go build $(GO_BUILD_FLAGS) -tags debugtrace -o $(1)/haoma-keeper ./cmd/haoma-keeper
	cd frontend && GOMAXPROCS=8 go build $(GO_BUILD_FLAGS) -o $(1)/haoma        ./cmd/haoma
	cd frontend && GOMAXPROCS=8 go build $(GO_BUILD_FLAGS) -o $(1)/haoma-vault  ./cmd/haoma-vault
	cd frontend && GOMAXPROCS=8 go build $(GO_BUILD_FLAGS) -o $(1)/haoma-logs   ./cmd/haoma-logs
	cd backend  && GOMAXPROCS=8 go build $(GO_BUILD_FLAGS) -o $(1)/haomad       ./cmd/haomad
endef

define notes-need-chutney
	@if [ -z '$(NOTES_CHUTNEY)' ]; then echo "$(1): set CHUTNEY=<nodes dir> on the command line"; exit 1; fi
endef

# The call cases need haoma-mic and haoma-spk, which haoma takes from its
# own dir: the rig's fake streamers, since the real ones need PipeWire.
rig-notes: ## the desktop end to end test on Chutney (CHUTNEY, F)
	$(call notes-need-chutney,rig-notes)
	$(call notes-run-bins,$(RIG_NOTES_DIR)/bin)
	cd frontend && GOMAXPROCS=8 go build $(GO_BUILD_FLAGS) -o $(RIG_NOTES_DIR)/bin/haoma-mic ./cmd/haoma-rig/fakestreamer
	cp $(RIG_NOTES_DIR)/bin/haoma-mic $(RIG_NOTES_DIR)/bin/haoma-spk
	$(MAKE) -C desktop e2e-build
	cd frontend && go run ./cmd/haoma-keeper/desktopdrive -run-dir '$(RIG_NOTES_DIR)' -chutney '$(NOTES_CHUTNEY)' -test-bin '$(E2E_TEST_BIN)'$(if $(F), -function '$(F)')

keeperdrive: ## walk haoma-keeper through its steps on Chutney (CHUTNEY)
	$(call notes-need-chutney,keeperdrive)
	$(call notes-run-bins,$(KEEPERDRIVE_DIR)/bin)
	cd frontend && go run ./cmd/haoma-keeper/keeperdrive -run-dir '$(KEEPERDRIVE_DIR)' -chutney '$(NOTES_CHUTNEY)'
