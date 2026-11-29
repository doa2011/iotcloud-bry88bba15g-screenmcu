#!/usr/bin/env python3
"""Local conversion of a pinned HTC Home checkout; no downloads or redistribution.
Output: LVGL RGB565 + 8-bit alpha (little endian, interleaved), manifest and CRC32.
The output is a developer staging format, not a NOR-flash image.
"""
import argparse
import hashlib
import json
from pathlib import Path
import zlib

LOCK = Path(__file__).with_name("sense-assets.lock.json")

def convert(im, max_side):
    from PIL import Image
    im = im.convert("RGBA")
    im.thumbnail((max_side, max_side), Image.Resampling.LANCZOS)
    out = bytearray()
    for r,g,b,a in im.getdata():
        pixel = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        out.extend((pixel & 255, pixel >> 8, a))
    return im.size, bytes(out)

def verify_blob(data, entry):
    digest = hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()
    if len(data) != entry["bytes"] or digest != entry["git_blob"]:
        raise ValueError("source mismatch: " + entry["path"])

def main():
    from PIL import Image
    import io
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("checkout", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--max-side", type=int, default=160)
    ap.add_argument("--confirm-local-use", action="store_true", required=True)
    args = ap.parse_args()
    if not 16 <= args.max_side <= 480:
        ap.error("max-side must be 16..480")
    lock = json.loads(LOCK.read_text())
    root = args.checkout / lock["source_root"]
    args.output.mkdir(parents=True, exist_ok=True)
    records = []
    for entry in lock["assets"]:
        data = (root / entry["path"]).read_bytes()
        verify_blob(data, entry)
        with Image.open(io.BytesIO(data)) as im:
            (w,h), pixels = convert(im, args.max_side)
        name = entry["path"].replace("/", "__") + ".rgb565a8"
        (args.output / name).write_bytes(pixels)
        records.append(dict(source=entry["path"], file=name, width=w, height=h,
                            bytes=len(pixels), crc32=f"{zlib.crc32(pixels):08x}"))
    manifest = dict(schema=1, encoding="RGB565LE+A8", source_commit=lock["commit"],
                    total_bytes=sum(r["bytes"] for r in records), assets=records)
    (args.output / "manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    print(f'{len(records)} assets, {manifest["total_bytes"]} decoded bytes')

if __name__ == "__main__":
    main()
