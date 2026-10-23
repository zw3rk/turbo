// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Moritz Angermann <moritz@zw3rk.com>, zw3rk pte. ltd.

// Terminal geometry occupies the cell, not a font's ascent/descent box. Entries
// are left/right/up/down arms: 1 light, 2 double, 3 heavy. Keep multi-scalar
// graphemes on the font path (including a box character with combining marks).
const BOXES = new Map();
function add(glyphs, arms) {
  [...glyphs].forEach((glyph, index) => BOXES.set(glyph, arms[index]));
}
add("─│┌┐└┘├┤┬┴┼", [
  [1,1,0,0], [0,0,1,1], [0,1,0,1], [1,0,0,1], [0,1,1,0],
  [1,0,1,0], [0,1,1,1], [1,0,1,1], [1,1,0,1], [1,1,1,0], [1,1,1,1],
]);
add("━┃┏┓┗┛┣┫┳┻╋", [...BOXES.values()].map(arms => arms.map(value => value ? 3 : 0)));
add("═║╒╓╔╕╖╗╘╙╚╛╜╝╞╟╠╡╢╣╤╥╦╧╨╩╪╫╬", [
  [2,2,0,0], [0,0,2,2],
  [0,2,0,1], [0,1,0,2], [0,2,0,2], [2,0,0,1], [1,0,0,2], [2,0,0,2],
  [0,2,1,0], [0,1,2,0], [0,2,2,0], [2,0,1,0], [1,0,2,0], [2,0,2,0],
  [0,2,1,1], [0,1,2,2], [0,2,2,2], [2,0,1,1], [1,0,2,2], [2,0,2,2],
  [2,2,0,1], [1,1,0,2], [2,2,0,2], [2,2,1,0], [1,1,2,0], [2,2,2,0],
  [2,2,1,1], [1,1,2,2], [2,2,2,2],
]);
const ROUNDED = new Map([["╭", [1,1]], ["╮", [-1,1]], ["╰", [1,-1]], ["╯", [-1,-1]]]);
const QUADRANTS = [4, 8, 1, 13, 9, 7, 11, 2, 6, 14]; // U+2596..U+259F: TL/TR/BL/BR bits.

// The caller supplies an integer backing-store rectangle, current foreground,
// alpha, and clip. Return false for characters that should use the normal font.
export function drawTerminalGlyph(ctx, text, left, top, right, bottom, scale, bold = false) {
  if ([...text].length !== 1) return false;
  const cp = text.codePointAt(0), w = right - left, h = bottom - top;
  if (w <= 0 || h <= 0) return false;
  // Fill the union once: overlapping junction arms must not apply dim alpha
  // repeatedly and turn their intersections brighter than the straight lines.
  ctx.beginPath();
  const rect = (x0, y0, x1, y1) => ctx.rect(x0, y0, x1 - x0, y1 - y0);
  const mx = left + Math.floor(w / 2), my = top + Math.floor(h / 2);
  if (cp >= 0x2580 && cp <= 0x259f) {
    if (cp === 0x2580) rect(left, top, right, my);
    else if (cp <= 0x2588) rect(left, bottom - Math.round(h * (cp - 0x2580) / 8), right, bottom);
    else if (cp <= 0x258f) rect(left, top, left + Math.round(w * (0x2590 - cp) / 8), bottom);
    else if (cp === 0x2590) rect(mx, top, right, bottom);
    else if (cp <= 0x2593) {
      // A cell-independent Bayer pattern keeps scrollbar shading joined across
      // cells without relying on a font's stipple bearings.
      const level = (cp - 0x2590) * 4, size = Math.max(1, Math.round(scale));
      const bayer = [0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5];
      for (let y = top; y < bottom; y++) for (let x = left; x < right; x++) {
        if (bayer[(Math.floor(y / size) & 3) * 4 + (Math.floor(x / size) & 3)] < level) rect(x, y, x + 1, y + 1);
      }
    } else if (cp === 0x2594) rect(left, top, right, top + Math.round(h / 8));
    else if (cp === 0x2595) rect(right - Math.round(w / 8), top, right, bottom);
    else {
      const mask = QUADRANTS[cp - 0x2596];
      if (mask & 1) rect(left, top, mx, my);
      if (mask & 2) rect(mx, top, right, my);
      if (mask & 4) rect(left, my, mx, bottom);
      if (mask & 8) rect(mx, my, right, bottom);
    }
    ctx.fill();
    return true;
  }
  const arms = BOXES.get(text), rounded = ROUNDED.get(text);
  if (!arms && !rounded) return false;
  const heavy = arms?.includes(3);
  const thickness = Math.max(1, Math.round(scale * ((bold || heavy) ? 2 : 1)));
  const cx = left + Math.floor((w - thickness) / 2), cy = top + Math.floor((h - thickness) / 2);
  if (rounded) {
    const [dx, dy] = rounded, x = cx + thickness / 2, y = cy + thickness / 2;
    const radius = Math.max(0, Math.min(w / 2, h / 2) - thickness);
    ctx.strokeStyle = ctx.fillStyle; ctx.lineWidth = thickness; ctx.lineCap = "butt";
    ctx.beginPath();
    ctx.moveTo(dx > 0 ? right : left, y);
    ctx.lineTo(x + dx * radius, y);
    ctx.arcTo(x, y, x, y + dy * radius, radius);
    ctx.lineTo(x, dy > 0 ? bottom : top);
    ctx.stroke();
    return true;
  }
  const gap = Math.max(thickness + 1, Math.round(2 * scale));
  const offsets = style => style === 2 ? [-gap, gap] : [0];
  const horizontal = (dx, x, y) => rect(dx < 0 ? left : x, y, dx < 0 ? x + thickness : right, y + thickness);
  const vertical = (dy, x, y) => rect(x, dy < 0 ? top : y, x + thickness, dy < 0 ? y + thickness : bottom);
  const hs = [[-1, arms[0]], [1, arms[1]]].filter(([, style]) => style);
  const vs = [[-1, arms[2]], [1, arms[3]]].filter(([, style]) => style);
  if (!vs.length) for (const [, style] of hs) for (const offset of offsets(style)) rect(left, cy + offset, right, cy + offset + thickness);
  else if (!hs.length) for (const [, style] of vs) for (const offset of offsets(style)) rect(cx + offset, top, cx + offset + thickness, bottom);
  else for (const [dx, hStyle] of hs) for (const [dy, vStyle] of vs) {
    if (hStyle === 2 && vStyle === 2) {
      // Concentric elbows keep the two strokes separated at double corners.
      for (const offset of [-gap, gap]) {
        const x = cx - dx * offset, y = cy - dy * offset;
        horizontal(dx, x, y); vertical(dy, x, y);
      }
    } else {
      for (const offset of offsets(hStyle)) horizontal(dx, cx - dx * (vStyle === 2 ? gap : 0), cy + offset);
      for (const offset of offsets(vStyle)) vertical(dy, cx + offset, cy - dy * (hStyle === 2 ? gap : 0));
    }
  }
  ctx.fill();
  return true;
}
