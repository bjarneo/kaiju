<h1 align="center">
  <a href="https://bjarneo.github.io/kaiju/">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.svg">
      <img src="assets/logo-light.svg" width="420" alt="Kaiju. Written in Blood.">
    </picture>
  </a>
</h1>

Kaiju is a fast Linux Wayland terminal written in Blood, with 19 shaders, an opt-in plugin system & community packs, transparent glass, split panes, tabs with kanji numbers, a shared server/client daemon, keyboard-driven URL and regex hints, modal scrollback search, client-side decorations, full `OSC 99` desktop notifications, and Omarchy theme integration.

**Linux only.** Kaiju needs a Wayland desktop. It does not run on macOS, Windows or X11.

**[Try it in your browser](https://bjarneo.github.io/kaiju/).** The page runs the same shader code as the terminal, and you can split its panes.

[![Kaiju puts a red border around a production server, becomes a blueprint with 4 agents, and then plays 9 games on a handheld screen](assets/kaiju.webp)](https://bjarneo.github.io/kaiju/#film)

Click the picture to see the film with sound.

## Install

Download a build for x86_64 or arm64 from the [latest release](https://github.com/bjarneo/kaiju/releases/latest), or build Kaiju in 3 steps.

1. Install the packages. These names are for Arch.

   ```sh
   sudo pacman -S --needed git make clang wayland libxkbcommon mesa freetype2 harfbuzz fontconfig libpng libjpeg-turbo libwebp
   ```

2. Install [Blood](https://blood-lang.org). Kaiju needs version 0.0.22.

   ```sh
   curl -fsSLO https://github.com/anomalyco/blood/raw/HEAD/tools/install/install.sh
   sh install.sh --version 0.0.22
   export PATH="$HOME/.blood/bin:$PATH"
   ```

3. Build Kaiju and start it.

   ```sh
   git clone https://github.com/bjarneo/kaiju
   cd kaiju
   make install
   ~/.local/bin/kaiju
   ```

## Use

Kaiju starts without a shader. To choose one, press `ctrl+shift+s`. You can also change the look from the command line:

```sh
kaiju shader kaiju
kaiju shader new wave      # create ~/.config/kaiju/shaders/wave.glsl
kaiju layout new ide       # create ~/.config/kaiju/layouts/ide.conf
kaiju plugin list          # list opt-in built-in plugins & community packs
kaiju plugin enable palette
kaiju background next
kaiju opacity 0.8
```

All open windows follow at once.

To control one open window from a script, a Blood program or an agent, use `kaiju ctl`:

```sh
kaiju ctl ls
kaiju ctl new-tab --layout=main -- nvim
kaiju ctl split --direction=right -- make test
kaiju ctl send --pane=2 --enter "git status"
kaiju ctl get-text --pane=2
kaiju ctl shader phosphor
```

Every Kaiju window listens on a private Unix socket and exports `KAIJU_SOCKET` and `KAIJU_PANE` to its shells. Pass `--json` to any `kaiju ctl` command for structured output.

To share one Wayland connection, EGL context, and font cache across many windows, run Kaiju in server/client mode:

```sh
kaiju --server &
kaijuclient            # or: kaiju client --working-directory="$PWD"
```

| Key | Action |
|---|---|
| `ctrl+shift+s` | Choose a shader (`Shift+Enter` for this window only) |
| `ctrl+shift+x` | Toggle shader off/on for this window only |
| `ctrl+shift+b` | Choose a background |
| `ctrl+shift+o` | Turn the transparent mode on or off |
| `ctrl+shift+t` | Open a tab |
| `ctrl+shift+r`, `ctrl+shift+d` | Split to the right, or down |
| `ctrl+shift+l` | Choose a layout for the panes |
| `ctrl+shift+f` | Modal scrollback search |
| `ctrl+shift+y` | Keyboard URL hint mode |
| `ctrl+shift+u` | Unicode hex input |
| `ctrl+shift+f1` | Show all keys |

[MANUAL.md](MANUAL.md) covers server/client mode, URL & custom regex hints, `pipe-*` bindings, modal search, CSD, `OSC 99` notifications, fonts & color themes, terminfo, `kaiju ctl`, Blood scripting, and benchmarks.

## Agent skill

Kaiju ships an agent skill in [skills/kaiju/SKILL.md](skills/kaiju/SKILL.md) so AI coding agents can inspect panes, split layouts, run commands, and control shaders over `kaiju ctl`:

```sh
npx skills add bjarneo/kaiju
```

## License

Kaiju has the [MIT license](LICENSE). The Wayland protocols in `native/protocol` and the fonts in `site/src/assets/fonts` keep their own licenses. The music of the film is ["Level 3" by HoliznaCC0](https://freemusicarchive.org/music/holiznacc0/chiptunes), in the public domain.
