#!/usr/bin/env bash
# Secure media path test for Fase 1C (DTLS-SRTP with a pinned peer).
#
# Runs on_hevc_sender against on_hevc_receiver on loopback with --secure and the
# peer certificate fingerprint pinned on both sides, and asserts that
#   * the loopback stream still decodes frames through SRTP, and
#   * a wrong pin aborts the handshake before any media is exchanged.
#
# Usage: scripts/secure_media_test.sh [--frames N] [--port P]
# Needs the openssl CLI (MSYS2 package mingw-w64-ucrt-x86_64-openssl).

set -u

DIR="${DIR:-$(cd "$(dirname "$0")/.." && pwd)/dist/windows}"
RECV="$DIR/on_hevc_receiver.exe"
SEND="$DIR/on_hevc_sender.exe"

FRAMES=60
PORT=5050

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
if ! command -v openssl >/dev/null 2>&1; then
  echo "openssl is required to create the pinned identities" >&2
  exit 2
fi

WORK="$(mktemp -d)"
cleanup() {
  kill "${RP:-}" 2>/dev/null || true
  rm -rf "$WORK"
}
trap cleanup EXIT

# Two stable identities. The fingerprints have to be known before the processes
# start, which is why the media path takes --cert/--key instead of generating a
# throw-away certificate per session.
make_identity() {
  local name="$1"
  # MSYS2 rewrites arguments that start with '/' into Windows paths, which
  # turns -subj "/CN=..." into an invalid subject. Exclude only that one
  # argument: the -keyout/-out paths must still be translated, otherwise the
  # native openssl cannot open them.
  MSYS2_ARG_CONV_EXCL='/CN' openssl req -x509 -newkey ec \
    -pkeyopt ec_paramgen_curve:prime256v1 -nodes \
    -keyout "$WORK/$name.key" -out "$WORK/$name.crt" -days 1 \
    -subj "/CN=ON-$name" || return 1
}

if ! make_identity sender || ! make_identity receiver; then
  echo "FAIL: could not create the test identities" >&2
  exit 2
fi

fingerprint() {
  "$1" --cert "$2" --key "$3" --print-fingerprint 2>/dev/null |
    grep -oE '[0-9a-f]{64}' | head -1
}

SEND_FP="$(fingerprint "$SEND" "$WORK/sender.crt" "$WORK/sender.key")"
RECV_FP="$(fingerprint "$RECV" "$WORK/receiver.crt" "$WORK/receiver.key")"
if [[ ${#SEND_FP} -ne 64 || ${#RECV_FP} -ne 64 ]]; then
  echo "FAIL: --print-fingerprint did not report SHA-256 fingerprints" >&2
  exit 2
fi
echo "sender fingerprint... $SEND_FP"
echo "receiver fingerprint. $RECV_FP"

fail=0

# --- 1. wrong pin: the handshake must fail and no media may flow -------------
WRONG_FP="0"
[[ "${RECV_FP:0:1}" != "0" ]] && WRONG_FP="${RECV_FP:1}0"
P=$((PORT + 1))
rm -f /tmp/recv_secure_bad.log /tmp/send_secure_bad.log
"$RECV" --port "$P" --no-window --duration 12 --snapshot-limit 0 --secure \
  --cert "$WORK/receiver.crt" --key "$WORK/receiver.key" \
  --peer-fingerprint "$WRONG_FP" > /tmp/recv_secure_bad.log 2>&1 &
RP=$!
sleep 2
"$SEND" --remote 127.0.0.1 --port "$P" --width 320 --height 240 --fps 15 \
  --bitrate 500000 --frames "$FRAMES" --no-cc --secure \
  --cert "$WORK/sender.crt" --key "$WORK/sender.key" \
  --peer-fingerprint "$RECV_FP" > /tmp/send_secure_bad.log 2>&1
SEND_RC=$?
wait "$RP" 2>/dev/null
RECV_RC=$?
RP=""

if [[ "$SEND_RC" -eq 0 ]]; then
  echo "  FAIL: sender completed a handshake against a peer pinned elsewhere" >&2
  fail=1
fi
if [[ "$RECV_RC" -eq 0 ]]; then
  echo "  FAIL: receiver accepted a sender certificate that does not match the pin" >&2
  fail=1
fi
if ! grep -q 'handshake failed' /tmp/recv_secure_bad.log; then
  echo "  FAIL: receiver log has no handshake failure" >&2
  fail=1
fi
[[ "$fail" -eq 0 ]] && echo "mismatched pin: rejected (sender rc=$SEND_RC receiver rc=$RECV_RC)"

# --- 2. matching pins: media still flows through SRTP ------------------------
P=$((PORT + 2))
rm -f /tmp/recv_secure.log /tmp/send_secure.log
"$RECV" --port "$P" --no-window --duration 12 --snapshot-limit 0 --secure \
  --cert "$WORK/receiver.crt" --key "$WORK/receiver.key" \
  --peer-fingerprint "$SEND_FP" > /tmp/recv_secure.log 2>&1 &
RP=$!
sleep 2
"$SEND" --remote 127.0.0.1 --port "$P" --width 320 --height 240 --fps 15 \
  --bitrate 500000 --frames "$FRAMES" --no-cc --secure \
  --cert "$WORK/sender.crt" --key "$WORK/sender.key" \
  --peer-fingerprint "$RECV_FP" > /tmp/send_secure.log 2>&1
SEND_RC=$?
sleep 7
kill "$RP" 2>/dev/null || true
wait "$RP" 2>/dev/null || true
RP=""

decoded=$(grep -E 'frames decoded' /tmp/recv_secure.log | tail -1 | sed -E 's/[^0-9]//g')
incomplete=$(grep -E 'incomplete frames' /tmp/recv_secure.log | tail -1 | sed -E 's/[^0-9]//g')
echo "secure media: sender_rc=$SEND_RC decoded=${decoded:-?} incomplete=${incomplete:-?}"

if ! grep -q 'handshake complete' /tmp/recv_secure.log; then
  echo "  FAIL: receiver never completed the DTLS handshake" >&2
  fail=1
fi
if [[ "$SEND_RC" -ne 0 ]]; then
  echo "  FAIL: sender exited $SEND_RC" >&2
  fail=1
fi
if [[ -z "$decoded" || "$decoded" -lt 15 ]]; then
  echo "  FAIL: decoded ${decoded:-0} < 15" >&2
  fail=1
fi
if [[ -z "$incomplete" || "$incomplete" -gt 1 ]]; then
  echo "  FAIL: incomplete frames ${incomplete:-?} > 1" >&2
  fail=1
fi
[[ "$fail" -eq 0 ]] && echo "  PASS"

exit "$fail"
