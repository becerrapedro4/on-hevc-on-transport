#!/usr/bin/env bash
# Congestion-control smoke test for Fase 1B.
#
# Runs the sender with CC enabled under 5% injected loss and asserts the stream
# survives (sender exit 0, receiver decodes a reasonable number of frames).
#
# Usage: scripts/congestion_test.sh [--frames N] [--port P]

set -u

DIR="${DIR:-$(cd "$(dirname "$0")/.." && pwd)/dist/windows}"
RECV="$DIR/on_hevc_receiver.exe"
SEND="$DIR/on_hevc_sender.exe"

FRAMES=60
PORT=5030

while [[ $# -gt 0 ]]; do
  case "$1" in
    --frames) FRAMES="$2"; shift 2 ;;
    --port) PORT="$2"; shift 2 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

if [[ ! -x "$RECV" || ! -x "$SEND" ]]; then
  echo "missing binaries in $DIR" >&2
  exit 2
fi

rm -f /tmp/recv_cc.log /tmp/send_cc.log
"$RECV" --port "$PORT" --no-window --duration 12 --snapshot-limit 0 \
  > /tmp/recv_cc.log 2>&1 &
RP=$!
sleep 2
"$SEND" --remote 127.0.0.1 --port "$PORT" --width 320 --height 240 \
  --fps 15 --bitrate 500000 --frames "$FRAMES" --loss 5 \
  > /tmp/send_cc.log 2>&1 &
SP=$!
wait "$SP"
SENDER_RC=$?
sleep 7
kill "$RP" 2>/dev/null || true
wait "$RP" 2>/dev/null || true

decoded=$(grep -E 'frames decoded' /tmp/recv_cc.log | tail -1 | sed -E 's/[^0-9]//g')
incomplete=$(grep -E 'incomplete frames' /tmp/recv_cc.log | tail -1 | sed -E 's/[^0-9]//g')

echo "congestion test: sender_rc=$SENDER_RC decoded=${decoded:-?} incomplete=${incomplete:-?}"

if [[ "$SENDER_RC" -ne 0 ]]; then
  echo "  FAIL: sender exited $SENDER_RC" >&2
  exit 1
fi
if [[ -z "$decoded" ]]; then
  echo "  FAIL: could not parse receiver summary" >&2
  exit 1
fi
# stream must survive: at least half the frames decoded
if [[ "$decoded" -lt $(( FRAMES / 2 )) ]]; then
  echo "  FAIL: decoded $decoded < $(( FRAMES / 2 ))" >&2
  exit 1
fi
echo "  PASS"
exit 0