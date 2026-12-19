STARFISH on Maschine+ (sound, screen, pads, buttons, knobs)

WHAT IT DOES
  The left display shows STARFISH, scaled to the display height. The 16 pads play the 16 white keys.
  Buttons 1-8 above the displays: FX SEL ENV LFO EDIT GLO ARP SEQ.  Below the knobs: Pad Mode = HOME, Keyboard = SAVE.
  PLAY, REC, Page left/right = OCT-/OCT+. Knobs 1-4 = KNOB1-4. The big encoder = SELECT (the preset browser comes later).
  The right display stays a plain text console for now.
  The audio load is logged every 10 seconds to results/starfish-run.log (not shown on screen).

START (developer image, from your PC over Wi-Fi)
  scp * root@maschine-plus.local:/data/starfish-mplus-kit/      (run in this folder; make the folder first with
                                                                  ssh root@maschine-plus.local "mkdir -p /data/starfish-mplus-kit")
  ssh root@maschine-plus.local bash /data/starfish-mplus-kit/run.sh

START (from the SD card, with the USB keyboard on the Maschine+)
  bash /run/media/mmcblk0p1/starfish-mplus-kit/run.sh

QUIT: Ctrl-C, or hold FILE for 2 seconds. The Maschine+ demo restarts afterwards.
SAFETY: keep the headphone and Line Out knobs low for a first try.
