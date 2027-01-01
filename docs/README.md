# Kaiju documentation

Kaiju is a terminal for Linux with Wayland. These pages describe version 0.8.

| Page | Content |
|---|---|
| [Features](features.md) | Everything that Kaiju can do, in one list |
| [Install](install.md) | The release archives, a build from source, and the default terminal |
| [Plugins](plugins.md) | The 6 built-in plugins, and your own plugin packs |
| [Shaders](shaders.md) | The 20 shaders, and how to write one |
| [Panes and layouts](panes.md) | Splits, the 9 layouts, and how to write one |
| [Keys](keys.md) | All keys, all actions, link hints, search and pipes |
| [Settings](settings.md) | The settings file, fonts, colors, backgrounds, bells and notifications |
| [Scripts](scripting.md) | `kaiju ctl`, commands in a side pane, events, menus, pictures, the socket, a window without a screen, and server mode |
| [Compatibility](compatibility.md) | The escape sequences and protocols that Kaiju supports |
| [Development](development.md) | Build, test, source files, the web page and releases |

Coding agents can read these pages as Markdown. The list is at https://bjarneo.github.io/kaiju/llms.txt.

## Start here

```sh
kaiju                             # open a window
kaiju shader matrix               # choose a shader for all windows
kaiju layout main                 # start each new tab with a layout
kaiju plugin enable palette       # turn on the command palette
kaiju ctl split --direction=right # control the window from its own shell
```

Press `ctrl+shift+f1` in Kaiju to show all keys. Run `kaiju --help` to show all options.
