// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Turbo C binding of the generic web runtime: this app's geometry minima,
// Borland theme fallback colours and monospace font. The mechanisms live in
// web/runtime; nothing here may grow application logic.

import {
  canvasSizeWithinBudget,
  createTerminalRenderer as createRuntimeRenderer,
  readSnapshot as readRuntimeSnapshot,
  resolveBounds,
} from "../runtime/render.js?v=20261023.1";

const TURBO_BOUNDS = resolveBounds({ minCols: 80, minRows: 22 });
const TURBO_THEME = { fallbackFg: "#ffff55", fallbackBg: "#0000aa", cursorColor: "#ffff55" };
const TURBO_FONT = { size: 16, family: '"IBM Plex Mono", "Menlo", "SFMono-Regular", Consolas, "Liberation Mono", monospace' };

export const readSnapshot = (module, pointer) => readRuntimeSnapshot(module, pointer, TURBO_BOUNDS);

export const createTerminalRenderer = (options) => createRuntimeRenderer({
  ...options,
  bounds: TURBO_BOUNDS,
  theme: TURBO_THEME,
  font: TURBO_FONT,
});

export { canvasSizeWithinBudget, resolveBounds };
