#!/usr/bin/env bash
# Runs the smoke tests of an unpacked Linux release inside clean distribution containers (docs/build/releases.md):
# - Debian 12 and Ubuntu 24.04 get only Xvfb and binutils (the ELF-machine check), not the desktop libraries the release
#   carries in game/lib: the Xvfb smoke test then proves the bundle.
# - archlinux (the SteamOS base) installs nothing at all and runs the self-contained check
#   (tools/ci/linux_smoke_selfcontained.sh), which needs no window system.
#   tools/ci/linux_smoke_distros.sh <unpacked release directory> [image...]
#   (default: debian:12 ubuntu:24.04 archlinux:latest)
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
dir="$(cd "$1" && pwd)"
shift
images=("$@")
[[ ${#images[@]} -gt 0 ]] || images=(debian:12 ubuntu:24.04 archlinux:latest)

for image in "${images[@]}"; do
    case "$image" in
        arch*)
            echo "== $image: no packages, the self-contained check"
            docker run --rm -v "$dir:/release:ro" -v "$root/tools/ci:/ci:ro" "$image" \
                bash /ci/linux_smoke_selfcontained.sh /release
            ;;
        *)
            echo "== $image: Xvfb and binutils only"
            docker run --rm -v "$dir:/release:ro" -v "$root/tools/ci:/ci:ro" -e DEBIAN_FRONTEND=noninteractive "$image" bash -c "
                set -euo pipefail
                apt-get -o Acquire::Retries=3 update -q >/dev/null
                apt-get install -y -q --no-install-recommends xvfb binutils >/dev/null
                echo \"glibc \$(ldd --version | head -1 | grep -oE '[0-9.]+\$')\"
                bash /ci/linux_smoke.sh /release"
            ;;
    esac
done
