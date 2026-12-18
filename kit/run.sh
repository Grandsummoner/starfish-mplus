#!/bin/bash
# STARFISH on Maschine+, step 1.  Run on the developer image:   bash run.sh      (add --gain 0.5 for quieter)
SRC="$(cd "$(dirname "$0")" && pwd)"
WORK=/data/starfish-mplus
mkdir -p "$WORK" "$SRC/results" || exit 1
cp "$SRC/libstarfish.so" "$SRC/starfish_mplus.py" "$WORK/" || exit 1
systemctl stop ni-maschine-plus-demo 2>/dev/null
echo "Starting STARFISH. Quit: Ctrl-C, or hold FILE for 2 seconds."
python3 "$WORK/starfish_mplus.py" "$@" 2>&1 | tee "$SRC/results/starfish-run.log"
systemctl start ni-maschine-plus-demo 2>/dev/null
echo "Finished. The log is in $SRC/results/starfish-run.log"
