.PHONY: bootstrap build qa release clean install audit test verify-apk deps retrace help

SDK_ROOT     ?= $(HOME)/sdk
JAVA_HOME    := $(SDK_ROOT)/jdk
ANDROID_HOME := $(SDK_ROOT)/android
BUILD_TOOLS  := $(ANDROID_HOME)/build-tools/35.0.0
APK          := app/build/outputs/apk/debug/app-debug.apk
APK_QA       := app/build/outputs/apk/qa/app-qa.apk
# retrace: R8's mapping of the APK the trace came from. A release keeps
# its own next to the release files (tools/release.sh).
MAP          ?= app/build/outputs/mapping/qa/mapping.txt
# The JVM temp dir, the same path as java.io.tmpdir in gradle.properties.
# /tmp can be read-only on some hosts, and the JVM does not make the dir
# itself.
JVM_TMP      := build/jvm-tmp

# tools/release.sh passes VERSION=$TAG so the APK's versionName matches
# the git tag stamped into the Go binaries' ldflags. Bare dev builds
# omit it; build.gradle.kts falls back to "dev". Empty + non-blank
# guard so `-PversionName=` (with nothing after the =) never lands.
ifneq ($(strip $(VERSION)),)
    GRADLE_PROPS := -PversionName=$(VERSION)
else
    GRADLE_PROPS :=
endif

# Telemetry kill-switches.
# The build ignores the host's HTTP(S) proxy and reaches dl.google.com and
# the Maven repositories directly.
ENV := JAVA_HOME=$(JAVA_HOME) \
       ANDROID_HOME=$(ANDROID_HOME) \
       ANDROID_SDK_ROOT=$(ANDROID_HOME) \
       PATH=$(JAVA_HOME)/bin:$(ANDROID_HOME)/platform-tools:$(BUILD_TOOLS):$$PATH \
       DO_NOT_TRACK=1 \
       NO_TELEMETRY=1 \
       JAVA_TOOL_OPTIONS=-XX:-FlightRecorder \
       HTTP_PROXY= HTTPS_PROXY= http_proxy= https_proxy= NO_PROXY= no_proxy=

# BUBBLE_LIB comes from the untracked local.mk at the repo root (see the
# root Makefile). When it is set and present, every gradle invocation
# runs inside a Debian chroot — Android binaries run native glibc, no
# patchelf needed. Unset (a glibc host): direct exec.
ANDROID_DIR := $(CURDIR)
-include $(ANDROID_DIR)/../../local.mk
# BUBBLE_NOISE (local.mk): an ERE for the lib's own log lines, dropped
# from apksigner's error output. Empty: nothing is dropped.
BUBBLE_FILTER = $(if $(BUBBLE_NOISE),grep -Ev '$(BUBBLE_NOISE)',cat)
ifneq (,$(and $(BUBBLE_LIB),$(wildcard $(BUBBLE_LIB))))
    # Use bash -c to source the chroot lib and call its function.
    # BUBBLE_BINDS sets the paths the chroot can reach.
    IN_BUBBLE = SDK_ROOT="$(SDK_ROOT)" ANDROID_DIR="$(ANDROID_DIR)" bash -c '\
        BUBBLE_BINDS=("$$SDK_ROOT" "$$HOME/.gradle" "$$HOME/.android" "$$HOME/.code-signing" "$$ANDROID_DIR"); \
        . $(BUBBLE_LIB); \
        bubble "$$@"' bash
    # verify-apk reads an APK outside this dir (the release artifacts),
    # so it binds the APK's own dir instead of the gradle dirs.
    VERIFY_BUBBLE = SDK_ROOT="$(SDK_ROOT)" APK_DIR="$(dir $(abspath $(APK)))" bash -c '\
        BUBBLE_BINDS=("$$SDK_ROOT" "$$APK_DIR"); \
        . $(BUBBLE_LIB); \
        bubble "$$@"' bash
    # retrace reads the mapping and the trace from their own dirs.
    RETRACE_BUBBLE = SDK_ROOT="$(SDK_ROOT)" MAP_DIR="$(dir $(abspath $(MAP)))" TRACE_DIR="$(dir $(abspath $(TRACE)))" bash -c '\
        BUBBLE_BINDS=("$$SDK_ROOT" "$$MAP_DIR" "$$TRACE_DIR"); \
        . $(BUBBLE_LIB); \
        bubble "$$@"' bash
else
    IN_BUBBLE =
    VERIFY_BUBBLE =
    RETRACE_BUBBLE =
endif

help:
	@echo "Targets:"
	@echo "  bootstrap - install/refresh JDK + Android SDK + Gradle (idempotent)"
	@echo "  build     - debug APK at $(APK)"
	@echo "  qa        - release config (R8) signed with the debug key, at $(APK_QA)"
	@echo "  release   - unsigned release APK"
	@echo "  install   - adb install -r the debug APK (host-side adb)"
	@echo "  clean     - gradle clean"
	@echo "  audit     - check APK for analytics/telemetry leaks"
	@echo "  test      - run unit tests across all modules"
	@echo "  verify-apk APK=<absolute path> - apksigner check; the certificate must be in HOWTO-VERIFY.md"
	@echo "  deps [APK=<absolute path>] - dependency tree, dex classes and native libs in build/deps/"
	@echo "  retrace TRACE=<absolute path> [MAP=<absolute path>] - file names and lines of a stack trace from an R8 build"

bootstrap:
	BUBBLE_LIB="$(BUBBLE_LIB)" ./bootstrap.sh

# build and test are quiet like the root targets: one line on success,
# the error lines on failure, the full output in
# tmp/logs/android-<target>.log. V=1 streams it.
V ?= 0
QUIET = $(if $(filter 1,$(V)),,$(ANDROID_DIR)/../../tools/quiet.sh android-$@)

build:
	@mkdir -p $(JVM_TMP)
	@$(QUIET) env $(IN_BUBBLE) sh -c '$(ENV) ./gradlew --no-scan --no-daemon $(GRADLE_PROPS) assembleDebug'

# The release config signed with the debug key, at $(APK_QA). R8's
# reports (usage.txt: what it removed) in app/build/outputs/mapping/qa/.
qa:
	@mkdir -p $(JVM_TMP)
	@$(QUIET) env $(IN_BUBBLE) sh -c '$(ENV) ./gradlew --no-scan --no-daemon $(GRADLE_PROPS) assembleQa'

release:
	@mkdir -p $(JVM_TMP)
	$(IN_BUBBLE) sh -c '$(ENV) ./gradlew --no-scan --no-daemon $(GRADLE_PROPS) assembleRelease'

clean:
	@mkdir -p $(JVM_TMP)
	$(IN_BUBBLE) sh -c '$(ENV) ./gradlew clean'

install: build
	$(IN_BUBBLE) sh -c '$(ENV) adb install -r $(APK)'

audit:
	@$(IN_BUBBLE) bash audit.sh $(APK)

test:
	@mkdir -p $(JVM_TMP)
	@$(QUIET) env $(IN_BUBBLE) sh -c '$(ENV) ./gradlew --no-scan --no-daemon testDebugUnitTest'

# Release check: apksigner verifies the APK, then its certificate
# SHA-256 must appear in HOWTO-VERIFY.md. Full apksigner output in
# build/verify-apk.txt.
VERIFY_OUT := build/verify-apk.txt
verify-apk:
	@test -f "$(APK)" || { echo "FATAL: $(APK) not found"; exit 1; }
	@mkdir -p build
	@$(VERIFY_BUBBLE) sh -c '$(ENV) apksigner verify --verbose --print-certs "$(abspath $(APK))"' > $(VERIFY_OUT) 2>&1 \
	  || { $(BUBBLE_FILTER) < $(VERIFY_OUT) | head -20; echo "FATAL: apksigner failed (full output: $(VERIFY_OUT))"; exit 1; }
	@D=$$(awk -F': ' '/^Signer #1 certificate SHA-256 digest/{print $$2}' $(VERIFY_OUT)); \
	 test -n "$$D" || { echo "FATAL: no certificate digest in $(VERIFY_OUT)"; exit 1; }; \
	 H=$$(ls ../../public-only/docs/HOWTO-VERIFY.md ../../docs/HOWTO-VERIFY.md 2>/dev/null | head -1); \
	 test -n "$$H" || { echo "FATAL: HOWTO-VERIFY.md not found"; exit 1; }; \
	 grep -q "$$D" "$$H" || { echo "FATAL: certificate $$D is not in $$H"; exit 1; }; \
	 echo "verify-apk: ok (certificate $$D is in $$H)"

# The inputs of an audit of the parts in the APK: the release runtime
# dependency tree from gradle, and from APK= the classes its dex files
# define (also counted per package) and its native libraries. Files in
# build/deps/; gradle's own output in tmp/logs/android-deps.log.
DEPS_OUT := build/deps
deps:
	@test -f "$(APK)" || { echo "FATAL: $(APK) not found"; exit 1; }
	@mkdir -p $(JVM_TMP) $(DEPS_OUT)
	@$(QUIET) env $(IN_BUBBLE) sh -c '$(ENV) ./gradlew --no-scan --no-daemon -q :app:dependencies --configuration releaseRuntimeClasspath > $(DEPS_OUT)/tree.txt'
	@set -o pipefail; $(VERIFY_BUBBLE) sh -c '$(ENV) dexdump "$(abspath $(APK))"' 2>$(DEPS_OUT)/dexdump.err \
	  | awk -F"'" '/^  Class descriptor/ {print $$2}' | sort -u > $(DEPS_OUT)/classes.txt \
	  || { $(BUBBLE_FILTER) < $(DEPS_OUT)/dexdump.err | head -20; echo "FATAL: dexdump failed (stderr: $(DEPS_OUT)/dexdump.err)"; exit 1; }
	@test -s $(DEPS_OUT)/classes.txt || { echo "FATAL: no classes found in $(APK)"; exit 1; }
	@sed 's/^L//; s|/[^/]*;$$||; s|/|.|g' $(DEPS_OUT)/classes.txt | sort | uniq -c | sort -rn > $(DEPS_OUT)/packages.txt
	@unzip -l "$(APK)" 'lib/*' | awk '$$4 ~ /^lib\// {print $$4, $$1}' > $(DEPS_OUT)/libs.txt
	@echo "deps: ok ($$(wc -l < $(DEPS_OUT)/classes.txt) classes in $$(wc -l < $(DEPS_OUT)/packages.txt) packages, $$(wc -l < $(DEPS_OUT)/libs.txt) native libs; files in $(DEPS_OUT)/)"

# The file names and source lines of a stack trace from an R8 build
# (the qa or release APK): the SDK's retrace with the mapping of that
# same build.
retrace:
	@test -f "$(TRACE)" || { echo "FATAL: TRACE=$(TRACE) not found"; exit 1; }
	@test -f "$(MAP)" || { echo "FATAL: MAP=$(MAP) not found"; exit 1; }
	@$(RETRACE_BUBBLE) sh -c '$(ENV) $(ANDROID_HOME)/cmdline-tools/latest/bin/retrace "$(abspath $(MAP))" "$(abspath $(TRACE))"'
