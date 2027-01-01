# Features

This page lists the features of Kaiju 0.8. Each part links to the page with the details.

## Panes and tabs

- **Splits.** Open a pane at the right with `ctrl+shift+r`, or below with `ctrl+shift+d`. A new pane starts in the folder of the pane that you use.
- **Sizes.** Drag the gap between 2 panes. The gap stops at round sizes. `ctrl+shift+e` gives all panes the same size.
- **Zoom.** `ctrl+shift+z` shows only one pane. The same key shows all panes again.
- **Layouts.** Choose one of 9 layouts with `ctrl+shift+l`. The window shows each layout while you move through the list.
- **Your own layouts.** Write a layout in one line, such as `splits = cols(*65, 35: rows(60, 40))`.
- **Tabs.** Each tab has its own panes. Tabs show Latin numbers by default, or kanji numbers when enabled in settings.

Details: [Panes and layouts](panes.md).

## Look

- **Shaders.** 20 shaders run on the graphics card. Kaiju starts without a shader. `ctrl+shift+s` opens the menu.
- **Per pane or per window.** Toggle the target scope (`this pane`, `this window`, or `all windows`) with `Tab` or `←`/`→` in the menu. `ctrl+shift+x` toggles the window shader and `ctrl+shift+alt+x` toggles the active pane's shader.
- **Live updater.** When a new release is live, Kaiju shows an `↑ vX.Y.Z` badge you can click — or run `kaiju update` to download with a live progress bar, verify SHA-256, and swap the binary atomically.
- **Your own shaders.** Kaiju runs Shadertoy and Ghostty shaders. Open windows load the file again when you save it.
- **Colors.** Kaiju uses the 16 colors of the Omarchy theme, and it follows a theme change. You can also set a dark theme and a light theme.
- **Transparency.** `ctrl+shift+o` turns the transparent mode on or off. The compositor can blur the desktop behind the window.
- **Backgrounds.** Put the wallpaper or a picture behind the text. `ctrl+shift+b` opens the menu.
- **Decorations.** Kaiju draws its own title bar when the compositor does not.
- **Idle windows.** The animation stops while the window has no focus. A shader without movement uses no graphics time when nothing changes.

Details: [Shaders](shaders.md) and [Settings](settings.md).

## Text and pictures

- **Fonts.** Ligatures, OpenType features, fallback fonts and a separate font for each style.
- **Drawn characters.** Kaiju draws box lines, blocks, braille, Powerline characters, sextants and octants. These characters fit the cell at each font size.
- **Emoji and wide characters.** Emoji sequences and characters with 2 cells use the correct width.
- **Unicode input.** Press `ctrl+shift+u` and type the number of a character.
- **Pictures.** Programs show pictures with the Kitty graphics protocol or with Sixel.
- **Cursor.** Block, beam, underline or hollow, with an optional blink and an optional trail.

Details: [Settings](settings.md).

## Search, links and copy

- **Search.** `ctrl+shift+f` searches the scrollback. The scrollback holds 10,000 lines, and you can set up to 1,000,000.
- **Links.** `ctrl+shift+y` shows a label on each link. Type the label to open the link. `ctrl` and a click also opens it.
- **Your own patterns.** Give Kaiju a regular expression, for example for a commit. A key then opens or copies each match.
- **Pipes.** A key sends the screen, the scrollback, the selection or the output of the last command to a program.
- **Prompts.** `ctrl+shift+up` and `ctrl+shift+down` go to the previous and the next prompt.
- **Selection.** Select words, quoted text, rows or a block with the mouse.

Details: [Keys](keys.md).

## Plugins

All plugins are off at the start. Turn one on with `kaiju plugin enable NAME`.

- **`palette`.** A menu with search for actions, tabs, shaders and layouts. Press `ctrl+shift+p`.
- **`workspace`.** Save the tabs, folders and layouts as a session, and open the session later. It also lists your projects.
- **`broadcast`.** Type in all panes of a tab at the same time. Press `ctrl+shift+i`.
- **`context`.** The window changes when you work on a production server, as root or over SSH.
- **`agent-monitor`.** Shows the coding agents that work and the agents that wait for you. A key goes to the next agent that waits. An agent with hooks can report its exact state.
- **`reactive`.** The shader reacts to the load of the computer and to your typing.
- **Packs.** A plugin pack is a folder with shaders, layouts, themes, commands, keys and scripts.

Details: [Plugins](plugins.md).

## Scripts and server mode

- **Remote control.** `kaiju ctl` opens panes, sends keys, reads text and changes the look of a window. A script can read only the new text, and it does not take the keyboard from you.
- **Run and wait.** `kaiju ctl run -- make test` runs a command in a pane at the side, prints its output and returns its exit code. `kaiju ctl wait` waits for a text, for the end of a program or for the state of a coding agent.
- **The label `REMOTE`.** A pane shows this label while a script or a coding agent controls it.
- **Limits.** With `remote-control = own`, a program controls only its own pane and the panes that it opened. With `remote-control = off`, Kaiju opens no control socket at all.
- **Pictures.** `kaiju ctl shot` writes a pane or the window to a PNG file.
- **Without a screen.** `kaiju --headless` runs in CI, in a container or over SSH. Use it to test terminal programs.
- **Events.** `kaiju ctl subscribe` prints one line of JSON for each event, such as a bell or the end of a command.
- **Menus.** `kaiju ctl picker` shows your list in the window and prints the choice.
- **Status.** `kaiju ctl status-item` and `kaiju ctl badge` show a short text in the window or on a pane.
- **Server mode.** `kaiju --server` runs all windows in one process. `kaijuclient` opens a window in it.
- **Agent skill.** `npx skills add bjarneo/kaiju` teaches these commands to your coding agent. `kaiju --skill` prints the skill of the installed version.

Details: [Scripts](scripting.md).

## Programs

- **Keyboard.** The Kitty keyboard protocol and `modifyOtherKeys`. You can change each key.
- **Notifications.** `OSC 9`, `OSC 777` and the Kitty protocol `OSC 99` with buttons.
- **Bell.** The bell can ring the system bell, flash the window, send a notification or run a command.
- **Shell marks.** `OSC 133` marks the prompts and the commands.
- **Clipboard.** Programs can copy with `OSC 52`. A program cannot read the clipboard, unless you permit it.
- **Input.** All mouse modes, touch screens and input methods.
- **SSH.** Kaiju sets `TERM=xterm-256color`, so other computers know the terminal.

Details: [Compatibility](compatibility.md).

## Settings

- **One file.** The first start writes `~/.config/kaiju/config` with the settings and their default values.
- **Live changes.** Open windows follow when you save the file.
- **One window.** Each setting is also an option, such as `kaiju --shader=neon --opacity=0.8`.
- **Check.** `kaiju -C` checks the file without a window.

Details: [Settings](settings.md).
