# desktop/CMakeLists.txt — the desktop client's build.
#
# C++20, Qt 6.8+. This file builds haoma_desktop_core, a static library that
# links Qt6::Core, and Qt6::Gui for QImage only (pictures; no widgets,
# no display needed); haoma_desktop_ui,
# the window, the themes and the app on top of it; the haoma-notes
# executable; and the test executables, run through CTest with QtTest.
#
# The generated wire header (build/generated/haoma_wire_frames.h) is made by
# a CMake custom command that runs the existing framegen tool. The core
# library depends on that header, so a stale or broken header fails the
# build, not just a later test.
#
# Hardening and the sanitizer choice sit lower in this file, after the
# targets, so the comments sit next to the flags they explain.

cmake_minimum_required(VERSION 3.19)
project(haoma_desktop CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

# compile_commands.json for clang-tidy (desktop/Makefile's `tidy` target
# points clang-tidy at the clang-dev build dir's copy of this file). Set
# as a cache entry: a plain set() here does not stick, because some other
# part of the configure (Qt6's own CMake files) already creates this as a
# cache variable first.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "" FORCE)

# WebSockets: haoma's client protocol (src/app/haoma_link.h).
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Test Network WebSockets)

# QR codes of invite words: encode and decode (src/ui/qr.h). No
# network code. 2.3: Alpine's and Debian 13's.
find_package(ZXing 2.3 REQUIRED)

# One platform source per OS each for the system events
# (src/app/system_events.h), the clipboard's history marker
# (src/app/clipboard_owner.h), Tor Browser (src/app/browser.h), the
# audio route (src/app/audio_route.h), the video reader
# (src/app/video_reader.h) and the call's ring (src/app/ring_out.h).
# Linux listens over D-Bus.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
  get_target_property(QT_DBUS_INCLUDES Qt6::DBus INTERFACE_INCLUDE_DIRECTORIES)
  # The audio route (src/app/audio_route.h) moves the call's streams
  # in PipeWire; calls need PipeWire anyway.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
  set(HAOMA_OS linux)
elseif(WIN32)
  set(HAOMA_OS windows)
elseif(APPLE)
  set(HAOMA_OS macos)
else()
  set(HAOMA_OS other)
endif()
set(HAOMA_PLATFORM_SOURCES
  src/app/system_events_${HAOMA_OS}.cpp
  src/app/clipboard_marks_${HAOMA_OS}.cpp
  src/app/browser_${HAOMA_OS}.cpp
  src/app/audio_route_${HAOMA_OS}.cpp
  src/app/video_reader_${HAOMA_OS}.cpp
  src/app/ring_out_${HAOMA_OS}.cpp
  src/app/missing_parts_${HAOMA_OS}.cpp
)
# The PipeWire graph logic (src/app/audio_route_pw.h), Linux only: the
# other OSes' audio_route_*.cpp files do not read a Graph.
if(HAOMA_OS STREQUAL "linux")
  list(APPEND HAOMA_PLATFORM_SOURCES src/app/audio_route_pw.cpp)
endif()

# The test target uses Q_OBJECT and QTEST_MAIN, which need moc. AUTOMOC
# finds and runs it for any target that needs it; targets with no
# Q_OBJECT macro are untouched.
set(CMAKE_AUTOMOC ON)

# Qt's own headers trip -Wconversion, -Wshadow and friends. Marking the Qt
# include dirs SYSTEM tells the compiler those warnings there are not ours
# to fix, so -Werror only ever fires on our own code.
get_target_property(QT_CORE_INCLUDES Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(QT_TEST_INCLUDES Qt6::Test INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(QT_GUI_INCLUDES Qt6::Gui INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(QT_WIDGETS_INCLUDES Qt6::Widgets INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(QT_NETWORK_INCLUDES Qt6::Network INTERFACE_INCLUDE_DIRECTORIES)
get_target_property(QT_WEBSOCKETS_INCLUDES Qt6::WebSockets INTERFACE_INCLUDE_DIRECTORIES)

# ---------------------------------------------------------------------------
# lumos: a local checkout when LUMOS_DIR is set, else its v0.5.0 release
# from GitHub, pinned by commit (a tag can move). Before the hardening
# block below: it must run before add_compile_options adds -Werror to
# this directory, or lumos' own code would inherit it too.
# ---------------------------------------------------------------------------

if(LUMOS_DIR)
  add_subdirectory("${LUMOS_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/lumos")
else()
  include(FetchContent)
  FetchContent_Declare(lumos
    GIT_REPOSITORY https://github.com/confund0/lumos-md.git
    GIT_TAG 053513a6ea1a90bd04089f684735bed277c168e3)
  FetchContent_MakeAvailable(lumos)
endif()

# ---------------------------------------------------------------------------
# Hardening, on every build (release and development).
# ---------------------------------------------------------------------------

add_compile_options(
  -Wall -Wextra -Wpedantic -Werror
  -Wconversion -Wshadow -Wold-style-cast -Wnon-virtual-dtor
  -Woverloaded-virtual -Wdouble-promotion -Wformat=2
)

# _FORTIFY_SOURCE=3 needs an optimisation level to do anything; it is a
# no-op (or a build warning) at -O0. We undefine first because Alpine's
# default toolchain already sets _FORTIFY_SOURCE=2 in its specs.
# Release already has -O3; every other build gets -O2, so fortify also
# works in the development builds.
add_compile_options($<$<NOT:$<CONFIG:Release>>:-O2>)
add_compile_options(-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3)

add_compile_options(-fstack-protector-strong -fstack-clash-protection)
add_compile_options(-ftrivial-auto-var-init=zero)

# cf-protection (Control-Flow Enforcement, Intel/AMD shadow stack + IBT) is
# an x86 feature only; building it in on other architectures is a hard
# compiler error, not a no-op.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|i.86)$")
  add_compile_options(-fcf-protection)
endif()

# The hardened standard library mode. This build always uses libstdc++
# (Clang's default stdlib on Alpine is libstdc++ — see the UBSan note
# below). _GLIBCXX_ASSERTIONS turns on libstdc++'s own
# bounds and precondition checks (std::vector::operator[], string::at,
# and so on) at low cost. If a libc++ build is ever added, it needs
# -D_LIBCPP_HARDENING_MODE=extensive instead.
add_compile_definitions(_GLIBCXX_ASSERTIONS)

# Position-independent code/executable and full RELRO ("now" binding) on
# link, for every target.
add_compile_options(-fPIE)
add_link_options(-pie -Wl,-z,relro,-z,now)

# More flags from the OpenSSF compiler hardening guide. Each one works with
# GCC 14 and clang 19 (Debian 13) as well as Alpine's newer compilers.
# - A trailing array counts as flexible only when written `T a[]`, so
#   bounds checks see the real size of `T a[1]` and `T a[0]`.
# - The compiler may not drop a null check after a dereference, and signed
#   overflow wraps instead of letting the optimiser remove checks.
add_compile_options(-fstrict-flex-arrays=3)
add_compile_options(-fno-delete-null-pointer-checks -fno-strict-overflow)
# GCC has -Wimplicit-fallthrough from -Wextra; clang needs it by name.
add_compile_options($<$<CXX_COMPILER_ID:Clang>:-Wimplicit-fallthrough>)
# No executable stack; link only the libraries a binary uses, and only
# the ones it names itself.
add_link_options(-Wl,-z,noexecstack -Wl,--as-needed -Wl,--no-copy-dt-needed-entries)
# Return address signing and branch target checks: the aarch64 version of
# -fcf-protection.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  add_compile_options(-mbranch-protection=standard)
endif()
# Left out on purpose:
# - _GLIBCXX_DEBUG: changes the ABI of the standard containers, so it
#   does not link with Qt built without it.
# - clang -fsanitize=cfi: needs LTO and visibility work.
# - -Wunsafe-buffer-usage: fires on every index into an array or span.
# - -fno-strict-aliasing: costs speed and finds no bug; the code keeps
#   the aliasing rules, and UBSan and clang-tidy watch them.

# ---------------------------------------------------------------------------
# UBSan in the development build. No ASan on Alpine: musl's allocator layout
# does not match what ASan expects, so ASan there is unsupported. ASan runs on a glibc system instead
# (desktop/Makefile's `asan` target).
#
# HAOMA_SANITIZER picks which sanitizer a Debug build uses: "ubsan" (the
# default, works on both Alpine and Debian) or "asan" (Debian only; the
# local `asan` Makefile target refuses to run on musl before it ever reaches
# this option).
#
# Alpine ships no clang_rt sanitizer runtime package, so Clang's "full
# runtime" and "minimal runtime" UBSan builds both link GCC's libubsan
# (both compilers share one gcc install and its runtime libs). That link
# works: the binary aborts on a fault with GCC and with Clang.
#
# What a bare `-fsanitize=undefined` does NOT do is stop the program on
# the first fault: by default it prints a diagnostic and keeps running
# past the next statement. A fault must stop the run, so we add -fno-sanitize-recover=undefined: the process still prints the
# file, line and the rule that broke, then aborts (exit code 134/SIGABRT)
# instead of carrying on with values a test would otherwise accept as
# fine. -fsanitize-trap=undefined is not used: it aborts with SIGILL
# but prints nothing, which is worse for a developer reading a failed
# test. Both GCC and Clang are set the same way, so a UBSan failure in
# build/gcc-dev and build/clang-dev reads the same. ASan uses the same
# "no recovery" rule, over -fsanitize=address,undefined.
# ---------------------------------------------------------------------------

set(HAOMA_SANITIZER "ubsan" CACHE STRING
  "Sanitizer for a Debug build: ubsan (default, Alpine and Debian) or asan (Debian only)")
set_property(CACHE HAOMA_SANITIZER PROPERTY STRINGS ubsan asan)

if(NOT HAOMA_SANITIZER MATCHES "^(ubsan|asan)$")
  message(FATAL_ERROR "HAOMA_SANITIZER must be ubsan or asan, not '${HAOMA_SANITIZER}'")
endif()
if(HAOMA_SANITIZER STREQUAL "asan")
  set(HAOMA_DEV_SANITIZE_FLAGS
    -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
else()
  set(HAOMA_DEV_SANITIZE_FLAGS -fsanitize=undefined -fno-sanitize-recover=undefined)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_compile_options(${HAOMA_DEV_SANITIZE_FLAGS})
  add_link_options(${HAOMA_DEV_SANITIZE_FLAGS})
  # Compressed debug info (zlib): debug info was 83 % of the dev trees'
  # 5.7 GB. The link needs -gz too, or the linker writes it uncompressed.
  add_compile_options(-gz)
  add_link_options(-gz)
endif()

# ---------------------------------------------------------------------------
# The generated wire header. framegen reads frontend/internal/ipc/frame.go
# and writes build/generated/haoma_wire_frames.h; this custom command makes
# CMake re-run it whenever frame.go changes, so the header can never go
# stale under a build.
# ---------------------------------------------------------------------------

set(HAOMA_GENERATED_DIR "${CMAKE_SOURCE_DIR}/build/generated")
set(HAOMA_WIRE_HEADER "${HAOMA_GENERATED_DIR}/haoma_wire_frames.h")
set(HAOMA_FRAME_GO "${CMAKE_SOURCE_DIR}/../frontend/internal/ipc/frame.go")
set(HAOMA_FRAMEGEN_DIR "${CMAKE_SOURCE_DIR}/tools/framegen")
# The generator's own sources count too: a fix in framegen must rewrite
# the header, not leave the old one in place.
file(GLOB HAOMA_FRAMEGEN_SRCS CONFIGURE_DEPENDS
  "${HAOMA_FRAMEGEN_DIR}/*.go"
  "${HAOMA_FRAMEGEN_DIR}/go.mod"
  "${HAOMA_FRAMEGEN_DIR}/go.sum"
)
list(FILTER HAOMA_FRAMEGEN_SRCS EXCLUDE REGEX "_test\\.go$")

add_custom_command(
  OUTPUT "${HAOMA_WIRE_HEADER}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${HAOMA_GENERATED_DIR}"
  COMMAND go run . -frame-go "${HAOMA_FRAME_GO}" -out "${HAOMA_WIRE_HEADER}"
  WORKING_DIRECTORY "${HAOMA_FRAMEGEN_DIR}"
  DEPENDS "${HAOMA_FRAME_GO}" ${HAOMA_FRAMEGEN_SRCS}
  COMMENT "desktop: running framegen for ${HAOMA_WIRE_HEADER}"
  VERBATIM
)

add_custom_target(haoma_wire_header DEPENDS "${HAOMA_WIRE_HEADER}")

# ---------------------------------------------------------------------------
# The core library: the events map, which includes the generated
# header, the dispatcher and the timeline rules.
# The map's static_asserts run in this target, so a broken header or a
# bad table fails it and every target after it, not just a later test or
# framegen-check.
# ---------------------------------------------------------------------------

add_library(haoma_desktop_core STATIC
  src/core/events_map.cpp
  src/core/dispatcher.cpp
  src/core/dispatcher_calls.cpp
  src/core/timeline.cpp
  src/core/line_diff.cpp
  src/core/secret_text.cpp
  src/core/chat_list.cpp
  src/core/chat_details.cpp
  src/core/chats.cpp
  src/core/chat_search.cpp
  src/core/send.cpp
  src/core/calls.cpp
  src/core/video_frame.cpp
  src/core/ring.cpp
  src/core/files.cpp
  src/core/files_list.cpp
  src/core/image_decode.cpp
  src/core/withheld_text.cpp
  src/core/settings_draft.cpp
  src/core/peers.cpp
  src/core/contacts.cpp
  src/core/inherited.cpp
  src/core/inherited_words.cpp
  src/core/invitations.cpp
  src/core/invites.cpp
  src/core/invites_words.cpp
  src/core/devicelink.cpp
  src/core/devicelink_words.cpp
  src/core/devicelink_view.cpp
  src/core/devicelink_actions.cpp
  src/core/wipe.cpp
  src/core/panic_consent.cpp
  src/core/read_gate.cpp
  src/core/status.cpp
  src/core/missing_parts.cpp
  src/core/notices.cpp
  src/core/bubble_text.cpp
  src/core/styling.cpp
  src/core/links.cpp
  src/core/clipboard.cpp
  src/core/copy_text.cpp
  src/core/emoji_table.cpp
  src/core/emoji_rows.cpp
)
add_dependencies(haoma_desktop_core haoma_wire_header)
# The EFF short word list the Accept field is checked against, read
# from haoma's own copy, never a second one (invites.h LooksValid).
qt_add_resources(haoma_desktop_core "haoma_desktop_words"
  PREFIX "/words"
  BASE "${CMAKE_SOURCE_DIR}/../backend/internal/pair"
  FILES "${CMAKE_SOURCE_DIR}/../backend/internal/pair/effshort_words.txt"
)

# GCC 15.2 (Alpine) crashes in its loop vectorizer on line_diff.cpp at
# -O3 with _GLIBCXX_ASSERTIONS (an internal compiler error). Turning that one pass off for that one file avoids it.
set_source_files_properties(src/core/line_diff.cpp PROPERTIES
  COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-fno-tree-loop-vectorize>")

# The events map's static_asserts (events_map.cpp). OFF only for
# `make events-map-names`, in its own build dir, so the test builds with
# a bad table and names what fails. Every other build keeps them ON.
option(HAOMA_EVENTS_MAP_ASSERTS "Run the events map's checks as static_assert" ON)
if(NOT HAOMA_EVENTS_MAP_ASSERTS)
  target_compile_definitions(haoma_desktop_core PRIVATE HAOMA_EVENTS_MAP_NO_ASSERTS)
endif()
target_include_directories(haoma_desktop_core PUBLIC
  "${CMAKE_SOURCE_DIR}"
  "${CMAKE_SOURCE_DIR}/build"
)
target_link_libraries(haoma_desktop_core PUBLIC Qt6::Core Qt6::Gui)
target_include_directories(haoma_desktop_core SYSTEM PUBLIC ${QT_CORE_INCLUDES} ${QT_GUI_INCLUDES})

# ---------------------------------------------------------------------------
# The disk side of the cover's notes: the rules with no disk, the file
# work on a data root, the thread it runs on, and the link to the
# dispatcher. Qt Core, and Qt Gui for the picture compression.
# ---------------------------------------------------------------------------

add_library(haoma_desktop_notes STATIC
  src/notes/notes_tree.cpp
  src/notes/notes_key.cpp
  src/notes/notes_disk.cpp
  src/notes/notes_disk_attach.cpp
  src/notes/notes_worker.cpp
  src/notes/notes_link.cpp
  src/notes/notes_picture.cpp
)
target_link_libraries(haoma_desktop_notes PUBLIC haoma_desktop_core Qt6::Core Qt6::Gui)
target_include_directories(haoma_desktop_notes SYSTEM PUBLIC ${QT_CORE_INCLUDES} ${QT_GUI_INCLUDES})

# ---------------------------------------------------------------------------
# The window and the app: the themes, the stylesheets, the cover window,
# the log and settings.ini. The stylesheets are compiled in as Qt
# resources under :/styles and are never read from disk; a new .qss file
# re-runs configure through the glob and lands in the next build.
# ---------------------------------------------------------------------------

file(GLOB HAOMA_STYLESHEETS CONFIGURE_DEPENDS RELATIVE "${CMAKE_SOURCE_DIR}"
  "${CMAKE_SOURCE_DIR}/src/ui/styles/*.qss")
if(NOT HAOMA_STYLESHEETS)
  message(FATAL_ERROR "no stylesheet in src/ui/styles")
endif()

add_library(haoma_desktop_ui STATIC
  src/ui/theme/themes.cpp
  src/ui/theme/apply.cpp
  src/ui/theme/style.cpp
  src/ui/armed_search.cpp
  src/ui/passphrase_field.cpp
  src/ui/passphrase_page.cpp
  src/ui/landing_page.cpp
  src/ui/messenger/status_light.cpp
  src/ui/messenger/status_tab.cpp
  src/ui/messenger/reset_tor_dialog.cpp
  src/ui/messenger/messenger_page.cpp
  src/ui/messenger/chat_list.cpp
  src/ui/messenger/chat_marks.cpp
  src/ui/messenger/chat_header.cpp
  src/ui/messenger/call_widgets.cpp
  src/ui/messenger/video_call_view.cpp
  src/ui/messenger/chat_view_video.cpp
  src/ui/messenger/call_popups.cpp
  src/ui/messenger/call_route_popup.cpp
  src/ui/messenger/call_levels.cpp
  src/ui/messenger/messenger_calls.cpp
  src/ui/messenger/chat_details.cpp
  src/ui/messenger/contacts_tab.cpp
  src/ui/messenger/contact_page.cpp
  src/ui/messenger/linked_device_part.cpp
  src/ui/messenger/invitations_part.cpp
  src/ui/messenger/add_contact_page.cpp
  src/ui/messenger/qr_words_field.cpp
  src/ui/messenger/linked_devices_page.cpp
  src/ui/messenger/settings_page.cpp
  src/ui/messenger/wipe_block.cpp
  src/ui/messenger/panic_consent_dialog.cpp
  src/ui/messenger/security_dialogs.cpp
  src/ui/messenger/chat_view.cpp
  src/ui/messenger/chat_view_images.cpp
  src/ui/messenger/bubble_menu.cpp
  src/ui/messenger/file_dialogs.cpp
  src/ui/messenger/messenger_files.cpp
  src/ui/messenger/messenger_dialogs.cpp
  src/ui/messenger/in_window_popup.cpp
  src/ui/messenger/file_list_popup.cpp
  src/ui/messenger/paste_dir.cpp
  src/ui/messenger/image_viewer.cpp
  src/ui/messenger/attach_dialog.cpp
  src/ui/messenger/search_bar.cpp
  src/ui/messenger/section_tabs.cpp
  src/ui/messenger/compose_bar.cpp
  src/ui/messenger/emoji_picker.cpp
  src/ui/messenger/timeline_list.cpp
  src/ui/messenger/styled_text.cpp
  src/ui/messenger/link_dialog.cpp
  src/ui/messenger/style_box.cpp
  src/ui/messenger/bubble_selector.cpp
  src/ui/messenger/copy_route.cpp
  src/ui/messenger/qr_overlay.cpp
  src/ui/qr.cpp
  src/ui/cover_window.cpp
  src/ui/toolbar_icons.cpp
  src/ui/notes/format_actions.cpp
  src/ui/notes/note_banner.cpp
  src/ui/notes/note_editor.cpp
  src/ui/notes/note_editor_lumos.cpp
  src/ui/notes/note_find_bar.cpp
  src/ui/notes/notes_ask.cpp
  src/ui/notes/notes_pane.cpp
  src/ui/notes/notes_pane_attach.cpp
  src/ui/notes/notes_pane_save.cpp
  src/ui/notes/notes_pane_versions.cpp
  src/ui/notes/notes_sort_model.cpp
  src/ui/notes/notes_tree_model.cpp
  src/ui/notes/version_window.cpp
  src/app/app.cpp
  src/app/app_calls.cpp
  src/app/command_line.cpp
  src/app/binaries.cpp
  src/app/missing_parts.cpp
  src/app/idle_timer.cpp
  src/app/panic_keys.cpp
  src/app/local_settings.cpp
  src/app/log.cpp
  src/app/keeper_link.cpp
  src/app/haoma_link.cpp
  src/app/open_tabs.cpp
  src/app/single_instance.cpp
  src/app/system_events.cpp
  src/app/audio_route.cpp
  src/app/clipboard_owner.cpp
  src/app/browser.cpp
  # No .cpp of its own (one per OS): listed for AUTOMOC's signals.
  src/app/ring_out.h
  ${HAOMA_PLATFORM_SOURCES}
)
qt_add_resources(haoma_desktop_ui "haoma_desktop_styles"
  PREFIX "/styles"
  BASE "src/ui/styles"
  FILES ${HAOMA_STYLESHEETS}
)
# The phone's Font Awesome solid and brands fonts, for the call glyphs.
qt_add_resources(haoma_desktop_ui "haoma_desktop_fonts"
  PREFIX "/fonts"
  BASE "${CMAKE_SOURCE_DIR}/../mobile/Android/app/src/main/res/font"
  FILES "${CMAKE_SOURCE_DIR}/../mobile/Android/app/src/main/res/font/fa_solid.otf"
        "${CMAKE_SOURCE_DIR}/../mobile/Android/app/src/main/res/font/fa_brands.otf"
)
target_link_libraries(haoma_desktop_ui PUBLIC haoma_desktop_core haoma_desktop_notes Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::WebSockets lumos::qt ZXing::ZXing)
target_include_directories(haoma_desktop_ui SYSTEM PUBLIC
  ${QT_CORE_INCLUDES} ${QT_GUI_INCLUDES} ${QT_WIDGETS_INCLUDES} ${QT_NETWORK_INCLUDES} ${QT_WEBSOCKETS_INCLUDES}
)
if(TARGET Qt6::DBus)
  target_link_libraries(haoma_desktop_ui PUBLIC Qt6::DBus)
  target_include_directories(haoma_desktop_ui SYSTEM PUBLIC ${QT_DBUS_INCLUDES})
endif()
# PipeWire's headers trip our warnings too: SYSTEM, as Qt's.
if(TARGET PkgConfig::PIPEWIRE)
  target_link_libraries(haoma_desktop_ui PUBLIC PkgConfig::PIPEWIRE)
  target_include_directories(haoma_desktop_ui SYSTEM PUBLIC ${PIPEWIRE_INCLUDE_DIRS})
endif()

# The self-destruct trace (src/dev/trace.h): Debug builds only. A release
# build has neither its source nor HAOMA_DEBUG_TRACE, and release-check
# fails when nm finds a haoma::desktop::dev symbol in it.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  if(WIN32)
    target_sources(haoma_desktop_ui PRIVATE src/dev/trace_windows.cpp)
  else()
    target_sources(haoma_desktop_ui PRIVATE src/dev/trace_unix.cpp)
  endif()
  target_compile_definitions(haoma_desktop_ui PRIVATE HAOMA_DEBUG_TRACE)
endif()

# What --version prints; the Makefile passes the same string the Go
# binaries get. Only main.cpp reads it, so a new value rebuilds one file.
set(HAOMA_NOTES_VERSION "dev" CACHE STRING "The version haoma-notes --version prints")
add_executable(haoma-notes src/app/main.cpp)
target_compile_definitions(haoma-notes PRIVATE HAOMA_NOTES_VERSION="${HAOMA_NOTES_VERSION}")
target_link_libraries(haoma-notes PRIVATE haoma_desktop_ui)

# ---------------------------------------------------------------------------
# The core's test executables, one per QtTest class (QTEST_MAIN runs one
# class). QtTest needs a display backend by default; QT_QPA_PLATFORM=
# offscreen (set by the Makefile's `test` target, and also by the CTest
# environment property below) keeps it off any real display.
# ---------------------------------------------------------------------------

enable_testing()

# Every test runs with -silent: a run prints its failures and totals,
# not each PASS and each debug line (a full run printed about 470 KB).
# For the whole output, run the binary by hand without -silent.

# The wire corpus: the frames the haoma daemon writes for the phone's
# tests. corpus_test replays them; the driver reads `haoma @<fixture>`
# from it. A missing dir fails the test, it never skips.
get_filename_component(HAOMA_WIRE_CORPUS_DIR
  "${CMAKE_SOURCE_DIR}/../mobile/Android/app/src/test/resources/wire-corpus" ABSOLUTE)

foreach(test_name IN ITEMS haoma_desktop_core_test haoma_desktop_dispatcher_test haoma_desktop_timeline_test
                           haoma_desktop_screens_test haoma_desktop_corpus_test haoma_desktop_secret_text_test
                           haoma_desktop_chat_list_test haoma_desktop_bubble_text_test haoma_desktop_chats_test
                           haoma_desktop_read_gate_test haoma_desktop_chat_search_test haoma_desktop_send_test
                           haoma_desktop_styling_test haoma_desktop_links_test haoma_desktop_copy_text_test
                           haoma_desktop_settings_draft_test haoma_desktop_contacts_test
                           haoma_desktop_inherited_test haoma_desktop_invites_test
                           haoma_desktop_invitations_test haoma_desktop_devicelink_test
                           haoma_desktop_wipe_test haoma_desktop_reply_test haoma_desktop_edit_test
                           haoma_desktop_files_test haoma_desktop_image_decode_test
                           haoma_desktop_send_file_test haoma_desktop_calls_test
                           haoma_desktop_calls_live_test haoma_desktop_calls_video_test
                           haoma_desktop_ring_test
                           haoma_desktop_video_frame_test haoma_desktop_notices_test)
  if(test_name STREQUAL "haoma_desktop_core_test")
    add_executable(${test_name} test/events_map_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_dispatcher_test")
    add_executable(${test_name} test/dispatcher_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_secret_text_test")
    add_executable(${test_name} test/secret_text_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_chat_list_test")
    add_executable(${test_name} test/chat_list_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_bubble_text_test")
    add_executable(${test_name} test/bubble_text_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_chats_test")
    add_executable(${test_name} test/chats_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_read_gate_test")
    add_executable(${test_name} test/read_gate_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_chat_search_test")
    add_executable(${test_name} test/chat_search_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_send_test")
    add_executable(${test_name} test/send_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_styling_test")
    add_executable(${test_name} test/styling_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_links_test")
    add_executable(${test_name} test/links_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_copy_text_test")
    add_executable(${test_name} test/copy_text_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_contacts_test")
    add_executable(${test_name} test/contacts_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_inherited_test")
    add_executable(${test_name} test/inherited_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_invites_test")
    add_executable(${test_name} test/invites_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_invitations_test")
    add_executable(${test_name} test/invitations_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_devicelink_test")
    add_executable(${test_name} test/devicelink_rig.h test/devicelink_test.cpp test/devicelink_actions_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_wipe_test")
    add_executable(${test_name} test/wipe_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_reply_test")
    add_executable(${test_name} test/reply_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_edit_test")
    add_executable(${test_name} test/edit_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_files_test")
    add_executable(${test_name} test/files_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_calls_test")
    add_executable(${test_name} test/calls_rig.h test/calls_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_calls_live_test")
    add_executable(${test_name} test/calls_rig.h test/calls_live_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_calls_video_test")
    add_executable(${test_name} test/calls_rig.h test/calls_video_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_ring_test")
    add_executable(${test_name} test/calls_rig.h test/ring_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_video_frame_test")
    add_executable(${test_name} test/video_frame_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_notices_test")
    add_executable(${test_name} test/notices_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_send_file_test")
    add_executable(${test_name} test/send_file_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_image_decode_test")
    add_executable(${test_name} test/image_decode_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_settings_draft_test")
    add_executable(${test_name} test/settings_draft_rig.h test/settings_draft_test.cpp
                                test/settings_draft_haoma_test.cpp test/settings_draft_security_test.cpp
                                test/settings_draft_tor_test.cpp test/settings_draft_preset_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_screens_test")
    add_executable(${test_name} test/screens_test.cpp)
  elseif(test_name STREQUAL "haoma_desktop_corpus_test")
    add_executable(${test_name} test/corpus_test.cpp)
    target_compile_definitions(${test_name} PRIVATE HAOMA_WIRE_CORPUS_DIR="${HAOMA_WIRE_CORPUS_DIR}")
  else()
    add_executable(${test_name} test/timeline_test.cpp)
  endif()
  target_link_libraries(${test_name} PRIVATE
    haoma_desktop_core
    Qt6::Core
    Qt6::Test
  )
  target_include_directories(${test_name} SYSTEM PRIVATE
    ${QT_CORE_INCLUDES} ${QT_TEST_INCLUDES}
  )
  add_test(NAME ${test_name} COMMAND ${test_name} -silent)
  set_tests_properties(${test_name} PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )
endforeach()

# The disk side's tests: the rules with no disk, the file work on a
# temporary dir, and the thread; and the line diff. None waits on a
# real clock; the line diff's speed test reads one, with a wide bound
# that check-mem turns off (HAOMA_UNDER_VALGRIND). notes_disk_test is
# one test class split by area over several sources.
set(NOTES_DISK_TEST_SOURCES
    test/notes_disk_rig.h test/notes_disk_test.cpp test/notes_disk_attach_test.cpp)
foreach(test_name IN ITEMS haoma_desktop_notes_tree_test haoma_desktop_notes_disk_test
                           haoma_desktop_notes_worker_test haoma_desktop_line_diff_test
                           haoma_desktop_notes_picture_test)
  string(REGEX REPLACE "^haoma_desktop_(.*)$" "test/\\1.cpp" test_source "${test_name}")
  if(test_name STREQUAL "haoma_desktop_notes_disk_test")
    set(test_source ${NOTES_DISK_TEST_SOURCES})
  endif()
  add_executable(${test_name} ${test_source})
  target_link_libraries(${test_name} PRIVATE haoma_desktop_notes Qt6::Core Qt6::Test)
  target_include_directories(${test_name} SYSTEM PRIVATE ${QT_CORE_INCLUDES} ${QT_TEST_INCLUDES})
  add_test(NAME ${test_name} COMMAND ${test_name} -silent)
  set_tests_properties(${test_name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# The window's tests. theme_test reads the client's sources to find
# colour values outside the themes file. window_test is one binary with
# one test class per area, each in its own source, so a new test
# rebuilds and tidies only its area; its header carries Q_OBJECT, so it
# is listed for moc.
set(WINDOW_TEST_SOURCES
    test/window_rig.h test/window_rig.cpp test/window_view_test.cpp test/window_tree_test.cpp
    test/window_attach_test.cpp test/window_app_test.cpp test/window_save_test.cpp
    test/window_changed_test.cpp test/window_close_test.cpp test/window_version_test.cpp
    test/window_arm_test.cpp test/window_passphrase_test.cpp test/window_messenger_test.cpp
    test/window_timeline_test.cpp test/window_compose_test.cpp test/window_emoji_test.cpp
    test/window_lock_test.cpp test/window_read_gate_test.cpp test/window_header_test.cpp
    test/window_search_test.cpp test/window_details_test.cpp test/window_send_test.cpp
    test/window_links_test.cpp test/window_copy_test.cpp test/window_settings_test.cpp
    test/window_security_test.cpp test/window_settings_sections_test.cpp test/window_contacts_test.cpp
    test/window_linked_test.cpp test/window_invites_test.cpp test/window_linked_devices_test.cpp
    test/window_invitations_test.cpp test/window_wipe_test.cpp test/window_actions_test.cpp
    test/window_react_test.cpp test/window_delete_test.cpp test/window_files_test.cpp
    test/window_images_test.cpp test/window_send_file_test.cpp test/window_status_tab_test.cpp
    test/window_calls_test.cpp test/window_call_marks_test.cpp test/window_video_test.cpp
    test/window_file_list_test.cpp test/window_notices_test.cpp)
foreach(test_name IN ITEMS haoma_desktop_theme_test haoma_desktop_log_test haoma_desktop_window_test
                           haoma_desktop_notes_model_test haoma_desktop_note_editor_test
                           haoma_desktop_lumos_note_editor_test
                           haoma_desktop_open_tabs_test haoma_desktop_keeper_link_test
                           haoma_desktop_haoma_link_test
                           haoma_desktop_command_line_test haoma_desktop_passphrase_field_test
                           haoma_desktop_emoji_test haoma_desktop_idle_timer_test haoma_desktop_panic_keys_test
                           haoma_desktop_single_instance_test haoma_desktop_qr_test
                           haoma_desktop_audio_route_test haoma_desktop_calls_route_test
                           haoma_desktop_paste_dir_test haoma_desktop_missing_parts_test)
  string(REGEX REPLACE "^haoma_desktop_(.*)$" "test/\\1.cpp" test_source "${test_name}")
  if(test_name STREQUAL "haoma_desktop_window_test")
    set(test_source ${WINDOW_TEST_SOURCES})
  endif()
  add_executable(${test_name} ${test_source})
  target_compile_definitions(${test_name} PRIVATE HAOMA_DESKTOP_SRC_DIR="${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(${test_name} PRIVATE haoma_desktop_ui Qt6::Test)
  target_include_directories(${test_name} SYSTEM PRIVATE ${QT_TEST_INCLUDES})
  add_test(NAME ${test_name} COMMAND ${test_name} -silent)
  set_tests_properties(${test_name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
# audio_route_pw_test (src/app/audio_route_pw.h): Linux only, as
# audio_route_pw.cpp, which it links through haoma_desktop_ui.
if(HAOMA_OS STREQUAL "linux")
  add_executable(haoma_desktop_audio_route_pw_test test/audio_route_pw_test.cpp)
  target_compile_definitions(haoma_desktop_audio_route_pw_test PRIVATE
    HAOMA_DESKTOP_SRC_DIR="${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(haoma_desktop_audio_route_pw_test PRIVATE haoma_desktop_ui Qt6::Test)
  target_include_directories(haoma_desktop_audio_route_pw_test SYSTEM PRIVATE ${QT_TEST_INCLUDES})
  add_test(NAME haoma_desktop_audio_route_pw_test COMMAND haoma_desktop_audio_route_pw_test -silent)
  set_tests_properties(haoma_desktop_audio_route_pw_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The video reader's loop over a socket pair (video_reader_linux.cpp).
  add_executable(haoma_desktop_video_reader_test test/video_reader_test.cpp)
  target_link_libraries(haoma_desktop_video_reader_test PRIVATE haoma_desktop_ui Qt6::Test)
  target_include_directories(haoma_desktop_video_reader_test SYSTEM PRIVATE ${QT_TEST_INCLUDES})
  add_test(NAME haoma_desktop_video_reader_test COMMAND haoma_desktop_video_reader_test -silent)
  set_tests_properties(haoma_desktop_video_reader_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
# The Linux system events over a private dbus-daemon the test starts.
if(TARGET Qt6::DBus)
  add_executable(haoma_desktop_system_events_test test/system_events_test.cpp)
  target_link_libraries(haoma_desktop_system_events_test PRIVATE haoma_desktop_ui Qt6::DBus Qt6::Test)
  target_include_directories(haoma_desktop_system_events_test SYSTEM PRIVATE ${QT_TEST_INCLUDES})
  add_test(NAME haoma_desktop_system_events_test COMMAND haoma_desktop_system_events_test -silent)
  set_tests_properties(haoma_desktop_system_events_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # The call's banner (ring_out_linux.cpp) on the same private bus.
  add_executable(haoma_desktop_ring_out_test test/ring_out_test.cpp)
  target_link_libraries(haoma_desktop_ring_out_test PRIVATE haoma_desktop_ui Qt6::DBus Qt6::Test)
  target_include_directories(haoma_desktop_ring_out_test SYSTEM PRIVATE ${QT_TEST_INCLUDES})
  add_test(NAME haoma_desktop_ring_out_test COMMAND haoma_desktop_ring_out_test -silent)
  set_tests_properties(haoma_desktop_ring_out_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
# The window test's main fails unless it runs one area per
# window_*_test.cpp on disk: a source lost from the list above, or one
# with no kArea, would otherwise drop its tests with every check green.
file(GLOB WINDOW_AREA_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/test/window_*_test.cpp)
list(LENGTH WINDOW_AREA_FILES WINDOW_AREA_COUNT)
target_compile_definitions(haoma_desktop_window_test PRIVATE HAOMA_WINDOW_AREAS=${WINDOW_AREA_COUNT})

# The screenshots: the messenger with stub rows, one PNG
# per theme. One area on the window test's main; built with the others
# but never listed for ctest: `make screens` runs it.
add_executable(haoma_desktop_shots_test
  test/window_rig.h test/window_rig.cpp test/window_messenger_rig.h test/window_settings_rig.h
  test/shots_test.cpp)
target_compile_definitions(haoma_desktop_shots_test PRIVATE
  HAOMA_DESKTOP_SRC_DIR="${CMAKE_SOURCE_DIR}/src" HAOMA_WINDOW_AREAS=1)
target_link_libraries(haoma_desktop_shots_test PRIVATE haoma_desktop_ui Qt6::Test)
target_include_directories(haoma_desktop_shots_test SYSTEM PRIVATE ${QT_TEST_INCLUDES})

# The end to end test: the real App with the real keeper. It is built
# with the others but never listed for ctest: it needs a run dir with
# the binaries, and Chutney for the cases that reach Tor. Its class is in
# e2e_rig.h, listed for moc.
add_executable(haoma_desktop_e2e_test test/e2e_rig.h test/e2e_test.cpp test/e2e_peer_test.cpp
               test/e2e_credentials_test.cpp test/e2e_erase_test.cpp test/e2e_calls_test.cpp)
target_link_libraries(haoma_desktop_e2e_test PRIVATE haoma_desktop_ui Qt6::Test)
target_include_directories(haoma_desktop_e2e_test SYSTEM PRIVATE ${QT_TEST_INCLUDES})

# ---------------------------------------------------------------------------
# The script hook: a development build reads a scenario of events and
# checks on standard input. A release build has none of it. The guards:
# - only haoma_desktop_dev and the driver get the define
#   HAOMA_DEV_SCRIPT, and each of their sources stops with #error
#   without it; the core never gets it;
# - this option is OFF unless the command line turns it on (the
#   Makefile's build-dev and asan do; its build turns it OFF);
# - configure stops when it is ON in any build but Debug;
# - the Makefile's release-check fails when nm finds a haoma::desktop::dev
#   symbol in the release build's outputs.
# ---------------------------------------------------------------------------

option(HAOMA_DEV_SCRIPT "Build the script hook and its driver (development builds only)" OFF)
if(HAOMA_DEV_SCRIPT AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
  message(FATAL_ERROR "HAOMA_DEV_SCRIPT is ON in a ${CMAKE_BUILD_TYPE} build: the script hook is for "
                      "development builds only")
endif()

if(HAOMA_DEV_SCRIPT)
  add_library(haoma_desktop_dev STATIC src/dev/script.cpp src/dev/script_parse.cpp src/dev/script_runner.cpp)
  target_compile_definitions(haoma_desktop_dev PRIVATE HAOMA_DEV_SCRIPT)
  # The notes library for the disk backend's key rule, which the driver
  # runs with its own clock and digits.
  target_link_libraries(haoma_desktop_dev PUBLIC haoma_desktop_core haoma_desktop_notes Qt6::Core)

  add_executable(haoma-desktop-drive src/dev/drive_main.cpp)
  target_compile_definitions(haoma-desktop-drive PRIVATE
    HAOMA_DEV_SCRIPT HAOMA_WIRE_CORPUS_DIR="${HAOMA_WIRE_CORPUS_DIR}")
  target_link_libraries(haoma-desktop-drive PRIVATE haoma_desktop_dev Qt6::Core)

  # The driver's own test: bad scenarios that must fail, each for its
  # own reason.
  add_executable(haoma_desktop_drive_test test/drive_test.cpp)
  target_compile_definitions(haoma_desktop_drive_test PRIVATE HAOMA_WIRE_CORPUS_DIR="${HAOMA_WIRE_CORPUS_DIR}")
  target_link_libraries(haoma_desktop_drive_test PRIVATE haoma_desktop_dev Qt6::Core Qt6::Test)
  target_include_directories(haoma_desktop_drive_test SYSTEM PRIVATE ${QT_CORE_INCLUDES} ${QT_TEST_INCLUDES})
  add_test(NAME haoma_desktop_drive_test COMMAND haoma_desktop_drive_test -silent)
  set_tests_properties(haoma_desktop_drive_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  # One ctest test per scenario file. CONFIGURE_DEPENDS checks the glob
  # at every build, so a new scenario file re-runs configure and gets
  # its test at the next build.
  file(GLOB HAOMA_SCENARIOS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/test/scenarios/*.scenario")
  if(NOT HAOMA_SCENARIOS)
    message(FATAL_ERROR "no scenario in test/scenarios")
  endif()
  foreach(scenario IN LISTS HAOMA_SCENARIOS)
    get_filename_component(scenario_name "${scenario}" NAME_WE)
    add_test(NAME scenario_${scenario_name}
      COMMAND /bin/sh -c "exec \"$0\" < \"$1\"" $<TARGET_FILE:haoma-desktop-drive> "${scenario}")
  endforeach()
endif()
