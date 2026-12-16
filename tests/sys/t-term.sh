#!/bin/sh
term=${FROST_TERM:-build/test/frost-term}
client=build/test/tools/client
fail=0

check() {
	if [ "$1" = "$2" ]; then
		echo "ok - $3"
	else
		printf 'not ok - %s\n# got:\n%s\n# want:\n%s\n' "$3" "$1" "$2"
		fail=1
	fi
}

check "$($client $term 20 3 -- sh -c 'printf "hola\nmundo"')" "|hola
|mundo
|
cursor 5,1
exit 0" "the program writes on the screen"

check "$($client $term 20 3 -- sh -c 'exit 3' | tail -1)" "exit 3" \
	"its exit status reaches the window"

check "$($client $term 20 3 -i 'abc\n' -- head -n1 | head -2)" "|abc
|abc" "typed input reaches the program"

check "$($client $term 20 3 -r 10 4 -- sh -c 'sleep 0.3; stty size' | head -1)" \
	"|4 10" "a resize reaches the program"

check "$($client $term 20 3 -- sh -c 'printf %s "$TERM"' | head -1)" "|frost" \
	"TERM is frost"

check "$($term -h 0 3 20 3 2>/dev/null; echo "$?")" "2" \
	"a history of 0 MB is a usage error"

check "$($client $term 30 3 -- sh -c 'printf "\033]2;t\303\255tulo\007"' | head -1)" \
	"title título" "the title reaches the window"

check "$($client $term 20 3 -- sh -c 'printf "\033[c"; sleep 0.2' | tail -1)" \
	"exit 0" "an answer to the program does not hang the terminal"

check "$($client $term 20 3 -- sh -c 'seq 1 3000 | tail -1' | head -1)" "|3000" \
	"a lot of output gets through"

check "$($client $term 20 3 -l 400 -- sh -c 'printf a; sleep 0.2; printf "\nb\nc"; sleep 0.5' | head -1)" \
	"dirty 0 1 2" "a window that answers late gets what was written meanwhile"

check "$($client $term 20 3 -w 300 -b 2 -- sh -c 'seq 1 10; sleep 0.5')" "|7
|8
|9
cursor 0,4
exit 0" "back in the history, the view shows its rows over the screen"

check "$($client $term 20 3 -w 300 -b 2 -- sh -c 'seq 1 10; sleep 0.4; seq 11 12; sleep 0.4')" "|7
|8
|9
cursor 0,5
exit 0" "and keeps showing them while the program writes on"

check "$($client $term 20 3 -w 300 -b 50 -- sh -c 'seq 1 10; sleep 0.5' | head -1)" "|1" \
	"it stops at the first line"

lines=$(awk 'BEGIN { for (i = 0; i < 1000; i++) printf "%099d\\n", 0 }')
got=$(mktemp)
$client $term 20 3 -i "$lines" -- sh -c \
	"sleep 0.5; head -c 100000 | wc -c >$got" >/dev/null
check "$(cat "$got")" "100000" \
	"100 KB typed into a program that reads late all reach it"
rm -f "$got"

start=$(date +%s%N)
last=$($client $term 20 3 -s 200 -- seq 1 100000 | grep -c '^|100000$')
ms=$((($(date +%s%N) - start) / 1000000))
check "$last $([ "$ms" -lt 5000 ] && echo fast || echo "$ms ms")" "1 fast" \
	"a window that paints slowly does not hold the program"

pics=$(mktemp -d)
build/test/tools/picture toa "$pics/d.toa"
build/test/tools/picture png "$pics/p.png"
cat >"$pics/show.sh" <<'EOF'
send() {
	printf '\033_frost image %s data %s\033\\' "$1" "$(base64 -w0 "$2")"
}
send 3 "$1/d.toa"
printf '\033_frost layer 1 above; draw 3 0 0 4 2 anim blink\033\\'
send 4 "$1/p.png"
printf '\033_frost image 5 data %s\033\\' "$(printf 'TOA broken' | base64 -w0)"
send 3 "$1/d.toa"
sleep 0.2
EOF
check "$($client $term 20 3 -- sh "$pics/show.sh" "$pics" |
	grep -E '^(image|gone|draw|exit) ')" "image 1 drawing 4x2 frames 3 sealed
image 2 pixels 2x2 frames 1 sealed
gone 1
image 4 drawing 4x2 frames 3 sealed
draw 4 at 0,0
exit 0" "drawings and images decode in frost-term and reach the window sealed"
cat >"$pics/canvas.sh" <<'EOF'
printf '\033_frost image 7 canvas 64 32\033\\'
printf '\033_frost image 7 colors 1 #ff0000 accent#00ff00\033\\'
printf '\033_frost layer 1 above; draw 7 0 0 8 4 scale 2 at 0.5 0 alpha 200\033\\'
printf '\033_frost image 7 zone 2 3 2 2 AQIDBA==\033\\'
sleep 0.2
EOF
check "$($client $term 20 3 -- sh "$pics/canvas.sh" |
	grep -E '^(image|zone|colors|draw|exit) ')" "image 1 canvas 64x32 frames 1 sealed
colors 1 from 1, 2 sealed
zone 1 at 2,3 2x2 sealed
draw 1 at 0,0
exit 0" "a canvas reaches the window whole, and then only its changes"
rm -rf "$pics"
exit $fail
