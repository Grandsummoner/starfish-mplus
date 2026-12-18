#!/bin/bash
# Compiler wrapper for tools/build.sh: fm1-base's build.py compiles its host simulator with $CC; this builds
# host/mp_emu.c (the simulator's web interface plus the Maschine+ glue) as a shared library instead.
CC="${REALCC:-cc}"
args=(); link=1
for a in "$@"; do [ "$a" = "-c" ] && link=0; done
for a in "$@"; do
  case "$a" in
    */host/plat_host.c) args+=("${MP_ROOT}/host/mp_emu.c");;
    -std=c99) args+=("-std=gnu99");;
    *) args+=("$a");;
  esac
done
if [ $link = 1 ]; then
  exec $CC -shared -fPIC -pthread -DPLAT_WEB -I"${STARFISH}/base/host" -I"${STARFISH}/base/web/emu" "${args[@]}"
else
  exec $CC -fPIC -DPLAT_WEB "${args[@]}"
fi
