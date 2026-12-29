// The page: the tabs, the panes, the recorded screens, the shell, and the controls beside the window.
import { VERSION, HELP, LOOKS } from './shaders.js'
import { Terminal, Screen, cells } from './terminal.js'
import { LAYOUTS, PROGRAMS, tree, divide, split, remove, move_gap, even_gap, make_pane, draw_pane, load_king } from './panes.js'

const $ = (q) => document.querySelector(q)
const $$ = (q) => [...document.querySelectorAll(q)]
const still = matchMedia('(prefers-reduced-motion: reduce)')
const NONE = LOOKS.length - 1
const TOUR = 6.8                       // seconds for each shader, the length of one recording
const PICTURES = { none: 'No picture', film: 'The city at night', abyss: 'Under the sea', pixel: 'Small pixels' }

const live = $('.live'), canvas = $('#screen'), keys = $('#keys'), log = $('#log'), note = $('#note'), play = $('#play')
let term, playing = !still.matches, touring = !still.matches, awake = false
let clock = 0, before = 0, last = -1, opened_look = 0, visible = false, slow = 0, quality = 1
const reels = new Map()
let reel = null, reel_frame = 0, reel_time = 0

// ---- Recorded screens ----

const size = () => term.cols > 70 ? 'wide' : 'narrow'
function fetch_reel(name) {
  const path = `reel/${size()}-${name}.json`
  if (!reels.has(path)) reels.set(path, fetch(path).then((r) => r.ok ? r.json() : Promise.reject(new Error(path))).catch((e) => { reels.delete(path); throw e }))
  return reels.get(path)
}

/** Show the recording of cliamp that belongs to the shader. */
async function load_reel(name) {
  const data = await fetch_reel(name === 'none' ? 'kaiju' : name)
  const screen = player.screen
  if (data.cols !== screen.cols || data === reel) return
  reel = data
  // Without animation, show a frame in the middle, because the first one has little music.
  start_reel(playing ? 0 : 40)
}
function start_reel(to = 0) {
  const screen = player.screen
  screen.clear()
  screen.styles = [[-1, -1, 0], ...reel.styles]
  for (let i = 0; i <= to; i++) screen.apply(reel.frames[i])
  reel_frame = to
  reel_time = clock
  if (on(player)) term.dirty = true
}
function step_reel() {
  if (!reel || clock - reel_time < 1 / reel.fps) return
  reel_time = Math.max(reel_time + 1 / reel.fps, clock - 0.1)
  if (++reel_frame >= reel.frames.length) return start_reel()
  player.screen.apply(reel.frames[reel_frame])
  term.dirty = true
}

// ---- Tabs ----

const desk = { title: 'panes', screen: { title: 'panes', panes: [], focus: 0, toast: '' } }
const player = { title: 'cliamp' }, editor = { title: 'nvim' }, shell = { title: 'shell' }
const programs = [desk, player, editor, shell]
const on = (program) => programs[term.at] === program

async function open_screens() {
  const small = canvas.clientWidth < 620
  const [cols, rows] = small ? [56, 32] : [100, 26]
  if (term.cols !== cols) {
    for (const p of [player, editor, shell]) p.screen = Object.assign(new Screen(cols, rows), { title: p.title })
    term.tabs = programs.map((p) => p.screen)
    term.cols = cols
    reel = null
    shell.screen.cursor = true
    start_shell()
    if (on(player)) load_reel(LOOKS[wanted].name).catch(() => {})
    fetch_reel('nvim').then((data) => {
      if (data.cols !== editor.screen.cols) return
      editor.screen.styles = [[-1, -1, 0], ...data.styles]
      editor.screen.apply(data.frames[0])
      if (on(editor)) term.dirty = true
      draw_panes()
    }).catch(() => {})
  }
  term.size(cols, rows, quality)
  arrange()
  $$('.tab').forEach((tab, i) => {
    const b = term.tab_box(i)
    tab.style.cssText = `left:${b.left * 100}%;top:${b.top * 100}%;width:${b.width * 100}%;height:${b.height * 100}%`
  })
}

function go(i, focus) {
  term.at = i
  term.cursor = [0, 0, 0, 0]
  term.dirty = true
  $$('.tab').forEach((tab, k) => { tab.setAttribute('aria-selected', k === i); tab.tabIndex = k === i ? 0 : -1 })
  keys.disabled = !on(shell)
  live.dataset.tab = programs[i].title
  canvas.style.cursor = ''
  if (on(player)) load_reel(LOOKS[wanted].name).catch(() => {})
  if (on(shell) && focus) keys.focus({ preventScroll: true })
}

// ---- Panes ----

let plan = LAYOUTS[1], last_id = 1, open = [{ id: 1, name: PROGRAMS[0] }], parts = tree(plan, open)
let gaps = [], grip = null, drawn = -1, toast_until = 0

const most = () => term.cols > 70 ? PROGRAMS.length : 6
const pane_gap = () => Math.round(term.cw * 0.8)

/** Give each pane its place. The pictures start again with the new sizes. */
function arrange() {
  const found = divide(parts, term.pane_area(), pane_gap())
  gaps = found.gaps
  desk.screen.panes = open.map((pane) => make_pane(pane.name, found.boxes.get(pane), term.cw, term.ch))
  for (const button of $$('[data-split]')) button.disabled = open.length >= most()
  $('#close').disabled = open.length < 2
  draw_panes()
}
function draw_panes() {
  drawn = clock
  for (const pane of desk.screen.panes) draw_pane(pane, term.time + 4.3, editor.screen)
  if (on(desk)) term.dirty = true
}

/** Use a layout for the panes. The terminal shows its name for a moment. */
function use_layout(layout) {
  plan = layout
  parts = tree(plan, open)
  $(`input[name=layout][value=${plan.name}]`).checked = true
  desk.screen.toast = plan.name
  toast_until = clock + 1
  arrange()
}
/** Open a pane at the right or below. Without a side, it takes the next place of the layout. */
function open_pane(side) {
  const name = PROGRAMS.find((p) => !open.some((pane) => pane.name === p)), at = desk.screen.focus
  if (!name || open.length >= most()) return null
  const pane = { id: ++last_id, name }
  if (side || !plan) {
    split(parts, open[at], pane, side ? side === 'down' : desk.screen.panes[at].box[2] < desk.screen.panes[at].box[3])
    open.splice(at + 1, 0, pane)
    plan = null
    for (const input of $$('input[name=layout]')) input.checked = false
  } else {
    open.push(pane)
    parts = tree(plan, open)
  }
  desk.screen.focus = open.indexOf(pane)
  arrange()
  return pane.id
}
function close_pane(at = desk.screen.focus) {
  if (open.length < 2) return null
  const [pane] = open.splice(at, 1)
  if (plan) parts = tree(plan, open); else remove(parts, pane)
  desk.screen.focus = Math.max(0, desk.screen.focus - (at <= desk.screen.focus ? 1 : 0))
  arrange()
  return pane.id
}

/** A person changes the panes: stop the tour and show them. */
function by_hand(change) {
  stop_tour()
  if (!on(desk)) go(0)
  const result = change()
  note.textContent = plan ? plan.note + '.' : 'Your own split, without a layout.'
  log.textContent = `${open.length} panes. ${note.textContent}`
  return result
}

/** The place of the pointer in the pixels of the terminal, and the gap or the pane there. */
function under(e) {
  const r = canvas.getBoundingClientRect(), x = (e.clientX - r.left) / r.width * term.w, y = (e.clientY - r.top) / r.height * term.h
  const inside = ({ box: [left, top, w, h] }, more = 0) => x >= left - more && x < left + w + more && y >= top - more && y < top + h + more
  return { x, y, gap: gaps.find((gap) => inside(gap, 3 * term.scale)), pane: desk.screen.panes.findIndex((pane) => inside(pane)) }
}
/** Move a gap to the pointer. */
function pull({ x, y }, free) {
  move_gap(grip, grip.part.down ? y : x, pane_gap(), free)
  arrange()
}

// ---- Shaders ----

let wanted = NONE
function show(i) {
  wanted = i
  const look = LOOKS[i]
  term.look_program(i)
  $(`input[name=look][value=${look.name}]`).checked = true
  note.textContent = look.note + '.'
  if (on(player)) load_reel(look.name).catch(() => {})
}
function switch_look() {
  if (wanted === term.look || !term.ready(term.look_program(wanted))) return
  term.look = wanted
  term.opened = playing ? term.time : term.time - 10
  opened_look = clock
  term.dirty = true
}

// ---- The tour ----

// The panes and the music player come in turn. While the panes are on the screen, the terminal opens panes and changes the layout:
// the seconds, the side of a new pane or the name of a layout, and the number of panes.
const MOVES = [
  [[1.7, 'right'], [2.3, 'down'], [2.9, 'right'], [3.9, 'grid', 6], [5.4, 'focus', 6]],
  [[0.8, 'stacked', 5], [2.8, 'main-right', 4], [4.8, 'grid', 9]],
  [[0.8, 'golden', 4], [2.8, 'thirds', 6], [4.8, 'main', 5]],
]
let moves = [...MOVES[0]], turn = 0

function stop_tour() { touring = false }
/** The tour also shows the glass: the hologram is transparent, and the rain falls in front of a city. */
function tour_to(i) {
  const { name } = LOOKS[i]
  set_opacity(name === 'hologram' ? 0.6 : 1)
  set_picture(name === 'rain' ? 'film' : 'none').catch(() => {})
  if (i % 2) go(1); else { go(0); moves = [...MOVES[++turn % MOVES.length]]; fetch_reel(LOOKS[i + 1].name).catch(() => {}) }
  show(i)
}
function step_tour() {
  const t = clock - opened_look
  if (t > TOUR) { if (wanted === term.look) tour_to((term.look + 1) % NONE); return }
  if (!on(desk) || !moves.length || t < moves[0][0]) return
  const [, what, count] = moves.shift()
  if (!count) return open_pane(what)
  use_count(count)
  use_layout(LAYOUTS.find((l) => l.name === what))
}
/** Open or close panes until there are `n`. A small window shows 4 at most. */
function use_count(n) {
  if (term.cols < 70) n = Math.min(n, 4)
  while (open.length > n) open.pop()
  for (const name of PROGRAMS) if (open.length < n && !open.some((pane) => pane.name === name)) open.push({ id: ++last_id, name })
  desk.screen.focus = Math.min(desk.screen.focus, n - 1)
}
function set_playing(on) {
  playing = on
  touring = on
  play.textContent = on ? 'Pause' : 'Play'
  opened_look = clock
}

function set_opacity(v) {
  term.opacity = Math.min(1, Math.max(0, v))
  $('#opacity').value = term.opacity
  $('#opacity-value').textContent = String(+term.opacity.toFixed(2))
  term.back_dirty = true
}

let picture = 'none'
async function set_picture(name) {
  if (name === picture) return
  picture = name
  $(`input[name=picture][value=${name}]`).checked = true
  if (name === 'none') return term.set_picture(null)
  const image = new Image()
  image.src = `media/bg-${name}.webp`
  await image.decode()
  if (picture === name) term.set_picture(image)
}

// ---- The shell ----

const E = '\x1b['
let prompt_row = 0, history = [], past = 0
const say = (text) => { shell.screen.write(text + '\n'); log.textContent = text.replace(/\x1b\[[\d;]*m/g, '') }

function start_shell() {
  shell.screen.clear()
  shell.screen.write(`This shell knows the real commands of Kaiju.\nType ${E}1mhelp${E}0m, or try ${E}1mkaiju ctl layout grid${E}0m.\n\n`)
  prompt()
}
function prompt() {
  const s = shell.screen
  s.write(`${E}31;1m❯${E}0m `)
  prompt_row = s.y
  s.lifted = 0
  keys.value = ''
  term.dirty = true
}
/** Draw the line that the person writes. The input element holds the text, so all of its keys work. */
function draw_line() {
  const s = shell.screen, text = keys.value
  s.lifted = 0
  s.x = 2; s.y = prompt_row; s.style = 0
  for (let i = prompt_row * s.cols + 2; i < s.cols * s.rows; i++) { s.text[i] = ' '; s.look[i] = 0 }
  s.write(text)
  prompt_row -= s.lifted
  // Move the cursor back to its place in the text.
  let at = 2 + [...text.slice(0, keys.selectionStart ?? text.length)].reduce((n, ch) => n + cells(ch), 0)
  s.y = Math.min(prompt_row + Math.floor(at / s.cols), s.rows - 1)
  s.x = at % s.cols
  term.dirty = true
}

const table = (rows, now) => {
  const wide = Math.max(...rows.map(([name]) => name.length))
  return rows.map(([name, text]) => (name === now ? `${E}31m*${E}0m ` : '  ') + name.padEnd(wide + 2) + `${E}2m${text}${E}0m`).join('\n')
}

function kaiju(args) {
  const [verb, what = 'list', value] = args
  if (!verb) return 'You are in it. Run `kaiju --help` to see the commands.'
  if (verb === '--help' || verb === '-h') return HELP.trimEnd()
  if (verb === '--version' || verb === '-v') return `kaiju ${VERSION}`
  if (verb === 'shader') {
    const names = LOOKS.map((l) => l.name), at = names.indexOf(LOOKS[wanted].name), n = names.length
    if (what === 'list') return table(LOOKS.map((l) => [l.name, l.note]), names[at])
    const to = what === 'next' ? (at + 1) % n : what === 'previous' ? (at + n - 1) % n : names.indexOf(what)
    if (to < 0) return `kaiju: There is no shader \`${what}\`. Run \`kaiju shader list\``
    stop_tour()
    show(to)
    return `shader = ${names[to]}`
  }
  if (verb === 'background') {
    const names = Object.keys(PICTURES)
    if (what === 'list') return table(Object.entries(PICTURES), picture)
    const to = what === 'next' ? names[(names.indexOf(picture) + 1) % names.length] : what
    if (!PICTURES[to]) return `kaiju: There is no file \`${what}\``
    set_picture(to).catch(() => {})
    return `background-image = ${to}`
  }
  if (verb === 'opacity') {
    if (what === 'list') return String(term.opacity)
    if (!(Number(what) >= 0 && Number(what) <= 1)) return `kaiju: \`opacity = ${what}\` is not valid`
    set_opacity(Number(what))
    return `opacity = ${what}`
  }
  if (verb === 'set') {
    if (value === undefined) return 'kaiju: Give a key and a value, such as `kaiju set shader-curve 2`'
    if (what === 'shader' || what === 'opacity') return kaiju([what, value])
    const at = ['shader-glow', 'shader-curve', 'shader-lines', 'shader-noise'].indexOf(what)
    if (at < 0 || !(Number(value) >= 0 && Number(value) <= 3)) return `kaiju: \`${what} = ${value}\` is not valid`
    term.power[at] = Number(value)
    return `${what} = ${value}`
  }
  if (verb === 'ctl') return ctl(args.slice(1))
  return `kaiju: There is no command \`${verb}\`. Run \`kaiju --help\``
}

/** `kaiju ctl`: the panes of the first tab, and the look of the window. */
function ctl([verb, ...rest]) {
  const flag = (name) => rest.find((arg) => arg.startsWith(`--${name}=`))?.slice(name.length + 3), what = rest.find((arg) => !arg.startsWith('--'))
  const at = flag('pane') === undefined ? desk.screen.focus : open.findIndex((pane) => String(pane.id) === flag('pane'))
  if (at < 0) return `kaiju ctl: There is no pane ${flag('pane')}`
  if (!verb || verb === '--help') return 'This page knows these commands of `kaiju ctl`:\n' + table([['ls', 'List the panes'], ['split right', 'Open a pane at the right'], ['split down', 'Open a pane below'], ['split', 'Use the next place of the layout'], ['close --pane=2', 'Close a pane'], ['layout grid', `Use one of ${LAYOUTS.length} layouts`], ['shader, background, opacity', 'Change the look of this window']])
  if (verb === 'ls') return [`* tab 1 (${plan?.name || 'none'})  panes`, ...open.map(({ id, name }, i) => `    ${i === desk.screen.focus ? '*' : ' '} pane ${id}  ${desk.screen.panes[i].cols}x${desk.screen.panes[i].rows}  ${name}`)].join('\n')
  if (verb === 'layout') {
    const names = LAYOUTS.map((l) => l.name), n = names.length, now = names.indexOf(plan?.name)
    const to = what === 'next' ? (now + 1) % n : what === 'previous' ? (Math.max(now, 0) + n - 1) % n : names.indexOf(what)
    if (to < 0) return `kaiju ctl: There is no layout \`${what || ''}\``
    by_hand(() => use_layout(LAYOUTS[to]))
    return names[to]
  }
  if (verb === 'split') {
    const side = flag('direction') || what
    if (side && !['right', 'down', 'auto'].includes(side)) return 'kaiju ctl: `--direction` must be right, down, or auto'
    return by_hand(() => { desk.screen.focus = at; return open_pane(side === 'auto' ? undefined : side) }) ?? 'kaiju ctl: There is no room for one more pane'
  }
  if (verb === 'close') return by_hand(() => close_pane(at)) ?? 'kaiju ctl: This page keeps the last pane open'
  if (['shader', 'background', 'opacity'].includes(verb)) return kaiju([verb, what]).replace(/^kaiju:/, 'kaiju ctl:').replace(/^[\w-]+ = /, '')
  return `kaiju ctl: There is no command \`${verb}\`. Run \`kaiju ctl --help\``
}

const COMMANDS = {
  help: () => table([['kaiju shader NAME', 'Change the shader'], ['kaiju ctl layout NAME', 'Arrange the panes'], ['kaiju ctl split right', 'Open a pane'], ['kaiju background next', 'Put a picture behind the text'], ['kaiju opacity 0.5', 'Look through the window'], ['kaiju set shader-curve 3', 'Bend the glass more'], ['kaiju --help', 'Show the real command line'], ['colors', 'Show the 16 colors'], ['unicode', 'Show signs, scripts and emoji'], ['panes, cliamp, nvim', 'Go to the other tabs'], ['clear', 'Remove all text']]),
  colors: () => [0, 8].map((from) => Array.from({ length: 8 }, (_, i) => `${E}${from ? 100 + i : 40 + i}m      `).join('') + `${E}0m`).join('\n') + '\n' + Array.from({ length: 48 }, (_, i) => `${E}48;5;${17 + i * 4 % 216}m `).join('') + `${E}0m`,
  unicode: () => `日本語 한국어 ｶｲｼﾞｭｳ  ${E}1mbold${E}0m ${E}3mitalic${E}0m ${E}4mline${E}0m ${E}7minverse${E}0m\n=> -> != >= :: && ||  ▁▂▃▄▅▆▇█  ⣀⣤⣶⣿⣶⣤⣀  🦖 🌊 🔥`,
  panes: () => { go(0) },
  cliamp: () => { go(1) },
  nvim: () => { go(2) },
  clear: () => { shell.screen.clear() },
  exit: () => { go(0) },
}

function run(line) {
  const s = shell.screen
  keys.setSelectionRange(line.length, line.length)
  draw_line()
  s.write('\n')
  const words = line.trim().split(/\s+/)
  if (words[0]) {
    history.push(line)
    const command = words[0] === 'kaiju' ? () => kaiju(words.slice(1)) : Object.hasOwn(COMMANDS, words[0]) && COMMANDS[words[0]]
    const out = command ? command() : `There is no command \`${words[0]}\`. Type \`help\``
    if (out) say(String(out))
  }
  past = history.length
  prompt()
}

// ---- The loop ----

function frame(now) {
  requestAnimationFrame(frame)
  const delta = Math.min(0.1, (now - before) / 1000)
  before = now
  if (!visible || document.hidden || term.lost) return
  clock += delta
  if (playing) { term.time += delta; if (on(player)) step_reel(); else if (on(desk) && clock - drawn >= 1 / 30 - 0.004) draw_panes() }
  else if (on(shell)) term.time += delta     // The cursor needs the time.
  if (awake && touring) step_tour()
  if (desk.screen.toast && clock > toast_until) { desk.screen.toast = ''; if (on(desk)) term.dirty = true }
  switch_look()

  const look = LOOKS[term.look], moving = playing && (term.time - term.opened < 1.6 || (look.fps && clock - last >= 1 / look.fps - 0.004))
  const trail = on(shell) && term.time - term.cursor_moved < 0.25
  if (!term.dirty && !term.back_dirty && !moving && !trail) return
  term.draw(clock - last)
  last = clock

  // Use fewer pixels when the computer is too slow.
  slow = delta > 0.045 ? slow + 1 : Math.max(0, slow - 0.25)
  if (slow > 24 && quality > 0.5) { quality *= 0.7; slow = 0; open_screens() }
}

/** The window opens without a shader. The tube starts when the window is on the screen, as in the film. */
function wake() {
  if (awake) return
  awake = true
  opened_look = clock
  if (wanted === NONE) show(0)
}

async function main() {
  $('#version').textContent = VERSION
  term = new Terminal(canvas)
  const fonts = [400, 700].flatMap((w) => [document.fonts.load(`${w} 16px "Kaiju Mono"`), document.fonts.load(`${w} 16px "Kaiju Sans"`, '一ｱ')])
  await Promise.race([Promise.all(fonts), new Promise((done) => setTimeout(done, 2500))])
  term.look_program(NONE); term.look_program(0)
  await open_screens()
  if (still.matches) { awake = true; show(0); use_count(6); use_layout(LAYOUTS.at(-1)); desk.screen.toast = '' }
  go(0)
  set_playing(playing)
  load_king().then(draw_panes).catch(() => {})

  new ResizeObserver(() => { open_screens() }).observe(canvas)
  new IntersectionObserver(([e]) => { visible = e.isIntersecting }, { rootMargin: '60px' }).observe(canvas)
  new IntersectionObserver(([e]) => { if (e.isIntersecting) wake() }, { threshold: 0.45 }).observe(canvas)
  requestAnimationFrame((now) => { before = now; frame(now); live.classList.add('on') })
  // Make the other shaders while the page has nothing to do.
  let next = 1
  const idle = window.requestIdleCallback || ((f) => setTimeout(f, 200))
  const more = () => { if (next < NONE) { term.look_program(next++); idle(more) } }
  setTimeout(() => idle(more), 1200)
}

// ---- Events ----

$$('input[name=look]').forEach((input) => input.addEventListener('change', () => { wake(); stop_tour(); show(LOOKS.findIndex((l) => l.name === input.value)) }))
// A second click on the same layout puts moved gaps back, and it sends no `change` event.
$$('input[name=layout]').forEach((input) => input.addEventListener('click', () => by_hand(() => use_layout(LAYOUTS.find((l) => l.name === input.value)))))
$$('[data-split]').forEach((button) => button.addEventListener('click', () => by_hand(() => open_pane(button.dataset.split))))
$('#close').addEventListener('click', () => by_hand(() => close_pane()))
$$('input[name=picture]').forEach((input) => input.addEventListener('change', () => { stop_tour(); set_picture(input.value).catch(() => {}) }))
$('#opacity').addEventListener('input', (e) => { stop_tour(); set_opacity(Number(e.target.value)) })
play.addEventListener('click', () => { set_playing(!playing) })
const tabs = $$('.tab')
tabs.forEach((tab, i) => {
  // On a phone, a tap on the text opens the keyboard. The tab does not, because the keyboard covers the window.
  tab.addEventListener('click', (e) => { stop_tour(); go(i, e.pointerType !== 'touch') })
  tab.addEventListener('keydown', (e) => {
    const n = tabs.length, to = { ArrowRight: (i + 1) % n, ArrowLeft: (i + n - 1) % n, Home: 0, End: n - 1 }[e.key]
    if (to === undefined) return
    e.preventDefault()
    stop_tour()
    go(to)
    tabs[to].focus()
  })
})
canvas.addEventListener('click', (e) => {
  if (on(shell)) keys.focus({ preventScroll: true })
  const { pane, gap } = on(desk) ? under(e) : {}
  if (pane >= 0 && !gap) { stop_tour(); desk.screen.focus = pane; term.dirty = true }
})
// A mouse moves the gap between two panes. A finger on the window moves the page.
canvas.addEventListener('pointerdown', (e) => {
  if (!on(desk) || e.pointerType === 'touch' || e.button || !(grip = under(e).gap)) return
  e.preventDefault()
  stop_tour()
  canvas.setPointerCapture(e.pointerId)
})
canvas.addEventListener('pointermove', (e) => {
  if (!on(desk) || e.pointerType === 'touch') return
  const at = under(e), gap = grip || at.gap
  canvas.style.cursor = gap ? gap.part.down ? 'row-resize' : 'col-resize' : ''
  if (grip) pull(at, e.shiftKey)
})
for (const kind of ['pointerup', 'pointercancel']) canvas.addEventListener(kind, () => { grip = null })
canvas.addEventListener('dblclick', (e) => { const { gap } = on(desk) ? under(e) : {}; if (gap) { even_gap(gap); arrange() } })
for (const kind of ['focus', 'blur']) keys.addEventListener(kind, () => { term.focus = kind === 'focus' ? 1 : 0; term.dirty = true })
keys.addEventListener('focus', stop_tour)
keys.addEventListener('input', draw_line)
document.addEventListener('selectionchange', () => { if (document.activeElement === keys) draw_line() })
keys.addEventListener('keydown', (e) => {
  if (e.isComposing) return
  const step = { ArrowUp: -1, ArrowDown: 1 }[e.key]
  if (step) {
    e.preventDefault()
    past = Math.min(history.length, Math.max(0, past + step))
    keys.value = history[past] || ''
    draw_line()
  } else if (e.key === 'Enter') { e.preventDefault(); run(keys.value) }
  else if (e.ctrlKey && e.key === 'l') { e.preventDefault(); shell.screen.clear(); const text = keys.value; prompt(); keys.value = text; draw_line() }
})
$$('[data-copy]').forEach((button) => button.addEventListener('click', async () => {
  try { await navigator.clipboard.writeText(document.getElementById(button.dataset.copy).textContent.trim()); button.textContent = 'Copied' }
  catch { button.textContent = 'Select the text' }
  setTimeout(() => { button.textContent = 'Copy' }, 1600)
}))

main().catch((e) => { console.warn(`The live terminal does not run: ${e.message}`); live.classList.add('off')
  $('.window').append(Object.assign(new Image(), { src: 'media/still.webp', alt: 'The Kaiju terminal with six panes' })) })
