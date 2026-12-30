/** The shaders, the version and the help text of the terminal, and the names of the recordings. See kaiju.js. */
declare module 'virtual:kaiju' {
  export const VERSION: string, HELP: string, REELS: string[]
  export const VERTEX: string, PRELUDE: string, GLOW: string, BLUR: string, FADE: string, BACK: string
  export const LOOKS: {
    name: string, note: string, code: string, curve: [number, number], fps: number
    tube: boolean, glow: boolean, wide: boolean, fade: boolean, glyphs: boolean
  }[]
}
