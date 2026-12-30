# The Kaiju manual

[README.md](README.md) shows how to install Kaiju. This manual has the shaders, the keys, the settings and the development commands.

Kaiju is for Linux only, and it needs a Wayland desktop.

## Install options

`make install` puts Kaiju in `~/.local`. To install it for all users, build it first, and then set `PREFIX`:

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
| `none` | No effect. This is the default |

Press `ctrl+shift+s` to open the menu. The window shows each shader while you move through the list. You can also use the command line, and all open windows follow:

```sh
kaiju shader matrix
kaiju shader next
```

To add your own shader, put a `.glsl` or `.frag` file with a `mainImage` function in `~/.config/kaiju/shaders`. Kaiju supports `iResolution`, `iTime` and `iChannel0`. The `ghostty.frag` file of the Kaiju theme runs without a change.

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

## Keys

| Key | Action |
|---|---|
| `ctrl+shift+c`, `ctrl+shift+v` | Copy and paste |
| `ctrl+shift+t` | Open a tab |
| `ctrl+tab`, `ctrl+1` to `ctrl+9` | Go to a tab |
| `ctrl+shift+page_up`, `ctrl+shift+page_down` | Move a tab |
| `ctrl+shift+n` | Open a window in the same folder |
| `ctrl+shift+s` | Choose a shader |
| `ctrl+shift+period`, `ctrl+shift+comma` | Next and previous shader |
| `ctrl+shift+b`, `ctrl+shift+g` | Choose a background, or go to the next one |
| `ctrl+shift+o` | Turn the transparent mode on or off |
| `ctrl+shift+f` | Search |
| `ctrl+plus`, `ctrl+minus`, `ctrl+0` | Change the size of the font |
| `ctrl+shift+up`, `ctrl+shift+down` | Go to the previous or next prompt |
| `f11` | Fullscreen |
| `ctrl+shift+f1` | Show all keys |

The keys for splits and layouts are in [Panes](#panes).

Hold `ctrl` and click to open a link. Hold `shift` to select text while a program uses the mouse. Hold `ctrl` or `alt` and drag to select a block.

To change a key, add a line to the settings file. The action `none` removes a key.

```
key = alt+shift+enter=split-right
key = alt+enter=split-down
key = ctrl+shift+k=none
key = alt+g=text:git status\n
```

These actions have no key: `close-tab`, `next-layout`, `previous-layout`, `swap-left`, `swap-right`, `swap-up` and `swap-down`. The `swap` actions put the pane in the place of the pane next to it.

## Settings

The first start writes `~/.config/kaiju/config` with all settings and their default values. Open windows follow when you save the file.

```
font-size = 10
padding = 20
margin = 8
shader = phosphor
opacity = 0.9
background-image = omarchy
background-dim = 0.6
tab-numbers = kanji
```

Each setting also works for one window, for example `kaiju --shader=neon --opacity=0.8`.

### Colors

Kaiju reads the 16 ANSI colors, the background, the cursor and the selection from the current Omarchy theme. It changes them when you change the theme. To replace one color, use `palette = 1=#ff5555`, `background = #101010` or `foreground = #eeeeee`.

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

## Compatibility

Kaiju sets `TERM=xterm-256color`, so programs also work over SSH without a terminfo file. It supports:

- True color, all underline styles, hyperlinks, and ligatures
- The kitty keyboard protocol, `modifyOtherKeys`, and bracketed paste
- All mouse modes, focus events, and synchronized output
- Kitty graphics and Sixel images
- Emoji sequences, wide characters, and input methods
- OSC 52 copy. A program can read the clipboard only with `clipboard-read = true`

Kaiju does not run on X11.

## Development

```sh
make        # build
make test   # run the tests
```

To draw a window into a file without a screen, use `--shot`:

```sh
build/kaiju --config=/dev/null --shader=neon --shot=neon.png --shot-size=720x450 -e fastfetch
```

| Path | Content |
|---|---|
| `src/parse.blood`, `src/osc.blood` | The escape sequences |
| `src/term.blood`, `src/grid.blood`, `src/cell.blood` | The screen and the scrollback |
| `src/render.blood`, `src/shaders.blood`, `src/glyphs.blood`, `src/sprite.blood` | The picture |
| `src/app.blood`, `src/split.blood` | The window, and the panes with their layouts |
| `src/ctl.blood` | The local control socket protocol and `kaiju ctl` client |
| `src/config.blood`, `src/keys.blood`, `src/main.blood` | The settings, the keys and the command line |
| `native/` | The C code for Wayland, EGL, the PTY, the control socket, the fonts and the image files |
| `skills/kaiju/` | The agent skill for controlling and scripting Kaiju |
| `tools/` | Generators for the width table, the Wayland protocols and the shaders of the page |
| `docs/` | The page at https://bjarneo.github.io/kaiju/ |

The page runs the shaders of the terminal in WebGL 2. After you change a shader, write `docs/shaders.js` again:

```sh
python3 tools/site.py
```

To see the page on your computer, run `python3 -m http.server -d docs` and open `http://localhost:8000`.

### Release

The workflow `.github/workflows/release.yml` builds Kaiju for Linux on x86_64 and arm64. It runs the tests, draws a window with each shader, and publishes the archives with their SHA-256 sums.

1. Set `VERSION` in `src/osc.blood`, and commit the change.
2. Push a tag with the same version:

   ```sh
   git tag -a v0.2.0 -m "Kaiju 0.2.0"
   git push origin main v0.2.0
   ```

To test all steps without a release, run `gh workflow run release.yml`.
