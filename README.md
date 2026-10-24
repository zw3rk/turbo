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
