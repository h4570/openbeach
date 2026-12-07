#!/usr/bin/env bash
# The Linux release tarball (docs/build/releases.md): builds the windowed OpenBeach and obl-convert optimized, checks
# the glibc floor, runs the L0 references on the same build, strips the binaries, lays out the release with
# tools/ci/release/stage.py, bundles the desktop libraries SDL loads at run time into game/lib (steam-deck.md) and packs it.
#   tools/ci/linux_release.sh [extra cmake -D options...]
# Writes build/dist/openbeach-<version>-linux-x86_64.tar.gz on an x86-64 host and -linux-arm64.tar.gz on an arm64 one.
# OBL_ARCH (x86_64|arm64, also aarch64) overrides the host architecture; the built binaries must match it. OBL_RELEASE_VERSION
# overrides version.txt; OBL_SIM_BUILD the build tree (build/linux-release).
# OBL_GLIBC_MAX is the newest glibc symbol version allowed (2.35: Ubuntu 22.04; Debian 12 has 2.36).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
version="${OBL_RELEASE_VERSION:-$(tr -d '[:space:]' < "$root/version.txt")}"
version="${version#v}"
build="${OBL_SIM_BUILD:-$root/build/linux-release}"
dist="${OBL_DIST_DIR:-$root/build/dist}"
glibc_max="${OBL_GLIBC_MAX:-2.35}"
case "${OBL_ARCH:-$(uname -m)}" in
    x86_64|amd64|x64) arch=x86_64; elf_machine='X86-64' ;;
    aarch64|arm64) arch=arm64; elf_machine='AArch64' ;;
    *) echo "error: unsupported architecture '${OBL_ARCH:-$(uname -m)}' (use x86_64 or arm64)" >&2; exit 1 ;;
esac
name="openbeach-$version-linux-$arch"

# RelWithDebInfo is -O2 like the Windows release build; the shipped binaries are stripped. libstdc++ and libgcc
# link statically, so the newest GLIBCXX of the build machine is not a run-time requirement. The binaries find the
# bundled libraries through $ORIGIN/lib (the RUNPATH below): SDL loads its drivers with dlopen, so the executable's
# RUNPATH has to name the bundle too.
OBL_SIM_BUILD_TYPE=RelWithDebInfo OBL_SIM_SKIP_CONVERSION=1 OBL_SIM_BUILD="$build" \
    bash "$root/tools/obl_sim_linux.sh" -DOBL_LINUX_WINDOWED=ON \
    "-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc" "$@"

# The world hashes are the behaviour contract: the optimized build must reproduce the L0 references.
l0="$build/l0-run"
rm -rf "$l0"
mkdir -p "$l0/packs/l0" "$l0/Data"
cp -R "$root/data/packs/l0/." "$l0/packs/l0/"
# The test mods, for the run files that name them in an `# @env OBL_MODS=` line (l0_bot_build_tree_mods); `broken/` holds
# fixtures for the checker, not mods.
mkdir -p "$l0/mods"
for mod in "$root"/tests/mods/*/; do
    [ "$(basename "$mod")" = broken ] || cp -R "${mod%/}" "$l0/mods/"
done
printf '[Beach Life Options]\nVersion=1\n' > "$l0/BeachLife.ini"
OBL_SOURCE_ROOT="$root" python3 "$root/tools/obl_sim_tests.py" --no-build --build-dir "$build" --game-dir "$l0" \
    --filter l0_boot l0_gameplay l0_guests l0_goal l0_builders "l0_bot_*" headless_mismatch "replay_l0_*" \
    "golden_hash_l0_*"

stage="$dist/$name"
stripped="$dist/$name-bin"
rm -rf "$stage" "$stripped" "$dist/$name.tar.gz"
mkdir -p "$stripped"
for bin in OpenBeach obl-convert obl_catalog_sign; do
    # A mislabelled archive is worse than a failed job: the ELF machine must be the architecture in the name.
    machine=$(readelf -h "$build/bin/$bin" | sed -n 's/^ *Machine: *//p')
    if [[ "$machine" != *"$elf_machine"* ]]; then
        echo "error: $bin is $machine, not $elf_machine ($arch)" >&2
        exit 1
    fi
    # Every needed glibc symbol must exist in the oldest supported glibc.
    newest=$(objdump -T "$build/bin/$bin" | grep -oE 'GLIBC_[0-9]+(\.[0-9]+)+' | sed 's/GLIBC_//' | sort -Vu | tail -1)
    if [[ "$(printf '%s\n%s\n' "$newest" "$glibc_max" | sort -V | tail -1)" != "$glibc_max" ]]; then
        echo "error: $bin needs glibc $newest, newer than $glibc_max" >&2
        exit 1
    fi
    if objdump -T "$build/bin/$bin" | grep -q GLIBCXX_; then
        echo "error: $bin links the shared libstdc++" >&2
        exit 1
    fi
    echo "$bin: glibc $newest, needs $(readelf -d "$build/bin/$bin" 2>/dev/null | grep -oE '\[[^]]+\]' | tr -d '[]' | tr '\n' ' ')"
    # --strip-all keeps .dynsym: the crash report still names the exported functions (-rdynamic).
    strip --strip-all -o "$stripped/$bin" "$build/bin/$bin"
done
python3 "$root/tools/ci/release/stage.py" --platform linux --arch "$arch" --version "$version" --out "$stage" \
    --bin "$stripped/OpenBeach" "$stripped/obl-convert" "$stripped/obl_catalog_sign"
rm -rf "$stripped"
# The X11 libraries SDL loads at run time go into game/lib: SteamOS has an immutable root file system, so a package
# install is not an option there (docs/build/steam-deck.md). A RUNPATH comes before the loader's cache, so the bundled
# copies are the ones used, and the bundle stays consistent with itself. The Wayland libraries, OpenGL/EGL and the audio
# ones stay the system's: libdecor and libEGL exchange Wayland handles with them, and the GL and audio libraries have to
# match the GPU driver and the sound server. Every Wayland session and SteamOS has them, and without OpenGL SDL draws in
# software, without a sound server the game is silent.
python3 "$root/tools/ci/release/bundle_libs.py" --lib-dir "$stage/game/lib" --arch "$arch" \
    libX11.so.6 libXext.so.6 libXcursor.so.1 libXi.so.6 libXfixes.so.3 libXrandr.so.2 libXss.so.1
for bin in OpenBeach obl-convert obl_catalog_sign; do
    # Set $ORIGIN/lib RUNPATH with patchelf (avoids CMake/Ninja swallowing $ORIGIN in linker flags).
    patchelf --set-rpath '$ORIGIN/lib' "$stage/game/$bin"
    # A binary without the RUNPATH starts only on a desktop that has every library: fail before the archive exists.
    if ! readelf -d "$stage/game/$bin" | grep -E 'Library (runpath|rpath): \[[^]]*\$ORIGIN/lib' >/dev/null; then
        echo "error: game/$bin has no \$ORIGIN/lib runpath" >&2
        exit 1
    fi
done
tar_opts=(--sort=name --owner=0 --group=0 --numeric-owner --mtime="@${SOURCE_DATE_EPOCH:-$(git -C "$root" log -1 --format=%ct)}")
tar "${tar_opts[@]}" -C "$dist" -czf "$dist/$name.tar.gz" "$name"
ls -l "$dist/$name.tar.gz"
