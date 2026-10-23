/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

// Turbo's focused-target text adapter: native insertText/insertReplacementText
// events become guarded TCEDIT transactions through this app-owned encoder.
// The event state machine itself is the generic runtime input mechanism.

import {
  createTerminalInput as createRuntimeInput,
  keyBytes,
  normalizePaste,
  pasteBytes,
  validUnicodeScalars,
  MAX_PENDING_BYTES,
  MAX_PASTE_BYTES,
} from "../runtime/input.js?v=20261023.1";
import {
  encodeNativeEdit,
  NATIVE_EDIT_INSERT,
  NATIVE_EDIT_REPLACE,
} from "./native_edit.js?v=20261020.10";

export { keyBytes, normalizePaste, pasteBytes, validUnicodeScalars,
  MAX_PENDING_BYTES, MAX_PASTE_BYTES };

export const createTerminalInput = (options) => createRuntimeInput({
  ...options,
  nativeText: {
    encode: ({ runId, sequence, kind, oldValue, newValue }) => encodeNativeEdit({
      runId,
      sequence,
      kind: kind === "replace" ? NATIVE_EDIT_REPLACE : NATIVE_EDIT_INSERT,
      oldValue,
      newValue,
    }),
  },
});
