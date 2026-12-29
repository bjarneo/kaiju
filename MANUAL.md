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
| `none` | No effect |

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
| `src/config.blood`, `src/keys.blood`, `src/main.blood` | The settings, the keys and the command line |
| `native/` | The C code for Wayland, EGL, the PTY, the fonts and the image files |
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
