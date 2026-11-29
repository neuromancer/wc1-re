#!/bin/sh
# Cross-play: the SDL2 port and dosbox3d's browser page fly one mission in the
# same lobbylink room, on the production lobby and the live page by default.
#
#   tests/net/crossplay.sh port-host [SECONDS]   the port hosts, the page joins
#   tests/net/crossplay.sh page-host [SECONDS]   the page hosts, the port joins
#
# Needs a build with rooms (make modern, with cargo), Google Chrome, and:
#   GAME_FILE       the GOG installer of Wing Commander, which the page unpacks
#   PLAYWRIGHT_DIR  a folder whose node_modules has playwright
# Optional: PAGE (the page, https://fireflyk64.github.io/dosbox/), WCLOBBY (the
# lobby server, the port's and page's default), MODERN_RUN_DIR (the port's
# game data, data/full), OUT (logs, out-modern/crossplay).
set -u
mode=${1:-}
seconds=${2:-120}
case "$mode" in
    port-host|page-host) ;;
    *) echo "usage: $0 port-host|page-host [SECONDS]" >&2; exit 2 ;;
esac
: "${GAME_FILE:?the GOG installer of Wing Commander}"
: "${PLAYWRIGHT_DIR:?a folder whose node_modules has playwright}"
root=$(cd "$(dirname "$0")/../.." && pwd)
page=${PAGE:-https://fireflyk64.github.io/dosbox/}
run_dir=${MODERN_RUN_DIR:-$root/data/full}
out=${OUT:-$root/out-modern/crossplay}
game=${GAME:-$root/out-modern/wc1-modern}
room="WC1RE-$(od -An -N4 -tx4 /dev/urandom | tr -d ' ')"
mkdir -p "$out"
rm -f "$out/port.log" "$out/page.log"
echo "room $room ($mode)"

start_port() {
    (cd "$run_dir" && exec env WCROOM="$room" MIS=0 SERIES=1 WCNET_AUTOKEYS=1 WCNET_LOG=2 \
        WCCALLSIGN=PORT timeout $((seconds + 240)) "$game" > "$out/port.log" 2>&1) &
    port=$!
}
start_page() {
    (cd "$out" && exec env LOBBY="${WCLOBBY:-}" SHOT="$out/page.png" \
        node "$root/tests/net/crossplay.mjs" "$page" "$room" "$1" "$seconds" > "$out/page.log" 2>&1) &
    page_pid=$!
}
wait_for() {
    tries=0
    while ! grep -q "$2" "$1" 2>/dev/null; do
        tries=$((tries + 1))
        [ $tries -gt 240 ] && return 1
        sleep 1
    done
}

if [ "$mode" = port-host ]; then
    start_port
    wait_for "$out/port.log" "as player 0 of" || { echo "the port did not get into the room"; kill $port; exit 1; }
    start_page wingman
else
    start_page host
    wait_for "$out/page.log" "joined room .* as player 0" || { echo "the page did not get into the room"; kill $page_pid; exit 1; }
    start_port
fi
wait $page_pid
page_ok=$?
kill $port 2>/dev/null
wait $port 2>/dev/null
grep -v 'frame [0-9]*: slot' "$out/port.log" | sed 's/^/[port] /' | head -30
cat "$out/page.log"
if [ "$mode" = port-host ]; then
    grep -q 'connected as player' "$out/port.log" && grep -q 'sending the mission start state' "$out/port.log"
else
    grep -q 'we are player' "$out/port.log"
fi
port_ok=$?
if [ $page_ok -eq 0 ] && [ $port_ok -eq 0 ]; then
    echo "CROSSPLAY OK ($mode, room $room)"
    exit 0
fi
echo "CROSSPLAY FAILED ($mode, room $room)"
exit 1
