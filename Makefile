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
#   web/runtime (refresh source for the vendored runtime). Anything else is
#   undeclared.
TIMUI_REL_DIR := $(BLDDIR)/timui-release
TIMUI_REQUIRE = test -n "$$TIMUI_SRC" || { printf '%s\n' \
  'TIMUI_SRC is not set: run `nix develop -c make <target>` (pinned dependency)' \
  'or pass `make TIMUI_SRC=/path/to/timui.h <target>` for development.' >&2; exit 1; }

TIMUI_APP_HEADERS := $(wildcard borland_sample*.h) sample_uplc_map.h turbo_c_adapter.h turbo_c_run_adapter.h
APP_WEB_SOURCES   := $(wildcard $(WEBDIR)/*.js) $(WEBDIR)/index.html $(WEBDIR)/terminal.css $(WEBDIR)/favicon.svg
RUNTIME_SRC_DIR   := $(WEBDIR)/runtime
FMT_SRCS          := $(wildcard *.h) $(wildcard $(TSTDIR)/*.c) $(wildcard $(TSTDIR)/*.h) \
                     $(wildcard $(TSTDIR)/regression/*.c) \
                     $(wildcard $(TSTDIR)/ui_native/*.c) $(wildcard $(TSTDIR)/ui_native/*.h) \
                     $(wildcard $(TSTDIR)/ui_native/regression/*.c) \
                     $(wildcard $(TSTDIR)/ui_native/regression/*.inc) \
                     $(wildcard $(TSTDIR)/ui_clock_edges/*.c) $(wildcard $(TSTDIR)/ui_clock_edges/*.h) \
                     $(wildcard $(TSTDIR)/ui_clock/*.c) $(wildcard $(TSTDIR)/ui_clock/*.h) \
                     $(wildcard $(TSTDIR)/ui_vterm/*.c) $(wildcard $(TSTDIR)/ui_vterm/*.h)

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
# Emscripten cache outside /tmp (macOS reaps >3-day-old /tmp files and guts
# sysroot/include under sysroot_install.stamp). The flake shellHook exports
# the versioned path; this default covers non-shellHook invocations. The
# www-turbo recipes heal a gutted cache dir before invoking emcc.
EM_CACHE        ?= $(if $(strip $(XDG_CACHE_HOME)),$(XDG_CACHE_HOME),$(HOME)/.cache)/turbo-emscripten
export EM_CACHE
TURBO_WEB_PORT  ?= 8000
TURBO_WEB_DIR   := $(BLDDIR)/turbo-web
TURBO_WEB_DEFS  := -DTURBO_C_NO_HOST -DTURBO_C_WEB_TOOL_HOST -DTIMUI_IMPLEMENTATION \
  -DTIMUI_BORLAND_IMPLEMENTATION -DTIMUI_NO_THREADS -DTIMUI_NO_IMAGES
TURBO_WEB_FLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror=vla \
  -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
  -Wno-unused-function $(TIMUI_INCLUDE) -I. $(TURBO_WEB_DEFS) --no-entry \
  -sENVIRONMENT=web -sMODULARIZE=1 -sEXPORT_NAME=TurboC \
  -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=0 -sSTACK_SIZE=1048576 -sFORCE_FILESYSTEM=1 \
  '-sEXPORTED_FUNCTIONS=["_turbo_c_start","_turbo_c_start_ex","_turbo_c_start_ex2","_turbo_c_get_check_mode","_turbo_c_get_theme_state","_turbo_c_set_metrics","_turbo_c_tool_request","_turbo_c_tool_result","_turbo_c_set_breakpoints","_turbo_c_get_breakpoints","_turbo_c_frame","_turbo_c_input","_turbo_c_resize","_turbo_c_snapshot","_turbo_c_stop","_malloc","_free"]' \
  '-sEXPORTED_RUNTIME_METHODS=["FS","HEAPU8","HEAPU32","stringToNewUTF8"]'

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

# The turbo-owned editor profile entry point doubles as the app-model PTY
# harness; it compiles against this repo's app headers and the pinned release
# headers.
$(BLDDIR)/borland_editor: editor_profile.c $(TIMUI_HEADERS) $(TIMUI_APP_HEADERS)
	$(TIMUI_REQUIRE)
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) $(TIMUI_INCLUDE) -I. editor_profile.c -o $@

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
.PHONY: build-cabol-editions
build-cabol-editions: $(BLDDIR)/turbo_c ## Symlink branded CABOL-family editions (turbo_cabol, turbo_pascard, turbo_adabasic, turbo_cardalog, turbo_karda, turbo_uplc, turbo_cardaql, turbo_spada, turbo_forthano, turbo_lamada, turbo_linada, turbo_adatalk, turbo_objuplc) to turbo_c
	@for name in turbo_cabol turbo_pascard turbo_adabasic turbo_cardalog turbo_karda turbo_uplc turbo_cardaql turbo_spada turbo_forthano turbo_lamada turbo_linada turbo_adatalk turbo_objuplc; do ln -sf turbo_c $(BLDDIR)/$$name; done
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
  borland_sample_intelligence.h borland_sample_chain.h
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
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. editor_profile.c -o $(BLDDIR)/borland/samples-config/borland_editor_lean
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. turbo_c.c -o $(BLDDIR)/borland/samples-config/turbo_c_lean
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror -DTIMUI_BORLAND_NO_EDITOR $(TIMUI_INCLUDE) -I. editor_profile.c -o $(BLDDIR)/borland/samples-config/borland_editor_no_editor
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror -DTIMUI_BORLAND_NO_EDITOR $(TIMUI_INCLUDE) -I. turbo_c.c -o $(BLDDIR)/borland/samples-config/turbo_c_no_editor
	@timeout 30 python3 $(TSTDIR)/test_sample_config.py --build $(BLDDIR)/borland/samples-config
.PHONY: check-borland-sample-chain
check-borland-sample-chain: $(BORLAND_SAMPLE_DEPS) borland_sample_chain.h $(TSTDIR)/test_turbo_chain.c $(TSTDIR)/sample_native_fixture.h ## Check Chain menu (id 11), native .skey validation/dialogs and cardano-cli/curl argv (C99/C11)
	@mkdir -p $(BLDDIR)/borland/chain
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_turbo_chain.c -o $(BLDDIR)/borland/chain/test_chain_c99
	@timeout 60 $(BLDDIR)/borland/chain/test_chain_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_turbo_chain.c -o $(BLDDIR)/borland/chain/test_chain_c11
	@timeout 60 $(BLDDIR)/borland/chain/test_chain_c11

check-borland-sample-policy: borland_sample_policy.h turbo_c_adapter.h $(TSTDIR)/test_sample_policy.c $(TIMUI_HEADERS) ## Check strict sample arguments and printable compiler text boundaries
	@mkdir -p $(BLDDIR)/borland/samples
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_policy.c -o $(BLDDIR)/borland/samples/test_sample_policy
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_policy
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/test_sample_policy.c -o $(BLDDIR)/borland/samples/test_sample_policy_c11
	@timeout 30 $(BLDDIR)/borland/samples/test_sample_policy_c11
.PHONY: check-borland-sample-cabol-handoff
check-borland-sample-cabol-handoff: $(BORLAND_SAMPLE_DEPS) borland_sample_handoff.h $(TSTDIR)/regression/test_sample_cabol_handoff.c $(TSTDIR)/test_turbo_c_web_tool_host.c ## Check --import/--open-url/--bridge handoff parsers and the JS tool-host seam (C99/C11)
	@mkdir -p $(BLDDIR)/borland/cabol-handoff
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_cabol_handoff.c -o $(BLDDIR)/borland/cabol-handoff/test_handoff_c99
	@timeout 60 $(BLDDIR)/borland/cabol-handoff/test_handoff_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_cabol_handoff.c -o $(BLDDIR)/borland/cabol-handoff/test_handoff_c11
	@timeout 60 $(BLDDIR)/borland/cabol-handoff/test_handoff_c11
	@set -eu; for std in c99 c11; do \
	  timeout 120 $(CC) $(filter-out -std=c99 -pthread,$(TESTCFLAGS)) -std=$$std \
	    -Werror -DTIMUI_NO_IMAGES -DTIMUI_NO_THREADS $(TIMUI_INCLUDE) -I. \
	    $(TSTDIR)/test_turbo_c_web_tool_host.c -o $(TURBO_WEB_DIR)/native/tool-host-$$std; \
	  (cd $(BLDDIR)/borland/cabol-handoff && timeout 30 $(abspath $(TURBO_WEB_DIR)/native/tool-host-$$std)); \
	done

.PHONY: check-borland-sample-policy check-borland-sample-cabol-languages check-borland-sample-uplc-inspector
check-borland-sample-cabol-languages: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_cabol_languages.c $(TSTDIR)/sample_native_fixture.h $(TSTDIR)/sample_fake_compiler.c ## Check branded TurboCABOL/TurboPasCard/TurboAdaBasic/TurboCardaLog/TurboKarda/TurboUplC/TurboCardaQL/TurboSPADA/TurboForthano/TurboLamAda/TurboLinAda/TurboAdaTalk/TurboObjUplC profiles, highlighting, outlines and compile/run argv
	@mkdir -p $(BLDDIR)/borland/cabol-languages
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TSTDIR)/sample_fake_compiler.c -o $(BLDDIR)/borland/cabol-languages/sample_fake_compiler
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_cabol_languages.c -o $(BLDDIR)/borland/cabol-languages/test_c99
	@timeout 60 $(BLDDIR)/borland/cabol-languages/test_c99 $(BLDDIR)/borland/cabol-languages/sample_fake_compiler
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_cabol_languages.c -o $(BLDDIR)/borland/cabol-languages/test_c11
	@timeout 60 $(BLDDIR)/borland/cabol-languages/test_c11 $(BLDDIR)/borland/cabol-languages/sample_fake_compiler
check-borland-sample-uplc-inspector: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_uplc_inspector.c $(TSTDIR)/sample_native_fixture.h $(TSTDIR)/fixtures/nft-minting-example.uplc.map $(TSTDIR)/fixtures/nft-minting-example.uplc ## Check Options themes/CRT (Alt-O), UPLC Inspector source-map sync (Alt-U), .uplc highlighting and ed.conf theme keys
	@mkdir -p $(BLDDIR)/borland/uplc-inspector
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_uplc_inspector.c -o $(BLDDIR)/borland/uplc-inspector/test_c99
	@timeout 60 $(BLDDIR)/borland/uplc-inspector/test_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_uplc_inspector.c -o $(BLDDIR)/borland/uplc-inspector/test_c11
	@timeout 60 $(BLDDIR)/borland/uplc-inspector/test_c11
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
	@timeout 120 $(CC) $(filter-out -std=c99,$(CFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) -I. editor_profile.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-c11/borland_editor
	@timeout 120 $(CC) $(filter-out -std=c99,$(CFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-c11/turbo_c
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR)-c11 --renderer $(BLDDIR)/vt_render
check-borland-sample-terminal-resize-asan: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_TERMINAL_RESIZE_TEST) $(BLDDIR)/vt_render ## Verify terminal resize buffer lifetime under ASan
	@mkdir -p $(SAMPLE_TERMINAL_RESIZE_DIR)-asan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=address $(TIMUI_INCLUDE) -I. editor_profile.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-asan/borland_editor
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=address $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-asan/turbo_c
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR)-asan --renderer $(BLDDIR)/vt_render
check-borland-sample-terminal-resize-ubsan: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_TERMINAL_RESIZE_TEST) $(BLDDIR)/vt_render ## Verify terminal resize with fatal undefined behavior checks
	@mkdir -p $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) -I. editor_profile.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan/borland_editor
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -O0,$(TESTCFLAGS)) -O2 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) -I. turbo_c.c -o $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan/turbo_c
	@timeout 60 python3 $(SAMPLE_TERMINAL_RESIZE_TEST) --build $(SAMPLE_TERMINAL_RESIZE_DIR)-ubsan --renderer $(BLDDIR)/vt_render

SAMPLE_RUN_TEST := $(TSTDIR)/regression/test_sample_run.py
SAMPLE_RUN_DIR := $(BLDDIR)/borland/run
SAMPLE_RUN_CC ?= $(CC)
SAMPLE_RUN_FLAGS ?= $(CFLAGS)
SAMPLE_RUN_ENV ?=
check-borland-sample-run: $(BORLAND_SAMPLE_DEPS) $(SAMPLE_RUN_TEST) $(TSTDIR)/sample_run_fixture.c $(BLDDIR)/vt_render ## Verify interactive Ctrl-F9 terminal handoff and preserved editor state
	@mkdir -p $(SAMPLE_RUN_DIR)
	@timeout 120 $(SAMPLE_RUN_ENV) $(SAMPLE_RUN_CC) $(SAMPLE_RUN_FLAGS) -Werror $(TIMUI_INCLUDE) -I. editor_profile.c -o $(SAMPLE_RUN_DIR)/borland_editor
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
check-borland-sample-window-controls-pty: $(BLDDIR)/borland_editor $(BLDDIR)/turbo_c $(BLDDIR)/vt_render $(TSTDIR)/regression/test_sample_window_controls.py $(TSTDIR)/regression/test_sample_terminal_resize.py ## Check painted native title/circle controls through an actual PTY
	@timeout 60 python3 $(TSTDIR)/regression/test_sample_window_controls.py --build $(BLDDIR) --renderer $(BLDDIR)/vt_render

# ============================================================================
# 4b. MOVED UI-TESTING MACHINERY — app-gated harness lanes from timui.h
# ============================================================================
# The app-stimulated test machinery moved from the library repository
# (tests/borland/ui_*) with the application. Lane names keep their upstream
# spellings so the coverage mapping stays traceable; paths follow this
# repository's tests/ layout and every consumer compile reads the pinned
# release headers through TIMUI_INCLUDE.

# --- build-borland-samples: both app binaries under one BLDDIR -------------
# The fresh-build receipt lanes (ui-replay-build-*, ui-replay-consume-fresh-*)
# drive this target with BLDDIR=<fresh dir> and the recording CC wrapper.
.PHONY: build-borland-samples
build-borland-samples: $(BLDDIR)/borland_editor $(BLDDIR)/turbo_c ## Build both app binaries (receipt lanes drive it with BLDDIR= and CC=)

# --- straight sample regression fixtures ------------------------------------
.PHONY: check-borland-sample-sidebar check-borland-sample-captions
.PHONY: check-borland-dock-input check-borland-menu-samples
check-borland-sample-sidebar: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_sidebar.c $(TSTDIR)/sample_native_fixture.h ## Check native sample opened-file provider and literal Open requests (C99/C11)
	@mkdir -p $(BLDDIR)/borland/sidebar
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_sidebar.c -o $(BLDDIR)/borland/sidebar/sample_c99
	@timeout 30 $(BLDDIR)/borland/sidebar/sample_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_sidebar.c -o $(BLDDIR)/borland/sidebar/sample_c11
	@timeout 30 $(BLDDIR)/borland/sidebar/sample_c11
check-borland-sample-captions: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_captions.c $(TSTDIR)/sample_native_fixture.h ## Check native sample caption/footer projection (C99/C11)
	@mkdir -p $(BLDDIR)/borland/captions
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_captions.c -o $(BLDDIR)/borland/captions/sample_c99
	@timeout 30 $(BLDDIR)/borland/captions/sample_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_captions.c -o $(BLDDIR)/borland/captions/sample_c11
	@timeout 30 $(BLDDIR)/borland/captions/sample_c11
check-borland-dock-input: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_dock_input.c $(TSTDIR)/sample_native_fixture.h ## Check dock input scrolling and the in-flight Ed refusal (C99/C11)
	@mkdir -p $(BLDDIR)/borland/dock-input
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_dock_input.c -o $(BLDDIR)/borland/dock-input/c99
	@timeout 90 $(BLDDIR)/borland/dock-input/c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_dock_input.c -o $(BLDDIR)/borland/dock-input/c11
	@timeout 90 $(BLDDIR)/borland/dock-input/c11
check-borland-menu-samples: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_menus.c $(TSTDIR)/sample_native_fixture.h ## Check real native sample nested command menus (C99/C11)
	@mkdir -p $(BLDDIR)/borland/menu-samples
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_menus.c -o $(BLDDIR)/borland/menu-samples/menu_samples
	@timeout 60 $(BLDDIR)/borland/menu-samples/menu_samples
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_menus.c -o $(BLDDIR)/borland/menu-samples/menu_samples_c11
	@timeout 60 $(BLDDIR)/borland/menu-samples/menu_samples_c11

.PHONY: check-borland-compiler-zoom-resize check-borland-compiler-zoom-resize-sanitizers
COMPILER_ZOOM_RESIZE_CASE ?= all
check-borland-compiler-zoom-resize: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_compiler_zoom_resize.c $(TSTDIR)/regression/test_sample_save_as.c ## Check compiler manual resize, Zoom restore and Escape cancellation with logical time
	@mkdir -p $(BLDDIR)/borland/compiler-zoom-resize
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_zoom_resize.c -o $(BLDDIR)/borland/compiler-zoom-resize/test_c99
	@timeout 60 $(BLDDIR)/borland/compiler-zoom-resize/test_c99 $(COMPILER_ZOOM_RESIZE_CASE)
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_zoom_resize.c -o $(BLDDIR)/borland/compiler-zoom-resize/test_c11
	@timeout 60 $(BLDDIR)/borland/compiler-zoom-resize/test_c11 $(COMPILER_ZOOM_RESIZE_CASE)
check-borland-compiler-zoom-resize-sanitizers: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_compiler_zoom_resize.c $(TSTDIR)/regression/test_sample_save_as.c ## Check compiler Zoom and resize ownership with ASan and fatal UBSan
	@mkdir -p $(BLDDIR)/borland/compiler-zoom-resize
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=address $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_zoom_resize.c -o $(BLDDIR)/borland/compiler-zoom-resize/test_asan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/compiler-zoom-resize/test_asan $(COMPILER_ZOOM_RESIZE_CASE)
	@timeout 120 $(SANENV) $(SANCC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror -fsanitize=undefined $(UBSAN_FATAL) $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_compiler_zoom_resize.c -o $(BLDDIR)/borland/compiler-zoom-resize/test_ubsan
	@$(SANRUNENV) timeout 60 $(BLDDIR)/borland/compiler-zoom-resize/test_ubsan $(COMPILER_ZOOM_RESIZE_CASE)

.PHONY: check-borland-menu-bar-modal check-borland-intelligence-fix
check-borland-menu-bar-modal: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_menu_bar_modal.c $(TSTDIR)/regression/test_sample_menu_bar.c $(TSTDIR)/sample_native_fixture.h ## Check modal input stays owned when F10 arrives
	@mkdir -p $(BLDDIR)/borland/menu-bar
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_menu_bar_modal.c -o $(BLDDIR)/borland/menu-bar/modal
	@timeout 30 $(BLDDIR)/borland/menu-bar/modal
check-borland-intelligence-fix: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_sample_intelligence_fix.c $(TSTDIR)/sample_native_fixture.h ## Check an async Quick Fix applies only to its requested document (F01, C99/C11)
	@mkdir -p $(BLDDIR)/borland/intelligence-fix
	@timeout 120 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_intelligence_fix.c -o $(BLDDIR)/borland/intelligence-fix/fix_c99
	@timeout 60 $(BLDDIR)/borland/intelligence-fix/fix_c99
	@timeout 120 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_sample_intelligence_fix.c -o $(BLDDIR)/borland/intelligence-fix/fix_c11
	@timeout 60 $(BLDDIR)/borland/intelligence-fix/fix_c11

.PHONY: check-borland-dock-sample check-borland-dialog-card-sample
check-borland-dock-sample: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_borland_dock_sample.c $(TSTDIR)/regression/dock_sample.inc ## Check dock toggles and placement at the real sample (C99/C11)
	@mkdir -p $(BLDDIR)/borland/dock-sample
	@timeout 180 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_borland_dock_sample.c -o $(BLDDIR)/borland/dock-sample/sample_c99
	@timeout 120 $(BLDDIR)/borland/dock-sample/sample_c99
	@timeout 180 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_borland_dock_sample.c -o $(BLDDIR)/borland/dock-sample/sample_c11
	@timeout 120 $(BLDDIR)/borland/dock-sample/sample_c11
check-borland-dialog-card-sample: $(BORLAND_SAMPLE_DEPS) $(TSTDIR)/regression/test_borland_dialog_card_sample.c $(TSTDIR)/regression/dialog_card_sample.inc ## Check the real sample's modal dialog cards and zoom refusal (C99/C11)
	@mkdir -p $(BLDDIR)/borland/dialog-card-sample
	@timeout 180 $(CC) $(TESTCFLAGS) -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_borland_dialog_card_sample.c -o $(BLDDIR)/borland/dialog-card-sample/sample_c99
	@timeout 120 $(BLDDIR)/borland/dialog-card-sample/sample_c99
	@timeout 180 $(CC) $(filter-out -std=c99,$(TESTCFLAGS)) -std=c11 -Werror $(TIMUI_INCLUDE) $(TSTDIR)/regression/test_borland_dialog_card_sample.c -o $(BLDDIR)/borland/dialog-card-sample/sample_c11
	@timeout 120 $(BLDDIR)/borland/dialog-card-sample/sample_c11

# --- ui_native: bounded SampleApp test seam ---------------------------------
UI_NATIVE_DIR := $(BLDDIR)/ui-native
UI_NATIVE_SOURCE := $(TSTDIR)/ui_native
UI_NATIVE_FLAGS := -std=c11 -Werror=vla -pedantic -Wall -Wextra -Werror -pthread $(TIMUI_INCLUDE)
UI_NATIVE_ADAPTER := $(UI_NATIVE_SOURCE)/runner.c
.PHONY: check-borland-ui-native check-borland-ui-native-asan check-borland-ui-native-ubsan
check-borland-ui-native: $(UI_NATIVE_SOURCE)/test_runner.c $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(UI_NATIVE_SOURCE)/regression/stopped_app.inc $(BORLAND_SAMPLE_DEPS) ## Check bounded actual SampleApp actions, observations, debt and ownership
	@mkdir -p $(UI_NATIVE_DIR)
	@timeout 180 $(CC) $(UI_NATIVE_FLAGS) $(UI_NATIVE_SOURCE)/test_runner.c $(UI_NATIVE_ADAPTER) -o $(UI_NATIVE_DIR)/test_runner
	@timeout 60 env -u TIMUI_TRACE $(UI_NATIVE_DIR)/test_runner
check-borland-ui-native-asan: $(UI_NATIVE_SOURCE)/test_runner.c $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(UI_NATIVE_SOURCE)/regression/stopped_app.inc $(BORLAND_SAMPLE_DEPS) ## Check native session ownership under AddressSanitizer
	@mkdir -p $(UI_NATIVE_DIR)
	@timeout 180 $(SANENV) $(SANCC) $(UI_NATIVE_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=address $(UI_NATIVE_SOURCE)/test_runner.c $(UI_NATIVE_ADAPTER) -o $(UI_NATIVE_DIR)/test_runner_asan
	@timeout 60 env -u TIMUI_TRACE $(UI_NATIVE_DIR)/test_runner_asan
check-borland-ui-native-ubsan: $(UI_NATIVE_SOURCE)/test_runner.c $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(UI_NATIVE_SOURCE)/regression/stopped_app.inc $(BORLAND_SAMPLE_DEPS) ## Check native session protocol with fatal UndefinedBehaviorSanitizer
	@mkdir -p $(UI_NATIVE_DIR)
	@timeout 180 $(SANENV) $(SANCC) $(UI_NATIVE_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=undefined $(UBSAN_FATAL) $(UI_NATIVE_SOURCE)/test_runner.c $(UI_NATIVE_ADAPTER) -o $(UI_NATIVE_DIR)/test_runner_ubsan
	@timeout 60 env -u TIMUI_TRACE $(SANRUNENV) $(UI_NATIVE_DIR)/test_runner_ubsan

# --- ui_native_process: the real-process wire helper ------------------------
UI_PROCESS_DIR := $(BLDDIR)/ui-native-process
UI_PROCESS_FLAGS := -std=c11 -Werror=vla -pedantic -Wall -Wextra -Werror -pthread $(TIMUI_INCLUDE)
ifeq ($(UNAME_S),Darwin)
UI_PROCESS_FLAGS += -D_DARWIN_C_SOURCE=
endif
UI_APP_COMPARE_HELPER := $(UI_PROCESS_DIR)/helper
$(UI_PROCESS_DIR)/helper: $(TSTDIR)/ui_native_process/main.c $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(BORLAND_SAMPLE_DEPS)
	@mkdir -p $(@D)
	@timeout 180 $(CC) $(UI_PROCESS_FLAGS) $(TSTDIR)/ui_native_process/main.c $(UI_NATIVE_ADAPTER) -o $@
.PHONY: check-borland-ui-native-process check-borland-ui-native-process-directory
.PHONY: check-borland-ui-native-process-fixture-clock check-borland-ui-native-process-frame-allowance
check-borland-ui-native-process: $(UI_PROCESS_DIR)/helper ## Check fresh helper processes, bounded wire, copies and lifecycle controls
	@UI_NATIVE_PROCESS_BIN="$(abspath $(UI_PROCESS_DIR)/helper)" timeout 90 env -u TIMUI_TRACE python3 -B -m unittest discover -s $(TSTDIR)/ui_native_process -p 'test_*.py' -v
check-borland-ui-native-process-directory: $(TSTDIR)/ui_native/regression/fixture_directory.c $(UI_PROCESS_DIR)/helper ## Check caller-owned native fixture directories and refusal cleanup
	@mkdir -p $(UI_PROCESS_DIR)
	@timeout 180 $(CC) $(UI_PROCESS_FLAGS) $(TSTDIR)/ui_native/regression/fixture_directory.c $(UI_NATIVE_ADAPTER) -o $(UI_PROCESS_DIR)/directory
	@timeout 60 env -u TIMUI_TRACE $(UI_PROCESS_DIR)/directory
check-borland-ui-native-process-fixture-clock: $(UI_PROCESS_DIR)/helper ## Check exact capture readiness and bounded private fixture timing
	@PYTHONPATH="$(abspath $(TSTDIR)/ui_native_process)" timeout 45 env -u TIMUI_TRACE python3 -B -m unittest discover -s $(TSTDIR)/ui_native_process/regression -p 'test_fixture_clock.py' -v
check-borland-ui-native-process-frame-allowance: $(UI_PROCESS_DIR)/helper ## Check each submitted frame allowance with bounded fake helper responses
	@PYTHONPATH="$(abspath $(TSTDIR)/ui_native_process)" timeout 45 env -u TIMUI_TRACE python3 -B -m unittest discover -s $(TSTDIR)/ui_native_process/regression -p 'test_frame_allowance.py' -v

# --- ui_clock_edges: the app-consuming acceptance cases ---------------------
# search_ack_clock and transport_clock stayed with the library (sample-free).
UI_CLOCK_EDGES_DIR := $(BLDDIR)/ui-clock-edges
UI_CLOCK_EDGES_FLAGS := -std=c11 -Werror=vla -pedantic -Wall -Wextra -Werror -pthread $(TIMUI_INCLUDE)
.PHONY: check-borland-ui-clock-edges check-borland-ui-clock-edges-stock-timing
.PHONY: check-borland-ui-clock-edges-search-paste check-borland-ui-clock-edges-asan
.PHONY: check-borland-ui-clock-edges-ubsan
check-borland-ui-clock-edges: check-borland-ui-clock-edges-stock-timing check-borland-ui-clock-edges-search-paste ## Check the sample clock-edge acceptance cases that moved with the app
check-borland-ui-clock-edges-stock-timing: $(TSTDIR)/ui_clock_edges/test_stock_timing.c $(TSTDIR)/ui_clock_edges/fixture.h $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(BORLAND_SAMPLE_DEPS) ## Check stock 40ms repeat, 80ms drag and due-time release
	@mkdir -p $(UI_CLOCK_EDGES_DIR)
	@timeout 180 $(CC) $(UI_CLOCK_EDGES_FLAGS) $(TSTDIR)/ui_clock_edges/test_stock_timing.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_EDGES_DIR)/stock_timing
	@timeout 60 env -u TIMUI_TRACE $(UI_CLOCK_EDGES_DIR)/stock_timing
check-borland-ui-clock-edges-search-paste: $(TSTDIR)/ui_clock_edges/test_search_paste.c $(TSTDIR)/ui_clock_edges/fixture.h $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(BORLAND_SAMPLE_DEPS) ## Check frozen Search request/cancel and actual one-Undo/Redo paste
	@mkdir -p $(UI_CLOCK_EDGES_DIR)
	@timeout 180 $(CC) $(UI_CLOCK_EDGES_FLAGS) $(TSTDIR)/ui_clock_edges/test_search_paste.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_EDGES_DIR)/search_paste
	@timeout 60 env -u TIMUI_TRACE $(UI_CLOCK_EDGES_DIR)/search_paste
check-borland-ui-clock-edges-asan: ## Check the moved clock edge cases under AddressSanitizer
	@mkdir -p $(UI_CLOCK_EDGES_DIR)
	@timeout 180 $(SANENV) $(SANCC) $(UI_CLOCK_EDGES_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=address $(TSTDIR)/ui_clock_edges/test_stock_timing.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_EDGES_DIR)/stock_timing_asan
	@timeout 180 $(SANENV) $(SANCC) $(UI_CLOCK_EDGES_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=address $(TSTDIR)/ui_clock_edges/test_search_paste.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_EDGES_DIR)/search_paste_asan
	@for name in stock_timing search_paste; do timeout 60 env -u TIMUI_TRACE $(UI_CLOCK_EDGES_DIR)/$${name}_asan; done
check-borland-ui-clock-edges-ubsan: ## Check the moved clock edge cases under fatal UndefinedBehaviorSanitizer
	@mkdir -p $(UI_CLOCK_EDGES_DIR)
	@timeout 180 $(SANENV) $(SANCC) $(UI_CLOCK_EDGES_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=undefined $(UBSAN_FATAL) $(TSTDIR)/ui_clock_edges/test_stock_timing.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_EDGES_DIR)/stock_timing_ubsan
	@timeout 180 $(SANENV) $(SANCC) $(UI_CLOCK_EDGES_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=undefined $(UBSAN_FATAL) $(TSTDIR)/ui_clock_edges/test_search_paste.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_EDGES_DIR)/search_paste_ubsan
	@for name in stock_timing search_paste; do timeout 60 env -u TIMUI_TRACE $(SANRUNENV) $(UI_CLOCK_EDGES_DIR)/$${name}_ubsan; done

# --- ui_app_compare: fresh-process model/application comparisons ------------
UI_APP_COMPARE_ENV := env PYTHONPATH=$(TSTDIR)/ui_app_compare:$(TSTDIR)/ui_stateful:$(TSTDIR)/ui_strategy:$(TSTDIR)/ui_native_process
.PHONY: check-borland-ui-app-compare-contract check-borland-ui-app-compare
.PHONY: check-borland-ui-app-compare-history check-borland-ui-app-compare-read-only-column
check-borland-ui-app-compare-contract: $(wildcard $(TSTDIR)/ui_app_compare/*.py $(TSTDIR)/ui_app_compare/regression/*.py) $(TSTDIR)/ui_strategy/actions.py $(TSTDIR)/ui_stateful/model_ascii.py ## Check fixed model/app wire and copied-observation contracts
	@$(UI_APP_COMPARE_ENV) timeout 30 python3 -B -m unittest discover -s $(TSTDIR)/ui_app_compare -p 'test_contract*.py' -v
check-borland-ui-app-compare: check-borland-ui-app-compare-contract $(UI_APP_COMPARE_HELPER) ## Compare bounded ASCII/LF cases in fresh native processes under both key profiles
	@$(UI_APP_COMPARE_ENV) UI_NATIVE_PROCESS_BIN="$(abspath $(UI_APP_COMPARE_HELPER))" timeout 90 python3 -B -m unittest discover -s $(TSTDIR)/ui_app_compare -p 'test_app*.py' -v
check-borland-ui-app-compare-history: $(UI_APP_COMPARE_HELPER) ## Characterize consecutive clipboard Paste and Undo through fresh app processes
	@$(UI_APP_COMPARE_ENV) UI_NATIVE_PROCESS_BIN="$(abspath $(UI_APP_COMPARE_HELPER))" timeout 30 python3 -B -m unittest -v test_app.ActualApplication.test_consecutive_clipboard_paste_has_separate_history_and_detects_coalesced_control
check-borland-ui-app-compare-read-only-column: $(UI_APP_COMPARE_HELPER) ## Characterize refused read-only edits between vertical movements through fresh app processes
	@$(UI_APP_COMPARE_ENV) UI_NATIVE_PROCESS_BIN="$(abspath $(UI_APP_COMPARE_HELPER))" timeout 60 python3 -B -m unittest -v regression.test_app_read_only_column

# --- ui_consumer_review: additive consumer review regressions ---------------
UI_CONSUMER_REVIEW_DIR := $(TSTDIR)/ui_consumer_review
.PHONY: ui-consumer-review ui-consumer-review-teardown ui-consumer-review-binary
.PHONY: ui-consumer-review-unavailable
ui-consumer-review: ui-consumer-review-teardown ui-consumer-review-binary ## Run additive consumer review regressions
ui-consumer-review: ui-consumer-review-unavailable
ui-consumer-review-teardown: $(UI_CONSUMER_REVIEW_DIR)/regression/test_missing_teardown_evidence.py ## Require explicit clean teardown evidence before completion
	@timeout 60 python3 $(UI_CONSUMER_REVIEW_DIR)/regression/test_missing_teardown_evidence.py
ui-consumer-review-binary: $(UI_CONSUMER_REVIEW_DIR)/regression/test_bound_binary_identity.py ## Keep bound binary identity and original default-driver failures
	@timeout 60 python3 $(UI_CONSUMER_REVIEW_DIR)/regression/test_bound_binary_identity.py
ui-consumer-review-unavailable: $(UI_CONSUMER_REVIEW_DIR)/regression/test_unavailable_binary_identity.py ## Report unavailable or invalid binary pins as mismatches
	@timeout 60 python3 $(UI_CONSUMER_REVIEW_DIR)/regression/test_unavailable_binary_identity.py

# --- ui-replay: build receipts, replay, consume, window machinery -----------
UI_REPLAY_DIR := $(TSTDIR)/ui_replay
UI_REPLAY_SESSION_CASE ?=
UI_REPLAY_READINESS_CASE ?=
UI_REPLAY_WINDOW_CASE ?=
UI_REPLAY_WINDOW_BUILD ?= $(BLDDIR)
UI_REPLAY_WINDOW_LIB := $(BLDDIR)/ui-vterm/libui_vterm.so
UI_REPLAY_BUNDLE_VERIFY_CASE ?= WindowBundleVerify
UI_REPLAY_RESIZE_CASE ?=
UI_REPLAY_RESIZE_EVIDENCE_CASE ?=
UI_REPLAY_HELP_ORACLES_CASE ?=
UI_REPLAY_HELP_ORACLE_INPUT_TYPE_CASE ?=
UI_REPLAY_WITNESS_HELP_CASE ?=
UI_REPLAY_WITNESS_HELP_GAPS_CASE ?=
UI_REPLAY_WITNESS_HELP_BINDING_CASE ?=
UI_REPLAY_WITNESS_HELP_TOP_ROW_CASE ?=
UI_REPLAY_WITNESS_HELP_LIVE_CASE ?=
UI_REPLAY_ENCODING_SCROLL_KEYS_CASE ?=
UI_REPLAY_SCENARIO_CASE ?=
UI_REPLAY_SCENARIO_REGRESSION_CASE ?=
UI_REPLAY_BUILD_RECEIPT_CASE ?=
UI_REPLAY_BUILD_RECEIPT_RELATIVE_PATHS_CASE ?=
UI_REPLAY_BUILD_RECEIPT_SYMLINK_PARENTS_CASE ?=
UI_REPLAY_RUN_COMMAND_REGRESSION_CASE ?=
UI_REPLAY_RUN_COMMAND_CAPTURE_FAULTS_CASE ?=
UI_REPLAY_RUN_COMMAND_CLEANUP_BEFORE_FALLBACK_CASE ?=
UI_REPLAY_RUN_COMMAND_CLEANUP_PRIMARY_CASE ?=
UI_REPLAY_INITIAL_GROUP_CLEANUP_CASE ?=
UI_REPLAY_BUILD_SMOKE_CASE ?=
UI_REPLAY_CC_WRAPPER_CASE ?=
UI_REPLAY_CONSUME_CASE ?=
UI_REPLAY_CONSUME_LIVE_CASE ?=
UI_REPLAY_CONSUME_FRESH_LIVE_CASE ?=
UI_REPLAY_CONSUME_FRESH_ACCEPTANCE_CASE ?=
UI_REPLAY_CONSUME_FRESH_ACCEPTANCE_SPACES_CASE ?=
UI_REPLAY_CONSUME_QUIT_EARLY_CASE ?=
UI_REPLAY_CONSUME_EVIDENCE_CASE ?=
UI_REPLAY_CONSUME_FRESH_CASE ?=
UI_REPLAY_CONSUME_COMPLETION_CASE ?=
UI_REPLAY_CONSUMER_REPLAY_CASE ?=
UI_REPLAY_CONSUMER_RESIZE_STATE_CASE ?=
UI_REPLAY_CONSUMER_SPACES_QUIT_CASE ?=
UI_REPLAY_COMPLETION_STRICT_CASE ?=

# The Screen bridge over packaged libvterm backs the live replay lanes; the
# upstream ui_vterm synthetic gates stayed with the library.
$(UI_REPLAY_WINDOW_LIB): $(TSTDIR)/ui_vterm/session.c $(TSTDIR)/ui_vterm/session.h
	@mkdir -p $(@D)
	@timeout 120 $(CC) -std=c11 -Werror=vla -pedantic -Wall -Wextra -Werror -shared -fPIC $$(pkg-config --cflags vterm) $(TSTDIR)/ui_vterm/session.c $$(pkg-config --libs vterm) -o $@

.PHONY: ui-replay-validator ui-replay-bundle ui-replay-session ui-replay-semantics
.PHONY: ui-replay-k0 ui-replay-readiness ui-replay-window ui-replay-bundle-verify
.PHONY: ui-replay-resize ui-replay-resize-evidence ui-replay-help-oracles
.PHONY: ui-replay-help-oracle-input-type ui-replay-witness-help ui-replay-witness-help-gaps
.PHONY: ui-replay-witness-help-binding ui-replay-witness-help-top-row ui-replay-witness-help-live
.PHONY: ui-replay-encoding-scroll-keys ui-replay-scenario ui-replay-scenario-regression
.PHONY: ui-replay-build-receipt ui-replay-build-receipt-relative-paths
.PHONY: ui-replay-build-receipt-symlink-parents ui-replay-run-command-regression
.PHONY: ui-replay-run-command-capture-faults ui-replay-run-command-cleanup-before-fallback
.PHONY: ui-replay-run-command-cleanup-primary ui-replay-initial-group-cleanup
.PHONY: ui-replay-build-smoke ui-replay-cc-wrapper ui-replay-consume ui-replay-consume-live
.PHONY: ui-replay-consume-fresh-live ui-replay-consume-fresh-acceptance
.PHONY: ui-replay-consume-fresh-acceptance-spaces ui-replay-consume-quit-early
.PHONY: ui-replay-consume-evidence ui-replay-consume-fresh ui-replay-consume-completion
.PHONY: ui-replay-consumer-replay ui-replay-consumer-resize-state ui-replay-consumer-spaces-quit
.PHONY: ui-replay-completion-strict ui-fixture-cleanup-native
ui-replay-validator: $(UI_REPLAY_DIR)/test_trace_validator.py ## Run trace v1 validator tests (lane A, A01)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_trace_validator.py
ui-replay-bundle: $(UI_REPLAY_DIR)/test_failure_bundle.py ## Run failure-bundle writer tests (lane A, A02/A03)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_failure_bundle.py
ui-replay-session: $(UI_REPLAY_DIR)/test_pty_session.py ## Run PTY session/chronology tests (lane A, A04/A06)
	@timeout 180 python3 $(UI_REPLAY_DIR)/test_pty_session.py $(UI_REPLAY_SESSION_CASE)
ui-replay-semantics: $(UI_REPLAY_DIR)/test_encoding.py $(UI_REPLAY_DIR)/test_targets.py ## Run semantic encoding/target tests (lane A, A05)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_encoding.py
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_targets.py
ui-replay-k0: ui-replay-validator ui-replay-bundle ## Run lane-A K0 contract/harness tests
ui-replay-readiness: $(UI_REPLAY_DIR)/test_readiness.py ## Run readiness/progress tests (lane A, A07)
	@timeout 120 python3 $(UI_REPLAY_DIR)/test_readiness.py $(UI_REPLAY_READINESS_CASE)
ui-replay-window: $(UI_REPLAY_DIR)/test_window_replay.py build-borland-samples $(UI_REPLAY_WINDOW_LIB) ## Replay window controls on real apps (lane A, A08)
	@timeout 300 python3 $(UI_REPLAY_DIR)/test_window_replay.py --build $(abspath $(UI_REPLAY_WINDOW_BUILD)) --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_WINDOW_CASE)
ui-replay-bundle-verify: $(UI_REPLAY_DIR)/test_window_replay.py $(UI_REPLAY_WINDOW_LIB) ## Verify failure-bundle evidence shape without live apps (lane A, A08)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_window_replay.py --build $(abspath $(UI_REPLAY_WINDOW_BUILD)) --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_BUNDLE_VERIFY_CASE)
ui-replay-resize: $(UI_REPLAY_DIR)/regression/test_replay_resize.py ## Run Replay.resize U1 guards alone (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_replay_resize.py $(UI_REPLAY_RESIZE_CASE)
ui-replay-resize-evidence: $(UI_REPLAY_DIR)/regression/test_replay_resize_evidence.py ## Run Replay.resize evidence guards alone (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_replay_resize_evidence.py $(UI_REPLAY_RESIZE_EVIDENCE_CASE)
ui-replay-help-oracles: $(UI_REPLAY_DIR)/regression/test_help_oracles.py ## Run Help paint pure-oracle guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_help_oracles.py $(UI_REPLAY_HELP_ORACLES_CASE)
ui-replay-help-oracle-input-type: $(UI_REPLAY_DIR)/regression/test_help_oracle_input_type.py ## Run CUP input bytes-only regression without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_help_oracle_input_type.py $(UI_REPLAY_HELP_ORACLE_INPUT_TYPE_CASE)
ui-replay-witness-help: $(UI_REPLAY_DIR)/regression/test_witness_help.py ## Run synthetic witness_help guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_witness_help.py $(UI_REPLAY_WITNESS_HELP_CASE)
ui-replay-witness-help-gaps: $(UI_REPLAY_DIR)/regression/test_witness_help_contract_gaps.py ## Run witness contract-gap guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_witness_help_contract_gaps.py $(UI_REPLAY_WITNESS_HELP_GAPS_CASE)
ui-replay-witness-help-binding: $(UI_REPLAY_DIR)/regression/test_witness_help_binding.py ## Run witness chrome/ID binding guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_witness_help_binding.py $(UI_REPLAY_WITNESS_HELP_BINDING_CASE)
ui-replay-witness-help-top-row: $(UI_REPLAY_DIR)/regression/test_witness_help_top_row.py ## Run witness top-row strict-structure guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_witness_help_top_row.py $(UI_REPLAY_WITNESS_HELP_TOP_ROW_CASE)
ui-replay-witness-help-live: $(UI_REPLAY_DIR)/regression/test_witness_help_live.py build-borland-samples $(UI_REPLAY_WINDOW_LIB) ## Run live Help-witness acceptance on the editor profile app (lane A, A09)
	@timeout 300 python3 $(UI_REPLAY_DIR)/regression/test_witness_help_live.py --build $(abspath $(UI_REPLAY_WINDOW_BUILD)) --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_WITNESS_HELP_LIVE_CASE)
ui-replay-encoding-scroll-keys: $(UI_REPLAY_DIR)/regression/test_encoding_scroll_keys.py ## Run scroll-key encoder guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_encoding_scroll_keys.py $(UI_REPLAY_ENCODING_SCROLL_KEYS_CASE)
ui-replay-scenario: $(UI_REPLAY_DIR)/test_scenario_v1.py ## Run scenario v1 schema tests without live apps (lane A, A11 slice 1)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_scenario_v1.py $(UI_REPLAY_SCENARIO_CASE)
ui-replay-scenario-regression: $(UI_REPLAY_DIR)/regression/test_scenario_v1_depth.py ## Run scenario v1 depth regression without live apps (lane A, A11 slice 1)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_scenario_v1_depth.py $(UI_REPLAY_SCENARIO_REGRESSION_CASE)
ui-replay-build-receipt: $(UI_REPLAY_DIR)/test_build_receipt.py ## Run fresh-build receipt tests with fakes only (lane A, A11 slice 2)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_build_receipt.py $(UI_REPLAY_BUILD_RECEIPT_CASE)
ui-replay-build-receipt-relative-paths: $(UI_REPLAY_DIR)/regression/test_build_receipt_relative_paths.py ## Run relative-path receipt guards alone (lane A, A11 slice 2)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_build_receipt_relative_paths.py $(UI_REPLAY_BUILD_RECEIPT_RELATIVE_PATHS_CASE)
ui-replay-build-receipt-symlink-parents: $(UI_REPLAY_DIR)/regression/test_build_receipt_symlink_parents.py ## Run symlink-parent receipt guards alone (lane A, A11 slice 2)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_build_receipt_symlink_parents.py $(UI_REPLAY_BUILD_RECEIPT_SYMLINK_PARENTS_CASE)
ui-replay-run-command-regression: $(UI_REPLAY_DIR)/regression/test_run_command.py ## Run run_command ownership regression guards alone (lane A, A11 slice 2)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_run_command.py $(UI_REPLAY_RUN_COMMAND_REGRESSION_CASE)
ui-replay-run-command-capture-faults: $(UI_REPLAY_DIR)/regression/test_run_command_capture_faults.py ## Run run_command capture-fault ownership guards alone (lane A, A11)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_run_command_capture_faults.py $(UI_REPLAY_RUN_COMMAND_CAPTURE_FAULTS_CASE)
ui-replay-run-command-cleanup-before-fallback: $(UI_REPLAY_DIR)/regression/test_run_command_cleanup_before_fallback.py ## Run run_command cleanup-before-fallback guards alone (lane A, A11)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_run_command_cleanup_before_fallback.py $(UI_REPLAY_RUN_COMMAND_CLEANUP_BEFORE_FALLBACK_CASE)
ui-replay-run-command-cleanup-primary: $(UI_REPLAY_DIR)/regression/test_run_command_cleanup_primary.py ## Run run_command cleanup-primary guards alone (lane A, A11)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_run_command_cleanup_primary.py $(UI_REPLAY_RUN_COMMAND_CLEANUP_PRIMARY_CASE)
ui-replay-initial-group-cleanup: $(UI_REPLAY_DIR)/regression/test_initial_group_cleanup.py ## Run initial-group cleanup regression alone (lane A, A11 slice 2)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_initial_group_cleanup.py $(UI_REPLAY_INITIAL_GROUP_CLEANUP_CASE)
ui-replay-build-smoke: $(UI_REPLAY_DIR)/test_build_smoke.py ## Build the real apps through Make plus wrapper receipt (lane A, A11 slice 2)
	@timeout 300 python3 $(UI_REPLAY_DIR)/test_build_smoke.py $(UI_REPLAY_BUILD_SMOKE_CASE)
ui-replay-cc-wrapper: $(UI_REPLAY_DIR)/test_cc_wrapper.py ## Run CC wrapper tests against a fake compiler (lane A, A11 slice 2)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_cc_wrapper.py $(UI_REPLAY_CC_WRAPPER_CASE)
ui-replay-consume: $(UI_REPLAY_DIR)/test_consumer_v1.py ## Run closed-consumer tests without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_consumer_v1.py $(UI_REPLAY_CONSUME_CASE)
ui-replay-consume-live: $(UI_REPLAY_DIR)/test_consumer_live.py build-borland-samples $(UI_REPLAY_WINDOW_LIB) ## Consume window-controls-v1 on provided binaries, diagnostic (lane A, A11 slice 3)
	@timeout 300 python3 $(UI_REPLAY_DIR)/test_consumer_live.py --build $(abspath $(UI_REPLAY_WINDOW_BUILD)) --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_CONSUME_LIVE_CASE)
ui-replay-consume-fresh-live: $(UI_REPLAY_DIR)/test_consumer_fresh_live.py $(UI_REPLAY_WINDOW_LIB) ## Consume window-controls-v1 on fresh receipts (lane A, A11 slice 3)
	@timeout 600 python3 $(UI_REPLAY_DIR)/test_consumer_fresh_live.py --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_CONSUME_FRESH_LIVE_CASE)
ui-replay-consume-fresh-acceptance: $(UI_REPLAY_DIR)/test_consumer_fresh_acceptance.py $(UI_REPLAY_WINDOW_LIB) ## Consume window-controls-v1 through the true fresh entry on real apps (lane A, A11 slice 3)
	@timeout 600 python3 $(UI_REPLAY_DIR)/test_consumer_fresh_acceptance.py --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_CONSUME_FRESH_ACCEPTANCE_CASE)
ui-replay-consume-fresh-acceptance-spaces: $(UI_REPLAY_DIR)/test_consumer_fresh_acceptance_spaces.py $(UI_REPLAY_WINDOW_LIB) ## Consume a spaced fixture through the true fresh entry on real apps (lane A, A11 slice 3)
	@timeout 600 python3 $(UI_REPLAY_DIR)/test_consumer_fresh_acceptance_spaces.py --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_CONSUME_FRESH_ACCEPTANCE_SPACES_CASE)
ui-replay-consume-quit-early: $(UI_REPLAY_DIR)/test_consumer_quit_early.py $(UI_REPLAY_WINDOW_LIB) ## Quit the real app right after launch acceptance, keep the original error (lane A, A11 slice 3)
	@timeout 600 python3 $(UI_REPLAY_DIR)/test_consumer_quit_early.py --library $(abspath $(UI_REPLAY_WINDOW_LIB)) $(UI_REPLAY_CONSUME_QUIT_EARLY_CASE)
ui-replay-consume-evidence: $(UI_REPLAY_DIR)/test_consumer_evidence.py ## Run fresh-entry evidence forwarding tests without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_consumer_evidence.py $(UI_REPLAY_CONSUME_EVIDENCE_CASE)
ui-replay-consume-fresh: $(UI_REPLAY_DIR)/test_consumer_fresh.py ## Run fresh-entry and shared-helper tests without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_consumer_fresh.py $(UI_REPLAY_CONSUME_FRESH_CASE)
ui-replay-consume-completion: $(UI_REPLAY_DIR)/test_consumer_completion.py ## Run fresh completion-contract tests without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/test_consumer_completion.py $(UI_REPLAY_CONSUME_COMPLETION_CASE)
ui-replay-consumer-replay: $(UI_REPLAY_DIR)/regression/test_consumer_replay.py ## Run default-replay interface and ownership regression without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_consumer_replay.py $(UI_REPLAY_CONSUMER_REPLAY_CASE)
ui-replay-consumer-resize-state: $(UI_REPLAY_DIR)/regression/test_consumer_resize_state.py ## Run consumer resize-state guards without live apps (lane A, A09)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_consumer_resize_state.py $(UI_REPLAY_CONSUMER_RESIZE_STATE_CASE)
ui-replay-consumer-spaces-quit: $(UI_REPLAY_DIR)/regression/test_consumer_spaces_quit.py ## Run spaced-fixture and early-quit pair without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_consumer_spaces_quit.py $(UI_REPLAY_CONSUMER_SPACES_QUIT_CASE)
ui-replay-completion-strict: $(UI_REPLAY_DIR)/regression/test_consumer_completion_strict.py ## Run strict completion-verdict guards without live apps (lane A, A11 slice 3)
	@timeout 60 python3 $(UI_REPLAY_DIR)/regression/test_consumer_completion_strict.py $(UI_REPLAY_COMPLETION_STRICT_CASE)

# Paired owned-fixture deletion faults; the campaign evidence half joined with
# the generated-campaign family (timui.h deprecation, 2026-10-24).
ui-fixture-cleanup-native: $(TSTDIR)/ui_native_process/regression/test_fixture_cleanup_primary.py ## Check paired owned fixture deletion faults without native launches
	@timeout 60 python3 -B $(TSTDIR)/ui_native_process/regression/test_fixture_cleanup_primary.py
ui-fixture-cleanup-campaign: $(TSTDIR)/ui_app_campaign/regression/test_fixture_cleanup_evidence.py $(TSTDIR)/ui_native_process/regression/test_fixture_cleanup_primary.py ## Retain primary campaign kind and exact raw files with cleanup faults
	@timeout 60 python3 -B $(TSTDIR)/ui_app_campaign/regression/test_fixture_cleanup_evidence.py
.PHONY: ui-fixture-cleanup ui-fixture-cleanup-campaign
ui-fixture-cleanup: ui-fixture-cleanup-native ui-fixture-cleanup-campaign ## Preserve native primary failures and secondary fixture cleanup evidence

# --- lanes received from the timui.h deprecation (2026-10-24) ---------------
# The library repository retired the Turbo app and its borrowed harnesses.
# The synthetic/model lanes below drive this application's helper and stay
# beside it; lane names keep their upstream spelling.

# ui_clock: the clocked-runner seam contract (backward-time refusal, per-runner
# clocks, frozen drain/paste); ui_clock_edges holds the app timing cases.
UI_CLOCK_DIR := $(BLDDIR)/ui-clock
UI_CLOCK_FLAGS := -std=c11 -Werror=vla -pedantic -Wall -Wextra -Werror -pthread $(TIMUI_INCLUDE)
.PHONY: check-borland-ui-clock check-borland-ui-clock-asan check-borland-ui-clock-ubsan
check-borland-ui-clock: $(TSTDIR)/ui_clock/test_clock.c $(TSTDIR)/ui_clock/clock_contract.h $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(BORLAND_SAMPLE_DEPS) ## Check additive per-runner clock contract, ESC boundaries, frozen drain and paste
	@mkdir -p $(UI_CLOCK_DIR)
	@timeout 180 $(CC) $(UI_CLOCK_FLAGS) $(TSTDIR)/ui_clock/test_clock.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_DIR)/test_clock
	@timeout 60 env -u TIMUI_TRACE $(UI_CLOCK_DIR)/test_clock
check-borland-ui-clock-asan: $(TSTDIR)/ui_clock/test_clock.c $(TSTDIR)/ui_clock/clock_contract.h $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(BORLAND_SAMPLE_DEPS) ## Check clocked runner ownership under AddressSanitizer
	@mkdir -p $(UI_CLOCK_DIR)
	@timeout 180 $(SANENV) $(SANCC) $(UI_CLOCK_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=address $(TSTDIR)/ui_clock/test_clock.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_DIR)/test_clock_asan
	@timeout 60 env -u TIMUI_TRACE $(UI_CLOCK_DIR)/test_clock_asan
check-borland-ui-clock-ubsan: $(TSTDIR)/ui_clock/test_clock.c $(TSTDIR)/ui_clock/clock_contract.h $(UI_NATIVE_ADAPTER) $(UI_NATIVE_SOURCE)/runner.h $(BORLAND_SAMPLE_DEPS) ## Check clock acceptance under fatal UndefinedBehaviorSanitizer
	@mkdir -p $(UI_CLOCK_DIR)
	@timeout 180 $(SANENV) $(SANCC) $(UI_CLOCK_FLAGS) -g -O1 -fno-omit-frame-pointer -fsanitize=undefined $(UBSAN_FATAL) $(TSTDIR)/ui_clock/test_clock.c $(UI_NATIVE_ADAPTER) -o $(UI_CLOCK_DIR)/test_clock_ubsan
	@timeout 60 env -u TIMUI_TRACE $(SANRUNENV) $(UI_CLOCK_DIR)/test_clock_ubsan

UI_APP_GENERATED_DIR := $(TSTDIR)/ui_app_generated
UI_APP_GENERATED_ENV := env PYTHONPATH=$(UI_APP_GENERATED_DIR):$(TSTDIR)/ui_app_compare:$(TSTDIR)/ui_stateful:$(TSTDIR)/ui_strategy HYPOTHESIS_STORAGE_DIRECTORY=$(BLDDIR)/ui-app-generated/hypothesis
.PHONY: check-borland-ui-app-generated-contract
check-borland-ui-app-generated-contract: $(wildcard $(UI_APP_GENERATED_DIR)/*.py) $(TSTDIR)/ui_strategy/actions.py $(TSTDIR)/ui_stateful/model_ascii.py $(TSTDIR)/ui_app_compare/app_compare.py ## Check bounded generated ASCII/LF case validation and concrete roundtrips
	@$(UI_APP_GENERATED_ENV) timeout 30 python3 -B $(UI_APP_GENERATED_DIR)/test_generated_contract.py -v

UI_APP_CAMPAIGN_DIR := $(TSTDIR)/ui_app_campaign
UI_APP_CAMPAIGN_ENV := env PYTHONPATH=$(UI_APP_CAMPAIGN_DIR):$(TSTDIR)/ui_app_generated:$(TSTDIR)/ui_app_compare:$(TSTDIR)/ui_native_process:$(TSTDIR)/ui_stateful:$(TSTDIR)/ui_strategy HYPOTHESIS_STORAGE_DIRECTORY=$(BLDDIR)/ui-app-campaign/hypothesis
.PHONY: check-borland-ui-app-campaign-contract check-borland-ui-app-campaign-replay-budget
check-borland-ui-app-campaign-contract: $(wildcard $(UI_APP_CAMPAIGN_DIR)/*.py) $(TSTDIR)/ui_app_generated/generated_ascii.py $(TSTDIR)/ui_native_process/bridge.py $(TSTDIR)/ui_app_compare/app_compare.py $(TSTDIR)/ui_strategy/actions.py $(TSTDIR)/ui_stateful/model_ascii.py ## Check retained generated app evidence and concrete replay with synthetic bridge controls
	@$(UI_APP_CAMPAIGN_ENV) timeout 30 python3 -B $(UI_APP_CAMPAIGN_DIR)/test_campaign_contract.py -v
check-borland-ui-app-campaign-replay-budget: $(UI_APP_CAMPAIGN_DIR)/regression/test_replay_byte_budget.py $(UI_APP_CAMPAIGN_DIR)/campaign_ascii.py $(TSTDIR)/ui_strategy/actions.py ## Check bounded concrete replay file reads before bridge launch
	@$(UI_APP_CAMPAIGN_ENV) timeout 30 python3 -B $(UI_APP_CAMPAIGN_DIR)/regression/test_replay_byte_budget.py -v

UI_APP_CAMPAIGN_RUN_DIR := $(TSTDIR)/ui_app_campaign_run
UI_APP_CAMPAIGN_RUN_ENV := env PYTHONPATH=$(UI_APP_CAMPAIGN_RUN_DIR):$(UI_APP_CAMPAIGN_DIR):$(TSTDIR)/ui_app_generated:$(TSTDIR)/ui_app_compare:$(TSTDIR)/ui_native_process:$(TSTDIR)/ui_stateful:$(TSTDIR)/ui_strategy HYPOTHESIS_STORAGE_DIRECTORY=$(BLDDIR)/ui-app-campaign-run/hypothesis
.PHONY: check-borland-ui-app-campaign-run-contract
check-borland-ui-app-campaign-run-contract: $(wildcard $(UI_APP_CAMPAIGN_RUN_DIR)/*.py) $(UI_APP_CAMPAIGN_DIR)/campaign_ascii.py $(TSTDIR)/ui_app_generated/generated_ascii.py ## Check fixed-seed campaign orchestration and authored controls without native processes
	@$(UI_APP_CAMPAIGN_RUN_ENV) timeout 30 python3 -B $(UI_APP_CAMPAIGN_RUN_DIR)/test_run_contract.py -v

UI_APP_CAMPAIGN_ACTUAL_DIR := $(TSTDIR)/ui_app_campaign_actual
UI_APP_CAMPAIGN_ACTUAL_ENV := env PYTHONPATH=$(UI_APP_CAMPAIGN_ACTUAL_DIR):$(UI_APP_CAMPAIGN_RUN_DIR):$(UI_APP_CAMPAIGN_DIR):$(TSTDIR)/ui_app_generated:$(TSTDIR)/ui_app_compare:$(TSTDIR)/ui_native_process:$(TSTDIR)/ui_stateful:$(TSTDIR)/ui_strategy HYPOTHESIS_STORAGE_DIRECTORY=$(BLDDIR)/ui-app-campaign-actual/hypothesis
.PHONY: check-borland-ui-app-campaign-actual
check-borland-ui-app-campaign-actual: $(UI_PROCESS_DIR)/helper $(wildcard $(UI_APP_CAMPAIGN_ACTUAL_DIR)/*.py) $(UI_APP_CAMPAIGN_RUN_DIR)/run_ascii.py $(UI_APP_CAMPAIGN_DIR)/campaign_ascii.py ## Compare forty fixed-seed ASCII/LF real-app runs and retain bounded evidence
	@$(UI_APP_CAMPAIGN_ACTUAL_ENV) timeout 360 python3 -B $(UI_APP_CAMPAIGN_ACTUAL_DIR)/test_actual_campaign.py --backend real-app --helper "$(abspath $(UI_PROCESS_DIR)/helper)" --evidence-dir "$(abspath $(BLDDIR)/ui-app-campaign-actual/evidence)"

UI_CAMPAIGN_DEADLINE_DIR := $(TSTDIR)/ui_campaign_deadline
UI_CAMPAIGN_DEADLINE_ENV := env PYTHONPATH=$(UI_CAMPAIGN_DEADLINE_DIR):$(UI_APP_CAMPAIGN_DIR):$(TSTDIR)/ui_app_generated:$(TSTDIR)/ui_app_compare:$(TSTDIR)/ui_native_process:$(TSTDIR)/ui_stateful:$(TSTDIR)/ui_strategy
.PHONY: check-borland-ui-campaign-deadline
check-borland-ui-campaign-deadline: $(UI_CAMPAIGN_DEADLINE_DIR)/regression/test_evidence_deadline.py $(UI_APP_CAMPAIGN_DIR)/campaign_ascii.py $(UI_APP_CAMPAIGN_DIR)/campaign_fixture.py ## Check campaign evidence completion deadlines and retained failure artifacts
	@$(UI_CAMPAIGN_DEADLINE_ENV) timeout 30 python3 -B $(UI_CAMPAIGN_DEADLINE_DIR)/regression/test_evidence_deadline.py -v

UI_APP_NAVIGATION_SOURCE := $(TSTDIR)/ui_app_navigation
UI_APP_NAVIGATION_ENV := env -u TIMUI_TRACE PYTHONPATH=$(UI_APP_NAVIGATION_SOURCE)/regression:$(TSTDIR)/ui_native_process UI_NATIVE_PROCESS_BIN="$(abspath $(UI_PROCESS_DIR)/helper)"
UI_APP_NAVIGATION_TEST := $(UI_APP_NAVIGATION_SOURCE)/regression/test_boundary_delete_column.py
.PHONY: check-borland-ui-app-navigation check-borland-ui-app-navigation-control check-borland-ui-app-navigation-boundary-delete
check-borland-ui-app-navigation: $(UI_APP_NAVIGATION_TEST) $(UI_PROCESS_DIR)/helper ## Characterize raw boundary Delete and paired vertical navigation in both profiles
	@$(UI_APP_NAVIGATION_ENV) timeout 90 python3 -B -m unittest discover -s $(UI_APP_NAVIGATION_SOURCE)/regression -p 'test_boundary_delete_column.py' -v
check-borland-ui-app-navigation-control: $(UI_APP_NAVIGATION_TEST) $(UI_PROCESS_DIR)/helper ## Check fresh End Down Up controls without a boundary Delete
	@$(UI_APP_NAVIGATION_ENV) timeout 45 python3 -B -m unittest -v test_boundary_delete_column.RawBoundaryDeleteColumn.test_no_delete_control_returns_to_first_line_byte_four
check-borland-ui-app-navigation-boundary-delete: $(UI_APP_NAVIGATION_TEST) $(UI_PROCESS_DIR)/helper ## Demand boundary Delete preserve the visible preferred-column return
	@$(UI_APP_NAVIGATION_ENV) timeout 45 python3 -B -m unittest -v test_boundary_delete_column.RawBoundaryDeleteColumn.test_boundary_delete_preserves_preferred_column_without_edit

.PHONY: check-borland-ui-pty-review check-borland-ui-pty-review-setup check-borland-ui-pty-review-deadline
check-borland-ui-pty-review: check-borland-ui-pty-review-setup check-borland-ui-pty-review-deadline ## Check owned PTY setup and final-write deadlines
check-borland-ui-pty-review-setup: $(UI_REPLAY_DIR)/regression/test_pty_review_setup.py $(UI_REPLAY_DIR)/pty_session.py ## Check exact setup-fault child reap and fd closure
	@timeout 60 env -u TIMUI_TRACE python3 -B $(UI_REPLAY_DIR)/regression/test_pty_review_setup.py -v
check-borland-ui-pty-review-deadline: $(UI_REPLAY_DIR)/regression/test_pty_review_deadline.py $(UI_REPLAY_DIR)/pty_session.py ## Check timely and late final writes with retained bytes
	@timeout 30 env -u TIMUI_TRACE python3 -B $(UI_REPLAY_DIR)/regression/test_pty_review_deadline.py -v

UI_PTY_STARTUP_TEST := $(UI_REPLAY_DIR)/regression/test_pty_startup_ownership.py
UI_PTY_STARTUP_SOURCES := $(UI_PTY_STARTUP_TEST) $(UI_REPLAY_DIR)/regression/test_pty_review_setup.py $(UI_REPLAY_DIR)/pty_session.py $(TSTDIR)/ui_timing.py
UI_PTY_ENV_TEST := $(UI_REPLAY_DIR)/regression/test_pty_environment_ownership.py
.PHONY: check-borland-ui-pty-startup check-borland-ui-pty-startup-timer check-borland-ui-pty-startup-resize
.PHONY: check-borland-ui-pty-startup-env
check-borland-ui-pty-startup: check-borland-ui-pty-startup-env
check-borland-ui-pty-startup-env: $(UI_PTY_ENV_TEST) $(UI_PTY_STARTUP_SOURCES) ## Check malformed environment refusal closes prelaunch PTY fds
	@timeout 30 env -u TIMUI_TRACE python3 -B $(UI_PTY_ENV_TEST) -v
check-borland-ui-pty-startup: check-borland-ui-pty-startup-timer check-borland-ui-pty-startup-resize ## Check owned startup timer exit and prelaunch resize failures
check-borland-ui-pty-startup-timer: $(UI_PTY_STARTUP_SOURCES) ## Check final startup clock failures and timely controls
	@timeout 60 env -u TIMUI_TRACE python3 -B $(UI_PTY_STARTUP_TEST) -v PTYStartupTimerOwnership
check-borland-ui-pty-startup-resize: $(UI_PTY_STARTUP_SOURCES) ## Check typed ioctl failures close both prelaunch PTY fds
	@timeout 30 env -u TIMUI_TRACE python3 -B $(UI_PTY_STARTUP_TEST) -v PTYStartupResizeOwnership

# ============================================================================
# 5. AGGREGATES — check · sanitizers
# ============================================================================

check: check-help check-app-native check-ui check-turbo-c-web-js ## Run the standalone application gates (native C/PTY, moved ui machinery + JS unit tests)
check-app-native: check-borland-turbo-c check-turbo-c-web-native check-turbo-help-docks \
  check-borland-sample-barriers check-borland-sample-transactions check-borland-sample-config \
  check-borland-sample-policy check-borland-sample-cabol-languages check-borland-sample-uplc-inspector check-borland-sample-cabol-handoff check-borland-sample-chain check-borland-sample-file check-borland-samples \
  check-borland-sample-search check-borland-sample-save-as check-borland-sample-demo-cancel \
  check-borland-sample-demo-views check-borland-sample-compiler-window check-borland-sample-compiler-sync \
  check-borland-sample-classic-keys check-borland-sample-classic-keys-c11 check-borland-sample-menu-bar \
  check-borland-sample-window-stack check-borland-sample-single-window check-borland-sample-source-capacity \
  check-borland-sample-capture-timeout check-borland-sample-compiler-title \
  check-borland-sample-terminal-resize check-borland-sample-run check-borland-sample-window-controls \
  check-borland-sample-window-controls-pty check-borland-sample-sidebar check-borland-sample-captions \
  check-borland-dock-input check-borland-compiler-zoom-resize check-borland-menu-samples \
  check-borland-menu-bar-modal check-borland-intelligence-fix check-borland-dock-sample \
  check-borland-dialog-card-sample ## Native application gates (C99/C11 host and real PTY)
check-ui: check-borland-ui-native check-borland-ui-native-process \
  check-borland-ui-native-process-directory check-borland-ui-clock-edges \
  check-borland-ui-app-compare check-borland-ui-app-compare-history \
  check-borland-ui-app-compare-read-only-column \
  ui-consumer-review \
  ui-replay-k0 ui-replay-session ui-replay-semantics ui-replay-readiness \
  ui-replay-bundle-verify ui-replay-resize ui-replay-resize-evidence \
  ui-replay-help-oracles ui-replay-help-oracle-input-type \
  ui-replay-witness-help ui-replay-witness-help-gaps \
  ui-replay-witness-help-binding ui-replay-witness-help-top-row \
  ui-replay-encoding-scroll-keys ui-replay-scenario \
  ui-replay-scenario-regression ui-replay-build-receipt \
  ui-replay-build-receipt-relative-paths ui-replay-build-receipt-symlink-parents \
  ui-replay-run-command-regression ui-replay-run-command-capture-faults \
  ui-replay-run-command-cleanup-before-fallback ui-replay-run-command-cleanup-primary \
  ui-replay-initial-group-cleanup ui-replay-build-smoke ui-replay-cc-wrapper \
  ui-replay-consume ui-replay-consume-evidence ui-replay-consume-fresh \
  ui-replay-consume-completion ui-replay-consumer-replay \
  ui-replay-consumer-resize-state ui-replay-consumer-spaces-quit \
  ui-replay-completion-strict \
  ui-replay-window ui-replay-witness-help-live \
  ui-replay-consume-live ui-replay-consume-fresh-live \
  ui-replay-consume-fresh-acceptance ui-replay-consume-fresh-acceptance-spaces \
  ui-replay-consume-quit-early \
  ui-fixture-cleanup \
  check-borland-ui-clock check-borland-ui-pty-review check-borland-ui-pty-startup \
  check-borland-ui-app-generated-contract check-borland-ui-app-campaign-contract \
  check-borland-ui-app-campaign-replay-budget check-borland-ui-campaign-deadline \
  check-borland-ui-app-campaign-run-contract check-borland-ui-app-campaign-actual \
  check-borland-ui-app-navigation ## Moved ui-testing machinery gates (harness + real apps)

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
	@cp $(WEBDIR)/*.js $(WEBDIR)/index.html $(WEBDIR)/terminal.css $(WEBDIR)/favicon.svg $(WWWDIR)/turbo/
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
	@mkdir -p "$$(dirname "$(EM_CACHE)")"
	@if [ -d "$(EM_CACHE)" ] && [ ! -f "$(EM_CACHE)/sysroot/include/stdlib.h" ]; then rm -rf "$(EM_CACHE)"; fi
	@mkdir -p $(TURBO_WEB_DIR)/release www/turbo
	@timeout 180 $(EMCC) $(TURBO_WEB_FLAGS) -O2 turbo_c_web.c -o $(TURBO_WEB_DIR)/release/turbo_c.js
	@cp $(TURBO_WEB_DIR)/release/turbo_c.wasm www/turbo/turbo_c.wasm
	@cp $(TURBO_WEB_DIR)/release/turbo_c.js www/turbo/turbo_c.js
	@# Optional live CABOL browser engine bundle (multi-MB, generated in the
	@# cabol checkout; never committed, www/ is gitignored). When
	@# CABOL_WASM_WORKER points at a built cabol_browser_worker.bc.js, serve
	@# it next to the shell so web/cabol_engine_bridge.js can spawn it as a
	@# Worker (override with ?engine= / CABOL_ENGINE_URL). check-www-sync
	@# only compares APP_WEB_SOURCES, so this copy cannot drift it.
	@if [ -n "$(CABOL_WASM_WORKER)" ]; then \
	  test -f "$(CABOL_WASM_WORKER)" || { printf '%s\n' "CABOL_WASM_WORKER not found: $(CABOL_WASM_WORKER)"; exit 1; }; \
	  cp "$(CABOL_WASM_WORKER)" www/turbo/cabol_browser_worker.bc.js; \
	  printf '%s\n' "live CABOL engine bundle served from $(CABOL_WASM_WORKER)"; \
	fi
www-turbo-debug: www-runtime turbo_c_web.c $(TURBO_WEB_WASM_DEPS) ## Build the preview Wasm with assertions and read-only test probes
	$(TIMUI_REQUIRE)
	@command -v $(EMCC) >/dev/null || { printf '%s\n' 'emcc not found; use nix develop -c make www-turbo-debug'; exit 1; }
	@mkdir -p "$$(dirname "$(EM_CACHE)")"
	@if [ -d "$(EM_CACHE)" ] && [ ! -f "$(EM_CACHE)/sysroot/include/stdlib.h" ]; then rm -rf "$(EM_CACHE)"; fi
	@mkdir -p $(TURBO_WEB_DIR)/debug
	@timeout 180 $(EMCC) $(TURBO_WEB_FLAGS) -O1 -g -DTURBO_C_WEB_TESTING \
	  -sASSERTIONS=2 -sSTACK_OVERFLOW_CHECK=2 \
	  '-sEXPORTED_FUNCTIONS=["_turbo_c_start","_turbo_c_start_ex","_turbo_c_start_ex2","_turbo_c_get_check_mode","_turbo_c_get_theme_state","_turbo_c_set_metrics","_turbo_c_tool_request","_turbo_c_tool_result","_turbo_c_set_breakpoints","_turbo_c_get_breakpoints","_turbo_c_frame","_turbo_c_input","_turbo_c_resize","_turbo_c_snapshot","_turbo_c_stop","_turbo_c_probe","_malloc","_free"]' \
	  '-sEXPORTED_RUNTIME_METHODS=["FS","HEAPU8","HEAPU32","stringToNewUTF8"]' \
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
	  $(TSTDIR)/test_turbo_render.mjs $(TSTDIR)/test_turbo_storage.mjs $(TSTDIR)/test_turbo_settings.mjs \
	  $(TSTDIR)/test_turbo_cabol_workspace.mjs $(TSTDIR)/test_turbo_cabol_tools.mjs \
	  $(TSTDIR)/test_turbo_cabol_bundle.mjs $(TSTDIR)/test_turbo_hardening.mjs $(TSTDIR)/test_turbo_chain.mjs $(TSTDIR)/test_turbo_cardano_contract.mjs \
	  web/projects.test.mjs worker/worker.test.mjs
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
