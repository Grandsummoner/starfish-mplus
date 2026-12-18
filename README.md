# starfish-mplus

STARFISH for the Native Instruments Maschine+ (2.4+, developer image): one STARFISH across both displays,
compiled natively for the Maschine+'s x86-64 Atom, no FM-1 emulation.

Status: design agreed, nothing built yet. See DESIGN.md.

## Build (step 1)
    pip install ziglang pillow
    git clone --recursive https://github.com/Grandsummoner/starfish
    tools/build.sh ./starfish        # -> build/libstarfish.so (glibc 2.35 compatible)
Copy build/libstarfish.so and host/starfish_mplus.py to the Maschine+ (see the kit's run.sh).
host/mp_emu.c wraps fm1-base's web emulator interface (web/emu/emu_web.c) with a real-time ALSA thread.
