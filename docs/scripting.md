# Scripts

`kaiju ctl` controls an open window. It works in a shell, in a script and in a coding agent.

```sh
# Run the tests in a pane at the side, and print their output. You stay in your pane
kaiju ctl run -- make test

# Start a server in a pane, and wait until it is ready
pane=$(kaiju ctl split --no-focus -- npm run dev)
kaiju ctl wait --pane=$pane --text='http://localhost'
```

- `kaiju shader matrix` changes the settings file, so all windows follow.
- `kaiju shader --window matrix` (or `kaiju ctl shader matrix`) changes one window, and `--pane` (or `--pane=ID`) changes one split pane.
- `--json` gives the answer as JSON.
- The exit code is 0, or 2 with a message when the command fails. An option that the command does not have is an error. `run` and `wait` have [more exit codes](#exit-codes).

## Which window

`kaiju ctl` uses the first of these windows:

1. The window of `--socket=PATH`
2. The window of `$KAIJU_SOCKET`. Kaiju sets this variable for each program that it starts
3. The newest window in `$XDG_RUNTIME_DIR/kaiju/`

`kaiju ctl windows` lists the windows. To choose the socket yourself, start Kaiju with `--socket=PATH`. Only your user can open the socket.

## Which pane

A command with `--pane=ID` uses this pane. Without `--pane`, these commands use the pane that they run in: `get-text`, `mark`, `shot`, `run`, `send`, `key`, `split`, `close`, `badge`, `new-tab`, `agent-state` and `shader --pane`. Kaiju writes the ID of this pane to `$KAIJU_PANE`.

- `--pane=focused` is the pane with the keyboard. A command that does not run in a pane also uses it.
- `wait` needs `--pane` when it runs in a pane.
- `focus`, `layout`, `resize`, `swap`, `zoom`, `even` and `broadcast` change the tab in front.
- `title` without `--pane` sets the title of the window.

## Run a command

`kaiju ctl run` runs a command in a new pane. It waits for the end of the command, prints the output and returns the exit code:

```sh
kaiju ctl run -- make test
kaiju ctl run 'make 2>&1 | grep -i warning'      # 1 argument can have pipes and quotes
kaiju ctl run --timeout=300 --lines=50 -- make
```

You see the command while it runs. The keyboard stays in your pane. To answer a question of the command, such as the password for `sudo`, go to its pane. The pane closes when the command ends.

| Option | Effect |
|---|---|
| `--pane=ID` | Split this pane. The default is the pane that `run` runs in |
| `--direction=right\|down\|auto` | The side of the new pane |
| `--tab` | Use a new tab behind the others, so no pane changes its size |
| `--cwd=DIR` | The folder of the command. The default is the current folder |
| `--timeout=SECONDS` | The time limit. Without it, there is no limit |
| `--lines=N` | Print only the last lines |
| `--keep` | Keep the pane open after the end of the command |

- The output is the text that the pane shows, without colors. It has the errors of the command too.
- The command gets the environment of the window, and not the one of your shell. To set a variable, write it in the command, such as `kaiju ctl run 'CI=1 make test'`.
- `PAGER` and `GIT_PAGER` are `cat`, so the command does not stop in a pager.
- After the time limit, the command continues and its pane stays open. The message has the ID of the pane. The same happens when you stop `kaiju ctl run` with `ctrl+c`.
- When the output is longer than the scrollback, its first lines are missing. A message tells you this.

## Wait

`kaiju ctl wait` ends when one of its conditions is true:

| Condition | It is true when | The command prints |
|---|---|---|
| `--text=REGEX` | A line of the pane matches, as in `grep -E` | The line |
| `--exit` | The program of the pane ends, or the command in its shell | The exit code |
| `--idle=SECONDS` | The pane has no new text for this time | nothing |
| `--agent=STATE` | A [coding agent](plugins.md#agent-monitor) in the pane has this state, such as `waiting` or `waiting,idle` | The state |

```sh
# Type a command in the shell of pane 2, and wait for its end
kaiju ctl send --pane=2 --enter "make test"
kaiju ctl wait --pane=2 --exit --timeout=600

# Give a prompt to a coding agent, and wait until it needs you
kaiju ctl send --pane=3 --paste --enter < prompt.md
kaiju ctl wait --pane=3 --agent=waiting,idle --timeout=1800
```

- The time limit is 60 seconds. `--timeout=SECONDS` sets another limit, and `--timeout=0` removes it.
- `--text` also finds text that is on the screen already. To find only new text, add `--since=MARK` with a [mark](#read-only-the-new-text).
- A command that you typed is text too. Use `^` and `$` to find only its output, such as `--text='^DONE$'`.
- A shell tells its exit codes only when it [marks its commands](#read-the-output-of-the-last-command). For another shell, `--exit` prints nothing and returns 0.
- `--agent=idle` also finds the state `done`.
- With `--socket=PATH`, the command also waits for the window, such as a window that starts in the background.

### Exit codes

`run` and `wait` have these exit codes:

| Exit code | Meaning |
|---|---|
| The code of the program | `run` and `wait --exit`: The program ended |
| 0 | `wait`: Another condition is true |
| 1 | `wait`: The program ended before a condition was true |
| 124 | The time limit ended |
| 220 | Kaiju has an error, and it prints a message |

The JSON has the cause in `reason`: `exit`, `text`, `idle`, `agent`, `ended` or `timeout`. It also has `pane`, `tab`, `text`, `code`, `cut` and `duration_ms`. `code` is -1 when Kaiju does not know the exit code. `cut` is true when the first lines of the output are missing.

## Read

| Command | Effect |
|---|---|
| `kaiju ctl ls` | List the tabs and panes, with the size, the folder and the program in front |
| `kaiju ctl status` | Show the shader, background, opacity, layout, tab, pane and title |
| `kaiju ctl windows` | List the open windows |
| `kaiju ctl get-text [--pane=ID] [--lines=N]` | Print the screen, or the last lines |
| `kaiju ctl get-text --all` | Print the screen and the scrollback |
| `kaiju ctl get-text --since=MARK` | Print only the text after a mark |
| `kaiju ctl get-text --last-command` | Print the output of the last command |
| `kaiju ctl mark [--pane=ID]` | Put a mark at the end of the text, and print it |
| `kaiju ctl shot [--pane=ID \| --window] FILE` | Write a picture of a pane or the window to a PNG file |
| `kaiju ctl agents` | List the coding agents and their states |
| `kaiju ctl plugins` | List the plugins |

In the JSON of `ls`, `program` is the first program of the pane, such as the shell. `foreground` is the program that the shell started. It is empty while the shell waits for a command. `remote` is true while the pane has the label `REMOTE`. `owner` is the pane of the program that opened the pane, or 0 for a pane of the user.

### Read only the new text

Put a mark before you send a command. Then read the text after the mark:

```sh
mark=$(kaiju ctl mark --pane=2)
kaiju ctl send --pane=2 --enter "git status"
kaiju ctl wait --pane=2 --exit
kaiju ctl get-text --pane=2 --since=$mark
```

- The JSON of `get-text` has a new mark in `mark`. Use it for the next read, and you do not miss text.
- A mark stays at its text when the size of the pane changes. A pane keeps its last 32 marks.
- A program that draws its screen again, such as an editor, can change the text above a mark. Read the screen of such a program. A full-screen program always gives its screen.

### Read the output of the last command

`get-text --last-command` prints the output without the prompt and the command. In the JSON, `code` is the exit code. It is -1 while the command runs.

The shell must mark its commands with `OSC 133`. Fish does this without a change. For Bash, add these lines at the end of `~/.bashrc`:

```sh
__kaiju_mark() { local code=$?; printf '\e]133;D;%s\a\e]133;A\a' "$code"; return "$code"; }
PROMPT_COMMAND="__kaiju_mark${PROMPT_COMMAND:+; $PROMPT_COMMAND}"
PS0='\e]133;C\a'
```

For Zsh, add these lines to `~/.zshrc`:

```sh
autoload -Uz add-zsh-hook
__kaiju_end() { print -n "\e]133;D;$?\a\e]133;A\a" }
__kaiju_start() { print -n "\e]133;C\a" }
add-zsh-hook precmd __kaiju_end
add-zsh-hook preexec __kaiju_start
```

The [events](#events) `command-start` and `command-end` and the key for the output of the last command use the same marks.

### Make a picture

```sh
kaiju ctl shot --pane=2 pane.png      # the text of pane 2
kaiju ctl shot --window window.png    # the window as you see it
```

- The picture of a pane has the text, the colors and the cursor. It has no shader, no background picture and no labels. The pane can be in a tab behind the others.
- `--window` draws the tab in front with its shader, its frames and its labels.
- The command prints the full path of the file. The JSON also has `width` and `height`.

## Tabs and panes

| Command | Effect |
|---|---|
| `kaiju ctl new-tab [--cwd=DIR] [--layout=NAME] [--title=TEXT] [--no-focus] [-- CMD...]` | Open a tab, and print the ID of its pane |
| `kaiju ctl split [--pane=ID] [--direction=right\|down\|auto] [--cwd=DIR] [--no-focus] [-- CMD...]` | Open a pane, and print its ID |
| `kaiju ctl close [--pane=ID \| --tab=N]` | Close a pane or a tab |
| `kaiju ctl focus [--pane=ID \| --tab=N \| left \| right \| up \| down]` | Move the focus |
| `kaiju ctl layout NAME [--fill]` | Use a layout. `--fill` starts a shell in each empty place |
| `kaiju ctl layout next`, `kaiju ctl layout previous` | Go to another layout |
| `kaiju ctl resize left`, `right`, `up`, `down` | Change the size of the pane |
| `kaiju ctl swap left`, `right`, `up`, `down` | Change places with the next pane |
| `kaiju ctl zoom` | Show only this pane, or show all panes again |
| `kaiju ctl even` | Give all panes the same size |

`new-tab` and `split` move the focus to the new pane. With `--no-focus`, the keyboard and the tab in front stay as they are, and a new tab opens as the last one. A split ends the layout of the tab.

## Send keys

| Command | Effect |
|---|---|
| `kaiju ctl send [--pane=ID] [--enter] [TEXT...]` | Send text to a pane. Without text, the command reads standard input |
| `kaiju ctl send --raw TEXT` | Send the text without a change to `\n`, `\t` or `\x03` |
| `kaiju ctl send --paste TEXT` | Send the text as a paste, without a change. Add `--enter` to press Enter after it |
| `kaiju ctl key [--pane=ID] KEY...` | Press keys, such as `enter`, `up`, `ctrl+c` or `f5` |
| `kaiju ctl action NAME` | Run an action from [Keys](keys.md) |
| `kaiju ctl broadcast [on\|off\|toggle]` | Send your keys to all panes of the tab |

`key` sends the bytes that the program in the pane expects. A key is a character, or one of these names with `ctrl+`, `alt+` or `shift+` before it: `enter`, `escape`, `tab`, `space`, `backspace`, `delete`, `insert`, `up`, `down`, `left`, `right`, `home`, `end`, `page_up`, `page_down`, and `f1` to `f20`.

```sh
kaiju ctl key --pane=2 ctrl+c           # stop a program
kaiju ctl key --pane=2 up enter         # run the last command again
kaiju ctl key --pane=2 escape : w q enter
```

After `escape`, the command waits 0.1 seconds. Without this time, the program reads `escape` and the next key as one key with Alt.

Use `--paste` for a text with 2 or more lines. A program such as an editor or a coding agent then gets one text, and the end of a line does not send it:

```sh
kaiju ctl send --pane=2 --paste --enter < prompt.md
```

### The label `REMOTE`

A pane that a program controls shows the label `REMOTE` in its corner, as a pane with SSH shows `SSH`. You then see that a script or a coding agent types there.

- The label starts when a program outside the pane uses `send` or `key` on it, or opens the pane with `split`, `new-tab` or `run`.
- The label ends when you type in the pane, or 60 seconds after the last command for the pane. `get-text`, `mark` and `wait` keep the label, but they do not start it.
- To hide the label, set `remote-control-label = false` in the [settings](settings.md#remote-control).

### Limit a program to its own panes

A program in a pane can read and control all panes of its window. To limit each program to its own pane and the panes that it opened, add this line to your [settings](settings.md#remote-control):

```ini
remote-control = own
```

A coding agent can then open a pane, type there and read it. It cannot read, change or close your other panes.

| Command | With `own` |
|---|---|
| `get-text`, `mark`, `shot`, `run`, `wait`, `send`, `key`, `split`, `close`, `focus`, `badge`, `title`, `shader --pane`, `agent-state` | For the panes of the program |
| `ls`, `agents` | Show the panes of the program |
| `new-tab`, `toast`, `picker`, `status-item`, `status`, `plugins` | No limit |
| Each other command, and the options for a tab or the window | Refused |

- The limit also applies to a command that you type in a shell. Your keys and menus have no limit.
- Plugin packs and the commands in your settings have no limit, because you chose them.
- A program outside the panes controls no pane. Examples are a script for a key of your desktop, and a program in `tmux`.
- An open window follows a stricter limit such as `all` to `own` or `off`. A looser limit works in new windows.
- The limit prevents mistakes. It does not stop a hostile program, because this program has the rights of your user. Start a program that you do not trust in a sandbox.

### Turn off remote control

To disable `kaiju ctl` completely, add this line to your [settings](settings.md#remote-control):

```ini
remote-control = off
```

- Kaiju does not open a control socket for the window.
- Kaiju does not set `KAIJU_SOCKET` or `KAIJU_PANE` in new panes.
- `kaiju ctl` cannot find or control the window.
- If you add `remote-control = off` while a window is open, Kaiju closes and removes its control socket on reload.
- Plugin pack daemons and hooks that call `kaiju ctl` do not reach the window.
- To run a single window with remote control on while your settings have `off`, pass `--remote-control=all` or `--config=/dev/null`.

To tell Kaiju the state of a coding agent, run `kaiju ctl agent-state` in a hook of the agent. See [Let the agent report its state](plugins.md#let-the-agent-report-its-state).

## Look

| Command | Effect |
|---|---|
| `kaiju ctl shader [--window\|--pane[=ID]\|--all] NAME` | Set the shader for this window, one pane, or all windows. Also `next`, `previous`, `none`, `toggle` and `reset` |
| `kaiju ctl background NAME` | Set the background: `none`, `omarchy`, a file, `next` or `previous` |
| `kaiju ctl opacity NUMBER` | Set the opacity, or use `toggle` |
| `kaiju ctl title [--pane=ID] TEXT` | Set the title |
| `kaiju ctl toast TEXT` | Show a short message in the window |
| `kaiju ctl badge [--pane=ID] [--color=#HEX] [TEXT]` | Show a short text on a pane. No text removes it |
| `kaiju ctl status-item --id=ID [--color=#HEX] [--bg=#HEX] [TEXT]` | Show a short text at the top of the window. No text removes it |
| `kaiju ctl shader-var INDEX NUMBER` | Send a number to the shader. See [Shaders](shaders.md#react-to-the-computer) |
| `kaiju ctl reload` | Read the settings again |

## Sessions

| Command | Effect |
|---|---|
| `kaiju ctl session save [NAME]` | Save the tabs, folders and layouts |
| `kaiju ctl session restore [NAME]` | Add the tabs of a session to the window |
| `kaiju ctl session list` | List the sessions |
| `kaiju ctl session delete NAME` | Delete a session |

These commands work also when the [`workspace` plugin](plugins.md#workspace) is off.

## Menus

`kaiju ctl picker` shows a list in the window. You type to search, and the command prints your choice.

```sh
branch=$(git branch --format='%(refname:short)' | kaiju ctl picker --title="Branch") && git switch "$branch"
```

Give the items as arguments, or one item on each line of standard input. An item can have 3 parts, `label|note|value`. The command prints the value. If you press `Escape`, the exit code is 2.

## Events

`kaiju ctl subscribe` stays open and prints one line of JSON for each event:

```json
{"event":"shader-changed","pane":1,"tab":1,"value":"water","code":0,"duration_ms":0}
```

| Event | When | `value` |
|---|---|---|
| `command-start` | A command starts | The folder |
| `command-end` | A command ends. `code` and `duration_ms` have the result and the time | The folder |
| `title-changed` | The title of a pane changes | The title |
| `cwd-changed` | The folder of a pane changes | The folder |
| `bell` | The bell rings | The title |
| `focus-changed` | The window gets or loses the focus | `focused` or `unfocused` |
| `pane-close` | A pane closes | none |
| `shader-changed` | The shader changes | The name |
| `broadcast-changed` | The broadcast mode changes | `on` or `off` |

The first line is `{"ok":true,"subscribed":true}`. `command-start` and `command-end` need a shell that [marks its commands](#read-the-output-of-the-last-command).

This script sends a notification when a command takes more than 10 seconds:

```sh
kaiju ctl subscribe | jq --unbuffered -r 'select(.event == "command-end" and .duration_ms > 10000) | .value' |
while read -r folder; do notify-send "Done in $folder"; done
```

## The socket

A program can also use the socket without `kaiju ctl`. Send one JSON object and a line feed. The answer is one JSON object with `"ok": true` or `"ok": false`.

```sh
printf '{"op":"status"}\n' | socat - UNIX-CONNECT:"$KAIJU_SOCKET"
```

`op` has the name of the command. The other fields are `pane`, `tab`, `lines`, `all`, `fill`, `enter`, `raw`, `paste`, `no_focus`, `since`, `last_command`, `window`, `timeout`, `idle`, `exit`, `keep`, `new_tab`, `agent`, `direction`, `cwd`, `layout`, `title`, `value`, `text`, `id`, `color`, `bg`, `index`, `float_val`, `cmd` and `items`. `pane` 0 is the pane with the keyboard. The keys of `key` are in `items`. The file of `shot` is in `value`, with its full path. The command of `run` is in `cmd`, and `new_tab` is the option `--tab`. The expression of `wait` is in `text`.

The answer to `run`, `wait` and `picker` comes when they end, so keep the connection open. For `run` and `wait`, a `timeout` of 0 is no limit.

## A script in Blood

Save this file as `workspace.blood`, and run it with `blood run workspace.blood`:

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
        std.sys.Stdio.write_out("Opened pane $side_id\n")?
        0
    } catch {
        std.sys.IoError { .. } => 1,
        std.json.Bad { .. } => 2,
    }
}
```

## A window without a screen

`kaiju --headless` starts a window that is not on the screen. It needs no desktop, so it works in CI, in a container and over SSH. Use it to test a terminal program. Start the program, wait for its text, press keys, read the screen and make pictures:

```sh
k() { kaiju ctl --socket=/tmp/app.sock "$@"; }

kaiju --headless --socket=/tmp/app.sock -W 100x30 -e top &
k wait --text=PID        # the program is ready
k key down down
k get-text
k shot app.png
kill $!
```

- `--socket=PATH` is necessary. Only `kaiju ctl` with this path reaches the window.
- `-W 100x30` sets the columns and the rows. The default is `80x24`.
- Kaiju reads your settings file at the start. After a change, run `kaiju ctl reload`. To use the default settings, add `--config=/dev/null`.
- The window closes when its last program ends, and the exit code is the code of this program. To keep the last screen, add `--hold`.
- `SIGTERM` and `SIGINT` end the programs and remove the socket. The exit code is then 0.
- Only `shot` uses the graphics driver. On a computer without a graphics card, it needs the software driver of Mesa. A larger font, such as `--font-size=18`, gives a larger picture.

## Server mode

Server mode runs all windows in one process. The windows share one connection to the desktop and one set of fonts.

```sh
kaiju --server &
kaijuclient
kaijuclient -D "$PWD" -T "Build" -- make test
```

| Command | Effect |
|---|---|
| `kaiju --server` | Listen on `$XDG_RUNTIME_DIR/kaiju-$WAYLAND_DISPLAY.sock` |
| `kaiju --server=PATH` | Listen on this socket |
| `kaiju --server=3` | Use an open file descriptor, for a systemd socket |
| `kaiju --server --print-pid=FILE` | Write the process ID when the server is ready |
| `kaijuclient --no-wait` | Return at once |
| `kaijuclient -E` | Give the environment of the client to the program |

`kaijuclient` returns the exit code of the program. It returns 220 when it cannot reach the server, and 230 for an error in the server.

The windows of the server have no control socket, so `kaiju ctl` does not reach them. Without `--socket`, a command in such a window uses the newest other window.

## Agent skill

The [agent skill](../skills/kaiju/SKILL.md) teaches these commands to a coding agent:

```sh
npx skills add bjarneo/kaiju
```

`kaiju --skill` prints the skill of the installed version. An agent without the skill can read it there. To install this version for Claude Code, run:

```sh
mkdir -p ~/.claude/skills/kaiju
kaiju --skill > ~/.claude/skills/kaiju/SKILL.md
```

To change the code of Kaiju with a coding agent, see [Development](development.md#coding-agents).
