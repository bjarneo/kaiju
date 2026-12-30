// The module `virtual:kaiju`: the shaders, the version and the help text, read from the source of the terminal,
// and the names of the recordings in public/reel.
// So the page runs the same shader code as the terminal, and a release needs no extra step for the page.
import { readdirSync, readFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'

const NAME = 'virtual:kaiju'
const FILES = ['shaders', 'osc', 'main'].map((name) => fileURLToPath(new URL(`../src/${name}.blood`, import.meta.url)))

// WebGL 2 uses the ES version of the language. It needs a precision, and the rest is the same.
const OLD = '#version 330 core'
const NEW = '#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;'

/** Find a part of a source file, or stop the build with a clear message. */
function find(text, pattern, what) {
  const found = pattern.exec(text)
  if (!found) throw new Error(`kaiju.js: There is no ${what} in the source of the terminal`)
  return found[1]
}

export function read() {
  const [shaders, osc, main] = FILES.map((path) => readFileSync(path, 'utf8'))

  const codes = {}
  for (const [, name, text] of shaders.matchAll(/^(?:pub|priv) const ([A-Z_]+): str = "((?:[^"\\]|\\.)*)"/gms)) {
    codes[name] = text.replace(/[ \t]*\/\/[^\n]*/g, '').replace(/\n\s*\n+/g, '\n').replace(OLD, NEW)     // without comments
  }

  const LOOKS = [...shaders.matchAll(/^\s+Look \{ (name: .*) \}$/gm)].map(([, body]) => {
    const look = { name: '', note: '', curve: [0, 0], tube: false, glow: false, wide: false, fade: false, glyphs: false, fps: 0 }
    for (const [, key, value] of body.matchAll(/(\w+): ("(?:[^"\\]|\\.)*"|\[[^\]]*\]|[\w.]+)/g)) look[key] = codes[value] ?? JSON.parse(value)
    return look
  })
  if (!LOOKS.length) throw new Error('kaiju.js: There are no shaders in src/shaders.blood')

  const { VERTEX, PRELUDE, GLOW, BLUR, FADE, BACK } = codes
  return {
    VERSION: find(osc, /const VERSION: str = "([^"]+)"/, 'VERSION'),
    HELP: find(main, /^priv const HELP: str = "(.*?)^"/ms, 'HELP').replaceAll('$$', '$'),
    VERTEX, PRELUDE, GLOW, BLUR, FADE, BACK, LOOKS,
    REELS: readdirSync(new URL('./public/reel', import.meta.url)).flatMap((file) => /^wide-(.+)\.json$/.exec(file)?.[1] ?? []),
  }
}

export default function kaiju() {
  return {
    name: 'kaiju',
    resolveId: (id) => (id === NAME ? '\0' + NAME : undefined),
    load(id) {
      if (id !== '\0' + NAME) return
      for (const path of FILES) this.addWatchFile(path)
      return Object.entries(read()).map(([name, value]) => `export const ${name} = ${JSON.stringify(value)}`).join('\n')
    },
  }
}
