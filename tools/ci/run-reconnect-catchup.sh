#!/usr/bin/env bash
# Reconnect catch-up: the real apclientpp client (tools/test-reconnect-catchup.cpp)
# against tools/fake-ap-server.py, which sends ITEMS items in PACKETS packets.
# Needs python3-websockets and the vendored headers (ap/vendor/fetch-deps.sh).
set -euo pipefail
cd "$(dirname "$0")/../.."
items=${ITEMS:-5000}
packets=${PACKETS:-50}
work=$(mktemp -d /tmp/ctr-catchup-XXXXXX)
server=
cleanup() { [ -n "$server" ] && kill "$server" 2>/dev/null || true; rm -rf "$work"; }
trap cleanup EXIT
g++ -std=c++17 -O1 -m32 -DCTR_AP -DCTR_CUSTOM_TRACKS -DAP_NO_SCHEMA -DASIO_STANDALONE \
  -D_WEBSOCKETPP_CPP11_THREAD_=1 -D_WEBSOCKETPP_CPP11_STL_=1 \
  -Iap/vendor/apclientpp -Iap/vendor/wswrap/include -Iap/vendor/websocketpp \
  -Iap/vendor/asio/include -Iap/vendor/json/include -Iap \
  "${1:-tools/test-reconnect-catchup.cpp}" ap/ap_net.cpp ap/ap_seedcfg.cpp \
  -lssl -lcrypto -lz -pthread -o "$work/catchup"
port=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
python3 tools/fake-ap-server.py --port "$port" --items "$items" --packets "$packets" > "$work/server.log" 2>&1 &
server=$!
for _ in $(seq 50); do grep -q READY "$work/server.log" && break; sleep 0.1; done
grep -q READY "$work/server.log" || { cat "$work/server.log"; exit 1; }
# The client keeps held checks under memcards/ in its working folder: run it
# in the scratch folder so nothing lands in the checkout.
(cd "$work" && ./catchup "ws://127.0.0.1:$port" "$items")
