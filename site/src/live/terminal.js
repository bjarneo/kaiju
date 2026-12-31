// The terminal of the page. It draws text into a texture, and then it runs the shaders of Kaiju on that texture.
// The passes and their order are the same as in src/render.blood.
import { VERTEX, PRELUDE, GLOW, BLUR, FADE, BACK, LOOKS } from 'virtual:kaiju'

const hex = (s) => parseInt(s.slice(1), 16)
const ANSI = ['#121111', '#e5484d', '#a3b18a', '#dcb878', '#8fa3b8', '#c98a9b', '#9fb8b5', '#ddd6ca', '#7d7671', '#ff6b6b', '#bccaa2', '#f0d29a', '#adc0d3', '#e0a9b8', '#bcd2cf', '#f7f2e8'].map(hex)
const BG = ANSI[0], FG = ANSI[7], CURSOR = ANSI[15], ACCENT = ANSI[1]
const BOLD = 1, DIM = 2, ITALIC = 4, LINE = 8, INVERSE = 16
const NUMBERS = '123456789'

const part = (c) => [(c >> 16 & 255) / 255, (c >> 8 & 255) / 255, (c & 255) / 255]
const pack = (c) => (0xff000000 | (c & 255) << 16 | c & 0xff00 | c >> 16 & 255) >>> 0
const PALETTE = new Float32Array(ANSI.flatMap(part))
const mix = (a, b, k) => [16, 8, 0].reduce((sum, s) => sum | Math.round((a >> s & 255) * (1 - k) + (b >> s & 255) * k) << s, 0)

function color(n, base) {
  if (n < 0) return base
  if (n < 16) return ANSI[n]
  if (n < 232) { const v = (k) => k ? 55 + 40 * k : 0; n -= 16; return v(n / 36 | 0) << 16 | v((n / 6 | 0) % 6) << 8 | v(n % 6) }
  if (n < 256) return (8 + (n - 232) * 10) * 0x10101
  return n & 0xffffff
}

/** The number of cells that a character uses. */
export function cells(ch) {
  const c = ch.codePointAt(0)
  return c >= 0x1100 && (c <= 0x115f || (c >= 0x2e80 && c <= 0xa4cf) || (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff) || (c >= 0xfe30 && c <= 0xfe6f) || (c >= 0xff00 && c <= 0xff60) || (c >= 0x1f300 && c <= 0x1faff)) ? 2 : 1
}
const width = (text) => [...text].reduce((n, ch) => n + cells(ch), 0)

/** A grid of characters. Each cell has a text and the number of a style. A style is [text color, background, attributes]. */
export class Screen {
  constructor(cols, rows) {
    Object.assign(this, { cols, rows, x: 0, y: 0, style: 0, cursor: false })
    this.clear()
  }
  clear() {
    this.text = new Array(this.cols * this.rows).fill(' ')
    this.look = new Uint16Array(this.cols * this.rows)
    this.styles = [[-1, -1, 0]]
    this.x = this.y = this.style = 0
  }
  set(x, y, ch, style) {
    if (x < 0 || y < 0 || x >= this.cols || y >= this.rows) return
    const i = y * this.cols + x
    this.text[i] = ch
    this.look[i] = style
    if (ch && cells(ch) === 2 && x + 1 < this.cols) { this.text[i + 1] = ''; this.look[i + 1] = style }
  }
  /** Draw the changes of one recorded frame: row, column, style, text, and so on. */
  apply(frame) {
    for (let i = 0; i < frame.length; i += 4) {
      let x = frame[i + 1]
      for (const ch of frame[i + 3]) { this.set(x, frame[i], ch, frame[i + 2] + 1); x += cells(ch) }
    }
  }
  scroll() {
    this.text.copyWithin(0, this.cols); this.text.fill(' ', -this.cols)
    this.look.copyWithin(0, this.cols); this.look.fill(0, -this.cols)
    this.y--
    this.lifted = (this.lifted || 0) + 1
  }
  /** Write text with color sequences, as a program does. */
  write(text) {
    for (const [piece, codes] of text.matchAll(/\x1b\[([\d;]*)m|[\s\S]/gu)) {
      if (codes !== undefined) { this.paint(codes); continue }
      if (piece === '\n') { this.x = 0; if (++this.y >= this.rows) this.scroll(); continue }
      const n = cells(piece)
      if (this.x + n > this.cols) { this.x = 0; if (++this.y >= this.rows) this.scroll() }
      this.set(this.x, this.y, piece, this.style)
      this.x += n
    }
  }
  paint(codes) {
    let [fg, bg, attr] = this.styles[this.style]
    const list = codes.split(';').map(Number)
    for (let i = 0; i < list.length; i++) {
      const n = list[i]
      if (n === 0) { fg = bg = -1; attr = 0 }
      else if (n === 1) attr |= BOLD
      else if (n === 2) attr |= DIM
      else if (n === 3) attr |= ITALIC
      else if (n === 4) attr |= LINE
      else if (n === 7) attr |= INVERSE
      else if (n >= 30 && n < 38) fg = n - 30
      else if (n >= 90 && n < 98) fg = n - 82
      else if (n >= 40 && n < 48) bg = n - 40
      else if (n >= 100 && n < 108) bg = n - 92
      else if (n === 38 || n === 48) {
        const c = list[i + 1] === 5 ? list[i + 2] : 0x1000000 | list[i + 2] << 16 | list[i + 3] << 8 | list[i + 4]
        i += list[i + 1] === 5 ? 2 : 4
        if (n === 38) fg = c; else bg = c
      }
    }
    const at = this.styles.findIndex((s) => s[0] === fg && s[1] === bg && s[2] === attr)
    this.style = at < 0 ? this.styles.push([fg, bg, attr]) - 1 : at
  }
}

// ---- The characters that Kaiju draws itself: lines, blocks and braille. See src/sprite.blood ----

// The arms of a line character: up, right, down and left. 1 is a thin line, and 2 is a thick line.
const ARMS = { '─': [0, 1, 0, 1], '━': [0, 2, 0, 2], '│': [1, 0, 1, 0], '┃': [2, 0, 2, 0], '┌': [0, 1, 1, 0], '┐': [0, 0, 1, 1], '└': [1, 1, 0, 0], '┘': [1, 0, 0, 1], '├': [1, 1, 1, 0], '┤': [1, 0, 1, 1], '┬': [0, 1, 1, 1], '┴': [1, 1, 0, 1], '┼': [1, 1, 1, 1] }

function sprite(ctx, ch, x, y, w, h) {
  const c = ch.codePointAt(0), r = Math.round
  const box = (a, b, c, d) => ctx.fillRect(x + a, y + b, c - a, d - b)
  if (ARMS[ch]) {
    const [up, right, down, left] = ARMS[ch], t = Math.max(1, r(w / 9)), mx = r((w - t) / 2), my = r((h - t) / 2)
    if (up) box(mx, 0, mx + t * up, my + t)
    if (down) box(mx, my, mx + t * down, h)
    if (left) box(0, my, mx + t, my + t * left)
    if (right) box(mx, my, w, my + t * right)
    return true
  }
  if (c >= 0x2580 && c <= 0x259f) {
    const i = c - 0x2580, mx = r(w / 2), my = r(h / 2)
    if (i === 0) box(0, 0, w, my)
    else if (i <= 8) box(0, h - r(i * h / 8), w, h)
    else if (i <= 15) box(0, 0, r((16 - i) * w / 8), h)
    else if (i === 16) box(mx, 0, w, h)
    else if (i <= 19) { ctx.globalAlpha = (i - 16) / 4; box(0, 0, w, h); ctx.globalAlpha = 1 }
    else if (i === 20) box(0, 0, w, r(h / 8))
    else if (i === 21) box(w - r(w / 8), 0, w, h)
    else {
      // Four quarters: upper left, upper right, lower left and lower right.
      const q = [4, 8, 1, 13, 9, 7, 11, 2, 6, 14][i - 22]
      if (q & 1) box(0, 0, mx, my)
      if (q & 2) box(mx, 0, w, my)
      if (q & 4) box(0, my, mx, h)
      if (q & 8) box(mx, my, w, h)
    }
    return true
  }
  if (c >= 0x2800 && c <= 0x28ff) {
    const size = Math.max(1, r(Math.min(w / 4, h / 8)))
    for (let i = 0; i < 8; i++) {
      if (!(c - 0x2800 >> i & 1)) continue
      const col = i < 6 ? i / 3 | 0 : i - 6, row = i < 6 ? i % 3 : 3
      const px = r(w * (0.25 + 0.5 * col) - size / 2), py = r(h * (0.125 + 0.25 * row) - size / 2)
      box(px, py, px + size, py + size)
    }
    return true
  }
  return false
}

// ---- The picture ----

const QUAD_VERTEX = `#version 300 es
precision highp float;
layout(location = 0) in vec4 box;    // x, y, width and height in pixels, from the upper left corner
layout(location = 1) in vec3 from;   // the place in the atlas, and the kind: 0 is a box, 1 is a letter, 2 is a picture, 3 has large points
layout(location = 2) in vec4 ink;
uniform vec2 iResolution;
out vec2 uv;
flat out float kind;
flat out vec4 tint;
void main() {
  vec2 k = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  vec2 p = (box.xy + k * box.zw) / iResolution * 2.0 - 1.0;
  gl_Position = vec4(p.x, -p.y, 0.0, 1.0);
  uv = from.xy + k * (from.z > 2.5 ? ink.xy * 255.0 : box.zw);
  kind = from.z;
  tint = ink;
}`
const QUAD_PIXEL = `#version 300 es
precision highp float;
uniform sampler2D iAtlas;
in vec2 uv;
flat in float kind;
flat in vec4 tint;
out vec4 result;
void main() {
  vec4 t = texelFetch(iAtlas, ivec2(uv), 0);
  result = kind < 0.5 ? tint : kind < 1.5 ? tint * t.a : vec4(t.rgb * t.a, t.a);
}`

const UNITS = { iFront: 0, iBack: 1, iGlow: 2, iWide: 3, iFade: 4, iGlyphs: 5, iAtlas: 6 }
const ATLAS = 2048, LETTERS = ATLAS - 256     // The last 256 rows of the atlas hold the pictures of the panes.
const LIGATURE = /=>|->|<-|==|!=|<=|>=|\/\/\/?|&&|\|\||::|\.\.|\+=|-=|--/g
const COLORED = /\p{Emoji_Presentation}/u

export class Terminal {
  constructor(canvas) {
    this.canvas = canvas
    this.power = [1, 1, 1, 1]          // the glow, the curve, the lines and the noise
    this.opacity = 1
    this.dim = 0.72
    this.look = LOOKS.length - 1
    this.time = 0
    this.opened = -10
    this.tabs = []
    this.at = 0
    this.focus = 1
    this.dirty = this.back_dirty = true
    this.cursor = [0, 0, 0, 0]
    this.cursor_before = [0, 0, 0, 0]
    this.cursor_moved = -10
    canvas.addEventListener('webglcontextlost', (e) => { e.preventDefault(); this.lost = true })
    canvas.addEventListener('webglcontextrestored', () => { this.lost = false; this.start(); this.size(this.cols, this.rows); this.set_picture(this.image) })
    this.start()
  }

  start() {
    const gl = this.gl = this.canvas.getContext('webgl2', { alpha: true, premultipliedAlpha: true, antialias: false, depth: false, stencil: false })
    if (!gl) throw new Error('This browser has no WebGL 2')
    this.float = !!(gl.getExtension('EXT_color_buffer_float') || gl.getExtension('EXT_color_buffer_half_float'))
    this.parallel = gl.getExtension('KHR_parallel_shader_compile')
    gl.disable(gl.DITHER)
    this.programs = new Map()
    this.targets = {}
    this.signs_ready = false
    this.quads = this.program('quad', QUAD_VERTEX, QUAD_PIXEL)
    for (const [name, code] of Object.entries({ GLOW, BLUR, FADE, BACK })) this.program(name, VERTEX, PRELUDE + code)

    this.empty = gl.createVertexArray()
    this.array = gl.createVertexArray()
    this.buffer = gl.createBuffer()
    gl.bindVertexArray(this.array)
    gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer)
    for (const [i, n, type, offset] of [[0, 4, gl.FLOAT, 0], [1, 3, gl.FLOAT, 16], [2, 4, gl.UNSIGNED_BYTE, 28]]) {
      gl.enableVertexAttribArray(i)
      gl.vertexAttribPointer(i, n, type, type !== gl.FLOAT, 32, offset)
      gl.vertexAttribDivisor(i, 1)
    }
    this.atlas = this.texture(gl.NEAREST)
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, ATLAS, ATLAS)
    this.blank = this.texture(gl.NEAREST)
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, 1, 1)
    this.picture = null
  }

  /** Start a program. The driver makes it in the background, so ask for the result later. */
  program(name, vertex, pixel) {
    const gl = this.gl
    if (this.programs.has(name)) return this.programs.get(name)
    const id = gl.createProgram()
    const shaders = [[gl.VERTEX_SHADER, vertex], [gl.FRAGMENT_SHADER, pixel]].map(([type, text]) => {
      const s = gl.createShader(type)
      gl.shaderSource(s, text)
      gl.compileShader(s)
      gl.attachShader(id, s)
      return s
    })
    gl.linkProgram(id)
    const p = { id, name, shaders, at: null }
    this.programs.set(name, p)
    return p
  }
  look_program(i) {
    const look = LOOKS[i], trail = this.tabs[this.at]?.cursor
    return this.program(look.name + (trail ? '+' : ''), VERTEX, (trail ? PRELUDE.replace('\n', '\n#define TRAIL\n') : PRELUDE) + look.code)
  }
  ready(p) { return p.at || !this.parallel || this.gl.getProgramParameter(p.id, this.parallel.COMPLETION_STATUS_KHR) }
  use(p) {
    const gl = this.gl
    gl.useProgram(p.id)
    if (p.at) return p.at
    if (!gl.getProgramParameter(p.id, gl.LINK_STATUS)) throw new Error(`${p.name}: ${gl.getShaderInfoLog(p.shaders[1]) || gl.getProgramInfoLog(p.id)}`)
    p.at = {}
    for (let i = gl.getProgramParameter(p.id, gl.ACTIVE_UNIFORMS) - 1; i >= 0; i--) {
      const { name } = gl.getActiveUniform(p.id, i)
      p.at[name.replace('[0]', '')] = gl.getUniformLocation(p.id, name)
    }
    for (const name in UNITS) if (p.at[name]) gl.uniform1i(p.at[name], UNITS[name])
    return p.at
  }

  texture(filter) {
    const gl = this.gl, t = gl.createTexture()
    gl.activeTexture(gl.TEXTURE0 + 7)
    gl.bindTexture(gl.TEXTURE_2D, t)
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, filter)
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, filter === gl.NEAREST ? gl.NEAREST : gl.LINEAR)
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE)
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE)
    return t
  }
  /** A texture that a pass draws into. It keeps its content until the size changes. */
  target(name, w, h, format) {
    const gl = this.gl, old = this.targets[name]
    if (old && old.w === w && old.h === h) return old
    if (old) { gl.deleteTexture(old.texture); gl.deleteFramebuffer(old.frame) }
    const texture = this.texture(gl.LINEAR)
    gl.texStorage2D(gl.TEXTURE_2D, 1, this.float ? format : gl.RGBA8, w, h)
    const frame = gl.createFramebuffer()
    gl.bindFramebuffer(gl.FRAMEBUFFER, frame)
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0)
    gl.clearColor(0, 0, 0, 0)
    gl.clear(gl.COLOR_BUFFER_BIT)
    return this.targets[name] = { texture, frame, w, h }
  }
  bind(textures) {
    const gl = this.gl
    for (const name in UNITS) {
      gl.activeTexture(gl.TEXTURE0 + UNITS[name])
      gl.bindTexture(gl.TEXTURE_2D, textures[name] || this.blank)
    }
  }
  into(target) {
    const gl = this.gl
    gl.bindFramebuffer(gl.FRAMEBUFFER, target ? target.frame : null)
    gl.viewport(0, 0, target ? target.w : this.w, target ? target.h : this.h)
  }
  cover() { const gl = this.gl; gl.bindVertexArray(this.empty); gl.drawArrays(gl.TRIANGLES, 0, 3) }

  // ---- Layout ----

  /** Fit the grid into the canvas. The size of the font follows from the width. */
  size(cols, rows, scale = 1) {
    const box = this.canvas.getBoundingClientRect()
    this.scale = Math.min(devicePixelRatio || 1, 2) * scale
    const w = Math.max(200, Math.round(box.width * this.scale)), h = Math.max(200, Math.round(box.height * this.scale))
    const pad = cols > 70 ? 2 : 1.5
    const cw = Math.max(3, Math.min(Math.floor(w / (cols + pad * 2)), Math.floor(h / ((rows + 1) * 2.2 + 3))))
    if (this.canvas.width !== w || this.canvas.height !== h) { this.canvas.width = w; this.canvas.height = h }
    const ch = Math.round(cw * 2.2), bar_h = ch + Math.round(cw * 1.1)
    const pad_y = Math.max(cw, Math.floor((h - bar_h - rows * ch) / 2.6))
    Object.assign(this, { w, h, cw, ch, cols, rows, bar_h, bar_y: pad_y, x: Math.floor((w - cols * cw) / 2), y: pad_y + bar_h + Math.floor((h - pad_y * 2 - bar_h - rows * ch) / 2) })
    this.font = cw / 0.6
    this.new_atlas()
    this.signs_ready = false
    this.dirty = this.back_dirty = true
  }

  /** The place of a tab in the canvas, as parts of its size. */
  tab_box(i) {
    const most = Math.min(30, Math.max(5, Math.floor(this.cols / this.tabs.length)))
    const size = (k) => Math.min(4 + width(this.tabs[k].title), most)
    let x = 0
    for (let k = 0; k < i; k++) x += size(k)
    return { x, cells: size(i), left: (this.x + x * this.cw) / this.w, top: this.bar_y / this.h, width: size(i) * this.cw / this.w, height: this.bar_h / this.h }
  }

  /** The place for the panes, from the tabs to the lower edge, with the same margin as the tabs. */
  pane_area() {
    const y = this.bar_y + this.bar_h + Math.round(this.cw * 0.8)
    return [this.x, y, this.cols * this.cw, this.h - this.bar_y - y]
  }

  // ---- Characters ----

  new_atlas() {
    this.glyphs = new Map()
    this.atlas_x = this.atlas_y = 0
    this.scratch ||= document.createElement('canvas').getContext('2d', { willReadFrequently: true })
  }
  glyph(text, n, attr) {
    const style = attr & (BOLD | ITALIC), key = style + text
    const old = this.glyphs.get(key)
    if (old) return old
    const gl = this.gl, ctx = this.scratch, pad = 2, w = n * this.cw + pad * 2, h = this.ch + pad * 2
    if (this.atlas_x + w > ATLAS) { this.atlas_x = 0; this.atlas_y += h }
    if (this.atlas_y + h > LETTERS) { this.new_atlas(); this.full = true }
    if (ctx.canvas.width < w || ctx.canvas.height < h) { ctx.canvas.width = Math.max(w, this.cw * 8); ctx.canvas.height = h }
    ctx.clearRect(0, 0, w, h)
    ctx.fillStyle = '#fff'
    if (!sprite(ctx, text, pad, pad, n * this.cw, this.ch)) {
      ctx.font = `${style & ITALIC ? 'italic ' : ''}${style & BOLD ? 700 : 400} ${this.font}px "Kaiju Mono", "Kaiju Sans", monospace`
      ctx.textBaseline = 'alphabetic'
      // A wide character is one em wide, and its cells are 1.2 em wide.
      ctx.textAlign = n === 2 && cells(text) === 2 ? 'center' : 'left'
      ctx.fillText(text, ctx.textAlign === 'center' ? pad + this.cw : pad, pad + Math.round(this.font * 1.02))
    }
    const g = { u: this.atlas_x, v: this.atlas_y, w, h, pad, kind: COLORED.test(text) ? 2 : 1 }
    gl.activeTexture(gl.TEXTURE0 + 7)
    gl.bindTexture(gl.TEXTURE_2D, this.atlas)
    gl.texSubImage2D(gl.TEXTURE_2D, 0, g.u, g.v, w, h, gl.RGBA, gl.UNSIGNED_BYTE, ctx.getImageData(0, 0, w, h).data)
    this.atlas_x += w
    this.glyphs.set(key, g)
    return g
  }

  // ---- Rectangles ----

  begin(room = 9000) {
    if (!this.numbers || this.numbers.length < room * 8) {
      this.numbers = new Float32Array(room * 8)
      this.inks = new Uint32Array(this.numbers.buffer)
    }
    this.count = 0
  }
  quad(x, y, w, h, u, v, kind, ink) {
    const i = this.count * 8, f = this.numbers
    if (i >= f.length) return
    f[i] = x; f[i + 1] = y; f[i + 2] = w; f[i + 3] = h; f[i + 4] = u; f[i + 5] = v; f[i + 6] = kind
    this.inks[i + 7] = ink
    this.count++
  }
  box(x, y, w, h, c) { this.quad(x, y, w, h, 0, 0, 0, pack(c)) }
  letters(x, y, text, n, attr, c) {
    const g = this.glyph(text, n, attr)
    this.quad(x - g.pad, y - g.pad, g.w, g.h, g.u, g.v, g.kind, pack(c))
  }
  label(x, y, text, c, attr = 0, most = 99) {
    for (const ch of text) {
      const n = cells(ch)
      if ((most -= n) < 0) return
      if (ch !== ' ') this.letters(x, y, ch, n, attr, c)
      x += n * this.cw
    }
  }

  frame(x, y, w, h, line, c) {
    this.box(x, y, w, line, c); this.box(x, y + h - line, w, line, c)
    this.box(x, y + line, line, h - 2 * line, c); this.box(x + w - line, y + line, line, h - 2 * line, c)
  }

  /** Draw the text of a screen. */
  grid(s, left, top) {
    const { cw, ch } = this
    for (let y = 0; y < s.rows; y++) {
      const row = y * s.cols, py = top + y * ch
      for (let x = 0; x < s.cols;) {
        // One run has the same style from its start to its end.
        const style = s.look[row + x]
        let end = x + 1
        while (end < s.cols && s.look[row + end] === style) end++
        const [f, b, attr] = s.styles[style] || s.styles[0]
        let ink = color(f, FG), paper = color(b, BG)
        if (attr & INVERSE) [ink, paper] = [paper, ink]
        if (attr & DIM) ink = mix(ink, paper, 0.42)
        if (paper !== BG) this.box(left + x * cw, py, (end - x) * cw, ch, paper)
        if (attr & LINE) this.box(left + x * cw, py + Math.round(ch * 0.86), (end - x) * cw, Math.max(1, Math.round(cw / 9)), ink)
        const joined = new Map()
        const plain = s.text.slice(row + x, row + end).map((c) => c === '' ? '\0' : c.length > 1 ? '\x01' : c).join('')
        for (const m of plain.matchAll(LIGATURE)) joined.set(x + m.index, m[0])
        for (let k = x; k < end;) {
          const text = joined.get(k) || s.text[row + k], n = joined.has(k) ? text.length : text ? cells(text) : 1
          if (text && text !== ' ') this.letters(left + k * cw, py, text, n, attr, ink)
          k += n
        }
        x = end
      }
    }
  }

  /** Draw the panes of a tab. Each one has a screen, or a picture of large points. A single pane has no frame, as in the terminal. */
  split(s, line) {
    const gl = this.gl
    let at = 0
    s.panes.forEach((pane, i) => {
      if (s.panes.length > 1) this.frame(...pane.box, line, i === s.focus ? ACCENT : mix(BG, FG, 0.24))
      if (pane.screen) return this.grid(pane.screen, pane.left, pane.top)
      const { w, h, bytes } = pane.points
      gl.activeTexture(gl.TEXTURE0 + 7)
      gl.bindTexture(gl.TEXTURE_2D, this.atlas)
      gl.texSubImage2D(gl.TEXTURE_2D, 0, at, LETTERS, w, h, gl.RGBA, gl.UNSIGNED_BYTE, bytes)
      this.quad(pane.left, pane.top, w * pane.pw, h * pane.ph, at, LETTERS, 3, (0xff000000 | h << 8 | w) >>> 0)
      at += w
    })
    if (!s.toast) return
    // A short message at the lower right, such as the name of a new layout.
    const { cw, ch } = this, w = (width(s.toast) + 2) * cw, h = ch + cw, x = this.x + this.cols * cw - w + (cw >> 1), y = this.h - this.bar_y - h + (cw >> 1)
    this.box(x, y, w, h, BG)
    this.frame(x, y, w, h, line, ACCENT)
    this.label(x + cw, y + (cw >> 1), s.toast, FG)
  }

  build() {
    const { cw, ch, x: left, y: top } = this, s = this.tabs[this.at]
    this.begin()
    const line = Math.max(1, Math.round(this.scale * 1.5))
    this.tabs.forEach((tab, i) => {
      const b = this.tab_box(i), on = i === this.at, px = left + b.x * cw
      if (on) {
        this.box(px, this.bar_y, b.cells * cw, this.bar_h - line, mix(BG, FG, 0.07))
        this.box(px, this.bar_y + this.bar_h - line, b.cells * cw, line, ACCENT)
      }
      const y = this.bar_y + ((this.bar_h - line - ch) >> 1)
      this.label(px + cw, y, NUMBERS[i], on ? ACCENT : ANSI[8], BOLD)
      this.label(px + 3 * cw, y, tab.title, on ? FG : mix(BG, FG, 0.55), 0, b.cells - 4)
    })

    if (s.panes) this.split(s, line)
    else this.grid(s, left, top)

    if (s.cursor) {
      const px = left + Math.min(s.x, s.cols - 1) * cw, py = top + s.y * ch, now = [px, this.h - py - ch, cw, ch]
      if (now[0] !== this.cursor[0] || now[1] !== this.cursor[1]) {
        this.cursor_before = this.cursor[2] ? this.cursor : now
        this.cursor = now
        this.cursor_moved = this.time
      }
      if (this.focus) {
        this.box(px, py, cw, ch, CURSOR)
        const under = s.text[s.y * s.cols + s.x]
        if (under && under !== ' ') this.letters(px, py, under, cells(under), 0, BG)
      } else {
        const t = Math.max(1, ch >> 4)
        this.box(px, py, cw, t, CURSOR); this.box(px, py + ch - t, cw, t, CURSOR)
        this.box(px, py, t, ch, CURSOR); this.box(px + cw - t, py, t, ch, CURSOR)
      }
    } else this.cursor = [0, 0, 0, 0]
  }

  /** Send the rectangles to the graphics card and draw them. */
  send(target) {
    const gl = this.gl
    this.into(target)
    gl.clearColor(0, 0, 0, 0)
    gl.clear(gl.COLOR_BUFFER_BIT)
    gl.enable(gl.BLEND)
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA)
    const at = this.use(this.quads)
    this.bind({ iAtlas: this.atlas })
    gl.uniform2f(at.iResolution, target.w, target.h)
    gl.bindVertexArray(this.array)
    gl.bindBuffer(gl.ARRAY_BUFFER, this.buffer)
    gl.bufferData(gl.ARRAY_BUFFER, this.numbers.subarray(0, this.count * 8), gl.DYNAMIC_DRAW)
    gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, this.count)
    gl.disable(gl.BLEND)
  }

  /** The 64 signs of the digital rain. */
  draw_signs() {
    const gl = this.gl, size = this.ch + 2, marks = '012345789:<>*+="|Z'
    this.begin()
    for (let i = 0; i < 64; i++) {
      const sign = i < 46 ? String.fromCharCode(0xff71 + i % 43) : marks[i - 46]
      this.letters((i % 8) * size + ((size - this.cw) >> 1), (i >> 3) * size + 1, sign, 1, 0, 0xffffff)
    }
    this.signs = this.target('signs', size * 8, size * 8, gl.RGBA8)
    this.send(this.signs)
    this.signs_ready = true
  }

  /** Use a picture as the background, or null. */
  set_picture(image) {
    const gl = this.gl
    this.image = image
    if (this.picture) gl.deleteTexture(this.picture)
    this.picture = null
    if (image) {
      this.picture = this.texture(gl.LINEAR_MIPMAP_LINEAR)
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, image)
      gl.generateMipmap(gl.TEXTURE_2D)
    }
    this.back_dirty = true
  }

  // ---- Passes ----

  /** Draw one frame. `delta` is the time since the last frame. */
  draw(delta) {
    if (this.lost) return
    const gl = this.gl, look = LOOKS[this.look], { w, h } = this, unit = this.ch / 16
    const front = this.target('front', w, h, gl.RGBA8)
    const half = gl.RGBA16F, single = gl.R16F
    if (look.glyphs && !this.signs_ready) this.draw_signs()
    if (this.dirty) {
      this.full = false
      this.build()
      if (this.full) this.build()     // A full atlas starts again from the beginning.
      this.send(front)
    }
    const back = this.target('back', w, h, gl.RGBA8)
    if (this.back_dirty) {
      this.into(back)
      const at = this.use(this.programs.get('BACK'))
      this.bind({ iBack: this.picture })
      gl.uniform2f(at.iResolution, w, h)
      gl.uniform3fv(at.iBackgroundColor, part(BG))
      gl.uniform1f(at.iOpacity, this.opacity)
      gl.uniform4f(at.iPower, this.dim, 0, this.picture ? this.image.naturalWidth : 0, this.picture ? this.image.naturalHeight : 0)
      this.cover()
    }
    if ((this.dirty || this.lit !== this.look) && (look.glow || look.wide)) {
      const glow = this.target('glow', w + 1 >> 1, h + 1 >> 1, half)
      this.into(glow)
      let at = this.use(this.programs.get('GLOW'))
      this.bind({ iFront: front.texture })
      gl.uniform2f(at.iResolution, w, h)
      gl.uniform1f(at.iUnit, unit)
      gl.uniform3fv(at.iBackgroundColor, part(BG))
      this.cover()
      if (look.wide) {
        const ww = Math.max(1, w >> 3), wh = Math.max(1, h >> 3), step = Math.max(unit / 2, 0.5) * 1.15
        const first = this.target('wide_half', ww, wh, half), wide = this.target('wide', ww, wh, half)
        at = this.use(this.programs.get('BLUR'))
        gl.uniform2f(at.iResolution, ww, wh)
        for (const [to, from, x, y] of [[first, glow, step, 0], [wide, first, 0, step]]) {
          this.into(to)
          this.bind({ iGlow: from.texture })
          gl.uniform4f(at.iCursor, x, y, 0, 0)
          this.cover()
        }
      }
    }
    if (look.fade) {
      const old = this.target('fade', w, h, single), next = this.target('fade_next', w, h, single)
      this.into(next)
      const at = this.use(this.programs.get('FADE'))
      this.bind({ iFront: front.texture, iFade: old.texture })
      gl.uniform2f(at.iResolution, w, h)
      gl.uniform1f(at.iOpen, delta)
      gl.uniform3fv(at.iBackgroundColor, part(BG))
      this.cover()
      this.targets.fade = next
      this.targets.fade_next = old
    }
    this.dirty = this.back_dirty = false
    this.lit = this.look

    this.into(null)
    const k = (look.tube ? 0.43 : 1) * this.opacity, bg = part(BG)
    gl.clearColor(bg[0] * k, bg[1] * k, bg[2] * k, this.opacity)
    gl.clear(gl.COLOR_BUFFER_BIT)
    const at = this.use(this.look_program(this.look)), t = this.targets
    this.bind({ iFront: front.texture, iBack: back.texture, iGlow: t.glow?.texture, iWide: t.wide?.texture, iFade: t.fade?.texture, iGlyphs: t.signs?.texture })
    gl.uniform2f(at.iResolution, w, h)
    gl.uniform2f(at.iOrigin, 0, 0)
    gl.uniform1f(at.iTime, this.time)
    gl.uniform1f(at.iOpen, this.time - this.opened)
    gl.uniform1f(at.iFocus, 1)
    gl.uniform1f(at.iUnit, unit)
    gl.uniform4fv(at.iCursor, this.cursor)
    gl.uniform4fv(at.iCursorBefore, this.cursor_before)
    gl.uniform1f(at.iCursorAge, this.time - this.cursor_moved)
    gl.uniform3fv(at.iCursorColor, part(CURSOR))
    gl.uniform3fv(at.iBackgroundColor, bg)
    gl.uniform3fv(at.iForegroundColor, part(FG))
    gl.uniform3fv(at.iAccent, part(ACCENT))
    if (at.iPalette) gl.uniform3fv(at.iPalette, PALETTE)
    gl.uniform1f(at.iOpacity, this.opacity)
    gl.uniform4fv(at.iPower, this.power)
    this.cover()
  }
}
