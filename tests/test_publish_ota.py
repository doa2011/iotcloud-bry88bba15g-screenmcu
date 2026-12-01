import hashlib
import json
import tempfile
import unittest
from pathlib import Path

from tools.publish_ota import validate_artifacts, EXPECTED_SIZE


class PublishOtaTests(unittest.TestCase):
    def fixture(self, root):
        image = b"\x5a" * EXPECTED_SIZE
        commit = "a" * 40
        manifest = {
            "source": {"version": "0.0.0-aaaaaa", "commit": commit, "dirty": False},
            "target": "BRY88BBA15G-screen",
            "installable": True,
            "recovery_only": False,
            "application_base": 0x14000,
            "application_limit": 0x67000,
            "size": len(image),
            "sha256": hashlib.sha256(image).hexdigest(),
        }
        image_path = root / "screen_firmware.bin"
        manifest_path = root / "manifest.json"
        image_path.write_bytes(image)
        manifest_path.write_text(json.dumps(manifest))
        return image_path, manifest_path, commit

    def test_builds_one_direct_latest_pointer_without_channel(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            image, manifest, commit = self.fixture(root)
            data, pointer, encoded = validate_artifacts(image, manifest, commit, "123", "2026-12-01T03:00:00Z")
            self.assertEqual(len(data), EXPECTED_SIZE)
            self.assertEqual(pointer["path"], f"/g3/screen-mcu/{commit}/screen_firmware.bin")
            self.assertEqual(pointer["url"], "https://phicomm.fjrcn.com" + pointer["path"])
            self.assertNotIn("channel", pointer)
            self.assertNotIn("stable", pointer)
            self.assertNotIn("beta", pointer)
            self.assertNotIn("dev", pointer)
            self.assertEqual(json.loads(encoded), pointer)

    def test_rejects_wrong_target_gate_layout_size_and_digest(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            image, manifest, commit = self.fixture(root)
            original = json.loads(manifest.read_text())
            for change in (
                {"target": "wrong"},
                {"installable": False},
                {"application_base": 0},
                {"application_limit": 0},
                {"sha256": "0" * 64},
            ):
                bad = dict(original, **change)
                manifest.write_text(json.dumps(bad))
                with self.subTest(change=change), self.assertRaises(ValueError):
                    validate_artifacts(image, manifest, commit, "123", "2026-12-01T03:00:00Z")
            manifest.write_text(json.dumps(original))
            image.write_bytes(b"x" * (EXPECTED_SIZE - 1))
            with self.assertRaises(ValueError):
                validate_artifacts(image, manifest, commit, "123", "2026-12-01T03:00:00Z")

    def test_rejects_dirty_or_wrong_source_commit(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            image, manifest, commit = self.fixture(root)
            original = json.loads(manifest.read_text())
            original["source"]["dirty"] = True
            manifest.write_text(json.dumps(original))
            with self.assertRaisesRegex(ValueError, "exact clean CI commit"):
                validate_artifacts(image, manifest, commit, "123", "2026-12-01T03:00:00Z")
            original["source"]["dirty"] = False
            manifest.write_text(json.dumps(original))
            with self.assertRaisesRegex(ValueError, "exact clean CI commit"):
                validate_artifacts(image, manifest, "b" * 40, "123", "2026-12-01T03:00:00Z")


if __name__ == "__main__":
    unittest.main()
