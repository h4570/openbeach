#!/usr/bin/env bash
# Proves that an unpacked Linux release is self-contained (docs/build/releases.md, docs/build/steam-deck.md): the desktop
# libraries SDL loads at run time are in game/lib, they resolve inside the archive, and the game starts on a system that
# has none of them. Runs in a bare archlinux container (the SteamOS base) without installing anything: it uses only bash,
# coreutils and ldd from glibc, never readelf.
#   tools/ci/linux_smoke_selfcontained.sh <unpacked release directory>
set -euo pipefail

dir="$(cd "$1" && pwd)"
game="$dir/game"
lib="$game/lib"

[[ -x "$game/OpenBeach" ]] || { echo "error: no game/OpenBeach in $dir" >&2; exit 1; }
[[ -d "$lib" ]] || { echo "error: no game/lib in $dir: the package is not self-contained" >&2; exit 1; }

# The libraries SDL's X11 video driver loads at run time (tools/ci/linux_release.sh bundles them). The container has none
# of them, so a missing one would only show up later as a driver that does not start. The Wayland stack is the system's
# on purpose: libdecor and libEGL exchange Wayland handles with it, so it cannot be bundled (bundle_libs.py).
expected=(libX11.so.6 libXext.so.6 libXcursor.so.1 libXi.so.6 libXfixes.so.3 libXrandr.so.2 libXss.so.1)
for name in "${expected[@]}"; do
    [[ -f "$lib/$name" ]] || { echo "error: game/lib has no $name" >&2; exit 1; }
done

# A game directory and a scratch directory of our own: the release is mounted read-only, and the game writes its ini, log
# and saves beside it.
work="$(mktemp -d)"
cp -R "$game/l0" "$work/game"
log="$work/game/openbeach.log"
pid=""
cleanup() {
    [[ -n "$pid" ]] && kill -KILL "$pid" 2>/dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT

# Nothing in the archive may need a library this system does not have. The bundled libraries find their own dependencies
# through their $ORIGIN rpath, which the libX11/libxcb pair below shows (the container has no libxcb of its own).
for elf in "$game/OpenBeach" "$lib"/*.so*; do
    ldd "$elf" >"$work/ldd.log" 2>&1 || true
    if grep "not found" "$work/ldd.log" >/dev/null; then
        echo "error: $elf needs a library this system does not have:" >&2
        grep "not found" "$work/ldd.log" >&2
        exit 1
    fi
done
# On a system without libxcb (this container, a bare SteamOS image) the bundled libX11 has to find the bundled libxcb:
# that is its $ORIGIN rpath at work. It also does on a desktop, because a RUNPATH comes before the loader's cache.
if [[ -f "$lib/libxcb.so.1" ]]; then
    ldd "$lib/libX11.so.6" >"$work/ldd.log" 2>&1 || true
    if ! grep "libxcb.so.1 => $lib/libxcb.so.1" "$work/ldd.log" >/dev/null; then
        echo "error: game/lib/libX11.so.6 does not find the bundled libxcb.so.1 (no \$ORIGIN rpath)" >&2
        exit 1
    fi
fi
echo "self-contained: game/lib resolves on a system without the desktop libraries"

# SDL loads its video drivers at run time, so the binaries' rpath has to reach the bundle. With no display the X11
# driver still loads its library first and then fails on the display: a "Failed loading libX11.so.6" is the bundle's
# failure.
rm -f "$log"
# The game exits when the driver cannot open a display: any exit code is fine here, a load failure is not.
SDL_VIDEO_DRIVER=x11 OBL_PACK=l0 timeout 60 "$game/OpenBeach" --no-settings --game-dir "$work/game" \
    >"$work/probe.log" 2>&1 || true
if grep -q "Failed loading libX11" "$work/probe.log" "$log" 2>/dev/null; then
    echo "error: SDL's X11 driver could not load libX11 from game/lib:" >&2
    cat "$work/probe.log" "$log" 2>/dev/null >&2 || true
    exit 1
fi
echo "self-contained: SDL's X11 driver loads its libraries from game/lib"

# The game itself on SDL's dummy driver: no window system, no audio device, nothing of the container.
rm -f "$log"
SDL_VIDEO_DRIVER=dummy SDL_AUDIO_DRIVER=dummy OBL_PACK=l0 XDG_RUNTIME_DIR="$work" \
    "$game/OpenBeach" --no-settings --game-dir "$work/game" >"$work/stdout.log" 2>&1 &
pid=$!
ready=0
for _ in $(seq 600); do
    kill -0 "$pid" 2>/dev/null || break
    if grep -q "RendererConstruct" "$log" 2>/dev/null && grep -q "sdl presenter: texture" "$log" 2>/dev/null; then
        ready=1
        break
    fi
    sleep 0.1
done
if [[ "$ready" != 1 ]]; then
    echo "error: the game did not reach its main loop on SDL's dummy driver" >&2
    cat "$work/stdout.log" "$log" 2>/dev/null >&2 || true
    exit 1
fi
sleep 2
kill -TERM "$pid" 2>/dev/null || true
code=0
for _ in $(seq 150); do kill -0 "$pid" 2>/dev/null || break; sleep 0.1; done
if kill -0 "$pid" 2>/dev/null; then
    echo "error: the game did not quit within 15 s of SIGTERM" >&2
    cat "$log" >&2
    exit 1
fi
wait "$pid" || code=$?
pid=""
if [[ "$code" != 0 ]] || ! grep -q "process exit" "$log"; then
    echo "error: unclean exit (code $code)" >&2
    cat "$work/stdout.log" "$log" >&2
    exit 1
fi
echo "self-contained: the game presents frames and exits cleanly without a window system"
