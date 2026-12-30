---
name: kaiju
description: >-
  Control running Kaiju Wayland terminal windows, tabs, split panes, layouts,
  shaders, backgrounds, and text via `kaiju ctl`, or script workspaces in Blood
  or shell, or edit Kaiju configuration and custom shaders. Use when the user
  asks to open or split Kaiju panes, apply a layout, send commands to a pane,
  read terminal output from Kaiju, switch shaders/backgrounds/opacity, write a
  Kaiju workspace script, or configure `~/.config/kaiju/config`.
---

# Kaiju Terminal Control & Scripting

Kaiju is a Linux Wayland terminal emulator written in Blood. Every running
window exposes a local owner-only (`0600`) Unix domain socket at
`$XDG_RUNTIME_DIR/kaiju/kaiju-<pid>.sock` and exports `KAIJU_SOCKET` and
`KAIJU_PANE` to every program it launches.

## Targeting a Window

`kaiju ctl` resolves the target socket in this order:

1. Explicit `--socket=PATH`
2. `$KAIJU_SOCKET` (automatically set inside any Kaiju pane)
3. The most recent live socket in `$XDG_RUNTIME_DIR/kaiju/`

When operating from **outside** Kaiju, list running windows first so you target
the right window explicitly:

```sh
kaiju ctl --json windows
kaiju ctl --socket=/run/user/1000/kaiju/kaiju-12345.sock --json ls
```

Always pass `--json` when parsing results programmatically.

## Command Reference

### Inspect State & Read Output

```sh
kaiju ctl --json windows                         # List all live Kaiju windows
kaiju ctl --json status                          # Active shader, opacity, layout, tab, pane, socket
kaiju ctl --json ls                              # All tabs and panes (id, cwd, title, foreground, cols/rows)
kaiju ctl get-text                               # Visible screen text of focused pane
kaiju ctl get-text --pane=2 --lines=80           # Last 80 lines of pane 2
kaiju ctl get-text --pane=2 --all                # Full scrollback + screen of pane 2
```

### Manage Tabs, Panes & Layouts

`new-tab` and `split` return the new pane ID (`{"ok":true,"pane":2,"tab":1,"value":"2"}` with `--json`, or just the ID without `--json`).

```sh
kaiju ctl new-tab [--cwd=DIR] [--layout=NAME] [--title=TEXT] [-- CMD...]
kaiju ctl split [--pane=ID] [--direction=right|down|auto] [--cwd=DIR] [-- CMD...]
kaiju ctl close [--pane=ID | --tab=N]
kaiju ctl focus [--pane=ID | --tab=N | left|right|up|down]
kaiju ctl layout <NAME|next|previous> [--fill]
kaiju ctl resize <left|right|up|down>
kaiju ctl swap <left|right|up|down>
kaiju ctl zoom
kaiju ctl even
```

Built-in layout names: `even`, `main`, `main-right`, `golden`, `focus`,
`wide-centre`, `thirds`, `stacked`, `grid`.

### Send Input & Trigger Actions

```sh
kaiju ctl send --pane=2 --enter "make test"      # Type text and press Enter
kaiju ctl send --pane=2 "\x03"                   # Send Ctrl+C (unescapes \n, \r, \t, \xNN)
kaiju ctl send --pane=2 --raw "literal \n text"  # Send bytes without unescaping
printf 'echo hi\n' | kaiju ctl send --pane=2     # Read payload from stdin when no text args
kaiju ctl action <NAME>                          # Trigger any keybinding action (clear, fullscreen, copy, ...)
```

### Per-Window vs. Global Appearance

- **Per-window (live, does not edit `~/.config/kaiju/config`, persists across config reloads):**
  ```sh
  kaiju ctl shader <NAME|none|toggle|next|previous>
  kaiju ctl background <none|omarchy|FILE|next|previous>
  kaiju ctl opacity <0.0..1.0|toggle>
  kaiju ctl title [--pane=ID] "My Window"
  kaiju ctl toast "Build finished"
  kaiju ctl reload
  ```
- **Global (updates `~/.config/kaiju/config`; all open windows follow):**
  ```sh
  kaiju shader <list|next|previous|NAME>
  kaiju background <list|next|none|omarchy|FILE>
  kaiju opacity <0.0..1.0>
  kaiju set <KEY> <VALUE>
  ```

Built-in shaders: `kaiju`, `phosphor`, `matrix`, `trinitron`, `plasma`, `vhs`,
`hologram`, `neon`, `aurora`, `rain`, `paper`, `ember`, `snow`, `starfield`,
`water`, `amber`, `gameboy`, `blueprint`, `cyber`, `none`.

## Common Agent Workflows

### 1. Run a Command in a Side Pane and Read Its Output

```sh
PANE=$(kaiju ctl split --direction=right --cwd="$PWD" -- sh)
kaiju ctl send --pane="$PANE" --enter "make test"
# Poll until finished, then inspect output:
kaiju ctl get-text --pane="$PANE" --lines=60
```

### 2. Script a Workspace in Blood (`blood run`)

Scripts can invoke `kaiju ctl --json` using Blood's `std.sys.Process` and
`std.json.Cursor` (or speak newline-delimited JSON directly over
`$KAIJU_SOCKET`):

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
        let _ = ctl(["split", "--pane=$pane", "--direction=right"])?
        let _ = ctl(["toast", "Workspace ready"])?
        0
    } catch {
        std.sys.IoError { .. } => 1,
        std.json.Bad { .. } => 2,
    }
}
```

### 3. Direct Unix Socket Protocol

Any language can connect to `$KAIJU_SOCKET` and exchange one newline-terminated
JSON object per connection:

- Request fields: `op` (required), plus optional `pane`, `tab`, `lines`, `all`,
  `fill`, `enter`, `raw`, `direction`, `cwd`, `layout`, `title`, `value`,
  `text`, `cmd` (`[string]`).
- Response always includes `"ok": true|false` (and `"error"` on failure).

## Configuration, Server Mode & Custom Shaders

- Config file: `~/.config/kaiju/config` (flat `key = value` or INI `[sections]` like `[colors-dark]`, `[colors-light]`, `[csd]`, `[url]`, `[bell]`, `[desktop-notifications]`, `[regex:<name>]`, `[key-bindings]`, `[search-bindings]`, `[mouse-bindings]`, `[environment]`; supports `include = PATH` / `-OPTIONAL_PATH` and live-reloads on save).
- Validate config without launching a window: `kaiju -C` (or `kaiju --check-config`, exits `0` on valid config or `230` on errors).
- One-off setting overrides: `kaiju -o bell.visual=yes -o opacity=0.9` (supports `section.key=value`).
- Server / client daemon mode: start one shared process with `kaiju --server[=PATH|FD]` and spawn instant windows with `kaiju client` (or `kaijuclient`, supporting `-N`/`--no-wait`, `-E`/`--client-environment`, `-D`, `-T`, `-a`, `-o`).
- Custom layouts: define `[layout:<name>]` in `~/.config/kaiju/config` or create `~/.config/kaiju/layouts/<name>.conf` (or run `kaiju layout new <name>`). Supports both nested `splits = cols(*65, 35: rows(60, 40))` trees and proportional `direction`/`sizes`/`order`/`overflow`/`panes`. Hot-reloads on save and works in `ctrl+shift+l`, `kaiju layout <name>`, `kaiju --layout=<name>`, and `kaiju ctl layout <name>`.
- Custom shaders: drop `.glsl` or `.frag` files into `~/.config/kaiju/shaders/` (or run `kaiju shader new <name> [--shadertoy]`). Supports both Ghostty/Shadertoy `mainImage(out vec4, in vec2)` and native Kaiju `vec4 look(vec2 at)`, optional `// @kaiju note/fps/curve/tube/glow/wide/fade/glyphs` header directives, `iPlugin[2]` reactive uniforms, built-in overrides, and live hot-reload on save.
- Plugins & community packs: opt-in by hand via `kaiju plugin list|enable|disable|new|install|remove` or `plugin = <name>` in config. Built-in opt-in plugins: `workspace`, `context`, `agent-monitor`, `palette`, `broadcast`, `reactive`. Community packs live in `~/.config/kaiju/plugins/<name>/` with `plugin.conf`, `shaders/`, `layouts/`, `themes/`, `[hooks]`, and `[commands]`. Extended `ctl` primitives: `subscribe`, `picker`, `status-item`, `badge`, `shader-var`, `session`, `agents`, `broadcast`, `plugins`.
- Headless rendering/verification (no Wayland compositor needed):
  ```sh
  kaiju --config=/dev/null --shader=neon --shot=out.png --shot-size=720x450 -e sh -c 'echo hi'
  ```

## Safety Rules

- **Prefer per-window `kaiju ctl`** (`shader`, `background`, `opacity`) unless
  the user explicitly asks to change their saved global config.
- **Do not close existing user panes or tabs** (`kaiju ctl close`) unless the
  user asked or you created the pane yourself for a temporary task.
- **Do not send destructive commands** to panes running an unknown foreground
  process; inspect `kaiju ctl --json ls` (`foreground`, `cwd`, `title`) first.
- **Respect clipboard privacy**: Kaiju defaults to `osc52 = copy-enabled`; OSC 52
  reads require `osc52 = enabled` (or `paste-enabled` / `clipboard-read = true`).
