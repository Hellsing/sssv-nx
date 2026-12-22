"""Unit checks for the optional HD pack converter and a converted local pack."""
from __future__ import annotations

import hashlib
import importlib.util
import json
import pathlib
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
CONVERTED = REPO / "out" / "native" / "evidence" / "s66" / "hd-pack"


def load_converter():
    spec = importlib.util.spec_from_file_location(
        "convert_hd_pack_tool", TOOLS / "convert_hd_pack.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class HdPackToolTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tool = load_converter()

    def test_integer_and_aspect_preserving_scale_rules(self):
        choose = self.tool.choose_scale
        self.assertEqual(choose(32, 32, 1024, 1024), 32)
        self.assertEqual(choose(64, 64, 256, 256), 4)
        self.assertEqual(choose(16, 16, 256, 256), 16)
        self.assertEqual(choose(256, 128, 1774, 887), 4)
        self.assertEqual(choose(320, 240, 2560, 1920), 4)
        self.assertIsNone(choose(32, 128, 1024, 1024))
        self.assertEqual(choose(32, 32, 4096, 4096), 4)
        self.assertIsNone(choose(0, 32, 64, 64))

    def test_intensity_replication_and_shape(self):
        tool = self.tool
        pixels = bytes([
            10, 10, 10, 255,
            200, 200, 200, 255,
            45, 45, 45, 45,
        ])
        image = tool.RgbaImage(3, 1, pixels)
        out = tool.intensity_to_rgba(image)
        self.assertEqual(out.pixels, bytes([
            10, 10, 10, 10,
            200, 200, 200, 200,
            45, 45, 45, 45,
        ]))
        cropped = tool.crop_half(tool.RgbaImage(1, 4, bytes(range(16))), "top")
        self.assertEqual((cropped.width, cropped.height), (1, 2))
        self.assertEqual(cropped.pixels, bytes(range(8)))
        bottom = tool.crop_half(tool.RgbaImage(1, 4, bytes(range(16))), "bottom")
        self.assertEqual(bottom.pixels, bytes(range(8, 16)))
        premultiplied = tool.intensity_to_rgba(
            tool.RgbaImage(1, 1, bytes([200, 10, 10, 128])))
        self.assertEqual(premultiplied.pixels, bytes([100, 100, 100, 100]))

    @unittest.skipUnless(getattr(load_converter(), "xxhash", None) is not None,
                         "xxhash not installed in this interpreter")
    def test_native_and_sprite_hash_vectors_and_bounds(self):
        tool = self.tool
        self.assertEqual(
            tool.native_hash(bytes(range(32)), 32, 2, "I4"),
            "c3bcd9defc9e1b5c")
        self.assertEqual(
            tool.native_hash(bytes(range(32)), 8, 2, "RGBA16"),
            "0dd7fac40c595cda")
        self.assertIsNone(tool.native_hash(bytes(range(31)), 32, 2, "I4"))
        self.assertIsNone(tool.native_hash(bytes(range(32)), 32, 2, "BAD"))
        # Row bytes not a multiple of 8 cannot be TMEM-swizzled exactly.
        self.assertIsNone(tool.native_hash(bytes(8), 1, 1, "I4"))
        self.assertEqual(tool.sprite_hash(bytes([1, 2, 3, 4]), 2, 1),
                         "11bae1dddbb6d469")
        self.assertIsNone(tool.sprite_hash(bytes([1, 2, 3]), 2, 1))

    def test_level_object_images_map_to_runtime_segment5_buffer(self):
        tool = self.tool
        raw = bytes(range(64))
        record = {
            "symbol": "img_levels_SMASHING_START_silicon_valley_sign_D_05004210_8D470_D_05004210_8D470__rgba16__png",
            "vma": 0x05004210,
            "path": "img/levels/SMASHING_START/silicon_valley_sign.D_05004210_8D470",
        }
        asset, offset, probe = tool.runtime_asset_mapping(record, raw)
        self.assertEqual(asset, "gfxspecific")
        self.assertEqual(offset, 0x4210)
        self.assertEqual(probe, raw[:32])
        # Non-segment-5 images keep their static asset identity and no probe.
        asset, offset, probe = tool.runtime_asset_mapping(
            {"symbol": "img_static_rgba16__png", "vma": 0x04000630,
             "path": "img/static"}, raw)
        self.assertEqual((asset, offset, probe),
                         ("img_static_rgba16__png", 0, None))
        # Actor images with a segment-5 VMA draw via their static symbol.
        actor = {
            "symbol": "img_actors_dan_dan1_rgba16__png",
            "vma": 0x05005000,
            "path": "img/actors/dan/dan1",
        }
        asset, offset, probe = tool.runtime_asset_mapping(actor, raw)
        self.assertEqual((asset, offset, probe),
                         (actor["symbol"], 0, None))
        # A segment-5 image without a full 32-byte probe is not mapped.
        asset, offset, probe = tool.runtime_asset_mapping(
            record, raw[:31])
        self.assertEqual((asset, offset, probe),
                         (record["symbol"], 0, None))

    def test_pack_hash_paths_are_contained_and_cleanup_is_scoped(self):
        tool = self.tool
        with tempfile.TemporaryDirectory() as td:
            base = pathlib.Path(td)
            pack = base / "Textures"
            category = pack / "hd-world"
            category.mkdir(parents=True)
            (category / "ok.png").write_bytes(b"ok")
            (base / "outside.png").write_bytes(b"outside")
            manifest = {
                "textures": [
                    {"path": "ok.png", "hashes": {"rt64": "AA"}},
                    {"path": "../outside.png", "hashes": {"rt64": "BB"}},
                    {"path": "C:/outside.png", "hashes": {"rt64": "CC"}},
                    {"path": "/outside.png", "hashes": {"rt64": "DD"}},
                    {"path": "nested/../../outside.png",
                     "hashes": {"rt64": "EE"}},
                ]
            }
            (category / "rt64.json").write_text(
                json.dumps(manifest), encoding="utf-8")
            found = tool.read_pack_hashes(pack, ("hd-world",))
            self.assertEqual(set(found), {"aa"})
            self.assertEqual(found["aa"][0][1], "ok.png")

            out = base / "out"
            owned = out / "hd-world" / "stale.png"
            owned.parent.mkdir(parents=True)
            owned.write_bytes(b"stale")
            keep = out / "user-note.txt"
            keep.write_text("keep", encoding="utf-8")
            tool.clean_output_categories(out)
            self.assertFalse((out / "hd-world").exists())
            self.assertTrue(keep.is_file())

            # Malformed rt64.json is ignored rather than crashing.
            (category / "rt64.json").write_text("{bad json", encoding="utf-8")
            self.assertEqual(tool.read_pack_hashes(pack, ("hd-world",)), {})

            # Trailing dots/spaces and non-PNG inputs are rejected by guards.
            fake_png = base / "fake.png"
            fake_png.write_bytes(tool.PNG_SIGNATURE + b"\x00\x00\x00\x0dIHDR" +
                                 (9000).to_bytes(4, "big") +
                                 (16).to_bytes(4, "big"))
            with self.assertRaises(ValueError):
                tool.png_dimensions(fake_png)
            fake_png.write_bytes(b"not a png")
            with self.assertRaises(ValueError):
                tool.png_dimensions(fake_png)
            (category / "ok.png").write_bytes(b"ok")
            self.assertEqual(tool._contained_pack_file(
                category, "ok.png", pack), (category / "ok.png").resolve())
            self.assertIsNone(tool._contained_pack_file(
                category, "ok.png. ", pack))

    @unittest.skipUnless((CONVERTED / "manifest.json").is_file(),
                         "local converted HD pack not present")
    def test_converted_pack_manifest_and_files(self):
        manifest = json.loads((CONVERTED / "manifest.json").read_text())
        self.assertEqual(manifest["format"], "sssvnx-hd-textures")
        self.assertEqual(manifest["version"], 1)
        entries = manifest["entries"]
        self.assertGreater(len(entries), 80)
        seen_sources = set()
        seen_files = set()
        total = 0
        for entry in entries:
            source_key = (entry["asset"], entry["offset"])
            self.assertNotIn(source_key, seen_sources)
            seen_sources.add(source_key)
            self.assertNotIn(entry["file"], seen_files)
            seen_files.add(entry["file"])
            path = CONVERTED / entry["file"]
            self.assertTrue(path.is_file(), entry["file"])
            data = path.read_bytes()
            self.assertEqual(hashlib.sha256(data).hexdigest(), entry["sha256"])
            self.assertEqual(entry["width"] % entry["source_width"], 0)
            self.assertEqual(entry["height"] % entry["source_height"], 0)
            self.assertLessEqual(entry["width"], 2048)
            self.assertLessEqual(entry["height"], 2048)
            total += entry["width"] * entry["height"] * 4
        self.assertLessEqual(total, 64 * 1024 * 1024)
        categories = {e["category"] for e in entries}
        self.assertEqual(categories,
                         {"hd-world", "hd-hud", "hd-menu", "hd-title", "hd-font"})
        by_asset = {(e["category"], e["asset"], e["offset"]): e
                    for e in entries}
        top = by_asset[("hd-menu", "img_menu_test_card_top_rgba16__png", 0)]
        bottom = by_asset[("hd-menu", "img_menu_test_card_bottom_rgba16__png", 0)]
        self.assertEqual((top["width"], top["height"]), (1024, 512))
        self.assertEqual((bottom["width"], bottom["height"]), (1024, 512))
        logo = by_asset[("hd-title", "D_80302E88", 0x50000)]
        self.assertEqual((logo["width"], logo["height"]), (1024, 512))
        for entry in entries:
            if entry["asset"] == "fontbuffer":
                self.assertLessEqual(entry["offset"] + 128, 57008)
            if entry["asset"] in ("D_80302E88", "gfxspecific"):
                probe = entry.get("source_probe", "")
                self.assertEqual(len(probe), 64)
                int(probe, 16)
        probed = [e for e in entries if e["asset"] == "D_80302E88"]
        self.assertEqual(len(probed), 2,
                         "title logo and menu trademark carry source probes")
        segment5 = [e for e in entries if e["asset"] == "gfxspecific"]
        self.assertEqual(
            sorted((e["offset"], e["format"], e["source_width"],
                    e["source_height"]) for e in segment5),
            [(0x4210, "rgba16", 32, 32), (0x4A10, "rgba16", 32, 32)],
            "Smashing Start signposts map to runtime segment-5 buffer offsets")
        referenced = {e["file"] for e in entries}
        on_disk = {p.relative_to(CONVERTED).as_posix()
                   for p in CONVERTED.rglob("*.png")}
        self.assertEqual(on_disk, referenced,
                         "no orphan PNG files in converted pack")


if __name__ == "__main__":
    unittest.main()
