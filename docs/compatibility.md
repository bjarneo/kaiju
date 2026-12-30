# Compatibility

Kaiju runs the programs that run in other Linux terminals. It sets `TERM=xterm-256color`, so programs on other computers work over SSH. It also has its own terminfo entries `kaiju` and `kaiju-direct` in [assets/kaiju.terminfo](../assets/kaiju.terminfo). To use one, set `term = kaiju`.

Kaiju does not run on X11, macOS or Windows.

## Text

- 24-bit color, and all underline styles with their own color
- `OSC 8` links
- `OSC 66` text sizes
- Ligatures, emoji sequences, wide characters and input methods
- `DECCARA` and `DECRARA`, which change the style of a rectangle

## Keyboard and mouse

- The Kitty keyboard protocol
- `modifyOtherKeys`
- All mouse modes, with positions in cells or in pixels
- Touch screens with `wl_touch`
- Focus events and bracketed paste

## Pictures

- The Kitty graphics protocol
- Sixel. To turn it off, set `sixel = false`

## Shell and desktop

- `OSC 7` for the current folder. A new pane starts there
- `OSC 133` for prompts and commands
- `OSC 52` for the clipboard. The default permits copy, but not paste
- `OSC 9`, `OSC 777` and `OSC 99` for notifications. `OSC 99` has buttons, icons, updates and a close command
- `OSC 176` for the app ID
- `OSC 555` for a flash of the window
- `OSC 22` for the shape of the mouse pointer

## Colors

- `OSC 4`, `OSC 10`, `OSC 11`, `OSC 12`, `OSC 17` and `OSC 19`, and their reset codes
- `OSC 11` with transparency, such as `[75]#101010`
- `XTPUSHCOLORS`, `XTPOPCOLORS` and `XTREPORTCOLORS`
- A message to programs when the theme changes between dark and light, with mode `2031`

## Modes and queries

- Synchronized output with mode `2026` and with the older `DCS` form
- Grapheme width with mode `2027`
- Size reports with mode `2048`
- `XTGETTCAP` and `XTSMGRAPHICS`
- Window reports with `CSI t`
- Also the modes `1001`, `1034`, `1035`, `1036`, `1042`, `1070`, `2033`, `8452` and `737769`

## Characters that Kaiju draws

Kaiju draws these characters itself, so they fit the cell at each size:

- Box lines, blocks and braille
- Powerline characters
- Sextants, and all 230 octants of Unicode 16
- 156 characters from the block Symbols for Legacy Computing

To use the characters of the font, set `box-drawings-uses-font-glyphs = true`.
