// The page: the tabs, the recorded screens, the shell, and the controls below the window.
import { VERSION, HELP, LOOKS } from './shaders.js'
import { Terminal, Screen, cells } from './terminal.js'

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
  if (term.at === 0) term.dirty = true
}
function step_reel() {
  if (!reel || clock - reel_time < 1 / reel.fps) return
  reel_time = Math.max(reel_time + 1 / reel.fps, clock - 0.1)
  if (++reel_frame >= reel.frames.length) return start_reel()
  player.screen.apply(reel.frames[reel_frame])
  term.dirty = true
}

// ---- Tabs ----

const player = { title: 'cliamp' }, editor = { title: 'nvim' }, shell = { title: 'shell' }
const programs = [player, editor, shell]

async function open_screens() {
  const small = canvas.clientWidth < 620
  const [cols, rows] = small ? [56, 32] : [100, 26]
  if (term.cols !== cols) {
    for (const p of programs) p.screen = Object.assign(new Screen(cols, rows), { title: p.title })
    term.tabs = programs.map((p) => p.screen)
    term.cols = cols
    reel = null
    shell.screen.cursor = true
    start_shell()
    load_reel(LOOKS[wanted].name).catch(() => {})
    fetch_reel('nvim').then((data) => {
      if (data.cols !== editor.screen.cols) return
      editor.screen.styles = [[-1, -1, 0], ...data.styles]
      editor.screen.apply(data.frames[0])
      if (term.at === 1) term.dirty = true
    }).catch(() => {})
  }
  term.size(cols, rows, quality)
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
  keys.disabled = i !== 2
  live.dataset.tab = i
  if (i === 2 && focus) keys.focus({ preventScroll: true })
}

// ---- Shaders ----

let wanted = NONE
function show(i, by_hand) {
  if (by_hand) stop_tour()
  wanted = i
  const look = LOOKS[i]
  term.look_program(i)
  $(`input[name=look][value=${look.name}]`).checked = true
  note.textContent = look.note + '.'
  load_reel(look.name).catch(() => {})
}
function switch_look() {
  if (wanted === term.look || !term.ready(term.look_program(wanted))) return
  term.look = wanted
  term.opened = playing ? term.time : term.time - 10
  opened_look = clock
  term.dirty = true
}
function stop_tour() { touring = false }
/** The tour also shows the glass: the hologram is transparent, and the rain falls in front of a city. */
function tour_to(i) {
  const { name } = LOOKS[i]
  set_opacity(name === 'hologram' ? 0.6 : 1)
  set_picture(name === 'rain' ? 'film' : 'none').catch(() => {})
  show(i)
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
  shell.screen.write(`This shell knows the real commands of Kaiju.\nType ${E}1mhelp${E}0m, or try ${E}1mkaiju shader matrix${E}0m.\n\n`)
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
    show(to, true)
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
  return `kaiju: There is no command \`${verb}\`. Run \`kaiju --help\``
}

const COMMANDS = {
  help: () => table([['kaiju shader NAME', 'Change the shader'], ['kaiju background next', 'Put a picture behind the text'], ['kaiju opacity 0.5', 'Look through the window'], ['kaiju set shader-curve 3', 'Bend the glass more'], ['kaiju --help', 'Show the real command line'], ['colors', 'Show the 16 colors'], ['unicode', 'Show signs, scripts and emoji'], ['cliamp, nvim', 'Go to the other tabs'], ['clear', 'Remove all text']]),
  colors: () => [0, 8].map((from) => Array.from({ length: 8 }, (_, i) => `${E}${from ? 100 + i : 40 + i}m      `).join('') + `${E}0m`).join('\n') + '\n' + Array.from({ length: 48 }, (_, i) => `${E}48;5;${17 + i * 4 % 216}m `).join('') + `${E}0m`,
  unicode: () => `日本語 한국어 ｶｲｼﾞｭｳ  ${E}1mbold${E}0m ${E}3mitalic${E}0m ${E}4mline${E}0m ${E}7minverse${E}0m\n=> -> != >= :: && ||  ▁▂▃▄▅▆▇█  ⣀⣤⣶⣿⣶⣤⣀  🦖 🌊 🔥`,
  cliamp: () => { go(0) },
  nvim: () => { go(1) },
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
    if (out) say(out)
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
  if (playing) { term.time += delta; if (term.at === 0) step_reel() }
  else if (term.at === 2) term.time += delta     // The cursor needs the time.
  if (awake && touring && clock - opened_look > TOUR) tour_to((term.look + 1) % NONE)
  switch_look()

  const look = LOOKS[term.look], moving = playing && (term.time - term.opened < 1.6 || (look.fps && clock - last >= 1 / look.fps - 0.004))
  const trail = term.at === 2 && term.time - term.cursor_moved < 0.25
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
  if (still.matches) { awake = true; show(0) }
  go(0)
  set_playing(playing)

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

$$('input[name=look]').forEach((input) => input.addEventListener('change', () => { wake(); show(LOOKS.findIndex((l) => l.name === input.value), true) }))
$$('input[name=picture]').forEach((input) => input.addEventListener('change', () => { stop_tour(); set_picture(input.value).catch(() => {}) }))
$('#opacity').addEventListener('input', (e) => { stop_tour(); set_opacity(Number(e.target.value)) })
play.addEventListener('click', () => { set_playing(!playing) })
const tabs = $$('.tab')
tabs.forEach((tab, i) => {
  // On a phone, a tap on the text opens the keyboard. The tab does not, because the keyboard covers the window.
  tab.addEventListener('click', (e) => go(i, e.pointerType !== 'touch'))
  tab.addEventListener('keydown', (e) => {
    const to = { ArrowRight: (i + 1) % 3, ArrowLeft: (i + 2) % 3, Home: 0, End: 2 }[e.key]
    if (to === undefined) return
    e.preventDefault()
    go(to)
    tabs[to].focus()
  })
})
canvas.addEventListener('click', () => { if (term?.at === 2) keys.focus({ preventScroll: true }) })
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
  $('.window').append(Object.assign(new Image(), { src: 'media/still.webp', alt: 'The Kaiju terminal with the music player cliamp' })) })
