// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Safe hyperlink overlay for published cell snapshots. Only absolute
// http(s) targets become anchors; the app binds its own overlay class names.

export function createTerminalLinks({ screen, canvas, renderer, overlayClass = "web-link-overlay", anchorClass = "web-terminal-link" }) {
  const FOCUS_STYLE = `
.${overlayClass} a:focus-visible { outline: 2px solid #70b7ff; outline-offset: 1px; }
`;
  const overlay = document.createElement("div");
  overlay.className = overlayClass;
  Object.assign(overlay.style, {
    position: "absolute", inset: "0", overflow: "visible", pointerEvents: "none", zIndex: "1"
  });
  const style = document.createElement("style");
  style.textContent = FOCUS_STYLE;
  screen.append(overlay, style);
  let disposed = false;
  let lastFrame = null;
  let resizeObserver;
  const anchors = new Map();

  const clear = () => {
    lastFrame = null;
    anchors.clear();
    overlay.replaceChildren();
  };
  const position = () => {
    if (disposed || !lastFrame) return;
    const frame = lastFrame;
    const current = new Set();
    for (const link of frame.links ?? []) {
      let uri;
      try { uri = new URL(link.uri); }
      catch { continue; }
      if (uri.protocol !== "http:" && uri.protocol !== "https:") continue;
      const rect = renderer.cellRect(link.col, link.row, link.length);
      if (!rect) continue;
      const label = visibleText(frame, link);
      const key = JSON.stringify([link.row, link.col, link.length, uri.href, label]);
      current.add(key);
      let anchor = anchors.get(key);
      if (!anchor) {
        anchor = document.createElement("a");
        anchor.href = uri.href;
        anchor.target = "_blank";
        anchor.rel = "noopener noreferrer";
        anchor.className = anchorClass;
        anchor.setAttribute("aria-label", label);
        anchor.textContent = " ";
        for (const type of ["pointerdown", "pointerup", "click"]) {
          anchor.addEventListener(type, event => event.stopPropagation());
        }
        anchors.set(key, anchor);
        overlay.append(anchor);
      }
      Object.assign(anchor.style, {
        position: "absolute", left: `${rect.left}px`, top: `${rect.top}px`,
        width: `${rect.width}px`, height: `${rect.height}px`, display: "block",
        padding: "0", margin: "0", border: "0", background: "transparent",
        color: "transparent", fontSize: "0", textDecoration: "none", cursor: "pointer",
        pointerEvents: "auto"
      });
    }
    for (const [key, anchor] of anchors) if (!current.has(key)) { anchor.remove(); anchors.delete(key); }
  };
  const accept = (frame) => { if (!disposed) { lastFrame = frame; position(); } };
  const onGeometryChange = () => position();
  resizeObserver = new ResizeObserver(onGeometryChange);
  resizeObserver.observe(screen); resizeObserver.observe(canvas);
  screen.addEventListener("scroll", onGeometryChange, { passive: true });
  window.addEventListener("resize", onGeometryChange);
  const dispose = () => {
    if (disposed) return;
    disposed = true;
    clear(); resizeObserver.disconnect();
    screen.removeEventListener("scroll", onGeometryChange);
    window.removeEventListener("resize", onGeometryChange);
    overlay.remove(); style.remove();
  };
  return { accept, clear, dispose };
}

function visibleText(frame, link) {
  const start = link.row * frame.cols + link.col;
  return frame.cells.slice(start, start + link.length)
    .filter(cell => !cell.continuation)
    .map(cell => cell.text)
    .join("")
    .trim() || "Open linked resource";
}
