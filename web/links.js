// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Turbo binds the generic link overlay under its established DOM class names.

import { createTerminalLinks as createRuntimeLinks } from "../runtime/links.js?v=20261023.1";

export const createTerminalLinks = (options) => createRuntimeLinks({
  ...options,
  overlayClass: "turbo-link-overlay",
  anchorClass: "turbo-terminal-link",
});
