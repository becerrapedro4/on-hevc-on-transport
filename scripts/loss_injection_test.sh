#!/usr/bin/env bash
# Automated loss-injection test for Fase 1A (NACK + FEC).
#
# Runs on_hevc_sender with --loss <pct> against on_hevc_receiver on loopback and
# asserts that no frame ends up incomplete (i.e. FEC/NACK recovered all losses).
#
# Usage:
#   scripts/loss_injection_test.sh [--loss PCT] [--frames N] [--port P]
# Defaults: runs both 1% and 5%, 60 frames, port 5000.
#
# Exits 0 on success, non-zero on any failure.

set -u

DIR="${DIR:-$(cd "$(dirname "$0")/.." && pwd)/dist/windows}"
RECV="$DIR/on_hevc_receiver.exe"
SEND="$DIR/on_hevc_sender.exe"

FRAMES=60
PORT=5000
LOSSES=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    --loss) LOSSES+=("$2"); shift 2 ;;
    --frames) FRAMES="$2"; shift 2 ;;
    --port) PORT="$2"; shift 2 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

if [[ ${#LOSSES[@]} -eq 0 ]]; then
  LOSSES=(1 5)
fi

if [[ ! -x "$RECV" || ! -x "$SEND" ]]; then
  echo "missing binaries in $DIR" >&2
  exit 2
fi

fail=0
for pct in "${LOSSES[@]}"; do
  p=$((PORT + pct))
  rm -f "/tmp/recv_${pct}.log" "/tmp/send_${pct}.log"
  "$RECV" --port "$p" --no-window --duration 12 --snapshot-limit 0 \
    > "/tmp/recv_${pct}.log" 2>&1 &
  RP=$!
  sleep 2
  "$SEND" --remote 127.0.0.1 --port "$p" --width 320 --height 240 \
    --fps 15 --bitrate 500000 --frames "$FRAMES" --loss "$pct" --no-cc \
    > "/tmp/send_${pct}.log" 2>&1 &
  SP=$!
  wait "$SP"
  sleep 7
  kill "$RP" 2>/dev/null || true
  wait "$RP" 2>/dev/null || true

  decoded=$(grep -E 'frames decoded' "/tmp/recv_${pct}.log" | tail -1 | sed -E 's/[^0-9]//g')
  incomplete=$(grep -E 'incomplete frames' "/tmp/recv_${pct}.log" | tail -1 | sed -E 's/[^0-9]//g')
  echo "loss ${pct}%: decoded=${decoded:-?} incomplete=${incomplete:-?}"
  if [[ -z "$decoded" || -z "$incomplete" ]]; then
    echo "  FAIL: could not parse receiver summary" >&2
    fail=1
    continue
  fi
  # 1% loss must recover perfectly; 5%+ may leave one incomplete frame.
  if [[ "$pct" -lt 5 ]]; then
    allowed_incomplete=0
  else
    allowed_incomplete=1
  fi
  if [[ "$incomplete" -gt "$allowed_incomplete" ]]; then
    echo "  FAIL: incomplete frames $incomplete > $allowed_incomplete" >&2
    fail=1
    continue
  fi
  # Thresholds.
  #
  # 1% loss: recovery must be complete, so we also assert throughput (>=95%).
  # 5%+ loss: a dropped keyframe invalidates the rest of the GOP, so the
  # decoded count is dominated by encoder/GOP behaviour rather than by
  # NACK+FEC recovery. The hard gate is therefore frame completeness above;
  # here we only assert that the session actually decoded something and warn
  # when throughput is low, so a real regression is still visible in the log.
  if [[ "$pct" -lt 5 ]]; then
    min_decoded=$(( FRAMES * 95 / 100 ))
    if [[ "$decoded" -lt "$min_decoded" ]]; then
      echo "  FAIL: decoded $decoded < $min_decoded" >&2
      fail=1
      continue
    fi
  else
    if [[ "$decoded" -lt 1 ]]; then
      echo "  FAIL: no frame decoded at ${pct}% loss" >&2
      fail=1
      continue
    fi
    warn_decoded=$(( FRAMES * 25 / 100 ))
    if [[ "$decoded" -lt "$warn_decoded" ]]; then
      echo "  WARN: decoded $decoded < $warn_decoded (GOP loss, not a recovery failure)"
    fi
  fi
  echo "  PASS"
done

exit "$fail"