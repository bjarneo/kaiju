---
name: kaiju
description: >-
  Control the Kaiju terminal with `kaiju ctl`: run a command in a side pane,
  wait for a text or for the end of a program, open tabs and split panes, use
  layouts, send keys, read output, wait for events, show menus, badges and
  status text, save sessions, and change shaders, backgrounds and opacity. Also
  use this skill to turn on or write Kaiju plugins, to write shaders and
  layouts, and to change `~/.config/kaiju/config`.
---

# Kaiju

Kaiju is a terminal for Linux with Wayland. This skill can be newer than the installed Kaiju. If a command does not exist, read `kaiju --skill`, the skill of the installed version, or `kaiju ctl --help`.

Each window listens on a private Unix socket. Kaiju sets `KAIJU_SOCKET` and `KAIJU_PANE` for each program that it starts. `kaiju ctl` uses the first of these windows:

1. The window of `--socket=PATH`
2. The window of `$KAIJU_SOCKET`
3. The newest window in `$XDG_RUNTIME_DIR/kaiju/`

If you work outside Kaiju, list the windows first and name the socket:

```sh
kaiju ctl --json windows
kaiju ctl --socket=/run/user/1000/kaiju/kaiju-12345.sock --json ls
```

- `--json` gives the answer as JSON. Use it when you parse the answer.
- The exit code is 0, or 2 with a message when the command fails. `run` and `wait` have their own exit codes.
- Without `--pane`, the commands `get-text`, `mark`, `shot`, `run`, `send`, `key`, `split`, `close`, `badge`, `new-tab` and `agent-state` use the pane that they run in, `$KAIJU_PANE`. `--pane=focused` is the pane with the keyboard.

## Run a command in a side pane

Use `run` for a command that the user wants to see, or must answer, such as a password for `sudo`. Use your own shell tool for other commands.

```sh
kaiju ctl run -- make test                    # print the output and return the exit code
kaiju ctl run 'make 2>&1 | tail -40'          # 1 argument runs in sh, with pipes and quotes
kaiju ctl run --timeout=100 --lines=60 -- make test
kaiju ctl run --tab -- make test              # in a tab behind, so the pane of the user keeps its size
```

- The pane opens next to your pane, without the keyboard. It closes when the command ends. `--keep` keeps it open.
- The command runs in your current folder, with the environment of the window. Write a variable in the command: `kaiju ctl run 'CI=1 make test'`.
- If the command waits for the user, tell the user to go to the pane.
- After `--timeout`, the exit code is 124 and the command continues. The message has the ID of its pane. Wait for the end, read the text and close the pane:

```sh
kaiju ctl wait --pane=7 --exit --timeout=100
kaiju ctl get-text --pane=7 --lines=60
kaiju ctl close --pane=7
```

If your shell tool has a time limit, give `run` a shorter one. If your tool stops `run`, the command also continues. Find its pane with `kaiju ctl --json ls`.

## Wait

```sh
pane=$(kaiju ctl split --no-focus -- npm run dev)            # a server needs its own pane
kaiju ctl wait --pane=$pane --text='http://localhost'        # until a line matches, as in grep -E. Print the line
kaiju ctl wait --pane=2 --exit                               # until the program ends, or the command in the shell
kaiju ctl wait --pane=2 --idle=3                             # until there is no new text for 3 seconds
kaiju ctl wait --pane=3 --agent=waiting,idle --timeout=1800  # until a coding agent needs an answer or is done
```

- The time limit is 60 seconds. `--timeout=SECONDS` sets another limit.
- Do not use `sleep` or a loop with `get-text`.
- `--text` also finds the text that is on the screen already. To find only new text, add `--since=MARK`.
- `--text` also finds the command that you typed. To find only its output, use `^` and `$`, such as `--text='^DONE$'`.
- The exit code is 0 when the condition is true, 1 when the program ended before this, 124 after the time limit, and 220 for an error. `--exit` returns the code of the program.
- The code of a command in a shell is known only when the shell sends `OSC 133`. If not, `--exit` returns 0, and `code` in the JSON is -1.

## Read

```sh
kaiju ctl --json status                   # shader, opacity, layout, tab, pane, title
kaiju ctl --json ls                       # all tabs and panes: id, cwd, title, program, foreground, cols, rows, ended, status
kaiju ctl get-text --pane=2               # the screen of pane 2
kaiju ctl get-text --pane=2 --lines=80    # the last 80 lines
kaiju ctl get-text --pane=2 --all         # the screen and the scrollback
kaiju ctl get-text --pane=2 --last-command   # the output of the last command. In the JSON, code is its exit code
mark=$(kaiju ctl mark --pane=2)           # a mark at the end of the text
kaiju ctl get-text --pane=2 --since=$mark    # only the text after the mark
kaiju ctl shot --pane=2 pane.png          # a picture of the text, to check colors and drawing
kaiju ctl shot --window window.png        # the window as the user sees it
```

- The JSON of `get-text` has a new mark in `mark`. Use it for the next read with `--since`.
- A full-screen program, such as an editor, always gives its screen. For a program that draws its text again, read the screen.
- `--last-command` needs a shell that sends `OSC 133`. If the command fails for this reason, use a mark.

`program` is the first program of the pane, such as the shell. `foreground` is the program that the shell started. It is empty while the shell waits for a command. `remote` is true while a program controls the pane. `owner` is the pane of the program that opened the pane, or 0 for a pane of the user.

## Tabs and panes

```sh
kaiju ctl new-tab [--cwd=DIR] [--layout=NAME] [--title=TEXT] [--no-focus] [-- CMD...]
kaiju ctl split [--pane=ID] [--direction=right|down|auto] [--cwd=DIR] [--no-focus] [-- CMD...]
kaiju ctl close [--pane=ID | --tab=N]
kaiju ctl focus [--pane=ID | --tab=N | left|right|up|down]
kaiju ctl layout <NAME|next|previous> [--fill]
kaiju ctl resize <left|right|up|down>
kaiju ctl swap <left|right|up|down>
kaiju ctl zoom
kaiju ctl even
```

- `new-tab` and `split` print the ID of the new pane. With `--json`, the ID is in `pane`.
- Always use `--no-focus`. Without it, the keyboard of the user moves to the new pane while they type.
- A split ends the layout of the tab. To keep a layout, use `kaiju ctl layout NAME --fill`.
- The layouts are `even`, `main`, `main-right`, `golden`, `focus`, `wide-centre`, `thirds`, `stacked`, `grid`, and the layouts of the user. `kaiju layout list` shows all of them.

## Send keys

```sh
kaiju ctl send --pane=2 --enter "make test"      # type the text and press Enter
kaiju ctl key --pane=2 ctrl+c                    # press keys: a character, or enter, escape, tab, up, page_down, f5, shift+tab
kaiju ctl key --pane=2 down down enter           # move in a menu
kaiju ctl send --pane=2 --raw 'literal \n text'  # do not change \n, \r, \t and \xNN
printf 'echo hi\n' | kaiju ctl send --pane=2     # read standard input
kaiju ctl send --pane=2 --paste --enter < prompt.md   # a text with 2 or more lines, as one paste
kaiju ctl action fullscreen                      # run an action of the settings
```

A pane that you open or type in shows the label `REMOTE` to the user. The label ends when the user types there, or 60 seconds after your last command for the pane.

## Work in the shell of a pane

To keep the folder and the variables between 2 commands, type in a shell:

```sh
pane=$(kaiju ctl split --no-focus --direction=right --cwd="$PWD")
mark=$(kaiju ctl mark --pane=$pane)
kaiju ctl send --pane=$pane --enter "make test"
kaiju ctl wait --pane=$pane --exit --timeout=100
kaiju ctl get-text --pane=$pane --since=$mark
```

## Events

`kaiju ctl subscribe` stays open and prints one line of JSON for each event:

```json
{"event":"bell","pane":2,"tab":1,"value":"~/site","code":0,"duration_ms":0}
```

The events are `command-start`, `command-end`, `title-changed`, `cwd-changed`, `bell`, `focus-changed`, `pane-close`, `shader-changed` and `broadcast-changed`. `command-end` has the exit code in `code` and the time in `duration_ms`. `command-start` and `command-end` need a shell that sends `OSC 133`.

The command does not end by itself. Use a time limit:

```sh
timeout 60 kaiju ctl subscribe | grep -m1 '"event":"pane-close"'
```

## Show something to the user

```sh
kaiju ctl toast "The build is done"
kaiju ctl badge --pane=2 --color=#e5484d "FAILED"             # no text removes the badge
kaiju ctl status-item --id=ci --bg=#e5484d "CI failed"        # no text removes it
kaiju ctl picker --title="Branch" "main|stable|main" "dev|new|dev"
```

`picker` opens a menu and waits for the user. An item is `label|note|value`, as an argument or as a line on standard input. The command prints the value. If the user cancels, the exit code is 2.

## Look

These commands change one window or one pane. They do not change the settings file:

```sh
kaiju ctl shader [--window|--pane[=ID]|--all] <NAME|none|toggle|next|previous|reset>
kaiju ctl background <none|omarchy|FILE|next|previous>
kaiju ctl opacity <0.0..1.0|toggle>
kaiju ctl title [--pane=ID] "Text"
kaiju ctl shader-var <0..7> <NUMBER>      # send a number to iPlugin[2] in the shader
kaiju ctl reload                          # read the settings file again
```

These commands change the settings file (or target one window/pane with `--window` / `--pane`):

```sh
kaiju shader [--window|--pane[=ID]|--all] <NAME|list|toggle|next|previous|reset>
kaiju background <none|omarchy|FILE|list|next>
kaiju layout <NAME|none|list>
kaiju opacity <0.0..1.0>
kaiju set <KEY> <VALUE>
kaiju update [--check|--yes|--force]
```

The shaders are `kaiju`, `phosphor`, `matrix`, `trinitron`, `plasma`, `vhs`, `hologram`, `neon`, `aurora`, `rain`, `paper`, `ember`, `snow`, `starfield`, `water`, `amber`, `gameboy`, `blueprint`, `cyber`, `monster` and `none`. The default is `none`.

## Sessions, broadcast and agents

```sh
kaiju ctl session save NAME       # tabs, layouts, titles, folders and the shader
kaiju ctl session restore NAME    # add the tabs of the session to the window
kaiju ctl session list
kaiju ctl session delete NAME
kaiju ctl broadcast               # print on or off
kaiju ctl --json agents           # the coding agents in the panes: pane, agent, status, cwd, summary, reported
kaiju ctl agent-state waiting     # tell Kaiju your own state: working, waiting, idle, done or clear
```

- `session restore` starts a shell in each pane. It does not start the old programs again.
- The states of an agent are `working`, `waiting`, `idle` and `done`. `reported` is true when the agent gave the state itself with `agent-state`. If not, Kaiju guessed the state from the screen.
- The plugin `agent-monitor` shows these states in the window. To connect the hooks of Claude Code to `agent-state`, see https://bjarneo.github.io/kaiju/docs/plugins.md#let-the-agent-report-its-state.

## Plugins

All plugins are off at the start:

```sh
kaiju plugin list
kaiju plugin enable NAME
kaiju plugin disable NAME
kaiju ctl --json plugins    # the same list as JSON
```

| Plugin | Effect |
|---|---|
| `palette` | A menu for actions, tabs, shaders and layouts on `ctrl+shift+p` |
| `workspace` | Keys and a menu for sessions and projects |
| `broadcast` | `ctrl+shift+i` sends the keys to all panes of the tab |
| `context` | A border, a badge and a shader on production servers, as root and over SSH |
| `agent-monitor` | Shows the coding agents, and goes to the one that waits |
| `reactive` | The shader reacts to the load and to typing |

A pack is a folder in `~/.config/kaiju/plugins/NAME/` with `plugin.conf`, `shaders/`, `layouts/`, `themes/` and scripts. Make one with `kaiju plugin new NAME`, and then turn it on:

```ini
name = tide
description = Tools for the sea
version = 0.1.0

[commands]
hello = ./hook.sh

[key-bindings]
plugin:tide:hello = ctrl+shift+h

[hooks]
command-end = ./hook.sh
```

A script gets `KAIJU_SOCKET`, `KAIJU_PLUGIN` and `KAIJU_PLUGIN_DIR`. A hook also gets the event as JSON on standard input. `exec = ./worker.sh` starts a program that runs as long as the window is open.

## Test a terminal program without a screen

`kaiju --headless` starts a window that the user does not see. It needs no desktop, so it works in CI and in a container:

```sh
k() { kaiju ctl --socket=/tmp/app.sock "$@"; }
kaiju --headless --socket=/tmp/app.sock -W 100x30 -e ./app &
k wait --text='Ready'        # a text that the program shows
k key down enter
k get-text
k shot app.png
kill $!
```

- `--socket=PATH` is necessary. `-W` sets the columns and the rows, and the default is `80x24`.
- The window closes when the program ends, and the exit code is the code of the program. `--hold` keeps the last screen.

## Settings

- The file is `~/.config/kaiju/config`. It has lines such as `key = value`, and sections such as `[bell]`, `[url]`, `[key-bindings]`, `[plugin:NAME]` and `[context:NAME]`.
- A comment needs its own line. A comment after a value is an error or a part of the value.
- Open windows follow when the file changes.
- After each change, run `kaiju -C`. The exit code is 0, or 230 with the number of the wrong line.
- For one window, use options such as `kaiju -o bell.visual=yes --shader=neon`.

## Your own shaders and layouts

- `kaiju shader new NAME` makes `~/.config/kaiju/shaders/NAME.glsl`. With `--shadertoy`, the file uses `mainImage`.
- `kaiju layout new NAME` makes `~/.config/kaiju/layouts/NAME.conf`, with a line such as `splits = cols(*65, 35: rows(60, 40))`.
- Open windows load both again when the file changes.

To look at a shader without a window on the screen, write a picture at the start:

```sh
kaiju --config=/dev/null --shader=neon --shot=out.png --shot-size=720x450 -e sh -c 'echo hi; sleep 5'
```

## The socket

Send one JSON object and a line feed. The answer is one JSON object with `"ok": true`, or `"ok": false` and `error`.

```sh
printf '{"op":"split","direction":"right"}\n' | socat - UNIX-CONNECT:"$KAIJU_SOCKET"
```

`op` is the name of the command. The other fields are `pane`, `tab`, `lines`, `all`, `fill`, `enter`, `raw`, `paste`, `no_focus`, `since`, `last_command`, `window`, `timeout`, `idle`, `exit`, `keep`, `new_tab`, `agent`, `direction`, `cwd`, `layout`, `title`, `value`, `text`, `id`, `color`, `bg`, `index`, `float_val`, `cmd` and `items`. `pane` 0 is the pane with the keyboard. The keys of `key` are in `items`. The file of `shot` is in `value`, with its full path. The command of `run` is in `cmd`, and the expression of `wait` is in `text`. Their answer comes when they end.

## Rules

- If an error says that `remote-control = own` is set, you control only your own pane and the panes that you opened. If `KAIJU_SOCKET` is empty or `remote-control = off` is set, the user disabled remote control. Do not change this setting, and do not go around it. Ask the user when you need remote control or another pane.
- Change one window with `kaiju ctl`. Change the settings file only when the user asks for a permanent change.
- Do not close a tab or a pane that you did not open.
- If `remote` is false less than 60 seconds after your last command for the pane, the user typed there. Ask the user before you send more keys to it.
- Before you send keys to a pane, look at it with `kaiju ctl --json ls` and `kaiju ctl get-text`. A program in the pane receives the keys.
- Do not turn on the broadcast mode unless the user asks for it. If it is on, your keys go to all panes of the tab.
- Do not install or turn on a plugin pack from the internet unless the user asks for it. A pack runs programs with the rights of the user.
- Do not set `osc52` to `paste-enabled` or `enabled` unless the user asks for it. A program can then read the clipboard.

The complete documentation is at https://bjarneo.github.io/kaiju/llms.txt. It lists each document as Markdown.
