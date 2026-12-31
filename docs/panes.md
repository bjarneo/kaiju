# Panes and layouts

A tab can show more than one terminal. Each terminal is a pane.

![A tab with 4 panes](../assets/panes.webp)

## Panes

| Key | Action |
|---|---|
| `ctrl+shift+r` | Open a pane at the right |
| `ctrl+shift+d` | Open a pane below |
| `ctrl+shift+enter` | Open a pane in the next place of the layout |
| `ctrl+shift+w` | Close the pane. The last pane closes the tab |
| `ctrl+alt+arrows` | Go to the pane in that direction |
| `ctrl+shift+alt+arrows` | Change the size of the pane |
| `ctrl+shift+z` | Show only this pane, or show all panes again |
| `ctrl+shift+e` | Give all panes the same size |
| `ctrl+shift+l` | Choose a layout |

A new pane starts in the folder of the pane that you use.

Click a pane to use it. Drag the gap between 2 panes to change the sizes. The gap stops at round sizes, such as 50 %, 33.3 % and 61.8 %. Hold `shift` to move it freely. Double-click the gap to give both sides the same size.

If a tab has one pane, the keys with arrows go to the program. The same keys then work in tmux.

`pane-gap = 8` sets the space between the panes.

## Tabs

| Key | Action |
|---|---|
| `ctrl+shift+t` | Open a tab |
| `ctrl+tab`, `ctrl+shift+tab` | Go to the next or the previous tab |
| `ctrl+1` to `ctrl+9` | Go to a tab by its number |
| `ctrl+shift+page_up`, `ctrl+shift+page_down` | Move the tab |

```ini
# Auto shows the bar with 2 or more tabs. Also: always, never
tabs = auto
# Top or bottom
tab-position = top
# Latin or kanji
tab-numbers = latin
```

## Layouts

Press `ctrl+shift+l` to open the menu. The window shows each layout while you move through the list. An empty place shows its number. Press `Enter` to start a shell in each empty place, or `Escape` to go back.

| Name | Places | The next pane goes to |
|---|---|---|
| `even` | 2 columns: 50 % and 50 % | A new column |
| `main` | 2 columns: 60 % and 40 % | The right column |
| `main-right` | 2 columns: 40 % and 60 % | The left column |
| `golden` | 2 columns: 61.8 % and 38.2 % | The right column |
| `focus` | 3 columns: 25 %, 50 % and 25 % | The right column |
| `wide-centre` | 3 columns: 20 %, 60 % and 20 % | The right column |
| `thirds` | 3 columns of the same width | A new column |
| `stacked` | 2 rows: 50 % and 50 % | The lower row |
| `grid` | 2 rows with 2 columns | A larger grid |

The first pane takes the widest place. If you change the size of a column or a row, the layout keeps it when you open or close a pane. Only `grid` gives all panes the same size again.

A split with `ctrl+shift+r` or `ctrl+shift+d` ends the layout. The panes stay in their places.

```sh
kaiju layout main                 # each new tab starts with this layout
kaiju --layout=main -e nvim       # one window. The first pane runs nvim, and the others run your shell
kaiju ctl layout grid --fill      # the current tab, with a shell in each empty place
```

## Write a layout

```sh
kaiju layout new ide     # make ~/.config/kaiju/layouts/ide.conf
kaiju layout list        # show all layouts
kaiju layout ide         # use it for each new tab
```

Open windows load the file again when you save it. The layout is also in the menu. You can write the same lines in `~/.config/kaiju/config`, below a line such as `[layout:ide]`. A layout with the name of a built-in layout replaces it.

### With `splits`

Put `cols(...)` and `rows(...)` inside each other. Each number is a share of the space. `*` marks the pane that gets the focus.

```ini
note = Editor left, build and logs on the right
splits = cols(*65, 35: rows(60, 40))
overflow = last
```

### With `sizes`

```ini
note = Wide center with 2 side columns
direction = columns
sizes = 20 60 20
order = 2 1 3
overflow = last
```

| Line | Meaning |
|---|---|
| `note` | The text in the menu |
| `direction` | `columns` or `rows` |
| `sizes` | The share of each column or row |
| `order` | The place that each new pane takes. Without it, the widest place comes first |
| `overflow` | Where the next pane goes when all places are full: `last`, `first`, `next` or `grid` |

To save the tabs, folders and layouts of a window, use the [`workspace` plugin](plugins.md#workspace).
