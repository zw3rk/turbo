/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd. */

// Generic browser input producer for timui web sessions: parser-compatible
// command keys, SGR pointer reports, wheel, bracketed paste and a bounded
// admission queue with a reserved release slot. Committed text is a policy,
// not a mechanism: the manifest's `nativeText` hook decides whether native
// text/replacement input events become guarded application transactions.
// Without the hook the session is commands-only and text is refused visibly.

const MAX_PENDING_BYTES = 1024 * 1024;
const RELEASE_RESERVE_BYTES = 256;
const MAX_PASTE_BYTES = 256 * 1024;

const encoder = new TextEncoder();

function bytes(text) {
  return encoder.encode(text);
}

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

function modifierParameter(event) {
  return 1 + (event.shiftKey ? 1 : 0) + (event.altKey ? 2 : 0) +
    (event.ctrlKey ? 4 : 0);
}

function modifiedCsi(final, event, base = 1) {
  const parameter = modifierParameter(event);
  return parameter === 1 ? `\x1b[${final}` : `\x1b[${base};${parameter}${final}`;
}

const TILDE_KEYS = new Map([
  ["Insert", 2], ["Delete", 3], ["PageUp", 5], ["PageDown", 6],
  ["F5", 15], ["F6", 17], ["F7", 18], ["F8", 19], ["F9", 20],
  ["F10", 21], ["F11", 23], ["F12", 24],
]);

const SS3_KEYS = new Map([["F1", "P"], ["F2", "Q"], ["F3", "R"], ["F4", "S"]]);
const ARROW_KEYS = new Map([
  ["ArrowUp", "A"], ["ArrowDown", "B"], ["ArrowRight", "C"], ["ArrowLeft", "D"],
]);

function physicalLetter(event) {
  const match = /^Key([A-Z])$/.exec(event.code || "");
  if (!match) return null;
  return event.shiftKey ? match[1] : match[1].toLowerCase();
}

function physicalAltKey(event) {
  if (event.key === "Dead") return null;
  const letter = physicalLetter(event);
  if (letter) return letter;
  const code = event.code;
  if (code === "Digit0") return event.shiftKey ? ")" : "0";
  if (code === "Digit1") return event.shiftKey ? "!" : "1";
  const digit = /^Digit([2-9])$/.exec(code || "");
  if (digit) return digit[1];
  if (code === "Period") return event.shiftKey ? ">" : ".";
  if (code === "Backquote") return event.shiftKey ? "~" : "`";
  return null;
}

export function keyBytes(event) {
  const key = event.key;
  if (key === "Escape") return "\x1b";
  if (key === "Enter") return "\r";
  if (key === "Tab") return event.shiftKey ? "\x1b[Z" : "\t";
  if (key === "Backspace") return "\x7f";

  const arrow = ARROW_KEYS.get(key);
  if (arrow) return modifiedCsi(arrow, event);
  if (key === "Home" || key === "End") {
    return modifiedCsi(key === "Home" ? "H" : "F", event);
  }
  const ss3 = SS3_KEYS.get(key);
  if (ss3) {
    const parameter = modifierParameter(event);
    if (key === "F3" && parameter !== 1) return `\x1b[13;${parameter}~`;
    return parameter === 1 ? `\x1bO${ss3}` : `\x1b[1;${parameter}${ss3}`;
  }
  const tilde = TILDE_KEYS.get(key);
  if (tilde !== undefined) {
    const parameter = modifierParameter(event);
    return parameter === 1 ? `\x1b[${tilde}~` : `\x1b[${tilde};${parameter}~`;
  }

  if (event.ctrlKey && !event.altKey && /^[a-z]$/i.test(key)) {
    const upper = key.toUpperCase().charCodeAt(0);
    return String.fromCharCode(upper - 64);
  }

  /* Option/Alt can change event.key into a dead key or an unrelated glyph on
   * macOS. Use the physical key for menu accelerators; leave dead keys to the
   * browser's composition path. */
  if (event.altKey && !event.ctrlKey && !event.metaKey) {
    const menuKey = physicalAltKey(event);
    if (menuKey) return `\x1b${menuKey}`;
  }
  return null;
}

export function normalizePaste(text) {
  return text.replace(/\r\n?/g, "\n");
}

export function pasteBytes(text) {
  const normalized = normalizePaste(text);
  if (!validUnicodeScalars(normalized)) return { error: "Paste contains unsupported control characters." };
  const bounded = new Uint8Array(MAX_PASTE_BYTES + 1);
  const encoded = encoder.encodeInto(normalized, bounded);
  if (encoded.read < normalized.length || encoded.written > MAX_PASTE_BYTES) {
    return { error: "Paste exceeds the 256 KiB limit." };
  }
  const payload = bounded.subarray(0, encoded.written);
  const envelope = new Uint8Array(payload.length + 12);
  envelope.set(bytes("\x1b[200~"));
  envelope.set(payload, 6);
  envelope.set(bytes("\x1b[201~"), 6 + payload.length);
  return { bytes: envelope, payloadBytes: payload.length };
}

function sgr(button, x, y, modifiers, suffix = "M", motion = false) {
  const code = button | (modifiers.shiftKey ? 4 : 0) |
    (modifiers.altKey ? 8 : 0) | (modifiers.ctrlKey ? 16 : 0) |
    (motion ? 32 : 0);
  return `\x1b[<${code};${x + 1};${y + 1}${suffix}`;
}

function usableCell(hit, clamp) {
  if (!hit || !Number.isInteger(hit.x) || !Number.isInteger(hit.y) ||
      !Number.isInteger(hit.cols) || !Number.isInteger(hit.rows) ||
      hit.cols < 1 || hit.rows < 1) return null;
  const x = clamp ? Math.max(0, Math.min(hit.cols - 1, hit.x)) : hit.x;
  const y = clamp ? Math.max(0, Math.min(hit.rows - 1, hit.y)) : hit.y;
  if (x < 0 || y < 0 || x >= hit.cols || y >= hit.rows) return null;
  return { x, y, cols: hit.cols, rows: hit.rows };
}

function addListener(target, type, listener, options, removers) {
  if (!target?.addEventListener) return;
  target.addEventListener(type, listener, options);
  removers.push(() => target.removeEventListener(type, listener, options));
}

export { MAX_PENDING_BYTES, RELEASE_RESERVE_BYTES, MAX_PASTE_BYTES };

/* Manifest fields beyond the DOM elements and transport:
 *   sendBytes, report, hitTest, isReady          transport and observation hooks
 *   nativeText?: { encode({ runId, sequence, kind, oldValue, newValue }) } —
 *       when present, native insertText/insertReplacementText events become
 *       guarded transactions through this app-owned encoder. When absent the
 *       session is commands-only: native text input is refused visibly.
 *   commandOnlyMessage?: refusal copy for the commands-only refusal. */
export function createTerminalInput({
  canvas, textarea, sendBytes, report = () => {}, hitTest,
  isReady = () => true,
  nativeText = null,
  commandOnlyMessage = "This app accepts commands only; text was not sent.",
}) {
  if (!canvas || !textarea || typeof sendBytes !== "function" || typeof hitTest !== "function") {
    throw new TypeError("canvas, textarea, sendBytes, and hitTest are required");
  }
  if (nativeText && typeof nativeText.encode !== "function") {
    throw new TypeError("nativeText.encode must be a function when provided");
  }

  const pending = [];
  const removers = [];
  const windowTarget = canvas.ownerDocument?.defaultView;
  const platform = windowTarget?.navigator?.platform || "";
  const isMacPlatform = /^Mac/i.test(platform);
  let pendingBytes = 0;
  let composing = false;
  let disposed = false;
  let heldPointer = null;
  let releasePending = null;
  let ignoreCompositionInput = null;
  let ignorePasteInput = null;
  let handledBeforeInput = null;
  let nativeEdit = null;
  let nextNativeRunId = 0;
  let settlingNativeBoundary = false;

  const show = (message) => {
    try { report(message); } catch { /* Reporting must not break input ownership. */ }
  };

  function flush() {
    if (disposed) return;
    while (pending.length) {
      const item = pending[0];
      const remaining = item.bytes.length - item.offset;
      let result;
      try { result = sendBytes(item.bytes.subarray(item.offset)); }
      catch (error) {
        if (item.nativeRunId !== undefined) {
          rejectNativeRun(item.nativeRunId, `Input was refused by the session: ${error?.message || "transport error"}`);
          continue;
        }
        pending.shift();
        pendingBytes -= remaining;
        show(`Input could not be sent: ${error?.message || "transport error"}`);
        continue;
      }
      if (result === 0) break;
      if (item.nativeRunId !== undefined) {
        if (result === item.bytes.length) {
          pending.shift();
          pendingBytes -= item.bytes.length;
        } else {
          rejectNativeRun(item.nativeRunId, "The session refused a partial native text edit; the edit was discarded.");
        }
        continue;
      }
      if (!Number.isInteger(result) || result < 0 || result > remaining) {
        pending.shift();
        pendingBytes -= remaining;
        show("Input was refused by the session.");
        continue;
      }
      item.offset += result;
      pendingBytes -= result;
      if (item.offset === item.bytes.length) pending.shift();
    }
    if (releasePending && !heldPointer) retryRelease();
  }

  function enqueue(raw, { reserved = false, quiet = false, nativeRunId, newValue } = {}) {
    if (disposed || !raw?.length) return false;
    const limit = reserved ? MAX_PENDING_BYTES : MAX_PENDING_BYTES - RELEASE_RESERVE_BYTES;
    if (raw.length > limit - pendingBytes) {
      if (!quiet) show("Input queue is full; the input was not sent.");
      return false;
    }
    const copy = raw instanceof Uint8Array ? raw.slice() : bytes(String(raw));
    pending.push({ bytes: copy, offset: 0, reserved, nativeRunId, newValue });
    pendingBytes += copy.length;
    flush();
    return true;
  }

  function rejectNativeRun(runId, message, quiet = false) {
    const keep = [];
    for (const item of pending) {
      if (item.nativeRunId === runId) pendingBytes -= item.bytes.length - item.offset;
      else keep.push(item);
    }
    pending.length = 0;
    for (const item of keep) pending.push(item);
    if (nativeEdit?.runId === runId) {
      nativeEdit = null;
      clearProxy();
    }
    if (!quiet) show(message);
  }

  function resetNativeEdit() {
    nativeEdit = null;
    clearProxy();
  }

  function nativeBoundary() {
    const wasFocused = textarea.ownerDocument?.activeElement === textarea;
    if (nativeEdit && !settlingNativeBoundary && typeof textarea.blur === "function") {
      settlingNativeBoundary = true;
      try { textarea.blur(); }
      catch { /* A failed blur must not leave a stale edit owner alive. */ }
      finally { settlingNativeBoundary = false; }
    }
    resetNativeEdit();
    return wasFocused;
  }

  function restoreFocus(wasFocused) {
    if (wasFocused) textarea.focus?.({ preventScroll: true });
  }

  function nativeTextEdit(type) {
    const newValue = String(textarea.value ?? "");
    if (!ready()) {
      const message = "The app is not ready; native text was not sent.";
      if (nativeEdit) rejectNativeRun(nativeEdit.runId, message);
      else { show(message); clearProxy(); }
      return false;
    }
    if (!validUnicodeScalars(newValue)) {
      const message = "Text contains unsupported control characters and was refused.";
      if (nativeEdit) rejectNativeRun(nativeEdit.runId, message);
      else { show(message); clearProxy(); }
      return false;
    }
    if (!nativeText) {
      const message = commandOnlyMessage;
      if (nativeEdit) rejectNativeRun(nativeEdit.runId, message);
      else { show(message); clearProxy(); }
      return false;
    }

    let run = nativeEdit;
    const first = run === null;
    if (first) {
      if (type !== "insertText" || !newValue) {
        show("A native replacement arrived without an active text edit; it was discarded.");
        clearProxy();
        return false;
      }
      if (nextNativeRunId >= 0xffffffff) {
        show("Native text input reached its session limit; the edit was discarded.");
        clearProxy();
        return false;
      }
      run = { runId: ++nextNativeRunId, sequence: 0, value: "" };
      nativeEdit = run;
    }

    const sequence = run.sequence + 1;
    const oldValue = run.value;
    const appends = type === "insertText" && newValue.startsWith(oldValue) && newValue.length > oldValue.length;
    const kind = first || appends ? "insert" : "replace";
    let packet;
    try {
      packet = nativeText.encode({ runId: run.runId, sequence, kind, oldValue, newValue });
    } catch (error) {
      rejectNativeRun(run.runId, error?.message || "Native text edit was refused.");
      return false;
    }

    run.sequence = sequence;
    run.value = newValue;
    if (enqueue(packet, { nativeRunId: run.runId, newValue })) return true;
    rejectNativeRun(run.runId, "", true);
    return false;
  }

  function ready() {
    if (disposed) return false;
    try { return Boolean(isReady()); }
    catch { return false; }
  }

  function commandAllowed(event) {
    if (event.isComposing || event.keyCode === 229 || composing || !ready() || event.metaKey) return false;
    if (typeof event.getModifierState === "function" && event.getModifierState("AltGraph")) {
      const macOptionCommand = isMacPlatform && event.altKey && !event.ctrlKey && !event.metaKey;
      if (!macOptionCommand) return false;
    }
    return true;
  }

  function onKeyDown(event) {
    if (!commandAllowed(event)) return;
    ignoreCompositionInput = null;
    ignorePasteInput = null;
    handledBeforeInput = null;
    if (event.key === "Escape" && (event.shiftKey || event.ctrlKey || event.metaKey || event.altKey)) return;
    /* Let native paste produce the real clipboard event, including Cmd/Ctrl-V. */
    if (((event.key || "").toLowerCase() === "v" && event.ctrlKey && !event.metaKey) ||
        (event.key === "Insert" && event.shiftKey)) return;

    const encoded = keyBytes(event);
    if (encoded === null) return;
    const wasFocused = nativeEdit ? nativeBoundary() : false;
    const queued = enqueue(bytes(encoded));
    restoreFocus(wasFocused);
    if (queued) event.preventDefault();
  }

  function commitText(text) {
    const available = ready();
    if (!available || !text) {
      if (text && !available) show("The app is not ready; text was not sent.");
      return false;
    }
    if (!validUnicodeScalars(text)) {
      show("Text contains unsupported control characters and was refused.");
      return false;
    }
    const encoded = bytes(text);
    return enqueue(encoded);
  }

  function clearProxy() {
    textarea.value = "";
    if (typeof textarea.setSelectionRange === "function") textarea.setSelectionRange(0, 0);
  }

  function onBeforeInput(event) {
    handledBeforeInput = null;
    if (composing || event.isComposing) return;
    const type = event.inputType || "";
    if (!type.startsWith("insert")) return;
    if (type === "insertFromComposition") return;
    if (["insertText", "insertReplacementText"].includes(type)) {
      if (typeof event.data === "string" && ignoreCompositionInput === event.data) {
        ignoreCompositionInput = null;
        if (event.cancelable) event.preventDefault();
        handledBeforeInput = { data: event.data, type };
        clearProxy();
        return;
      }
      if (typeof event.data === "string" && !validUnicodeScalars(event.data) && event.cancelable) {
        event.preventDefault();
        show("Text contains unsupported control characters and was refused.");
      }
      return;
    }
    const data = event.data;
    if (typeof data !== "string") return;
    if (type === "insertFromPaste") {
      if (ignorePasteInput !== null) {
        if (event.cancelable) event.preventDefault();
        return;
      }
      if (event.cancelable) {
        event.preventDefault();
        ignorePasteInput = normalizePaste(data);
        const wasFocused = nativeEdit ? nativeBoundary() : false;
        const encoded = pasteBytes(data);
        if (encoded.error) show(encoded.error);
        else enqueue(encoded.bytes);
        resetNativeEdit();
        restoreFocus(wasFocused);
      }
      return;
    }
    const wasFocused = nativeEdit ? nativeBoundary() : false;
    if (!validUnicodeScalars(data)) {
      if (event.cancelable) {
        event.preventDefault();
      }
      handledBeforeInput = { data, type };
      show("Text contains unsupported control characters and was refused.");
      clearProxy();
      restoreFocus(wasFocused);
      return;
    }
    if (event.cancelable) {
      event.preventDefault();
      commitText(data);
      handledBeforeInput = { data, type };
      resetNativeEdit();
      restoreFocus(wasFocused);
    }
  }

  function onInput(event) {
    const type = event.inputType || "";
    const nativeTextType = type === "insertText" || type === "insertReplacementText";
    const data = typeof event.data === "string" ? event.data : nativeTextType ? textarea.value : "";
    if (composing || event.isComposing) return;
    if (type === "insertCompositionText") {
      if (ignoreCompositionInput === data) {
        ignoreCompositionInput = null;
        clearProxy();
      }
      return;
    }
    if (handledBeforeInput && handledBeforeInput.data === data && handledBeforeInput.type === type) {
      handledBeforeInput = null;
      clearProxy();
      return;
    }
    handledBeforeInput = null;
    if (["insertFromComposition", "insertText", "insertReplacementText"].includes(type) &&
        ignoreCompositionInput === data) {
      ignoreCompositionInput = null;
      clearProxy();
      return;
    }
    if (["insertText", "insertReplacementText"].includes(type)) {
      nativeTextEdit(type);
      return;
    }
    if (type === "insertFromPaste") {
      if (ignorePasteInput !== null) {
        ignorePasteInput = null;
        clearProxy();
        return;
      }
      const wasFocused = nativeEdit ? nativeBoundary() : false;
      const encoded = pasteBytes(data);
      if (encoded.error) show(encoded.error);
      else enqueue(encoded.bytes);
      resetNativeEdit();
      restoreFocus(wasFocused);
      return;
    }
    if (nativeEdit) {
      show(`Native input type ${type || "unknown"} was refused; the text edit was reset.`);
      resetNativeEdit();
      return;
    }
    if (data) {
      const wasFocused = nativeEdit ? nativeBoundary() : false;
      commitText(data);
      resetNativeEdit();
      restoreFocus(wasFocused);
    } else clearProxy();
  }

  function onCompositionStart() {
    /* Preserve the browser's composition buffer; compositionend clears the
     * old native proxy context after the marked text is committed. */
    nativeEdit = null;
    composing = true;
    ignoreCompositionInput = null;
  }

  function onCompositionEnd(event) {
    composing = false;
    const data = typeof event.data === "string" ? event.data : "";
    if (data) {
      if (nativeEdit) resetNativeEdit();
      commitText(data);
      ignoreCompositionInput = data;
    }
    clearProxy();
  }

  function onPaste(event) {
    event.preventDefault();
    ignoreCompositionInput = null;
    ignorePasteInput = null;
    const wasFocused = nativeEdit ? nativeBoundary() : false;
    if (!ready()) {
      show("The app is not ready; paste was not sent.");
      restoreFocus(wasFocused);
      return;
    }
    const text = event.clipboardData?.getData?.("text/plain");
    if (typeof text !== "string") {
      show("Clipboard text is unavailable.");
      restoreFocus(wasFocused);
      return;
    }
    const encoded = pasteBytes(text);
    if (encoded.error) {
      ignorePasteInput = normalizePaste(text);
      show(encoded.error);
      resetNativeEdit();
      restoreFocus(wasFocused);
      return;
    }
    ignorePasteInput = normalizePaste(text);
    enqueue(encoded.bytes);
    resetNativeEdit();
    restoreFocus(wasFocused);
  }

  function rejectDrop(event) {
    if (event.dataTransfer?.types?.length || event.dataTransfer?.getData) event.preventDefault();
  }

  function point(event, clamp) {
    try { return usableCell(hitTest(event.clientX, event.clientY, { clamp }), clamp); }
    catch { return null; }
  }

  function retryRelease() {
    if (!releasePending || heldPointer) return;
    const release = releasePending;
    releasePending = null;
    if (!enqueue(bytes(release.sequence), { reserved: true, quiet: true })) releasePending = release;
  }

  function releaseHeld(event, { reserved = true } = {}) {
    if (!heldPointer) return;
    const held = heldPointer;
    const cell = event ? point(event, true) : null;
    const target = cell || held.cell;
    const modifiers = event ? {
      shiftKey: Boolean(event.shiftKey), altKey: Boolean(event.altKey), ctrlKey: Boolean(event.ctrlKey),
    } : held.mods;
    const sequence = sgr(held.button, target.x, target.y, modifiers, "m");
    heldPointer = null;
    try { canvas.releasePointerCapture?.(held.pointerId); } catch { /* Already lost. */ }
    if (!enqueue(bytes(sequence), { reserved, quiet: true })) releasePending = { sequence };
  }

  function onPointerDown(event) {
    if (!ready() || heldPointer || releasePending || !Number.isInteger(event.button) ||
        event.button < 0 || event.button > 2) return;
    const cell = point(event, false);
    if (!cell) return;
    const modifiers = { shiftKey: Boolean(event.shiftKey), altKey: Boolean(event.altKey), ctrlKey: Boolean(event.ctrlKey) };
    const sequence = sgr(event.button, cell.x, cell.y, modifiers);
    if (nativeEdit) nativeBoundary();
    if (!enqueue(bytes(sequence))) return;
    heldPointer = { pointerId: event.pointerId, button: event.button, mods: modifiers, cell };
    try { canvas.setPointerCapture?.(event.pointerId); } catch { /* Pointer capture may be unavailable. */ }
    textarea.focus?.({ preventScroll: true });
    event.preventDefault();
  }

  function onPointerMove(event) {
    if (!heldPointer || heldPointer.pointerId !== event.pointerId || !ready()) return;
    const cell = point(event, true);
    if (!cell) return;
    const modifiers = {
      shiftKey: Boolean(event.shiftKey), altKey: Boolean(event.altKey), ctrlKey: Boolean(event.ctrlKey),
    };
    const sequence = sgr(heldPointer.button, cell.x, cell.y, modifiers, "M", true);
    if (enqueue(bytes(sequence))) heldPointer.cell = cell;
  }

  function onPointerUp(event) {
    if (!heldPointer || heldPointer.pointerId !== event.pointerId) return;
    releaseHeld(event);
    event.preventDefault();
  }

  function onPointerCancel(event) {
    if (!heldPointer || (event.pointerId !== undefined && heldPointer.pointerId !== event.pointerId)) return;
    releaseHeld(event);
  }

  function onLostCapture(event) {
    if (heldPointer && heldPointer.pointerId === event.pointerId) releaseHeld(event);
  }

  function onBlur() {
    releaseHeld(null);
    retryRelease();
  }

  function onWheel(event) {
    if (!ready()) return;
    const cell = point(event, false);
    const dx = Number.isFinite(event.deltaX) ? event.deltaX : 0;
    const dy = Number.isFinite(event.deltaY) ? event.deltaY : 0;
    if (!cell || (!dx && !dy)) return;
    const horizontal = Math.abs(dx) > Math.abs(dy);
    const delta = horizontal ? dx : dy;
    const raw = Math.min(16, Math.max(1, Math.abs(Math.trunc(delta / 100) || 1)));
    const button = delta < 0 ? 0 : 1;
    // The terminal mouse ABI carries one wheel axis. Shift-wheel is the
    // workbench convention for horizontal scrolling, including trackpads.
    const modifiers = { shiftKey: horizontal || Boolean(event.shiftKey), altKey: Boolean(event.altKey), ctrlKey: Boolean(event.ctrlKey) };
    const sequence = sgr(64 | button, cell.x, cell.y, modifiers);
    const wasFocused = nativeEdit ? nativeBoundary() : false;
    let handled = false;
    for (let i = 0; i < raw; i++) {
      if (!enqueue(bytes(sequence))) break;
      handled = true;
    }
    restoreFocus(wasFocused);
    if (handled) event.preventDefault();
  }

  function onCanvasClick() {
    if (ready()) textarea.focus?.({ preventScroll: true });
  }

  addListener(textarea, "keydown", onKeyDown, false, removers);
  addListener(textarea, "beforeinput", onBeforeInput, false, removers);
  addListener(textarea, "input", onInput, false, removers);
  addListener(textarea, "compositionstart", onCompositionStart, false, removers);
  addListener(textarea, "compositionend", onCompositionEnd, false, removers);
  addListener(textarea, "paste", onPaste, false, removers);
  addListener(textarea, "drop", rejectDrop, false, removers);
  addListener(canvas, "dragover", rejectDrop, false, removers);
  addListener(canvas, "drop", rejectDrop, false, removers);
  addListener(canvas, "click", onCanvasClick, false, removers);
  addListener(canvas, "pointerdown", onPointerDown, false, removers);
  addListener(canvas, "pointermove", onPointerMove, false, removers);
  addListener(canvas, "pointerup", onPointerUp, false, removers);
  addListener(canvas, "pointercancel", onPointerCancel, false, removers);
  addListener(canvas, "lostpointercapture", onLostCapture, false, removers);
  addListener(canvas, "wheel", onWheel, { passive: false }, removers);
  addListener(windowTarget, "blur", onBlur, false, removers);

  return {
    flush,
    dispose() {
      if (disposed) return;
      releaseHeld(null);
      flush();
      resetNativeEdit();
      disposed = true;
      for (const remove of removers.splice(0)) remove();
      pending.length = 0;
      pendingBytes = 0;
    },
    focus() {
      if (!disposed) textarea.focus?.({ preventScroll: true });
    },
    get pendingBytes() { return pendingBytes; },
  };
}
