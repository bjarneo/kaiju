# Keys

Press `ctrl+shift+f1` in Kaiju to show all keys. The keys for panes and tabs are also in [Panes and layouts](panes.md).

## Default keys

### Tabs, panes and windows

| Key | Action | Name for the settings |
|---|---|---|
| `ctrl+shift+t` | Open a tab | `new-tab` |
| `ctrl+tab`, `ctrl+page_down` | Go to the next tab | `next-tab` |
| `ctrl+shift+tab`, `ctrl+page_up` | Go to the previous tab | `previous-tab` |
| `ctrl+1` to `ctrl+9` | Go to a tab by its number | `tab-1` to `tab-9` |
| `ctrl+shift+page_up`, `ctrl+shift+page_down` | Move the tab | `move-tab-left`, `move-tab-right` |
| `ctrl+shift+r` | Open a pane at the right | `split-right` |
| `ctrl+shift+d` | Open a pane below | `split-down` |
| `ctrl+shift+enter` | Open a pane in the next place of the layout | `new-pane` |
| `ctrl+shift+w` | Close the pane | `close-pane` |
| `ctrl+alt+arrows` | Go to the pane in that direction | `focus-left` and so on |
| `ctrl+shift+alt+arrows` | Change the size of the pane | `resize-left` and so on |
| `ctrl+shift+z` | Show only this pane | `zoom-pane` |
| `ctrl+shift+e` | Give all panes the same size | `even-panes` |
| `ctrl+shift+l` | Choose a layout | `layouts` |
| `ctrl+shift+n` | Open a window in the same folder | `new-window` |
| `f11` | Fullscreen | `fullscreen` |

### Look

| Key | Action | Name for the settings |
|---|---|---|
| `ctrl+shift+s` | Choose a shader (`Tab`/`←→`: pane, window or all) | `shaders` |
| `ctrl+shift+x` | Turn the shader of this window off or on | `toggle-shader` |
| `ctrl+shift+alt+x` | Turn the shader of this pane off or on | `toggle-pane-shader` |
| `ctrl+shift+period`, `ctrl+shift+comma` | Next and previous shader (active scope) | `next-shader`, `previous-shader` |
| `ctrl+shift+alt+period`, `ctrl+shift+alt+comma` | Next and previous shader for this pane | `next-pane-shader`, `previous-pane-shader` |
| `ctrl+shift+alt+u` | Open the Kaiju update menu | `update` |
| `ctrl+shift+b` | Choose a background | `backgrounds` |
| `ctrl+shift+g` | Next background | `next-background` |
| `ctrl+shift+o` | Turn the transparent mode on or off | `transparent` |
| `ctrl+plus`, `ctrl+minus`, `ctrl+0` | Change the size of the font | `font-larger`, `font-smaller`, `font-reset` |

### Text

| Key | Action | Name for the settings |
|---|---|---|
| `ctrl+shift+c`, `ctrl+insert` | Copy | `copy` |
| `ctrl+shift+v` | Paste | `paste` |
| `shift+insert` | Paste the selection | `paste-selection` |
| `ctrl+shift+f` | Search the scrollback | `search` |
| `ctrl+shift+y` | Show a label on each link | `show-urls-launch` |
| `ctrl+shift+u` | Write a character with its Unicode number | `unicode-input` |
| `ctrl+shift+up`, `ctrl+shift+down` | Go to the previous or the next prompt | `previous-prompt`, `next-prompt` |
| `shift+page_up`, `shift+page_down` | Scroll one page | `scroll-page-up`, `scroll-page-down` |
| `shift+home`, `shift+end` | Scroll to the start or the end | `scroll-top`, `scroll-bottom` |
| `ctrl+shift+k` | Clear the screen and the scrollback | `clear` |
| `ctrl+shift+f1` | Show all keys | `help` |

### Plugins

These keys work when the plugin is on. A plugin does not replace a key that you set.

| Key | Action | Name for the settings | Plugin |
|---|---|---|---|
| `ctrl+shift+p` | Open the command palette | `palette` | `palette` |
| `ctrl+shift+i` | Type in all panes of the tab | `toggle-broadcast` | `broadcast` |
| `ctrl+shift+alt+s` | Save the session `default` | `session-save` | `workspace` |
| `ctrl+shift+alt+r` | Open the menu of sessions and projects | `sessions` | `workspace` |
| `ctrl+shift+a` | Open the menu of agents | `agents` | `agent-monitor` |
| `ctrl+shift+alt+a` | Go to the next agent that waits | `agent-jump` | `agent-monitor` |

## Mouse

| Action | Result |
|---|---|
| Drag | Select text |
| `ctrl` or `alt` and drag | Select a block |
| Double-click | Select a word |
| `ctrl` and double-click | Select all text up to the next space |
| Triple-click | Select quoted text, or the row |
| Click 4 times | Select the row |
| Right-click | Make the selection longer |
| Middle-click | Paste the selection |
| `ctrl` and click | Open a link |
| `ctrl` and wheel | Change the size of the font |

Hold `shift` to select text while a program uses the mouse. To use a different key, set `selection-override-modifiers`.

## Change a key

Add one line for each key to `~/.config/kaiju/config`. The action `none` removes a key.

```ini
key = alt+shift+enter=split-right
key = alt+enter=split-down
key = ctrl+shift+k=none
key = alt+g=text:git status\n
```

You can also use sections. Here the action comes first:

```ini
[key-bindings]
color-theme-toggle = Control+Shift+M
pipe-command-output = [wl-copy] Control+Shift+E
```

The other sections are `[search-bindings]`, `[mouse-bindings]`, `[url-bindings]` and `[text-bindings]`. Kaiju accepts each key name of XKB, such as `XF86Copy`, `KP_Add` or `Print`.

### Actions without a key

- Tabs and windows: `close-tab`, `minimize`, `maximize`, `quit`
- Panes: `next-layout`, `previous-layout`, `swap-left`, `swap-right`, `swap-up`, `swap-down`
- Look: `more-opaque`, `less-opaque`, `previous-background`, `toggle-shader-scope`, `next-window-shader`, `previous-window-shader`, `next-global-shader`, `previous-global-shader`, `color-theme-switch-dark`, `color-theme-switch-light`, `color-theme-toggle`
- Scroll: `scroll-up`, `scroll-down`, `scroll-half-page-up`, `scroll-half-page-down`
- Links: `show-urls-persistent`, `show-urls-copy`, `regex-launch:NAME`, `regex-copy:NAME`
- Programs: `text:TEXT`, `pipe-visible:CMD`, `pipe-scrollback:CMD`, `pipe-selected:CMD`, `pipe-command-output:CMD`
- Plugin packs: `plugin:PACK:COMMAND`

`kaiju ctl action NAME` runs an action from a script.

## Links and patterns

Press `ctrl+shift+y`. Kaiju shows a label on each link that you can see.

- Type the label to open the link.
- Press `t` to show the full address.
- Press `Escape` to cancel.

Type the last letter of the label in uppercase to write the link at the cursor. To turn this off, set `uppercase-regex-insert = false`.

`show-urls-copy` copies the link. `show-urls-persistent` stays open, so you can open more than one link.

To find other text, give Kaiju a regular expression:

```ini
[regex:hashes]
regex = [0-9a-f]{7,40}
launch = sh -c 'printf %s "$1" | wl-copy' _ ${match}

[key-bindings]
regex-launch:hashes = Control+Shift+H
```

These settings change the links:

```ini
[url]
launch = xdg-open ${url}
osc8-underline = always
style = curly
label-letters = sadfjklewcmpgh
```

## Search

Press `ctrl+shift+f` and type. An uppercase letter in the text makes the search case-sensitive.

| Key | Action |
|---|---|
| `up`, `ctrl+r`, `shift+enter` | Previous match. With no text, `ctrl+r` uses the last search |
| `down`, `ctrl+s` | Next match |
| `Enter` | Select the match and close the search |
| `Escape`, `ctrl+g`, `ctrl+c` | Cancel, and go back to the position from before |
| `shift+left`, `shift+right` | Make the match one character longer |
| `ctrl+w`, `ctrl+shift+w` | Make the match longer up to the next word or the next space |
| `shift+up`, `shift+down` | Make the match one line longer |
| `ctrl+a`, `ctrl+e`, `ctrl+left`, `ctrl+right` | Move in the search text |
| `ctrl+u`, `ctrl+k`, `ctrl+backspace`, `alt+d` | Delete parts of the search text |
| `ctrl+v` | Paste into the search text |

## Send text to a program

A pipe gives text of the terminal to the standard input of a program:

```ini
key = alt+s=pipe-visible:[sh -c 'cat > /tmp/screen.txt']
key = alt+a=pipe-scrollback:[sh -c 'cat > /tmp/all.txt']
key = alt+c=pipe-selected:[wl-copy]
key = alt+o=pipe-command-output:[wl-copy]
```

`pipe-command-output` sends the output of the last command. The shell must [mark its commands](scripting.md#read-the-output-of-the-last-command) with `OSC 133;C` and `OSC 133;D`.
