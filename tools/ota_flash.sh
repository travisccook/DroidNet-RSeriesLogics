#!/usr/bin/env bash
# Flash an RSeries logics board over WiFi from the command line, and confirm it came back on the new build.
# Part of the DroidNet RSeries fork. Copyright (c) 2026 Travis Cook. LGPL-2.1-only.
#
# Usage:  bash tools/ota_flash.sh <board-host-or-ip> <image.app.bin>
#   e.g.  bash tools/ota_flash.sh 192.168.4.1 firmware/DroidNet-RSeriesLogics-esp32-<sha>.app.bin
#
#   1. Refuses a file that is not an app image: a .merged.bin (bootloader and all, for USB recovery) must
#      never go to the board's own updater. --force skips the name check, never the 0xE9 magic-byte check.
#   2. Asks /api/version what the board runs now (a build older than this script's has no /api/version).
#   3. Sends the image to /upload/firmware, the same upload the board's Reflash page makes. The board
#      answers "200 OK" when the flash took, and "500 FAIL" ("200 FAIL" before 2026-12-18) when it did not.
#   4. Waits up to 90 s for the board to reboot and answer /api/version, and checks its "fw" is the commit
#      in the image's name (DroidNet-RSeriesLogics-<chip>-<sha>.app.bin).
#
# Exit status: 0 flashed and confirmed; 1 refused or failed; 2 flashed, but the board did not confirm
# (it may be back on another address, or on a build that predates /api/version).
set -euo pipefail

FORCE=0
if [ "${1:-}" = "--force" ]; then FORCE=1; shift; fi
if [ $# -ne 2 ]; then
  echo "usage: $0 [--force] <board-host-or-ip> <image.app.bin>" >&2
  exit 1
fi
HOST="$1"
BIN="$2"
BASE="http://$HOST"

if [ ! -f "$BIN" ]; then echo "REFUSED: no such file: $BIN" >&2; exit 1; fi
case "$BIN" in
  *.merged.bin) echo "REFUSED: $BIN is a merged (USB recovery) image; send the .app.bin" >&2; exit 1 ;;
  *.app.bin) ;;
  *) if [ "$FORCE" -ne 1 ]; then echo "REFUSED: $BIN is not named *.app.bin (--force to send it anyway)" >&2; exit 1; fi ;;
esac
MAGIC="$(head -c 1 "$BIN" | od -An -tx1 | tr -d ' \n')"
if [ "$MAGIC" != "e9" ]; then echo "REFUSED: $BIN does not start with the ESP32 image byte 0xE9" >&2; exit 1; fi

WANT=""
if [[ "$(basename "$BIN")" =~ ^DroidNet-RSeriesLogics-[a-z0-9]+-([0-9a-f]{7})\.app\.bin$ ]]; then
  WANT="${BASH_REMATCH[1]}"
fi

version() { curl -sS --max-time 5 "$BASE/api/version" 2>/dev/null || true; }
fw_of() { sed -n 's/.*"fw":"\([^"]*\)".*/\1/p'; }

BEFORE="$(version | fw_of)"
echo "board $HOST runs: ${BEFORE:-a build without /api/version}"
echo "sending $(basename "$BIN") ($(wc -c < "$BIN" | tr -d ' ') bytes)${WANT:+, commit $WANT}"

# The board drops the connection as it reboots after a good flash, so curl can end with an error
# after the status line has arrived: judge by the status line, not curl's exit status.
STATUS="$(curl -sS --max-time 300 -H "Expect:" --data-binary @"$BIN" -D - -o /dev/null \
  "$BASE/upload/firmware" 2>/dev/null | head -1 | tr -d '\r' || true)"
echo "board answered: ${STATUS:-nothing}"
case "$STATUS" in
  *" 200 OK"*) ;;
  *FAIL*) echo "FAILED: the board refused the image (see its serial console); it still runs ${BEFORE:-its old build}" >&2; exit 1 ;;
  *) echo "FAILED: no answer from $BASE/upload/firmware" >&2; exit 1 ;;
esac

echo "flashed; waiting for the board to come back"
for _ in $(seq 1 45); do
  sleep 2
  NOW="$(version | fw_of)"
  if [ -n "$NOW" ]; then
    echo "board $HOST runs: $NOW"
    if [ -z "$WANT" ] || [ "$NOW" = "$WANT" ]; then echo "OK"; exit 0; fi
    echo "WARNING: expected commit $WANT" >&2
    exit 2
  fi
done
echo "WARNING: flashed, but $HOST did not answer /api/version within 90 s" >&2
exit 2
