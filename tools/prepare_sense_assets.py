#!/usr/bin/env python3
"""Local conversion of a pinned HTC Home checkout; no downloads or redistribution.
Output: LVGL RGB565 + 8-bit alpha (little endian, interleaved), manifest and CRC32.
The output is a developer staging format, not a NOR-flash image.
"""
import argparse
import hashlib
import json
import struct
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

def rle_pixels(pixels):
    """Runs of 1..255 identical RGB565+A8 pixels, four bytes per run."""
    out = bytearray()
    pos = 0
    while pos < len(pixels):
        value = pixels[pos:pos+3]
        run = 1
        while run < 255 and pos+3*(run+1) <= len(pixels) and pixels[pos+3*run:pos+3*(run+1)] == value:
            run += 1
        out.append(run)
        out += value
        pos += 3*run
    return bytes(out)

def build_pack(entries, compress=False):
    """Stable ID, dimensions, offset, length and CRC32 per sprite."""
    entries = sorted(entries, key=lambda e: e[0])
    if not 1 <= len(entries) <= 120:
        raise ValueError("invalid sprite count")
    directory, payload = bytearray(), bytearray()
    offset = 16 + 20 * len(entries)
    previous = 0
    for ident, w, h, pixels in entries:
        if not previous < ident <= 120 or not (1 <= w <= 480 and 1 <= h <= 480) or len(pixels) != w*h*3:
            raise ValueError("invalid sprite")
        encoded = rle_pixels(pixels) if compress else pixels
        codec = int(len(encoded) < len(pixels))
        if not codec:
            encoded = pixels
        directory += struct.pack("<HHHHIII", ident, w, h, codec, offset, len(encoded), zlib.crc32(pixels))
        payload += encoded
        offset += len(encoded)
        previous = ident
    return struct.pack("<8sIHH", b"IOTSNS01", offset, len(entries), 0) + directory + payload

def main():
    from PIL import Image
    import io
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("checkout", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--max-side", type=int, default=160)
    ap.add_argument("--device-small", action="store_true", help="Experimental small sprite profile for the 16 KiB resident cache")
    ap.add_argument("--compress", action="store_true", help="Use lossless RLE where smaller; requires async bank reader")
    ap.add_argument("--confirm-local-use", action="store_true", required=True)
    args = ap.parse_args()
    if not 16 <= args.max_side <= 480:
        ap.error("max-side must be 16..480")
    lock = json.loads(LOCK.read_text())
    root = args.checkout / lock["source_root"]
    args.output.mkdir(parents=True, exist_ok=True)
    records, entries = [], []
    for ident, entry in enumerate(lock["assets"], 1):
        data = (root / entry["path"]).read_bytes()
        verify_blob(data, entry)
        with Image.open(io.BytesIO(data)) as im:
            side = args.max_side
            if args.device_small:
                # Preserve recognizable icon silhouettes; smaller precipitation sprites.
                side = min(side, 48 if entry['path'].startswith('Weather/weather_') else 24)
            (w,h), pixels = convert(im, side)
        name = entry["path"].replace("/", "__") + ".rgb565a8"
        (args.output / name).write_bytes(pixels)
        entries.append((ident,w,h,pixels))
        records.append(dict(id=ident, source=entry["path"], file=name, width=w, height=h,
                            bytes=len(pixels), crc32=f"{zlib.crc32(pixels):08x}"))
    manifest = dict(schema=1, encoding="RGB565LE+A8", source_commit=lock["commit"],
                    total_bytes=sum(r["bytes"] for r in records), assets=records)
    pack = build_pack(entries, args.compress)
    if args.device_small and len(pack) > 0x100000:
        raise ValueError("device-small pack exceeds candidate read-only bank")
    manifest['pack_bytes'] = len(pack)
    manifest['compression'] = 'optional-rle' if args.compress else 'raw'
    (args.output / "sense.pack").write_bytes(pack)
    (args.output / "manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    print(f'{len(records)} assets, {manifest["total_bytes"]} decoded bytes')

if __name__ == "__main__":
    main()
