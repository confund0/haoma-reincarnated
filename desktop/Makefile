# desktop/Makefile — the repeatable commands for the desktop client.
# Run `make help` for the list.
#
# The core builds in three CMake build directories, one per
# purpose: build/release (hardening only, no sanitizer), build/gcc-dev
# and build/clang-dev (hardening plus UBSan, one per compiler — see
# CMakeLists.txt for why both need checking separately). None of these
# names is "build/generated"; that one holds only the framegen header
# and is shared by every build dir through its include path.

GENERATED_DIR := build/generated
WIRE_HEADER := $(GENERATED_DIR)/haoma_wire_frames.h
FRAME_GO := ../frontend/internal/ipc/frame.go

RELEASE_DIR := build/release
GCC_DEV_DIR := build/gcc-dev
CLANG_DEV_DIR := build/clang-dev
# events-map-names only: the events map's static_asserts off, so the test
# builds with a bad table and names what fails.
MAP_NAMES_DIR := build/map-names
# ASan (Debian only; see the `asan` target below).
ASAN_DIR := build/asan
# Every C++ source is tidied; a new file needs no change here. A
# platform file of another OS (*_windows.cpp, *_macos.cpp, *_other.cpp)
# is not built here: the build of its own OS checks it.
TIDY_SOURCES = $(shell find src test -name '*.cpp' ! -name '*_windows.cpp' ! -name '*_macos.cpp' \
	! -name '*_other.cpp' | sort)
# The test executables check-mem runs: every one ctest knows from
# CMakeLists.txt, so a new test needs no change here.
TEST_BINARIES_SH = ctest --test-dir $(GCC_DEV_DIR) -N | grep -oE 'haoma_desktop_[a-z0-9_]+_test' | sort -u
# The script hook's driver and its scenarios; check-mem runs each
# scenario through it.
DRIVER := haoma-desktop-drive
SCENARIOS = $(sort $(wildcard test/scenarios/*.scenario))
# check-mem writes one log per run here.
MEM_LOG_DIR := build/check-mem
# The load caps: at most 8 cores and about 16 GiB at once. A compiler of
# this tree peaks at about 1 GiB (the window tests; the mean is 0.6 GiB),
# so one build runs at most BUILD_JOBS of them, and every cmake --build
# names it: a bare --parallel, or none, means one per core. Two builds
# never run at once.
BUILD_JOBS ?= 8
# How many valgrind runs check-mem starts at once (tools/memrun).
MEM_JOBS ?= 6
# The gate's share of the 8 cores while its tests, tidy and Go tests
# run beside them (see gate).
GATE_MEM_JOBS ?= 4
GATE_TIDY_JOBS ?= 2
# Test binaries check-mem splits into parts that run at once, as
# <binary>:<parts>. Under valgrind the window test alone takes about
# half of the run.
MEM_SPLIT := haoma_desktop_window_test:4

# The clang and clang-tidy names. Alpine and Debian 13 both have the
# plain names; a system with only `clang++-19` sets them on the command
# line.
CLANGXX ?= clang++
CLANG_TIDY ?= clang-tidy
# How many clang-tidy runs at once (make tidy TIDY_JOBS=8).
TIDY_JOBS ?= 6
# The stamp of the last tidy that passed (tidy or tidy-changed). Its
# mtime is the start of that run; its text is the versions that change
# every result. tidy-changed tidies every source when the text differs.
TIDY_STAMP = $(CLANG_DEV_DIR)/tidy.stamp
TIDY_VERSIONS_SH = { $(CLANG_TIDY) --version; pkg-config --modversion Qt6Core; sha256sum .clang-tidy; } 2>&1
TIDY_SOURCES_ABS = $(addprefix $(CURDIR)/,$(TIDY_SOURCES))
# check-mem on both builds writes this stamp; gate runs check-mem on the
# clang build only while the versions in it hold.
MEM_STAMP = $(MEM_LOG_DIR)/full.stamp
MEM_VERSIONS_SH = { g++ -dumpfullversion; $(CLANGXX) --version; pkg-config --modversion Qt6Core; valgrind --version; } 2>&1
MEM_ALL_DIRS = $(GCC_DEV_DIR) $(CLANG_DEV_DIR)
MEM_DIRS ?= $(MEM_ALL_DIRS)
# gate writes one log per job here.
GATE_LOG_DIR := build/gate
# What `haoma-notes --version` prints: the top Makefile's VERSION, the
# string the Go binaries get as main.version. Set at configure, so
# `quick` keeps the one of the last build or build-dev.
VERSION ?= $(shell git describe --tags --dirty --always 2>/dev/null || echo dev)

# This machine's values (LUMOS_DIR, the lumos checkout) live in
# desktop/local.mk, which git ignores.
-include local.mk
LUMOS_DIR ?=

.PHONY: help framegen framegen-test keeper-test framegen-check \
	build build-dev test test-run test-one quick quick-all e2e-build screens hand tidy tidy-changed tidyselect-test \
	check check-no-tidy check-mem mem-run gate gate-test gate-tidy gate-mem gate-go gate-release size-check \
	release-check events-map-names asan box-info box-gdb box-lumos

help:
	@echo "Targets:"
	@echo "  framegen          write $(WIRE_HEADER) from frame.go"
	@echo "  framegen-test     run framegen's own Go tests"
	@echo "  keeper-test       quiet go vet + go test of frontend/cmd/haoma-keeper and its drivers"
	@echo "  framegen-check    generate the header, then compile the C++ check against it"
	@echo "  build             release build of the core (hardening, no sanitizer, no script hook); BUILD_TARGET=<target> builds only that"
	@echo "  build-dev         development build of the core and the script hook, UBSan, with g++ and clang++"
	@echo "  test              run ctest on both development builds (tests and scenarios)"
	@echo "  test-one          build and run one test binary, g++ only: T=<binary> [F=<function>] [V=1]"
	@echo "  quick             quiet g++ build (errors only); T=<binary> [F=<function>] also runs that test (FAIL lines only)"
	@echo "  quick-all         quick, then ctest on the g++ build, summary only"
	@echo "  e2e-build         quiet g++ build of the end to end test binary only (run by rig-notes in top.mk)"
	@echo "  screens           g++ build of the screenshot binary, then the messenger with stub rows per theme into $(SHOTS_DIR)"
	@echo "  tidy              run clang-tidy over the core and test sources"
	@echo "  tidy-changed      quiet clang-tidy over the sources that changed, or read a changed file, since the last tidy that passed"
	@echo "  tidyselect-test   run tidyselect's own Go tests (tidy-changed's source picker)"
	@echo "  release-check     build, then fail if nm finds a haoma::desktop::dev symbol in the release outputs"
	@echo "  gate              the gate before a commit: size-check, build-dev, then test, tidy-changed, check-mem, the Go tests and release-check at once"
	@echo "  size-check        one line naming each source over $(SIZE_SOURCE_MAX) lines and each test header over $(SIZE_TEST_HEADER_MAX); never fails"
	@echo "  check             build-dev + test + tidy + framegen-test + tidyselect-test + keeper-test + release-check (before a merge to main)"
	@echo "  check-no-tidy     check without tidy (a Debian 13 system runs it: it checks the build and the tests)"
	@echo "  check-mem         run the tests and the scenarios under valgrind, MEM_JOBS at once (tools/memrun), one log per run in $(MEM_LOG_DIR) (stops if valgrind is missing)"
	@echo "  mem-run           check-mem without the build, on MEM_DIRS (default both dev builds)"
	@echo "  events-map-names  the events map's static_asserts off; run the test to name what fails"
	@echo "  asan              GCC/Debug build with ASan+UBSan and ctest (Debian only; refuses on musl)"
	@echo "  box-info          on a Debian 13 system: print its tool versions"
	@echo "  box-gdb           on a Debian 13 system: build-dev, then the core test under gdb -batch"
	@echo "  box-lumos         on a Debian 13 system: build and test lumos with g++ and clang++"
	@echo "  (a Debian 13 system gets a copy of the tree, picked by box-sync.rules, and runs one target there)"
	@echo "  (no clean target: remove desktop/build by hand with plain rm, outside make)"

framegen:
	@mkdir -p $(GENERATED_DIR)
	cd tools/framegen && go run . -frame-go ../../$(FRAME_GO) -out ../../$(WIRE_HEADER)

framegen-test:
	cd tools/framegen && go test ./...

# The keeper and its drivers. Quiet: one line, or the first errors and
# the log path (tmp/logs/keeper-test.log at the repo root). The debug
# trace is vetted on Linux and Windows, and the untagged (release) keeper
# must not link log/syslog.
keeper-test:
	@../tools/quiet.sh keeper-test sh -c 'cd ../frontend && go vet ./cmd/haoma-keeper/... \
		&& go vet -tags debugtrace ./cmd/haoma-keeper && GOOS=windows go vet -tags debugtrace ./cmd/haoma-keeper \
		&& deps=$$(go list -deps ./cmd/haoma-keeper) \
		&& if printf "%s\n" "$$deps" | grep -qx log/syslog; then echo "keeper-test: the release keeper links log/syslog"; exit 1; fi \
		&& go test ./cmd/haoma-keeper/...'

tidyselect-test:
	cd tools/tidyselect && go test ./...

framegen-check: framegen
	clang++ -std=c++20 -fsyntax-only -Wall -Wextra -Werror -I. \
		tools/framegen/check/header_check.cpp

# Every build but events-map-names sets HAOMA_EVENTS_MAP_ASSERTS=ON on the
# command line, so a stale cache entry cannot turn the asserts off.
# HAOMA_DEV_SCRIPT is set on the command line the same way: OFF for the
# release build, ON for the development builds.
build:
	cmake -S . -B $(RELEASE_DIR) -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DHAOMA_EVENTS_MAP_ASSERTS=ON -DHAOMA_DEV_SCRIPT=OFF -DLUMOS_DIR=$(LUMOS_DIR) \
		-DHAOMA_NOTES_VERSION=$(VERSION)
	cmake --build $(RELEASE_DIR) --parallel $(BUILD_JOBS)$(if $(BUILD_TARGET), --target $(BUILD_TARGET))

build-dev:
	cmake -S . -B $(GCC_DEV_DIR) -G Ninja -DCMAKE_BUILD_TYPE=Debug \
		-DCMAKE_CXX_COMPILER=g++ -DHAOMA_EVENTS_MAP_ASSERTS=ON -DHAOMA_DEV_SCRIPT=ON -DLUMOS_DIR=$(LUMOS_DIR) \
		-DHAOMA_NOTES_VERSION=$(VERSION)
	cmake --build $(GCC_DEV_DIR) --parallel $(BUILD_JOBS)
	cmake -S . -B $(CLANG_DEV_DIR) -G Ninja -DCMAKE_BUILD_TYPE=Debug \
		-DCMAKE_CXX_COMPILER=$(CLANGXX) -DHAOMA_EVENTS_MAP_ASSERTS=ON -DHAOMA_DEV_SCRIPT=ON -DLUMOS_DIR=$(LUMOS_DIR) \
		-DHAOMA_NOTES_VERSION=$(VERSION)
	cmake --build $(CLANG_DEV_DIR) --parallel $(BUILD_JOBS)

# The release build must hold no part of the script hook. nm reads the
# symbols of every library and executable under the release build dir,
# at any depth. Loose object files are left out: each one the build
# uses is inside a library or an executable, and ninja keeps the object
# of a source that left the build. The check fails when it finds no
# output, when nm reads no haoma::desktop symbol in one of the build's
# own outputs (the top-level libraries and executables: a check that
# reads nothing passes for the wrong reason), when the driver was built
# anywhere, or when any file holds a symbol in the namespace
# haoma::desktop::dev.
release-check: build
	@command -v nm >/dev/null 2>&1 || { echo "release-check: nm is not installed (binutils)"; exit 1; }
	@files=$$(find $(RELEASE_DIR) -type f \( -name '*.a' -o -perm -u+x \) | sort); \
	outputs=$$(find $(RELEASE_DIR) -maxdepth 1 -type f \( -name '*.a' -o -perm -u+x \) | sort); \
	if [ -z "$$outputs" ]; then echo "release-check: no outputs in $(RELEASE_DIR)"; exit 1; fi; \
	if [ -n "$$(find $(RELEASE_DIR) -name '$(DRIVER)')" ]; then echo "release-check: $(DRIVER) was built"; exit 1; fi; \
	count=0; bad=0; \
	for f in $$outputs; do \
		if [ "$$(nm -C "$$f" 2>/dev/null | grep -c 'haoma::desktop::')" -eq 0 ]; then \
			echo "release-check: nm reads no haoma::desktop symbol in $$f"; bad=1; \
		fi; \
	done; \
	for f in $$files; do \
		count=$$((count + 1)); \
		if nm -C "$$f" 2>/dev/null | grep -q 'haoma::desktop::dev::'; then \
			echo "release-check: $$f holds haoma::desktop::dev symbols"; bad=1; \
		fi; \
	done; \
	if [ $$bad -ne 0 ]; then exit 1; fi; \
	echo "release-check: $$count files read, no haoma::desktop::dev symbol"

events-map-names:
	cmake -S . -B $(MAP_NAMES_DIR) -G Ninja -DCMAKE_BUILD_TYPE=Debug \
		-DCMAKE_CXX_COMPILER=g++ -DHAOMA_EVENTS_MAP_ASSERTS=OFF
	cmake --build $(MAP_NAMES_DIR) --parallel $(BUILD_JOBS)
	QT_QPA_PLATFORM=offscreen $(MAP_NAMES_DIR)/haoma_desktop_core_test

test: build-dev
	@$(MAKE) --no-print-directory test-run

# test without the build (gate runs it after its own build-dev).
test-run:
	QT_QPA_PLATFORM=offscreen ctest --test-dir $(GCC_DEV_DIR) --output-on-failure
	QT_QPA_PLATFORM=offscreen ctest --test-dir $(CLANG_DEV_DIR) --output-on-failure

# One test binary, g++ build only, for a fast loop while a change is
# made: make test-one T=haoma_desktop_window_test [F=TestFunction] [V=1].
# Run build-dev once first. V=1 drops -silent and prints every line.
test-one:
	@if [ -z '$(T)' ]; then echo "test-one: set T=<test binary>, for example T=haoma_desktop_window_test"; exit 1; fi
	@if [ ! -f $(GCC_DEV_DIR)/build.ninja ]; then echo "test-one: run 'make build-dev' first"; exit 1; fi
	cmake --build $(GCC_DEV_DIR) --parallel $(BUILD_JOBS) --target $(T)
	QT_QPA_PLATFORM=offscreen $(GCC_DEV_DIR)/$(T) $(if $(V),,-silent) $(F)

# The quiet build-and-test loop: g++ only. The build prints nothing when
# it passes and only its first errors when it fails; the test prints
# only FAIL lines, their Loc lines and the Totals line. Full logs stay in
# $(GCC_DEV_DIR)/quick-*.log.
#   make quick                  build every g++ target
#   make quick T=<binary> [F=<function>]   build one test binary, run it
#   make quick-all              build, then ctest on g++, summary only
QUICK_BUILD_LOG = $(GCC_DEV_DIR)/quick-build.log
QUICK_TEST_LOG = $(GCC_DEV_DIR)/quick-test.log

quick:
	@if [ ! -f $(GCC_DEV_DIR)/build.ninja ]; then echo "quick: run 'make build-dev' first"; exit 1; fi
	@if ! cmake --build $(GCC_DEV_DIR) --parallel $(BUILD_JOBS) $(if $(T),--target $(T)) >$(QUICK_BUILD_LOG) 2>&1; then \
	  grep -m 3 -A 4 -E 'error:|undefined reference|FAILED:' $(QUICK_BUILD_LOG) | head -40; \
	  echo "quick: build FAILED; full log $(QUICK_BUILD_LOG)"; exit 1; fi
	@echo "quick: build ok"
	@if [ -n '$(T)' ]; then \
	  QT_QPA_PLATFORM=offscreen $(GCC_DEV_DIR)/$(T) -silent $(F) >$(QUICK_TEST_LOG) 2>&1; status=$$?; \
	  grep -a -E '^FAIL!|^   Loc:|^Totals|^Received signal|function time:' $(QUICK_TEST_LOG) | head -40; \
	  if [ $$status -ne 0 ]; then echo "quick: test exit $$status; full log $(QUICK_TEST_LOG)"; fi; exit $$status; fi

quick-all: quick
	@QT_QPA_PLATFORM=offscreen ctest --test-dir $(GCC_DEV_DIR) -j 4 >$(QUICK_TEST_LOG) 2>&1; status=$$?; \
	  grep -E 'tests passed|\*\*\*Failed|Failed  |Exception' $(QUICK_TEST_LOG) | head -40; exit $$status

# The end to end test binary only, quiet as quick. It needs a run dir and
# Chutney, so ctest does not list it; desktopdrive runs it (rig-notes in
# desktop/top.mk).
E2E_BUILD_LOG = $(GCC_DEV_DIR)/e2e-build.log

e2e-build:
	@if [ ! -f $(GCC_DEV_DIR)/build.ninja ]; then echo "e2e-build: run 'make build-dev' first"; exit 1; fi
	@if ! cmake --build $(GCC_DEV_DIR) --parallel $(BUILD_JOBS) --target haoma_desktop_e2e_test >$(E2E_BUILD_LOG) 2>&1; then \
	  grep -m 3 -A 4 -E 'error:|undefined reference|FAILED:' $(E2E_BUILD_LOG) | head -40; \
	  echo "e2e-build: build FAILED; full log $(E2E_BUILD_LOG)"; exit 1; fi
	@echo "e2e-build: ok"

# The messenger with stub rows, one PNG per theme at 1024x768. Not in
# gate: nothing is compared, a person reads them.
SHOTS_DIR = $(CURDIR)/build/screens
SHOTS_LOG = $(GCC_DEV_DIR)/shots.log
# Touched before each run: the images newer than it are this run's.
SHOTS_STAMP = $(GCC_DEV_DIR)/shots.stamp

screens:
	@if [ ! -f $(GCC_DEV_DIR)/build.ninja ]; then echo "screens: run 'make build-dev' first"; exit 1; fi
	@if ! cmake --build $(GCC_DEV_DIR) --parallel $(BUILD_JOBS) --target haoma_desktop_shots_test >$(SHOTS_LOG) 2>&1; then \
	  grep -m 3 -A 4 -E 'error:|undefined reference|FAILED:' $(SHOTS_LOG) | head -40; \
	  echo "screens: build FAILED; full log $(SHOTS_LOG)"; exit 1; fi
	@touch $(SHOTS_STAMP)
	@QT_QPA_PLATFORM=offscreen HAOMA_SHOTS_DIR=$(SHOTS_DIR) $(GCC_DEV_DIR)/haoma_desktop_shots_test -silent \
	  >>$(SHOTS_LOG) 2>&1; status=$$?; \
	  if [ $$status -ne 0 ]; then grep -E '^FAIL!|^   Loc:|^Totals' $(SHOTS_LOG) | head -20; \
	  echo "screens: FAILED; full log $(SHOTS_LOG)"; exit $$status; fi; \
	  echo "screens: ok, $$(find $(SHOTS_DIR) -name '*.png' -newer $(SHOTS_STAMP) | wc -l) new images in $(SHOTS_DIR)"

# The stub chat on the real display, to look at what the offscreen tests cannot see (the emoji picker's grab, placement and
# focus). It runs until the window closes; QTest's watchdog would end it
# after 5 minutes. HAND_THEME=<id> picks a theme. Not in ctest or gate.
HAND_LOG = $(GCC_DEV_DIR)/hand.log

hand:
	@if [ ! -f $(GCC_DEV_DIR)/build.ninja ]; then echo "hand: run 'make build-dev' first"; exit 1; fi
	@echo "hand: building (a changed header can take 2 min), then the window opens"
	@if ! cmake --build $(GCC_DEV_DIR) --parallel $(BUILD_JOBS) --target haoma_desktop_shots_test >$(HAND_LOG) 2>&1; then \
	  grep -m 3 -A 4 -E 'error:|undefined reference|FAILED:' $(HAND_LOG) | head -40; \
	  echo "hand: build FAILED; full log $(HAND_LOG)"; exit 1; fi
	@HAOMA_HAND=1 HAOMA_HAND_THEME=$(HAND_THEME) QTEST_FUNCTION_TIMEOUT=86400000 \
	  QT_LOGGING_RULES="haoma.*.debug=true" QT_MESSAGE_PATTERN="%{time h:mm:ss.zzz} %{category} %{message}" \
	  $(GCC_DEV_DIR)/haoma_desktop_shots_test Hand >>$(HAND_LOG) 2>&1; status=$$?; \
	  if [ $$status -ne 0 ]; then grep -E '^FAIL!|^   Loc:' $(HAND_LOG) | head -20; fi; \
	  echo "hand: done (exit $$status); full log $(HAND_LOG)"; exit $$status

# One clang-tidy per file, TIDY_JOBS at a time; xargs fails when one
# of them does. Kept low so the machine stays usable for other work.
tidy: build-dev
	@$(TIDY_VERSIONS_SH) >$(TIDY_STAMP).new
	printf '%s\n' $(TIDY_SOURCES) | xargs -P $(TIDY_JOBS) -n 1 $(CLANG_TIDY) -p $(CLANG_DEV_DIR) --quiet
	@mv $(TIDY_STAMP).new $(TIDY_STAMP)

# The tidy of changed sources, for gate and the edit loop. tools/tidyselect picks each source
# that changed, or whose objects read a file that changed (any header,
# Qt's and lumos' too), since the last tidy that passed (TIDY_STAMP). A
# source not picked passed then and reads the same files now. Every
# source is tidied when there is no stamp, when clang-tidy, Qt or
# .clang-tidy changed, or when tidyselect fails. The new stamp is written
# before the pick, so a file changed during the run is picked next time.
# Quiet like quick: one line when it passes, the first errors when it
# fails, the whole output in TIDY_CHANGED_LOG.
TIDY_CHANGED_LOG = $(CLANG_DEV_DIR)/tidy-changed.log

tidy-changed:
	@if [ ! -f $(CLANG_DEV_DIR)/build.ninja ]; then echo "tidy-changed: run 'make build-dev' first"; exit 1; fi
	@if ! cmake --build $(CLANG_DEV_DIR) --parallel $(BUILD_JOBS) >$(TIDY_CHANGED_LOG) 2>&1; then \
	  grep -m 3 -A 4 -E 'error:|undefined reference|FAILED:' $(TIDY_CHANGED_LOG) | head -40; \
	  echo "tidy-changed: clang build FAILED; full log $(TIDY_CHANGED_LOG)"; exit 1; fi
	@$(TIDY_VERSIONS_SH) >$(TIDY_STAMP).new; \
	if [ ! -f $(TIDY_STAMP) ]; then files='$(TIDY_SOURCES)'; what="all, no earlier pass"; \
	elif ! cmp -s $(TIDY_STAMP).new $(TIDY_STAMP); then files='$(TIDY_SOURCES)'; what="all, clang-tidy, Qt or .clang-tidy changed"; \
	elif files=$$(cd tools/tidyselect && go run . -deps $(CURDIR)/$(CLANG_DEV_DIR)/.ninja_deps \
	    -since $(CURDIR)/$(TIDY_STAMP) $(TIDY_SOURCES_ABS)); then what="changed since the last pass"; \
	else files='$(TIDY_SOURCES)'; what="all, tidyselect failed"; fi; \
	if [ -z "$$files" ]; then mv $(TIDY_STAMP).new $(TIDY_STAMP); \
	  echo "tidy-changed: ok, no source changed since the last pass"; exit 0; fi; \
	count=$$(printf '%s\n' $$files | wc -l); \
	printf '%s\n' $$files | xargs -P $(TIDY_JOBS) -n 1 $(CLANG_TIDY) -p $(CLANG_DEV_DIR) --quiet \
	  >$(TIDY_CHANGED_LOG) 2>&1; status=$$?; \
	if [ $$status -ne 0 ]; then grep -E 'error:' $(TIDY_CHANGED_LOG) | head -20; \
	  echo "tidy-changed: FAILED, $$count files ($$what); full log $(TIDY_CHANGED_LOG)"; exit $$status; fi; \
	mv $(TIDY_STAMP).new $(TIDY_STAMP); \
	echo "tidy-changed: ok, $$count files ($$what)"

# The gate before a commit, run once after the last fix. The builds go
# one at a time, BUILD_JOBS compilers each: build-dev (gcc-dev, then
# clang-dev), then release-check's build/release. The jobs after them
# run at once and build nothing (tidy-changed's clang build finds
# nothing to do), within the 8 cores of the caps above: the tests 1,
# GATE_TIDY_JOBS clang-tidy runs, GATE_MEM_JOBS valgrind runs and the Go
# tests on one core. check-mem runs on the clang build only, and on both
# builds when a compiler, Qt or valgrind changed since its last run on
# both (MEM_STAMP). One line per job; each job's whole output is in
# GATE_LOG_DIR. A check-no-tidy run on Debian 13 and the end to end run
# come after it, never beside it: each builds too.
#   $(call GATE_JOB,<name>,<command>,<grep -E pattern of the lines a failure shows>)
GATE_JOB = mkdir -p $(GATE_LOG_DIR); start=$$(date +%s); log=$(GATE_LOG_DIR)/$(1).log; \
	if $(2) >$$log 2>&1; then \
	  echo "gate: $(1) ok in $$(( $$(date +%s) - start )) s: $$(tail -n 1 $$log)"; \
	else echo "gate: $(1) FAILED in $$(( $$(date +%s) - start )) s; full log $$log"; \
	  grep -E '$(3)' $$log | head -30; exit 1; fi

gate:
	@mkdir -p $(GATE_LOG_DIR)
	@$(MAKE) --no-print-directory size-check
	@$(call GATE_JOB,build-dev,$(MAKE) --no-print-directory build-dev,error:|undefined reference|FAILED:|CMake Error)
	@$(MAKE) --no-print-directory gate-release
	@start=$$(date +%s); \
	if $(MAKE) --no-print-directory -k -j 4 --output-sync=target gate-test gate-tidy gate-mem gate-go; then \
	  echo "gate: ok, jobs took $$(( $$(date +%s) - start )) s"; else echo "gate: FAILED"; exit 1; fi

gate-test:
	@$(call GATE_JOB,test,$(MAKE) --no-print-directory test-run,\*\*\*Failed|FAIL!|   Loc:|tests passed|Exception)

gate-tidy:
	@$(call GATE_JOB,tidy,$(MAKE) --no-print-directory tidy-changed TIDY_JOBS=$(GATE_TIDY_JOBS),error:|tidy-changed:|tidyselect:)

gate-mem:
	@if [ -f $(MEM_STAMP) ] && $(MEM_VERSIONS_SH) | cmp -s - $(MEM_STAMP); then \
	  dirs='$(CLANG_DEV_DIR)'; name=mem-clang; else dirs='$(MEM_ALL_DIRS)'; name=mem-both; fi; \
	$(call GATE_JOB,$$name,$(MAKE) --no-print-directory mem-run MEM_DIRS="$$dirs" MEM_JOBS=$(GATE_MEM_JOBS),^check-mem: [^o]|FAIL!|   Loc:|^==[0-9]+== )

gate-go:
	@$(call GATE_JOB,go-tests,GOMAXPROCS=1 GOFLAGS=-p=1 $(MAKE) --no-print-directory framegen-test tidyselect-test keeper-test,FAIL|panic|keeper-test:|\.go:[0-9]+:)

gate-release:
	@$(call GATE_JOB,release-check,$(MAKE) --no-print-directory release-check,release-check:|error:|FAILED:)

# The files past the size where they are split by area: a source over
# SIZE_SOURCE_MAX lines, a test header over SIZE_TEST_HEADER_MAX. A test
# header is read by every source of its binary, so each line in it costs
# a build and a tidy run of all of them. One line; it never fails.
SIZE_SOURCE_MAX = 2000
SIZE_TEST_HEADER_MAX = 600

size-check:
	@over=$$( { find src test -name '*.cpp' -exec wc -l {} + \
	    | awk -v max=$(SIZE_SOURCE_MAX) '$$2 != "total" && $$1 > max { printf " %s %d", $$2, $$1 }'; \
	  wc -l test/*.h | awk -v max=$(SIZE_TEST_HEADER_MAX) '$$2 != "total" && $$1 > max { printf " %s %d", $$2, $$1 }'; } ); \
	if [ -n "$$over" ]; then echo "size-check: over the limit:$$over"; else echo "size-check: ok"; fi

check: build-dev test tidy framegen-test tidyselect-test keeper-test release-check

# A Debian 13 system checks what differs there (Qt 6.8, GCC 14, clang 19,
# glibc): the build and the tests. Tidy reads the same source with the
# same checks; it runs once, here.
check-no-tidy: build-dev test framegen-test release-check

check-mem: build-dev
	@$(MAKE) --no-print-directory mem-run

# check-mem without the build, on MEM_DIRS. A run on both builds that
# passes writes MEM_STAMP.
mem-run:
	@command -v valgrind >/dev/null 2>&1 || { \
		echo "check-mem: valgrind is not installed. Run: apk add valgrind"; \
		exit 1; \
	}
	# QRegularExpression compiles patterns to machine code at run time
	# (PCRE2's JIT), and valgrind reports false errors in that code. Qt
	# turns the JIT off with QT_ENABLE_REGEXP_JIT=0, for valgrind only.
	# tools/valgrind/qt.supp names the stacks in Qt's own libraries that
	# valgrind reports and that are no fault.
	# tools/memrun runs one job (a test binary, a part of a split one, or
	# a scenario), writes its whole output to a log in $(MEM_LOG_DIR) and
	# prints one line with its time. A failed job prints the log's path,
	# the test's FAIL lines and valgrind's error lines (at most 60); the
	# other jobs run to the end. The parts of the split binaries start
	# first: they are the longest jobs.
	@mkdir -p $(MEM_LOG_DIR)
	@if [ -z '$(SCENARIOS)' ]; then echo "check-mem: no scenario in test/scenarios"; exit 1; fi
	@tests=$$($(TEST_BINARIES_SH)); \
	if [ -z "$$tests" ]; then echo "check-mem: ctest lists no test binary in $(GCC_DEV_DIR)"; exit 1; fi; \
	jobs=$$(whole=; \
		for t in $$tests; do \
			n=; for s in $(MEM_SPLIT); do if [ "$${s%%:*}" = "$$t" ]; then n=$${s#*:}; fi; done; \
			if [ -z "$$n" ]; then whole="$$whole $$t"; continue; fi; \
			for d in $(MEM_DIRS); do i=1; while [ $$i -le $$n ]; do \
				echo "test $$d $$t $$i $$n"; i=$$((i + 1)); done; done; \
		done; \
		for t in $$whole; do for d in $(MEM_DIRS); do echo "test $$d $$t"; done; done; \
		for s in $(SCENARIOS); do for d in $(MEM_DIRS); do echo "scenario $$d $(DRIVER) $$s"; done; done); \
	if ! printf '%s\n' "$$jobs" | xargs -P $(MEM_JOBS) -L 1 tools/memrun $(MEM_LOG_DIR); then \
		echo "check-mem: FAILED"; exit 1; fi
	@if [ '$(strip $(MEM_DIRS))' = '$(strip $(MEM_ALL_DIRS))' ]; then \
		$(MEM_VERSIONS_SH) >$(MEM_STAMP); echo "check-mem: ok on both builds, $(MEM_STAMP) written"; \
	else echo "check-mem: ok on $(strip $(MEM_DIRS))"; fi

# ASan does not work on musl libc (Alpine): musl's allocator layout does
# not match what ASan expects. This target refuses to run on a musl
# system and points at a glibc system instead of building something
# that would fail or lie about coverage.
asan:
	@if [ -f /etc/alpine-release ] || ldd --version 2>&1 | grep -qi musl; then \
		echo "asan: this machine uses musl libc (Alpine). ASan does not run on musl."; \
		echo "asan: run it on a glibc system instead."; \
		exit 1; \
	fi
	cmake -S . -B $(ASAN_DIR) -G Ninja -DCMAKE_BUILD_TYPE=Debug \
		-DCMAKE_CXX_COMPILER=g++ -DHAOMA_EVENTS_MAP_ASSERTS=ON \
		-DHAOMA_SANITIZER=asan -DHAOMA_DEV_SCRIPT=ON -DLUMOS_DIR=$(LUMOS_DIR) \
		-DHAOMA_NOTES_VERSION=$(VERSION)
	cmake --build $(ASAN_DIR) --parallel $(BUILD_JOBS)
	QT_QPA_PLATFORM=offscreen ctest --test-dir $(ASAN_DIR) --output-on-failure

# --- Debian 13 checks ------------------------------------------------------
# A copy of the tree on Debian 13 checks what differs there (Qt 6.8,
# GCC 14, clang 19, glibc). The copy holds the files box-sync.rules
# picks, the lumos working tree in lumos/src and the dependency sources
# lumos' own build fetched in lumos/deps, for a system with no network.
# It runs one target of this file with LUMOS_DIR set to lumos/src and
# GOTOOLCHAIN=local (framegen only needs the Go standard library): one of
# check-no-tidy, check-mem, build, asan and the box-* targets below.

# The tool versions, then the Qt modules the build links: one line,
# "qt modules: ok" or the missing ones (their headers dir is absent).
box-info:
	@for t in g++ clang++ cmake ninja qmake6 go valgrind gdb rsync clang-tidy dbus-daemon; do \
		if command -v "$$t" >/dev/null 2>&1; then \
			case "$$t" in \
				qmake6) "$$t" -query QT_VERSION 2>/dev/null || echo "qmake6: (no QT_VERSION)" ;; \
				go) go version ;; \
				*) "$$t" --version 2>&1 | head -n1 ;; \
			esac; \
		else \
			echo "$$t: missing"; \
		fi; \
	done
	@inc=$$(qmake6 -query QT_INSTALL_HEADERS 2>/dev/null); missing=; \
	for m in Core Gui Widgets Test Network DBus WebSockets; do \
		[ -d "$$inc/Qt$$m" ] || missing="$$missing Qt$$m"; \
	done; \
	if [ -n "$$inc" ] && [ -z "$$missing" ]; then echo "qt modules: ok"; \
	else echo "qt modules missing:$${missing:- (no qmake6)}"; fi
	@echo "zxing: $$(dpkg-query -W -f='$${Status} $${Version}' libzxing-dev 2>/dev/null || echo missing)"
# The core test under gdb, for a crash only Debian shows. After a clean
# exit bt finds no stack, and -batch exits 1 when its last command fails
# (-return-child-result does not change that). So the last command is a
# quit: with the test's own exit code, or 1 after a crash, when the test
# has no exit code.
box-gdb: build-dev
	QT_QPA_PLATFORM=offscreen gdb -batch -ex run -ex bt \
		-ex 'quit $$_isvoid($$_exitcode) ? 1 : $$_exitcode' \
		$(GCC_DEV_DIR)/haoma_desktop_core_test

# A trial build of lumos with g++ and clang++, from the copies beside
# LUMOS_DIR (src and deps). The logs stay in that dir.
box-lumos:
	@if [ -z '$(LUMOS_DIR)' ]; then echo "box-lumos: LUMOS_DIR is not set"; exit 1; fi
	@cd $(LUMOS_DIR)/.. && for cxx in g++ clang++; do \
		cmake -S src -B build-$$cxx -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=$$cxx \
			-DLUMOS_BUILD_BENCH=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
			-DFETCHCONTENT_SOURCE_DIR_TREE_SITTER=$$PWD/deps/tree_sitter-src \
			-DFETCHCONTENT_SOURCE_DIR_TREE_SITTER_MARKDOWN=$$PWD/deps/tree_sitter_markdown-src \
			-DFETCHCONTENT_SOURCE_DIR_CATCH2=$$PWD/deps/catch2-src > cmake-$$cxx.log 2>&1 \
			|| { tail -30 cmake-$$cxx.log; exit 1; }; \
		cmake --build build-$$cxx --parallel $(BUILD_JOBS) > build-$$cxx.log 2>&1 \
			|| { grep -m 20 -A 6 "error" build-$$cxx.log; exit 1; }; \
		echo "box-lumos: $$cxx built"; \
		QT_QPA_PLATFORM=offscreen ctest --test-dir build-$$cxx --output-on-failure > test-$$cxx.log 2>&1 \
			|| { grep -E "Failed|FAIL|tests passed" test-$$cxx.log | head -40; exit 1; }; \
		grep -E "Test +#|tests passed" test-$$cxx.log; \
	done
