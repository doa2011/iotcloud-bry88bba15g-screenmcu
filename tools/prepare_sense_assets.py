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

# The existing on-device bank is 1 MiB. Keep stable IDs and the v1 codec.
DEVICE_BANK_BYTES = 0xff000  # last 4 KiB reserved for MCU ownership journal
SHARED_RGB_BYTES = 480 * 864 * 2 - 244440 - 41472

def hd_scene_bytes(entries):
    """Conservative working sets: cloud variants + one icon + frost + effects."""
    sizes = {i:len(raw) for i,w,h,raw in entries}
    cloud = sum(sizes.get(i,0) for i in range(15,24))
    icon = max((sizes.get(i,0) for i in range(77,121)), default=0)
    frost = sum(sizes.get(i,0) for i in (29,30,31,32,33))
    storm = sum(sizes.get(i,0) for i in (*range(39,46),49,50,51,53,54,64))
    snow = sum(sizes.get(i,0) for i in range(70,75))
    return cloud + icon + frost + max(storm,snow)

def hd_limit(ident, path):
    # Active rendering assets get priority over historical, unused entries.
    if 15 <= ident <= 23: return 216  # clouds
    if ident in (49, 50, 51, 54, 64): return 224  # lightning, wiper, streaks
    if ident in (29, 30): return 160  # frost
    if 39 <= ident <= 45: return 56  # glass droplets
    if 70 <= ident <= 74 or 31 <= ident <= 33: return 56
    if ident == 53: return 40
    if ident in (77, 78, 79, 82, 90, 96, 99, 100, 102, 113, 119): return 144
    if path.startswith("Weather/weather_"): return 80
    return 20

def hd_priority(ident):
    if 15 <= ident <= 23: return 0
    if ident in (77, 78, 79, 82, 90, 96, 99, 100, 102, 113, 119): return 1
    if ident in (49, 50, 51, 54, 64, 29, 30): return 2
    if 39 <= ident <= 45 or 70 <= ident <= 74 or 31 <= ident <= 33 or ident == 53: return 3
    return 4

def hd_pixels(im, side):
    size, raw = convert(im, side)
    # Invisible RGB is immaterial; canonicalize it for lossless RLE savings.
    raw = bytearray(raw)
    for i in range(0, len(raw), 3):
        if not raw[i+2]:
            raw[i:i+2] = b"\x00\x00"
    return size, bytes(raw)

def hd_entries(sources, max_side=480, budget=DEVICE_BANK_BYTES):
    """Budgeted, deterministic promotion from a small compatible base.
    No upscaling, no lossy post-resize coding, no oversized bank image.
    """
    current = {}
    cost = 16 + 20 * len(sources)
    def candidate(ident, im, side):
        (w,h), raw = hd_pixels(im, side)
        return (ident,w,h,raw), min(len(raw), len(rle_pixels(raw)))
    for ident, path, im in sources:
        side = min(max_side, 64 if path.startswith("Weather/weather_") else 20)
        entry, size = candidate(ident, im, side)
        current[ident] = (entry,size)
        cost += size
    if cost > budget or hd_scene_bytes(v[0] for v in current.values()) > SHARED_RGB_BYTES:
        raise ValueError("HD base profile exceeds NOR bank or shared cache")
    # Round-robin resolution levels avoid spending the whole budget on a
    # single cloud; active assets win ties at each level.
    ordered = sorted(sources, key=lambda item: (hd_priority(item[0]), item[0]))
    for level in (32, 48, 64, 80, 96, 128, 144, 160, 192, 216, 224):
        for ident,path,im in ordered:
            side = min(level, hd_limit(ident,path), max_side)
            old, old_cost = current[ident]
            if side <= max(old[1],old[2]) or max(im.size) <= max(old[1],old[2]):
                continue
            entry, new_cost = candidate(ident,im,side)
            if cost-old_cost+new_cost <= budget:
                current[ident] = (entry,new_cost)
                if hd_scene_bytes(v[0] for v in current.values()) <= SHARED_RGB_BYTES:
                    cost += new_cost-old_cost
                else:
                    current[ident] = (old,old_cost)
    return [current[ident][0] for ident,_,_ in sources]

def main():
    from PIL import Image
    import io
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("checkout", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--max-side", type=int, default=None)
    profiles = ap.add_mutually_exclusive_group()
    profiles.add_argument("--device-small", action="store_true", help="Legacy 16 KiB profile")
    profiles.add_argument("--device-hd", action="store_true", help="Budgeted HD profile for shared RGB cache")
    ap.add_argument("--compress", action="store_true", help="Use lossless RLE where smaller; requires async bank reader")
    ap.add_argument("--confirm-local-use", action="store_true", required=True)
    args = ap.parse_args()
    if args.max_side is None:
        args.max_side = 480 if args.device_hd else 160
    if not 16 <= args.max_side <= 480:
        ap.error("max-side must be 16..480")
    lock = json.loads(LOCK.read_text())
    root = args.checkout / lock["source_root"]
    args.output.mkdir(parents=True, exist_ok=True)
    records, entries, sources = [], [], []
    for ident, entry in enumerate(lock["assets"], 1):
        data = (root / entry["path"]).read_bytes()
        verify_blob(data, entry)
        with Image.open(io.BytesIO(data)) as im:
            sources.append((ident,entry["path"],im.convert("RGBA")))
    if args.device_hd:
        entries = hd_entries(sources,args.max_side)
    else:
        for ident,path,im in sources:
            side = args.max_side
            if args.device_small:
                side = min(side,64 if path.startswith("Weather/weather_") else 20)
            (w,h),pixels = convert(im,side)
            entries.append((ident,w,h,pixels))
    for (ident,w,h,pixels),(_,path,im) in zip(entries,sources):
        name = path.replace("/", "__") + ".rgb565a8"
        (args.output / name).write_bytes(pixels)
        records.append(dict(id=ident, source=path, file=name, width=w, height=h,
                            original_width=im.width, original_height=im.height,
                            bytes=len(pixels), crc32=f"{zlib.crc32(pixels):08x}"))
    manifest = dict(schema=1, encoding="RGB565LE+A8", source_commit=lock["commit"],
                    profile="device-hd" if args.device_hd else "device-small" if args.device_small else "custom",
                    total_bytes=sum(r["bytes"] for r in records), assets=records)
    pack = build_pack(entries, args.compress or args.device_hd)
    if (args.device_small or args.device_hd) and len(pack) > DEVICE_BANK_BYTES:
        raise ValueError("device pack exceeds candidate NOR bank")
    manifest['pack_bytes'] = len(pack)
    if args.device_hd:
        manifest['max_scene_decoded_bytes'] = hd_scene_bytes(entries)
        manifest['shared_rgb_bytes'] = SHARED_RGB_BYTES
    manifest['compression'] = 'optional-rle' if args.compress or args.device_hd else 'raw'
    (args.output / "sense.pack").write_bytes(pack)
    (args.output / "manifest.json").write_text(json.dumps(manifest,indent=2)+"\n")
    print(f'{len(records)} assets, {manifest["total_bytes"]} decoded bytes')

if __name__ == "__main__":
    main()
