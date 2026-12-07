#!/usr/bin/env bash
# Builds the PortMaster zip (docs/build/portmaster.md) from an unpacked Linux arm64 release tarball of the same version:
#   tools/ci/portmaster_release.sh [openbeach-<version>-linux-arm64.tar.gz]
# Writes build/dist/openbeach.zip: the launch script, port.json, README.md and gameinfo.xml at the top, and the game, the
# converter, the gptokeyb profile and the licences in openbeach/. A real screenshot.png (640x480) and an optional cover.png are
# still needed before the port is submitted to PortMaster; they are copied in when the source tree has them.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
version="$(tr -d '[:space:]' < "$root/version.txt")"
version="${version#v}"
tarball="${1:-$root/build/dist/openbeach-$version-linux-arm64.tar.gz}"
port="$root/tools/ci/release/portmaster"
stage="$root/build/portmaster"
out="${OBL_PORTMASTER_ZIP:-$root/build/dist/openbeach.zip}"

if [[ ! -f "$tarball" ]]; then
    echo "error: no release tarball at $tarball" >&2
    echo "Build one on an arm64 host with: bash tools/ci/linux_release.sh" >&2
    exit 1
fi

rm -rf "$stage"
mkdir -p "$stage/openbeach/licenses" "$(dirname "$out")"
# The tarball's layout is game/OpenBeach and game/obl-convert; PortMaster names a binary after its architecture.
tar xzf "$tarball" -C "$stage/openbeach" --strip-components=2 --wildcards '*/game/OpenBeach' '*/game/obl-convert'
mv "$stage/openbeach/OpenBeach" "$stage/openbeach/openbeach.aarch64"
mv "$stage/openbeach/obl-convert" "$stage/openbeach/obl-convert.aarch64"
cp "$port/OpenBeach.sh" "$port/port.json" "$port/README.md" "$port/gameinfo.xml" "$stage/"
cp "$port/openbeach.gptokeyb" "$stage/openbeach/"
for image in screenshot.png screenshot.jpg cover.png cover.jpg; do
    if [[ -f "$port/$image" ]]; then cp "$port/$image" "$stage/"; fi
done
cp "$root/LICENSE" "$stage/openbeach/licenses/LICENSE.OpenBeach.txt"
cp "$root/THIRD_PARTY_NOTICES.md" "$stage/openbeach/licenses/THIRD_PARTY_NOTICES.md"

python3 - "$stage" "$out" <<'PY'
import sys, zipfile
from pathlib import Path

stage, out = Path(sys.argv[1]), Path(sys.argv[2])
files = sorted(p for p in stage.rglob("*") if p.is_file())
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for path in files:
        z.write(path, path.relative_to(stage).as_posix())
print(f"Wrote {out} ({out.stat().st_size / (1024 * 1024):.1f} MB, {len(files)} files)")
if not (stage / "screenshot.png").is_file() and not (stage / "screenshot.jpg").is_file():
    print("Note: no screenshot.png (640x480) yet; capture one on a device before submitting the port to PortMaster.")
PY
