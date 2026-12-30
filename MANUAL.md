# The Kaiju manual

[README.md](README.md) shows how to install Kaiju. This manual has the shaders, the keys, the settings and the development commands.

Kaiju is for Linux only, and it needs a Wayland desktop.

## Install options

`make install` puts `kaiju`, the `kaijuclient` symlink, the desktop entry, icon, and compiled `kaiju`/`kaiju-direct` terminfo entries into `~/.local`. To install for all users, build first and set `PREFIX`:

```sh
make
sudo make install PREFIX=/usr/local
```

Kaiju pins Blood 0.0.22. If you have a newer Blood, install the pinned version beside it:

```sh
blood toolchain install 0.0.22
BLOOD_TOOLCHAIN=0.0.22 make install
```

To make Kaiju the default terminal of Omarchy, put its name on the first line of the list:

```sh
sed -i '1i org.omarchy.kaiju.desktop' ~/.config/xdg-terminals.list
```

## Shaders

![The shaders of Kaiju](assets/preview.webp)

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
| `ember` | Glowing embers drifting upward behind the text |
| `snow` | Soft snowfall drifting behind the text |
| `starfield` | Deep-space stars and subtle nebula drift |
| `water` | Underwater caustic ripples shimmering behind the text |
| `amber` | Warm amber CRT from 1982 with slow phosphor fade |
| `gameboy` | Four-shade olive dot-matrix handheld screen |
| `blueprint` | Architectural cyanotype grid with white drafting ink |
| `cyber` | Edge chromatic aberration, hex grid, and cursor pulse |
| `none` | No effect. This is the default |

Press `ctrl+shift+s` to open the menu. The window shows each shader while you move through the list: press `Enter` to apply and sync across all windows, or **`Shift+Enter`** (`Alt+Enter`) to set the shader for **this window only**. Press **`ctrl+shift+x`** (`toggle-shader`) at any time to toggle the shader off/on for just the current window without affecting other windows (stays off even when other windows change the global shader). You can also use the command line:

```sh
kaiju shader matrix        # set globally; all windows without a local override follow
kaiju shader next
kaiju ctl shader none      # turn off shader for this window only
kaiju ctl shader toggle    # toggle shader off/on for this window only
```

### Writing your own shaders

Drop any `.glsl` or `.frag` file into `~/.config/kaiju/shaders/` (or scaffold one with `kaiju shader new mylook` or `kaiju shader new mylook --shadertoy`). Open windows watch `~/.config/kaiju/shaders/` and reload live whenever you save. Naming a file after a built-in shader (such as `rain.glsl`) overrides that built-in cleanly.

Kaiju supports **two** shader styles:

1. **Ghostty / Shadertoy (`mainImage`)**: write `void mainImage(out vec4 fragColor, in vec2 fragCoord)` using `iChannel0`, `iResolution`, `iTime`, `iTimeDelta`, `iFrame`, `iFocus`, `iCurrentCursor`, `iPreviousCursor`, `iCurrentCursorColor`, `iPreviousCursorColor`, `iTimeCursorChange`, `iBackgroundColor`, `iForegroundColor`, `iCursorColor`, `iPalette[256]`, and `iOpacity`. Any leading `#version` or `precision` lines are stripped automatically so Ghostty/Shadertoy files run without edits.
2. **Native Kaiju (`look`)**: write `vec4 look(vec2 at)` with full access to Kaiju's multi-pass textures (`iFront`, `iBack`, `iGlow`, `iWide`, `iFade`, `iGlyphs`), helpers (`front(uv)`, `back(uv)`, `scene(uv)`, `glow(uv)`, `wide(uv)`, `tube(p, most, corner)`, `grain(at)`, `noise(p)`, `random(p)`), and theme/plugin uniforms (`iAccent`, `iUnit`, `iPower`, `iPalette[16]`, `iPlugin[2]`).

You can optionally configure shader passes, frame rate, and curved-glass mouse hit-testing with `// @kaiju` comments at the top of the file:

```glsl
// @kaiju note: Warm amber CRT with slow phosphor fade
// @kaiju fps: 30
// @kaiju curve: 6.0 6.0
// @kaiju tube: true
// @kaiju glow: true
// @kaiju wide: true
// @kaiju fade: true
// @kaiju glyphs: false

vec4 look(vec2 at) {
    vec2 uv = at / iResolution;
    vec4 base = scene(uv);
    return vec4(base.rgb + glow(uv) * 0.35, base.a);
}
```

Shaders that do not reference `iTime`, `iFrame`, `iOpen`, or `iCursorAge` automatically default to `fps: 0` (zero idle GPU usage).

## Panes

![A tab with four panes](assets/panes.webp)

A tab can show more than one terminal. Each terminal is a pane. A new pane starts in the folder of the pane that you use.

| Key | Action |
|---|---|
| `ctrl+shift+r` | Vertical split: open a pane at the right |
| `ctrl+shift+d` | Horizontal split: open a pane below |
| `ctrl+shift+enter` | Open a pane in the next place of the layout |
| `ctrl+shift+w` | Close the pane. The last pane closes the tab |
| `ctrl+alt+arrows` | Go to the pane in that direction |
| `ctrl+shift+alt+arrows` | Change the size of the pane |
| `ctrl+shift+z` | Show only this pane, or show all panes again |
| `ctrl+shift+e` | Give all panes the same size |
| `ctrl+shift+l` | Choose a layout |

Click a pane to use it. To change the size of two panes, drag the gap between them. The gap stops at round sizes, such as 50 %, 33.3 % and 61.8 %. Hold `shift` to move it freely. Double-click the gap to give both sides the same size.

If a tab has one pane, the keys with arrows go to the program. The same keys then work in tmux.

### Layouts

Press `ctrl+shift+l` to open the menu. The window shows each layout while you move through the list. An empty place shows its number. Press `Enter` to start a shell in each empty place, or `Escape` to go back.

| Name | Places | The next pane goes to |
|---|---|---|
| `even` | 2 columns: 50 % and 50 % | A new column |
| `main` | 2 columns: 60 % and 40 % | The right column |
| `main-right` | 2 columns: 40 % and 60 % | The left column |
| `golden` | 2 columns: 61.8 % and 38.2 % | The right column |
| `focus` | 3 columns: 25 %, 50 % and 25 % | The right column |
| `wide-centre` | 3 columns: 20 %, 60 % and 20 % | The right column |
| `thirds` | 3 columns of the same width | A new column |
| `stacked` | 2 rows: 50 % and 50 % | The lower row |
| `grid` | 2 rows with 2 columns | A larger grid |

The first pane takes the widest place. If you change the size of a column or a row, the layout keeps it when you open or close a pane. Only `grid` gives all panes the same size again. A split with `ctrl+shift+r` or `ctrl+shift+d` ends the layout, and the panes stay in their places.

To start each new tab with a layout, set `layout = main` in the settings file. To use a layout for one window, use an option. The first pane runs your program, and the others run your shell:

```sh
kaiju --layout=main -e nvim
```

`pane-gap = 8` sets the space between the panes.

### Custom predefined layouts

Define your own layouts either as `[layout:<name>]` sections in `~/.config/kaiju/config` or as standalone files in `~/.config/kaiju/layouts/<name>.conf` (or scaffold one with `kaiju layout new dev`). Open windows watch `~/.config/kaiju/layouts/` and reload live on save; every custom layout automatically appears with a miniature diagram in `ctrl+shift+l`, `kaiju layout list`, `kaiju --layout=<name>`, and `kaiju ctl layout <name>`. Naming a custom layout after a built-in (such as `[layout:main]`) overrides that built-in cleanly.

Two definition styles are supported:

1. **Nested split trees (`splits`)** — arbitrary nested `cols(...)` and `rows(...)` containers with relative weights (`weight: rows(...)`) and an optional `*` marking the primary/focused pane:

```ini
# ~/.config/kaiju/layouts/ide.conf (or [layout:ide] in ~/.config/kaiju/config)
note = Editor left, build and logs stacked on the right
splits = cols(*65, 35: rows(60, 40))
overflow = last
```

2. **Columns or rows (`direction`, `sizes`, `order`, `overflow`, `panes`)** — simple proportional columns/rows (auto-normalized to 100 %; `order` uses 1-based slot numbers, or defaults to widest slot first):

```ini
[layout:ultrawide]
note = Wide center with sidebars
direction = columns
sizes = 20 60 20
order = 2 1 3
overflow = last
```

Manage layouts from the command line:

```sh
kaiju layout new ide     # creates ~/.config/kaiju/layouts/ide.conf
kaiju layout list        # lists all built-in and custom layouts
kaiju layout ide         # sets default layout = ide
```

## Keys

| Key | Action |
|---|---|
| `ctrl+shift+c`, `ctrl+shift+v` | Copy and paste |
| `ctrl+shift+t` | Open a tab |
| `ctrl+tab`, `ctrl+1` to `ctrl+9` | Go to a tab |
| `ctrl+shift+page_up`, `ctrl+shift+page_down` | Move a tab |
| `ctrl+shift+n` | Open a window in the same folder |
| `ctrl+shift+s` | Choose a shader (`Enter` all windows, `Shift+Enter` this window only) |
| `ctrl+shift+x` | Toggle shader off/on for this window only |
| `ctrl+shift+period`, `ctrl+shift+comma` | Next and previous shader |
| `ctrl+shift+b`, `ctrl+shift+g` | Choose a background, or go to the next one |
| `ctrl+shift+o` | Turn the transparent mode on or off |
| `ctrl+shift+f` | Modal scrollback search |
| `ctrl+shift+y` | Keyboard URL hint mode (`show-urls-launch`) |
| `ctrl+shift+u` | Built-in Unicode hex input (`u+XXXX`) |
| `ctrl+plus`, `ctrl+minus`, `ctrl+0` | Change the size of the font (also `ctrl+wheel` and `KP_Add`/`KP_Subtract`/`KP_0`) |
| `ctrl+shift+up`, `ctrl+shift+down` | Go to the previous or next prompt (`OSC 133;A`) |
| `f11` | Fullscreen |
| `ctrl+shift+f1` | Show all keys |

The keys for splits and layouts are in [Panes](#panes).

Hold `ctrl` and click to open a link. Hold `shift` (configurable via `selection-override-modifiers`) to select text while a program uses the mouse. Hold `ctrl` or `alt` and drag to select a block. Double-click selects a word, `ctrl` + double-click selects a whitespace-delimited word, triple-click selects quoted text (falling back to the row), quad-click selects a full row, and right-click extends the selection.

To change a key, add a `key = COMBO=ACTION` line or use INI `[key-bindings]`, `[search-bindings]`, `[mouse-bindings]`, `[url-bindings]`, or `[text-bindings]` sections. Arbitrary XKB keysym names (`XF86*`, `KP_*`, `Print`, etc.) are resolved via `libxkbcommon`. The action `none` removes a key.

```ini
key = alt+shift+enter=split-right
key = alt+enter=split-down
key = ctrl+shift+k=none
key = alt+g=text:git status\n
key = ctrl+shift+p=pipe-visible:[sh -c 'cat > /tmp/screen.txt']

[key-bindings]
show-urls-copy = Control+Shift+Y
pipe-command-output = [wl-copy] Control+Shift+E
color-theme-toggle = Control+Shift+M
```

Additional bindable actions include `close-tab`, `next-layout`, `previous-layout`, `swap-left`/`right`/`up`/`down`, `minimize`, `maximize`, `quit`, `scroll-half-page-up`/`down`, `show-urls-launch`, `show-urls-persistent`, `show-urls-copy`, `regex-launch:<name>`, `regex-copy:<name>`, `pipe-visible:<cmd>`, `pipe-scrollback:<cmd>`, `pipe-selected:<cmd>`, `pipe-command-output:<cmd>`, `unicode-input`, `color-theme-switch-dark`, `color-theme-switch-light`, and `color-theme-toggle`.

## Server and client mode

Run a single daemon process that shares one Wayland connection, EGL context, and font cache across all windows:

```sh
kaiju --server                         # listens on $XDG_RUNTIME_DIR/kaiju-$WAYLAND_DISPLAY.sock
kaiju --server=/tmp/my-kaiju.sock      # custom socket path
kaiju --server=3                       # inherit pre-bound fd (systemd socket activation)
kaiju --server --print-pid=/tmp/k.pid  # write server PID (or `stdout`) once ready
```

Open windows from the daemon with `kaiju client` or the `kaijuclient` symlink:

```sh
kaijuclient -D "$PWD" -T "Build" -o opacity=0.9 -- make test
kaijuclient --no-wait -E               # return immediately; forward client environment
```

Client exit codes mirror `footclient`: the child exit status on normal exit, `220` for client/socket errors, and `230` for server-side errors.

## URL and custom regex hints

Press `ctrl+shift+y` (or bind `show-urls-persistent` / `show-urls-copy`) to label every visible URL and `OSC 8` hyperlink with prefix-free jump letters. Type a label to launch (`url-launch`, default `xdg-open ${url}`) or copy it; press `t` to preview the full URI inline, or `Escape` to cancel. Typing the final label character in uppercase inserts the match into the terminal when `uppercase-regex-insert = true`.

Define custom hint modes with `[regex:<name>]` and bind `regex-launch:<name>` or `regex-copy:<name>`:

```ini
[url]
launch = xdg-open ${url}
osc8-underline = always
style = curly
label-letters = sadfjklewcmpgh

[regex:hashes]
regex = [0-9a-f]{7,40}
launch = sh -c 'printf %s "$1" | wl-copy' _ ${match}

[key-bindings]
regex-copy:hashes = Control+Shift+H
```

## Piping terminal output

Bind `pipe-visible:[CMD]`, `pipe-scrollback:[CMD]`, `pipe-selected:[CMD]`, or `pipe-command-output:[CMD]` to feed terminal text directly to a command's stdin without leaving the keyboard. `pipe-command-output` uses `OSC 133;C` / `OSC 133;D` shell integration markers to capture the output of the most recent command.

## Modal search and scrollback indicator

Press `ctrl+shift+f` to search across wrapped lines and grapheme clusters (case-insensitive unless the query contains an uppercase letter). While searching:

- Move and edit inside the search box (`left`/`right`, `ctrl+left`/`right`, `home`/`end`, `ctrl+u`/`ctrl+k`, `ctrl+backspace`, `alt+d`, `ctrl+v` paste, `ctrl+shift+u` Unicode input).
- Extend the active match selection from the keyboard (`shift+left`/`right`, `ctrl+w`, `ctrl+shift+w`, `shift+up`/`down`).
- Press `Enter` to commit the match to the primary selection, or `Escape` to cancel and restore the previous viewport position. Press `ctrl+r` with an empty query to recall the last search.

All search keys can be customized under `[search-bindings]`. When scrolled back, Kaiju shows a scrollback position indicator controlled by `scrollback-indicator-position` (`none`, `fixed`, `relative`) and `scrollback-indicator-format` (`percentage`, `line`, or a custom string).

## Client-side decorations and windowing

Kaiju negotiates server-side decorations by default and falls back to client-side decorations (`titlebar`, minimize/maximize/close buttons, and resize borders) when the compositor requests CSD or when `csd-preferred = client` (or `[csd] preferred = client`).

Windowing options include compositor background blur (`window-blur = true` via `ext-background-effect-v1`), `toplevel-tag` (`xdg-toplevel-tag-v1`), `initial-window-size-pixels`, `initial-window-size-chars`, `initial-window-mode` (`windowed`, `maximized`, `fullscreen`), `resize-by-cells`, `resize-keep-grid`, `resize-delay-ms`, and `locked-title`.

## Desktop notifications and bells

Kaiju implements the Kitty `OSC 99` desktop notification protocol (multi-chunk payloads, base64 encoding, `p=?` capability queries, urgency, category, icon, `expire-time`, interactive buttons, `replace-id`, `close`, `alive`, `inhibit-when-focused`, and window activation via `xdgtoken=`) alongside `OSC 9` and `OSC 777`. Configure commands under `[desktop-notifications]`.

Bell behavior is configurable under `[bell]`: `system` (`xdg-system-bell-v1`), `urgent` (`xdg-activation-v1`, with a red window-margin fallback on compositors without activation), `visual` (screen flash, also triggered by `OSC 555`), `notify`, `command`, and `command-focused`.

## Settings

The first start writes `~/.config/kaiju/config` with all settings and their default values. Both flat `key = value` settings and INI `[sections]` (`[main]`, `[colors-dark]`, `[colors-light]`, `[url]`, `[bell]`, `[desktop-notifications]`, `[scrollback]`, `[cursor]`, `[mouse]`, `[touch]`, `[csd]`, `[security]`, `[environment]`, `[key-bindings]`, `[search-bindings]`, `[mouse-bindings]`, `[regex:<name>]`) are supported. Open windows reload live when you save the file.

Use `include = path/to/extra.conf` (prefix with `-` for optional files that don't error when missing) to split configuration across files; Kaiju also falls back to `$XDG_CONFIG_DIRS/kaiju/config`. Validate a config file without opening a window using `kaiju -C` (`--check-config`, exits `0` or `230`).

```ini
font = JetBrains Mono, Noto Color Emoji
font-size = 10
font-features = +calt,+liga
dpi-aware = true
padding = 20
margin = 8
shader = phosphor
opacity = 0.9
gamma-correct-blending = true
background-image = omarchy
background-dim = 0.6
tab-numbers = kanji
```

Each setting also works for one window via `--KEY=VALUE` or `-o [SECTION.]KEY=VALUE`, for example `kaiju -o bell.visual=yes --shader=neon --opacity=0.8`.

### Fonts, sprites, and rendering

- Comma-separated fallback lists (`font = Primary, Fallback`), separate `font-bold`, `font-italic`, and `font-bold-italic`, OpenType `font-features`, `font-size-adjustment` (`pt`/`px`/`%`), `letter-spacing`, `horizontal-letter-offset`, `vertical-letter-offset`, `underline-offset`, `underline-thickness`, `strikeout-thickness`, `dpi-aware`, bitmap `scaling-filter` (`box`, `nearest`, `bicubic`, `lanczos2`, `lanczos3`), and `font-monospace-warn`.
- Procedural box drawing, blocks, braille, Powerline, sextants, all 230 Unicode 16.0 octants (`U+1CD00..U+1CDE5`), and 156 Legacy Computing glyphs (`U+1FB00..U+1FB9B`), controlled by `box-drawings-uses-font-glyphs`, `box-drawing-base-thickness`, and `box-drawing-solid-shades` (`false` draws crisp checkerboard dithering).
- `gamma-correct-blending = true` blends text in linear RGB (`GL_RGBA16F`), with configurable `surface-bit-depth` (`auto`, `8`, `10`, `16`), `alpha-mode` (`default`, `matching`, `all`), `bold-text-in-bright` (`no`, `yes`, `palette-based`), and cursor `block`/`beam`/`underline`/`hollow` plus `cursor-unfocused`, `cursor-blink-rate`, `cursor-beam-thickness`, and `cursor-underline-thickness`.

### Colors and dark/light themes

Kaiju reads the 16 ANSI colors, background, cursor, and selection from the current Omarchy theme and follows live theme switches. You can also define a dark/light pair via `[colors-dark]` and `[colors-light]` (or `theme-dark` / `theme-light` with `initial-color-theme = dark|light`) and switch on the fly with `color-theme-switch-dark`, `color-theme-switch-light`, `color-theme-toggle`, or `SIGUSR1` (dark) / `SIGUSR2` (light). Custom `dim0..dim7` (plus `dim-blend-towards` / `dim-amount`) and `sixel0..sixel15` palette entries are also supported.

### Environment, login shells, and CLI options

- Set or remove child environment variables with `[environment]`, `env = KEY=VAL`, and `unset-env = KEY`.
- Start a login shell with `-L` / `--login-shell` (or `login-shell = true`), attach to an existing PTY with `--pty=PATH`, and configure utmp recording via `utmp-helper`.
- Control diagnostic logging with `-d`/`--log-level` (`none`, `error`, `warning`, `info`), `-l`/`--log-colorize`, and `-S`/`--log-no-syslog`.

### Backgrounds

`background-image` accepts `none`, `omarchy` for the wallpaper of the desktop, or the path of a PNG, JPEG or WebP file. The menu lists the pictures of the current theme and the pictures in `~/.config/kaiju/backgrounds`.

### Animation

The animation runs at 30 frames per second, and it stops while the window has no focus. To stop it at all times, use `animation = never`.

## Remote control and scripting

Every running Kaiju window listens on an owner-only (`0600`) Unix domain socket at `$XDG_RUNTIME_DIR/kaiju/kaiju-<pid>.sock` and exports `KAIJU_SOCKET` and `KAIJU_PANE` to every program it starts.

Use `kaiju ctl` to inspect and drive a running window from the shell, from a Blood script, or from an external tool. Pass `--json` to any subcommand for machine-readable JSON output.

- Commands such as `kaiju shader matrix` edit `~/.config/kaiju/config` so all open windows follow.
- Commands under `kaiju ctl` (`kaiju ctl shader matrix`) affect only the target window without changing your saved settings.

### Socket discovery

`kaiju ctl` finds a window in this order:

1. `--socket=PATH`
2. `$KAIJU_SOCKET` (set automatically inside Kaiju)
3. The most recent live window in `$XDG_RUNTIME_DIR/kaiju/`

To pass a custom socket path when launching Kaiju, run `kaiju --socket=/path/to.sock`.

### Commands

| Command | Effect |
|---|---|
| `kaiju ctl ls` | List all tabs and panes (`id`, `cwd`, `title`, foreground process, size) |
| `kaiju ctl windows` | List all running Kaiju windows and their sockets |
| `kaiju ctl status` | Show active shader, background, opacity, layout, tab, pane, and socket |
| `kaiju ctl get-text [--pane=ID] [--all\|--lines=N]` | Read visible screen text, last `N` lines, or full scrollback |
| `kaiju ctl new-tab [--cwd=DIR] [--layout=NAME] [--title=TEXT] [-- CMD...]` | Open a new tab and print its pane ID |
| `kaiju ctl split [--pane=ID] [--direction=right\|down\|auto] [--cwd=DIR] [-- CMD...]` | Split a pane and print the new pane ID |
| `kaiju ctl close [--pane=ID \| --tab=N]` | Close a pane or tab |
| `kaiju ctl focus [--pane=ID \| --tab=N \| left\|right\|up\|down]` | Focus a pane, a 1-based tab, or a neighbor |
| `kaiju ctl layout <NAME\|next\|previous> [--fill]` | Apply a layout (with `--fill`, start shells in empty slots) |
| `kaiju ctl resize <left\|right\|up\|down>` | Resize the active pane |
| `kaiju ctl swap <left\|right\|up\|down>` | Swap the active pane with its neighbor |
| `kaiju ctl zoom` | Toggle pane zoom |
| `kaiju ctl even` | Give all panes in the tab equal size |
| `kaiju ctl send [--pane=ID] [--enter] [--raw] [TEXT...]` | Send text (or stdin) to a pane; unescapes `\n`, `\r`, `\t`, `\xNN` unless `--raw` |
| `kaiju ctl action <NAME>` | Run any keybinding action (`clear`, `fullscreen`, `transparent`, ...) |
| `kaiju ctl shader <NAME\|next\|previous>` | Set the shader for this window only |
| `kaiju ctl background <none\|omarchy\|FILE\|next\|previous>` | Set the background for this window only |
| `kaiju ctl opacity <NUMBER\|toggle>` | Set opacity or toggle transparency for this window only |
| `kaiju ctl title [--pane=ID] <TEXT>` | Set the window or pane title |
| `kaiju ctl toast <TEXT>` | Show a short toast message in the window |
| `kaiju ctl reload` | Reload settings and theme |

### Shell scripting

```sh
# Open a dev workspace in a new tab and send a command to the side pane
PANE=$(kaiju ctl new-tab --layout=main --cwd="$PWD" --title="dev" -- nvim)
SIDE=$(kaiju ctl split --pane="$PANE" --direction=right --cwd="$PWD")
kaiju ctl send --pane="$SIDE" --enter "make test"
kaiju ctl toast "Tests started"
```

### Scripting in Blood

You can write typed Kaiju automation scripts in Blood and run them directly with `blood run workspace.blood`:

```blood
namespace workspace

fn ctl(args: [str]) -> str needs { std.sys.Process } fails { std.sys.IoError } {
    let cmd = std.sys.command("kaiju")
    std.sys.arg(mut cmd, "ctl")
    std.sys.arg(mut cmd, "--json")
    for a in args { std.sys.arg(mut cmd, a) }
    let out = std.sys.Process.run_status(cmd)?
    std.text.from_utf8_lossy(out.stdout)
}

pub fn main() -> u8 needs { std.sys.Host } {
    try {
        let tab = ctl(["new-tab", "--layout=main", "--title=dev", "--", "nvim"])?
        let pane = std.json.Cursor.new(tab).u64_or("pane", 0)?
        let side = ctl(["split", "--pane=$pane", "--direction=right"])?
        let side_id = std.json.Cursor.new(side).u64_or("pane", 0)?
        let _ = ctl(["send", "--pane=$side_id", "--enter", "make test"])?
        let _ = ctl(["shader", "phosphor"])?
        std.sys.Stdio.write_out("Opened pane $side_id\n")?
        0
    } catch {
        std.sys.IoError { .. } => 1,
        std.json.Bad { .. } => 2,
    }
}
```

### Socket protocol

Tools that connect directly to `$KAIJU_SOCKET` send one newline-terminated JSON object per connection and receive one newline-terminated JSON reply with `"ok": true` or `"ok": false`:

```sh
printf '{"op":"status"}\n' | socat - UNIX-CONNECT:"$KAIJU_SOCKET"
```

### Agent skill

The repository includes an Agent Skill at [skills/kaiju/SKILL.md](skills/kaiju/SKILL.md). Install it into your coding agent with:

```sh
npx skills add bjarneo/kaiju
```

## Plugins & community packs

All plugins are **disabled by default** so Kaiju stays zero-overhead until you explicitly enable the ones you want by hand:

```sh
kaiju plugin list                        # list built-in plugins and installed community packs
kaiju plugin enable palette              # enable a built-in plugin in ~/.config/kaiju/config
kaiju plugin disable palette             # disable it again
kaiju plugin new mypack                  # scaffold ~/.config/kaiju/plugins/mypack/
kaiju plugin install github:user/pack    # install a community pack (disabled until enabled)
kaiju plugin remove mypack               # remove an installed community pack
```

Or add `plugin = <name>` (repeatable) / `plugins = a, b, c` in `~/.config/kaiju/config`. Open windows watch `~/.config/kaiju/plugins/` and hot-reload on save.

### Opt-in built-in plugins

| Plugin | Shortcut (when enabled) | What it does |
|---|---|---|
| `workspace` (`session`) | `ctrl+shift+alt+s`, `ctrl+shift+alt+r` | Save/restore tabs, layouts, cwds, titles & shaders (`~/.config/kaiju/sessions/*.json`), plus project picker from `[plugin:workspace] projects = ~/Code` |
| `context` (`safety`) | automatic | Safety & context-aware appearance: applies crimson/orange/cyan borders, pane badges (`PROD`, `ROOT`, `SSH`), and per-window shaders on prod/root/SSH or custom `[context:<name>]` rules; cleanly restores when leaving |
| `agent-monitor` (`agents`) | `ctrl+shift+a`, `ctrl+shift+alt+a` | Detects AI coding agents (`claude`, `codex`, `aider`, `goose`, `opencode`, `gemini`, `agy`, `amp`, `cline`, `copilot`), shows live `AI ⚡ / ?` status pills & pane badges, notifies on input-wait, and jumps straight to waiting panes |
| `palette` | `ctrl+shift+p` | Fuzzy command palette over all Kaiju actions, shaders, layouts, open tabs, sessions, agents, and community plugin commands |
| `broadcast` | `ctrl+shift+i` | Broadcast keyboard input & pastes to every pane in the active tab with a bright `BROADCAST` pill and orange-red pane borders |
| `reactive` | automatic | Live reactive shaders: streams `/proc/stat` CPU load, `/proc/meminfo` memory, typing/PTY output activity, and custom `ctl shader-var` energy into GLSL `uniform vec4 iPlugin[2]` (`ember`, `aurora`, `cyber`, `water`, `snow`, `starfield`, `neon`) |

Example plugin configuration in `~/.config/kaiju/config`:

```ini
plugin = workspace
plugin = context
plugin = agent-monitor
plugin = palette
plugin = broadcast
plugin = reactive

[plugin:workspace]
projects = ~/Code
project-layout = main
auto-save = true

[plugin:context]
prod-shader = amber

[context:staging]
match-title = staging
match-cwd = ~/infra
shader = blueprint
badge = STG
border = #f59e0b

[plugin:agent-monitor]
notify = true
idle-seconds = 3

[plugin:reactive]
intensity = 1.2
interval-ms = 400
```

### Building community plugin packs

A community plugin pack is any folder in `~/.config/kaiju/plugins/<name>/` (or a git repo installed via `kaiju plugin install`). It can bundle:

- `shaders/*.glsl` / `.frag` — shaders (user `~/.config/kaiju/shaders/` overrides on collision)
- `layouts/*.conf` — split layouts (user `~/.config/kaiju/layouts/` overrides on collision)
- `themes/*.conf` — themes usable via `theme = plugin:<pack>/<theme>`
- `plugin.conf` — manifest supporting `name`, `description`, `version`, `author`, `exec` (persistent background worker receiving `KAIJU_SOCKET`, `KAIJU_PLUGIN`, `KAIJU_PLUGIN_DIR`), `[hooks]` (async scripts receiving JSON events on stdin), `[commands]` (invokable via `plugin:<pack>:<cmd>` keybindings and the Command Palette), `[key-bindings]`, `[regex:<name>]`, and `[context:<name>]`.

Community plugins and external scripts drive Kaiju via the extended `kaiju ctl` primitives:

| Command | Effect |
|---|---|
| `kaiju ctl subscribe` | Stream newline-delimited JSON events (`command-start`, `command-end`, `title-changed`, `cwd-changed`, `bell`, `focus-changed`, `pane-close`, `shader-changed`, `broadcast-changed`) |
| `kaiju ctl picker [--title=TEXT] [ITEM...]` | Open Kaiju's native fuzzy picker (`label\|note\|value`) and return the chosen value |
| `kaiju ctl status-item --id=ID [--color=#HEX] [--bg=#HEX] [TEXT]` | Add, update, or clear a right-aligned status pill |
| `kaiju ctl badge [--pane=ID] [--color=#HEX] [TEXT]` | Set or clear a per-pane corner badge |
| `kaiju ctl shader-var <0..7> <FLOAT>` | Stream live floats into shader uniform `iPlugin[0..1]` (`0..3` = cpu/mem/activity/audio, `4..7` = custom) |
| `kaiju ctl session <save\|restore\|list\|delete> [NAME]` | Manage workspace session snapshots |
| `kaiju ctl agents` | Inspect detected AI coding agent panes (`--json` supported) |
| `kaiju ctl broadcast [on\|off\|toggle]` | Control pane input broadcast mode |
| `kaiju ctl plugins` | List built-in and community plugins (`--json` supported) |

## Compatibility

Kaiju defaults to `TERM=xterm-256color` for seamless SSH compatibility and also ships its own `kaiju` and `kaiju-direct` terminfo entries in [assets/kaiju.terminfo](assets/kaiju.terminfo) (selectable via `-t`/`--term` or `term = kaiju`). It supports:

- True color, all underline styles, `OSC 8` hyperlinks, `OSC 11` alpha (`[75]#rrggbb` / `rgba:...`), `OSC 66` text sizing, `OSC 133;A/C/D` shell integration, `OSC 176` app-id, `OSC 555` flash, and ligatures
- Full `OSC 99` Kitty desktop notifications, `OSC 9`, and `OSC 777`
- The kitty keyboard protocol, `modifyOtherKeys`, `SS2`/`SS3`, DEC modes `1001`, `1034`/`1035`/`1036`, `1042`, `1070`, `2027` (`grapheme-width-method`), `2033` + `CSI ? 998 n`, `8452`, `737769`, and bracketed paste
- `DECCARA`/`DECRARA`, `XTPUSHCOLORS`/`XTPOPCOLORS`/`XTREPORTCOLORS`, `XTSMGRAPHICS`, extended `XTGETTCAP`, legacy `DCS =1s`/`=2s` sync, and window ops (`CSI 11/13/14;2/15/19/20/22/23 t`)
- All mouse modes, Wayland touch (`wl_touch`), focus events, and synchronized output
- Kitty graphics and Sixel images (configurable with `sixel = true|false`)
- Emoji sequences, wide characters, and input methods
- `OSC 52` clipboard control via `osc52 = disabled|copy-enabled|paste-enabled|enabled` (default `copy-enabled`)

Kaiju does not run on X11.

## Development

```sh
make                          # build release binary (-O3)
make test                     # run all unit, parity, and fuzzer tests
.toolchain/blood bench        # run the 10-benchmark performance suite
```

To draw a window into a file without a screen, use `--shot`:

```sh
build/kaiju --config=/dev/null --shader=neon --shot=neon.png --shot-size=720x450 -e fastfetch
```

| Path | Content |
|---|---|
| `src/parse.blood`, `src/osc.blood` | The escape sequences, `OSC 99`, `OSC 66`, `XTGETTCAP`, and VT modes |
| `src/term.blood`, `src/grid.blood`, `src/cell.blood` | The screen, reflow, and scrollback |
| `src/select.blood` | Selection modes, multi-line/cluster search, URL & regex hints, and pipe extractors |
| `src/render.blood`, `src/shaders.blood`, `src/glyphs.blood`, `src/sprite.blood` | OpenGL 3.3 renderer, shaders, font fallback/shaping, and procedural sprites |
| `src/app.blood`, `src/app_extras.blood`, `src/split.blood` | The window, CSD, notifications, hints, search UI, and pane layouts |
| `src/server.blood`, `src/ctl.blood` | Server/client daemon mode and `kaiju ctl` control socket |
| `src/config.blood`, `src/keys.blood`, `src/main.blood` | INI/flat settings, keybindings, key encoding, and CLI |
| `src/bench.blood`, `src/parity_tests.blood`, `src/qa_sim_tests.blood`, `src/term_tests.blood` | Benchmarks, parity test suite, and invariant fuzzers |
| `native/` | C bindings for Wayland, EGL, PTY, server/ctl sockets, Fontconfig/FreeType/HarfBuzz, and images |
| `assets/kaiju.terminfo` | Terminfo definitions for `kaiju` and `kaiju-direct` |
| `skills/kaiju/` | The agent skill for controlling and scripting Kaiju |
| `tools/` | Generators for the width table and Wayland protocols |
| `site/` | The page at https://bjarneo.github.io/kaiju/, built with Astro and Tailwind CSS |

### Page

The page runs the shaders of the terminal in WebGL 2. The build reads the shaders, the version and the help text from `src/`, so the page needs no change when you change them. You need Node.js 22.23.4 or newer.

To see the page on your computer, run these commands. Then open `http://localhost:4321/kaiju/`.

```sh
cd site
npm install
npm run dev
```

After a push to `main`, the workflow `.github/workflows/site.yml` builds the page and publishes it.

### Release

The workflow `.github/workflows/release.yml` builds Kaiju for Linux on x86_64 and arm64. It runs the tests, draws a window with each shader, and publishes the archives with their SHA-256 sums.

1. Set `VERSION` in `src/osc.blood`, and commit the change.
2. Push a tag with the same version:

   ```sh
   git tag -a v0.2.0 -m "Kaiju 0.2.0"
   git push origin main v0.2.0
   ```

To test all steps without a release, run `gh workflow run release.yml`.
