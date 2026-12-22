#!/usr/bin/env python3
"""Convert the PC-port HD texture pack into the native sssv-nx pack format.

The PC port pack (``Textures/hd-*`` with RT64 TMEM v5 hashes) is local user
content and is never committed to this repository.  This tool emits a smaller
native pack under ``--out`` (copy its contents to
``/switch/sssv-game/Textures/`` on the console):

  manifest.json            versioned native manifest consumed by hd_texture_core
  hd-world/*.png           full-canvas RGBA32 replacements
  hd-hud/*.png
  hd-menu/*.png
  hd-title/*.png
  hd-font/*.png            Comic Sans glyph replacements

Only entries whose native image identity can be proven by a hash match against
the staged asset metadata are emitted.  Entries requiring RT64 sub-rect/paired
alpha shader transforms that the native route does not implement are skipped so
alignment is never guessed.  The few supported RNC/runtime textures map to the
game's fixed runtime buffers (``D_80302E88`` / ``fontbuffer``) and level
object images loaded into segment 5 (``gfxspecific``); shared/overlapping
runtime buffer entries carry a source-content probe so mismatched images fall
back to stock.  Desktop-style fonts/test cards are mapped by their fixed
pack layout and validated by dimensions/bounds.  PNGs are
converted to integer-scaled canvases; intensity textures (I4/I8) have their
intensity replicated into RGBA for the native RGBA32 sampler.  The output pack
contains only converted PNGs and manifest metadata; shared-buffer entries include
32-byte source-content probes derived locally from the verified source images
(never committed; keep converted packs local/out-of-tree).
"""
from __future__ import annotations

import argparse
import hashlib
import io
import json
import pathlib
import re
import shutil
import struct
import subprocess
import sys

try:
    from PIL import Image
except Exception:  # pragma: no cover - pypng fallback for the splat venv
    Image = None
try:
    import xxhash
except Exception:  # pragma: no cover
    xxhash = None
if Image is None:
    import png  # type: ignore

CATEGORIES = ("hd-world", "hd-hud", "hd-menu", "hd-title", "hd-font")
MAX_DIMENSION = 2048
MAX_INPUT_DIM = 8192
MAX_INPUT_PIXELS = 16 * 1024 * 1024
NONEXACT_MAX_SCALE = 4
SOURCE_PROBE_BYTES = 32
GFXSPECIFIC_ASSET = "gfxspecific"
GFXSPECIFIC_BASE_VMA = 0x05000000
GFXSPECIFIC_CAPACITY = 0x9C40  # SSSVNX_LEVEL_OBJECTS_CAPACITY
ASSET_SYMBOL_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]{0,95}\Z")
PNG_SIGNATURE = b"\x89PNG\r\n\x1a\n"

FORMATS = {
    "RGBA16": (2, 0),
    "I4": (0, 4),
    "I8": (1, 4),
    "IA8": (1, 3),
    "IA16": (2, 3),
}
FMT_BY_ASSET = {
    "rgba16": "RGBA16",
    "i4": "I4",
    "i8": "I8",
    "ia8": "IA8",
    "ia16": "IA16",
}


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def require_xxhash():
    if xxhash is None:
        raise RuntimeError(
            "convert_hd_pack.py needs the xxhash Python package (use the "
            "project's out/native/tools/venv-splat310 Python or any Python "
            "with xxhash installed)")


def native_hash(raw: bytes, width: int, height: int, fmt: str) -> str | None:
    require_xxhash()
    if fmt not in FORMATS:
        return None
    siz, image_fmt = FORMATS[fmt]
    row_bytes = max((width << siz) >> 1, 1)
    line = (row_bytes + 7) // 8
    if len(raw) != row_bytes * height or row_bytes % 8:
        return None
    tmem = bytearray(line * 8 * height)
    for y in range(height):
        for x in range(row_bytes):
            tmem[y * line * 8 + (x ^ (4 if y & 1 else 0))] = raw[y * row_bytes + x]
    return xxhash.xxh3_64_hexdigest(
        bytes(tmem) + struct.pack("<HHIHBB", width, height, 0, line, siz, image_fmt)
    )


def sprite_hash(raw: bytes, width: int, height: int) -> str | None:
    require_xxhash()
    size = width * height * 2
    if len(raw) < size:
        return None
    data = raw[:size]
    swapped = b"".join(data[i:i + 4][::-1] for i in range(0, size, 4))
    return xxhash.xxh3_64_hexdigest(swapped + struct.pack("<BBHH", 2, 0, 0, 0))


def expected_sssv_pin(repo_root: pathlib.Path) -> str | None:
    pins = repo_root / "switch" / "native" / "pins.cmake"
    try:
        text = pins.read_text(encoding="utf-8")
    except OSError:
        return None
    match = re.search(r'set\(SSSVNX_SSSV_PIN\s+"([0-9a-f]{40})"', text)
    return match.group(1) if match else None


def load_rncu(sssv: pathlib.Path, expected_pin: str | None):
    """Import the RNC unpacker only from a clean checkout at the pinned commit."""
    tools = sssv / "tools"
    if not (tools / "rncu.py").is_file() or (tools / "rncu.py").is_symlink():
        return None
    try:
        head = subprocess.run(
            ["git", "-C", str(sssv), "rev-parse", "HEAD"],
            capture_output=True, text=True, timeout=30)
        status = subprocess.run(
            ["git", "-C", str(sssv), "status", "--porcelain",
             "--untracked-files=all"],
            capture_output=True, text=True, timeout=30)
    except Exception as exc:
        print(f"converter: git verification failed for --sssv ({exc}); "
              "skipping runtime-buffer RNC mappings", file=sys.stderr)
        return None
    if (expected_pin is None or head.returncode != 0 or status.returncode != 0
            or head.stdout.strip() != expected_pin or status.stdout.strip()):
        print("converter: --sssv is not the clean pinned mkst/sssv checkout; "
              "skipping runtime-buffer RNC mappings", file=sys.stderr)
        return None
    sys.path.insert(0, str(tools))
    try:
        import rncu  # type: ignore
    except Exception:
        return None
    return rncu


def runtime_asset_mapping(record, raw: bytes):
    """Return the draw-time asset identity for one raw image record.

    Level object textures are linked at segment-5 VMAs (0x0500xxxx) and loaded
    at runtime into the fixed ``gfxspecific`` buffer; display-list operands
    resolve to ``gfxspecific + offset``, never to the static BSS extraction
    array.  Map those to that buffer with a 32-byte content probe so another
    level's data at the same offset falls back to stock.
    """
    symbol = record.get("symbol")
    vma = record.get("vma")
    path = record.get("path")
    if (isinstance(symbol, str) and isinstance(path, str) and
            path.startswith("img/levels/") and isinstance(vma, int) and
            not isinstance(vma, bool) and
            len(raw) >= SOURCE_PROBE_BYTES and
            GFXSPECIFIC_BASE_VMA <= vma and
            vma + len(raw) <= GFXSPECIFIC_BASE_VMA + GFXSPECIFIC_CAPACITY):
        return (GFXSPECIFIC_ASSET, vma - GFXSPECIFIC_BASE_VMA,
                raw[:SOURCE_PROBE_BYTES])
    return symbol, 0, None


def _contained_pack_file(base: pathlib.Path, rel: str | None,
                         root: pathlib.Path | None = None):
    if not isinstance(rel, str):
        return None
    rel = rel.strip().replace("\\", "/")
    if not rel or ":" in rel or rel.startswith("/"):
        return None
    parts = rel.split("/")
    if any(not p or p != p.strip() or p.endswith(".") or p in (".", "..")
           for p in parts):
        return None
    if base.is_symlink():
        return None
    if root is not None:
        if not base.resolve().is_relative_to(root.resolve()):
            return None
    cur = base
    for part in parts:
        cur = cur / part
        if cur.is_symlink():
            return None
    path = cur.resolve()
    if not path.is_relative_to(base.resolve()) or not path.is_file():
        return None
    return path


def read_pack_hashes(pack: pathlib.Path, categories):
    by_hash = {}
    for category in categories:
        manifest = pack / category / "rt64.json"
        if not manifest.is_file() or manifest.is_symlink():
            continue
        try:
            data = json.loads(manifest.read_text(encoding="utf-8"))
        except (OSError, UnicodeError, json.JSONDecodeError):
            continue
        if not isinstance(data, dict):
            continue
        textures = data.get("textures")
        if not isinstance(textures, list):
            continue
        for entry in textures:
            if not isinstance(entry, dict):
                continue
            digest = entry.get("hashes")
            if not isinstance(digest, dict):
                continue
            digest = digest.get("rt64")
            if not isinstance(digest, str):
                continue
            path = _contained_pack_file(pack / category, entry.get("path"), pack)
            if path is None:
                continue
            rel = path.relative_to((pack / category).resolve()).as_posix()
            by_hash.setdefault(digest.lower(), []).append(
                (category, rel, path))
    return by_hash


def clean_output_categories(out_root: pathlib.Path) -> None:
    """Remove only converter-owned category directories from a previous run."""
    for category in CATEGORIES:
        target = out_root / category
        if target.is_symlink():
            raise SystemExit(
                f"refusing symlink at converter output path: {target}")
        if not target.exists():
            continue
        if not target.is_dir():
            raise SystemExit(
                f"refusing non-directory at converter output path: {target}")
        shutil.rmtree(target)


def choose_scale(src_w: int, src_h: int, png_w: int, png_h: int):
    """Return the integer output scale, or None if the aspect does not match."""
    if src_w <= 0 or src_h <= 0 or png_w <= 0 or png_h <= 0:
        return None
    if png_w % src_w == 0 and png_h % src_h == 0:
        sx, sy = png_w // src_w, png_h // src_h
        if sx == sy and 1 <= sx <= 64 and png_w <= MAX_DIMENSION and png_h <= MAX_DIMENSION:
            return sx
    ratio_src = src_w / src_h
    ratio_png = png_w / png_h
    if abs(ratio_png - ratio_src) / ratio_src > 0.002:
        return None
    scale = min(
        NONEXACT_MAX_SCALE,
        png_w // src_w,
        png_h // src_h,
        MAX_DIMENSION // src_w,
        MAX_DIMENSION // src_h,
    )
    return scale if scale >= 1 else None


class RgbaImage:
    def __init__(self, width: int, height: int, pixels: bytes):
        self.width = width
        self.height = height
        self.pixels = bytes(pixels)


def png_dimensions(path: pathlib.Path) -> tuple[int, int]:
    with open(path, "rb") as handle:
        header = handle.read(24)
    if (len(header) < 24 or header[:8] != PNG_SIGNATURE or
            header[12:16] != b"IHDR"):
        raise ValueError("not a PNG")
    width, height = struct.unpack(">II", header[16:24])
    if (width <= 0 or height <= 0 or width > MAX_INPUT_DIM or
            height > MAX_INPUT_DIM or width * height > MAX_INPUT_PIXELS):
        raise ValueError("input image exceeds converter dimension/pixel cap")
    return width, height


def load_rgba(path: pathlib.Path) -> RgbaImage:
    png_dimensions(path)
    if Image is not None:
        with Image.open(path) as original:
            image = original.convert("RGBA")
            return RgbaImage(image.width, image.height, image.tobytes())
    width, height, rows, info = png.Reader(filename=str(path)).asRGBA8()
    data = bytearray()
    for row in rows:
        data.extend(row)
    return RgbaImage(int(width), int(height), bytes(data))


def crop_half(image: RgbaImage, half: str) -> RgbaImage:
    h = image.height // 2
    y0 = 0 if half == "top" else h
    row_bytes = image.width * 4
    data = image.pixels[y0 * row_bytes:(y0 + h) * row_bytes]
    return RgbaImage(image.width, h, data)


def resize_rgba(image: RgbaImage, target_w: int, target_h: int) -> RgbaImage:
    if (image.width, image.height) == (target_w, target_h):
        return image
    if Image is not None:
        im = Image.frombytes("RGBA", (image.width, image.height), image.pixels)
        return RgbaImage(target_w, target_h,
                         im.resize((target_w, target_h), Image.Resampling.LANCZOS).tobytes())
    # Bilinear fallback for the pypng-only splat venv (used for the few
    # non-integer-scale images and the cropped SV test card).
    sw, sh = image.width, image.height
    src = image.pixels
    dst = bytearray(target_w * target_h * 4)
    xscale = sw / target_w
    yscale = sh / target_h
    x0s = []
    x1s = []
    xfs = []
    for x in range(target_w):
        sx = max(0.0, min(sw - 1.0, (x + 0.5) * xscale - 0.5))
        x0 = int(sx)
        x1 = min(sw - 1, x0 + 1)
        x0s.append(x0 * 4)
        x1s.append(x1 * 4)
        xfs.append(sx - x0)
    out = 0
    for y in range(target_h):
        sy = max(0.0, min(sh - 1.0, (y + 0.5) * yscale - 0.5))
        y0 = int(sy)
        y1 = min(sh - 1, y0 + 1)
        fy = sy - y0
        r0 = y0 * sw * 4
        r1 = y1 * sw * 4
        for x in range(target_w):
            fx = xfs[x]
            a = r0 + x0s[x]
            b = r0 + x1s[x]
            c = r1 + x0s[x]
            d = r1 + x1s[x]
            for k in range(4):
                top = src[a + k] * (1.0 - fx) + src[b + k] * fx
                bot = src[c + k] * (1.0 - fx) + src[d + k] * fx
                dst[out] = int(top * (1.0 - fy) + bot * fy + 0.5)
                out += 1
    return RgbaImage(target_w, target_h, bytes(dst))


def intensity_to_rgba(image: RgbaImage) -> RgbaImage:
    src = image.pixels
    dst = bytearray(len(src))
    for i in range(0, len(src), 4):
        r, g, b, a = src[i], src[i + 1], src[i + 2], src[i + 3]
        # Authored intensity art is opaque grayscale (or already replicated).
        # Native I4/I8 decoding replicates intensity into all four channels.
        if a >= 250:
            intensity = r
        elif abs(r - g) <= 2 and abs(g - b) <= 2 and abs(r - a) <= 2:
            intensity = r
        else:
            intensity = min(255, (r * a + 127) // 255)
        dst[i] = dst[i + 1] = dst[i + 2] = dst[i + 3] = intensity
    return RgbaImage(image.width, image.height, bytes(dst))


def prepare_image(path: pathlib.Path, src_w: int, src_h: int, fmt: str,
                  intensity: bool, crop_mode: str | None, scale_hint: int | None):
    image = load_rgba(path)
    if crop_mode is not None:
        image = crop_half(image, crop_mode)
    scale = scale_hint if scale_hint is not None else choose_scale(
        src_w, src_h, image.width, image.height)
    if scale is None:
        return None
    image = resize_rgba(image, src_w * scale, src_h * scale)
    if intensity and fmt in ("I4", "I8", "IA4", "IA8"):
        image = intensity_to_rgba(image)
    return image


def encode_png(image: RgbaImage) -> bytes:
    buf = io.BytesIO()
    if Image is not None:
        im = Image.frombytes("RGBA", (image.width, image.height), image.pixels)
        im.save(buf, format="PNG", optimize=False, compress_level=9)
    else:
        writer = png.Writer(image.width, image.height, alpha=True, greyscale=False)
        writer.write(buf, [image.pixels[y * image.width * 4:(y + 1) * image.width * 4]
                           for y in range(image.height)])
    return buf.getvalue()


def write_png(out: pathlib.Path, image: RgbaImage) -> bytes:
    data = encode_png(image)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    return data


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", type=pathlib.Path, required=True,
                        help="PC-port Textures directory containing hd-* folders")
    parser.add_argument("--stage", type=pathlib.Path, required=True,
                        help="native build stage containing assets/assets.json and assets/bin")
    parser.add_argument("--table", type=pathlib.Path, required=True,
                        help="rom_assets.json from the same stage")
    repo_root = pathlib.Path(__file__).resolve().parents[3]
    parser.add_argument("--sssv", type=pathlib.Path,
                        default=repo_root.parent / "sssv-native" / "sssv",
                        help="pinned mkst/sssv checkout with tools/rncu.py")
    parser.add_argument("--out", type=pathlib.Path, required=True,
                        help="output native Textures directory")
    parser.add_argument("--categories", default=",".join(CATEGORIES))
    args = parser.parse_args(argv)
    if xxhash is None:
        raise SystemExit(
            "convert_hd_pack.py needs the xxhash Python package (use the project's "
            "out/native/tools/venv-splat310 Python or any Python with xxhash installed)")

    categories = [c.strip() for c in args.categories.split(",") if c.strip()]
    if not categories or any(c not in CATEGORIES for c in categories):
        raise SystemExit("unknown category in --categories")

    pack_hashes = read_pack_hashes(args.pack, categories)
    try:
        assets_manifest = json.loads(
            (args.stage / "assets" / "assets.json").read_text(
                encoding="utf-8"))["assets"]
        table = json.loads(args.table.read_text(encoding="utf-8"))["assets"]
    except (OSError, UnicodeError, json.JSONDecodeError, KeyError, TypeError) as exc:
        raise SystemExit(f"invalid stage asset metadata: {exc}")
    if not isinstance(assets_manifest, list) or not isinstance(table, list):
        raise SystemExit("invalid stage asset metadata: expected lists")
    table_by_symbol = {row["image_symbol"]: row for row in table
                       if isinstance(row, dict) and row.get("image_symbol")}
    rncu = load_rncu(args.sssv, expected_sssv_pin(repo_root))

    out_root = args.out.resolve()
    out_root.mkdir(parents=True, exist_ok=True)
    clean_output_categories(out_root)
    entries = []
    skipped = []
    seen_keys = set()
    counter = 0

    def add_entry(category: str, asset: str, offset: int, fmt: str,
                  src_w: int, src_h: int, src_path: pathlib.Path,
                  *, intensity: bool = False, crop_half: str | None = None,
                  scale_hint: int | None = None,
                  source_probe: bytes | None = None):
        nonlocal counter
        # One replacement per native source identity; drop duplicates before
        # writing any output so the output directory never keeps orphan files.
        if (asset, offset) in seen_keys:
            return False
        if not ASSET_SYMBOL_RE.fullmatch(asset):
            skipped.append((str(src_path), "invalid-asset-symbol"))
            return False
        try:
            image = prepare_image(src_path, src_w, src_h, fmt, intensity,
                                  crop_half, scale_hint)
        except Exception as exc:
            skipped.append((str(src_path), f"decode:{type(exc).__name__}"))
            return False
        if image is None:
            skipped.append((str(src_path), "aspect/scale"))
            return False
        if image.width > MAX_DIMENSION or image.height > MAX_DIMENSION:
            skipped.append((str(src_path), "dimension-cap"))
            return False
        counter += 1
        rel = f"{category}/{counter:04d}-{asset[:28].strip('_')}.png"
        # Keep path component bounded and ASCII-safe.
        rel = rel.replace("__", "_")
        if len(rel) > 180:
            rel = f"{category}/{counter:04d}-{asset[:16].strip('_')}.png"
        out_path = (out_root / rel).resolve()
        if not out_path.is_relative_to(out_root):
            raise SystemExit(f"refusing output path outside --out: {rel}")
        data = write_png(out_path, image)
        seen_keys.add((asset, offset))
        entry = {
            "category": category,
            "asset": asset,
            "offset": offset,
            "format": fmt.lower(),
            "source_width": src_w,
            "source_height": src_h,
            "width": image.width,
            "height": image.height,
            "file": rel,
            "sha256": sha256_bytes(data),
        }
        if source_probe is not None:
            entry["source_probe"] = source_probe.hex()
        entries.append(entry)
        return True

    # 1. Full-asset raw images (dense non-paletted formats).
    for record in assets_manifest:
        symbol = record["symbol"]
        if record["kind"] != "raw":
            continue
        fmt_name = record.get("format", "")
        fmt = FMT_BY_ASSET.get(fmt_name)
        if fmt is None:
            continue
        row = table_by_symbol.get(symbol)
        if row is None:
            continue
        extra = row.get("extra") or []
        if len(extra) < 2:
            continue
        width, height = int(extra[0]), int(extra[1])
        blob = pathlib.Path(record["blob"])
        if not blob.is_file():
            continue
        raw = blob.read_bytes()
        digest = native_hash(raw, width, height, fmt)
        if digest is None or digest not in pack_hashes:
            continue
        mapping_record = dict(record)
        mapping_record["path"] = row.get("path")
        runtime_asset, runtime_offset, source_probe = runtime_asset_mapping(
            mapping_record, raw)
        for category, rel, src_path in pack_hashes[digest]:
            if category not in categories:
                continue
            intensity = fmt in ("I4", "I8")
            if add_entry(category, runtime_asset, runtime_offset, fmt, width,
                         height, src_path, intensity=intensity,
                         source_probe=source_probe):
                break

    # 2. Supported RNC sprite textures mapped to the game's fixed runtime buffer.
    runtime_rnc = {
        "img_sssv_logo_rgba16_rnc_rgba16__rnc": ("D_80302E88", 0x50000),
        "img_menu_trademark_rgba16_rnc_rgba16__rnc": ("D_80302E88", 0x74050),
    }
    if rncu is not None and ("hd-menu" in categories or "hd-title" in categories):
        for record in assets_manifest:
            symbol = record["symbol"]
            if symbol not in runtime_rnc or record["kind"] != "rnc":
                continue
            row = table_by_symbol.get(symbol)
            if row is None:
                continue
            extra = row.get("extra") or []
            if len(extra) < 3 or extra[0] != "rgba16":
                continue
            width, height = int(extra[1]), int(extra[2])
            blob = pathlib.Path(record["blob"])
            if not blob.is_file():
                continue
            try:
                decoded = bytes(rncu.RncUnpackerMethod1(blob.read_bytes()).unpack())
            except Exception:
                continue
            digest = sprite_hash(decoded, width, height)
            if digest is None or digest not in pack_hashes:
                continue
            if len(decoded) < 32:
                continue
            probe = decoded[:32]
            for category, rel, src_path in pack_hashes[digest]:
                if category not in categories:
                    continue
                asset, offset = runtime_rnc[symbol]
                if add_entry(category, asset, offset, "RGBA16", width, height,
                             src_path, source_probe=probe):
                    break

    # 3. HD font glyphs: fontbuffer tile index = (0x110 + ASCII code) * 128.
    if "hd-font" in categories:
        font_dir = args.pack / "hd-font"
        font_manifest = font_dir / "rt64.json"
        if font_manifest.is_file() and not font_manifest.is_symlink():
            try:
                font_data = json.loads(font_manifest.read_text(encoding="utf-8"))
            except (OSError, UnicodeError, json.JSONDecodeError):
                font_data = {}
            textures = font_data.get("textures") if isinstance(
                font_data, dict) else None
            if isinstance(textures, list):
                for item in textures:
                    if not isinstance(item, dict):
                        continue
                    rel = item.get("path")
                    if not (isinstance(rel, str) and rel.startswith("glyph-")
                            and rel.endswith(".png")):
                        continue
                    stem = rel[len("glyph-"):-4]
                    if not stem.isdigit():
                        continue
                    code = int(stem)
                    if code < 0 or code > 0xFF:
                        continue
                    offset = (0x110 + code) * 128
                    # fontbuffer is 57008 bytes; unsupported tiles fall back to
                    # the original glyph rather than failing the whole category.
                    if offset + 128 > 57008:
                        continue
                    src_path = _contained_pack_file(font_dir, rel, args.pack)
                    if src_path is None:
                        continue
                    add_entry("hd-font", "fontbuffer", offset, "I4", 16, 16,
                              src_path, intensity=False)

    # 4. SV test card uses one square authored image split top/bottom in RT64.
    if "hd-menu" in categories:
        test_card = _contained_pack_file(
            args.pack / "hd-menu", "transitions/sv-test-card.png", args.pack)
        if test_card is not None:
            for symbol, half in (
                ("img_menu_test_card_top_rgba16__png", "top"),
                ("img_menu_test_card_bottom_rgba16__png", "bottom"),
            ):
                add_entry("hd-menu", symbol, 0, "RGBA16", 64, 32, test_card,
                          crop_half=half)

    unique = sorted(entries, key=lambda e: (
        categories.index(e["category"]), e["asset"], e["offset"]))

    manifest = {
        "format": "sssvnx-hd-textures",
        "version": 1,
        "entries": unique,
    }
    (out_root / "manifest.json").write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    by_cat = {}
    for entry in unique:
        by_cat[entry["category"]] = by_cat.get(entry["category"], 0) + 1
    print("SSSV_NATIVE_HD_PACK entries=%d categories=%s skipped=%d out=%s" % (
        len(unique), ",".join(f"{k}:{v}" for k, v in sorted(by_cat.items())),
        len(skipped), out_root))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
