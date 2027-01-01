#!/bin/sh
# Start Kaiju without a screen, and check `kaiju ctl` with real panes: sh tests/window.sh [build/kaiju]
# It needs no desktop, it does not read your settings, and it prints each check that fails.
unset WAYLAND_DISPLAY DISPLAY KAIJU_SOCKET KAIJU_PANE
dir=$(mktemp -d)
mkdir -p "$dir/bin" "$dir/kaiju/plugins/demo"
ln -s "$(realpath "${1:-build/kaiju}")" "$dir/bin/kaiju"
export PATH="$dir/bin:$PATH" XDG_CONFIG_HOME="$dir"
failed=0

k() { kaiju ctl --socket="$dir/socket" "$@"; }

# check NAME CODE TEXT COMMAND...: the command must have this exit code and print this text. The text `*` is any text.
check() {
  name=$1 code=$2 text=$3
  shift 3
  out=$("$@" 2>"$dir/error" </dev/null)
  got=$?
  if [ "$got" != "$code" ] || { [ "$text" != '*' ] && [ "$out" != "$text" ]; }; then
    failed=1
    printf 'FAILED: %s\n  It must end with %s and print: %s\n  It ended with %s and printed: %s\n%s\n' "$name" "$code" "$text" "$got" "$out" "$(cat "$dir/error")"
  fi
}

# until_true COMMAND...: wait 10 seconds or less until the command works
until_true() {
  for _ in $(seq 100); do "$@" >/dev/null 2>&1 && return; sleep 0.1; done
  return 1
}

cat >"$dir/kaiju/plugins/demo/plugin.conf" <<'END'
name = demo
description = A plugin pack for the test
version = 1.0.0

[hooks]
pane-close = ./hook.sh
END
cat >"$dir/kaiju/plugins/demo/hook.sh" <<'END'
#!/bin/sh
cat >"$KAIJU_PLUGIN_DIR/event"
kaiju ctl toast "$KAIJU_PLUGIN" && touch "$KAIJU_PLUGIN_DIR/done"
END
chmod +x "$dir/kaiju/plugins/demo/hook.sh"
echo 'plugin = demo' >"$dir/kaiju/config"

kaiju --headless --socket="$dir/socket" -W 100x30 -e bash --norc &
window=$!
trap 'kill $window 2>/dev/null; rm -rf "$dir"' EXIT
trap 'exit 1' INT TERM
k wait --text='\$ *$' --timeout=20 >/dev/null || { echo 'FAILED: The window does not start'; exit 1; }

check 'run prints the output' 0 hello k run -- echo hello
check 'run reads 1 argument with a shell' 3 2 k run 'printf "a\nb\n" | wc -l; exit 3'
check 'run tells that there is no program' 127 '*' k run -- no-such-program
check 'run ends after the time limit' 124 '' k run --timeout=0.2 -- sleep 60
check 'the pane stays open after the time limit' 0 '*' k close --pane="$(k --json ls | grep -o '"id":[0-9]*' | tail -n 1 | cut -d : -f 2)"

mark=$(k mark)
k send --enter 'echo one; echo two' >/dev/null
check 'wait finds a line' 0 two k wait --text='^two$' --timeout=10
check 'wait finds the end of a command' 0 '' k wait --exit --timeout=10
check 'get-text prints the text after a mark' 0 'one two' sh -c "kaiju ctl --socket='$dir/socket' get-text --since=$mark | grep -x 'one\|two' | paste -s -d ' '"
check 'wait has a time limit' 124 '' k wait --text='^no such line$' --timeout=0.2
k send --enter 'echo started; sleep 60' >/dev/null
k wait --text='^started$' --timeout=10 >/dev/null
k key ctrl+c >/dev/null
k send --enter 'echo code=$?' >/dev/null
check 'key stops a program' 0 code=130 k wait --text='^code=' --timeout=10

k shot "$dir/shot.png" >/dev/null
check 'shot writes a PNG file' 0 PNG sh -c "head -c 4 '$dir/shot.png' | tail -c 3"
until_true test -e "$dir/kaiju/plugins/demo/done" || { echo 'FAILED: The hook of a plugin does not run'; failed=1; }
check 'the hook reads its event' 0 '"event":"pane-close"' grep -o '"event":"pane-close"' "$dir/kaiju/plugins/demo/event"

printf x >"$dir/back.png"
check 'background reads a path from the folder of the caller' 0 "$(realpath "$dir/back.png")" sh -c "cd '$dir' && kaiju ctl --socket=socket background back.png"

# With `remote-control = own`, this script does not run in a pane, so it controls no pane. The script in pane 1 controls its panes.
other=$(k split --no-focus -- sleep 60)
cat >"$dir/own.sh" <<END
until [ -e '$dir/go' ]; do sleep 0.05; done
kaiju ctl get-text >/dev/null; echo "its pane: \$?"
kaiju ctl get-text --pane=$other 2>/dev/null; echo "another pane: \$?"
new=\$(kaiju ctl split --no-focus -- sleep 60) && kaiju ctl close --pane=\$new >/dev/null; echo "a pane that it opened: \$?"
echo end
END
k send --enter "sh '$dir/own.sh' >'$dir/own'" >/dev/null
echo 'remote-control = own' >>"$dir/kaiju/config"
k reload >/dev/null
touch "$dir/go"
until_true grep -q '^end$' "$dir/own"
check 'own limits a program to its panes' 0 'its pane: 0, another pane: 2, a pane that it opened: 0, end' sh -c "paste -s -d , '$dir/own' | sed 's/,/, /g'"
check 'own refuses a program outside the panes' 2 '' k get-text

kill $window
wait $window
check 'the window removes its socket' 1 '' test -e "$dir/socket"
check 'the window ends with the code of its program' 7 '' kaiju --headless --socket="$dir/second" -e sh -c 'exit 7'

# With `remote-control = off`, no socket opens, KAIJU_SOCKET/KAIJU_PANE stay unset, and reload closes an open socket.
check 'remote-control = off refuses headless socket startup' 1 '*' kaiju --headless --socket="$dir/blocked" --remote-control=off -e true
check 'remote-control = off creates no socket file' 1 '' test -e "$dir/blocked"
kaiju --config=/dev/null --remote-control=off --socket="$dir/nosock" --shot="$dir/off.png" --shot-wait=0.5 -e sh -c "printf 's=%s p=%s' \"\${KAIJU_SOCKET:-}\" \"\${KAIJU_PANE:-}\" >'$dir/off.env'" >/dev/null 2>&1
check 'remote-control = off leaves KAIJU_SOCKET and KAIJU_PANE empty' 0 's= p=' cat "$dir/off.env"
check 'remote-control = off ignores --socket during shot' 1 '' test -e "$dir/nosock"

echo 'remote-control = all' >"$dir/off.conf"
kaiju --headless --config="$dir/off.conf" --socket="$dir/live_off" -W 80x24 -e sleep 60 &
off_win=$!
trap 'kill $window $off_win 2>/dev/null; rm -rf "$dir"' EXIT
until_true kaiju ctl --socket="$dir/live_off" status || { echo 'FAILED: off-reload window did not start'; failed=1; }
echo 'remote-control = off' >"$dir/off.conf"
check 'reload to remote-control = off succeeds' 0 reloaded kaiju ctl --socket="$dir/live_off" reload
check 'reload to remote-control = off removes socket' 1 '' test -e "$dir/live_off"
check 'ctl cannot connect after remote-control = off' 2 '' kaiju ctl --socket="$dir/live_off" status
kill $off_win 2>/dev/null
wait $off_win 2>/dev/null

[ $failed = 0 ] && echo 'ok: all checks of the window passed'
exit $failed
