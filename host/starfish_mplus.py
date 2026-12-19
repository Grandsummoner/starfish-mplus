#!/usr/bin/env python3
"""STARFISH on the Maschine+ (step 1): sound, the STARFISH screen (scaled to 272x272) on the left display, pads, the buttons and knobs.

Runs on the Maschine+ developer image. It reuses NI's hardware demo (/usr/bin/ni-maschine-plus-demo) for the
panel's USB protocol and the display, and libstarfish.so (STARFISH's host simulator plus an ALSA audio thread, see
host/mp_emu.c) for the sound and the screen. The audio runs in a C thread of its own, so Python only handles input,
lights and the screen.

    python3 starfish_mplus.py [--display left|right] [--gain 0.8] [--stats 10 --log FILE]
Quit: Ctrl-C on the keyboard, or hold FILE for 2 seconds."""
import argparse, ctypes, importlib.machinery, importlib.util, os, queue, signal, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
DEMO = os.environ.get("NI_DEMO", "/usr/bin/ni-maschine-plus-demo")
KNOB_COUNTS_PER_DETENT = int(os.environ.get("MP_KNOB_COUNTS", "16"))   # the Maschine+ knobs give 1000 counts a turn
SCREEN_X, SCREEN_Y = 104, 0                                             # the screen, scaled to 272x272, centred on 480x272


def load_demo():
    loader = importlib.machinery.SourceFileLoader("nimh", DEMO)
    spec = importlib.util.spec_from_loader("nimh", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


# STARFISH's buttons (plat.h): FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+
B_FX, B_SEL, B_ENV, B_LFO, B_EDIT, B_GLO, B_HOME, B_SAVE, B_ARP, B_SEQ, B_PLAY, B_REC, B_OCTM, B_OCTP = range(14)
EN_SELECT, EN_ALGO, EN_PRESET, EN_K1, EN_K2, EN_K3, EN_K4 = range(7)

# Maschine+ button name -> STARFISH button (the design in DESIGN.md; the four below the knobs are in the order
# HOME, SAVE, then the two still to come, KEYBOARD and PAD MODE)
BUTTON_MAP_NAMES = {
    "BUTTON_1": B_FX, "BUTTON_2": B_SEL, "BUTTON_3": B_ENV, "BUTTON_4": B_LFO,
    "BUTTON_5": B_EDIT, "BUTTON_6": B_GLO, "BUTTON_7": B_ARP, "BUTTON_8": B_SEQ,
    "PAD_MODE": B_HOME, "KEYBOARD": B_SAVE,
    "PLAY": B_PLAY, "RECORD": B_REC, "REC": B_REC, "LEFT": B_OCTM, "RIGHT": B_OCTP,
}


class Mapper:
    """Turns the panel's input reports into calls on the library"""
    def __init__(self, nimh, lib):
        self.n, self.lib = nimh, lib
        self.button_map = {nimh.BUTTON_NUMBER[name]: bit for name, bit in BUTTON_MAP_NAMES.items() if name in nimh.BUTTON_NUMBER}
        self.white = (ctypes.c_uint8 * 16)()
        lib.mp_keymap(self.white)
        self.held = 0
        self.enc = None
        self.knobs = [None] * 8
        self.knob_rest = [0] * 4
        self.file_since = None

    def report(self, data, initial=False):
        n = self.n
        if data[0] == n.REPORT_CONTROLS:
            self.controls(data[1:], initial)
        elif data[0] == n.REPORT_PADS and not initial:
            self.pads(data[1:])

    def controls(self, d, initial):
        n, lib = self.n, self.lib
        held = 0
        for button, bit in self.button_map.items():
            if d[button // 8] & (1 << (button % 8)):
                held |= 1 << bit
        if held != self.held:
            self.held = held
            lib.mp_buttons(held)
        file_down = bool(d[n.FILE // 8] & (1 << (n.FILE % 8)))
        if file_down and self.file_since is None:
            self.file_since = time.monotonic()
        elif not file_down:
            self.file_since = None
        position = d[n.ENCODER_OFFSET] & 0x0F
        if self.enc is not None and not initial:
            delta = n.wrapped_delta(position, self.enc, n.ENCODER_STEPS, 7)
            if delta:
                lib.mp_enc(EN_SELECT, delta)
        self.enc = position
        for knob in range(4):                                 # knobs 1-4 are K1-K4 (knobs 5-8 come with the right screen)
            value = n.u16(d, n.KNOBS_OFFSET + knob * 2)
            if self.knobs[knob] is not None and not initial:
                self.knob_rest[knob] += n.wrapped_delta(value, self.knobs[knob], n.KNOB_STEPS, 500)
                steps = int(self.knob_rest[knob] / KNOB_COUNTS_PER_DETENT)
                if steps:
                    self.knob_rest[knob] -= steps * KNOB_COUNTS_PER_DETENT
                    lib.mp_enc(EN_K1 + knob, steps)
            self.knobs[knob] = value

    def pads(self, d):
        n, lib = self.n, self.lib
        for pad, kind, value in n.pad_events(d):
            key = self.white[n.PAD_NUMBER[pad] - 1]
            if kind == n.PAD_HIT_ON:
                lib.mp_key(key, max(1, min(127, value * 127 // n.ANALOG_MAX)), 0)
            elif kind == n.PAD_HIT_OFF:
                lib.mp_key(key, 0, 0)

    def lights(self, leds):
        """Fills the LED bytes (nimh.NUM_LEDS) from the library's lights"""
        n, lib = self.n, self.lib
        v = (ctypes.c_uint32 * 4)()
        lib.mp_lights(v)
        lit_buttons, lit_keys, dim_buttons, dim_keys = v
        for button, bit in self.button_map.items():
            name = n.BUTTONS[button]
            led = n.LEDS.get(name)
            if led is None:
                continue
            if lit_buttons >> bit & 1:
                leds[led] = n.led_byte(n.LED_WHITE, n.BRIGHT)
            elif dim_buttons >> bit & 1:
                leds[led] = n.led_byte(n.LED_WHITE, n.DIM)
        for pad in range(n.NUM_PADS):
            key = self.white[n.PAD_NUMBER[pad] - 1]
            if lit_keys >> key & 1:
                leds[n.LED_PAD + pad] = n.led_byte(n.LED_CYAN, n.BRIGHT)
            else:
                leds[n.LED_PAD + pad] = n.led_byte(n.LED_BLUE, n.DIM)


AUDIO_ERRORS = {1: "libasound.so.2 not found", 2: "cannot open the audio device hw:CARD=Plus,DEV=0 (is another program using it?)",
                3: "the audio device refused 48 kHz, 4 channels, 32 bit", 4: "ALSA software parameters failed"}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--display", choices=("left", "right"), default="left")
    parser.add_argument("--gain", type=float, default=0.8, help="output level 0..1 (default 0.8)")
    parser.add_argument("--stats", type=float, default=0, help="log the audio load every N seconds (default: off)")
    parser.add_argument("--log", default=None, help="write the stats to this file instead of the terminal")
    args = parser.parse_args()
    logfile = open(args.log, "a", buffering=1) if args.log else None

    def say(text, stats=False):
        """Important messages go to the terminal and the log; the stats only to the log (or the terminal without one)"""
        if logfile:
            logfile.write(text + "\n")
        if not stats or not logfile:
            print(text, flush=True)
    nimh = load_demo()
    lib = ctypes.CDLL(os.path.join(HERE, "libstarfish.so"))
    lib.mp_set_gain.argtypes = (ctypes.c_float,)
    lib.mp_blit.argtypes = (ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)
    lib.mp_blits.restype = ctypes.c_uint32
    lib.mp_set_gain(args.gain)
    hid = fb = None
    stop = threading.Event()
    reports = queue.Queue()
    signal.signal(signal.SIGTERM, lambda *a: stop.set())
    signal.signal(signal.SIGINT, lambda *a: stop.set())
    try:
        lib.mp_boot()
        hid = nimh.HidInterface()
        fb = nimh.Framebuffer(args.display)
        fb_addr = ctypes.addressof(ctypes.c_char.from_buffer(fb.mm))
        fb.rect(0, 0, fb.width, fb.height, 0)
        fb.flush()
        say("Display: %s (%s)" % (args.display, fb.name))
        mapper = Mapper(nimh, lib)
        hid.write_report(nimh.REPORT_COMMAND, nimh.STANDALONE_MODE)
        mapper.report(hid.get_input_report(nimh.REPORT_CONTROLS, nimh.CONTROLS_LENGTH), initial=True)

        def reader():
            try:
                os.sched_setscheduler(0, os.SCHED_FIFO, os.sched_param(nimh.READER_PRIORITY))
            except OSError:
                pass
            while not stop.is_set():
                try:
                    report = hid.read_report(nimh.READ_TIMEOUT_MS)
                except OSError as e:
                    reports.put(e)
                    return
                if report:
                    if report[0] == nimh.REPORT_PADS:       # pads go straight in: no waiting for the frame
                        mapper.report(report)
                    else:
                        reports.put(report)
        threading.Thread(target=reader, daemon=True).start()
        lib.mp_audio_start()
        time.sleep(0.3)
        err = lib.mp_audio_error()
        if err:
            say("AUDIO FAILED: %s" % AUDIO_ERRORS.get(err, err))
        leds = bytearray(nimh.NUM_LEDS)
        sent = [None, None]
        last_blits = None
        next_stats = time.monotonic() + (args.stats or 1e9)
        stats = (ctypes.c_uint32 * 5)()
        while not stop.is_set():
            deadline = time.monotonic() + nimh.FRAME_TIME
            while True:
                try:
                    report = reports.get(timeout=max(0.0, deadline - time.monotonic()))
                except queue.Empty:
                    break
                if isinstance(report, OSError):
                    raise report
                mapper.report(report)
            if mapper.file_since is not None and time.monotonic() - mapper.file_since > 2.0:
                say("FILE held: quitting")
                break
            blits = lib.mp_blits()
            if blits != last_blits:
                last_blits = blits
                lib.mp_blit(fb_addr, fb.fb_stride, fb.fb_x + SCREEN_X, SCREEN_Y)
            leds[:] = bytes(nimh.NUM_LEDS)
            mapper.lights(leds)
            for i, (report_id, part) in enumerate(((nimh.REPORT_LEDS_1, bytes(leds[:nimh.LED_REPORT_SPLIT])),
                                                   (nimh.REPORT_LEDS_2, bytes(leds[nimh.LED_REPORT_SPLIT:])))):
                if part != sent[i]:
                    hid.write_report(report_id, part)
                    sent[i] = part
            if args.stats and time.monotonic() >= next_stats:
                next_stats += args.stats
                lib.mp_stats(stats)
                say("audio: load %d%%  worst block %.1f ms (of 2.7)  xruns %d  | app cpu %d%%" %
                    (stats[2], stats[3] / 1000.0, stats[0], stats[4]), stats=True)
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        stop.set()
        lib.mp_audio_stop()
        try:
            if hid:
                hid.write_report(nimh.REPORT_LEDS_1, bytes(nimh.LED_REPORT_SPLIT))
                hid.write_report(nimh.REPORT_LEDS_2, bytes(nimh.NUM_LEDS - nimh.LED_REPORT_SPLIT))
        except OSError:
            pass
        if fb:
            fb.close()
        if hid:
            hid.close()


if __name__ == "__main__":
    main()
