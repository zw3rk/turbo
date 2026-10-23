/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

import assert from "node:assert/strict";
import test from "node:test";
import {
  MAX_PENDING_BYTES,
  MAX_PASTE_BYTES,
  createTerminalInput,
  keyBytes,
  normalizePaste,
  pasteBytes,
} from "../../../www/turbo/input.js";
import {
  encodeNativeEdit,
  NATIVE_EDIT_INSERT,
  NATIVE_EDIT_REPLACE,
} from "../../../www/turbo/native_edit.js";
import { safariKoreanNative } from "./fixtures/turbo_korean_native.mjs";

class Target {
  listeners = new Map();
  value = "";
  selectionStart = 0;
  selectionEnd = 0;
  ownerDocument = null;
  focusCount = 0;
  captures = [];
  releases = [];

  addEventListener(type, listener) {
    const list = this.listeners.get(type) || [];
    list.push(listener);
    this.listeners.set(type, list);
  }

  removeEventListener(type, listener) {
    this.listeners.set(type, (this.listeners.get(type) || []).filter((item) => item !== listener));
  }

  dispatch(type, properties = {}) {
    const event = {
      type,
      cancelable: true,
      defaultPrevented: false,
      preventDefault() { if (this.cancelable) this.defaultPrevented = true; },
      getModifierState() { return false; },
      ...properties,
    };
    for (const listener of [...(this.listeners.get(type) || [])]) listener(event);
    return event;
  }

  focus() {
    this.focusCount++;
    if (this.ownerDocument) this.ownerDocument.activeElement = this;
  }
  blur() {
    if (this.ownerDocument?.activeElement === this) this.ownerDocument.activeElement = null;
    this.onBlurNative?.();
    this.dispatch("blur");
  }
  setSelectionRange(start, end) { this.selectionStart = start; this.selectionEnd = end; }
  setPointerCapture(id) { this.captures.push(id); }
  releasePointerCapture(id) { this.releases.push(id); }
}

function fixture({ blocked = false, ready = true, maxChunk = Infinity, platform = "Linux x86_64" } = {}) {
  const view = new Target();
  view.navigator = { platform };
  const canvas = new Target();
  const document = { defaultView: view, activeElement: null };
  canvas.ownerDocument = document;
  const textarea = new Target();
  textarea.ownerDocument = document;
  const accepted = [];
  const calls = [];
  const messages = [];
  let canSend = !blocked;
  let nextResult = null;
  const bridge = createTerminalInput({
    canvas,
    textarea,
    sendBytes(data) {
      calls.push(data.slice());
      if (nextResult !== null) {
        const result = nextResult;
        nextResult = null;
        return result;
      }
      if (!canSend) return 0;
      const chunk = data.slice(0, maxChunk);
      accepted.push(chunk);
      return chunk.length;
    },
    report: (message) => messages.push(message),
    hitTest: (x, y, { clamp }) => {
      const cx = Math.floor(x);
      const cy = Math.floor(y);
      return clamp
        ? { x: Math.max(0, Math.min(9, cx)), y: Math.max(0, Math.min(4, cy)), cols: 10, rows: 5 }
        : { x: cx, y: cy, cols: 10, rows: 5 };
    },
    isReady: () => ready,
  });
  return {
    bridge, canvas, textarea, view, accepted, calls, messages,
    allowSend() { canSend = true; },
    rejectNext(result = -1) { nextResult = result; },
  };
}

const textOf = (list) => new TextDecoder().decode(Uint8Array.from(list.flatMap((chunk) => [...chunk])));

function nativeInput(f, type, data, newValue, selectionStart = newValue.length, selectionEnd = selectionStart) {
  const before = f.textarea.dispatch("beforeinput", { inputType: type, data, cancelable: true });
  if (before.defaultPrevented) return { before, input: null };
  f.textarea.value = newValue;
  f.textarea.setSelectionRange(selectionStart, selectionEnd);
  const input = f.textarea.dispatch("input", { inputType: type, data });
  return { before, input };
}

test("key encodings match the input parser's CSI, SS3, back-tab, and control forms", () => {
  assert.equal(keyBytes({ key: "ArrowLeft", shiftKey: true }), "\x1b[1;2D");
  assert.equal(keyBytes({ key: "ArrowRight", ctrlKey: true }), "\x1b[1;5C");
  assert.equal(keyBytes({ key: "Home", altKey: true }), "\x1b[1;3H");
  assert.equal(keyBytes({ key: "F1" }), "\x1bOP");
  assert.equal(keyBytes({ key: "F3", shiftKey: true }), "\x1b[13;2~");
  assert.equal(keyBytes({ key: "F12", ctrlKey: true }), "\x1b[24;5~");
  assert.equal(keyBytes({ key: "Tab", shiftKey: true }), "\x1b[Z");
  assert.equal(keyBytes({ key: "k", ctrlKey: true }), "\x0b");
  assert.equal(keyBytes({ key: "Dead", code: "KeyE", altKey: true }), null);
  assert.equal(keyBytes({ key: "å", code: "KeyA", altKey: true }), "\x1ba");
  assert.equal(keyBytes({ key: "Å", code: "KeyA", altKey: true, shiftKey: true }), "\x1bA");
  assert.equal(keyBytes({ key: "≥", code: "Period", altKey: true }), "\x1b.");
  assert.equal(keyBytes({ key: "º", code: "Digit0", altKey: true }), "\x1b0");
  assert.equal(keyBytes({ key: "v", ctrlKey: true }), "\x16");
});

test("ordinary textarea input is forwarded once as a native edit packet", () => {
  const f = fixture();
  const { before } = nativeInput(f, "insertText", "λ", "λ");
  assert.equal(before.defaultPrevented, false, "the browser applies its native textarea edit");
  assert.deepEqual(f.accepted.map(packet => [...packet]), [[...encodeNativeEdit({
    runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "λ",
  })]]);
  assert.equal(f.textarea.value, "λ", "the proxy retains context between unmarked native edits");
  assert.equal(f.bridge.pendingBytes, 0);
});

test("native insertText prefix growth stays an insertion for overwrite semantics", () => {
  const f = fixture();
  nativeInput(f, "insertText", "a", "a");
  nativeInput(f, "insertText", "b", "ab");
  assert.deepEqual(f.accepted.map(packet => [...packet]), [
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "a" })],
    [...encodeNativeEdit({ runId: 1, sequence: 2, kind: NATIVE_EDIT_INSERT, oldValue: "a", newValue: "ab" })],
  ]);
});

test("native replacement uses the actual textarea value, even when input data is null", () => {
  const f = fixture();
  nativeInput(f, "insertText", "w", "w");
  const replacement = f.textarea.dispatch("beforeinput", {
    inputType: "insertReplacementText", data: null, cancelable: false,
  });
  assert.equal(replacement.defaultPrevented, false);
  f.textarea.value = "word";
  f.textarea.setSelectionRange(4, 4);
  f.textarea.dispatch("input", { inputType: "insertReplacementText", data: null });
  assert.deepEqual(f.accepted.map(packet => [...packet]), [
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "w" })],
    [...encodeNativeEdit({ runId: 1, sequence: 2, kind: NATIVE_EDIT_REPLACE, oldValue: "w", newValue: "word" })],
  ]);
});

test("native values each honor their codec limit even when the packet exceeds it", () => {
  const f = fixture();
  const oldValue = "a".repeat(40000);
  const newValue = `${"a".repeat(39999)}b`;
  nativeInput(f, "insertText", oldValue, oldValue);
  nativeInput(f, "insertReplacementText", null, newValue);
  const expected = encodeNativeEdit({
    runId: 1, sequence: 2, kind: NATIVE_EDIT_REPLACE, oldValue, newValue,
  });
  assert.ok(expected.length > 65536, "the valid packet is larger than either per-value limit");
  assert.deepEqual([...f.accepted[1]], [...expected]);
  assert.equal(f.bridge.pendingBytes, 0);
});

test("unsupported null-data deletion resets a retained proxy without appending its postvalue", () => {
  const f = fixture();
  nativeInput(f, "insertText", "abc", "abc");
  const beforeDeletion = f.accepted.map(packet => [...packet]);
  f.textarea.value = "ab";
  f.textarea.setSelectionRange(2, 2);
  f.textarea.dispatch("input", { inputType: "deleteContentBackward", data: null });
  assert.deepEqual(f.accepted.map(packet => [...packet]), beforeDeletion,
    "the whole retained textarea value is not misread as newly typed text");
  assert.equal(f.textarea.value, "", "unsupported browser mutations clear the stale proxy");
  assert.equal(f.bridge.pendingBytes, 0);
  assert.match(f.messages.at(-1), /deleteContentBackward.*refused/);

  nativeInput(f, "insertText", "n", "n");
  assert.deepEqual(f.accepted.at(-1), encodeNativeEdit({
    runId: 2, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "n",
  }), "a fresh insert begins a new ownership run");
});

test("native text entered before the C view is ready is discarded instead of replayed", () => {
  const f = fixture({ ready: false });
  const { before } = nativeInput(f, "insertText", "stale", "stale");
  assert.equal(before.defaultPrevented, false, "the browser keeps its native textarea behavior");
  assert.equal(f.accepted.length, 0);
  assert.equal(f.bridge.pendingBytes, 0);
  assert.equal(f.textarea.value, "");
  assert.match(f.messages[0], /not ready/);
});

test("recorded Safari Korean unmarked edits replay as ordered transactions without trusting synthetic events", () => {
  const f = fixture();
  const inputs = [];
  for (const record of safariKoreanNative.events) {
    assert.equal(record.isTrusted, true, "the fixture preserves native trustedness as provenance");
    if (record.type === "beforeinput") {
      f.textarea.setSelectionRange(...record.selectionUtf16);
      const event = f.textarea.dispatch("beforeinput", {
        inputType: record.inputType, data: record.data, isComposing: record.isComposing, cancelable: true,
      });
      assert.equal(event.defaultPrevented, false, "synthetic semantic replay leaves browser-default input uncancelled");
    } else if (record.type === "input") {
      f.textarea.value = record.value;
      f.textarea.setSelectionRange(...record.selectionUtf16);
      f.textarea.dispatch("input", {
        inputType: record.inputType, data: record.data, isComposing: record.isComposing,
      });
      inputs.push(record);
    } else if (record.type === "keydown") {
      const event = f.textarea.dispatch("keydown", {
        key: record.key, code: record.code, keyCode: record.keyCode, isComposing: record.isComposing,
      });
      if (record.keyCode === 229) assert.equal(event.defaultPrevented, false, "late IME keyCode 229 does not end the native run");
    }
  }

  const edits = [
    [NATIVE_EDIT_INSERT, "", "ㄱ"],
    [NATIVE_EDIT_REPLACE, "ㄱ", "가"],
    [NATIVE_EDIT_REPLACE, "가", "간"],
    [NATIVE_EDIT_REPLACE, "간", "가"],
    [NATIVE_EDIT_INSERT, "가", "가나"],
    [NATIVE_EDIT_REPLACE, "가나", "가나"],
    [NATIVE_EDIT_INSERT, "가나", "가나1"],
  ];
  assert.equal(inputs.length, edits.length);
  assert.deepEqual(f.accepted.map(packet => [...packet]), edits.map(([kind, oldValue, newValue], index) => [
    ...encodeNativeEdit({ runId: 1, sequence: index + 1, kind, oldValue, newValue }),
  ]));
  assert.equal(f.textarea.value, safariKoreanNative.expected);
  assert.equal(f.bridge.pendingBytes, 0);
  assert.deepEqual(safariKoreanNative.observedFinalValues,
    { plain: "가나1", autocorrectOff: "가나1", editable: "가나1", plaintext: "가나1" });
});

test("a replacement after a virtual command cannot start a new native owner", () => {
  const f = fixture();
  nativeInput(f, "insertText", "a", "a");
  f.textarea.focus();
  const command = f.textarea.dispatch("keydown", { key: "ArrowRight" });
  assert.equal(command.defaultPrevented, true);
  f.textarea.value = "stale";
  f.textarea.setSelectionRange(5, 5);
  f.textarea.dispatch("input", { inputType: "insertReplacementText", data: null });
  assert.deepEqual(f.accepted.map(packet => [...packet]), [
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "a" })],
    [...new TextEncoder().encode("\x1b[C")],
  ]);
  assert.equal(f.textarea.value, "", "only stale text in the reset run is cleared");
  assert.match(f.messages.at(-1), /without an active text edit/);
});

test("pointer and paste inputs terminate native runs in FIFO order", () => {
  const pointer = fixture();
  nativeInput(pointer, "insertText", "a", "a");
  pointer.textarea.focus();
  pointer.canvas.dispatch("pointerdown", { pointerId: 3, button: 0, clientX: 1, clientY: 2 });
  assert.deepEqual(pointer.accepted.map(packet => [...packet]), [
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "a" })],
    [...new TextEncoder().encode("\x1b[<0;2;3M")],
  ]);
  assert.equal(pointer.textarea.ownerDocument.activeElement, pointer.textarea);

  const pasted = fixture();
  nativeInput(pasted, "insertText", "b", "b");
  pasted.textarea.focus();
  pasted.textarea.dispatch("paste", { clipboardData: { getData: () => "clip" } });
  assert.deepEqual(pasted.accepted.map(packet => [...packet]), [
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "b" })],
    [...pasteBytes("clip").bytes],
  ]);
  assert.equal(pasted.textarea.value, "");
  assert.equal(pasted.textarea.ownerDocument.activeElement, pasted.textarea);
});

test("blur settles a final replacement before the virtual command boundary", () => {
  const f = fixture();
  nativeInput(f, "insertText", "가", "가");
  f.textarea.focus();
  f.textarea.onBlurNative = () => {
    f.textarea.value = "가나";
    f.textarea.setSelectionRange(2, 2);
    f.textarea.dispatch("input", { inputType: "insertReplacementText", data: null });
  };
  f.textarea.dispatch("keydown", { key: "ArrowLeft" });
  assert.deepEqual(f.accepted.map(packet => [...packet]), [
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "가" })],
    [...encodeNativeEdit({ runId: 1, sequence: 2, kind: NATIVE_EDIT_REPLACE, oldValue: "가", newValue: "가나" })],
    [...new TextEncoder().encode("\x1b[D")],
  ]);
  assert.equal(f.textarea.ownerDocument.activeElement, f.textarea, "virtual commands restore editor focus");
});

test("native refusal drops dependent queued edits and clears only its own proxy run", () => {
  const f = fixture({ blocked: true });
  nativeInput(f, "insertText", "a", "a");
  nativeInput(f, "insertReplacementText", null, "ab");
  assert.ok(f.bridge.pendingBytes > 0);
  f.allowSend();
  f.rejectNext();
  f.bridge.flush();
  assert.equal(f.accepted.length, 0, "the refused proposal and its dependent same-run edit do not reach C");
  assert.equal(f.bridge.pendingBytes, 0);
  assert.equal(f.textarea.value, "", "a matching refused run clears its proxy value");
  assert.match(f.messages.at(-1), /refused/);

  const newer = fixture({ blocked: true });
  nativeInput(newer, "insertText", "old", "old");
  newer.textarea.dispatch("keydown", { key: "ArrowRight" });
  nativeInput(newer, "insertText", "n", "n");
  newer.allowSend();
  newer.rejectNext();
  newer.bridge.flush();
  assert.equal(newer.textarea.value, "n", "a stale failure does not clear a newer run's proxy");
  assert.deepEqual(newer.accepted.map(packet => [...packet]), [
    [...new TextEncoder().encode("\x1b[C")],
    [...encodeNativeEdit({ runId: 2, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "n" })],
  ]);
});

test("composition commits once and live composition updates stay local", () => {
  const f = fixture();
  f.textarea.dispatch("compositionstart");
  f.textarea.dispatch("input", { inputType: "insertCompositionText", data: "に", isComposing: true });
  f.textarea.dispatch("compositionend", { data: "日本" });
  f.textarea.dispatch("beforeinput", { inputType: "insertFromComposition", data: "日本" });
  const duplicate = f.textarea.dispatch("beforeinput", {
    inputType: "insertText", data: "日本", cancelable: true,
  });
  assert.equal(duplicate.defaultPrevented, true);
  f.textarea.dispatch("input", { inputType: "insertText", data: "日本" });
  assert.equal(textOf(f.accepted), "日本");

  const replacement = fixture();
  replacement.textarea.dispatch("compositionstart");
  replacement.textarea.dispatch("compositionend", { data: "é" });
  replacement.textarea.dispatch("beforeinput", {
    inputType: "insertReplacementText", data: "é", cancelable: false,
  });
  replacement.textarea.dispatch("input", { inputType: "insertReplacementText", data: "é" });
  assert.equal(textOf(replacement.accepted), "é");

  /* A later real keydown expires the composition duplicate token, even when
   * the next committed scalar happens to be identical. */
  f.textarea.dispatch("keydown", { key: "a" });
  nativeInput(f, "insertText", "日本", "日本");
  assert.deepEqual(f.accepted.map(packet => [...packet]), [
    [...new TextEncoder().encode("日本")],
    [...encodeNativeEdit({ runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "日本" })],
  ]);
});

test("Safari Option dead-key composition commits before its trailing keydown", () => {
  const f = fixture();
  f.textarea.dispatch("compositionstart", { data: "" });
  f.textarea.dispatch("beforeinput", {
    inputType: "insertCompositionText", data: "´", isComposing: true,
  });
  f.textarea.dispatch("input", { inputType: "insertCompositionText", data: "´", isComposing: true });
  f.textarea.dispatch("keydown", { key: "Dead", code: "KeyE", altKey: true, isComposing: true });
  f.textarea.dispatch("beforeinput", {
    inputType: "deleteCompositionText", data: null, isComposing: true,
  });
  f.textarea.dispatch("input", { inputType: "deleteCompositionText", data: null, isComposing: true });
  f.textarea.dispatch("beforeinput", {
    inputType: "insertFromComposition", data: "é", isComposing: true,
  });
  f.textarea.dispatch("input", { inputType: "insertFromComposition", data: "é", isComposing: true });
  f.textarea.dispatch("compositionend", { data: "é" });
  f.textarea.dispatch("keydown", { key: "é", code: "KeyE" });

  assert.equal(textOf(f.accepted), "é", "the composition-end data reaches the editor exactly once");
  assert.equal(f.bridge.pendingBytes, 0, "the committed text leaves no pending input");
});

test("paste is normalized, enveloped atomically, and unsafe or oversized text is refused", () => {
  assert.equal(normalizePaste("a\r\nb\rc"), "a\nb\nc");
  const encoded = pasteBytes("a\r\nb");
  assert.equal(new TextDecoder().decode(encoded.bytes), "\x1b[200~a\nb\x1b[201~");
  assert.equal(pasteBytes("é".repeat(MAX_PASTE_BYTES / 2)).payloadBytes, MAX_PASTE_BYTES);
  assert.equal(pasteBytes("é".repeat(MAX_PASTE_BYTES / 2 + 1)).error,
    "Paste exceeds the 256 KiB limit.");
  assert.equal(pasteBytes("a\x1bb").error, "Paste contains unsupported control characters.");
  assert.equal(pasteBytes("x".repeat(MAX_PASTE_BYTES + 1)).error, "Paste exceeds the 256 KiB limit.");

  const f = fixture();
  const acceptedPaste = f.textarea.dispatch("paste", {
    clipboardData: { getData: () => "first\r\nsecond" },
  });
  assert.equal(acceptedPaste.defaultPrevented, true);
  f.textarea.dispatch("beforeinput", { inputType: "insertFromPaste", data: "first\nsecond" });
  f.textarea.dispatch("input", { inputType: "insertFromPaste", data: "first\nsecond" });
  assert.equal(textOf(f.accepted), "\x1b[200~first\nsecond\x1b[201~");

  f.textarea.dispatch("paste", { clipboardData: { getData: () => "bad\u0085text" } });
  f.textarea.dispatch("paste", { clipboardData: { getData: () => "x".repeat(MAX_PASTE_BYTES + 1) } });
  assert.equal(f.accepted.length, 1);
  assert.equal(f.messages.length, 2);

  const fallback = fixture();
  fallback.textarea.dispatch("beforeinput", { inputType: "insertFromPaste", data: "fallback\rtext", cancelable: false });
  fallback.textarea.dispatch("input", { inputType: "insertFromPaste", data: "fallback\rtext" });
  assert.equal(textOf(fallback.accepted), "\x1b[200~fallback\ntext\x1b[201~");
});

test("C1 controls in replacement input are rejected", () => {
  const f = fixture();
  const event = f.textarea.dispatch("beforeinput", { inputType: "insertReplacementText", data: "x\u009bA", cancelable: true });
  assert.equal(event.defaultPrevented, true);
  assert.equal(f.accepted.length, 0);
  assert.equal(f.messages.length, 1);
});

test("native shortcuts and IME Escape stay browser-owned; ordinary Escape reaches the editor", () => {
  const f = fixture();
  for (const key of [
    { key: "v", ctrlKey: true },
    { key: "v", metaKey: true },
    { key: "Insert", shiftKey: true },
    { key: "x", metaKey: true },
    { key: "x", ctrlKey: true, getModifierState: (name) => name === "AltGraph" },
  ]) {
    const event = f.textarea.dispatch("keydown", key);
    assert.equal(event.defaultPrevented, false);
  }
  assert.equal(f.accepted.length, 0);
  const composing = fixture();
  composing.textarea.dispatch("compositionstart");
  const imeEscape = composing.textarea.dispatch("keydown", { key: "Escape", isComposing: true });
  assert.equal(imeEscape.defaultPrevented, false);
  assert.equal(composing.accepted.length, 0);
  composing.textarea.dispatch("compositionend");
  const imeCode = fixture();
  const imeProcessEscape = imeCode.textarea.dispatch("keydown", { key: "Escape", keyCode: 229 });
  assert.equal(imeProcessEscape.defaultPrevented, false);
  assert.equal(imeCode.accepted.length, 0);
  const modified = fixture();
  for (const modifiers of [
    { shiftKey: true }, { ctrlKey: true }, { metaKey: true }, { altKey: true },
  ]) {
    const modifiedEscape = modified.textarea.dispatch("keydown", { key: "Escape", ...modifiers });
    assert.equal(modifiedEscape.defaultPrevented, false);
  }
  assert.equal(modified.accepted.length, 0);
  const dead = f.textarea.dispatch("keydown", { key: "Dead", code: "KeyE", altKey: true });
  assert.equal(dead.defaultPrevented, false);
  const optionMenu = f.textarea.dispatch("keydown", { key: "å", code: "KeyA", altKey: true });
  assert.equal(optionMenu.defaultPrevented, true);
  assert.equal(textOf(f.accepted), "\x1ba");

  const normal = fixture();
  const escape = normal.textarea.dispatch("keydown", { key: "Escape" });
  assert.equal(escape.defaultPrevented, true);
  assert.equal(textOf(normal.accepted), "\x1b");
});

test("Mac Option shortcuts can report AltGraph while non-Mac AltGraph stays text-owned", () => {
  const mac = fixture({ platform: "MacIntel" });
  const optionF = mac.textarea.dispatch("keydown", {
    key: "ƒ", code: "KeyF", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(optionF.defaultPrevented, true, "Mac Option+F maps to the physical editor shortcut");
  const optionArrow = mac.textarea.dispatch("keydown", {
    key: "ArrowLeft", code: "ArrowLeft", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(optionArrow.defaultPrevented, true, "Mac Option+Arrow uses the editor's modified-arrow encoding");
  const optionF3 = mac.textarea.dispatch("keydown", {
    key: "F3", code: "F3", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(optionF3.defaultPrevented, true, "Mac Option+F3 uses the editor's modified-function-key encoding");
  const optionF5 = mac.textarea.dispatch("keydown", {
    key: "F5", code: "F5", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(optionF5.defaultPrevented, true, "Mac Option+F5 uses the editor's modified-function-key encoding");
  assert.equal(textOf(mac.accepted), "\x1bf\x1b[1;3D\x1b[13;3~\x1b[15;3~");

  const macUnknown = fixture({ platform: "MacIntel" });
  const unknown = macUnknown.textarea.dispatch("keydown", {
    key: "ƒ", code: "Unidentified", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(unknown.defaultPrevented, false, "unknown physical keys remain browser-owned");
  assert.equal(macUnknown.accepted.length, 0, "unknown physical keys produce no terminal bytes");

  const unknownPlatform = fixture({ platform: "" });
  const unknownAltGraph = unknownPlatform.textarea.dispatch("keydown", {
    key: "ƒ", code: "KeyF", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(unknownAltGraph.defaultPrevented, false, "unknown platforms keep AltGraph browser-owned");
  assert.equal(unknownPlatform.accepted.length, 0);

  const macControlAlt = fixture({ platform: "MacIntel" });
  const controlAlt = macControlAlt.textarea.dispatch("keydown", {
    key: "ArrowLeft", code: "ArrowLeft", altKey: true, ctrlKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(controlAlt.defaultPrevented, false, "Mac Ctrl+Alt remains browser-owned");
  assert.equal(macControlAlt.accepted.length, 0);

  const macMetaAlt = fixture({ platform: "MacIntel" });
  const metaAlt = macMetaAlt.textarea.dispatch("keydown", {
    key: "ƒ", code: "KeyF", altKey: true, metaKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(metaAlt.defaultPrevented, false, "Mac Meta+Option remains browser-owned");
  assert.equal(macMetaAlt.accepted.length, 0);

  const linux = fixture({ platform: "Linux x86_64" });
  const altGrF = linux.textarea.dispatch("keydown", {
    key: "ƒ", code: "KeyF", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(altGrF.defaultPrevented, false, "Linux AltGr remains browser-owned even with altKey and no ctrlKey");
  assert.equal(linux.accepted.length, 0, "AltGr keydown does not become an editor shortcut");
  nativeInput(linux, "insertText", "ƒ", "ƒ");
  assert.deepEqual(linux.accepted.map(packet => [...packet]), [[...encodeNativeEdit({
    runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "ƒ",
  })]], "the browser's committed AltGr text reaches the editor as a native edit");

  const windows = fixture({ platform: "Win32" });
  const windowsAltGraph = windows.textarea.dispatch("keydown", {
    key: "ArrowLeft", code: "ArrowLeft", altKey: true, ctrlKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(windowsAltGraph.defaultPrevented, false, "Windows AltGr remains browser-owned");
  assert.equal(windows.accepted.length, 0);

  const macDeadUncomposed = fixture({ platform: "MacIntel" });
  const uncomposedDead = macDeadUncomposed.textarea.dispatch("keydown", {
    key: "Dead", code: "KeyE", altKey: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(uncomposedDead.defaultPrevented, false, "Mac dead keys remain browser-owned before composition starts");
  assert.equal(macDeadUncomposed.accepted.length, 0);

  const macDead = fixture({ platform: "MacIntel" });
  macDead.textarea.dispatch("compositionstart");
  const deadKey = macDead.textarea.dispatch("keydown", {
    key: "Dead", code: "KeyE", altKey: true, isComposing: true,
    getModifierState: (name) => name === "AltGraph",
  });
  assert.equal(deadKey.defaultPrevented, false, "a Mac dead key remains owned by composition");
  assert.equal(macDead.accepted.length, 0);
});

test("paste stays out of the textarea while a fresh grid mapping is unavailable", () => {
  const f = fixture({ ready: false });
  const event = f.textarea.dispatch("paste", { clipboardData: { getData: () => "not mapped" } });
  assert.equal(event.defaultPrevented, true);
  assert.equal(f.accepted.length, 0);
  assert.match(f.messages[0], /not ready/);
});

test("queue preserves byte order across backpressure and refuses a whole oversized paste", () => {
  const f = fixture({ blocked: true });
  nativeInput(f, "insertText", "first", "first");
  const firstPacket = encodeNativeEdit({
    runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "first",
  });
  f.textarea.dispatch("keydown", { key: "ArrowRight" });
  assert.equal(f.bridge.pendingBytes, firstPacket.length + 3);
  f.allowSend();
  f.bridge.flush();
  assert.deepEqual(f.accepted.map(packet => [...packet]), [
    [...firstPacket], [...new TextEncoder().encode("\x1b[C")],
  ]);

  const g = fixture({ blocked: true });
  const ordinaryLimit = MAX_PENDING_BYTES - 256;
  for (let index = 0; index < 3; index++) {
    g.textarea.dispatch("paste", { clipboardData: { getData: () => "z".repeat(MAX_PASTE_BYTES) } });
  }
  const finalPasteLength = ordinaryLimit - g.bridge.pendingBytes - 12;
  assert.ok(finalPasteLength > 0 && finalPasteLength <= MAX_PASTE_BYTES);
  g.textarea.dispatch("paste", { clipboardData: { getData: () => "z".repeat(finalPasteLength) } });
  assert.equal(g.bridge.pendingBytes, ordinaryLimit);
  const event = g.textarea.dispatch("paste", { clipboardData: { getData: () => "small" } });
  assert.equal(event.defaultPrevented, true);
  assert.equal(g.bridge.pendingBytes, ordinaryLimit);
  assert.match(g.messages[0], /queue is full/);

  const nativePartial = fixture({ blocked: true, maxChunk: 2 });
  nativeInput(nativePartial, "insertText", "abc", "abc");
  nativePartial.allowSend();
  nativePartial.bridge.flush();
  assert.equal(nativePartial.calls.length, 2, "a zero result retries one whole native packet exactly once");
  const nativePacketLength = encodeNativeEdit({
    runId: 1, sequence: 1, kind: NATIVE_EDIT_INSERT, oldValue: "", newValue: "abc",
  }).length;
  assert.ok(nativePartial.calls.every(call => call.length === nativePacketLength),
    "native packets are never retried as partial byte slices");
  assert.equal(nativePartial.bridge.pendingBytes, 0, "a partial native acknowledgement is refused and not retried");
  assert.match(nativePartial.messages.at(-1), /partial native text edit/);

  const partial = fixture({ maxChunk: 2 });
  partial.textarea.dispatch("keydown", { key: "ArrowRight" });
  assert.equal(textOf(partial.accepted), "\x1b[C");
  assert.equal(partial.bridge.pendingBytes, 0);
});

test("horizontal trackpad and shift-wheel use the workbench horizontal convention", () => {
  const f = fixture();
  f.canvas.dispatch("wheel", { clientX: 4, clientY: 1, deltaX: 240, deltaY: 0 });
  f.canvas.dispatch("wheel", { clientX: 4, clientY: 1, deltaX: -120, deltaY: 2 });
  f.canvas.dispatch("wheel", { clientX: 4, clientY: 1, deltaX: 0, deltaY: 120, shiftKey: true });
  f.canvas.dispatch("wheel", { clientX: 4, clientY: 1, deltaX: 2, deltaY: -120 });
  assert.equal(textOf(f.accepted),
    "\x1b[<69;5;2M\x1b[<69;5;2M\x1b[<68;5;2M\x1b[<69;5;2M\x1b[<64;5;2M");
});

test("pointer press, clamped drag, release, wheel, and cancellation use SGR cells", () => {
  const f = fixture();
  const press = f.canvas.dispatch("pointerdown", {
    pointerId: 7, button: 0, clientX: 2, clientY: 3, shiftKey: true,
  });
  assert.equal(press.defaultPrevented, true);
  assert.deepEqual(f.canvas.captures, [7]);
  f.canvas.dispatch("pointermove", { pointerId: 7, clientX: 99, clientY: -3, shiftKey: true });
  f.canvas.dispatch("pointerup", { pointerId: 7, clientX: 99, clientY: -3, shiftKey: true });
  f.canvas.dispatch("lostpointercapture", { pointerId: 7, clientX: 99, clientY: -3 });
  f.canvas.dispatch("wheel", { clientX: 4, clientY: 1, deltaY: -240, preventDefault() { this.defaultPrevented = true; } });
  assert.equal(textOf(f.accepted),
    "\x1b[<4;3;4M\x1b[<36;10;1M\x1b[<4;10;1m\x1b[<64;5;2M\x1b[<64;5;2M");
  assert.deepEqual(f.canvas.releases, [7]);

  f.canvas.dispatch("pointerdown", { pointerId: 8, button: 2, clientX: 1, clientY: 1 });
  f.view.dispatch("blur");
  f.canvas.dispatch("pointercancel", { pointerId: 8 });
  assert.equal(textOf(f.accepted).endsWith("\x1b[<2;2;2m"), true);
});

test("release reports fit in reserved queue space when the ordinary queue reaches its limit", () => {
  const f = fixture({ blocked: true });
  const ordinaryLimit = MAX_PENDING_BYTES - 256;
  for (let index = 0; index < 3; index++) {
    f.textarea.dispatch("paste", { clipboardData: { getData: () => "x".repeat(MAX_PASTE_BYTES) } });
  }
  const finalPasteLength = ordinaryLimit - 9 - f.bridge.pendingBytes - 12;
  assert.ok(finalPasteLength > 0 && finalPasteLength <= MAX_PASTE_BYTES);
  f.textarea.dispatch("paste", { clipboardData: { getData: () => "x".repeat(finalPasteLength) } });
  assert.equal(f.bridge.pendingBytes, ordinaryLimit - 9);
  f.canvas.dispatch("pointerdown", { pointerId: 2, button: 0, clientX: 1, clientY: 2 });
  assert.equal(f.bridge.pendingBytes, ordinaryLimit);
  f.canvas.dispatch("pointerup", { pointerId: 2, clientX: 1, clientY: 2 });
  assert.equal(f.bridge.pendingBytes, ordinaryLimit + 9);
  f.canvas.dispatch("pointerdown", { pointerId: 3, button: 0, clientX: 1, clientY: 2 });
  assert.equal(f.bridge.pendingBytes, ordinaryLimit + 9);
  assert.match(f.messages.at(-1), /queue is full/);
});

test("canvas click focuses the proxy, drops are blocked, and dispose detaches handlers", () => {
  const f = fixture();
  f.canvas.dispatch("click");
  assert.equal(f.textarea.focusCount, 1);
  nativeInput(f, "insertText", "x", "x");
  const drop = f.canvas.dispatch("drop", { dataTransfer: { types: ["text/plain"], getData() {} } });
  assert.equal(drop.defaultPrevented, true);
  f.bridge.dispose();
  assert.equal(f.canvas.listeners.get("pointerdown").length, 0);
  assert.equal(f.textarea.listeners.get("keydown").length, 0);
  assert.equal(f.textarea.value, "", "dispose clears the retained native proxy context");
  assert.equal(f.bridge.pendingBytes, 0);
});
