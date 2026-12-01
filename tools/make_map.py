#!/usr/bin/env python3
"""Render OpenBeach island map assets (obl.map v2) from terrain, height and tilesets.

Generates deterministic, byte-identical outputs on Windows and Linux:
  - terrain.png  128 x 128 indexed PNG (canonical 7-color terrain legend)
  - height.png   optional 8-bit gray PNG (written when --height is supplied)
  - color.png    4096 x 4096 RGB8 PNG (pre-rendered island)
  - depth.png    4096 x 4096 16-bit big-endian gray PNG (occlusion depth)
  - radar.png    downsampled RGB8 PNG (optional UI sprite via make_sprite.py)
  - map.json     validated against data/schemas/map.schema.json

Examples:
    # Flat island with mod tile PNGs and a UI radar sprite:
    python tools/make_map.py --name my_atoll --terrain art/terrain.png \
        --tileset art/tiles --out mods/my_mod/maps \
        --radar-sprite my_atoll_radar --sprites-out mods/my_mod/sprites

    # Hilly island using asset recipes against a converted base pack:
    python tools/make_map.py --name my_cove --terrain art/terrain.png \
        --height art/height.png --height-scale 0.5 \
        --pack packs/base --recipes mods/my_mod/recipes \
        --out mods/my_mod/maps
"""
from __future__ import annotations

import argparse
import json
import math
import re
import struct
import sys
import zlib
from pathlib import Path
from typing import Sequence

from PIL import Image

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_SCHEMA = REPO_ROOT / "data" / "schemas" / "map.schema.json"

MAP_SIDE = 4096
GRID_SIDE = 128
CELL_PX = 32
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"
PNG_COMPRESSION_LEVEL = 9
MAX_RECIPE_SIDE = 4096
MAX_RECIPE_OPS = 32

MAP_ID_RE = re.compile(r"^[a-z0-9_]+$")
PATH_PART_RE = re.compile(r"^[A-Za-z0-9_./-]+$")

# Canonical terrain legend matching importer/src/writers/map_convert.cpp and src/formats/map_pack.h.
TERRAIN_LEGEND: tuple[tuple[str, tuple[int, int, int]], ...] = (
    ("grass", (65, 130, 55)),
    ("sand", (235, 210, 140)),
    ("shallow_water", (65, 175, 205)),
    ("deep_sea", (20, 60, 145)),
    ("shoreline", (210, 190, 130)),
    ("rock", (90, 90, 90)),
    ("path", (200, 40, 200)),
)
TERRAIN_NAMES: tuple[str, ...] = tuple(name for name, _ in TERRAIN_LEGEND)
TERRAIN_INDEX_BY_NAME: dict[str, int] = {name: idx for idx, (name, _) in enumerate(TERRAIN_LEGEND)}
TERRAIN_INDEX_BY_RGB: dict[tuple[int, int, int], int] = {rgb: idx for idx, (_, rgb) in enumerate(TERRAIN_LEGEND)}


class MapBuildError(ValueError):
    """Raised when map inputs, tilesets, recipes, or schema checks fail."""


def clamp_int(value: int, low: int, high: int) -> int:
    if value < low:
        return low
    if value > high:
        return high
    return value


def trunc_div(numerator: int, denominator: int) -> int:
    """Integer division truncating toward zero (matches C++ signed division)."""
    if numerator >= 0:
        return numerator // denominator
    return -((-numerator) // denominator)


def validate_map_id(value: str) -> str:
    if not value or not MAP_ID_RE.match(value):
        raise MapBuildError(
            f"invalid map id {value!r}: expected lowercase letters, digits and '_' only (^[a-z0-9_]+$)"
        )
    return value


def validate_relative_path(value: str, label: str) -> str:
    if not isinstance(value, str) or not value or value.startswith("/") or "\\" in value:
        raise MapBuildError(f"{label}: expected a relative forward-slash path, got {value!r}")
    parts = value.split("/")
    if any(part in ("", ".", "..") for part in parts) or not PATH_PART_RE.match(value):
        raise MapBuildError(f"{label}: invalid path {value!r}")
    return value


def _png_chunk(kind: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(kind + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", crc)


def encode_png(
    width: int,
    height: int,
    color_type: int,
    bit_depth: int,
    raw_pixels: bytes | bytearray | memoryview,
    palette: Sequence[tuple[int, int, int]] | None = None,
) -> bytes:
    """Deterministic PNG encoder: IHDR, optional PLTE, single IDAT (filter 0, zlib level 9), IEND."""
    if width < 1 or height < 1:
        raise MapBuildError(f"invalid PNG dimensions {width}x{height}")
    bytes_per_pixel = {
        (0, 8): 1,
        (0, 16): 2,
        (2, 8): 3,
        (3, 8): 1,
    }.get((color_type, bit_depth))
    if bytes_per_pixel is None:
        raise MapBuildError(f"unsupported PNG format: color_type={color_type}, bit_depth={bit_depth}")
    stride = width * bytes_per_pixel
    expected_len = stride * height
    if len(raw_pixels) != expected_len:
        raise MapBuildError(f"PNG pixel buffer size {len(raw_pixels)} != expected {expected_len}")

    view = memoryview(raw_pixels)
    scanlines = bytearray(height * (stride + 1))
    out_stride = stride + 1
    for y in range(height):
        dst_off = y * out_stride
        scanlines[dst_off] = 0  # Filter type 0 (None)
        src_off = y * stride
        scanlines[dst_off + 1 : dst_off + out_stride] = view[src_off : src_off + stride]

    ihdr = struct.pack(">IIBBBBB", width, height, bit_depth, color_type, 0, 0, 0)
    chunks = [PNG_SIGNATURE, _png_chunk(b"IHDR", ihdr)]
    if color_type == 3:
        if not palette:
            raise MapBuildError("indexed PNG requires a palette")
        plte = bytearray()
        for r, g, b in palette:
            plte.extend((r & 0xFF, g & 0xFF, b & 0xFF))
        chunks.append(_png_chunk(b"PLTE", bytes(plte)))
    compressed = zlib.compress(bytes(scanlines), PNG_COMPRESSION_LEVEL)
    chunks.append(_png_chunk(b"IDAT", compressed))
    chunks.append(_png_chunk(b"IEND", b""))
    return b"".join(chunks)


def read_png_header(path: Path) -> tuple[int, int, int, int]:
    """Return (width, height, bit_depth, color_type) from a PNG IHDR chunk."""
    data = path.read_bytes()
    if len(data) < 33 or not data.startswith(PNG_SIGNATURE) or data[12:16] != b"IHDR":
        raise MapBuildError(f"not a valid PNG: {path}")
    width, height, bit_depth, color_type = struct.unpack_from(">IIBB", data, 16)
    return width, height, bit_depth, color_type


def write_json(path: Path, doc: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(json.dumps(doc, indent=2) + "\n")


# ---------------------------------------------------------------------------
# Deterministic asset recipe execution (matches src/formats/asset_recipe.cpp)
# ---------------------------------------------------------------------------


def _rgba_load(path: Path) -> tuple[int, int, bytearray]:
    if not path.is_file():
        raise MapBuildError(f"image file not found: {path}")
    try:
        with Image.open(path) as im:
            rgba = im.convert("RGBA")
            w, h = rgba.size
            return w, h, bytearray(rgba.tobytes())
    except OSError as exc:
        raise MapBuildError(f"cannot read image {path}: {exc}") from exc


def _recipe_crop(w: int, h: int, pixels: bytearray, op: dict) -> tuple[int, int, bytearray]:
    x = int(op["x"])
    y = int(op["y"])
    cw = int(op["width"])
    ch = int(op["height"])
    if x < 0 or y < 0 or cw < 1 or ch < 1 or x > w - cw or y > h - ch:
        raise MapBuildError(f"crop ({x}, {y}, {cw}x{ch}) exceeds image bounds ({w}x{h})")
    out = bytearray(cw * ch * 4)
    row_bytes = cw * 4
    for row in range(ch):
        src_off = ((y + row) * w + x) * 4
        dst_off = row * row_bytes
        out[dst_off : dst_off + row_bytes] = pixels[src_off : src_off + row_bytes]
    return cw, ch, out


def _recipe_mirror(w: int, h: int, pixels: bytearray, op: dict) -> tuple[int, int, bytearray]:
    axis = op["axis"]
    out = bytearray(len(pixels))
    if axis == "horizontal":
        for y in range(h):
            row_base = y * w * 4
            for x in range(w):
                src_off = row_base + (w - 1 - x) * 4
                dst_off = row_base + x * 4
                out[dst_off : dst_off + 4] = pixels[src_off : src_off + 4]
        return w, h, out
    if axis == "vertical":
        row_bytes = w * 4
        for y in range(h):
            src_off = (h - 1 - y) * row_bytes
            dst_off = y * row_bytes
            out[dst_off : dst_off + row_bytes] = pixels[src_off : src_off + row_bytes]
        return w, h, out
    raise MapBuildError(f"unsupported mirror axis: {axis!r}")


def _recipe_scale(w: int, h: int, pixels: bytearray, op: dict) -> tuple[int, int, bytearray]:
    dw = int(op["width"])
    dh = int(op["height"])
    if not (1 <= dw <= MAX_RECIPE_SIDE and 1 <= dh <= MAX_RECIPE_SIDE):
        raise MapBuildError(f"scale dimensions {dw}x{dh} out of range 1..{MAX_RECIPE_SIDE}")
    mode = op.get("filter", "bilinear")
    out = bytearray(dw * dh * 4)
    if mode == "nearest":
        for y in range(dh):
            sy = (y * h) // dh
            src_row = sy * w * 4
            dst_row = y * dw * 4
            for x in range(dw):
                sx = (x * w) // dw
                s = src_row + sx * 4
                d = dst_row + x * 4
                out[d : d + 4] = pixels[s : s + 4]
        return dw, dh, out
    if mode != "bilinear":
        raise MapBuildError(f"unsupported scale filter: {mode!r}")

    # 16.16 fixed-point bilinear resampling with pixel-center alignment (matches asset_recipe.cpp).
    shift = 16
    one = 1 << shift
    half = 1 << (shift - 1)
    max_fx = (w - 1) * one
    max_fy = (h - 1) * one

    x0s = [0] * dw
    x1s = [0] * dw
    wxs = [0] * dw
    for x in range(dw):
        fx = trunc_div((2 * x + 1) * w * half, dw) - half
        fx = clamp_int(fx, 0, max_fx)
        x0 = fx >> shift
        x0s[x] = x0
        x1s[x] = min(x0 + 1, w - 1)
        wxs[x] = fx & (one - 1)

    round_bias = 1 << 31
    for y in range(dh):
        fy = trunc_div((2 * y + 1) * h * half, dh) - half
        fy = clamp_int(fy, 0, max_fy)
        y0 = fy >> shift
        y1 = min(y0 + 1, h - 1)
        wy = fy & (one - 1)
        inv_wy = one - wy
        row0 = y0 * w
        row1 = y1 * w
        dst_row = y * dw * 4
        for x in range(dw):
            x0 = x0s[x]
            x1 = x1s[x]
            wx = wxs[x]
            inv_wx = one - wx
            o00 = (row0 + x0) * 4
            o10 = (row0 + x1) * 4
            o01 = (row1 + x0) * 4
            o11 = (row1 + x1) * 4
            dst_off = dst_row + x * 4
            for c in range(4):
                top = pixels[o00 + c] * inv_wx + pixels[o10 + c] * wx
                bot = pixels[o01 + c] * inv_wx + pixels[o11 + c] * wx
                val = top * inv_wy + bot * wy
                out[dst_off + c] = (val + round_bias) >> 32
    return dw, dh, out


def _recipe_blur(w: int, h: int, pixels: bytearray, op: dict) -> tuple[int, int, bytearray]:
    radius = int(op["radius"])
    passes = int(op.get("passes", 1))
    if not (1 <= radius <= 64) or not (1 <= passes <= 5):
        raise MapBuildError(f"blur radius={radius}, passes={passes} out of range")
    window = 2 * radius + 1
    cur = bytearray(pixels)
    tmp = bytearray(len(pixels))

    for _ in range(passes):
        # Horizontal pass.
        for y in range(h):
            row_base = y * w * 4
            sums = [0, 0, 0, 0]
            for dx in range(-radius, radius + 1):
                sx = clamp_int(dx, 0, w - 1)
                off = row_base + sx * 4
                for c in range(4):
                    sums[c] += cur[off + c]
            for x in range(w):
                dst_off = row_base + x * 4
                for c in range(4):
                    tmp[dst_off + c] = (sums[c] + radius) // window
                rem_off = row_base + clamp_int(x - radius, 0, w - 1) * 4
                add_off = row_base + clamp_int(x + radius + 1, 0, w - 1) * 4
                for c in range(4):
                    sums[c] = sums[c] - cur[rem_off + c] + cur[add_off + c]
        # Vertical pass.
        for x in range(w):
            sums = [0, 0, 0, 0]
            for dy in range(-radius, radius + 1):
                sy = clamp_int(dy, 0, h - 1)
                off = (sy * w + x) * 4
                for c in range(4):
                    sums[c] += tmp[off + c]
            for y in range(h):
                dst_off = (y * w + x) * 4
                for c in range(4):
                    cur[dst_off + c] = (sums[c] + radius) // window
                rem_off = (clamp_int(y - radius, 0, h - 1) * w + x) * 4
                add_off = (clamp_int(y + radius + 1, 0, h - 1) * w + x) * 4
                for c in range(4):
                    sums[c] = sums[c] - tmp[rem_off + c] + tmp[add_off + c]
    return w, h, cur


def _reflect_index(i: int, size: int) -> int:
    if size <= 1:
        return 0
    period = 2 * size
    m = i % period
    return m if m < size else (period - 1 - m)


def _recipe_pad(w: int, h: int, pixels: bytearray, op: dict) -> tuple[int, int, bytearray]:
    dw = int(op["width"])
    dh = int(op["height"])
    if not (1 <= dw <= MAX_RECIPE_SIDE and 1 <= dh <= MAX_RECIPE_SIDE):
        raise MapBuildError(f"pad dimensions {dw}x{dh} out of range 1..{MAX_RECIPE_SIDE}")
    mode = op.get("mode", "color")
    color = tuple(int(v) for v in op.get("color", [0, 0, 0, 255]))
    if len(color) != 4 or any(not (0 <= v <= 255) for v in color):
        raise MapBuildError(f"pad color must be 4 bytes in 0..255, got {color!r}")
    color_bytes = bytes(color)

    diff_x = dw - w
    diff_y = dh - h
    off_x = int(op["x"]) if "x" in op else (diff_x // 2)
    off_y = int(op["y"]) if "y" in op else (diff_y // 2)

    out = bytearray(dw * dh * 4)
    for y in range(dh):
        sy = y - off_y
        dst_row = y * dw * 4
        for x in range(dw):
            sx = x - off_x
            dst_off = dst_row + x * 4
            if 0 <= sx < w and 0 <= sy < h:
                src_off = (sy * w + sx) * 4
                out[dst_off : dst_off + 4] = pixels[src_off : src_off + 4]
            elif mode == "color":
                out[dst_off : dst_off + 4] = color_bytes
            elif mode == "edge":
                cx = clamp_int(sx, 0, w - 1)
                cy = clamp_int(sy, 0, h - 1)
                src_off = (cy * w + cx) * 4
                out[dst_off : dst_off + 4] = pixels[src_off : src_off + 4]
            elif mode == "mirror":
                rx = _reflect_index(sx, w)
                ry = _reflect_index(sy, h)
                src_off = (ry * w + rx) * 4
                out[dst_off : dst_off + 4] = pixels[src_off : src_off + 4]
            else:
                raise MapBuildError(f"unsupported pad mode: {mode!r}")
    return dw, dh, out


def run_asset_recipe(recipe_path: Path, pack_dir: Path | None) -> tuple[int, int, bytes]:
    """Execute an obl.asset_recipe v1 JSON against pack_dir and return (width, height, rgb_bytes)."""
    try:
        doc = json.loads(recipe_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise MapBuildError(f"cannot read recipe {recipe_path}: {exc}") from exc
    if not isinstance(doc, dict) or doc.get("format") != "obl.asset_recipe" or doc.get("version") != 1:
        raise MapBuildError(f"{recipe_path}: expected obl.asset_recipe version 1")
    if pack_dir is None:
        raise MapBuildError(f"{recipe_path}: --pack is required to evaluate asset recipes")

    source_rel = validate_relative_path(doc.get("source", ""), f"{recipe_path} source")
    source_path = (pack_dir / source_rel).resolve()
    pack_root = pack_dir.resolve()
    if not source_path.is_relative_to(pack_root):
        raise MapBuildError(f"{recipe_path}: source {source_rel!r} escapes pack directory")
    if not source_path.is_file():
        raise MapBuildError(f"{recipe_path}: pack source not found: {source_path}")

    ops = doc.get("operations")
    if not isinstance(ops, list) or len(ops) > MAX_RECIPE_OPS:
        raise MapBuildError(f"{recipe_path}: operations must be a list of 0..{MAX_RECIPE_OPS} items")

    w, h, pixels = _rgba_load(source_path)
    for idx, op in enumerate(ops):
        if not isinstance(op, dict) or "op" not in op:
            raise MapBuildError(f"{recipe_path}: operation #{idx} missing 'op'")
        kind = op["op"]
        if kind == "crop":
            w, h, pixels = _recipe_crop(w, h, pixels, op)
        elif kind == "mirror":
            w, h, pixels = _recipe_mirror(w, h, pixels, op)
        elif kind == "scale":
            w, h, pixels = _recipe_scale(w, h, pixels, op)
        elif kind == "blur":
            w, h, pixels = _recipe_blur(w, h, pixels, op)
        elif kind == "pad":
            w, h, pixels = _recipe_pad(w, h, pixels, op)
        else:
            raise MapBuildError(f"{recipe_path}: unsupported recipe operation {kind!r}")

    rgb = bytearray(w * h * 3)
    for i in range(w * h):
        rgb[i * 3 : i * 3 + 3] = pixels[i * 4 : i * 4 + 3]
    return w, h, bytes(rgb)


def load_sprite_tile(sprite_json: Path) -> tuple[int, int, bytes]:
    """Decode frame 0 of animation 0 from an indexed obl.sprite v1 document."""
    try:
        doc = json.loads(sprite_json.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise MapBuildError(f"cannot read sprite {sprite_json}: {exc}") from exc
    if not isinstance(doc, dict) or doc.get("format") != "obl.sprite" or doc.get("version") != 1:
        raise MapBuildError(f"{sprite_json}: expected obl.sprite version 1")
    anims = doc.get("animations")
    if not isinstance(anims, list) or not anims:
        raise MapBuildError(f"{sprite_json}: sprite has no animations")
    anim = anims[0]
    fw, fh = int(anim["size"][0]), int(anim["size"][1])
    pal_path = sprite_json.parent / doc["palettes"]
    sheet_path = sprite_json.parent / anim["sheets"][0]
    with Image.open(pal_path) as pal_im, Image.open(sheet_path) as sheet_im:
        pal_rgb = pal_im.convert("RGB")
        pal_bytes = pal_rgb.tobytes()
        pal_count = pal_rgb.size[0]
        sheet_la = sheet_im.convert("LA")
        sw, sh = sheet_la.size
        if fw > sw or fh > sh:
            raise MapBuildError(f"{sprite_json}: frame size {fw}x{fh} exceeds sheet {sw}x{sh}")
        sheet_bytes = sheet_la.tobytes()
        rgb = bytearray(fw * fh * 3)
        for y in range(fh):
            for x in range(fw):
                idx = sheet_bytes[(y * sw + x) * 2]
                if idx >= pal_count:
                    idx = 0
                dst = (y * fw + x) * 3
                rgb[dst : dst + 3] = pal_bytes[idx * 3 : idx * 3 + 3]
        return fw, fh, bytes(rgb)


def load_tile_source(path: Path, pack_dir: Path | None) -> tuple[int, int, bytes]:
    """Load a terrain tile from a PNG, an obl.asset_recipe JSON, or an obl.sprite JSON."""
    if not path.is_file():
        raise MapBuildError(f"tile file not found: {path}")
    if path.suffix.lower() == ".json":
        try:
            doc = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise MapBuildError(f"cannot read tile JSON {path}: {exc}") from exc
        fmt = doc.get("format") if isinstance(doc, dict) else None
        if fmt == "obl.asset_recipe":
            return run_asset_recipe(path, pack_dir)
        if fmt == "obl.sprite":
            return load_sprite_tile(path)
        raise MapBuildError(f"{path}: unsupported tile JSON format {fmt!r}")
    try:
        with Image.open(path) as im:
            rgb_im = im.convert("RGB")
            w, h = rgb_im.size
            if w < 1 or h < 1:
                raise MapBuildError(f"{path}: tile dimensions must be positive")
            return w, h, rgb_im.tobytes()
    except OSError as exc:
        raise MapBuildError(f"cannot read tile image {path}: {exc}") from exc


def resolve_tileset(
    *,
    tileset_dir: Path | None,
    recipes_dir: Path | None,
    tile_overrides: dict[str, Path],
    pack_dir: Path | None,
) -> list[tuple[int, int, bytes]]:
    """Resolve one (width, height, rgb_bytes) tile for each of the 7 canonical terrain types."""
    sources: dict[str, Path] = {}

    if recipes_dir is not None:
        if not recipes_dir.is_dir():
            raise MapBuildError(f"recipes directory not found: {recipes_dir}")
        for recipe_path in sorted(recipes_dir.glob("*.json")):
            try:
                doc = json.loads(recipe_path.read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError):
                continue
            if not isinstance(doc, dict) or doc.get("format") != "obl.asset_recipe":
                continue
            output_name = Path(str(doc.get("output", ""))).stem
            candidates = [output_name]
            if output_name.startswith("tile_"):
                candidates.append(output_name[5:])
            if output_name.endswith("_tile"):
                candidates.append(output_name[:-5])
            for candidate in candidates:
                if candidate in TERRAIN_INDEX_BY_NAME:
                    sources[candidate] = recipe_path
                    break

    if tileset_dir is not None:
        if not tileset_dir.is_dir():
            raise MapBuildError(f"tileset directory not found: {tileset_dir}")
        for name in TERRAIN_NAMES:
            for ext in (".png", ".json"):
                candidate = tileset_dir / f"{name}{ext}"
                if candidate.is_file():
                    sources[name] = candidate
                    break

    for name, path in sorted(tile_overrides.items()):
        if name not in TERRAIN_INDEX_BY_NAME:
            raise MapBuildError(
                f"invalid terrain type {name!r}: expected one of {', '.join(TERRAIN_NAMES)}"
            )
        sources[name] = path

    tiles: list[tuple[int, int, bytes]] = []
    for name, default_rgb in TERRAIN_LEGEND:
        if name in sources:
            tiles.append(load_tile_source(sources[name], pack_dir))
        else:
            tiles.append((1, 1, bytes(default_rgb)))
    return tiles


# ---------------------------------------------------------------------------
# Terrain & height loading
# ---------------------------------------------------------------------------


def load_terrain_grid(path: Path) -> bytes:
    """Load a 128x128 terrain PNG (indexed P, 8-bit gray L, or canonical-legend RGB/RGBA)."""
    if not path.is_file():
        raise MapBuildError(f"terrain file not found: {path}")
    try:
        with Image.open(path) as im:
            if im.size != (GRID_SIDE, GRID_SIDE):
                raise MapBuildError(
                    f"terrain {path} is {im.size[0]}x{im.size[1]}, expected {GRID_SIDE}x{GRID_SIDE}"
                )
            if im.mode in ("P", "L"):
                samples = im.tobytes()
                max_idx = len(TERRAIN_LEGEND) - 1
                bad = [b for b in samples if b > max_idx]
                if bad:
                    raise MapBuildError(
                        f"terrain {path} contains index {bad[0]} outside 0..{max_idx}"
                    )
                return samples
            rgb_im = im.convert("RGB")
            raw = rgb_im.tobytes()
            out = bytearray(GRID_SIDE * GRID_SIDE)
            for i in range(GRID_SIDE * GRID_SIDE):
                rgb = (raw[i * 3], raw[i * 3 + 1], raw[i * 3 + 2])
                idx = TERRAIN_INDEX_BY_RGB.get(rgb)
                if idx is None:
                    legend_str = ", ".join(f"{n}={c}" for n, c in TERRAIN_LEGEND)
                    raise MapBuildError(
                        f"terrain {path} pixel ({i % GRID_SIDE}, {i // GRID_SIDE}) has unmapped RGB {rgb}; "
                        f"use indexed P/L (0..{len(TERRAIN_LEGEND) - 1}) or legend RGB ({legend_str})"
                    )
                out[i] = idx
            return bytes(out)
    except OSError as exc:
        raise MapBuildError(f"cannot read terrain {path}: {exc}") from exc


def load_height_grid(path: Path) -> tuple[int, int, bytes]:
    """Load an 8-bit height PNG. Indexed/L images keep raw sample bytes; RGB uses integer luma."""
    if not path.is_file():
        raise MapBuildError(f"height file not found: {path}")
    try:
        with Image.open(path) as im:
            w, h = im.size
            if not (1 <= w <= MAP_SIDE and 1 <= h <= MAP_SIDE):
                raise MapBuildError(f"height {path} size {w}x{h} out of range 1..{MAP_SIDE}")
            if im.mode in ("P", "L"):
                return w, h, im.tobytes()
            rgb_raw = im.convert("RGB").tobytes()
            samples = bytearray(w * h)
            for i in range(w * h):
                r = rgb_raw[i * 3]
                g = rgb_raw[i * 3 + 1]
                b = rgb_raw[i * 3 + 2]
                samples[i] = (77 * r + 150 * g + 29 * b + 128) >> 8
            return w, h, bytes(samples)
    except OSError as exc:
        raise MapBuildError(f"cannot read height {path}: {exc}") from exc


# ---------------------------------------------------------------------------
# Color, depth and radar rendering (deterministic integer math)
# ---------------------------------------------------------------------------


def row_depth_u16(map_y: int, plane_offset: int, slant_offset: int, terrain_lift: int) -> int:
    """Match obl::map_math::Depth / obl::map_effects::RowDepth in integer arithmetic."""
    lifted = map_y + terrain_lift
    slanted = trunc_div(lifted * slant_offset, 4096)
    return clamp_int(slanted + plane_offset + (lifted << 4), 0, 65535)


def _prepare_tile_rows(tile: tuple[int, int, bytes]) -> tuple[int, int, list[bytes]]:
    """Pre-tile each row of a tile to cover 32 pixels at every x-offset (0..tw-1)."""
    tw, th, rgb = tile
    # Build one repeated row of length >= tw + CELL_PX pixels so any 32-px slice is O(1).
    reps = (tw + CELL_PX + tw - 1) // tw
    rows: list[bytes] = []
    row_len = tw * 3
    for y in range(th):
        row = rgb[y * row_len : (y + 1) * row_len]
        rows.append(row * reps)
    return tw, th, rows


def _render_flat_color(terrain: bytes, tiles: Sequence[tuple[int, int, bytes]]) -> bytearray:
    prepared = [_prepare_tile_rows(t) for t in tiles]
    color = bytearray(MAP_SIDE * MAP_SIDE * 3)
    map_stride = MAP_SIDE * 3
    cell_stride = CELL_PX * 3

    for cy in range(GRID_SIDE):
        py_base = cy * CELL_PX
        grid_row = cy * GRID_SIDE
        for cx in range(GRID_SIDE):
            t_idx = terrain[grid_row + cx]
            tw, th, rows = prepared[t_idx]
            px_base = cx * CELL_PX
            x_off = (px_base % tw) * 3
            x_end = x_off + cell_stride
            dst_base = py_base * map_stride + px_base * 3
            for dy in range(CELL_PX):
                row_data = rows[(py_base + dy) % th]
                dst = dst_base + dy * map_stride
                color[dst : dst + cell_stride] = row_data[x_off:x_end]
    return color


def _render_flat_depth_bytes(plane_offset: int, slant_offset: int) -> bytearray:
    depth = bytearray(MAP_SIDE * MAP_SIDE * 2)
    row_stride = MAP_SIDE * 2
    for y in range(MAP_SIDE):
        word = row_depth_u16(y, plane_offset, slant_offset, 0)
        hi = (word >> 8) & 0xFF
        lo = word & 0xFF
        row_bytes = bytes((hi, lo)) * MAP_SIDE
        off = y * row_stride
        depth[off : off + row_stride] = row_bytes
    return depth


def _build_column_heights(
    x: int,
    hw: int,
    hh: int,
    samples: bytes,
    cell_w: int,
    cell_h: int,
    scale_fp: int,
) -> list[int]:
    """Compute integer terrain height for y in 0..4095 along column x, matching map_math::TerrainHeight."""
    col = min(x // cell_w, hw - 2) if hw >= 2 else 0
    col_next = min(col + 1, hw - 1)
    fx = x % cell_w
    inv_fx = cell_w - fx
    denom = cell_w * cell_h * 65536

    # Interpolate horizontally per height-grid row first.
    row_vals = [0] * hh
    for r in range(hh):
        base = r * hw
        u0 = samples[base + col]
        u1 = samples[base + col_next]
        row_vals[r] = u0 * inv_fx + u1 * fx

    heights = [0] * MAP_SIDE
    max_row = hh - 2 if hh >= 2 else 0
    for y in range(MAP_SIDE):
        r = y // cell_h
        if r > max_row:
            r = max_row
        r_next = min(r + 1, hh - 1)
        fy = y % cell_h
        sample_num = row_vals[r] * (cell_h - fy) + row_vals[r_next] * fy
        heights[y] = trunc_div(sample_num * scale_fp, denom)
    return heights


def render_island(
    terrain: bytes,
    tiles: Sequence[tuple[int, int, bytes]],
    *,
    height_grid: tuple[int, int, bytes] | None,
    height_scale: float,
    depth_plane_offset: int,
    depth_slant_offset: int,
) -> tuple[bytearray, bytearray]:
    """Render (color_rgb_bytes, depth_u16be_bytes) for the 4096x4096 island."""
    base_color = _render_flat_color(terrain, tiles)
    depth_bytes = _render_flat_depth_bytes(depth_plane_offset, depth_slant_offset)

    scale_fp = round(height_scale * 65536)
    if height_grid is None or scale_fp == 0:
        return base_color, depth_bytes

    hw, hh, samples = height_grid
    cell_w = MAP_SIDE // hw if hw else 0
    cell_h = MAP_SIDE // hh if hh else 0
    if cell_w <= 0 or cell_h <= 0:
        return base_color, depth_bytes

    # Identify height-grid columns that have any non-zero sample in [col-1 .. col+2].
    col_nonzero = [False] * hw
    for r in range(hh):
        row_off = r * hw
        for c in range(hw):
            if samples[row_off + c] != 0:
                col_nonzero[c] = True

    active_x = [False] * MAP_SIDE
    for x in range(MAP_SIDE):
        c = min(x // cell_w, hw - 2) if hw >= 2 else 0
        c_lo = max(0, c - 1)
        c_hi = min(hw - 1, c + 2)
        if any(col_nonzero[k] for k in range(c_lo, c_hi + 1)):
            active_x[x] = True

    if not any(active_x):
        return base_color, depth_bytes

    out_color = bytearray(base_color)
    color_stride = MAP_SIDE * 3
    depth_stride = MAP_SIDE * 2
    zero_col = [0] * MAP_SIDE

    # Cache height columns across x-1, x, x+1 so each active column is computed once.
    col_cache: dict[int, list[int]] = {}

    def get_col(cx: int) -> list[int]:
        cx = clamp_int(cx, 0, MAP_SIDE - 1)
        if not active_x[cx]:
            return zero_col
        cached = col_cache.get(cx)
        if cached is None:
            cached = _build_column_heights(cx, hw, hh, samples, cell_w, cell_h, scale_fp)
            col_cache[cx] = cached
        return cached

    for x in range(MAP_SIDE):
        if not active_x[x]:
            continue
        h_left = get_col(x - 1)
        h_cur = get_col(x)
        h_right = get_col(x + 1)
        # Drop old cached column to keep memory bounded.
        col_cache.pop(x - 2, None)

        x3 = x * 3
        x2 = x * 2
        for map_y in range(MAP_SIDE):
            h0 = h_cur[map_y]
            h_next = h_cur[map_y + 1] if map_y < MAP_SIDE - 1 else h0
            h_prev = h_cur[map_y - 1] if map_y > 0 else h0
            hl = h_left[map_y]
            hr = h_right[map_y]

            # Fast skip completely flat pixels with no neighbor lift.
            if h0 == 0 and h_next == 0 and h_prev == 0 and hl == 0 and hr == 0:
                continue

            sy0 = map_y - h0
            sy1 = (map_y + 1) - h_next if map_y < MAP_SIDE - 1 else MAP_SIDE
            if sy1 <= sy0:
                continue
            y_start = 0 if sy0 < 0 else sy0
            y_end = MAP_SIDE if sy1 > MAP_SIDE else sy1
            if y_end <= y_start:
                continue

            dh_dx = hr - hl
            dh_dy = h_next - h_prev
            shade = clamp_int(256 - (dh_dx + dh_dy) * 16, 160, 320)

            src_off = map_y * color_stride + x3
            r = clamp_int((base_color[src_off] * shade + 128) >> 8, 0, 255)
            g = clamp_int((base_color[src_off + 1] * shade + 128) >> 8, 0, 255)
            b = clamp_int((base_color[src_off + 2] * shade + 128) >> 8, 0, 255)

            word = row_depth_u16(map_y, depth_plane_offset, depth_slant_offset, h0)
            hi = (word >> 8) & 0xFF
            lo = word & 0xFF

            for sy in range(y_start, y_end):
                c_off = sy * color_stride + x3
                out_color[c_off] = r
                out_color[c_off + 1] = g
                out_color[c_off + 2] = b
                d_off = sy * depth_stride + x2
                depth_bytes[d_off] = hi
                depth_bytes[d_off + 1] = lo

    return out_color, depth_bytes


def render_radar(color_rgb: bytearray | bytes, radar_w: int, radar_h: int) -> bytes:
    """Downsample 4096x4096 RGB to radar_w x radar_h using exact integer box-averaging."""
    if not (1 <= radar_w <= MAP_SIDE and 1 <= radar_h <= MAP_SIDE):
        raise MapBuildError(f"radar size {radar_w}x{radar_h} out of range 1..{MAP_SIDE}")
    out = bytearray(radar_w * radar_h * 3)
    stride = MAP_SIDE * 3
    view = memoryview(color_rgb)

    x_bounds = [((rx * MAP_SIDE) // radar_w, ((rx + 1) * MAP_SIDE) // radar_w) for rx in range(radar_w)]
    for ry in range(radar_h):
        y0 = (ry * MAP_SIDE) // radar_h
        y1 = ((ry + 1) * MAP_SIDE) // radar_h
        dy = y1 - y0
        row_slices = [view[y * stride : (y + 1) * stride] for y in range(y0, y1)]
        dst_row = ry * radar_w * 3
        for rx, (x0, x1) in enumerate(x_bounds):
            count = (x1 - x0) * dy
            half = count >> 1
            s0 = x0 * 3
            s1 = x1 * 3
            sr = 0
            sg = 0
            sb = 0
            for rslice in row_slices:
                sr += sum(rslice[s0:s1:3])
                sg += sum(rslice[s0 + 1 : s1 : 3])
                sb += sum(rslice[s0 + 2 : s1 : 3])
            dst = dst_row + rx * 3
            out[dst] = (sr + half) // count
            out[dst + 1] = (sg + half) // count
            out[dst + 2] = (sb + half) // count
    return bytes(out)


# ---------------------------------------------------------------------------
# Schema validation against data/schemas/map.schema.json
# ---------------------------------------------------------------------------


def _is_int(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _is_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def validate_map_output(map_dir: Path, doc: dict, schema_path: Path) -> None:
    """Validate map.json against data/schemas/map.schema.json and verify output PNGs."""
    if not schema_path.is_file():
        raise MapBuildError(f"map schema not found: {schema_path}")
    try:
        schema = json.loads(schema_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise MapBuildError(f"cannot read schema {schema_path}: {exc}") from exc

    props = schema.get("properties", {})
    required = schema.get("required", [])
    for key in required:
        if key not in doc:
            raise MapBuildError(f"map.json missing required key {key!r}")
    if schema.get("additionalProperties") is False:
        extra = sorted(set(doc) - set(props))
        if extra:
            raise MapBuildError(f"map.json has disallowed keys: {', '.join(extra)}")

    if doc.get("format") != props["format"]["const"]:
        raise MapBuildError(f"map.json format must be {props['format']['const']!r}")
    if doc.get("version") != props["version"]["const"]:
        raise MapBuildError(f"map.json version must be {props['version']['const']!r}")

    for size_key, expected in (("size_px", [MAP_SIDE, MAP_SIDE]), ("cells", [GRID_SIDE, GRID_SIDE])):
        val = doc.get(size_key)
        if not (isinstance(val, list) and len(val) == 2 and all(_is_int(v) and v >= 1 for v in val)):
            raise MapBuildError(f"map.json {size_key} must be two positive integers")
        if val != expected:
            raise MapBuildError(f"map.json {size_key} must be {expected}, got {val}")

    cell_px = doc.get("cell_px")
    if not _is_int(cell_px) or cell_px != CELL_PX:
        raise MapBuildError(f"map.json cell_px must be {CELL_PX}, got {cell_px!r}")

    for path_key in ("terrain", "color", "depth", "height", "water_anim"):
        if path_key in doc:
            validate_relative_path(doc[path_key], f"map.json {path_key}")

    allowed_types = set(props["terrain_types"]["items"]["properties"]["type"]["enum"])
    t_types = doc.get("terrain_types")
    if not isinstance(t_types, list) or not t_types:
        raise MapBuildError("map.json terrain_types must be a non-empty array")
    seen_indices: set[int] = set()
    for entry in t_types:
        if not isinstance(entry, dict) or set(entry) != {"index", "type"}:
            raise MapBuildError(f"map.json terrain_types entry must have exact keys index, type: {entry!r}")
        idx = entry["index"]
        if not _is_int(idx) or not (0 <= idx <= 255):
            raise MapBuildError(f"map.json terrain_types index out of range 0..255: {idx!r}")
        if idx in seen_indices:
            raise MapBuildError(f"map.json duplicate terrain_types index: {idx}")
        seen_indices.add(idx)
        if entry["type"] not in allowed_types:
            raise MapBuildError(f"map.json invalid terrain type: {entry['type']!r}")

    for num_key in ("height_scale", "depth_plane_offset", "depth_slant_offset"):
        if num_key in doc and not _is_number(doc[num_key]):
            raise MapBuildError(f"map.json {num_key} must be a finite number")

    area = doc.get("event_area")
    if not (isinstance(area, list) and len(area) == 4 and all(_is_int(v) for v in area)):
        raise MapBuildError("map.json event_area must be 4 integers")
    if any(not (-2147483648 <= v <= 2147483647) for v in area):
        raise MapBuildError("map.json event_area values must fit in signed 32-bit integers")
    if area[0] > area[2] or area[1] > area[3]:
        raise MapBuildError(f"map.json event_area has reversed bounds: {area}")

    # Verify generated PNG files match engine loader requirements (src/formats/map_pack.cpp).
    tw, th, t_depth, t_ctype = read_png_header(map_dir / doc["terrain"])
    if (tw, th, t_depth, t_ctype) != (GRID_SIDE, GRID_SIDE, 8, 3):
        raise MapBuildError(f"terrain.png header mismatch: {(tw, th, t_depth, t_ctype)}")
    cw, ch, c_depth, c_ctype = read_png_header(map_dir / doc["color"])
    if (cw, ch, c_depth, c_ctype) != (MAP_SIDE, MAP_SIDE, 8, 2):
        raise MapBuildError(f"color.png header mismatch: {(cw, ch, c_depth, c_ctype)}")
    dw, dh, d_depth, d_ctype = read_png_header(map_dir / doc["depth"])
    if (dw, dh, d_depth, d_ctype) != (MAP_SIDE, MAP_SIDE, 16, 0):
        raise MapBuildError(f"depth.png header mismatch: {(dw, dh, d_depth, d_ctype)}")
    if "height" in doc:
        hw, hh, h_depth, h_ctype = read_png_header(map_dir / doc["height"])
        if h_depth != 8 or h_ctype != 0 or hw < 1 or hh < 1:
            raise MapBuildError(f"height.png header mismatch: {(hw, hh, h_depth, h_ctype)}")


# ---------------------------------------------------------------------------
# High-level builder
# ---------------------------------------------------------------------------


def build_map(
    *,
    name: str,
    terrain_path: Path,
    out_dir: Path,
    height_path: Path | None = None,
    height_scale: float | None = None,
    tileset_dir: Path | None = None,
    recipes_dir: Path | None = None,
    tile_overrides: dict[str, Path] | None = None,
    pack_dir: Path | None = None,
    water_anim: str = "water/1",
    depth_plane_offset: int = 0,
    depth_slant_offset: int = 16,
    event_area: Sequence[int] = (0, 0, MAP_SIDE, MAP_SIDE),
    radar_size: tuple[int, int] = (128, 128),
    radar_out: Path | None = None,
    write_radar: bool = True,
    radar_sprite: str | None = None,
    sprites_out: Path | None = None,
    schema_path: Path = DEFAULT_SCHEMA,
) -> Path:
    validate_map_id(name)
    validate_relative_path(water_anim, "water_anim")
    if len(event_area) != 4 or any(not _is_int(int(v)) for v in event_area):
        raise MapBuildError("event_area must have 4 integers")
    area = [int(v) for v in event_area]
    if area[0] > area[2] or area[1] > area[3]:
        raise MapBuildError(f"event_area has reversed bounds: {area}")

    effective_height_scale = 0.0 if height_path is None else (0.5 if height_scale is None else float(height_scale))
    if not math.isfinite(effective_height_scale):
        raise MapBuildError("height_scale must be a finite number")

    terrain_samples = load_terrain_grid(terrain_path)
    height_grid = load_height_grid(height_path) if height_path is not None else None
    tiles = resolve_tileset(
        tileset_dir=tileset_dir,
        recipes_dir=recipes_dir,
        tile_overrides=tile_overrides or {},
        pack_dir=pack_dir,
    )

    color_rgb, depth_u16be = render_island(
        terrain_samples,
        tiles,
        height_grid=height_grid,
        height_scale=effective_height_scale,
        depth_plane_offset=int(depth_plane_offset),
        depth_slant_offset=int(depth_slant_offset),
    )

    map_dir = out_dir / name
    map_dir.mkdir(parents=True, exist_ok=True)

    palette = [rgb for _, rgb in TERRAIN_LEGEND]
    (map_dir / "terrain.png").write_bytes(
        encode_png(GRID_SIDE, GRID_SIDE, color_type=3, bit_depth=8, raw_pixels=terrain_samples, palette=palette)
    )
    if height_grid is not None:
        hw, hh, h_samples = height_grid
        (map_dir / "height.png").write_bytes(
            encode_png(hw, hh, color_type=0, bit_depth=8, raw_pixels=h_samples)
        )
    (map_dir / "color.png").write_bytes(
        encode_png(MAP_SIDE, MAP_SIDE, color_type=2, bit_depth=8, raw_pixels=color_rgb)
    )
    (map_dir / "depth.png").write_bytes(
        encode_png(MAP_SIDE, MAP_SIDE, color_type=0, bit_depth=16, raw_pixels=depth_u16be)
    )

    doc: dict = {
        "format": "obl.map",
        "version": 2,
        "event_area": area,
        "size_px": [MAP_SIDE, MAP_SIDE],
        "cell_px": CELL_PX,
        "cells": [GRID_SIDE, GRID_SIDE],
        "terrain": "terrain.png",
        "terrain_types": [{"index": idx, "type": tname} for idx, (tname, _) in enumerate(TERRAIN_LEGEND)],
    }
    if height_grid is not None:
        doc["height"] = "height.png"
    doc["height_scale"] = effective_height_scale
    doc["color"] = "color.png"
    doc["depth"] = "depth.png"
    doc["water_anim"] = water_anim
    doc["depth_plane_offset"] = int(depth_plane_offset)
    doc["depth_slant_offset"] = int(depth_slant_offset)

    map_json_path = map_dir / "map.json"
    write_json(map_json_path, doc)
    validate_map_output(map_dir, doc, schema_path)

    if write_radar or radar_sprite is not None:
        radar_w, radar_h = int(radar_size[0]), int(radar_size[1])
        radar_rgb = render_radar(color_rgb, radar_w, radar_h)
        radar_path = radar_out if radar_out is not None else (map_dir / "radar.png")
        radar_path.parent.mkdir(parents=True, exist_ok=True)
        radar_path.write_bytes(
            encode_png(radar_w, radar_h, color_type=2, bit_depth=8, raw_pixels=radar_rgb)
        )
        if radar_sprite is not None:
            tools_dir = str(Path(__file__).resolve().parent)
            if tools_dir not in sys.path:
                sys.path.insert(0, tools_dir)
            import make_sprite

            target_sprites = sprites_out if sprites_out is not None else (out_dir.parent / "sprites")
            make_sprite.build_sprite(
                name=radar_sprite,
                kind="ui",
                out_dir=target_sprites,
                animations=[
                    {
                        "name": "radar",
                        "frames": [radar_path],
                        "directions": 1,
                        "hotspot": [0, 0],
                    }
                ],
            )

    return map_json_path


def _resolve_spec_path(base: Path, raw: str | None) -> Path | None:
    if raw is None:
        return None
    p = Path(raw)
    return p if p.is_absolute() else (base / p).resolve()


def load_spec(spec_path: Path) -> dict:
    if not spec_path.is_file():
        raise MapBuildError(f"spec file not found: {spec_path}")
    try:
        spec = json.loads(spec_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise MapBuildError(f"cannot read spec {spec_path}: {exc}") from exc
    if not isinstance(spec, dict):
        raise MapBuildError(f"{spec_path}: expected JSON object")
    return spec


def parse_tile_overrides(items: Sequence[str] | None) -> dict[str, Path]:
    result: dict[str, Path] = {}
    for item in items or ():
        if "=" not in item:
            raise MapBuildError(f"invalid --tile {item!r}: expected <terrain_type>=<path>")
        tname, raw_path = item.split("=", 1)
        result[tname.strip()] = Path(raw_path.strip())
    return result


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--spec", type=Path, help="Optional JSON spec describing map inputs and options")
    parser.add_argument("--name", help="Map ID (lowercase letters, digits, '_'; written to <out>/<name>/)")
    parser.add_argument("--out", type=Path, required=True, help="Output maps/ directory")
    parser.add_argument("--terrain", type=Path, help="Input 128x128 terrain PNG (indexed P/L or legend RGB)")
    parser.add_argument("--height", type=Path, help="Optional 8-bit gray height PNG (flat when omitted)")
    parser.add_argument("--height-scale", type=float, help="Height scale (default: 0.0 flat, 0.5 with --height)")
    parser.add_argument("--tileset", type=Path, help="Directory of <terrain_type>.png or .json tiles")
    parser.add_argument("--tile", action="append", metavar="TYPE=PATH", help="Override one terrain tile (repeatable)")
    parser.add_argument("--pack", type=Path, help="Converted pack directory for evaluating obl.asset_recipe tiles")
    parser.add_argument("--recipes", type=Path, help="Directory of obl.asset_recipe JSON files for terrain tiles")
    parser.add_argument("--water-anim", default="water/1", help="water_anim key in map.json (default: water/1)")
    parser.add_argument("--depth-plane-offset", type=int, default=0, help="depth_plane_offset (default: 0)")
    parser.add_argument("--depth-slant-offset", type=int, default=16, help="depth_slant_offset (default: 16)")
    parser.add_argument(
        "--event-area",
        nargs=4,
        type=int,
        metavar=("MIN_X", "MIN_Y", "MAX_X", "MAX_Y"),
        help="Event placement bounds in world coordinates (default: 0 0 4096 4096)",
    )
    parser.add_argument(
        "--radar-size",
        nargs=2,
        type=int,
        metavar=("W", "H"),
        default=[128, 128],
        help="Radar PNG dimensions (default: 128 128)",
    )
    parser.add_argument("--radar-out", type=Path, help="Path for standalone radar PNG (default: <out>/<name>/radar.png)")
    parser.add_argument("--no-radar", action="store_true", help="Do not write radar.png (unless --radar-sprite is set)")
    parser.add_argument("--radar-sprite", help="Also build a UI obl.sprite with this key via make_sprite.py")
    parser.add_argument("--sprites-out", type=Path, help="Output sprites/ directory for --radar-sprite")
    parser.add_argument("--schema", type=Path, default=DEFAULT_SCHEMA, help="Path to map.schema.json")
    return parser.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        overrides = parse_tile_overrides(args.tile)
        if args.spec:
            spec = load_spec(args.spec)
            base = args.spec.parent
            name = args.name or spec.get("name")
            if not name:
                raise MapBuildError("map name is required (--name or spec 'name')")
            terrain = args.terrain or _resolve_spec_path(base, spec.get("terrain"))
            if terrain is None:
                raise MapBuildError("terrain PNG is required (--terrain or spec 'terrain')")
            height = args.height or _resolve_spec_path(base, spec.get("height"))
            tileset = args.tileset or _resolve_spec_path(base, spec.get("tileset"))
            recipes = args.recipes or _resolve_spec_path(base, spec.get("recipes"))
            pack = args.pack or _resolve_spec_path(base, spec.get("pack"))
            spec_tiles = {
                k: _resolve_spec_path(base, v) for k, v in (spec.get("tiles") or {}).items()
            }
            merged_tiles = {k: v for k, v in spec_tiles.items() if v is not None}
            merged_tiles.update(overrides)
            height_scale = args.height_scale if args.height_scale is not None else spec.get("height_scale")
            water_anim = spec.get("water_anim", args.water_anim)
            depth_plane = int(spec.get("depth_plane_offset", args.depth_plane_offset))
            depth_slant = int(spec.get("depth_slant_offset", args.depth_slant_offset))
            event_area = args.event_area if args.event_area is not None else spec.get("event_area", [0, 0, MAP_SIDE, MAP_SIDE])
            radar_size = tuple(spec.get("radar_size", args.radar_size))
            radar_sprite = args.radar_sprite or spec.get("radar_sprite")
            out_json = build_map(
                name=name,
                terrain_path=terrain,
                out_dir=args.out,
                height_path=height,
                height_scale=height_scale,
                tileset_dir=tileset,
                recipes_dir=recipes,
                tile_overrides=merged_tiles,
                pack_dir=pack,
                water_anim=water_anim,
                depth_plane_offset=depth_plane,
                depth_slant_offset=depth_slant,
                event_area=event_area,
                radar_size=(int(radar_size[0]), int(radar_size[1])),
                radar_out=args.radar_out,
                write_radar=not args.no_radar,
                radar_sprite=radar_sprite,
                sprites_out=args.sprites_out,
                schema_path=args.schema,
            )
        else:
            if not args.name:
                raise MapBuildError("--name is required without --spec")
            if not args.terrain:
                raise MapBuildError("--terrain is required without --spec")
            out_json = build_map(
                name=args.name,
                terrain_path=args.terrain,
                out_dir=args.out,
                height_path=args.height,
                height_scale=args.height_scale,
                tileset_dir=args.tileset,
                recipes_dir=args.recipes,
                tile_overrides=overrides,
                pack_dir=args.pack,
                water_anim=args.water_anim,
                depth_plane_offset=args.depth_plane_offset,
                depth_slant_offset=args.depth_slant_offset,
                event_area=args.event_area if args.event_area is not None else (0, 0, MAP_SIDE, MAP_SIDE),
                radar_size=(args.radar_size[0], args.radar_size[1]),
                radar_out=args.radar_out,
                write_radar=not args.no_radar,
                radar_sprite=args.radar_sprite,
                sprites_out=args.sprites_out,
                schema_path=args.schema,
            )
    except MapBuildError as exc:
        print(f"make_map: {exc}", file=sys.stderr)
        return 1
    print(f"wrote {out_json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
