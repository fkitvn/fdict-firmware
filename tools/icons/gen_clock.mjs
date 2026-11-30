import { writeFileSync } from 'fs';

const W = 48;
const H = 48;
const rgb = (r, g, b) => {
  const v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
  return [v & 255, v >> 8];
};
const blue = rgb(29, 78, 216);
const face = rgb(255, 255, 255);
const hand = rgb(30, 64, 175);
const color = new Uint8Array(W * H * 2);
const alpha = new Uint8Array(W * H);
const set = (x, y, c, a) => {
  if (x < 0 || y < 0 || x >= W || y >= H) return;
  const i = y * W + x;
  color[i * 2] = c[0];
  color[i * 2 + 1] = c[1];
  if (a > alpha[i]) alpha[i] = a;
};
const cx = 23.5;
const cy = 23.5;
for (let y = 0; y < H; y++) {
  for (let x = 0; x < W; x++) {
    const d = Math.hypot(x - cx, y - cy);
    if (d <= 20 && d >= 15.2) set(x, y, blue, 255);
    else if (d < 15.2) set(x, y, face, 255);
  }
}
const line = (x0, y0, x1, y1) => {
  const n = 40;
  for (let i = 0; i <= n; i++) {
    const x = x0 + ((x1 - x0) * i) / n;
    const y = y0 + ((y1 - y0) * i) / n;
    for (let oy = -1; oy <= 1; oy++) {
      for (let ox = -1; ox <= 1; ox++) {
        if (ox * ox + oy * oy <= 2) set(Math.round(x + ox), Math.round(y + oy), hand, 255);
      }
    }
  }
};
line(cx, cy, cx, cy - 11);
line(cx, cy, cx + 9, cy);
for (let y = 0; y < H; y++) {
  for (let x = 0; x < W; x++) {
    if (Math.hypot(x - cx, y - cy) <= 2.2) set(x, y, blue, 255);
  }
}
const bytes = [...color, ...alpha];
const lines = [];
for (let i = 0; i < bytes.length; i += 16) {
  lines.push('    ' + bytes.slice(i, i + 16).map((b) => '0x' + b.toString(16).padStart(2, '0')).join(', ') + ',');
}
const src = [
  '/* Icon Bam gio. Vong tron va kim, RGB565A8 48x48. */',
  '#include "lvgl.h"',
  '',
  'static const uint8_t img_game_clock_map[] = {',
  lines.join('\n'),
  '};',
  '',
  'const lv_image_dsc_t img_game_clock = {',
  '    .header = {',
  '        .magic = LV_IMAGE_HEADER_MAGIC,',
  '        .cf = LV_COLOR_FORMAT_RGB565A8,',
  '        .w = 48,',
  '        .h = 48,',
  '        .stride = 96,',
  '    },',
  '    .data_size = sizeof(img_game_clock_map),',
  '    .data = img_game_clock_map,',
  '};',
  '',
].join('\n');
writeFileSync(new URL('../../components/fd_ui/img_game_clock.c', import.meta.url), src);
