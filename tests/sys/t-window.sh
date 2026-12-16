#!/bin/sh
term=${FROST_TERM:-build/test/frost-term}
frost=build/test/frost
picture=build/test/tools/picture
client=build/test/tools/client
B=$BOREALIS_DEV
if [ -z "$B" ] || [ ! -x "$B/build/test/tundra-borealis" ] ||
	[ ! -x "$B/build/test/tools/ask" ]; then
	echo "# skip: no tundra-borealis built with its tests next to this one"
	exit 0
fi
ask="$B/build/test/tools/ask"
WORK=$(mktemp -d)
export XDG_RUNTIME_DIR=$WORK
export HOME=$WORK/home
export XDG_CONFIG_HOME=$HOME/.config
export TUNDRA_BOREALIS_ART=$B/build/art
export TUNDRA_BOREALIS_SYS=$WORK/sys
export WAYLAND_DISPLAY=wayland-0
export WLR_BACKENDS=headless
export WLR_RENDERER=pixman
export WLR_LIBINPUT_NO_DEVICES=1
export FROST_TEST_TERM=$term
export DBUS_SESSION_BUS_ADDRESS=unix:path=$WORK/bus
fail=0
others=

check() {
	if [ "$1" = "$2" ]; then
		echo "ok - $3"
	else
		printf 'not ok - %s\n# got:\n%s\n# want:\n%s\n' "$3" "$1" "$2"
		fail=1
	fi
}

theme() {
	printf 'background = %s\ntext = d0d4d8\ncolor1 = e04040\n' "$1" >"$WORK/theme"
	printf 'color4 = 4060e0\nfrost.cursor = f0c040\n' >>"$WORK/theme"
	mv "$WORK/theme" "$XDG_CONFIG_HOME/tundra/theme"
}

windows() {
	"$ask" windows | grep '^window '
}

wait_window() {
	i=0
	until windows | awk -v a="$1" '$3 == a { f = 1 } END { exit !f }'; do
		i=$((i + 1))
		[ "$i" -gt 50 ] && return 1
		sleep 0.1
	done
}

grid_of() {
	windows | awk -v a="$1" '$3 == a { print int(($9 - 22) / 24), int(($8 - 22) / 16) }'
}

wait_end() {
	i=0
	while kill -0 "$1" 2>/dev/null; do
		i=$((i + 1))
		if [ "$i" -gt 50 ]; then
			kill -9 "$1"
			break
		fi
		sleep 0.1
	done
	wait "$1"
}

chord() {
	for c in "$@"; do
		"$ask" key "$c" down >/dev/null
	done
	for c in $(printf '%s\n' "$@" | sed -n '1!G;h;$p'); do
		"$ask" key "$c" up >/dev/null
	done
}

type_text() {
	for k in $(printf '%s' "$1" | awk '
		BEGIN {
			s = "abcdefghijklmnopqrstuvwxyz"
			split("30 48 46 32 18 33 34 35 23 36 37 38 50 49 24 25 16 19 " \
			      "31 20 22 47 17 45 21 44", c, " ")
		}
		{
			for (i = 1; i <= length($0); i++) {
				ch = substr($0, i, 1)
				if (ch == " ")
					print 57
				else if (ch ~ /[0-9]/)
					print (ch == "0" ? 11 : ch + 1)
				else
					print c[index(s, ch)]
			}
		}'); do
		chord $k
	done
}

line_order() {
	chord 29 42 57
	type_text "$1"
	chord 28
	sleep 0.4
}

state_of() {
	$client ls "$WORK/frost" | awk -v n="$1" '$2 == n { print $3 }'
}

wait_file() {
	i=0
	until [ -e "$1" ]; do
		i=$((i + 1))
		[ "$i" -gt 50 ] && return 1
		sleep 0.1
	done
}

hex() {
	od -An -tx1 "$1" | tr -s ' \n' '  ' | sed 's/^ //; s/ $//'
}

reader() {
	app=$1 setup=$2 read=$3
	$frost --app-id "$app" sh -c \
		"$setup stty raw -echo; : >$WORK/$app.ready; $read >$WORK/$app" &
	win=$!
	wait_window "$app" && wait_file "$WORK/$app.ready"
	sleep 0.3
}

point() {
	cx=${2:-4} cy=${3:-2}
	set -- $(windows | awk -v a="$1" '$3 == a { print $6, $7, $8, $9 }')
	cols=$((($3 - 22) / 16)) rows=$((($4 - 22) / 24))
	"$ask" move $(($1 + ($3 - cols * 16) / 2 + cx * 16 + 8)) \
		$(($2 + ($4 - rows * 24) / 2 + cy * 24 + 12)) >/dev/null
}

keyboard_on() {
	"$ask" focus | awk '$1 == "focus" { print $3 }'
}

close_detached() {
	for n in $($client ls "$WORK/frost" | awk '$3 == "detached" { print $1 }'); do
		$client attach "$WORK/frost/$n" 20 3 -c >/dev/null
	done
}

click() {
	"$ask" button down >/dev/null
	"$ask" button up >/dev/null
}

finish() {
	for p in $others; do
		kill "$p" 2>/dev/null
	done
	kill -TERM "$borealis" 2>/dev/null
	wait "$borealis" 2>/dev/null
	rm -rf "$WORK"
	exit $fail
}

mkdir -p "$XDG_CONFIG_HOME/tundra"
"$picture" font "$WORK/test.bdf"
printf 'mono = %s/test.bdf\n' "$WORK" >"$XDG_CONFIG_HOME/tundra/fonts"
theme 101418

"$B/build/test/tundra-borealis" >"$WORK/borealis.log" 2>&1 &
borealis=$!
i=0
while [ ! -S "$WORK/wayland-0" ] || [ ! -S "$WORK/borealis-test" ]; do
	i=$((i + 1))
	if [ "$i" -gt 50 ] || ! kill -0 "$borealis" 2>/dev/null; then
		echo "not ok - tundra-borealis starts"
		sed 's/^/# /' "$WORK/borealis.log"
		fail=1
		finish
	fi
	sleep 0.1
done

ref=tests/ref/window.txt
FROST_TEST_DUMP=$WORK/shown.png $frost sh -c \
	"head -c 210 $ref; sleep 0.3; tail -c +211 $ref; sleep 0.8"
check "$?" 0 "a program that ends well ends frost with 0"
check "$("$picture" same "$WORK/shown.png" tests/ref/window.png)" "" \
	"the window shows the screen as the reference paints it"

$frost sh -c 'exit 3'
check "$?" 1 "a program that fails ends frost with 1"

$frost --app-id frost-close sh -c 'sleep 30' &
win=$!
wait_window frost-close
check "$?" 0 "the window takes the app_id of --app-id"
"$ask" key 125 down >/dev/null
"$ask" key 14 down >/dev/null
"$ask" key 14 up >/dev/null
"$ask" key 125 up >/dev/null
wait_end $win
check "$?" 0 "closing the window hangs up its program, and frost ends with 0"

$frost --app-id frost-size sh -c \
	"stty size >$WORK/size1; sleep 2.5; stty size >$WORK/size2" &
win=$!
wait_window frost-size
check "$(cat "$WORK/size1")" "$(grid_of frost-size)" \
	"the program starts with the grid that fits the window"
"$B/build/test/tools/client" window other >/dev/null 2>&1 &
others="$others $!"
wait_window other
sleep 0.3
before=$(grid_of frost-size)
wait_end $win
check "$(cat "$WORK/size2")" "$before" \
	"another window beside it: the program gets the new grid"

FROST_TEST_DUMP=$WORK/theme.png $frost sh -c 'printf A; sleep 1.2' &
win=$!
sleep 0.6
theme 203040
wait_end $win
check "$("$picture" pixel "$WORK/theme.png" 0 0)" "ff203040" \
	"a new theme repaints the window"
theme 101418

printf 'size = 12\n' >"$XDG_CONFIG_HOME/tundra/frost"
$frost --app-id small sh -c "sleep 0.5; stty size >$WORK/small; sleep 1" &
win=$!
wait_window small
small=$(windows | awk '$3 == "small" { print int(($9 - 10) / 12), int(($8 - 10) / 8) }')
wait_end $win
check "$(cat "$WORK/small")" "$small" \
	"size in ~/.config/tundra/frost sets the size of the letters"
printf 'size = huge\n' >"$XDG_CONFIG_HOME/tundra/frost"
$frost --app-id badcfg sh -c "sleep 0.5; stty size >$WORK/badcfg; sleep 1" \
	2>"$WORK/badcfg.err" &
win=$!
wait_window badcfg
grid=$(grid_of badcfg)
wait_end $win
check "$(grep -c 'ignored' "$WORK/badcfg.err"):$(cat "$WORK/badcfg")" "1:$grid" \
	"a config file with a bad value is ignored, and frost says so"
rm -f "$XDG_CONFIG_HOME/tundra/frost"

frames() {
	awk '/^frames, count / { n = $NF } END { print n + 0 }' "$WORK/log.idle"
}
FROST_TEST_LOG=$WORK/log.idle $frost --app-id idle sh -c \
	"printf 'A\\033[?25l'; sleep 3" &
win=$!
wait_window idle
sleep 1
before=$(frames)
sleep 1
drew=no
[ "$before" -gt 0 ] && drew=yes
check "$drew:$(($(frames) - before))" "yes:0" \
	"a window with nothing new to show draws no frames"
wait_end $win

reader keys "" "head -c 11"
chord 29 42 46
chord 30
chord 42 30
chord 29 46
chord 103
chord 63
wait_end $win
check "$(hex "$WORK/keys")" "61 41 03 1b 5b 41 1b 5b 31 35 7e" \
	"keys reach the program as xterm sends them, Ctrl + Shift + C not"

reader kitty "printf '\\033[>1u';" "head -c 12"
chord 1
chord 29 46
wait_end $win
check "$(hex "$WORK/kitty")" "1b 5b 32 37 75 1b 5b 39 39 3b 35 75" \
	"a program that asks for kitty's keys gets them: Esc and Ctrl + C"

reader cell "" "printf '\\033[16t' >/dev/tty; head -c 10"
wait_end $win
check "$(hex "$WORK/cell")" "1b 5b 36 3b 32 34 3b 31 36 74" \
	"a new pane knows the size of its cells from the start"

reader repeat "" "head -c 5"
"$ask" key 30 down >/dev/null
sleep 1.2
"$ask" key 30 up >/dev/null
wait_end $win
check "$(cat "$WORK/repeat")" "aaaaa" "a key held down repeats"

reader focus "printf '\\033[?1004h';" "timeout --foreground 3 cat"
"$B/build/test/tools/client" window other2 >/dev/null 2>&1 &
others="$others $!"
wait_end $win
check "$(hex "$WORK/focus" | grep -o '1b 5b 4f$')" "1b 5b 4f" \
	"a program that asks hears the window lose the focus"

reader mouse "printf '\\033[?1000h\\033[?1006h';" "head -c 18"
point mouse
"$ask" button down >/dev/null
"$ask" button up >/dev/null
wait_end $win
check "$(hex "$WORK/mouse")" \
	"1b 5b 3c 30 3b 35 3b 33 4d 1b 5b 3c 30 3b 35 3b 33 6d" \
	"a click reaches the program that asks, in SGR, on its cell"

reader wheel "printf '\\033[?1049h';" "head -c 6"
point wheel
"$ask" scroll 48 >/dev/null
wait_end $win
check "$(hex "$WORK/wheel")" "1b 5b 42 1b 5b 42" \
	"in the alternate screen the touchpad is arrows, a line a cell"

reader wheelm "printf '\\033[?1000h\\033[?1006h';" "head -c 20"
point wheelm
"$ask" scroll -48 >/dev/null
wait_end $win
check "$(hex "$WORK/wheelm")" \
	"1b 5b 3c 36 34 3b 35 3b 33 4d 1b 5b 3c 36 34 3b 35 3b 33 4d" \
	"to a program that asks, the touchpad is the wheel, a line a cell"

FROST_TEST_LOG=$WORK/log.clipa $frost --app-id clipa sh -c \
	'printf "hola mundo"; sleep 4' &
clipa=$!
wait_window clipa
sleep 0.3
export FROST_TEST_LOG=$WORK/log.clipb
reader clipb "printf '\\033[?2004h';" "head -c 17"
unset FROST_TEST_LOG
point clipa 7 0
on_a=$(keyboard_on)
click
click
chord 29 42 46
point clipb
on_b=$(keyboard_on)
chord 29 42 47
wait_end $win
want="1b 5b 32 30 30 7e 6d 75 6e 64 6f 1b 5b 32 30 31 7e"
if [ "$(hex "$WORK/clipb")" != "$want" ]; then
	echo "# keyboard on $on_a, then on $on_b"
	sed 's/^/# clipa: /' "$WORK/log.clipa" 2>/dev/null
	sed 's/^/# clipb: /' "$WORK/log.clipb" 2>/dev/null
fi
check "$(hex "$WORK/clipb")" "$want" \
	"a word copied with two clicks in one window is pasted in another"
wait_end $clipa

FROST_TEST_LOG=$WORK/log.prima $frost --app-id prima sh -c \
	'printf "hola mundo"; sleep 4' &
prima=$!
wait_window prima
sleep 0.3
export FROST_TEST_LOG=$WORK/log.primb
reader primb "" "head -c 5"
unset FROST_TEST_LOG
point prima 7 0
click
click
point primb
"$ask" button down middle >/dev/null
"$ask" button up middle >/dev/null
wait_end $win
if [ "$(cat "$WORK/primb")" != mundo ]; then
	sed 's/^/# prima: /' "$WORK/log.prima" 2>/dev/null
	sed 's/^/# primb: /' "$WORK/log.primb" 2>/dev/null
fi
check "$(cat "$WORK/primb")" "mundo" \
	"a word chosen with two clicks goes in another window with the middle button"
wait_end $prima

$frost --app-id osc sh -c \
	'sleep 1; printf "\033]52;c;%s\007" "$(printf "x\033[201~y" | base64)"; sleep 3' &
osc=$!
wait_window osc
point osc
click
sleep 1.2
reader oscb "printf '\\033[?2004h';" "head -c 19"
point oscb
chord 29 42 47
wait_end $win
check "$(hex "$WORK/oscb")" \
	"1b 5b 32 30 30 7e 78 5b 32 30 31 7e 79 1b 5b 32 30 31 7e" \
	"OSC 52 writes the clipboard, and a pasted ESC [ 201 ~ does not end the paste"
wait_end $osc

printf '#!/bin/sh\nprintf "%%s\\n" "$1" >>"%s/opened"\n' "$WORK" >"$WORK/browser"
chmod +x "$WORK/browser"
BROWSER=$WORK/browser FROST_TEST_LOG=$WORK/log.links $frost --app-id links sh -c \
	'printf "\033]8;;https://tundra.example/o\007enlace\033]8;;\007 y https://tundra.example/b.\n"; sleep 3' &
links=$!
wait_window links
sleep 0.3
for cell in 2 14; do
	point links $cell 0
	"$ask" key 29 down >/dev/null
	sleep 0.2
	click
	"$ask" key 29 up >/dev/null
done
sleep 0.5
check "$(cat "$WORK/opened" 2>/dev/null)" "https://tundra.example/o
https://tundra.example/b" \
	"Ctrl + click opens an OSC 8 link and an address written in the line"
check "$(grep -c '^line shows a link, bytes 24$' "$WORK/log.links")" "2" \
	"before, the line shows the real address of each"
wait_end $links

reader tabs "" "head -c 1"
chord 29 42 57
for k in 49 18 17 28; do
	chord $k
done
sleep 0.5
chord 29 42 57
chord 2
chord 28
sleep 0.3
chord 45
sleep 0.3
check "$(cat "$WORK/tabs")" "x" \
	"the line opens a tab, and a number goes back to the first"
chord 125 14
wait_end $win
check "$?" 0 "closing the window ends the program of every tab"

reader keep "" "head -c 1"
line_order "new"
line_order "detach work"
check "$(state_of work)" "detached" "detach takes a tab out, with its name"
line_order "attach work"
check "$(state_of work)" "attached" "attach brings it back by its name"
chord 125 14
wait_end $win
check "$?" 0 "and the window closes them both"

$frost --app-id solo sh -c 'sleep 30' &
solo=$!
wait_window solo
sleep 0.3
line_order "detach solo"
wait_end $solo
check "$?:$(state_of solo)" "0:detached" \
	"detaching the last tab closes the window and keeps its terminal"
close_detached

mkdir -p "$WORK/aqui"
printf '#!/bin/sh\npwd >"%s/cwd"\nexec sleep 5\n' "$WORK" >"$WORK/where"
chmod +x "$WORK/where"
SHELL=$WORK/where $frost --app-id cwd sh -c \
	'cd "$0" && printf "\033]7;file://localhost%s\007" "$PWD"; sleep 5' \
	"$WORK/aqui" &
cwdw=$!
wait_window cwd
sleep 0.3
line_order "new"
sleep 0.5
check "$(cat "$WORK/cwd" 2>/dev/null)" "$WORK/aqui" \
	"a new tab opens in the directory of the tab shown, as OSC 7 said"
chord 125 14
wait_end $cwdw

printf '#!/bin/sh\nprintf "%%s %%s\\n" "$0" "$SHELL" >>"%s/shells"\nexec sleep 5\n' \
	"$WORK" >"$WORK/myshell"
chmod +x "$WORK/myshell"
printf 'shell = %s\n' "$WORK/myshell" >"$XDG_CONFIG_HOME/tundra/frost"
SHELL=/bin/sh $frost --app-id myshell &
shellw=$!
wait_window myshell
sleep 0.3
line_order "new"
sleep 0.5
check "$(cat "$WORK/shells" 2>/dev/null)" "$WORK/myshell /bin/sh
$WORK/myshell /bin/sh" \
	"the shell key opens the first tab and a new one, and SHELL stays as it was"
chord 125 14
wait_end $shellw
rm -f "$XDG_CONFIG_HOME/tundra/frost"

FROST_TEST_DUMP=$WORK/back.png $frost --app-id back sh -c \
	'echo B; for i in $(seq 100); do echo A; done; sleep 1.5' &
win=$!
wait_window back
sleep 0.3
point back
"$ask" scroll -100000 >/dev/null
wait_end $win
printf 'B\r\nA\r\nA\r\nA\r\nA\r\nA\033[?25l' >"$WORK/back.txt"
"$picture" paint "$WORK/back.txt" 20 6 "$WORK/back-want.png"
check "$("$picture" same "$WORK/back.png" "$WORK/back-want.png")" "" \
	"the touchpad goes back to the first line of the history"

close_detached
$frost --app-id frost-fall sh -c 'printf tres; sleep 30' &
win=$!
wait_window frost-fall
sleep 0.2
kill -9 $win
wait $win 2>/dev/null
sleep 0.2
listed=$($client ls "$WORK/frost")
check "$(echo "$listed" | awk '{ print $3 }')" "detached" \
	"a window that falls leaves its terminal running, detached"
n=$(echo "$listed" | awk '{ print $1 }')
[ -n "$n" ] && $client attach "$WORK/frost/$n" 20 3 -c >/dev/null

tmux=build/bin/tmux
export FROST_TEST_BIN=build/bin
on_tmux() {
	TMUX="$WORK/frost/tmux-$mosaic,$mosaic,0" TMUX_PANE=%0 $tmux "$@"
}
logged() {
	awk -v k="$1" '$0 ~ "^" k ", cells " { n = $NF } END { print n }' \
		"$WORK/log.mosaic"
}
FROST_TEST_LOG=$WORK/log.mosaic $frost --app-id mosaic sh -c \
	"printf '%s %s' \"\$TMUX_PANE\" \"\$(command -v tmux)\" >$WORK/inside
	stty raw -echo; : >$WORK/left.ready; head -c 1 >$WORK/left; sleep 30" &
mosaic=$!
wait_window mosaic && wait_file "$WORK/left.ready"
sleep 0.3
check "$(cat "$WORK/inside")" "%0 $(realpath build/bin)/tmux" \
	"a program in frost has its TMUX_PANE, and the tmux of frost first in PATH"
check "$($tmux -V)" "tmux 3.4" "the tmux of frost says the version it answers as"
check "$(on_tmux display-message -p '#{pane_id} #{window_id} #{session_name}')" \
	"%0 @0 frost" "display-message answers with the pane, its tab and the session"
asks='#{client_termtype} #{allow-passthrough} #{focus-events}'
asks="$asks #{status} #{status-position} #{window_bigger}"
check "$(on_tmux display-message -p "$asks")" "frost off on off bottom 0" \
	"and with what Claude Code asks before it shows a picture"
check "$(on_tmux split-window -t %0 -h -l 70% -P -F '#{pane_id}' -- \
	"stty raw -echo; : >$WORK/right.ready; head -c 1 >$WORK/right; sleep 30")" \
	"%1" "split-window opens a pane beside it and says its id"
wait_file "$WORK/right.ready"
sleep 0.3
ww=$(on_tmux display-message -p '#{window_width}')
wh=$(on_tmux display-message -p '#{window_height}')
w0=$(((ww * 30 + 50) / 100))
check "$(on_tmux list-panes -F '#{pane_left} #{pane_width}' | tr '\n' ' ')" \
	"0 $w0 $((w0 + 1)) $((ww - w0 - 1)) " \
	"the new pane takes 70% of the width, past a separator"
check "$(logged borders)" "$wh" "the separator is a line down the window"
chord 48
sleep 0.3
check "$(cat "$WORK/right")" "b" "the new pane takes the keyboard"
point mosaic 2 2
click
sleep 0.3
chord 30
sleep 0.3
check "$(cat "$WORK/left"):$(on_tmux list-panes -F '#{pane_active}' | tr -d '\n')" \
	"a:10" "a click on the other pane gives it the keyboard, and goes no further"
on_tmux split-window -d -t %1 -v -- "sleep 30"
sleep 0.5
check "$(logged borders):$(logged 'borders lit')" \
	"$((wh + ww - w0 - 1)):$wh" \
	"a third pane under the second: a row between them, lit beside the focus"
on_tmux select-pane -t %1
sleep 0.3
h1=$(on_tmux display-message -p -t %1 '#{pane_height}')
check "$(on_tmux list-panes -F '#{pane_active}' | tr -d '\n'):$(logged 'borders lit')" \
	"010:$((h1 + ww - w0 - 1))" "select-pane moves the focus and the lit separators"
on_tmux resize-pane -t %0 -x 20%
check "$(on_tmux display-message -p -t %0 '#{pane_width}')" \
	"$(((ww * 20 + 50) / 100))" "resize-pane sets the width of the main pane"
on_tmux kill-pane -t %2
check "$?:$(on_tmux list-panes -F '#{pane_id}' | tr '\n' ' ')" "0:%0 %1 " \
	"kill-pane closes a pane"
on_tmux kill-pane -t %9 2>/dev/null
check "$?" 1 "a pane that is not there is an error"
on_tmux set-option -p -t %1 pane-border-style fg=blue
on_tmux set-option -p -t %1 pane-active-border-style fg=blue
on_tmux select-pane -t %1 -T hola-1
on_tmux set-option -p -t %1 pane-border-format \
	'#[fg=blue,bold] #{pane_title} #[default]'
on_tmux set-option -w -t @0 pane-border-status top
sleep 0.3
check "$(on_tmux list-panes -F '#{pane_top}' | tr '\n' ' ')" "1 1 " \
	"pane-border-status top leaves a row over each pane for its title"
check "$(grep '^title %1 ' "$WORK/log.mosaic" | tail -1)" \
	"title %1 [ hola-1 ], colour 16777220" \
	"the title of a pane comes in its format and its colour"
on_tmux set-option -p -t %1 remain-on-exit failed
on_tmux respawn-pane -k -t %1 -- 'exit 3'
sleep 0.5
check "$(on_tmux list-panes -F '#{pane_dead}' | tr -d '\n')" "01" \
	"remain-on-exit failed keeps the pane of a program that fails"
on_tmux respawn-pane -t %1 -- 'sleep 30'
sleep 0.3
check "$(on_tmux display-message -p -t %1 '#{pane_dead} #{pane_title}')" \
	"0 hola-1" "respawn-pane starts it again, under the same title"
check "$(on_tmux respawn-pane -t %0 -- true 2>&1; echo "$?")" \
	"pane %0 still active
1" "a pane still running is not respawned without -k"
check "$(on_tmux show-options -g prefix):$(on_tmux show-options -v -p -t %1 \
	remain-on-exit)" "prefix C-b:failed" "show-options answers what was set"
on_tmux respawn-pane -k -t %1 -- 'exit 4'
sleep 0.3
check "$(on_tmux new-window 2>&1; echo "$?")" \
	"frost: tmux new-window is not supported
1" "an order frost does not do fails, and says so"
chord 125 14
wait_end $mosaic
check "$?" 0 "closing the window closes every pane, the dead ones too"

"$picture" toa "$WORK/d.toa"
"$picture" png "$WORK/p.png"
cat >"$WORK/draw.sh" <<'EOF'
printf '\033[?25l\033_frost image 3 data %s\033\\' "$(base64 -w0 "$1/d.toa")"
printf '\033_frost layer 1 above; draw 3 0 0 4 2\033\\\n\n\n'
printf '\033_frost image 4 data %s\033\\' "$(base64 -w0 "$1/p.png")"
printf '\033_frost layer 2 above; draw 4 0 0 2 1\033\\'
sleep 1
EOF
FROST_TEST_DUMP=$WORK/draw.png $frost sh "$WORK/draw.sh" "$WORK"
at() {
	"$picture" pixel "$WORK/draw.png" "$1" "$2"
}
check "$(at 0 8) $(at 48 8) $(at 16 8) $(at 16 24)" \
	"ff3366cc ffff9900 ff101418 ff3366cc" \
	"a drawing fills its cells at a whole scale, with the colors of the theme"
check "$(at 4 72) $(at 27 95) $(at 2 72)" "ffff0000 ffffffff ff101418" \
	"an image fits its cells, smoothed and centered"

cat >"$WORK/canvas.sh" <<'EOF'
printf '\033[?25l\033_frost image 7 canvas 4 4\033\\'
printf '\033_frost image 7 colors 1 #ff0000 #0000ff\033\\'
printf '\033_frost image 7 zone 0 0 4 4 AQEBAQEBAQEBAQEBAQEBAQ==\033\\'
printf '\033_frost layer 1 above; draw 7 0 0 4 2 scale 4 at 0.5 0\033\\'
sleep 0.5
printf '\033_frost image 7 zone 1 1 1 1 Ag==\033\\'
sleep 1
EOF
FROST_TEST_DUMP=$WORK/canvas.png $frost sh "$WORK/canvas.sh"
canvas_at() {
	"$picture" pixel "$WORK/canvas.png" "$1" "$2"
}
check "$(canvas_at 8 0) $(canvas_at 7 0) $(canvas_at 12 4) $(canvas_at 16 4) \
$(canvas_at 24 0)" "ffff0000 ff101418 ff0000ff ffff0000 ff101418" \
	"a canvas is drawn at its scale and place, with what changed later"

cat >"$WORK/anim.sh" <<'EOF'
printf '\033[?25l\033_frost image 3 data %s\033\\' "$(base64 -w0 "$1/d.toa")"
printf '\033_frost layer 1 above; draw 3 0 0 4 2 anim blink\033\\'
sleep 3
printf '\033[H\033[2J'
sleep 3
EOF
frames_of() {
	awk '/^frames, count / { n = $NF } END { print n + 0 }' "$WORK/log.anim"
}
FROST_TEST_LOG=$WORK/log.anim $frost --app-id anim sh "$WORK/anim.sh" "$WORK" &
win=$!
wait_window anim
sleep 1
a=$(frames_of)
sleep 1
b=$(frames_of)
sleep 2
c=$(frames_of)
sleep 1
d=$(frames_of)
check "$([ $((b - a)) -ge 5 ] && echo plays):$((d - c))" "plays:0" \
	"an animation plays while it is in view, and stops when it goes"
wait_end $win

if command -v dbus-daemon >/dev/null; then
	dbus-daemon --session --address="$DBUS_SESSION_BUS_ADDRESS" --fork \
		--print-pid >"$WORK/dbus.pid"
	build/test/tools/notify serve 2 "$WORK/notify.ready" >"$WORK/notices" &
	serve=$!
	wait_file "$WORK/notify.ready"
	$frost --app-id notices sh -c \
		"printf '\\007\\033]99;o=invisible;no\\033\\\\\\033]99;u=2;hello\\033\\\\'; sleep 1.2; printf '\\033]9;done\\007'; sleep 0.5"
	wait $serve
	check "$(cat "$WORK/notices")" "frost|0|frost · tab 1|hello|urgency=2 x-tundra-weight=0 x-tundra-color=accent|-1
frost|0|frost · tab 1|done|urgency=1|-1" \
		"the notices of a program go to flare: the urgent one calm and with the least weight"
	check "$(grep -c 'bell\|no|' "$WORK/notices")" 0 \
		"a bell or a notice for when it is not seen, in the tab in view, are not sent"
	kill "$(cat "$WORK/dbus.pid")"
fi

finish
