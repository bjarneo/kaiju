# Development

[Install](install.md#build-from-source) has the packages and the version of Blood.

```sh
make                          # build build/kaiju
make test                     # run all tests
make check                    # start a window without a screen, and check `kaiju ctl` in it
.toolchain/blood bench        # run the 10 benchmarks
```

The path `.toolchain/blood` works if you put Blood in that folder. If not, use the `blood` command of your `PATH`.

The tests also compare the documents with the program. Each command of `kaiju ctl` in a document must exist, and [Scripts](scripting.md) and the agent skill must have each command. Each link must lead to a file and a title.

## Coding agents

[AGENTS.md](../AGENTS.md) tells a coding agent how to change Kaiju: how to learn Blood, which commands check a change, and which documents a change needs. Claude Code, Codex and other agents read this file by themselves.

## Draw a window without a screen

`--shot` draws a window into a PNG file:

```sh
build/kaiju --config=/dev/null --shader=neon --shot=neon.png --shot-size=720x450 -e fastfetch
```

| Option | Meaning |
|---|---|
| `--shot=FILE` | The PNG file |
| `--shot-size=WxH` | The size of the window |
| `--shot-scale=N` | The scale. 120 is 100 %, and 240 is 200 % |
| `--shot-wait=N` | Wait this number of seconds before the picture |
| `--shot-time=N` | The time of the shader in seconds |
| `--shot-type=TEXT` | Type this text first |

To control a window without a screen step by step, use [`--headless`](scripting.md#a-window-without-a-screen).

## Source files

| Path | Content |
|---|---|
| `src/parse.blood`, `src/osc.blood` | The escape sequences and the modes |
| `src/term.blood`, `src/grid.blood`, `src/cell.blood` | The screen, the reflow and the scrollback |
| `src/select.blood` | The selection, the search, the link hints and the pipes |
| `src/render.blood`, `src/shaders.blood` | The OpenGL 3.3 renderer and the shaders |
| `src/glyphs.blood`, `src/sprite.blood` | The fonts, and the characters that Kaiju draws |
| `src/app.blood`, `src/app_extras.blood`, `src/split.blood` | The window, the menus, the title bar and the panes |
| `src/plugins.blood` | The plugins, the sessions and the packs |
| `src/icon.blood`, `src/icon_data.blood` | The app icon on Omarchy |
| `src/ctl.blood`, `src/wait.blood`, `src/shot.blood` | `kaiju ctl`, the commands `run` and `wait`, and the pictures |
| `src/skill_data.blood` | The agent skill that `kaiju --skill` prints. After a change of the skill, run `python3 tools/skill.py` |
| `src/server.blood` | Server mode |
| `src/config.blood`, `src/keys.blood`, `src/main.blood` | The settings, the keys and the command line |
| `src/bench.blood`, `src/parity_tests.blood`, `src/qa_sim_tests.blood`, `src/term_tests.blood`, `src/docs_tests.blood` | The benchmarks and the tests |
| `native/` | C code for Wayland, EGL, PTY, sockets, fonts and pictures |
| `tests/window.sh` | The checks of `make check`, with real panes |
| `skills/kaiju/` | The agent skill |
| `AGENTS.md` | The guide for coding agents that change Kaiju |
| `tools/` | Generators for the width table, the app icon, the skill in the program and the Wayland protocols |
| `docs/` | This documentation |
| `site/` | The web page |

## The web page

The site uses Astro and Tailwind CSS. The build reads the shaders, the version and the help text from `src/`.

| Page | Content |
|---|---|
| https://bjarneo.github.io/kaiju/ | The manual page with the monster |
| https://bjarneo.github.io/kaiju/try/ | The live terminal. It runs the shaders of Kaiju in WebGL 2 |
| https://bjarneo.github.io/kaiju/film/ | The film |
| https://bjarneo.github.io/kaiju/docs/ | This documentation |
| https://bjarneo.github.io/kaiju/llms.txt | The list of the documents for coding agents |

The pages of the documentation come from `docs/`. A new document needs a row in the table of `docs/README.md`, because the site reads its title and its content there. Each document is also on the site as Markdown, such as https://bjarneo.github.io/kaiju/docs/keys.md.

The monster is in 3 places: the shader `monster` in `src/shaders.blood`, `site/src/live/monster.js`, and the icon `assets/org.omarchy.kaiju.svg`. The favicon `site/public/favicon.svg` is a copy of the icon. After a change of the icon, run `python3 tools/icon.py`. It writes the templates for Omarchy in `src/icon_data.blood`.

You need Node.js 22.23.4 or newer.

```sh
cd site
npm install
npm run dev
```

Then open `http://localhost:4321/kaiju/`.

After a push to `main`, the workflow `.github/workflows/site.yml` builds the site and publishes it.

## Release

The workflow `.github/workflows/release.yml` builds Kaiju on x86_64 and arm64. It runs `make test` and `make check`, draws a window with each shader, and publishes the archives with their SHA-256 sums.

1. Set `VERSION` in `src/osc.blood`, and commit the change.
2. Push a tag with the same version:

   ```sh
   git tag -a v0.7.1 -m "Kaiju 0.7.1"
   git push origin main v0.7.1
   ```

To test all steps without a release, run `gh workflow run release.yml`.
