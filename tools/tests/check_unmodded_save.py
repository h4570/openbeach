"""Assert that a saved game has an empty world mod list."""
import json
from pathlib import Path
import sys


def main() -> None:
    save = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    mods = save["header"].get("mods", [])
    if mods != []:
        raise SystemExit(f"expected an unmodded save, found header.mods={mods!r}")
    print("save header: no world mods")


if __name__ == "__main__":
    main()
