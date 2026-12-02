import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools.g3_dev_export import parse_changed_paths, select_compare_base


class ExportImpactTests(unittest.TestCase):
    def setUp(self):
        self.current = {
            "id": 300, "run_number": 30, "head_sha": "c" * 40,
            "head_branch": "feature/g3-dev",
            "head_repository": {"full_name": "doa2011/test"},
        }

    def run_item(self, run_id, sha, event="push", conclusion="success",
                 branch="feature/g3-dev", repository="doa2011/test"):
        return {
            "id": run_id, "run_number": run_id, "head_sha": sha,
            "head_branch": branch, "event": event,
            "status": "completed", "conclusion": conclusion,
            "head_repository": {"full_name": repository},
        }

    def test_uses_last_exported_successful_build_on_same_branch(self):
        runs = [
            self.run_item(299, "b" * 40),
            self.run_item(298, "a" * 40),
            self.run_item(297, "d" * 40, conclusion="failure"),
            self.run_item(296, "e" * 40, branch="main"),
            self.run_item(295, "f" * 40, event="pull_request"),
        ]
        self.assertEqual(select_compare_base(runs, self.current, {"b" * 40}), ("b" * 40, False))

    def test_unexported_successful_run_is_not_used_as_impact_baseline(self):
        runs = [self.run_item(299, "b" * 40), self.run_item(298, "a" * 40)]
        self.assertEqual(select_compare_base(runs, self.current, set()), ("main", False))

    def test_current_source_sha_is_not_used_as_its_own_base(self):
        runs = [self.run_item(299, "c" * 40), self.run_item(298, "b" * 40)]
        self.assertEqual(select_compare_base(runs, self.current, {"c" * 40, "b" * 40}), ("b" * 40, False))

    def test_first_build_compares_against_main(self):
        self.assertEqual(select_compare_base([], self.current, set()), ("main", False))

    def test_extracts_sorted_changed_paths(self):
        paths, unknown = parse_changed_paths({
            "status": "ahead", "too_large": False,
            "files": [{"filename": "src/z.c"}, {"filename": "protocol/a.h"},
                      {"filename": "src/z.c"}],
        })
        self.assertEqual(paths, ["protocol/a.h", "src/z.c"])
        self.assertFalse(unknown)

    def test_incomplete_compare_fails_closed(self):
        for compare in (
            {"too_large": True, "files": []},
            {"status": "diverged", "files": []},
            {"files": None},
            {"files": [{"filename": f"file-{n}.c"} for n in range(300)]},
        ):
            with self.subTest(compare=compare):
                paths, unknown = parse_changed_paths(compare)
                self.assertEqual(paths, [])
                self.assertTrue(unknown)


if __name__ == "__main__":
    unittest.main()
