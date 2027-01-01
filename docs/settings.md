# Settings

The first start writes `~/.config/kaiju/config`. Open windows follow when you save the file.

```ini
font = JetBrains Mono, Noto Color Emoji
font-size = 10
padding = 20
shader = phosphor
opacity = 0.9
background-image = omarchy
layout = main
plugin = palette
```

## The file

- One line has one setting, such as `font-size = 10`.
- A comment starts with `#` and needs its own line.
- Sections also work, such as `[bell]` with the line `visual = yes`.
- `include = path/to/extra.conf` reads one more file. Write `include = -path/to/extra.conf` if the file is optional.
- If your folder has no settings file, Kaiju reads `$XDG_CONFIG_DIRS/kaiju/config`.

To check the file without a window, run `kaiju -C`. It prints each wrong line with its number. The exit code is 0 when the file is correct, and 230 when it is not.

You can also change a setting from the shell:

```sh
kaiju set font-size 11             # writes the settings file
kaiju --shader=neon --opacity=0.8  # one window
kaiju -o bell.visual=yes           # one window, with a section
```

## Fonts and text

| Setting | Default | Meaning |
|---|---|---|
| `font` | `monospace` | The font, and then the fallback fonts, with commas |
| `font-bold`, `font-italic`, `font-bold-italic` | none | A separate font for the style |
| `font-features` | none | OpenType features, such as `+ss01,-liga` |
| `font-size` | `9` | The size in points |
| `line-height`, `letter-spacing` | `1`, none | The space between lines and letters |
| `ligatures` | `true` | Join characters such as `=>` |
| `dpi-aware` | `false` | Use the real size of the screen for the font size |
| `gamma-correct-blending` | `false` | Blend the edges of the letters in linear color |
| `bold-text-in-bright` | `no` | Use the bright color for bold text. Also `yes` and `palette-based` |
| `box-drawings-uses-font-glyphs` | `false` | Use the font for box lines. Kaiju draws them itself by default |
| `scaling-filter` | `lanczos3` | The filter for bitmap fonts and emoji |

## Space and window

| Setting | Default | Meaning |
|---|---|---|
| `padding` | `14` | The space around the text. One value, 2 values or 4 values |
| `margin` | `0` | The space around the screen of the shader |
| `padding-balance` | `true` | Put the space that is left over on all sides |
| `pane-gap` | `8` | The space between panes |
| `tabs` | `auto` | Show the tab bar: `auto`, `always` or `never` |
| `tab-position` | `top` | `top` or `bottom` |
| `tab-numbers` | `latin` | `latin` or `kanji` |
| `layout` | `none` | The layout of a new tab |
| `initial-window-size-pixels`, `initial-window-size-chars` | none | The size of a new window, such as `1200x800` |
| `initial-window-mode` | `windowed` | Also `maximized` and `fullscreen` |
| `resize-by-cells`, `resize-keep-grid` | `false` | Keep the window size at full cells |
| `csd-preferred` | `server` | Who draws the title bar: `server`, `client` or `none` |

Kaiju asks the compositor to draw the title bar. If the compositor does not, Kaiju draws its own title bar with buttons. The settings with `csd-` change its size and its colors.

## Colors

Kaiju reads the 16 colors, the background, the cursor and the selection from the Omarchy theme. When you change the theme, open windows follow.

```ini
# The Omarchy theme
theme = omarchy
# The colors of Kaiju
theme = kaiju
# A file with colors
theme = /path/to/colors.conf
# A theme of a plugin pack
theme = plugin:reef/deep

# These lines replace colors of the theme
background = #101010
foreground = #f0e8e0
cursor-color = #e5484d
palette = 1=#e5484d
```

To use a dark theme and a light theme, set a pair:

```ini
theme-dark = /path/to/dark.conf
theme-light = /path/to/light.conf
initial-color-theme = dark

[key-bindings]
color-theme-toggle = Control+Shift+M
```

You can also write the colors in the sections `[colors-dark]` and `[colors-light]`. The signal `SIGUSR1` selects the dark theme, and `SIGUSR2` selects the light theme.

## Transparency and backgrounds

| Setting | Default | Meaning |
|---|---|---|
| `opacity` | `1` | The opacity of the window, from 0 to 1 |
| `transparent-opacity` | `0.82` | The opacity after `ctrl+shift+o` |
| `alpha-mode` | `default` | Which cells are transparent: `default`, `matching` or `all` |
| `window-blur` | `false` | Ask the compositor to blur the desktop behind the window |
| `background-image` | `none` | `none`, `omarchy` for the wallpaper, or a PNG, JPEG or WebP file |
| `background-dim` | `0.72` | How much the background color covers the picture, from 0 to 1 |
| `background-blur` | `0` | The blur of the picture, from 0 to 8 |

The menu on `ctrl+shift+b` lists the pictures of the Omarchy theme and the pictures in `~/.config/kaiju/backgrounds`.

## Shader

`shader`, `shader-scope`, `shader-glow`, `shader-curve`, `shader-lines`, `shader-noise`, `animation` and `animation-fps` are in [Shaders](shaders.md).

## Updates

| Setting | Default | Meaning |
|---|---|---|
| `check-updates` | `true` | Check GitHub Releases in the background (cached 6h) and show an `↑ vX.Y.Z` pill when a new version is live |

## Cursor, mouse and scroll

| Setting | Default | Meaning |
|---|---|---|
| `cursor` | `block` | `block`, `beam`, `underline` or `hollow` |
| `cursor-unfocused` | `hollow` | The cursor of a window without focus. Also `unchanged` and `none` |
| `cursor-blink`, `cursor-blink-rate` | `false`, `500` | The blink, and its time in milliseconds |
| `cursor-trail` | `false` | The cursor leaves a trail when it moves |
| `scrollback` | `10000` | The number of lines, up to 1,000,000 |
| `scroll-speed` | `0.95` | The speed of the wheel |
| `scrollback-indicator-position` | `relative` | The mark that shows the position. Also `fixed` and `none` |
| `copy-on-select` | `false` | Copy the selection at once |
| `selection-target` | `primary` | Where a selection goes: `primary`, `clipboard`, `both` or `none` |
| `word-delimiters` | punctuation | The characters that end a word for a double-click |
| `hide-when-typing` | `false` | Hide the mouse pointer while you type |
| `touch-long-press-delay` | `400` | The time for a long press on a touch screen, in milliseconds |

## Clipboard

| Setting | Default | Meaning |
|---|---|---|
| `osc52` | `copy-enabled` | What a program can do with the clipboard: `disabled`, `copy-enabled`, `paste-enabled` or `enabled` |

If a program can read the clipboard, it can also read a password that you copied. Keep `copy-enabled` unless you need more.

## Bell

```ini
[bell]
# Ring the bell of the desktop
system = true
# Mark the window as urgent
urgent = true
# Flash the window
visual = false
# Send a notification
notify = false
command = paplay ding.ogg
# Run the command also when the window has the focus
command-focused = false
```

## Notifications

A program sends a notification with `OSC 9`, `OSC 777` or `OSC 99`. Kaiju runs `notify-send` to show it. A click on the notification opens the window.

```ini
[desktop-notifications]
inhibit-when-focused = true
command = notify-send ${title} ${body}
```

## Remote control

| Setting | Default | Meaning |
|---|---|---|
| `remote-control` | `all` | Who controls a window with `kaiju ctl`: `all` for each pane, `own` for [only the panes of the program](scripting.md#limit-a-program-to-its-own-panes), or `off` to [disable the control socket](scripting.md#turn-off-remote-control) |
| `remote-control-label` | `true` | Show the label `REMOTE` on a pane while a program [controls it](scripting.md#the-label-remote) with `kaiju ctl` |

## Programs and environment

| Setting | Default | Meaning |
|---|---|---|
| `command` | your shell | The program of a new pane |
| `term` | `xterm-256color` | The value of `TERM`. Also `kaiju` and `kaiju-direct` |
| `login-shell` | `false` | Start the shell as a login shell |
| `env` | none | Set a variable, such as `env = EDITOR=nvim` |
| `unset-env` | none | Remove a variable |
| `sixel` | `true` | Show Sixel pictures |
| `grapheme-width-method` | `double-width` | How Kaiju counts the width of an emoji. Also `wcswidth` and `max` |

## Command line

Run `kaiju --help` to show all options. These options are the most useful:

| Option | Effect |
|---|---|
| `-e PROGRAM ...` | Run a program instead of the shell |
| `-D DIR` | Start in this folder |
| `-T TEXT` | Set the title |
| `-a ID` | Set the app ID, for a window rule of the compositor |
| `-W 120x40` | Set the size in characters |
| `-m`, `-F` | Start maximized, or in fullscreen |
| `-H` | Keep the window after the program ends |
| `-L` | Start a login shell |
| `--layout=NAME` | Start with a layout |
| `-c FILE` | Read this settings file |
| `-C` | Check the settings file |

Kaiju writes messages about problems to the terminal that started it. To change the number of messages, use `-d info`, `-d warning`, `-d error` or `-d none`.
