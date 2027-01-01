// The panes of the page: the layouts of the terminal, and the small animations that this page draws in the panes.
import { Screen } from './terminal.js'

/** The layouts, with the rules of src/split.blood: the columns or rows, the place of each pane, and the place of the next one. */
export const LAYOUTS = [
  { name: 'even', note: 'Columns of the same width', sizes: [50, 50], order: [0, 1], more: 'next' },
  { name: 'main', note: 'A wide pane, and a stack at the right', sizes: [60, 40], order: [0, 1] },
  { name: 'main-right', note: 'A wide pane, and a stack at the left', sizes: [40, 60], order: [1, 0], more: 'first' },
  { name: 'golden', note: 'Two columns in the golden ratio', sizes: [61.8, 38.2], order: [0, 1] },
  { name: 'focus', note: 'A wide pane between two others', sizes: [25, 50, 25], order: [1, 0, 2] },
  { name: 'wide-centre', note: 'A wider pane between two others', sizes: [20, 60, 20], order: [1, 0, 2] },
  { name: 'thirds', note: 'Three columns', sizes: [1, 1, 1], order: [0, 1, 2], more: 'next' },
  { name: 'stacked', note: 'One pane above the other', sizes: [50, 50], order: [0, 1], down: true },
  { name: 'grid', note: 'Rows and columns', down: true },
]

/** Divide a line into parts. Each part has a start and a size. */
function cut(at, room, gap, sizes) {
  const all = sizes.reduce((a, b) => a + b, 0)
  room -= gap * (sizes.length - 1)
  let sum = 0
  return sizes.map((size, i) => {
    const from = Math.round(room * sum / all)
    sum += size
    return [at + from + gap * i, Math.round(room * sum / all) - from]
  })
}

/** The tree of a layout: columns with rows in them, or rows with columns. The panes are the leaves. */
export function tree({ sizes, order, more, down = false }, panes) {
  let lines = []
  if (sizes) {
    lines = sizes.map((size) => ({ size, parts: [] }))
    panes.forEach((pane, k) => {
      if (k < order.length) lines[order[k]].parts.push(pane)
      else if (more === 'next') lines.push({ size: sizes.at(-1), parts: [pane] })
      else lines[more === 'first' ? 0 : sizes.length - 1].parts.push(pane)
    })
    lines = lines.filter((line) => line.parts.length)
  } else {
    const cols = Math.ceil(Math.sqrt(panes.length))
    panes.forEach((pane, k) => (lines[k / cols | 0] ||= { size: 1, parts: [] }).parts.push(pane))
  }
  return { down, sizes: lines.map((line) => line.size), parts: lines.map(({ parts }) => ({ down: !down, sizes: parts.map(() => 1), parts })) }
}

/** Find the rectangle of each pane, and the gaps between the parts. */
export function divide(part, box, gap, boxes = new Map(), gaps = []) {
  if (!part.parts) return boxes.set(part, box)
  const [x, y, w, h] = box, start = part.down ? y : x, lines = cut(start, part.down ? h : w, gap, part.sizes)
  part.room = (part.down ? h : w) - gap * (lines.length - 1)
  lines.forEach(([at, size], i) => {
    divide(part.parts[i], part.down ? [x, at, w, size] : [at, y, size, h], gap, boxes, gaps)
    if (i) gaps.push({ part, i, start, box: part.down ? [x, at - gap, w, gap] : [at - gap, y, gap, h] })
  })
  return { boxes, gaps }
}

// The round sizes in percent, how close the pointer must be to one, and the smallest part. See src/split.blood.
const STOPS = [20, 25, 33.333, 37.5, 38.2, 40, 50, 60, 61.8, 62.5, 66.667, 75, 80], PULL = 1.6, LEAST = 5

/** Move a gap to a place in pixels. Only the two parts next to it change. It stops at round sizes, such as 50 %, until `free` is true. */
export function move_gap({ part, i, start }, to, gap, free) {
  const { sizes, room } = part, all = sizes.reduce((a, b) => a + b, 0), before = sizes.slice(0, i - 1).reduce((a, b) => a + b, 0), pair = sizes[i - 1] + sizes[i]
  let percent = (to - gap / 2 - start - gap * (i - 1)) / room * 100, near = PULL
  if (!free) for (const stop of STOPS) if (abs(percent - stop) < near) { near = abs(percent - stop); percent = stop }
  const least = min(all * LEAST / 100, pair / 2)
  sizes[i - 1] = clamp(percent / 100 * all - before, least, pair - least)
  sizes[i] = pair - sizes[i - 1]
}
/** Give the two parts next to a gap the same size. */
export function even_gap({ part: { sizes }, i }) { sizes[i - 1] = sizes[i] = (sizes[i - 1] + sizes[i]) / 2 }

/** Divide one pane. The new pane takes half of its place, at the right or below. */
export function split(part, old, pane, down) {
  const i = part.parts.indexOf(old)
  if (i < 0) return part.parts.some((p) => p.parts && split(p, old, pane, down))
  if (part.down === down) { part.sizes.splice(i, 1, part.sizes[i] / 2, part.sizes[i] / 2); part.parts.splice(i + 1, 0, pane) }
  else part.parts[i] = { down, sizes: [1, 1], parts: [old, pane] }
  return true
}

/** Remove a pane. The other panes of its part take the place. */
export function remove(part, pane) {
  for (let i = part.parts.length - 1; i >= 0; i--) {
    const p = part.parts[i]
    if (p.parts) remove(p, pane)
    if (p === pane || p.parts?.length === 0) { part.parts.splice(i, 1); part.sizes.splice(i, 1) }
    else if (p.parts?.length === 1) part.parts[i] = p.parts[0]
  }
}

// ---- Tools for the animations ----

const { sin, cos, floor, abs, min, max, exp, sqrt, atan2 } = Math
const clamp = (x, a = 0, b = 1) => x < a ? a : x > b ? b : x
const lerp = (a, b, k) => a + (b - a) * k
const smooth = (a, b, x) => { x = clamp((x - a) / (b - a)); return x * x * (3 - 2 * x) }
const fract = (x) => x - floor(x)
const hash = (n) => fract(sin(n * 1.0123 + 0.37) * 43758.547)
const GRAIN = Float32Array.from({ length: 4096 }, (_, i) => hash(i * 7.13))
const grain = (i, j) => GRAIN[(j & 63) << 6 | i & 63]
function noise(x, y) {
  const i = floor(x), j = floor(y)
  let a = x - i, b = y - j
  a *= a * (3 - 2 * a); b *= b * (3 - 2 * b)
  return lerp(lerp(grain(i, j), grain(i + 1, j), a), lerp(grain(i, j + 1), grain(i + 1, j + 1), a), b)
}
const cloud = (x, y) => 0.55 * noise(x, y) + 0.29 * noise(x * 2.1 + 7, y * 2.1 + 3) + 0.16 * noise(x * 4.3 + 1, y * 4.3 + 9)

/** One point: red, green, blue and the cover, from 0 to 255. */
const ink = (r, g, b, a = 255) => (clamp(a, 0, 255) << 24 | clamp(b, 0, 255) << 16 | clamp(g, 0, 255) << 8 | clamp(r, 0, 255)) >>> 0
/** 256 colors between the given colors. `null` is no color, so the background of the window shows. */
const ramp = (...stops) => Uint32Array.from({ length: 256 }, (_, i) => {
  const at = i / 255.01 * (stops.length - 1), k = floor(at), b = stops[k + 1], a = stops[k] ?? b
  return ink(...[16, 8, 0].map((s) => lerp(a >> s & 255, b >> s & 255, at - k)), stops[k] === null ? 255 * (at - k) : 255)
})
const HEAT = ramp(null, 0x380a0d, 0x9e1f1f, 0xe5484d, 0xf59247, 0xfcd68c, 0xfff7e6)
const IRIS = ramp(0xffe9a8, 0xf8b85a, 0xf0803f, 0xe5484d, 0x7a1518)
const TEAL = ramp(null, 0x9fb8b5)
const EMPTY = 0, DARK = ink(18, 17, 17), BONE = ink(255, 244, 234), RED = ink(229, 72, 77)
const heat = (k) => HEAT[clamp(k) * 255 | 0]

// There is no sound here. A slow drum moves the pictures.
const beat = (t) => 0.28 + 0.52 * exp(-4 * fract(t * 1.55)) + 0.2 * noise(t * 1.3, 5)
const level = (band, t) => clamp((0.2 + 0.95 * noise(band * 0.6 + 3, t * 2.4)) * (0.5 + 0.6 * beat(t)) * (1.1 - band * 0.022))

let king = null
/** Load the picture of the monster, 240 x 135 points. */
export async function load_king() {
  const image = new Image()
  image.src = `${import.meta.env.BASE_URL}media/king.webp`
  await image.decode()
  const ctx = Object.assign(document.createElement('canvas'), { width: 240, height: 135 }).getContext('2d')
  ctx.drawImage(image, 0, 0)
  king = ctx.getImageData(0, 0, 240, 135).data
}
const NECK = [[91.7, 62], [94.7, 60.1], [97.5, 57.8], [100, 54.7], [102, 51.6], [104.3, 48.6], [106.3, 46], [108.6, 44], [110.9, 42.3], [113, 41.1]]

// ---- The animations. `ratio` is the width of the pane divided by its height ----

const POINTS = {
  king({ w, h, out, ratio }, t) {
    if (!king) return out.fill(EMPTY)
    const vh = min(135, 240 / ratio) * (ratio < 1 ? 0.8 : 1), vw = vh * ratio
    const x0 = clamp(ratio < 1 ? 112 : 120, vw / 2, 240 - vw / 2) - vw / 2, y0 = clamp(54, vh / 2, 135 - vh / 2) - vh / 2
    const wave = fract(t * 0.62) * 16 - 3, lo = beat(t)
    for (let j = 0, k = 0; j < h; j++) for (let i = 0; i < w; i++, k++) {
      const x = min(238, x0 + (i + 0.5) / w * vw), y = min(133, y0 + (j + 0.5) / h * vh), a = floor(x), b = floor(y), p = (b * 240 + a) * 4, u = x - a, v = y - b
      let c = [0, 1, 2].map((n) => lerp(lerp(king[p + n], king[p + 4 + n], u), lerp(king[p + 960 + n], king[p + 964 + n], u), v))
      let light = 0.9 * exp(-((x - 125.8) ** 2 + (y - 38.5) ** 2) / 3) * (0.5 + lo)
      if (x > 86 && x < 118 && y > 36 && y < 67) for (let n = 0; n < 10; n++) light += exp(-((x - NECK[n][0]) ** 2 + (y - NECK[n][1]) ** 2) / 1.6) * (0.25 + 1.3 * exp(-((wave - n) ** 2) / 3))
      out[k] = ink(c[0] + light * 255, c[1] + light * 170, c[2] + light * 110)
    }
  },

  eye({ w, h, out, ratio }, t) {
    const s = min(1, ratio / 1.5), lo = beat(t), step = floor(t / 1.1), e = smooth(0, 0.22, t / 1.1 - step)
    const lx = (lerp(hash(step - 1), hash(step), e) * 2 - 1) * 0.3, ly = (lerp(hash(step + 40), hash(step + 41), e) * 2 - 1) * 0.1
    const open = (1 - 0.97 * exp(-(((fract(t / 3.1 + 0.45) - 0.5) * 26) ** 2))) * (0.86 + 0.14 * lo), slit = 0.09 + 0.13 * (1 - lo)
    for (let j = 0, k = 0; j < h; j++) for (let i = 0; i < w; i++, k++) {
      const u = ((i + 0.5) / w * 2 - 1) * ratio / s, v = (1 - (j + 0.5) / h * 2) / s, x = u - v * 0.11, y = v + u * 0.11, z = 1 - x * x / 2.1
      const top = z > 0 ? open * 0.84 * z ** 0.72 : -1, low = z > 0 ? -open * 0.6 * z ** 1.1 : 1
      if (y < top && y > low) {
        const ex = x - lx, ey = y - ly, r = sqrt(ex * ex + ey * ey), g = r / 0.62, an = atan2(ey, ex), shade = 0.12 + 0.88 * smooth(0, 0.22, min(top - y, y - low))
        if (((x - lx * 0.6 + 0.2) / 0.1) ** 2 + ((y - ly - 0.27) / 0.075) ** 2 < 1) { out[k] = BONE; continue }
        if (g < 1) {
          if (abs(ex) < slit * sqrt(max(0, 1 - (ey / 0.54) ** 2))) { out[k] = DARK; continue }
          const c = IRIS[g * 255 | 0], f = (0.5 + 0.9 * (0.6 * noise(an * 11 + 30, r * 9 - t * 0.5) + 0.4 * noise(an * 27 + 90, r * 4))) * shade * (0.85 + 0.4 * lo)
          out[k] = ink((c & 255) * f, (c >> 8 & 255) * f, (c >> 16 & 255) * f)
        } else { const f = shade * (0.4 + 0.8 * cloud(an * 5 + 9, r * 6)); out[k] = ink(140 * f, 28 * f, 30 * f) }
        continue
      }
      // The scales round the eye
      const gy = y * 6.2, row = floor(gy), gx = x * 5.4 + 0.5 * (row & 1), fx = fract(gx) - 0.5, fy = fract(gy) - 0.5
      const n = (0.12 + 0.14 * grain(floor(gx), row)) * (1.15 - 1.7 * (fx * fx + fy * fy)) * (0.8 + 0.5 * fy) * 255, near = z > 0 ? min(abs(y - top), abs(y - low)) : abs(y) + 0.3, glow = (0.3 + 0.7 * lo) * 0.55 * exp(-near * 5)
      out[k] = ink(n + 229 * glow, n * 0.84 + 72 * glow, n * 0.8 + 77 * glow)
    }
  },

  fire({ w, h, out, ratio }, t) {
    const lo = beat(t)
    for (let j = 0, k = 0; j < h; j++) for (let i = 0; i < w; i++, k++) {
      const x = (i + 0.5) / w, y = 1 - (j + 0.5) / h
      const tall = 0.42 + 0.22 * lo + 0.3 * level(2 + abs(x - 0.5) * 44, t)
      out[k] = heat((1.1 - y / tall + (cloud(x * 4.2 * ratio, y * 2.6 - t * 2) - 0.5) * 2 + (noise(x * 9 * ratio + 5, y * 4 - t * 3.6) - 0.5) * 0.35) * 0.92)
    }
  },

  ridge({ w, h, out }, t) {
    out.fill(EMPTY)
    const lines = clamp(h / 4.6, 4, 20) | 0, roof = new Float32Array(w).fill(1e6)
    for (let n = 0; n < lines; n++) {
      const tt = t - n * 0.07, base = h * (0.95 - 0.68 * n / lines), c = heat(1 - 0.52 * n / lines)
      let before
      for (let i = 0; i < w; i++) {
        const x = (i + 0.5) / w, hill = max(0, sin(x * Math.PI)) ** 2.2
        const y = base - h * 0.34 * hill * (0.8 * level(3 + abs(x - 0.5) * 48, tt) + 0.35 * noise(x * 14 + n * 9, tt * 3)), last = before ?? y
        for (let q = floor(min(y, last)); q <= floor(max(y, last)); q++) if (q >= 0 && q < h && q < roof[i]) out[q * w + i] = c
        roof[i] = min(roof[i], y)
        before = y
      }
    }
  },

  waves({ w, h, out, ratio }, t) {
    const lo = beat(t), n = h > 40 ? 5 : 3, step = h > 40 ? 0.2 : 0.32, edge = max(0.05, 2 / h)
    for (let j = 0, k = 0; j < h; j++) for (let i = 0; i < w; i++, k++) {
      const u = ((i + 0.5) / w * 2 - 1) * ratio, v = 1 - (j + 0.5) / h * 2, r = sqrt((u - 0.1) ** 2 + (v - 0.2) ** 2), size = 0.5 + 0.05 * lo
      let c = r < size ? RED : heat(0.05 + 0.3 * exp(-(r - size) * 3.4) * (0.6 + 0.4 * lo))
      for (let q = 0; q < n; q++) {
        const d = -0.02 - step * q + (0.09 + 0.08 * lo) * sin(u * (2.6 - 0.2 * q) + t * (1.1 + 0.2 * q) + q * 1.9) + 0.045 * sin(u * 6.1 - t * 1.5 + q * 3) - v
        if (d > 0) c = d < edge ? ink(255 - q * 26, 244 - q * 28, 234 - q * 28) : d < 0.42 && fract(d * 6.5) < 0.2 && h > 40 ? ink(96, 31, 34) : ink(28 - q * 4, 21 - q * 3, 26 - q * 4)
      }
      out[k] = c
    }
  },

  radar({ w, h, out, ratio }, t) {
    const s = min(1, ratio), turn = t * 1.9 % (2 * Math.PI), line = max(0.022, 1.15 / h)
    const dots = [0, 1, 2].map((q) => { const a = hash(q + 3) * 6.28 + t * 0.05, r = q ? 0.3 + 0.5 * hash(q + 8) : 0.62; return [r * cos(a), r * sin(a), 0.3 + 0.7 * exp(-0.5 * ((turn - a + 25.133) % 6.2832)), q ? 0.05 : 0.11, q ? BONE : RED] })
    for (let j = 0, k = 0; j < h; j++) for (let i = 0; i < w; i++, k++) {
      const u = ((i + 0.5) / w * 2 - 1) * ratio / s, v = (1 - (j + 0.5) / h * 2) / s, r = sqrt(u * u + v * v)
      if (r > 0.95) { out[k] = EMPTY; continue }
      let f = 0.8 * exp(-1.1 * ((turn - atan2(v, u) + 12.566) % 6.2832))
      if (abs(r - 0.32) < line || abs(r - 0.62) < line || abs(u) < line * 0.8 || abs(v) < line * 0.8) f += 0.32
      if (r > 0.95 - line * 2.2) f = 1
      out[k] = TEAL[clamp(f) * 255 | 0]
      for (const [x, y, light, size, c] of dots) if ((u - x) ** 2 + (v - y) ** 2 < size * size && light > 0.42) out[k] = c
    }
  },

  bars({ w, h, out, tops }, t) {
    const n = clamp(w / 4, 5, 32) | 0
    out.fill(EMPTY)
    for (let q = 0; q < n; q++) {
      const l = 0.04 + 0.9 * level(31 * q / n, t), from = floor(q * w / n), to = max(from + 1, floor((q + 1) * w / n) - 1)
      tops[q] = max((tops[q] || 0) - 0.014, l)
      for (let j = floor(h * (1 - l)); j < h; j++) { const c = heat(0.42 + 0.5 * (1 - j / h)); for (let i = from; i < to; i++) out[j * w + i] = c }
      const j = floor(h * (0.97 - 0.93 * tops[q]))
      for (let i = from; i < to; i++) out[clamp(j, 0, h - 1) * w + i] = BONE
    }
  },
}

const SIGNS = [...'怪獣血火炎海雷龍轟咲哮津闇鉄爪牙尾棘眼東京嵐動地震災害影巨核光']
const shade = (k) => { const c = heat(k); return [0x1000000 | (c & 255) << 16 | c & 0xff00 | c >> 16 & 255, -1, 0] }
const FALL = [[-1, -1, 0], ...Array.from({ length: 8 }, (_, i) => shade(0.14 + 0.36 * i / 7)), [15, -1, 1]]
const ROUND = [[-1, -1, 0], ...Array.from({ length: 12 }, (_, i) => shade(0.4 + 0.6 * i / 11))]

const TEXT = {
  rain(s, t) {
    s.clear()
    s.styles = FALL
    for (let c = 0; c + 1 < s.cols; c += 2) for (let d = 0; d < 2; d++) {
      const long = 5 + 9 * grain(c + 9, d), all = s.rows + long + 4, way = grain(c + 5, d + 11) * all + t * (4 + 7 * grain(c, d + 3)), head = way % all, turn = floor(way / all)
      for (let r = max(0, Math.ceil(head - long)); r <= head && r < s.rows; r++) {
        const k = 1 - (head - r) / long, sign = SIGNS[grain(c * 3 + r * 7 + turn, floor(t * (r % 3 ? 0.8 : 4)) + c) * SIGNS.length | 0]
        s.set(c, r, sign, head - r < 1 ? 9 : 1 + min(7, k * k * 8 | 0))
      }
    }
  },
  torus(s, t) {
    s.clear()
    s.styles = ROUND
    // A cell is 1 wide and 2.2 high.
    const { cols, rows } = s, near = new Float32Array(cols * rows), size = min(cols, rows * 2.2 * 1.2) * 0.31 * (1 + 0.06 * beat(t))
    const a = t * 0.9, b = t * 0.5, ca = cos(a), sa = sin(a), cb = cos(b), sb = sin(b)
    for (let q = 0; q < 6.283; q += 0.07) for (let p = 0, cq = cos(q), sq = sin(q); p < 6.283; p += 0.025) {
      const cp = cos(p), sp = sin(p), x = 2 + cq, X = x * (cb * cp + sa * sb * sp) - sq * ca * sb, Y = x * (sb * cp - sa * cb * sp) + sq * ca * cb, z = 1 / (6.2 + ca * x * sp + sq * sa)
      const c = floor(cols / 2 + size * 4.1 * z * X / 2 * 1.05), r = floor(rows / 2 - size * 4.1 * z * Y / 2 / 2.2)
      if (c < 0 || c >= cols || r < 0 || r >= rows || z <= near[r * cols + c]) continue
      near[r * cols + c] = z
      const l = clamp((cp * cq * sb - ca * cq * sp - sa * sq + cb * (ca * sq - cq * sa * sp)) / 1.42) * 11.9 | 0
      s.text[r * cols + c] = '.,-~:;=!*#$@'[l]
      s.look[r * cols + c] = l + 1
    }
  },
  /** The editor of the tab `nvim`. A narrow pane shows the left part of each line. */
  code(s, t, editor) {
    s.styles = editor.styles
    for (let r = 0; r < s.rows; r++) for (let c = 0, from = (r < s.rows - 1 ? r : editor.rows - 1) * editor.cols; c < s.cols; c++) {
      s.text[r * s.cols + c] = editor.text[from + c] ?? ' '
      s.look[r * s.cols + c] = editor.look[from + c] ?? 0
    }
  },
}
export const PROGRAMS = ['code', 'rain', 'torus', 'eye', 'ridge', 'fire', 'waves', 'radar', 'bars', 'king']

// ---- Panes ----

/** Make a pane in a rectangle. It has a grid of characters, or a picture of large points as in a terminal: 2 x 3 in each cell. */
export function make_pane(name, box, cw, ch) {
  const [x, y, w, h] = box, air = Math.round(cw * 0.75), iw = w - 2 * air, ih = h - 2 * air
  const fit = (uw, uh, most) => { const n = clamp(floor(iw / uw), 2, most), m = clamp(floor(ih / uh), 1, most); return { n, m, left: x + air + (iw - n * uw >> 1), top: y + air + (ih - m * uh >> 1) } }
  if (TEXT[name]) { const { n, m, left, top } = fit(cw, ch, 999); return { name, box, left, top, cols: n, rows: m, screen: new Screen(n, m) } }
  const pw = max(2, Math.round(cw / 2)), ph = max(2, Math.round(ch / 3)), { n, m, left, top } = fit(pw, ph, 255)
  const out = new Uint32Array(n * m)
  return { name, box, left, top, pw, ph, cols: floor(iw / cw), rows: floor(ih / ch), points: { w: n, h: m, out, bytes: new Uint8Array(out.buffer), ratio: n * pw / (m * ph), tops: [] } }
}

/** Draw one moment of the program in a pane. */
export function draw_pane(pane, t, editor) {
  if (pane.screen) TEXT[pane.name](pane.screen, t, editor)
  else POINTS[pane.name](pane.points, t)
}
