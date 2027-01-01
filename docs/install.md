# Install

Kaiju is for Linux only. It needs a Wayland desktop and OpenGL 3.3. It does not run on X11.

## Use a release

The [latest release](https://github.com/bjarneo/kaiju/releases/latest) has archives for x86_64 and arm64 with SHA-256 sums. They need glibc 2.34 or newer.

The archive has the folders `bin` and `share`. To install Kaiju for your user, unpack the archive in `~/.local`:

```sh
tar -xzf kaiju-*.tar.gz --strip-components=1 -C ~/.local
~/.local/bin/kaiju
```

## Update

Once installed, run:

```sh
kaiju update          # interactive updater with live download bar & SHA-256 check
kaiju update --check  # check if a newer release is live
kaiju update --yes    # install without prompting
```

When a newer version is live, open Kaiju windows also show a clickable `↑ vX.Y.Z` pill in the top-right (disable with `check-updates = false` in `~/.config/kaiju/config`).

## Build from source

1. Install the packages. These names are for Arch.

   ```sh
   sudo pacman -S --needed git make clang wayland libxkbcommon mesa freetype2 harfbuzz fontconfig libpng libjpeg-turbo libwebp
   ```

2. Install [Blood](https://blood-lang.org) 0.0.22.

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

`make install` writes these files into `~/.local`:

- `bin/kaiju` and the link `bin/kaijuclient`
- the desktop entry and the icon
- the terminfo entries `kaiju` and `kaiju-direct`

`make uninstall` removes them.

### Install for all users

```sh
make
sudo make install PREFIX=/usr/local
```

### Use a newer Blood on the same computer

Kaiju needs Blood 0.0.22. If you have a newer Blood, install version 0.0.22 beside it:

```sh
blood toolchain install 0.0.22
BLOOD_TOOLCHAIN=0.0.22 make install
```

## The icon on Omarchy

On Omarchy the app icon has the colors of the theme, as the icons of the other apps. Start Kaiju 1 time after the install. Kaiju then writes a template for each icon set to `~/.config/omarchy/icons`, and Omarchy draws the icon again at each change of the theme.

To use a drawing of your own, edit `~/.config/omarchy/icons/<set>/org.omarchy.kaiju.svg.tpl` and remove the line `Kaiju writes this file`. Then run `omarchy-theme-set-icons`.

## Make Kaiju the default terminal

Omarchy uses the first line of `~/.config/xdg-terminals.list`:

```sh
sed -i '1i org.omarchy.kaiju.desktop' ~/.config/xdg-terminals.list
```

To go back, delete that line.
