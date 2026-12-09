#!/bin/sh
fail=0

check() {
	if [ "$1" = "$2" ]; then
		echo "ok - $3"
	else
		echo "not ok - $3 (got '$1', want '$2')"
		fail=1
	fi
}

if ! command -v dbus-run-session >/dev/null; then
	echo "ok - # skip: no dbus-run-session"
	exit 0
fi
tool=$(pwd)/build/test/tools/notify
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
dbus-run-session -- sh -c '
	"$1" serve 2 "$2/ready" > "$2/got" &
	s=$!
	n=0
	while [ ! -e "$2/ready" ] && [ $n -lt 50 ]; do
		sleep 0.1
		n=$((n + 1))
	done
	"$1" send "frost · tab 2" "ssh to h: not using post-quantum key exchange" 1
	"$1" send "frost · tab 1" "make: all built" 0
	wait $s
' sh "$tool" "$dir"
check "$(sed -n 1p "$dir/got")" \
	"frost|0|frost · tab 2|ssh to h: not using post-quantum key exchange|urgency=2 x-tundra-weight=0 x-tundra-color=accent|-1" \
	"an urgent notice: critical, the least weight and the calm color"
check "$(sed -n 2p "$dir/got")" \
	"frost|0|frost · tab 1|make: all built|urgency=1|-1" \
	"any other: normal, with no hints of Tundra"
exit $fail
