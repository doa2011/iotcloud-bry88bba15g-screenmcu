#!/usr/bin/env python3
"""Export only verified successful G3 dev builds and their dependency impact."""
import base64
import hashlib
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path


def gh(*args):
    return subprocess.check_output(["gh", *args], text=True)


def api(path):
    return json.loads(gh("api", path))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(test, msg):
    if not test:
        raise ValueError(msg)


def select_compare_base(runs, current_run, exported_shas):
    """Use the last already-exported successful build on this same dev branch."""
    eligible = [
        item for item in runs
        if item.get("head_sha") != current_run.get("head_sha")
        and item.get("head_sha") in exported_shas
        and item.get("head_branch") == current_run.get("head_branch")
        and item.get("status") == "completed"
        and item.get("conclusion") == "success"
        and item.get("event") in ("push", "workflow_dispatch")
        and (item.get("head_repository") or {}).get("full_name") == current_run.get("head_repository", {}).get("full_name")
    ]
    eligible.sort(key=lambda item: (item.get("run_number", 0), item.get("id", 0)), reverse=True)
    return (eligible[0]["head_sha"] if eligible else "main"), False


def parse_changed_paths(comparison):
    files = comparison.get("files")
    if (comparison.get("too_large") or comparison.get("status") == "diverged"
            or not isinstance(files, list) or len(files) >= 300):
        return [], True
    return sorted({item["filename"] for item in files
                   if isinstance(item, dict) and isinstance(item.get("filename"), str)}), False


def changed_source_paths(repo, kind, workflow, branch, current_run):
    response = json.loads(gh(
        "api", "--method", "GET",
        f"repos/{repo}/actions/workflows/{workflow}/runs",
        "-f", f"branch={branch}", "-f", "per_page=50",
    ))
    prefix = f"g3-dev-{kind}-"
    releases = api(f"repos/{repo}/releases?per_page=100")
    exported_shas = {
        release["tag_name"][len(prefix):]
        for release in releases
        if release.get("tag_name", "").startswith(prefix)
        and release.get("prerelease") and not release.get("draft")
    }
    base, _ = select_compare_base(
        response.get("workflow_runs", []), current_run, exported_shas
    )
    if base == current_run["head_sha"]:
        return [], False, base
    comparison = api(f"repos/{repo}/compare/{base}...{current_run['head_sha']}")
    paths, unknown = parse_changed_paths(comparison)
    return paths, unknown, base


def main():
    repo = os.environ["GITHUB_REPOSITORY"]
    kind = os.environ["EXPORT_KIND"]
    branch = os.environ["EXPORT_BRANCH"]
    workflow = os.environ["EXPORT_WORKFLOW"]
    artifact = os.environ["EXPORT_ARTIFACT"]
    run_id = os.environ.get("SOURCE_RUN_ID", "")

    if not run_id:
        runs = []
        for event in ("push", "workflow_dispatch"):
            response = json.loads(gh(
                "api", "--method", "GET",
                f"repos/{repo}/actions/workflows/{workflow}/runs",
                "-f", f"branch={branch}", "-f", f"event={event}",
                "-f", "status=success", "-f", "per_page=20",
            ))
            runs.extend(response.get("workflow_runs", []))
        if not runs:
            print("No successful approved build")
            return
        run_id = str(max(runs, key=lambda item: item.get("run_number", 0))["id"])

    require(run_id.isdecimal(), "invalid run id")
    run = api(f"repos/{repo}/actions/runs/{run_id}")
    sha = run["head_sha"]
    require(
        re.fullmatch("[a-f0-9]{40}", sha)
        and run["head_branch"] == branch
        and run["event"] in ("push", "workflow_dispatch")
        and run["status"] == "completed"
        and run["conclusion"] == "success"
        and run["path"].split("@")[0] == f".github/workflows/{workflow}"
        and run["head_repository"]["full_name"] == repo,
        "unapproved source run",
    )

    tag = f"g3-dev-{kind}-{sha}"
    existing = subprocess.run(
        ["gh", "release", "view", tag, "--repo", repo, "--json", "isDraft"],
        capture_output=True, text=True,
    )
    if existing.returncode == 0:
        require(not json.loads(existing.stdout)["isDraft"],
                "existing incomplete draft requires review")
        print("Already exported", tag)
        return

    arts = api(f"repos/{repo}/actions/runs/{run_id}/artifacts")["artifacts"]
    matches = [item for item in arts if item["name"] == artifact and not item["expired"]]
    require(len(matches) == 1, "expected one unexpired artifact")

    with tempfile.TemporaryDirectory() as work:
        directory = Path(work)
        subprocess.run(
            ["gh", "run", "download", run_id, "--repo", repo,
             "--name", artifact, "--dir", work],
            check=True,
        )
        if kind == "mcu":
            binary = directory / "screen_firmware.bin"
            manifest = directory / "manifest.json"
            info = json.loads(manifest.read_text())
            require(
                info["source"]["commit"] == sha
                and not info["source"]["dirty"]
                and info["target"] == "BRY88BBA15G-screen"
                and info["installable"] is True
                and not info["recovery_only"]
                and binary.stat().st_size == 421888
                and info["sha256"] == digest(binary),
                "MCU identity/size/hash mismatch",
            )
            version = info["source"]["version"]
            lock = None
            frontend = None
            sums = directory / "SHA256SUMS"
        else:
            binary = directory / "daikin_BRY88BBA15G.ota.bin.raw"
            manifest = directory / "manifest-daikin-g3.json"
            info = json.loads(manifest.read_text())
            version_info = info["variants"]["auto"]["version"]
            require(
                info["hardware_model"] == "BRY88BBA15G"
                and info["firmware_variant"] == "full"
                and version_info["git_commit"] == sha
                and not version_info["dirty"]
                and 32 <= binary.stat().st_size <= 0x1e0000,
                "ESP32 identity/size mismatch",
            )
            version = version_info["version"]
            lock = json.loads(base64.b64decode(
                api(f"repos/{repo}/contents/screen-source.lock.json?ref={sha}")["content"]
            ))
            frontend = json.loads(base64.b64decode(
                api(f"repos/{repo}/contents/frontend.lock.json?ref={sha}")["content"]
            ))
            require(
                lock["repository"] == "doa2011/iotcloud-bry88bba15g-screenmcu"
                and re.fullmatch("[a-f0-9]{40}", lock["commit"]),
                "unexpected MCU dependency",
            )
            require(
                info["frontend"]["commit"] == frontend["commit"]
                and info["frontend"]["sha256"] == frontend["sha256"],
                "frontend mismatch",
            )
            sums = directory / "SHA256SUMS-daikin-g3"

        require(re.fullmatch(r"[A-Za-z0-9._+-]{1,64}", version), "bad version")
        listed = {
            line.split()[1].lstrip("*"): line.split()[0]
            for line in sums.read_text().splitlines()
            if len(line.split()) == 2
        }
        require(
            listed.get(binary.name) == digest(binary)
            and listed.get(manifest.name) == digest(manifest),
            "artifact checksums mismatch",
        )

        paths, impact_unknown, compare_base = changed_source_paths(
            repo, kind, workflow, branch, run
        )
        meta = {
            "schema": 1,
            "kind": kind,
            "repository": repo,
            "commit": sha,
            "branch": branch,
            "version": version,
            "run_id": int(run_id),
            "created_at": run["created_at"],
            "artifact_id": matches[0]["id"],
            "artifact_digest": matches[0].get("digest"),
            "file": binary.name,
            "size": binary.stat().st_size,
            "sha256": digest(binary),
            "screen_lock": lock,
            "frontend_lock": frontend,
            "changed_paths": paths,
            "impact_unknown": impact_unknown,
            "impact_compare_base": compare_base,
            "manual_only": os.environ.get("EXPORT_MANUAL_ONLY") == "true",
        }
        path = directory / "g3-export.json"
        path.write_text(json.dumps(meta, indent=2) + "\n")

        subprocess.run(
            ["gh", "release", "create", tag, str(binary), str(manifest), str(path),
             "--repo", repo, "--target", sha, "--draft", "--prerelease",
             "--title", f"G3 dev {kind} {version}",
             "--notes", f"Verified successful {run['event']} CI: https://github.com/{repo}/actions/runs/{run_id}. Dev candidate; hardware validation pending. ESP32 raw is download-only."],
            check=True,
        )
        subprocess.run(
            ["gh", "release", "edit", tag, "--repo", repo,
             "--draft=false", "--prerelease", "--latest=false"],
            check=True,
        )
        print("Exported", tag, meta["sha256"], "impact_unknown=", impact_unknown)


if __name__ == "__main__":
    main()
