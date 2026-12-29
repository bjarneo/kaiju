<h1 align="center">
  <a href="https://bjarneo.github.io/kaiju/">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.svg">
      <img src="assets/logo-light.svg" width="420" alt="Kaiju. Written in Blood.">
    </picture>
  </a>
</h1>

Kaiju is a terminal with 11 shaders, transparent glass, split panes, and tabs with kanji numbers. On Omarchy, it follows the colors of your theme.

**Linux only.** Kaiju needs a Wayland desktop. It does not run on macOS, Windows or X11.

**[Try it in your browser](https://bjarneo.github.io/kaiju/).** The page runs the same shader code as the terminal.

[![The shaders of Kaiju change to the beat of a song](assets/kaiju.webp)](https://bjarneo.github.io/kaiju/)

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

```sh
kaiju shader matrix
kaiju background next
kaiju opacity 0.8
```

All open windows follow at once.

| Key | Action |
|---|---|
| `ctrl+shift+s` | Choose a shader |
| `ctrl+shift+b` | Choose a background |
| `ctrl+shift+o` | Turn the transparent mode on or off |
| `ctrl+shift+t` | Open a tab |
| `ctrl+shift+r`, `ctrl+shift+d` | Split to the right, or down |
| `ctrl+shift+l` | Choose a layout for the panes |
| `ctrl+shift+f1` | Show all keys |

[MANUAL.md](MANUAL.md) has all keys and settings. It also shows how to add your own shader.

## License

Kaiju has the [MIT license](LICENSE). The Wayland protocols in `native/protocol`, the fonts in `docs/fonts` and the music of the film keep their own licenses.
