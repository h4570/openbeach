#!/usr/bin/env python3
"""Copies the libraries SDL loads at run time into a Linux release's game/lib (docs/build/releases.md, steam-deck.md).

    bundle_libs.py --lib-dir <game/lib> --arch x86_64|arm64 <soname>...

Each soname is resolved with ldconfig, copied under its own name, and every library it needs is copied too, except the
ones the system provides: the C library, the C++ runtime and the graphics drivers, which have to match the kernel and the
GPU. Each copy gets the RUNPATH `$ORIGIN`, so the bundled libraries find each other, and the game finds them through the
`$ORIGIN/lib` RUNPATH its binaries are linked with (tools/ci/linux_release.sh). Needs patchelf and ldconfig
(tools/ci/linux_release_packages.sh).
"""

import argparse
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

# e_machine of the two architectures the Linux releases ship.
MACHINES = {"x86_64": 62, "arm64": 183}

# The system provides these: the C library and the C++ runtime (every Linux has them, and libstdc++/libgcc are linked
# statically anyway) and the graphics drivers, which must match the kernel and the GPU.
SYSTEM_SONAMES = {
    "libc.so.6", "libm.so.6", "libdl.so.2", "libpthread.so.0", "librt.so.1", "libresolv.so.2", "libutil.so.1",
    "libanl.so.1", "libnsl.so.1", "libstdc++.so.6", "libgcc_s.so.1",
}
SYSTEM_PREFIXES = (
    "ld-linux", "libGL", "libEGL", "libGLES", "libOpenGL", "libdrm", "libgbm", "libvulkan", "libnvidia", "libcuda",
    # The Wayland stack stays the system's: libdecor and libEGL share Wayland handles with the compositor, so two copies
    # in one process would be two incompatible views of the same objects.
    "libwayland", "libxkbcommon",
)


def elf_machine(path):
    """e_machine of a 64-bit little-endian ELF file, or None for anything else."""
    try:
        with open(path, "rb") as handle:
            header = handle.read(20)
    except OSError:
        return None
    if len(header) < 20 or header[:4] != b"\x7fELF" or header[4] != 2 or header[5] != 1:
        return None
    return struct.unpack_from("<H", header, 18)[0]


def parse_ldconfig(text):
    """soname -> the paths ldconfig lists for it (one per architecture on a multilib host)."""
    entries = {}
    for line in text.splitlines():
        match = re.match(r"\s*(\S+)\s+\(([^)]*)\)\s+=>\s+(\S+)\s*$", line)
        if match:
            entries.setdefault(match.group(1), []).append(match.group(3))
    return entries


def is_system(soname):
    return soname in SYSTEM_SONAMES or soname.startswith(SYSTEM_PREFIXES)


def resolve(entries, soname, machine):
    for path in entries.get(soname, []):
        if Path(path).is_file() and elf_machine(path) == machine:
            return Path(path)
    sys.exit(f"error: no {soname} for this architecture on the build machine (ldconfig -p); "
             f"install its development package (tools/ci/linux_release_packages.sh)")


def dependencies(path):
    """The libraries ldd reports for path, as (soname, path) pairs."""
    result = subprocess.run(["ldd", str(path)], capture_output=True, text=True)
    found = []
    for line in result.stdout.splitlines():
        if "not found" in line:
            sys.exit(f"error: {path} needs {line.strip()}")
        match = re.match(r"\s*(\S+)\s+=>\s+(\S+)", line)
        if match:
            found.append((match.group(1), Path(match.group(2))))
    return found


def ldconfig_listing():
    # ldconfig lives in sbin, which a non-root PATH does not always have.
    for command in ("ldconfig", "/sbin/ldconfig", "/usr/sbin/ldconfig"):
        try:
            return subprocess.run([command, "-p"], check=True, capture_output=True, text=True).stdout
        except (OSError, subprocess.CalledProcessError):
            continue
    sys.exit("error: ldconfig not found: it lists the libraries to bundle")


def check_patchelf():
    try:
        subprocess.run(["patchelf", "--version"], check=True, capture_output=True)
    except (OSError, subprocess.CalledProcessError):
        sys.exit("error: patchelf not found (tools/ci/linux_release_packages.sh installs it)")


def bundle(sonames, lib_dir, machine, entries):
    lib_dir.mkdir(parents=True, exist_ok=True)
    copied = {}
    # A dependency's path comes from ldd, which is more precise than ldconfig for private libraries (one that sits in a
    # subdirectory has no entry of its own); a seed soname has no path yet.
    queue = [(soname, None) for soname in sonames]
    while queue:
        soname, hint = queue.pop(0)
        if soname in copied or is_system(soname):
            continue
        source = hint if hint and hint.is_file() else resolve(entries, soname, machine)
        target = lib_dir / soname
        shutil.copyfile(source, target)
        target.chmod(0o644)
        subprocess.run(["patchelf", "--set-rpath", "$ORIGIN", str(target)], check=True)
        copied[soname] = source
        queue.extend(dependencies(source))
    return copied


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--lib-dir", type=Path, required=True)
    parser.add_argument("--arch", choices=sorted(MACHINES), required=True)
    parser.add_argument("sonames", nargs="+")
    args = parser.parse_args()
    check_patchelf()
    copied = bundle(args.sonames, args.lib_dir, MACHINES[args.arch], parse_ldconfig(ldconfig_listing()))
    size = sum((args.lib_dir / soname).stat().st_size for soname in copied)
    print(f"bundled {len(copied)} libraries into {args.lib_dir} ({size / 1e6:.1f} MB)")
    for soname in sorted(copied):
        print(f"  {soname}")


if __name__ == "__main__":
    main()
