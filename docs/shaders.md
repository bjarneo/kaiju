# Shaders

A shader changes how the window looks. The text, the keys and the programs stay the same. Kaiju starts without a shader.

![The 20 shaders of Kaiju, each with its name](../assets/preview.webp)

## Choose a shader

Press `ctrl+shift+s` to open the menu. The terminal shows each shader live while you move through the list.

You can run shaders **per pane**, **per window**, or **for all windows**. In the menu, press `Tab` or `Left`/`Right` to toggle the target scope (`this pane` when split, `this window`, or `all windows`):

| Key in the menu | Result |
|---|---|
| `Tab`, `Left` / `Right` | Toggle scope (`this pane` / `this window` / `all windows`) |
| `Enter` | Set the shader for the active scope |
| `Shift+Enter` | Set the shader for this window only |
| `Alt+Enter` | Set the shader for this pane only |
| `Ctrl+Enter` | Set the shader for all windows |
| `Escape` | Go back to the shader from before |

These keys work without the menu:

| Key | Result |
|---|---|
| `ctrl+shift+x` | Turn the shader of this window off or on |
| `ctrl+shift+alt+x` | Turn the shader of this pane off or on |
| `ctrl+shift+period`, `ctrl+shift+comma` | Next or previous shader (active scope) |
| `ctrl+shift+alt+period`, `ctrl+shift+alt+comma` | Next or previous shader for this pane only |

You can set the default scope in `~/.config/kaiju/config` with `shader-scope = auto` (`pane` when split, `window` otherwise), `pane`, `window`, or `all`.

You can also use the command line:

```sh
kaiju shader matrix                # all windows
kaiju shader --window matrix       # this window only
kaiju shader --pane matrix         # this pane only (or --pane=ID)
kaiju shader toggle                # toggle this window off or on
kaiju shader --pane toggle         # toggle this pane off or on
kaiju shader --pane reset          # inherit window shader again
kaiju ctl shader --pane=2 amber    # target a specific pane via ctl
kaiju --shader=matrix              # a new window
```

## The 20 shaders

| Name | Look |
|---|---|
| `kaiju` | Curved tube with scan lines and a red glow |
| `phosphor` | Green monitor from 1978. The text fades slowly |
| `matrix` | Digital rain behind the text |
| `trinitron` | Color monitor with an aperture grille |
| `plasma` | Orange gas display with round dots |
| `vhs` | Worn video tape with tracking errors |
| `hologram` | Projected light with interference |
| `neon` | Glowing signs above an endless grid |
| `aurora` | Northern lights in the colors of the theme |
| `rain` | Drops on a window at night |
| `paper` | Dark ink on warm paper |
| `ember` | Glowing embers that rise behind the text |
| `snow` | Soft snowfall behind the text |
| `starfield` | Stars and a nebula that move slowly |
| `water` | Light from the surface of water, behind the text |
| `amber` | Amber monitor from 1982. The text fades slowly |
| `gameboy` | Handheld screen with 4 shades of olive |
| `blueprint` | White ink on a blue grid |
| `cyber` | Color edges, a hexagon grid, and a pulse from the cursor |
| `monster` | A red monster made of the word omarchy, behind the text |
| `none` | No effect. This is the default |

## Change the strength

These settings go from 0 to 3. The default is 1. A value has an effect only in a shader with that part.

```ini
shader = kaiju
# The light around the text
shader-glow = 1.4
# The curve of the glass
shader-curve = 0
# The scan lines
shader-lines = 0.5
# The grain
shader-noise = 0
```

## Movement

The animation runs at 30 frames per second. It stops while the window has no focus.

```ini
# Auto, always or never
animation = auto
animation-fps = 60
```

## Write a shader

1. Make the file:

   ```sh
   kaiju shader new wave
   ```

2. Change `~/.config/kaiju/shaders/wave.glsl` in your editor.
3. Start the shader:

   ```sh
   kaiju shader wave
   ```

Open windows load the file again when you save it. The extensions `.glsl` and `.frag` work. A file with the name of a built-in shader replaces that shader.

There are 2 styles.

### Shadertoy and Ghostty

Write `mainImage`. The text of the terminal is in `iChannel0`. Most files for Ghostty run without a change, because Kaiju removes the lines `#version` and `precision`. To start with this style, run `kaiju shader new wave --shadertoy`.

```glsl
void mainImage(out vec4 color, in vec2 at) {
    vec2 uv = at / iResolution.xy;
    uv.x += sin(uv.y * 20.0 + iTime * 2.0) * 0.002;
    color = texture(iChannel0, uv);
}
```

You can use these values:

- Time and size: `iResolution`, `iTime`, `iTimeDelta`, `iFrame`, `iFocus`
- Cursor: `iCurrentCursor`, `iPreviousCursor`, `iCurrentCursorColor`, `iPreviousCursorColor`, `iTimeCursorChange`
- Colors: `iBackgroundColor`, `iForegroundColor`, `iCursorColor`, `iPalette`, `iOpacity`

### Kaiju

Write `look`. This style also has the glow, the slow fade and the background as separate pictures.

```glsl
// @kaiju note: Soft light around the text
// @kaiju glow: true

vec4 look(vec2 at) {
    vec2 uv = at / iResolution;
    vec4 base = scene(uv);
    return vec4(base.rgb + glow(uv) * 0.35, base.a);
}
```

You can use these names:

- Pictures: `iFront`, `iBack`, `iGlow`, `iWide`, `iFade`, `iGlyphs`
- Functions: `scene(uv)`, `front(uv)`, `back(uv)`, `glow(uv)`, `wide(uv)`, `tube(p, most, corner)`, `grain(at)`, `noise(p)`, `random(p)`
- Values: `iAccent`, `iUnit`, `iPower`, `iPalette[16]`, `iPlugin[2]`

### Options in the file

Put the options in comments at the top of the file:

| Line | Effect |
|---|---|
| `// @kaiju note: TEXT` | The text in the menu |
| `// @kaiju fps: 30` | The frames per second |
| `// @kaiju glow: true` | Fill `iGlow` |
| `// @kaiju wide: true` | Fill `iWide`, which has a wider glow |
| `// @kaiju fade: true` | Fill `iFade`, which holds the text for a moment |
| `// @kaiju glyphs: true` | Fill `iGlyphs` with characters |
| `// @kaiju curve: 6.0 6.0` | The curve of the glass. The mouse follows the curve |
| `// @kaiju tube: true` | The window has the edge of a glass tube |

A shader without `iTime`, `iFrame`, `iOpen` and `iCursorAge` has no movement. Kaiju then draws a frame only when the text changes.

## React to the computer

The [`reactive` plugin](plugins.md#reactive) sends the load of the computer and your typing to `iPlugin`. A script can send its own numbers:

```sh
kaiju ctl shader-var 4 0.8
```

| Index | In the shader | Value |
|---|---|---|
| 0 | `iPlugin[0].x` | CPU load |
| 1 | `iPlugin[0].y` | Memory |
| 2 | `iPlugin[0].z` | Typing and output |
| 3 | `iPlugin[0].w` | Audio. Kaiju does not fill it. A script can |
| 4 to 7 | `iPlugin[1]` | Your own numbers |
