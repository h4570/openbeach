"""Check the per-instance presentation fields in the L0 saves."""
import json
from pathlib import Path
import sys


def upgrades(path):
    objects = json.loads(path.read_text(encoding="utf-8"))["objects"]
    kiosks = [entry for entry in objects if entry.get("type") == "kiosk" and "building" in entry]
    assert len(kiosks) == 2, kiosks
    return {entry["id"]: entry["building"]["upgrades"] for entry in kiosks if "upgrades" in entry["building"]}


logs = Path(sys.argv[1])
base, named, loaded, cleared = (upgrades(logs / f"l0_building_look_{stage}.obl.save")
                                for stage in ("base", "named", "loaded", "cleared"))
assert base == cleared == {}, (base, cleared)
assert loaded == named and len(named) == 1, (named, loaded)
assert next(iter(named.values())) == {
    "look": {"mod": "l0_building_look", "variant": "blue"},
    "name": {"mod": "l0_building_look", "text": "Blue Kiosk"},
}, named
