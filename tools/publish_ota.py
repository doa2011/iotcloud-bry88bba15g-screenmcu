#!/usr/bin/env python3
"""Publish a verified SWM34S G3 screen MCU image directly to phicomm OTA.

There is one current pointer and immutable commit-addressed image objects.
No GitHub Release, Pages mirror, domestic cache, or stable/beta/dev channel
is used by this publisher.
"""
import argparse
import hashlib
import json
import os
import re
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ACCOUNT_ID = "80aaa47452af8c1cbb774ac2a9a2f8e9"
BUCKET = "phicomm-ota"
PREFIX = "g3/screen-mcu"
PUBLIC_BASE = "https://phicomm.fjrcn.com"
EXPECTED_SIZE = 421888
APPLICATION_BASE = 0x14000
APPLICATION_LIMIT = 0x67000


def validate_artifacts(image_path, manifest_path, source_sha, run_id, run_created_at):
    image = Path(image_path).read_bytes()
    build = json.loads(Path(manifest_path).read_text(encoding="utf-8"))
    source = build.get("source")
    if not isinstance(source, dict):
        raise ValueError("build manifest has no source identity")
    commit = source.get("commit")
    version = source.get("version")
    if not isinstance(source_sha, str) or not re.fullmatch(r"[0-9a-f]{40}", source_sha):
        raise ValueError("workflow source SHA must be a full Git commit")
    if commit != source_sha or source.get("dirty") is not False:
        raise ValueError("MCU image is not built from the exact clean CI commit")
    if not isinstance(version, str) or not re.fullmatch(r"[A-Za-z0-9._+-]{1,64}", version):
        raise ValueError("invalid MCU firmware version")
    if build.get("target") != "BRY88BBA15G-screen":
        raise ValueError("unexpected MCU target")
    if build.get("installable") is not True or build.get("recovery_only") is True:
        raise ValueError("MCU build has not passed its installation gate")
    if build.get("application_base") != APPLICATION_BASE or build.get("application_limit") != APPLICATION_LIMIT:
        raise ValueError("MCU application layout differs from the verified BRY88BBA15G layout")
    if len(image) != EXPECTED_SIZE or build.get("size") != EXPECTED_SIZE:
        raise ValueError(f"screen_firmware.bin must be exactly {EXPECTED_SIZE} bytes")
    digest = hashlib.sha256(image).hexdigest()
    if build.get("sha256") != digest:
        raise ValueError("build manifest SHA-256 does not match screen_firmware.bin")
    if not str(run_id).isdigit() or int(run_id) <= 0:
        raise ValueError("invalid successful CI run id")
    if not isinstance(run_created_at, str) or not run_created_at:
        raise ValueError("missing successful CI run timestamp")
    path = f"/{PREFIX}/{commit}/screen_firmware.bin"
    published = {
        "schema": 1,
        "model": "BRY88BBA15G",
        "component": "screen-mcu",
        "target": "BRY88BBA15G-screen",
        "version": version,
        "commit": commit,
        "run_id": int(run_id),
        "built_at": run_created_at,
        "installable": True,
        "application_base": APPLICATION_BASE,
        "application_limit": APPLICATION_LIMIT,
        "size": len(image),
        "sha256": digest,
        "path": path,
        "url": PUBLIC_BASE + path,
        "build_manifest_sha256": hashlib.sha256(Path(manifest_path).read_bytes()).hexdigest(),
    }
    encoded = (json.dumps(published, ensure_ascii=False, sort_keys=True, separators=(",", ":")) + "\n").encode()
    return image, published, encoded


def api_object(key, method="GET", body=None, token=None, missing_ok=False):
    if token is None:
        token = os.environ.get("CLOUDFLARE_API_TOKEN")
    if not token:
        raise RuntimeError("CLOUDFLARE_API_TOKEN is missing; add it to the signed-ota-production environment")
    url = (f"https://api.cloudflare.com/client/v4/accounts/{ACCOUNT_ID}/r2/buckets/"
           f"{BUCKET}/objects/{urllib.parse.quote(key, safe='')}")
    headers = {"Authorization": "Bearer " + token}
    if body is not None:
        headers["Content-Type"] = "application/octet-stream"
    request = urllib.request.Request(url, data=body, method=method, headers=headers)
    try:
        with urllib.request.urlopen(request, timeout=90) as response:
            data = response.read()
            if method == "GET":
                return data
            result = json.loads(data)
            if not result.get("success"):
                raise RuntimeError("Cloudflare R2 object write failed: " + str(result.get("errors")))
            return result
    except urllib.error.HTTPError as error:
        if missing_ok and error.code == 404:
            return None
        detail = error.read().decode("utf-8", "replace")
        raise RuntimeError(f"Cloudflare R2 {method} failed (HTTP {error.code}): {detail}") from None


def put_immutable(key, body, token=None):
    existing = api_object(key, token=token, missing_ok=True)
    if existing is not None:
        if existing != body:
            raise ValueError("immutable OTA object already exists with different bytes: " + key)
        return
    api_object(key, "PUT", body, token=token)
    if api_object(key, token=token) != body:
        raise ValueError("R2 readback mismatch: " + key)


def public_get(url):
    request = urllib.request.Request(url, headers={
        "Accept-Encoding": "identity",
        "Cache-Control": "no-cache",
        "User-Agent": "phicomm-screen-mcu-publisher",
    })
    with urllib.request.urlopen(request, timeout=90) as response:
        if response.status != 200:
            raise RuntimeError("OTA server readback failed: " + url)
        cache_control = response.headers.get("Cache-Control", "").lower()
        if "no-store" not in cache_control:
            raise RuntimeError("OTA server is caching the G3 MCU object: " + url)
        return response.read(), response.headers


def publish(image_path, manifest_path, source_sha, run_id, run_created_at):
    image, pointer, pointer_bytes = validate_artifacts(
        image_path, manifest_path, source_sha, run_id, run_created_at)
    token = os.environ.get("CLOUDFLARE_API_TOKEN")
    if not token:
        raise RuntimeError("CLOUDFLARE_API_TOKEN is missing; add it to the signed-ota-production environment")
    latest_key = f"{PREFIX}/latest.json"
    current_bytes = api_object(latest_key, token=token, missing_ok=True)
    if current_bytes:
        current = json.loads(current_bytes)
        if int(current.get("run_id", 0)) > int(run_id):
            print("A newer successful CI run is already published; refusing to roll back OTA latest.")
            return current
        if current.get("commit") == source_sha and current.get("sha256") == pointer["sha256"]:
            print("This exact MCU build is already published to OTA.")
            return current
    asset_key = f"{PREFIX}/{source_sha}/screen_firmware.bin"
    put_immutable(asset_key, image, token)
    # Verify the public immutable image before moving the single latest pointer.
    public_image, image_headers = public_get(PUBLIC_BASE + pointer["path"])
    if len(public_image) != len(image) or hashlib.sha256(public_image).hexdigest() != pointer["sha256"]:
        raise ValueError("public OTA image size/SHA-256 verification failed")
    if int(image_headers.get("Content-Length", "-1")) != len(image):
        raise ValueError("public OTA image Content-Length mismatch")
    api_object(latest_key, "PUT", pointer_bytes, token)
    if api_object(latest_key, token=token) != pointer_bytes:
        raise ValueError("R2 latest manifest readback mismatch")
    public_pointer, pointer_headers = public_get(PUBLIC_BASE + "/" + latest_key)
    if public_pointer != pointer_bytes:
        raise ValueError("public OTA latest manifest differs from the uploaded pointer")
    if int(pointer_headers.get("Content-Length", "-1")) != len(pointer_bytes):
        raise ValueError("public OTA latest manifest Content-Length mismatch")
    print("Published directly to", PUBLIC_BASE + "/" + latest_key)
    print("Firmware:", pointer["version"], pointer["commit"])
    print("Size:", pointer["size"], "SHA-256:", pointer["sha256"])
    return pointer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument("--manifest", required=True, type=Path)
    args = parser.parse_args()
    publish(args.image, args.manifest,
            os.environ.get("SOURCE_SHA", ""),
            os.environ.get("SOURCE_RUN_ID", ""),
            os.environ.get("SOURCE_RUN_CREATED_AT", ""))


if __name__ == "__main__":
    main()
