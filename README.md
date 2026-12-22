# turbo — Turbo C IDE

An example application built on [timui.h](https://github.com/zw3rk/timui.h):
a native terminal IDE and its browser preview, consuming the library as a
pinned flake dependency through supported public interfaces only. The
repository is also the Turbo C IDE's development home — it carries the
application sources, browser shell, app-owned tests and preview tooling
(exported from timui.h's `apps/turbo/` subtree at base revision `6745a999`,
split milestone S5).

As a consumer it demonstrates the integration pattern the library
documents: release headers amalgamated from the pinned input, a
declarations-only compile against them, the frame/cursor snapshot seam
(`timui_frame_snapshot` / `timui_frame_cursor_get`) for external hosts, and
the borland atomic-edit seam (`timui_borland_workbench_edit`) for text
transactions — no private library symbols anywhere in the app.

Entry point: `nix develop -c make help`.

## CABOL-family languages & branded editions

Alongside C11, Haskell, Chez Scheme, and Prolog, Turbo carries first-class
profiles for all thirteen CABOL-family smart-contract languages from the
[cabol](https://github.com/zw3rk/cabol) project, each with a dedicated
Borland-style branded edition:

| Language | File | `--lang` | Edition (`make build-cabol-editions`) | CLI |
|---|---|---|---|---|
| CABOL | `.cabol` | `cabol` | `TurboCABOL` (`build/turbo_cabol`) | `cabol` |
| PasCard | `.pascard` | `pascard` | `TurboPasCard` (`build/turbo_pascard`) | `pascard` |
| AdaBasic | `.abas` | `adabasic` | `TurboAdaBasic` (`build/turbo_adabasic`) | `adabasic` |
| CardaLog | `.clog` | `cardalog` | `TurboCardaLog` (`build/turbo_cardalog`) | `cardalog` |
| Karda | `.karda` | `karda` | `TurboKarda` (`build/turbo_karda`) | `karda` |
| uplC | `.upc` | `uplc` | `TurboUplC` (`build/turbo_uplc`) | `uplcc` |
| CardaQL | `.upql` | `cardaql` | `TurboCardaQL` (`build/turbo_cardaql`) | `cardaql` |
| SPADA | `.ada` | `spada` | `TurboSPADA` (`build/turbo_spada`) | `spada` |
| Forthano | `.4th` | `forthano` | `TurboForthano` (`build/turbo_forthano`) | `forthano` |
| LamAda | `.lama` | `lamada` | `TurboLamAda` (`build/turbo_lamada`) | `lamada` |
| LinAda | `.lina` | `linada` | `TurboLinAda` (`build/turbo_linada`) | `linada` |
| AdaTalk | `.atalk` | `adatalk` | `TurboAdaTalk` (`build/turbo_adatalk`) | `adatalk` |
| Obj-uplC | `.m` | `objuplc` | `TurboObjUplC` (`build/turbo_objuplc`) | `objuplc` |

Branded aliases (`TurboCABOL`, `turbocabol`, `TurboPasCard`, …, plus
`abas`/`clog`) work with `--lang` and `TIMUI_LANG`; `--lang cobol` stays
rejected. Invoking a branded symlink dispatches on `argv[0]` to that
edition (title bar, About dialog, and Help carry the exact branded name).
Syntax highlighting, outlines, and builtin docs follow each language's
committed lexer in the cabol repository — including CABOL `*>` and
column-`*` comments, PasCard `(* … *)`/`{$…}` directives, AdaBasic
`'`/`REM` comments with no SQL/`GOTO` highlighting (its lexer refuses
those words), CardaLog variables and `:-` directives, and Karda's pure
APL/K3 verbs/adverbs where the banned SQL/q words (`select`, `from`,
`where`, …) always stay plain. TurboUplC highlights ISO C99/C11 with
`[[plutus::validator(...)]]` attributes and Plutus types (`pkh_t`,
`bytes28_t`, `datum_t`, …); TurboCardaQL highlights case-insensitive
SQL-92 (`SELECT`, `CREATE VALIDATOR`, `COALESCE`, …) — SQL is permitted
only in CardaQL. TurboSPADA highlights SPARK/Ada 2012+ (`package`,
`Pre`/`Post`/`Global`/`Depends`/`Contract_Cases`, `--` comments, …).
TurboForthano highlights stack-effect Forth (`RECORD`/`ENTRY`, `\` and
`( … )` comments, `: word ;` definitions); TurboLamAda highlights LamAda
Scheme (`define-validator`, hygienic `define-syntax-rule` macros, `;`
comments); TurboLinAda highlights ownership forms (`validator`,
`OwnInput` discharge, `//` comments); TurboAdaTalk highlights
Smalltalk-80 (`Validator subclass:`, keyword selectors, `"..."`
comments, `'...'` symbols); TurboObjUplC highlights Objective-C forms
(`@validator`, `@record`, `@variant`, `[...]` message sends, `//`
comments).
The `.uplc` UPLC Inspector profile remains display-only
(`compile_verb = NULL`).

**Compile / Run / Check (CABOL v0.9.0 uniform CLI).** All thirteen binaries
(`cabol`, `pascard`, `adabasic`, `cardalog`, `karda`, `uplcc`, `cardaql`, `spada`, `forthano`, `lamada`, `linada`, `adatalk`, `objuplc`) share one subcommand
vocabulary — `compile`, `check`, `run` (alias `eval`), and `cost` — with
flags accepted before or after `FILE`. Turbo uses that uniform surface
for every edition: F9 (Make) runs
`<cli> compile [flags…] FILE -o <stem>.uplc` as literal argv, and Ctrl-F9
runs `<cli> run FILE [flags…]` into the tool-output window (no executable
handoff, no `X_OK` check) for all thirteen languages. The C path is unchanged.
Compiler binaries and flags are env-overridable: `CABOL`/`CABOLFLAGS`
(`cabol`), `PASCARD`/`PASCARDFLAGS` (`pascard`),
`ADABASIC`/`ADABASICFLAGS` (`adabasic`),
`CARDALOG`/`CARDALOGFLAGS` (`cardalog`), `KARDA`/`KARDAFLAGS` (`karda`),
`UPLCC`/`UPLCCFLAGS` (`uplcc`), `CARDAQL`/`CARDAQLFLAGS` (`cardaql`),
`SPADA`/`SPADAFLAGS` (`spada`),
`FORTHANO`/`FORTHANOFLAGS` (`forthano`), `LAMADA`/`LAMADAFLAGS` (`lamada`),
`LINADA`/`LINADAFLAGS` (`linada`), `ADATALK`/`ADATALKFLAGS` (`adatalk`), `OBJUPLC`/`OBJUPLCFLAGS` (`objuplc`).

**LSP / DAP (CABOL v0.9.0).** All thirteen languages share the unified
`cabol-lsp` server (`lsp_server_bin = "cabol-lsp"`), with language ids
`cabol`, `pascard`, `adabasic`, `cardalog`, `karda`, `uplc`, `cardaql`, `spada`,
`forthano`, `lamada`, `linada`, `adatalk`, and `obj-uplc`
matching the server's frontend dispatch. Resolution is per-language env first
(`CABOL_LSP`, `PASCARD_LSP`, `ADABASIC_LSP`, `CARDALOG_LSP`, `KARDA_LSP`,
`UPLC_LSP`, `CARDAQL_LSP`, `SPADA_LSP`, `FORTHANO_LSP`, `LAMADA_LSP`,
`LINADA_LSP`, `ADATALK_LSP`, `OBJUPLC_LSP`),
then the shared `CABOL_LSP` fallback, then the static `cabol-lsp` bin;
when no server binary resolves, completion falls back to local
outline/keyword/builtin docs with no errors. Debugging shares the
`cabol-dap` adapter the same way (`dap_adapter_bin = "cabol-dap"`,
per-language `*_DAP` env, then the shared `CABOL_DAP` fallback, resolved
by `sample_lang_dap_adapter_()`), while every family profile keeps
`debugger_bin = NULL` so the legacy C `lldb` debug path is unaffected.

## Pinned dependency

The timui.h library is a flake input pinned to one exact revision;
`flake.lock` records its rev and content hash together with the nixpkgs
revision providing the toolchain. The pinned input currently resolves through
a local `git+file://` URL to the timui.h checkout — until timui.h's master is
pushed to its GitHub remote, consumers elsewhere should override the input
(see below) at their own timui revision. The
dev shell exports `TIMUI_SRC` pointing at the input's read-only store path.
The build never reads a sibling checkout and never includes the input's
source tree directly — no `../timui.h` sibling-path include exists.

**Declared dependency surface** — the only input paths the build may read:

| Input path | Used for |
|---|---|
| `include/timui.h`, `include/timui_borland.h` (+ the `src/` sections they inline) | Amalgamated into `build/timui-release/` release headers by `tools/amalgamate.c` (from the input). All consumer TUs compile against these generated headers only, with `TIMUI_IMPLEMENTATION` / `TIMUI_BORLAND_IMPLEMENTATION` defined; no input source file is compiled directly. |
| `tools/vt_render*`, `tools/vt_gif*` (+ `tools/vendor/`) | Real-cell VT renderers for the PTY test lanes. |
| `web/runtime/*.js` | Refresh source for the vendored web runtime (see below). |

The app-model PTY test harness (`build/borland_editor`) is built from this
repository's own `editor_profile.c` entry point, not from the input.

**Local development override** — explicit, never the default:

```sh
nix develop --override-input timui git+file:///path/to/timui.h -c make check
make TIMUI_SRC=/path/to/timui.h check    # inside or outside the dev shell
```

A sibling directory is never a build requirement: without `TIMUI_SRC` (i.e.
outside `nix develop`) every consuming target fails fast with instructions.

## Web runtime

The generic browser runtime (`web/runtime/`) is **vendored in this repository**
at export, versioned by the pinned input at export time. `make runtime-refresh`
re-copies it from the declared input's `web/runtime/` when the pin moves. Do
not edit `web/runtime/` by hand; app-specific shell modules live in `web/`.

## Targets

- `build` / `run-turbo-c` — native IDE (`BORLAND_ARGS=flags/path`).
- `check` — the standalone application gates: native C99/C11 host suites, the
  real-PTY application suites, the moved ui-testing machinery (`check-ui`:
  the bounded SampleApp harness and process bridge, fresh-process app/model
  comparisons, fresh-build receipts, window replay over the real binaries)
  and the Node unit tests. Uses the pinned release headers throughout.
- `check-app-san` — the ASan / fatal-UBSan lanes.
- `www-turbo` — browser Wasm into the served tree `www/turbo/`.
  `www-turbo-single` packages one self-contained `standalone.html`.
  When `CABOL_WASM_WORKER` points at a built CABOL v0.9.0 browser-engine
  bundle (`cabol_browser_worker.bc.js`, generated in the cabol checkout —
  never committed), `www-turbo` also serves it as
  `www/turbo/cabol_browser_worker.bc.js`. The web tool host
  (`web/cabol_tools.js` + `web/cabol_engine_bridge.js`) then runs
  compile/run/eval/check/test/cost for all thirteen CABOL-family languages
  through that live engine in a Web Worker — real `.uplc`/`.uplc.map`
  and Flat/CPU/Mem metrics (`estimate = 0`) in the UPLC Inspector and
  status bar. The worker URL defaults to `./cabol_browser_worker.bc.js`
  and can be overridden with `?engine=` or `CABOL_ENGINE_URL`. When the
  bundle is absent (404, worker error, or timeout) the host falls back
  cleanly to the Phase A prototype model (labelled estimates) and never
  hangs. Verify with `node tests/test_cabol_live_engine.mjs` (skips
  cleanly when no bundle is present). The shell is hardened per
  `web/HARDENING_AUDIT.md` (same-origin `?engine=` restriction, strict
  CSP, bounded zip-slip-safe bundle import, worker restart recovery,
  and the 4-network kalxas.rest CIP-30 submit path with the mainnet
  real-ADA guardrail); regression coverage lives in
  `tests/test_turbo_hardening.mjs`.
- `serve-turbo-c-web` — local preview at `http://127.0.0.1:8000/turbo/`
  (override `TURBO_WEB_PORT`).
- `check-turbo-c-web*` — browser qualification suites (Playwright; explicit,
  not part of `check`). `check-sample-visual` — cell/font capture evidence.
- `release-headers` — rebuild the pinned dependency's release headers.
- `fmt` / `fmt-check` — clang-format over the app sources and tests.

`check-borland-*` target names are historical: the application is a Borland-style
IDE driving the optional Borland workbench library from the pinned dependency.

## Preserved behavior

Serving origin and port for local users (`http://127.0.0.1:8000/turbo/`,
`no-store` assets), the standalone HTML artifact, workspace persistence
(localStorage key `timui.turbo-c.workspace.v1`, lock
`timui.turbo-c.workspace.v1.lock`, virtual root `/workspace`, file/size caps),
Ed settings (`timui.turbo-c.settings.v1`, API-key values never persisted) and
the six-export Wasm ABI are unchanged by the export.

## License

Apache-2.0 (see `LICENSE`); application sources carry SPDX headers and were
authored in the timui.h repository.
