# Plugins

Kaiju has 6 built-in plugins. All plugins are off at the start.

```sh
kaiju plugin list                 # show all plugins and their state
kaiju plugin enable palette       # turn a plugin on
kaiju plugin disable palette      # turn it off
```

These commands write the settings file, and open windows follow. You can also write the lines yourself:

```ini
plugin = palette
plugin = workspace
```

| Plugin | Key | What it does |
|---|---|---|
| [`palette`](#palette) | `ctrl+shift+p` | A menu with search for actions, tabs, shaders and layouts |
| [`workspace`](#workspace) | `ctrl+shift+alt+s`, `ctrl+shift+alt+r` | Save and open sessions, and open projects |
| [`broadcast`](#broadcast) | `ctrl+shift+i` | Type in all panes of the tab |
| [`context`](#context) | none | Change the window on a production server, as root or over SSH |
| [`agent-monitor`](#agent-monitor) | `ctrl+shift+a`, `ctrl+shift+alt+a` | Show the coding agents, and go to the one that waits |
| [`reactive`](#reactive) | none | The shader reacts to the load and to your typing |

A plugin does not replace a key that you set. To use a different key, see [Change a key](keys.md#change-a-key).

## `palette`

Press `ctrl+shift+p`, type a part of a name, and press `Enter`. The menu has:

- 15 actions of Kaiju, such as a split, fullscreen or a new tab
- The actions of the plugins that are on
- The open tabs
- The commands of your plugin packs
- All shaders, for this window only
- All layouts

## `workspace`

A session holds the tabs of a window, with the title, the layout, the panes and the folder of each pane.

| Key or command | Effect |
|---|---|
| `ctrl+shift+alt+s` | Save the session `default` |
| `ctrl+shift+alt+r` | Open the menu of sessions and projects |
| `kaiju ctl session save NAME` | Save a session with a name |
| `kaiju ctl session restore NAME` | Open a session |
| `kaiju ctl session list` | Show the sessions |
| `kaiju ctl session delete NAME` | Delete a session |

Kaiju writes each session to `~/.config/kaiju/sessions/NAME.json`. When you open a session, Kaiju adds its tabs to the window and starts a shell in each pane. It does not start the old programs again.

Version 0.7.0 has one limit. If a tab uses a layout, all its panes open in the folder of the first pane. The panes of a tab without a layout open in their own folders.

```ini
[plugin:workspace]
# The menu lists each folder with a .git folder
projects = ~/Code
# The layout for a project
project-layout = main
# Save the session `last` when you close the window
auto-save = true
```

## `broadcast`

Press `ctrl+shift+i`. Your keys and your pastes now go to all panes of the tab. The panes have a red border, and the window shows `BROADCAST`. Press the same key to stop.

```sh
kaiju ctl broadcast on
kaiju ctl broadcast off
kaiju ctl broadcast          # print the state
```

Check the panes before you type. A command such as `rm` also runs in all of them.

## `context`

The window changes when the focused pane is in a place where you must be careful. It changes back when you leave.

| Rule | When | Badge | Border | Shader |
|---|---|---|---|---|
| `prod` | The title contains `prod`, `production`, `.prd` or `live-db` | `PROD` | Red | `amber` |
| `root` | The title contains `root@`, or `sudo`, `su` or `doas` runs | `ROOT` | Orange | none |
| `ssh` | `ssh`, `mosh` or `sftp` runs | `SSH` | Blue | none |

To change the shader of a rule, or to use no shader:

```ini
[plugin:context]
prod-shader =
root-shader = kaiju
ssh-shader = blueprint
```

Your own rules come first. One match is enough:

```ini
[context:staging]
# A part of the title
match-title = staging
# The name of the program
match-fg = kubectl
# A part of the folder
match-cwd = ~/infra
badge = STG
border = #f59e0b
shader = blueprint
```

The rules use the title and the name of the program. A server that does not set a title with its name does not match the rule `prod`.

## `agent-monitor`

Kaiju finds the panes with a coding agent, and it shows the state of each one. The top of the window shows the number of agents.

| State | Meaning |
|---|---|
| `working` | The agent writes text |
| `waiting` | The agent asks a question, or the bell rang |
| `idle` | The agent has no output for 3 seconds |
| `done` | The agent ended |

Press `ctrl+shift+alt+a` to go to the next agent that waits. Press `ctrl+shift+a` for the menu of all agents. If an agent waits in a pane without focus, Kaiju sends a notification.

Kaiju knows `claude`, `codex`, `aider`, `goose`, `opencode`, `gemini`, `agy`, `amp`, `cline` and `copilot`. It finds them by the name of the program or by the title of the pane. A title such as `cliamp` contains `amp`, so it also matches. To prevent this, write only the agents that you use:

```ini
[plugin:agent-monitor]
agents = claude, codex
idle-seconds = 3
notify = true
```

`kaiju ctl agents` prints the list, and `kaiju ctl --json agents` prints it as JSON.

## `reactive`

The shader gets brighter when the computer works, when a program writes text, and when you type. It works with `ember`, `aurora`, `cyber`, `water`, `snow`, `starfield` and `neon`.

```sh
kaiju plugin enable reactive
kaiju shader ember
```

```ini
[plugin:reactive]
# 0 to 3
intensity = 1.0
# The time between 2 measurements, 100 to 5000
interval-ms = 400
cpu = true
mem = true
activity = true
```

Your own shader can read the same values. See [React to the computer](shaders.md#react-to-the-computer).

## Plugin packs

A pack is a folder in `~/.config/kaiju/plugins/`. It can hold shaders, layouts, themes, commands, keys and scripts.

### Install a pack

```sh
kaiju plugin install github:user/pack    # from GitHub
kaiju plugin install ./my-pack           # from a folder
kaiju plugin enable pack
kaiju plugin remove pack                 # delete the pack
```

A git address also works. A new pack is off until you turn it on. A pack can run programs with your rights, so read its files before you turn it on.

### Make a pack

1. Make the files:

   ```sh
   kaiju plugin new tide
   ```

2. Turn the pack on:

   ```sh
   kaiju plugin enable tide
   ```

3. Change the files. Open windows load them again when you save.

```text
~/.config/kaiju/plugins/tide/
  plugin.conf          the name, the commands, the keys and the hooks
  hook.sh              a script
  shaders/tide.glsl    a shader
  layouts/wide.conf    a layout
  themes/deep.conf     colors, for theme = plugin:tide/deep
```

If you have your own shader or layout with the same name, Kaiju uses yours.

### `plugin.conf`

```ini
name = tide
description = Tools for the sea
version = 0.1.0

# A program that runs as long as the window is open
exec = ./worker.sh

[commands]
hello = ./hook.sh

[key-bindings]
plugin:tide:hello = ctrl+shift+h

[hooks]
command-end = ./hook.sh
bell = ./hook.sh

[context:lab]
match-title = lab
badge = LAB
border = #38bdf8
```

- The palette shows each command as `Plugin tide: hello`.
- A hook runs for each event, and it gets the event as JSON on standard input. The hook `*` gets all events. The events are in [Scripts](scripting.md#events).
- A pack can also have `[regex:NAME]` sections. See [Links and patterns](keys.md#links-and-patterns).

Each script gets these variables:

| Variable | Value |
|---|---|
| `KAIJU_SOCKET` | The socket of the window, for `kaiju ctl` |
| `KAIJU_PLUGIN` | The name of the pack |
| `KAIJU_PLUGIN_DIR` | The folder of the pack |

This hook shows a message when a command fails:

```sh
#!/bin/sh
code=$(jq -r .code)
[ "$code" = 0 ] || kaiju ctl toast "The command failed with code $code"
```
