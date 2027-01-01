# Kaiju for coding agents

Kaiju is a terminal for Linux with Wayland. The code is in `src/`, in the language [Blood](https://blood-lang.org). The C code in `native/` connects it to Wayland, EGL, the fonts and the processes. [Development](docs/development.md) tells what each file has.

To control an open window of Kaiju, read [the agent skill](skills/kaiju/SKILL.md) instead.

## Learn Blood first

Blood is a new language, and it changes with each version. Do not write it from memory. Kaiju needs version 0.0.22.

```sh
blood guide            # the language on one page
blood guide traps      # common errors, and what Blood does not have
blood guide std        # the standard library
blood show std.sys.Fs --sig
```

If the folder `.toolchain` exists, use `.toolchain/blood`. Its guide is also in `.toolchain/share/skill/SKILL.md`.

## Check a change

Run these commands in this order, and correct the first error before you continue:

```sh
blood check                                    # types and ownership
blood build kaiju.main --dev -o build/kaiju-dev
blood test --release                           # all tests, as `make test`
blood lint
```

- After a change in `native/`, build before you test. When the C code has an error, each test tries to compile it again, and this needs minutes.
- To run one test, use `blood test --release -k "part of its name"`.
- `blood lint` also shows findings in older code, and its exit code is then 1. Correct the findings in your code.
- `make` builds the release in `build/kaiju`. `make check` starts it without a screen, and checks `kaiju ctl`, a plugin pack and real panes in 1 second. Run it after a change of processes, the socket, panes or plugins.
- Put a test next to the code that it tests. A test that needs a program in a pane belongs in `tests/window.sh`. A test of a bug fix must fail without the fix.

Then look at the change in a window without a screen. It does not touch the windows of the user:

```sh
socket=$(mktemp -u)
k() { build/kaiju-dev ctl --socket="$socket" "$@"; }

build/kaiju-dev --headless --socket="$socket" --config=/dev/null -e sh &
k wait --text='\$'              # the shell is ready
k send --enter 'echo hello'
k wait --text='^hello$'
k shot window.png
kill $!
```

For a shader or a look, use `build/kaiju-dev --config=/dev/null --shader=neon --shot=neon.png -e fastfetch`.

## Change the documents in the same commit

| Change | Also change |
|---|---|
| A command or an option of `kaiju ctl` | `COMMANDS` and `CTL_HELP` in `src/ctl.blood`, `docs/scripting.md`, `skills/kaiju/SKILL.md` |
| An option of `kaiju` | `HELP` in `src/main.blood`, and the page of its topic |
| A setting | `EXAMPLE` in `src/config.blood`, `docs/settings.md` |
| A key or an action | `docs/keys.md` |
| An escape sequence | `docs/compatibility.md` |
| A source file | `docs/development.md` |
| A feature | `docs/features.md`, and `README.md` if many people need it |
| A new document in `docs/` | The table in `docs/README.md`. The site reads this table |

- The tests in `src/docs_tests.blood` compare the documents with the program.
- Write Simplified Technical English (ASD-STE100): short sentences, the active voice, and one word for one thing.
- Run each example before you commit it.

## Generated files

Do not edit these files. Change the source, and run the tool:

| File | Source | Tool |
|---|---|---|
| `src/skill_data.blood` | `skills/kaiju/SKILL.md` | `python3 tools/skill.py` |
| `src/icon_data.blood` | `assets/org.omarchy.kaiju.svg` | `python3 tools/icon.py` |
| `src/width_table.blood` | The Unicode data | `python3 tools/width.py` |
| `native/protocol/` | The Wayland protocols | `sh tools/protocols.sh` |

## Security

- The text in a terminal can come from a hostile server or file. An escape sequence must not type into the shell, run a program, or read the clipboard without permission.
- Only the user can open the control socket. A command of `kaiju ctl` that fails returns an error that tells the next step.
- A tag `v*` starts a public release. Do not push a tag, unless the maintainer asks for it.
