#!/bin/bash
# STARFISH on Maschine+.  Run on the developer image:   bash run.sh      (add --gain 0.5 for quieter)
# Works from the SD card or from /data over ssh. The load log is written to results/starfish-run.log next to this file.
SRC="$(cd "$(dirname "$0")" && pwd)"
WORK=/data/starfish-mplus
LOG="$SRC/results/starfish-run.log"
mkdir -p "$WORK" "$SRC/results" || exit 1
cp "$SRC/libstarfish.so" "$SRC/starfish_mplus.py" "$WORK/" || exit 1
systemctl stop ni-maschine-plus-demo 2>/dev/null
echo "Starting STARFISH. Quit: Ctrl-C, or hold FILE for 2 seconds. Load log: $LOG"
python3 "$WORK/starfish_mplus.py" --stats 10 --log "$LOG" "$@"
systemctl start ni-maschine-plus-demo 2>/dev/null
echo "Finished."
