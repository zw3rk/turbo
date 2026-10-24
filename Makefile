## turbo — Turbo C IDE: native terminal app and browser preview.
## Sole entry point: nix develop -c make <target>
##
## The timui.h library is a pinned dependency (flake input `timui`); the dev
## shell exports TIMUI_SRC = the pinned input's store path. Every consumer
## compile reads the dependency's generated RELEASE headers from
## build/timui-release — never a sibling checkout, never the input's include/
## tree directly. `make help` lists targets; TIMUI_SRC must be set for
## anything except `help`.

# ============================================================================
# 1. CONFIG — toolchain · directories · pinned dependency
# ============================================================================

.DEFAULT_GOAL := help

# One shell per recipe: each asserted command controls target failure, like
# the upstream timui.h build this repository was exported from.
SHELL       := bash
.SHELLFLAGS := -eu -o pipefail -c

CC        ?= cc
UNAME_S   := $(shell uname -s)
POSIX_CFLAGS :=
ifeq ($(UNAME_S),Linux)
  POSIX_CFLAGS := -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700
endif
CFLAGS     ?= -std=c99 $(POSIX_CFLAGS) -Wall -Wextra -Wpedantic -Werror=vla -O2 -pthread
TESTCFLAGS ?= -std=c99 $(POSIX_CFLAGS) -Wall -Wextra -Wpedantic -Werror=vla -O0 -g -pthread
SAN        ?= address
SANENV     :=
ifeq ($(UNAME_S),Darwin)
  # Sanitizer runtimes must come from the active Xcode toolchain on Darwin;
  # normal builds still use the nix compiler selected by CC.
  SANCC ?= /usr/bin/clang
  SANENV := env -u DEVELOPER_DIR -u SDKROOT
else
  SANCC ?= $(CC)
endif
UBSAN_FATAL := -fno-sanitize-recover=undefined
SANRUNENV   := UBSAN_OPTIONS=print_stacktrace=1

BLDDIR := build
WWWDIR := www
TSTDIR := tests
WEBDIR := web

# --- Pinned timui.h dependency ---------------------------------------------
# Declared dependency surface (the only input paths this build may read):
#   include/timui.h, include/timui_borland.h (+ the src sections they inline),
#   tools/amalgamate.c, tools/vt_render*, tools/vt_gif* (+ tools/vendor),
#   examples/borland_editor.c (the retained harness example), web/runtime
#   (refresh source for the vendored runtime). Anything else is undeclared.
TIMUI_REL_DIR := $(BLDDIR)/timui-release
TIMUI_REQUIRE = test -n "$$TIMUI_SRC" || { printf '%s\n' \
  'TIMUI_SRC is not set: run `nix develop -c make <target>` (pinned dependency)' \
  'or pass `make TIMUI_SRC=/path/to/timui.h <target>` for development.' >&2; exit 1; }

TIMUI_APP_HEADERS := $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h
APP_WEB_SOURCES   := $(wildcard $(WEBDIR)/*.js) $(WEBDIR)/index.html $(WEBDIR)/terminal.css
RUNTIME_SRC_DIR   := $(WEBDIR)/runtime
FMT_SRCS          := $(wildcard *.h) $(wildcard $(TSTDIR)/*.c) $(wildcard $(TSTDIR)/*.h) \
                     $(wildcard $(TSTDIR)/regression/*.c)

ifneq ($(strip $(TIMUI_SRC)),)
TIMUI_INCDIR    := $(TIMUI_SRC)/include
TIMUI_TOOLDIR   := $(TIMUI_SRC)/tools
TIMUI_LIB_SECTIONS := $(TIMUI_SRC)/src/timui_int.h $(wildcard $(TIMUI_SRC)/src/timui_*.c) \
                      $(TIMUI_SRC)/tools/vendor/stb_image.h
TIMUI_BORLAND_SECTIONS := $(patsubst ../%,$(TIMUI_SRC)/%,$(shell sed -n \
  's/^\#include "\(\.\.\/src\/borland\/[^" ]*\)".*/\1/p' $(TIMUI_INCDIR)/timui_borland.h))
TIMUI_HEADERS   := $(TIMUI_REL_DIR)/timui.h $(TIMUI_REL_DIR)/timui_borland.h
TIMUI_VT_VENDOR := $(TIMUI_TOOLDIR)/vendor/stb_image_write.h \
                   $(TIMUI_TOOLDIR)/vendor/stb_image_resize2.h \
                   $(TIMUI_TOOLDIR)/vendor/msf_gif.h \
                   $(TIMUI_TOOLDIR)/vendor/stb_truetype.h \
                   $(TIMUI_TOOLDIR)/vendor/emoji_atlas.h \
                   $(TIMUI_TOOLDIR)/vendor/vt_font_cjk.h \
                   $(TIMUI_TOOLDIR)/vendor/vt_font_ttf.h
endif

# Consumer include path: ONLY the dependency's generated release headers.
TIMUI_INCLUDE := -I$(TIMUI_REL_DIR)

# --- Web preview ------------------------------------------------------------
EMCC            ?= emcc
TURBO_WEB_PORT  ?= 8000
TURBO_WEB_DIR   := $(BLDDIR)/turbo-web
TURBO_WEB_DEFS  := -DTURBO_C_NO_HOST -DTIMUI_IMPLEMENTATION \
  -DTIMUI_BORLAND_IMPLEMENTATION -DTIMUI_NO_THREADS -DTIMUI_NO_IMAGES
TURBO_WEB_FLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror=vla \
  -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
  -Wno-unused-function $(TIMUI_INCLUDE) -I. $(TURBO_WEB_DEFS) --no-entry \
  -sENVIRONMENT=web -sMODULARIZE=1 -sEXPORT_NAME=TurboC \
  -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=0 -sSTACK_SIZE=1048576 -sFORCE_FILESYSTEM=1 \
  '-sEXPORTED_FUNCTIONS=["_turbo_c_start","_turbo_c_frame","_turbo_c_input","_turbo_c_resize","_turbo_c_snapshot","_turbo_c_stop","_malloc","_free"]' \
  '-sEXPORTED_RUNTIME_METHODS=["FS","HEAPU8","HEAPU32"]'

.PHONY: help build run-turbo-c release-headers runtime-refresh fmt fmt-check check check-app-native \
  check-app-san check-turbo-c-web-js www-turbo www-turbo-debug www-turbo-static www-runtime \
  www-turbo-single www-turbo-single-debug check-www-sync serve-turbo-c-web

# ============================================================================
# 2. PINNED DEPENDENCY — release headers · VT render tools · runtime refresh
# ============================================================================

$(BLDDIR)/amalgamate: $(if $(TIMUI_SRC),$(TIMUI_SRC)/tools/amalgamate.c)
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) $(TIMUI_SRC)/tools/amalgamate.c -o $@

# Release headers are BUILT from the pinned input with the input's own
# amalgamator: flat, self-contained timui.h + timui_borland.h equivalent to
# the upstream release artifact. Consumer TUs define TIMUI_IMPLEMENTATION /
# TIMUI_BORLAND_IMPLEMENTATION and get the implementation from these headers,
# so no input src file is ever compiled or included directly.
$(TIMUI_REL_DIR)/timui.h: $(BLDDIR)/amalgamate $(if $(TIMUI_SRC),$(TIMUI_INCDIR)/timui.h $(TIMUI_LIB_SECTIONS))
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(BLDDIR)/amalgamate $(TIMUI_INCDIR)/timui.h $@
$(TIMUI_REL_DIR)/timui_borland.h: $(BLDDIR)/amalgamate $(if $(TIMUI_SRC),$(TIMUI_INCDIR)/timui_borland.h $(TIMUI_BORLAND_SECTIONS))
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(BLDDIR)/amalgamate $(TIMUI_INCDIR)/timui_borland.h $@
release-headers: $(TIMUI_HEADERS) ## Build the pinned dependency's release headers into build/timui-release

# Real-cell VT renderers for the PTY lanes, built from the input's declared tools.
$(BLDDIR)/vt_render: $(if $(TIMUI_SRC),$(TIMUI_TOOLDIR)/vt_render.c $(TIMUI_TOOLDIR)/vt_memory.h $(TIMUI_TOOLDIR)/vt_params.h)
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) $(TIMUI_TOOLDIR)/vt_render.c -o $@
$(BLDDIR)/vt_gif: $(if $(TIMUI_SRC),$(TIMUI_TOOLDIR)/vt_gif.c $(TIMUI_TOOLDIR)/vt_gif_io.h $(TIMUI_TOOLDIR)/vt_memory.h \
                  $(TIMUI_TOOLDIR)/vt_params.h $(TIMUI_VT_VENDOR))
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(CC) -std=c99 -O2 -Wall -Wno-unused-function $(TIMUI_TOOLDIR)/vt_gif.c -o $@ -lm

# The retained timui.h example doubles as the app-model PTY harness; its
# source comes from the declared input and compiles against this repo's app
# headers and the pinned release headers.
$(BLDDIR)/borland_editor: $(TIMUI_HEADERS) $(TIMUI_APP_HEADERS) $(if $(TIMUI_SRC),$(TIMUI_SRC)/examples/borland_editor.c)
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $@

# The generic web runtime is vendored under web/runtime at export (versioned
# by the pin at export time). This target re-copies it from the declared
# input when the pin moves; never edit web/runtime by hand.
runtime-refresh: ## Refresh the vendored web runtime from the pinned timui input
	$(TIMUI_REQUIRE)
	@test -d "$(TIMUI_SRC)/web/runtime" || { printf '%s\n' "$(TIMUI_SRC)/web/runtime is missing from the input"; exit 1; }
	@cp $(TIMUI_SRC)/web/runtime/*.js $(RUNTIME_SRC_DIR)/
	@printf 'runtime refreshed from %s\n' "$(TIMUI_SRC)/web/runtime"

# ============================================================================
# 3. NATIVE APP — build · run
# ============================================================================

$(BLDDIR)/turbo_c: turbo_c.c $(TIMUI_APP_HEADERS) $(TIMUI_HEADERS)
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) $(TIMUI_INCLUDE) -I. turbo_c.c -o $@
build: $(BLDDIR)/turbo_c ## Build the native IDE executable
run-turbo-c: $(BLDDIR)/turbo_c ## Run the C IDE (BORLAND_ARGS=flags/path)
	@./$(BLDDIR)/turbo_c $(BORLAND_ARGS)
check-help: $(BLDDIR)/turbo_c ## Run the IDE's --help control
	@./$(BLDDIR)/turbo_c --help > $(BLDDIR)/turbo_c.help
	@test -s $(BLDDIR)/turbo_c.help
	@grep -q "Turbo" $(BLDDIR)/turbo_c.help

fmt: ## Format the application sources and their tests
	@clang-format -i $(FMT_SRCS)
fmt-check: ## Fail if any application source drifts from clang-format
	@clang-format --dry-run --Werror $(FMT_SRCS)

# ============================================================================
# 4. NATIVE TEST LANES — app-owned C and PTY suites over the pinned headers
# ============================================================================
# `check-borland-*` names are historical (the app drives the optional Borland
# workbench library); they are the application's own suites.

BORLAND_SAMPLE_FILES := turbo_c.c borland_sample.h borland_sample_effects.h \
  borland_sample_help.h borland_sample_search.h borland_sample_demo.h \
  borland_sample_file.h borland_sample_policy.h borland_sample_menus.h \
  borland_sample_run.h turbo_c_run_adapter.h turbo_c_adapter.h \
  borland_sample_save_as.h borland_sample_tool.h borland_sample_dock.h \
  borland_sample_intelligence.h
BORLAND_SAMPLE_DEPS := $(TIMUI_HEADERS) $(TIMUI_APP_HEADERS)

.PHONY: check-borland-turbo-c check-borland-turbo-c-drain check-borland-turbo-c-drain-c11
check-borland-turbo-c: check-borland-turbo-c-drain check-borland-turbo-c-drain-c11 $(TSTDIR)/test_turbo_c_adapter.c ## Qualify sample CC argv, bounded compiler jobs and snapshot saves
	@mkdir -p $(BLDDIR)/borland
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/test_turbo_c_adapter.c -o $(BLDDIR)/borland/test_turbo_c_adapter
	@timeout 30 $(BLDDIR)/borland/test_turbo_c_adapter
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TSTDIR)/test_turbo_c_adapter.c -o $(BLDDIR)/borland/test_turbo_c_adapter_c11
	@timeout 30 $(BLDDIR)/borland/test_turbo_c_adapter_c11
check-borland-turbo-c-drain: turbo_c_adapter.h $(TSTDIR)/regression/test_turbo_c_drain_bounds.c ## Check observed EOF and deterministic bounded pipe close (C99)
	@mkdir -p $(BLDDIR)/borland
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/regression/test_turbo_c_drain_bounds.c -o $(BLDDIR)/borland/turbo_c_drain
	@timeout 30 $(BLDDIR)/borland/turbo_c_drain
check-borland-turbo-c-drain-c11: turbo_c_adapter.h $(TSTDIR)/regression/test_turbo_c_drain_bounds.c ## Check EOF and bounded drain in strict C11
	@mkdir -p $(BLDDIR)/borland
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TSTDIR)/regression/test_turbo_c_drain_bounds.c -o $(BLDDIR)/borland/turbo_c_drain_c11
	@timeout 30 $(BLDDIR)/borland/turbo_c_drain_c11

.PHONY: check-turbo-c-web-edit check-turbo-c-web-native
TURBO_WEB_HOST_TEST_DEPS := $(BORLAND_SAMPLE_DEPS) $(wildcard turbo_c_web*.h)
check-turbo-c-web-edit: $(TURBO_WEB_HOST_TEST_DEPS) $(TSTDIR)/test_turbo_web_edit.c ## Check atomic native edits, owner guards and public pack rejection (C99/C11)
	@mkdir -p $(TURBO_WEB_DIR)/native
	@set -eu; for std in c99 c11; do \
	  timeout 120 $(CC) $(filter-out -std=c99 -pthread,$(TESTCFLAGS)) -std=$$std \
	    -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. \
	    $(TSTDIR)/test_turbo_web_edit.c -o $(TURBO_WEB_DIR)/native/edit-$$std; \
	  timeout 30 $(TURBO_WEB_DIR)/native/edit-$$std; \
	done
check-turbo-c-web-native: check-turbo-c-web-edit $(TURBO_WEB_HOST_TEST_DEPS) ## Check no-host boundaries and the real web session without a tty (C99/C11)
	@mkdir -p $(TURBO_WEB_DIR)/native
	@set -eu; for std in c99 c11; do \
	  timeout 120 $(CC) $(filter-out -std=c99 -pthread,$(TESTCFLAGS)) -std=$$std \
	    -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. \
	    $(TSTDIR)/test_turbo_c_web_no_host.c -o $(TURBO_WEB_DIR)/native/no_host-$$std; \
	  timeout 30 $(TURBO_WEB_DIR)/native/no_host-$$std; \
	  timeout 120 $(CC) $(filter-out -std=c99 -pthread,$(TESTCFLAGS)) -std=$$std \
	    -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. \
	    $(TSTDIR)/test_turbo_c_web_session.c -o $(TURBO_WEB_DIR)/native/session-$$std; \
	  timeout 30 $(TURBO_WEB_DIR)/native/session-$$std; \
	  timeout 120 $(CC) $(filter-out -std=c99 -pthread,$(TESTCFLAGS)) -std=$$std \
	    -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. \
	    $(TSTDIR)/test_turbo_c_native_option.c -o $(TURBO_WEB_DIR)/native/native-option-$$std; \
	  timeout 30 $(TURBO_WEB_DIR)/native/native-option-$$std; \
	done

.PHONY: check-turbo-help-docks
check-turbo-help-docks: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/test_turbo_help_docks.c $(TSTDIR)/sample_native_fixture.h ## Check floating Turbo Help across docks and horizontal scrolling
	@mkdir -p $(BLDDIR)/borland
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) -I. $(TSTDIR)/test_turbo_help_docks.c -o $(BLDDIR)/borland/turbo_help_docks
	@timeout 30 $(BLDDIR)/borland/turbo_help_docks

.PHONY: check-borland-sample-barriers check-borland-sample-transactions check-borland-sample-config
.PHONY: check-borland-sample-policy check-borland-sample-file
check-borland-sample-barriers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_barrier.c $(TSTDIR)/sample_native_fixture.h ## Check accepted and rejected app barriers without geometry-epoch replay
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_barrier.c -o $(BLDDIR)/borland/samples/test_sample_barrier
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_barrier
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_barrier.c -o $(BLDDIR)/borland/samples/test_sample_barrier_c11
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_barrier_c11
check-borland-sample-transactions: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/test_sample_transactions.c ## Check actual public consumed-paste refusal/settlement retry without input replay
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_transactions.c -o $(BLDDIR)/borland/samples/test_sample_transactions
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_transactions
check-borland-sample-config: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/test_sample_config.py ## Verify native samples without images/threads and explicit NO_EDITOR refusals
	@mkdir -p $(BLDDIR)/borland/samples-config
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $(BLDDIR)/borland/samples-config/borland_editor_lean
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. turbo_c.c -o $(BLDDIR)/borland/samples-config/turbo_c_lean
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror -DTIMUI_BORLAND_NO_EDITOR $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $(BLDDIR)/borland/samples-config/borland_editor_no_editor
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror -DTIMUI_BORLAND_NO_EDITOR $(TIMUI_INCLUDE) -I. turbo_c.c -o $(BLDDIR)/borland/samples-config/turbo_c_no_editor
	@timeout 30 python3 $(TSTDIR)/test_sample_config.py --build $(BLDDIR)/borland/samples-config
check-borland-sample-policy: borland_sample_policy.h turbo_c_adapter.h $(TSTDIR)/test_sample_policy.c $(TIMUI_HEADERS) ## Check strict sample arguments and printable compiler text boundaries
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_policy.c -o $(BLDDIR)/borland/samples/test_sample_policy
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_policy
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_policy.c -o $(BLDDIR)/borland/samples/test_sample_policy_c11
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_policy_c11
check-borland-sample-file: borland_sample_file.h turbo_c_adapter.h $(TSTDIR)/test_sample_file.c ## Check exact bounded sample file reads and unsupported path refusals
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/test_sample_file.c -o $(BLDDIR)/borland/samples/test_sample_file
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_file
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TSTDIR)/test_sample_file.c -o $(BLDDIR)/borland/samples/test_sample_file_c11
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_file_c11

.PHONY: check-borland-samples
check-borland-samples: check-borland-sample-barriers check-borland-sample-file check-borland-sample-policy check-borland-sample-transactions check-borland-sample-config $(BORLAND_SAMPLE_DEPS) $(BLDDIR)/vt_render $(TSTDIR)/sample_fake_compiler.c $(TSTDIR)/test_sample_apps.py ## Drive both sample apps through edit/save/shared-view/compile smoke and refusal controls
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(MAKE) --no-print-directory $(BLDDIR)/borland_editor $(BLDDIR)/turbo_c
	@cp $(BLDDIR)/borland_editor $(BLDDIR)/turbo_c $(BLDDIR)/borland/samples/
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/sample_fake_compiler.c -o $(BLDDIR)/borland/samples/sample_fake_compiler
	@timeout 120 python3 $(TSTDIR)/test_sample_apps.py --build $(BLDDIR)/borland/samples

.PHONY: check-borland-sample-search check-borland-sample-save-as check-borland-sample-demo-cancel
.PHONY: check-borland-sample-demo-views check-borland-sample-compiler-window check-borland-sample-compiler-sync
SAMPLE_SHARED_VIEW_FIXTURE := $(TSTDIR)/sample_shared_view_fixture.h
check-borland-sample-search: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_search.c $(TSTDIR)/sample_native_fixture.h $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check native modal Search, stale refusal, shared-view Undo and consumed-completion ACK retry
	@mkdir -p $(BLDDIR)/borland/sample-search
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_search.c -o $(BLDDIR)/borland/sample-search/search_c99
	@timeout 30 $(BLDDIR)/borland/sample-search/search_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_search.c -o $(BLDDIR)/borland/sample-search/search_c11
	@timeout 30 $(BLDDIR)/borland/sample-search/search_c11
check-borland-sample-save-as: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_save_as.c $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check Save As exact bytes, path ownership, cancellation and refused saves with logical time
	@mkdir -p $(BLDDIR)/borland/save-as
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_save_as.c -o $(BLDDIR)/borland/save-as/test_c99
	@timeout 30 $(BLDDIR)/borland/save-as/test_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_save_as.c -o $(BLDDIR)/borland/save-as/test_c11
	@timeout 30 $(BLDDIR)/borland/save-as/test_c11
check-borland-sample-demo-cancel: $(TSTDIR)/regression/test_sample_demo_cancel.c $(TSTDIR)/sample_native_fixture.h $(SAMPLE_SHARED_VIEW_FIXTURE) $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) ## Check actual scripted Cancel bytes through production routing with logical frames
	@mkdir -p $(BLDDIR)/borland/demo-cancel
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_cancel.c -o $(BLDDIR)/borland/demo-cancel/test_c99
	@timeout 30 $(BLDDIR)/borland/demo-cancel/test_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_cancel.c -o $(BLDDIR)/borland/demo-cancel/test_c11
	@timeout 30 $(BLDDIR)/borland/demo-cancel/test_c11
check-borland-sample-demo-views: $(TSTDIR)/regression/test_sample_demo_views.c $(TSTDIR)/regression/test_sample_save_as.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) ## Check explicit two-view demo startup and one-view --frames startup
	@mkdir -p $(BLDDIR)/borland/demo-views
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_views.c -o $(BLDDIR)/borland/demo-views/test_c99
	@timeout 60 $(BLDDIR)/borland/demo-views/test_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_views.c -o $(BLDDIR)/borland/demo-views/test_c11
	@timeout 60 $(BLDDIR)/borland/demo-views/test_c11
check-borland-sample-compiler-window: $(TSTDIR)/regression/test_sample_compiler_window.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check managed compiler focus and close without cancelling its owned job
	@mkdir -p $(BLDDIR)/borland/compiler-window
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_window.c -o $(BLDDIR)/borland/compiler-window/test_c99
	@timeout 60 $(BLDDIR)/borland/compiler-window/test_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_window.c -o $(BLDDIR)/borland/compiler-window/test_c11
	@timeout 60 $(BLDDIR)/borland/compiler-window/test_c11
check-borland-sample-compiler-sync: $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) $(TSTDIR)/regression/test_sample_compiler_sync.c $(TSTDIR)/regression/test_sample_save_as.c ## Check compiler model ownership, refusal and reserved modal capacity with logical time
	@mkdir -p $(BLDDIR)/borland/compiler-window
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_sync.c -o $(BLDDIR)/borland/compiler-window/sync_c99
	@timeout 60 $(BLDDIR)/borland/compiler-window/sync_c99 $(SAMPLE_COMPILER_SYNC_CASE)
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_sync.c -o $(BLDDIR)/borland/compiler-window/sync_c11
	@timeout 60 $(BLDDIR)/borland/compiler-window/sync_c11 $(SAMPLE_COMPILER_SYNC_CASE)
SAMPLE_COMPILER_SYNC_CASE ?= all

.PHONY: check-borland-sample-classic-keys check-borland-sample-classic-keys-c11 check-borland-sample-menu-bar
.PHONY: check-borland-sample-window-stack check-borland-sample-single-window check-borland-sample-source-capacity
CLASSIC_KEYS_SOURCE := $(TSTDIR)/regression/test_sample_classic_keys.c
CLASSIC_KEYS_COMPILER := $(BLDDIR)/borland/classic-keys/fake_compiler
$(CLASSIC_KEYS_COMPILER): $(TSTDIR)/sample_fake_compiler.c
	@mkdir -p $(dir $@)
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/sample_fake_compiler.c -o $@
check-borland-sample-classic-keys: $(CLASSIC_KEYS_SOURCE) $(TSTDIR)/sample_native_fixture.h $(wildcard borland_sample*.h) turbo_c_adapter.h $(TIMUI_HEADERS) $(CLASSIC_KEYS_COMPILER) ## Check actual classic sample keys and modal Help (C99)
	@mkdir -p $(BLDDIR)/borland/classic-keys
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(CLASSIC_KEYS_SOURCE) -o $(BLDDIR)/borland/classic-keys/c99
	@timeout 60 $(BLDDIR)/borland/classic-keys/c99 $(CLASSIC_KEYS_COMPILER)
check-borland-sample-classic-keys-c11: $(CLASSIC_KEYS_SOURCE) $(TSTDIR)/sample_native_fixture.h $(wildcard borland_sample*.h) turbo_c_adapter.h $(TIMUI_HEADERS) $(CLASSIC_KEYS_COMPILER) ## Check classic sample keys and Help in C11
	@mkdir -p $(BLDDIR)/borland/classic-keys
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(CLASSIC_KEYS_SOURCE) -o $(BLDDIR)/borland/classic-keys/c11
	@timeout 60 $(BLDDIR)/borland/classic-keys/c11 $(CLASSIC_KEYS_COMPILER)
check-borland-sample-menu-bar: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_menu_bar.c $(TSTDIR)/sample_native_fixture.h $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check horizontal menu keyboard, pointer, modal and paste ownership with logical time
	@mkdir -p $(BLDDIR)/borland/menu-bar
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_menu_bar.c -o $(BLDDIR)/borland/menu-bar/test
	@for case_name in $(SAMPLE_MENU_BAR_CASES); do timeout 30 $(BLDDIR)/borland/menu-bar/test "$$case_name"; done
SAMPLE_MENU_BAR_CASES ?= keyboard pointer containment release
check-borland-sample-window-stack: $(TSTDIR)/regression/test_sample_window_stack.c $(TSTDIR)/regression/test_sample_save_as.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check Cascade/Tile to Stack, compiler participation and modal/ACK refusal with logical frames
	@mkdir -p $(BLDDIR)/borland/window-stack
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_window_stack.c -o $(BLDDIR)/borland/window-stack/test_c99
	@timeout 60 $(BLDDIR)/borland/window-stack/test_c99 $(SAMPLE_WINDOW_STACK_CASE)
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_window_stack.c -o $(BLDDIR)/borland/window-stack/test_c11
	@timeout 60 $(BLDDIR)/borland/window-stack/test_c11 $(SAMPLE_WINDOW_STACK_CASE)
SAMPLE_WINDOW_STACK_CASE ?= all
check-borland-sample-single-window: $(TSTDIR)/regression/test_sample_single_window.c $(TSTDIR)/regression/test_sample_save_as.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check one startup window and explicit shared views through File/Open with logical frames
	@mkdir -p $(BLDDIR)/borland/single-window
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_single_window.c -o $(BLDDIR)/borland/single-window/test_c99
	@timeout 60 $(BLDDIR)/borland/single-window/test_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_single_window.c -o $(BLDDIR)/borland/single-window/test_c11
	@timeout 60 $(BLDDIR)/borland/single-window/test_c11
check-borland-sample-source-capacity: $(TSTDIR)/regression/test_sample_source_capacity.c $(TSTDIR)/regression/test_sample_save_as.c $(BORLAND_SAMPLE_DEPS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check independent source, compiler and modal slots through real app inputs
	@mkdir -p $(BLDDIR)/borland/source-capacity
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_source_capacity.c -o $(BLDDIR)/borland/source-capacity/test_c99
	@timeout 30 $(BLDDIR)/borland/source-capacity/test_c99 $(SAMPLE_SOURCE_CAPACITY_CASE)
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_source_capacity.c -o $(BLDDIR)/borland/source-capacity/test_c11
	@timeout 30 $(BLDDIR)/borland/source-capacity/test_c11 $(SAMPLE_SOURCE_CAPACITY_CASE)
SAMPLE_SOURCE_CAPACITY_CASE ?= all

.PHONY: check-borland-sample-capture-timeout check-borland-sample-compiler-title
.PHONY: check-borland-sample-terminal-resize check-borland-sample-run check-borland-sample-window-controls
check-borland-sample-capture-timeout: $(TSTDIR)/regression/test_sample_capture_timeout.py $(TSTDIR)/test_sample_visual.py ## Refuse descendant-held capture streams within the close deadline and clean the owned process group
	@timeout 30 python3 $(TSTDIR)/regression/test_sample_capture_timeout.py
check-borland-sample-compiler-title: $(BORLAND_SAMPLE_DEPS) $(BLDDIR)/vt_render $(TSTDIR)/test_sample_apps.py $(TSTDIR)/regression/test_sample_compiler_title.py $(TSTDIR)/sample_fake_compiler.c ## Require real compiler completion before displaying an exit result
	@mkdir -p $(BLDDIR)/borland/sample-title
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) -I. turbo_c.c -o $(BLDDIR)/borland/sample-title/turbo_c
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/sample_fake_compiler.c -o $(BLDDIR)/borland/sample-title/sample_fake_compiler
	@timeout 30 python3 $(TSTDIR)/regression/test_sample_compiler_title.py --build $(BLDDIR)/borland/sample-title

SAMPLE_TERMINAL_RESIZE_TEST := $(TSTDIR)/regression/test_sample_terminal_resize.py
SAMPLE_TERMINAL_RESIZE_DIR := $(BLDDIR)/borland/terminal-resize
check-borland-sample-terminal-resize: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_TERMINAL_RESIZE_TEST) $(BLDDIR)/vt_render $(BLDDIR)/borland_editor $(BLDDIR)/turbo_c ## Verify actual sample terminal shrink/grow without child signals
	@mkdir -p $(SAMPLE_TERMINAL_RESIZE_DIR)
	@cp $(BLDDIR)/borland_editor $(BLDDIR)/turbo_c $(SAMPLE_TERMINAL_RESIZE_DIR)/
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR) --renderer $(BLDDIR)/vt_render
check-borland-sample-terminal-resize-c11: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_TERMINAL_RESIZE_TEST) $(BLDDIR)/vt_render ## Verify actual terminal resize with optimized C11 samples
	@mkdir -p $(SAMPLE_TERMINAL_RESIZE_DIR)-c11
	@timeout 120 $(CC) $(filter-out -std=c99,$(CFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-c11/borland_editor
	@timeout 120 $(CC) $(filter-out -std=c99,$(CFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-c11/turbo_c
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR)-c11 --renderer $(BLDDIR)/vt_render
check-borland-sample-terminal-resize-asan: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_TERMINAL_RESIZE_TEST) $(BLDDIR)/vt_render ## Verify terminal resize buffer lifetime under ASan
	@mkdir -p $(SAMPLE_TERMINAL_RESIZE_DIR)-asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=address $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-asan/borland_editor
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=address $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-asan/turbo_c
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR)-asan --renderer $(BLDDIR)/vt_render
check-borland-sample-terminal-resize-ubsan: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_TERMINAL_RESIZE_TEST) $(BLDDIR)/vt_render ## Verify terminal resize with fatal undefined behavior checks
	@mkdir -p $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan/borland_editor
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan/turbo_c
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan --renderer $(BLDDIR)/vt_render

SAMPLE_RUN_TEST := $(TSTDIR)/regression/test_sample_run.py
SAMPLE_RUN_DIR := $(BLDDIR)/borland/run
SAMPLE_RUN_CC ?= $(CC)
SAMPLE_RUN_FLAGS ?= $(CFLAGS)
SAMPLE_RUN_ENV ?=
check-borland-sample-run: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_RUN_TEST) $(TSTDIR)/sample_run_fixture.c $(BLDDIR)/vt_render ## Verify interactive Ctrl-F9 terminal handoff and preserved editor state
	@mkdir -p $(SAMPLE_RUN_DIR)
	@timeout 120 $(SAMPLE_RUN_ENV) $(SAMPLE_RUN_CC) $(SAMPLE_RUN_FLAGS) -Werror $(TIMUI_INCLUDE) -I. $(TIMUI_SRC)/examples/borland_editor.c -o $(SAMPLE_RUN_DIR)/borland_editor
	@timeout 120 $(SAMPLE_RUN_ENV) $(SAMPLE_RUN_CC) $(SAMPLE_RUN_FLAGS) -Werror $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_RUN_DIR)/turbo_c
	@timeout 120 $(CC) $(CFLAGS) -Werror $(TSTDIR)/sample_run_fixture.c -o $(SAMPLE_RUN_DIR)/fixture
	@timeout 90 python3 $(SAMPLE_RUN_TEST) --build $(SAMPLE_RUN_DIR) --fixture $(SAMPLE_RUN_DIR)/fixture --renderer $(BLDDIR)/vt_render
check-borland-sample-run-c11: ## Verify terminal Run handoff with optimized C11 samples
	@$(MAKE) --no-print-directory check-borland-sample-run SAMPLE_RUN_DIR=$(BLDDIR)/borland/run-c11 SAMPLE_RUN_FLAGS='$(filter-out -std=c99,$(CFLAGS)) -std=c11'
check-borland-sample-run-asan: ## Verify Run child and UI owner lifetime with ASan
	@$(MAKE) --no-print-directory check-borland-sample-run SAMPLE_RUN_DIR=$(BLDDIR)/borland/run-asan SAMPLE_RUN_CC='$(SANCC)' SAMPLE_RUN_ENV='$(SANENV)' SAMPLE_RUN_FLAGS='$(TESTCFLAGS) -fsanitize=address'
check-borland-sample-run-ubsan: ## Verify Run terminal handoff with fatal UBSan
	@$(MAKE) --no-print-directory check-borland-sample-run SAMPLE_RUN_DIR=$(BLDDIR)/borland/run-ubsan SAMPLE_RUN_CC='$(SANCC)' SAMPLE_RUN_ENV='$(SANENV)' SAMPLE_RUN_FLAGS='$(TESTCFLAGS) -fsanitize=undefined $(UBSAN_FATAL)'

WINDOW_CONTROL_DEPS := $(TSTDIR)/regression/test_sample_window_controls.c $(TSTDIR)/sample_native_fixture.h $(BORLAND_SAMPLE_DEPS)
check-borland-sample-window-controls: $(WINDOW_CONTROL_DEPS) ## Check routed native title drag and close controls
	@mkdir -p $(BLDDIR)/borland
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) -I. $(TSTDIR)/regression/test_sample_window_controls.c -o $(BLDDIR)/borland/sample_window_controls
	@timeout 30 $(BLDDIR)/borland/sample_window_controls
check-borland-sample-window-controls-asan: $(WINDOW_CONTROL_DEPS) ## Check native window controls with address sanitizer
	@mkdir -p $(BLDDIR)/borland
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) -I. $(TSTDIR)/regression/test_sample_window_controls.c -o $(BLDDIR)/borland/sample_window_controls_asan
	@timeout 30 $(BLDDIR)/borland/sample_window_controls_asan
check-borland-sample-window-controls-pty: build $(BLDDIR)/vt_render $(TSTDIR)/regression/test_sample_window_controls.py $(TSTDIR)/regression/test_sample_terminal_resize.py ## Check painted native title/circle controls through an actual PTY
	@mkdir -p $(BLDDIR)/borland/window-controls
	@cp $(BLDDIR)/turbo_c $(BLDDIR)/borland/window-controls/
	@timeout 60 python3 $(TSTDIR)/regression/test_sample_window_controls.py --build $(BLDDIR)/borland/window-controls --renderer $(BLDDIR)/vt_render

# ============================================================================
# 5. AGGREGATES — check · sanitizers
# ============================================================================

check: check-help check-app-native check-turbo-c-web-js ## Run the standalone application gates (native C/PTY lanes + JS unit tests)
check-app-native: check-borland-turbo-c check-turbo-c-web-native check-turbo-help-docks \
  check-borland-sample-barriers check-borland-sample-transactions check-borland-sample-config \
  check-borland-sample-policy check-borland-sample-file check-borland-samples \
  check-borland-sample-search check-borland-sample-save-as check-borland-sample-demo-cancel \
  check-borland-sample-demo-views check-borland-sample-compiler-window check-borland-sample-compiler-sync \
  check-borland-sample-classic-keys check-borland-sample-classic-keys-c11 check-borland-sample-menu-bar \
  check-borland-sample-window-stack check-borland-sample-single-window check-borland-sample-source-capacity \
  check-borland-sample-capture-timeout check-borland-sample-compiler-title \
  check-borland-sample-terminal-resize check-borland-sample-run check-borland-sample-window-controls \
  check-borland-sample-window-controls-pty ## Native application gates (C99/C11 host and real PTY)
check-app-san: check-turbo-c-web-edit-sanitizers check-borland-sample-transactions-sanitizers \
  check-borland-sample-policies-sanitizers check-borland-sample-search-sanitizers \
  check-borland-sample-save-as-sanitizers check-borland-sample-demo-cancel-sanitizers \
  check-borland-sample-demo-views-sanitizers check-borland-sample-compiler-window-sanitizers \
  check-borland-sample-compiler-sync-sanitizers check-borland-sample-classic-keys-asan \
  check-borland-sample-classic-keys-ubsan check-borland-sample-menu-bar-sanitizers \
  check-borland-sample-window-stack-sanitizers check-borland-sample-single-window-sanitizers \
  check-borland-sample-source-capacity-sanitizers check-borland-sample-window-controls-asan ## Sanitizer lanes for the application gates (ASan and fatal UBSan)

check-borland-sample-transactions-sanitizers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/test_sample_transactions.c ## Check paste receipt ownership under fatal UBSan and ASan
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_transactions.c -o $(BLDDIR)/borland/samples/test_sample_transactions_ubsan
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_transactions_ubsan
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_transactions.c -o $(BLDDIR)/borland/samples/test_sample_transactions_asan
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_transactions_asan
check-borland-sample-policies-sanitizers: borland_sample_policy.h borland_sample_file.h turbo_c_adapter.h $(TSTDIR)/test_sample_policy.c $(TSTDIR)/test_sample_file.c $(TIMUI_HEADERS) ## Qualify sample file/argv/tool policies under fatal UBSan and ASan
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_policy.c -o $(BLDDIR)/borland/samples/test_sample_policy_ubsan
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_policy_ubsan
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_policy.c -o $(BLDDIR)/borland/samples/test_sample_policy_asan
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_policy_asan
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -fsanitize=undefined $(UBSAN_FATAL) $(TSTDIR)/test_sample_file.c -o $(BLDDIR)/borland/samples/test_sample_file_ubsan
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_file_ubsan
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -fsanitize=address $(TSTDIR)/test_sample_file.c -o $(BLDDIR)/borland/samples/test_sample_file_asan
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_file_asan
check-turbo-c-web-edit-sanitizers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/test_turbo_web_edit.c ## Check native edit ownership and refusal with ASan and fatal UBSan
	@mkdir -p $(TURBO_WEB_DIR)/native
	@set -eu; for san in address undefined; do \
	  timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) \
	    -std=c11 -Werror -Werror=vla -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS \
	    -fsanitize=$$san -fno-sanitize-recover=all $(TIMUI_INCLUDE) -I. \
	    $(TSTDIR)/test_turbo_web_edit.c -o $(TURBO_WEB_DIR)/native/edit-$$san; \
	  timeout 30 env $(SANRUNENV) $(TURBO_WEB_DIR)/native/edit-$$san; \
	done
check-borland-sample-search-sanitizers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_search.c $(TSTDIR)/sample_native_fixture.h $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check native Search ownership and acknowledgement retry with fatal UBSan and ASan
	@mkdir -p $(BLDDIR)/borland/sample-search
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_search.c -o $(BLDDIR)/borland/sample-search/search_ubsan
	@timeout 30 $(BLDDIR)/borland/sample-search/search_ubsan
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_search.c -o $(BLDDIR)/borland/sample-search/search_asan
	@timeout 30 $(BLDDIR)/borland/sample-search/search_asan
check-borland-sample-save-as-sanitizers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_save_as.c $(SAMPLE_SHARED_VIEW_FIXTURE) ## Qualify Save As ownership with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/save-as
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_save_as.c -o $(BLDDIR)/borland/save-as/test_asan
	@$(SANRUNENV) timeout 30 $(BLDDIR)/borland/save-as/test_asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_save_as.c -o $(BLDDIR)/borland/save-as/test_ubsan
	@$(SANRUNENV) timeout 30 $(BLDDIR)/borland/save-as/test_ubsan
check-borland-sample-demo-cancel-sanitizers: $(TSTDIR)/regression/test_sample_demo_cancel.c $(TSTDIR)/sample_native_fixture.h $(SAMPLE_SHARED_VIEW_FIXTURE) $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) ## Check deterministic demo Cancel routing with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/demo-cancel
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_cancel.c -o $(BLDDIR)/borland/demo-cancel/test_asan
	@$(SANRUNENV) timeout 30 $(BLDDIR)/borland/demo-cancel/test_asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_cancel.c -o $(BLDDIR)/borland/demo-cancel/test_ubsan
	@$(SANRUNENV) timeout 30 $(BLDDIR)/borland/demo-cancel/test_ubsan
check-borland-sample-demo-views-sanitizers: $(TSTDIR)/regression/test_sample_demo_views.c $(TSTDIR)/regression/test_sample_save_as.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) ## Check scripted demo startup ownership with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/demo-views
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_views.c -o $(BLDDIR)/borland/demo-views/test_asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/demo-views/test_asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_demo_views.c -o $(BLDDIR)/borland/demo-views/test_ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/demo-views/test_ubsan
check-borland-sample-compiler-window-sanitizers: $(TSTDIR)/regression/test_sample_compiler_window.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check compiler window ownership with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/compiler-window
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_window.c -o $(BLDDIR)/borland/compiler-window/test_asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/compiler-window/test_asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_window.c -o $(BLDDIR)/borland/compiler-window/test_ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/compiler-window/test_ubsan
check-borland-sample-compiler-sync-sanitizers: $(TSTDIR)/regression/test_sample_compiler_window.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) $(TSTDIR)/regression/test_sample_compiler_sync.c $(TSTDIR)/regression/test_sample_save_as.c ## Check compiler model sync with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/compiler-window
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_sync.c -o $(BLDDIR)/borland/compiler-window/sync_asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/compiler-window/sync_asan $(SAMPLE_COMPILER_SYNC_CASE)
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_sync.c -o $(BLDDIR)/borland/compiler-window/sync_ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/compiler-window/sync_ubsan $(SAMPLE_COMPILER_SYNC_CASE)
check-borland-sample-classic-keys-asan: $(CLASSIC_KEYS_SOURCE) $(TSTDIR)/sample_native_fixture.h $(wildcard borland_sample*.h) turbo_c_adapter.h $(TIMUI_HEADERS) $(CLASSIC_KEYS_COMPILER) ## Check native Help and compiler-key lifetimes with ASan
	@mkdir -p $(BLDDIR)/borland/classic-keys
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -Werror -fsanitize=address $(TIMUI_INCLUDE) $(CLASSIC_KEYS_SOURCE) -o $(BLDDIR)/borland/classic-keys/asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/classic-keys/asan $(CLASSIC_KEYS_COMPILER)
check-borland-sample-classic-keys-ubsan: $(CLASSIC_KEYS_SOURCE) $(TSTDIR)/sample_native_fixture.h $(wildcard borland_sample*.h) turbo_c_adapter.h $(TIMUI_HEADERS) $(CLASSIC_KEYS_COMPILER) ## Check native Help and classic keys with fatal UBSan
	@mkdir -p $(BLDDIR)/borland/classic-keys
	@timeout 120 $(SANENV) $(SANCC) $(TESTCFLAGS) -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(CLASSIC_KEYS_SOURCE) -o $(BLDDIR)/borland/classic-keys/ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/classic-keys/ubsan $(CLASSIC_KEYS_COMPILER)
check-borland-sample-menu-bar-sanitizers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_menu_bar.c $(TSTDIR)/sample_native_fixture.h $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check horizontal menu bar ownership with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/menu-bar
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_menu_bar.c -o $(BLDDIR)/borland/menu-bar/test_asan
	@for case_name in $(SAMPLE_MENU_BAR_CASES); do $(SANRUNENV) timeout 30 $(BLDDIR)/borland/menu-bar/test_asan "$$case_name"; done
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_menu_bar.c -o $(BLDDIR)/borland/menu-bar/test_ubsan
	@for case_name in $(SAMPLE_MENU_BAR_CASES); do $(SANRUNENV) timeout 30 $(BLDDIR)/borland/menu-bar/test_ubsan "$$case_name"; done
check-borland-sample-window-stack-sanitizers: $(TSTDIR)/regression/test_sample_window_stack.c $(TSTDIR)/regression/test_sample_save_as.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check sample stack transactions with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/window-stack
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_window_stack.c -o $(BLDDIR)/borland/window-stack/test_asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/window-stack/test_asan $(SAMPLE_WINDOW_STACK_CASE)
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_window_stack.c -o $(BLDDIR)/borland/window-stack/test_ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/window-stack/test_ubsan $(SAMPLE_WINDOW_STACK_CASE)
check-borland-sample-single-window-sanitizers: $(TSTDIR)/regression/test_sample_single_window.c $(TSTDIR)/regression/test_sample_save_as.c $(wildcard borland_sample*.h) turbo_c_adapter.h turbo_c_run_adapter.h $(TIMUI_HEADERS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Check one-window startup and explicit shared-view ownership with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/single-window
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_single_window.c -o $(BLDDIR)/borland/single-window/test_asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/single-window/test_asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_single_window.c -o $(BLDDIR)/borland/single-window/test_ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/single-window/test_ubsan
check-borland-sample-source-capacity-sanitizers: $(TSTDIR)/regression/test_sample_source_capacity.c $(TSTDIR)/regression/test_sample_save_as.c $(BORLAND_SAMPLE_DEPS) $(SAMPLE_SHARED_VIEW_FIXTURE) ## Qualify source/modal limits and shared-view lifetimes under ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/source-capacity
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_source_capacity.c -o $(BLDDIR)/borland/source-capacity/test_asan
	@$(SANRUNENV) timeout 30 $(BLDDIR)/borland/source-capacity/test_asan $(SAMPLE_SOURCE_CAPACITY_CASE)
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_source_capacity.c -o $(BLDDIR)/borland/source-capacity/test_ubsan
	@$(SANRUNENV) timeout 30 $(BLDDIR)/borland/source-capacity/test_ubsan $(SAMPLE_SOURCE_CAPACITY_CASE)

# ============================================================================
# 6. WEB PREVIEW — served tree · Wasm · standalone packaging · serve
# ============================================================================
# Serving origin preserved from the in-tree preview: the local server publishes
# http://127.0.0.1:8000/turbo/ (override with TURBO_WEB_PORT). Storage keys,
# lock name, /workspace root and the Ed secret exclusion live in the app JS
# and are unchanged by this repository move.

www-turbo-static: $(APP_WEB_SOURCES) ## Copy the app's browser shell into the served tree www/turbo
	@mkdir -p $(WWWDIR)/turbo
	@cp $(WEBDIR)/*.js $(WEBDIR)/index.html $(WEBDIR)/terminal.css $(WWWDIR)/turbo/
www-runtime: $(wildcard $(RUNTIME_SRC_DIR)/*.js) ## Copy the vendored runtime into the served tree www/runtime
	@mkdir -p $(WWWDIR)/runtime
	@cp $(RUNTIME_SRC_DIR)/*.js $(WWWDIR)/runtime/
check-www-sync: ## Verify the served www copies match web/ and web/runtime byte for byte
	@test -d $(WWWDIR)/turbo || { printf '%s\n' 'www/turbo is missing; run make www-turbo-static'; exit 1; }
	@test -d $(WWWDIR)/runtime || { printf '%s\n' 'www/runtime is missing; run make www-runtime'; exit 1; }
	@for file in $(APP_WEB_SOURCES); do \
	  cmp "$$file" "$(WWWDIR)/turbo/$$(basename $$file)" || \
	    { printf '%s\n' "www/turbo copy drifted from $$file"; exit 1; }; \
	done
	@for file in $(RUNTIME_SRC_DIR)/*.js; do \
	  cmp "$$file" "$(WWWDIR)/runtime/$$(basename $$file)" || \
	    { printf '%s\n' "www/runtime copy drifted from $$file"; exit 1; }; \
	done

TURBO_WEB_WASM_DEPS := $(TIMUI_HEADERS) $(wildcard borland_sample*.h) turbo_c_adapter.h \
  turbo_c_run_adapter.h $(wildcard turbo_c_web*.h)
www-turbo: www-turbo-static www-runtime turbo_c_web.c $(TURBO_WEB_WASM_DEPS) ## Build the Turbo C browser Wasm into www/turbo (nix develop -c make www-turbo)
	$(TIMUI_REQUIRE)
	@command -v $(EMCC) >/dev/null || { printf '%s\n' 'emcc not found; use nix develop -c make www-turbo'; exit 1; }
	@mkdir -p $(TURBO_WEB_DIR)/release www/turbo
	@timeout 180 $(EMCC) $(TURBO_WEB_FLAGS) -O2 turbo_c_web.c -o $(TURBO_WEB_DIR)/release/turbo_c.js
	@cp $(TURBO_WEB_DIR)/release/turbo_c.wasm www/turbo/turbo_c.wasm
	@cp $(TURBO_WEB_DIR)/release/turbo_c.js www/turbo/turbo_c.js
www-turbo-debug: www-runtime turbo_c_web.c $(TURBO_WEB_WASM_DEPS) ## Build the preview Wasm with assertions and read-only test probes
	$(TIMUI_REQUIRE)
	@command -v $(EMCC) >/dev/null || { printf '%s\n' 'emcc not found; use nix develop -c make www-turbo-debug'; exit 1; }
	@mkdir -p $(TURBO_WEB_DIR)/debug
	@timeout 180 $(EMCC) $(TURBO_WEB_FLAGS) -O1 -g -DTURBO_C_WEB_TESTING \
	  -sASSERTIONS=2 -sSTACK_OVERFLOW_CHECK=2 \
	  '-sEXPORTED_FUNCTIONS=["_turbo_c_start","_turbo_c_frame","_turbo_c_input","_turbo_c_resize","_turbo_c_snapshot","_turbo_c_stop","_turbo_c_probe","_malloc","_free"]' \
	  turbo_c_web.c -o $(TURBO_WEB_DIR)/debug/turbo_c.js
www-turbo-single: www-turbo tools/build_turbo_single.py ## Package the preview as one self-contained www/turbo/standalone.html
	@timeout 120 python3 tools/build_turbo_single.py --wasm-dir $(TURBO_WEB_DIR)/release --output www/turbo/standalone.html
www-turbo-single-debug: www-turbo-debug www-turbo-static tools/build_turbo_single.py ## Package the debug preview with probes into one HTML file
	@timeout 120 python3 tools/build_turbo_single.py --wasm-dir $(TURBO_WEB_DIR)/debug --output $(TURBO_WEB_DIR)/debug/standalone.html
serve-turbo-c-web: www-turbo-static www-runtime ## Serve www/ locally at http://127.0.0.1:8000/turbo/ (Ctrl-C stops)
	@python3 -u tools/serve_turbo_preview.py --port $(TURBO_WEB_PORT)

.PHONY: check-turbo-c-web check-turbo-c-web-settings check-turbo-c-web-static
.PHONY: check-turbo-c-web-native-input check-turbo-c-web-qualification
check-turbo-c-web-js: www-turbo-static www-runtime ## Check browser input, renderer, storage and settings helpers (Node)
	@timeout 30 node --test $(TSTDIR)/test_turbo_input.mjs $(TSTDIR)/test_turbo_native_edit.mjs \
	  $(TSTDIR)/test_turbo_render.mjs $(TSTDIR)/test_turbo_storage.mjs $(TSTDIR)/test_turbo_settings.mjs
check-turbo-c-web: www-turbo-single www-turbo-single-debug check-turbo-c-web-native check-turbo-c-web-js ## Verify the real preview in bounded browser sessions (qualification)
	@set -eu; for suite in ui editing native qualification settings single; do \
	  printf 'Turbo browser suite: %s\n' "$$suite"; \
	  TURBO_BROWSER_SUITE=$$suite TURBO_QUALIFICATION_CASE=all timeout 180 node $(TSTDIR)/test_turbo_browser.mjs; \
	done
check-turbo-c-web-settings: www-turbo-debug check-turbo-c-web-js ## Check real Configure Ed persistence and session-only API keys
	@TURBO_BROWSER_SUITE=settings timeout 180 node $(TSTDIR)/test_turbo_browser.mjs
check-turbo-c-web-static: www-turbo-single www-turbo-single-debug check-turbo-c-web-js ## Check the self-contained HTML preview and local preferences
	@TURBO_SINGLE_HTML=$(abspath $(TURBO_WEB_DIR)/debug/standalone.html) TURBO_BROWSER_SUITE=single timeout 180 node $(TSTDIR)/test_turbo_browser.mjs
check-turbo-c-web-native-input: www-turbo-debug ## Replay the observed Korean native edits against real Wasm
	@TURBO_BROWSER_SUITE=native timeout 180 node $(TSTDIR)/test_turbo_browser.mjs
check-turbo-c-web-qualification: www-turbo-debug ## Check the live C caret and browser frame/listener teardown
	@TURBO_BROWSER_SUITE=qualification TURBO_QUALIFICATION_CASE=all timeout 180 node $(TSTDIR)/test_turbo_browser.mjs

check-sample-visual: check-borland-samples $(BLDDIR)/vt_render $(BLDDIR)/vt_gif $(TSTDIR)/test_sample_visual.py ## Capture real sample cells and bundled-font rasters at desktop and tiny sizes
	@timeout 120 python3 $(TSTDIR)/test_sample_visual.py --build $(BLDDIR) \
	  --out $(BLDDIR)/borland/sample-captures --timui-src $(TIMUI_SRC)

# ============================================================================
# 7. HELP
# ============================================================================

help: ## Show this help
	@printf 'turbo — Turbo C IDE on a pinned timui.h dependency\n'
	@printf 'usage: nix develop -c make <target>\n\n'
	@awk 'BEGIN{FS=":.*##"} /^[a-zA-Z0-9_%.-]+:.*##/ {printf "  %-44s %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf '\n  TIMUI_SRC comes from the dev shell (pinned flake input); override for\n'
	@printf '  development with `make TIMUI_SRC=/path/to/timui.h <target>`.\n'
