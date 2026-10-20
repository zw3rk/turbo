/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

export const MAX_NATIVE_EDIT_BYTES = 65536;
export const NATIVE_EDIT_HEADER_BYTES = 32;
export const NATIVE_EDIT_INSERT = 1;
export const NATIVE_EDIT_REPLACE = 2;

const magic = [0, 0x54, 0x43, 0x45, 0x44, 0x49, 0x54, 1];
const encoder = new TextEncoder();

export function validUnicodeScalars(text) {
  if (typeof text !== "string") return false;
  for (const scalar of text) {
    const cp = scalar.codePointAt(0);
    if ((cp < 0x20 && cp !== 0x09 && cp !== 0x0a) ||
        (cp >= 0x7f && cp <= 0x9f) || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) {
      return false;
    }
  }
  return true;
}

function positiveU32(value, name) {
  if (!Number.isInteger(value) || value < 1 || value > 0xffffffff) {
    throw new RangeError(`${name} must be a nonzero unsigned 32-bit integer.`);
  }
}

function encodeText(text, name) {
  if (typeof text !== "string") throw new TypeError(`${name} must be text.`);
  if (text.length > MAX_NATIVE_EDIT_BYTES) {
    throw new RangeError(`Native text exceeds the ${MAX_NATIVE_EDIT_BYTES}-byte limit.`);
  }
  if (!validUnicodeScalars(text)) {
    throw new TypeError("Text contains unsupported control characters or invalid Unicode.");
  }
  const encoded = encoder.encode(text);
  if (encoded.length > MAX_NATIVE_EDIT_BYTES) {
    throw new RangeError(`Native text exceeds the ${MAX_NATIVE_EDIT_BYTES}-byte limit.`);
  }
  return encoded;
}

/* This private envelope is an atomic C edit proposal, never terminal text.
 * The bridge acknowledges its full length only after semantic acceptance.
 */
export function encodeNativeEdit({ runId, sequence, kind, oldValue, newValue }) {
  positiveU32(runId, "Native edit run");
  positiveU32(sequence, "Native edit sequence");
  if (kind !== NATIVE_EDIT_INSERT && kind !== NATIVE_EDIT_REPLACE) {
    throw new RangeError("Unknown native edit operation.");
  }
  const oldBytes = encodeText(oldValue, "Previous native value");
  const newBytes = encodeText(newValue, "New native value");
  const packet = new Uint8Array(NATIVE_EDIT_HEADER_BYTES + oldBytes.length + newBytes.length);
  packet.set(magic);
  const header = new DataView(packet.buffer);
  header.setUint32(8, runId, true);
  header.setUint32(12, sequence, true);
  header.setUint32(16, kind, true);
  header.setUint32(20, oldBytes.length, true);
  header.setUint32(24, newBytes.length, true);
  header.setUint32(28, 0, true);
  packet.set(oldBytes, NATIVE_EDIT_HEADER_BYTES);
  packet.set(newBytes, NATIVE_EDIT_HEADER_BYTES + oldBytes.length);
  return packet;
}
