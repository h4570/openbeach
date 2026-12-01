#!/usr/bin/env python3
"""Tests for tools/make_map.py."""
from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
TOOL = REPO / "tools" / "make_map.py"
if str(REPO) not in sys.path:
    sys.path.insert(0, str(REPO))
from tools import make_map  # noqa: E402


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_tool(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run([sys.executable, str(TOOL), *args], capture_output=True, text=True, check=False)


def make_test_terrain(path: Path) -> Path:
    """128x128 indexed terrain: grass core, sand ring, shallow water, deep sea."""
    samples = bytearray(128 * 128)
    for y in range(128):
        for x in range(128):
            dx = x - 64
            dy = y - 64
            d2 = dx * dx + dy * dy
            if d2 < 100:
                samples[y * 128 + x] = 0
            elif d2 < 225:
                samples[y * 128 + x] = 1
            elif d2 < 484:
                samples[y * 128 + x] = 2
            else:
                samples[y * 128 + x] = 3
    palette = [rgb for _, rgb in make_map.TERRAIN_LEGEND]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(make_map.encode_png(128, 128, 3, 8, samples, palette))
    return path


def make_test_height(path: Path) -> Path:
    """128x128 8-bit heightmap with a single mound centered at (64, 60)."""
    samples = bytearray(128 * 128)
    for y in range(128):
        for x in range(128):
            d2 = (x - 64) * (x - 64) + (y - 60) * (y - 60)
            if d2 < 25:
                samples[y * 128 + x] = (25 - d2) * 4
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(make_map.encode_png(128, 128, 0, 8, samples))
    return path


def make_pattern_tile(path: Path, base: tuple[int, int, int], accent: tuple[int, int, int], side: int = 8) -> Path:
    buf = bytearray(side * side * 3)
    for y in range(side):
        for x in range(side):
            rgb = accent if ((x ^ y) & 1) == 0 else base
            off = (y * side + x) * 3
            buf[off : off + 3] = bytes(rgb)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(make_map.encode_png(side, side, 2, 8, buf))
    return path


class MakeMapTest(unittest.TestCase):
    def test_flat_island_with_tiles_and_radar_sprite_is_stable(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            terrain = make_test_terrain(root / "in" / "terrain.png")
            tiles = root / "in" / "tiles"
            make_pattern_tile(tiles / "grass.png", (60, 140, 50), (70, 150, 60))
            make_pattern_tile(tiles / "sand.png", (230, 205, 135), (220, 195, 125))
            out_maps = root / "mod" / "maps"
            out_sprites = root / "mod" / "sprites"

            res = run_tool(
                "--name", "flat_atoll",
                "--terrain", str(terrain),
                "--tileset", str(tiles),
                "--out", str(out_maps),
                "--radar-sprite", "flat_atoll_radar",
                "--sprites-out", str(out_sprites),
            )
            self.assertEqual(res.returncode, 0, res.stderr)

            map_dir = out_maps / "flat_atoll"
            doc = json.loads((map_dir / "map.json").read_text(encoding="utf-8"))
            self.assertEqual(doc["format"], "obl.map")
            self.assertEqual(doc["version"], 2)
            self.assertEqual(doc["size_px"], [4096, 4096])
            self.assertEqual(doc["cells"], [128, 128])
            self.assertEqual(doc["cell_px"], 32)
            self.assertEqual(doc["height_scale"], 0.0)
            self.assertNotIn("height", doc)
            self.assertEqual(doc["depth_plane_offset"], 0)
            self.assertEqual(doc["depth_slant_offset"], 16)

            # Verify PNG headers (dimensions, bit depth, color type).
            self.assertEqual(make_map.read_png_header(map_dir / "terrain.png"), (128, 128, 8, 3))
            self.assertEqual(make_map.read_png_header(map_dir / "color.png"), (4096, 4096, 8, 2))
            self.assertEqual(make_map.read_png_header(map_dir / "depth.png"), (4096, 4096, 16, 0))
            self.assertEqual(make_map.read_png_header(map_dir / "radar.png"), (128, 128, 8, 2))

            # Verify radar UI sprite was built.
            sprite_doc = json.loads((out_sprites / "flat_atoll_radar.json").read_text(encoding="utf-8"))
            self.assertEqual(sprite_doc["format"], "obl.sprite")
            self.assertEqual(sprite_doc["kind"], "ui")
            self.assertEqual(sprite_doc["animations"][0]["size"], [128, 128])

            # Pinned cross-platform SHA-256 hashes.
            expected = {
                "terrain.png": "0aa2d0ca4bb6051a3fffec074ea94121d25f6d97a84a8a8b29d163c8b6d27bc5",
                "color.png": "373169a36e78649982ce065769c08cba8985afed15dcaf1c8f332fafbc953edb",
                "depth.png": "d59cc2e4b62de55db1e6d098016b7aa1b31420ebfba5255db9a49e243b4fbaeb",
                "radar.png": "a14b96485d6ce02869d4ddcf68f66decfdc385d0029cb9617130e771a554e86a",
                "map.json": "02ce21d9fbcbce6eee0c47c0a99577bf1cbe482085ec6843123e813ac543f80b",
            }
            for fname, digest in expected.items():
                self.assertEqual(sha256_file(map_dir / fname), digest, fname)

    def test_hilly_island_depth_and_height_projection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            terrain = make_test_terrain(root / "in" / "terrain.png")
            height = make_test_height(root / "in" / "height.png")
            out_maps = root / "maps"

            res = run_tool(
                "--name", "hilly_atoll",
                "--terrain", str(terrain),
                "--height", str(height),
                "--height-scale", "0.5",
                "--out", str(out_maps),
            )
            self.assertEqual(res.returncode, 0, res.stderr)

            map_dir = out_maps / "hilly_atoll"
            doc = json.loads((map_dir / "map.json").read_text(encoding="utf-8"))
            self.assertEqual(doc["height"], "height.png")
            self.assertEqual(doc["height_scale"], 0.5)
            self.assertEqual(make_map.read_png_header(map_dir / "height.png"), (128, 128, 8, 0))

            # Verify depth increases monotonically on flat sea rows and hill lifts depth above flat row depth.
            from PIL import Image

            with Image.open(map_dir / "depth.png") as d_im:
                sea_top = d_im.getpixel((10, 100))
                sea_bot = d_im.getpixel((10, 3000))
                hill_depth = d_im.getpixel((2048, 1900))
            self.assertLess(sea_top, sea_bot)
            flat_row_depth = make_map.row_depth_u16(1900, 0, 16, 0)
            self.assertGreater(hill_depth, flat_row_depth)

            # Re-run into a second directory and verify byte-for-byte identity.
            out_maps_2 = root / "maps2"
            res2 = run_tool(
                "--name", "hilly_atoll",
                "--terrain", str(terrain),
                "--height", str(height),
                "--height-scale", "0.5",
                "--out", str(out_maps_2),
            )
            self.assertEqual(res2.returncode, 0, res2.stderr)
            for fname in ("terrain.png", "height.png", "color.png", "depth.png", "radar.png", "map.json"):
                self.assertEqual((map_dir / fname).read_bytes(), (out_maps_2 / "hilly_atoll" / fname).read_bytes(), fname)

    def test_pack_recipe_tileset(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            terrain = make_test_terrain(root / "in" / "terrain.png")
            pack = root / "pack"
            make_pattern_tile(pack / "images" / "source_patch.png", (40, 160, 70), (90, 200, 110), side=16)
            recipes = root / "recipes"
            recipes.mkdir(parents=True, exist_ok=True)
            (recipes / "tile_grass.json").write_text(
                json.dumps(
                    {
                        "format": "obl.asset_recipe",
                        "version": 1,
                        "source": "images/source_patch.png",
                        "output": "tiles/grass.png",
                        "operations": [
                            {"op": "crop", "x": 0, "y": 0, "width": 12, "height": 12},
                            {"op": "mirror", "axis": "horizontal"},
                            {"op": "scale", "width": 16, "height": 16, "filter": "bilinear"},
                            {"op": "blur", "radius": 1, "passes": 1},
                            {"op": "pad", "width": 16, "height": 16, "mode": "mirror"},
                        ],
                    }
                ),
                encoding="utf-8",
            )
            out_maps = root / "maps"
            res = run_tool(
                "--name", "recipe_atoll",
                "--terrain", str(terrain),
                "--pack", str(pack),
                "--recipes", str(recipes),
                "--out", str(out_maps),
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            self.assertEqual(make_map.read_png_header(out_maps / "recipe_atoll" / "color.png"), (4096, 4096, 8, 2))

            # Missing --pack must fail clearly when recipes are used.
            res_no_pack = run_tool(
                "--name", "recipe_atoll",
                "--terrain", str(terrain),
                "--recipes", str(recipes),
                "--out", str(root / "maps_fail"),
            )
            self.assertNotEqual(res_no_pack.returncode, 0)
            self.assertIn("--pack", res_no_pack.stderr)

    def test_l0_island_mod_reproduces_committed_outputs(self) -> None:
        mod_root = REPO / "tests" / "mods" / "l0_island"
        spec_path = mod_root / "island_src" / "map_spec.json"
        committed_map = mod_root / "maps" / "l0_island_atoll"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            out_maps = root / "maps"
            out_sprites = root / "sprites"
            res = run_tool(
                "--spec", str(spec_path),
                "--out", str(out_maps),
                "--sprites-out", str(out_sprites),
            )
            self.assertEqual(res.returncode, 0, res.stderr)
            gen_map = out_maps / "l0_island_atoll"
            for fname in ("terrain.png", "height.png", "color.png", "depth.png", "radar.png", "map.json"):
                self.assertEqual((gen_map / fname).read_bytes(), (committed_map / fname).read_bytes(), fname)

    def test_validation_rejects_bad_inputs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            terrain = make_test_terrain(root / "terrain.png")
            out_maps = root / "maps"

            # Uppercase map id is refused (map_pack.cpp requires lowercase a-z0-9_).
            bad_id = run_tool("--name", "BadName", "--terrain", str(terrain), "--out", str(out_maps))
            self.assertNotEqual(bad_id.returncode, 0)

            # Reversed event_area bounds are refused.
            bad_area = run_tool(
                "--name", "ok_name", "--terrain", str(terrain), "--out", str(out_maps),
                "--event-area", "100", "100", "50", "200",
            )
            self.assertNotEqual(bad_area.returncode, 0)

            # Wrong terrain dimensions are refused.
            small = root / "small.png"
            small.write_bytes(make_map.encode_png(16, 16, 0, 8, bytes(16 * 16)))
            bad_size = run_tool("--name", "ok_name", "--terrain", str(small), "--out", str(out_maps))
            self.assertNotEqual(bad_size.returncode, 0)


if __name__ == "__main__":
    unittest.main()
