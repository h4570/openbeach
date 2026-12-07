#!/usr/bin/env bash
# Smoke test of the windowed Linux OpenBeach on a virtual X server (docs/build/releases.md): never a real display.
# Starts the game on the L0 pack under Xvfb with SDL's X11 driver, waits until the main loop presents frames, asks it
# to quit with SIGTERM (SDL turns it into its quit event) and expects a clean exit with code 0.
#   tools/ci/linux_smoke.sh <unpacked release directory> [screenshot.png]
# OBL_ARCH (x86_64|arm64, also aarch64) states which architecture the archive must contain; it defaults to the host's.
# OBL_SMOKE_SCREEN sets the Xvfb screen (default 1280x1024x24). With OBL_WINDOWED=0 the game starts in borderless
# fullscreen and has to cover that screen: 1280x800 is the Steam Deck's 16:10 panel (docs/build/steam-deck.md).
# Needs Xvfb; the screenshot also needs xwd and ImageMagick's convert, and is skipped without them.
set -euo pipefail

dir="$(cd "$1" && pwd)"
shot="${2:-}"
screen="${OBL_SMOKE_SCREEN:-1280x1024x24}"
case "${OBL_ARCH:-$(uname -m)}" in
    x86_64|amd64|x64) arch=x86_64; elf_machine='X86-64' ;;
    aarch64|arm64) arch=arm64; elf_machine='AArch64' ;;
    *) echo "error: unsupported architecture '${OBL_ARCH:-$(uname -m)}' (use x86_64 or arm64)" >&2; exit 1 ;;
esac
machine=$(readelf -h "$dir/game/OpenBeach" | sed -n 's/^ *Machine: *//p')
if [[ "$machine" != *"$elf_machine"* ]]; then
    echo "error: game/OpenBeach is $machine, not $elf_machine ($arch)" >&2
    exit 1
fi
work="$(mktemp -d)"
xvfb=""
game=""
cleanup() {
    [[ -n "$game" ]] && kill -KILL "$game" 2>/dev/null || true
    [[ -n "$xvfb" ]] && kill "$xvfb" 2>/dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT

# The game writes its ini, log and saves into the game directory: a copy keeps the unpacked release untouched.
cp -R "$dir/game/l0" "$work/game"
log="$work/game/openbeach.log"

Xvfb -displayfd 3 -screen 0 "$screen" -nolisten tcp 3>"$work/display" 2>"$work/xvfb.log" &
xvfb=$!
for _ in $(seq 100); do [[ -s "$work/display" ]] && break; sleep 0.1; done
[[ -s "$work/display" ]] || { echo "error: Xvfb did not start" >&2; cat "$work/xvfb.log" >&2; exit 1; }
display=":$(cat "$work/display")"

env -u WAYLAND_DISPLAY DISPLAY="$display" SDL_VIDEO_DRIVER=x11 SDL_AUDIO_DRIVER=dummy OBL_PACK=l0 \
    XDG_RUNTIME_DIR="$work" "$dir/game/OpenBeach" --no-settings --game-dir "$work/game" >"$work/stdout.log" 2>&1 &
game=$!

# The intro movie, then the first frame of the menu: the presenter's texture is made by the first presented frame.
ready=0
for _ in $(seq 600); do
    if ! kill -0 "$game" 2>/dev/null; then break; fi
    if grep -q "RendererConstruct" "$log" 2>/dev/null && grep -q "sdl presenter: texture" "$log" 2>/dev/null; then
        ready=1
        break
    fi
    sleep 0.1
done
if [[ "$ready" != 1 ]]; then
    echo "error: the game did not reach its main loop" >&2
    cat "$work/stdout.log" "$log" >&2 || true
    exit 1
fi
sleep 3 # a few seconds of frames in the menu
if [[ -n "$shot" ]] && command -v xwd >/dev/null && command -v convert >/dev/null; then
    DISPLAY="$display" xwd -root -silent | convert xwd:- "$shot" || echo "warning: screenshot failed"
fi

kill -TERM "$game"
code=0
for _ in $(seq 150); do kill -0 "$game" 2>/dev/null || break; sleep 0.1; done
if kill -0 "$game" 2>/dev/null; then
    echo "error: the game did not quit within 15 s of SIGTERM" >&2
    cat "$log" >&2
    exit 1
fi
wait "$game" || code=$?
game=""
grep -E "sdl window|sdl presenter|platform-main|process exit" "$log"
if grep -q "OpenBeach icon was not set" "$log"; then
    echo "error: the window has no OpenBeach icon" >&2
    exit 1
fi
# Borderless fullscreen covers the Xvfb screen (config::Load reads OBL_WINDOWED): at the Steam Deck's 1280x800 the
# presenter letterboxes the 4:3 game into 16:10, which is what this asserts was set up.
if [[ "${OBL_WINDOWED:-1}" == 0 ]]; then
    client="${screen%x*}"
    if ! grep -q "borderless client ${client} at" "$log"; then
        echo "error: fullscreen did not cover ${client}" >&2
        cat "$log" >&2
        exit 1
    fi
fi
if [[ "$code" != 0 ]] || ! grep -q "platform-main: WinMain returned 0" "$log" || ! grep -q "process exit" "$log"; then
    echo "error: unclean exit (code $code)" >&2
    cat "$work/stdout.log" "$log" >&2
    exit 1
fi
# The catalog signer works: the public key of the RFC 8032 test seed (a throwaway key, never a real catalog's).
[[ -x "$dir/game/obl_catalog_sign" && -f "$dir/game/build_catalog.py" ]] || { echo "error: the release has no catalog signer" >&2; exit 1; }
printf '9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60
' > "$work/test.key"
pub="$("$dir/game/obl_catalog_sign" pubkey --key-file "$work/test.key")"
[[ "$pub" == d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a ]] || { echo "error: obl_catalog_sign gave $pub" >&2; exit 1; }
echo "smoke test passed: window, frames and a clean exit on $display"
