# STARFISH on Maschine+: design (agreed so far)

## Why native
fm1-emu measured 0.4-0.9x real time on the Maschine+'s Atom E3940 (needs 1.5x+), so the .fwsc cannot run
there. STARFISH's source builds natively (app/ plus fm1-base; a host build already runs on x86). Only the
platform layer (plat.h) has to be written for the Maschine+.

## Shape
One STARFISH across both displays. Left display = where you are (the page, 4 parameters under knobs 1-4).
Right display = context that complements the left (4 parameters under knobs 5-8).
Each display is 480x272. Both keep STARFISH's look, rearranged so controls sit above/below their hardware.

## Controls
| FM-1 | Maschine+ |
|---|---|
| FX, SEL, ENV, LFO, EDIT, GLO, ARP, SEQ | The 8 buttons above the displays (labelled on screen) |
| HOME, SAVE | Buttons below knobs 5-8: the Pad Mode and Keyboard buttons, in that order (HOME, SAVE) |
| Keyboard, Pad Mode | The Chords and Step buttons, in that order. Pad Mode = the 16 white keys; Keyboard = chromatic |
| Chords (new) | SHIFT + Keyboard (to be confirmed) |
| PLAY, REC | Play, Record |
| KNOB1-4 | Knobs 1-4 (left screen) |
| Right-screen parameters | Knobs 5-8 |
| MASTER | The Maschine+ output/headphone knobs |
| SELECT, PRESETS, ALGORITHM | The 4-way encoder: preset browser (below) |
| OCT-, OCT+ (also No, Yes) | Page left, Page right |
| 16 white keys | The 16 pads |
| SEQ steps | Pads become steps 1-16 whenever SEQ is open |
| Drum voices 1-8 | Group A-H |
| Drum mute, drum clear | Mute, Erase |
| Layer mutes (HOME + black keys 1-4) | Solo + Group A-D |
| Memorise / recall (HOME + SAVE) | Variation |
| Note Repeat | spare |

Unmapped black-key functions still to be checked against app.c and the manual.

## Preset browser (encoder)
Turning does nothing while it is closed (no accidental changes).
1. Click: opens the browser on the right screen (columns Engine | Bank | Preset, starting in Preset).
2. Turn: moves through presets; each one loads as a live preview.
3. Click: keep. Page left: cancel and restore the previous sound, including unsaved edits.
Bank and Engine are reached by scrolling past the top of the list; tilts (left/right = bank, up/down =
engine) are optional shortcuts that only work while the browser is open.
In SEQ no browser: turning picks the drum voice, tilts follow STARFISH (kit, drum bus).

## Right screen by left page (first pass, verify each against the code)
- Patch / global mix: preset list with scope / levels and mutes
- Oscillator pages: waveform; Filter pages: response curve; ENV: both envelopes; LFO: shape and target
- FX: signal chain / delay taps / gate pattern; ARP: piano roll; Progressions: chord sequence
- SEQ (drum voice, Euclid, loop): all 8 lanes with playhead; Sidechain: ducking curve; REC: loop timeline
Build order: drum lanes, envelopes, filter curve, then the rest.

## Hardware (from NI's demo, ni-maschine-plus-demo)
Displays: framebuffers of the ni_mh1071_display driver (dual layout = one 480x272 per display; the text console
uses one display until stopped). Controls and LEDs: the panel's USB HID interface through usbfs ioctls (no hidraw).
Audio: the built-in interface through ALSA.

## Build plan
1. Sound, speed and screen: STARFISH playing through the Maschine+, load reported, one frame on a display.
2. Controls and LEDs per the table above.
3. Both displays: left page, right context.
4. Saves, then start on boot from the stick.
Open: how the audio rate (Maschine+) relates to STARFISH's render rate; first-build load on the Atom (unmeasured).
