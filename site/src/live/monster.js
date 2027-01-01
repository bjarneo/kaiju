// The monster of the icon, drawn with letters. Each pixel of the icon is 4 letters wide and 3 letters high, and light falls through the letters.
// The shader `monster` in src/shaders.blood draws the same picture in the terminal.
const ROWS = [
  '................',
  '..#..........#..',
  '..##........##..',
  '..###.#..#.###..',
  '.##############.',
  '.##############.',
  '.##..####..####.',
  '.###..###..####.',
  '.####..##..####.',
  '.###..###..####.',
  '.##..####..####.',
  '.##############.',
  '.##############.',
  '.###.##..##.###.',
  '.##...#..#...##.',
  '................',
]
const WORD = 'omarchy', COLS = 64, LINES = 48
const FONT = '"IBM Plex Mono", ui-monospace, monospace'
const BODY = '#2a0709'
// From the darkest letter to the head of the light.
const SHADES = ['#5c1517', '#7a1a1c', '#9c2022', '#bd282a', '#dd3134', '#ff3b3f', '#ff6f69', '#ffe3dd']

const random = (a, b) => { const v = Math.sin(a * 127.1 + b * 311.7) * 43758.5453; return v - Math.floor(v) }

/** Draw the monster in a canvas. A click on `button` stops it, and the next click starts it again. */
export function monster(canvas, button) {
  const g = canvas.getContext('2d'), still = matchMedia('(prefers-reduced-motion: reduce)')
  let side = 0, sheet = null, frame = 0, last = 0, time = 2, seen = true, paused = false

  /** Make one picture with each letter in each shade, because text is slow to draw. */
  function resize() {
    side = Math.round(canvas.clientWidth * Math.min(2, devicePixelRatio || 1))
    if (!side) return
    canvas.width = canvas.height = side
    const w = Math.ceil(side / COLS) + 4, h = Math.ceil(side / LINES) + 4
    sheet = Object.assign(document.createElement('canvas'), { width: w * WORD.length, height: h * SHADES.length })
    const s = sheet.getContext('2d')
    s.textAlign = 'center'
    s.font = `700 ${side / LINES * 1.06}px ${FONT}`
    SHADES.forEach((shade, y) => {
      s.fillStyle = shade;
      [...WORD].forEach((letter, x) => s.fillText(letter, (x + 0.5) * w, y * h + h * 0.74))
    })
    draw()
  }

  function draw() {
    if (!sheet) return
    const w = Math.ceil(side / COLS) + 4, h = Math.ceil(side / LINES) + 4, blink = time % 6.5 > 6.3
    const edge = (n) => Math.round(n * side / 16)
    g.clearRect(0, 0, side, side)
    g.fillStyle = BODY
    ROWS.forEach((row, y) => [...row].forEach((pixel, x) => { if (pixel === '#') g.fillRect(edge(x), edge(y), edge(x + 1) - edge(x), edge(y + 1) - edge(y)) }))
    for (let x = 0; x < COLS; x++) {
      const a = random(x, 3), b = random(x * 1.7, 9), long = 16 + 22 * b, head = (time * (5 + 7 * b) + a * 90) % (LINES + long + 20 * a)
      for (let y = 0; y < LINES; y++) {
        const px = x >> 2, py = Math.floor(y / 3), eyes = px > 2 && px < 13 && py > 5 && py < 11
        if (ROWS[py][px] !== '#' && !(blink && eyes && y !== 25)) continue
        const behind = head - y, lit = behind < 0 || behind > long ? 0 : 1 - behind / long
        const shade = behind >= 0 && behind < 1 ? 7 : behind >= 1 && behind < 2.2 ? 6 : Math.min(5, Math.round(2.2 + 2.9 * lit + 0.6 * random(x, y)))
        g.drawImage(sheet, (x + y * 2) % 7 * w, shade * h, w, h, x * side / COLS - 2, y * side / LINES - 2, w, h)
      }
    }
  }

  function step(now) {
    frame = requestAnimationFrame(step)
    const past = (now - last) / 1000
    if (past < 0.048) return
    last = now
    time += Math.min(past, 0.1)
    draw()
  }
  function run() {
    cancelAnimationFrame(frame)
    const moving = seen && !paused && !still.matches
    button.disabled = still.matches
    button.setAttribute('aria-pressed', paused)
    if (moving) frame = requestAnimationFrame(step); else draw()
  }

  button.addEventListener('click', () => { paused = !paused; run() })
  still.addEventListener('change', run)
  new ResizeObserver(resize).observe(canvas)
  new IntersectionObserver(([e]) => { seen = e.isIntersecting; run() }).observe(canvas)
  document.fonts.load(`700 16px ${FONT}`, WORD).then(resize, () => {})
}
