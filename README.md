<h1 align="center">
  <a href="https://bjarneo.github.io/kaiju/">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.svg">
      <img src="assets/logo-light.svg" width="420" alt="Kaiju">
    </picture>
  </a>
</h1>

Kaiju is a fast terminal for Linux with Wayland. It has 20 shaders, split panes with layouts, plugins, and the colors of your Omarchy theme.

**Linux only.** Kaiju needs a Wayland desktop. It does not run on macOS, Windows or X11.

**[Try it in your browser](https://bjarneo.github.io/kaiju/try/).** The page runs the same shader code as the terminal, and you can split its panes.

[![Kaiju with its shaders around ls and btop, with panes, themes, a community pack and SSH, and with 20 panes for the 20 shaders](assets/kaiju.webp)](https://bjarneo.github.io/kaiju/film/)

Click the picture to see the film with sound.

## Features

- **Panes and tabs.** Split to the right or down, or choose one of 9 layouts. Tabs show numbered labels, with optional kanji numbers.
- **Shaders.** 20 looks, from an old green monitor to a Game Boy screen — runnable per split pane, per window, or across all windows. Shadertoy and Ghostty shaders also work.
- **Glass and pictures.** Make the window transparent, or put a picture behind the text.
- **Command palette.** Find an action, a tab, a shader or a layout by its name.
- **Sessions.** Save your tabs, folders and layouts, and open them again later.
- **Broadcast.** Type in all panes at the same time.
- **Safe production.** The window changes when you work on a production server, as root or over SSH.
- **Coding agents.** See which agent works and which agent waits for you, and go to it with one key. You can limit an agent to the panes that it opened.
- **Reactive shaders.** The shader reacts to the load of your computer and to your typing.
- **Plugin packs.** Put shaders, layouts, themes, commands and scripts in one folder.
- **Scripts.** `kaiju ctl` opens panes, runs commands, sends keys, reads text, makes pictures and prints events. A pane shows the label `REMOTE` while a program controls it. `kaiju --headless` runs without a screen, for CI and for tests of terminal programs.
- **Links and search.** Open links from the keyboard, search the scrollback, and send output to any program.
- **Server mode.** Run all windows in one process.
- **Self-updater.** Click the live `↑ vX.Y.Z` badge or run `kaiju update` for a live download bar, SHA-256 verification, and atomic install.

The [full feature list](docs/features.md) has everything.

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

Kaiju starts without a shader and without plugins. Choose what you want:

```sh
kaiju shader matrix           # or press ctrl+shift+s
kaiju layout main             # each new tab starts with this layout
kaiju background omarchy      # your wallpaper behind the text
kaiju opacity 0.8
kaiju plugin list
kaiju plugin enable palette   # then press ctrl+shift+p
```

All open windows follow at once.

| Key | Action |
|---|---|
| `ctrl+shift+s` | Choose a shader (`Tab`/`←→`: pane, window or all) |
| `ctrl+shift+x`, `ctrl+shift+alt+x` | Toggle shader off/on (window, or active pane) |
| `ctrl+shift+b` | Choose a background |
| `ctrl+shift+o` | Turn the transparent mode on or off |
| `ctrl+shift+t` | Open a tab |
| `ctrl+shift+r`, `ctrl+shift+d` | Split to the right, or down |
| `ctrl+shift+l` | Choose a layout for the panes |
| `ctrl+shift+f` | Search the scrollback |
| `ctrl+shift+y` | Open a link with the keyboard |
| `ctrl+shift+f1` | Show all keys |

To control an open window from a script, use `kaiju ctl`:

```sh
kaiju ctl run -- make test                       # in a pane at the side, with its output and exit code here
pane=$(kaiju ctl split --no-focus -- npm run dev)
kaiju ctl wait --pane=$pane --text='http://localhost'
kaiju ctl get-text --pane=$pane --lines=5
```

## Documentation

These pages are also on [the site](https://bjarneo.github.io/kaiju/docs/).

- [Features](docs/features.md)
- [Install](docs/install.md)
- [Plugins](docs/plugins.md)
- [Shaders](docs/shaders.md)
- [Panes and layouts](docs/panes.md)
- [Keys](docs/keys.md)
- [Settings](docs/settings.md)
- [Scripts](docs/scripting.md)
- [Compatibility](docs/compatibility.md)
- [Development](docs/development.md)

## Agent skill

The [agent skill](skills/kaiju/SKILL.md) teaches your coding agent to open panes, run commands, read their output and change the look of the window:

```sh
npx skills add bjarneo/kaiju
```

Without the skill, tell your agent to read `kaiju --skill`. [llms.txt](https://bjarneo.github.io/kaiju/llms.txt) lists the documentation for agents, and [AGENTS.md](AGENTS.md) is for agents that change the code of Kaiju.

## License

Kaiju has the [MIT license](LICENSE). The Wayland protocols in `native/protocol` and the fonts in `site/src/assets/fonts` keep their own licenses. The music of the film is ["Dance Of The Dead" by HoliznaCC0](https://freemusicarchive.org/music/holiznacc0/beats-from-the-crypt/), in the public domain.
