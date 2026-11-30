#!/usr/bin/env python3
"""Export only verified successful push builds. No signing or production promotion."""
import base64, hashlib, json, os, re, subprocess, tempfile
from pathlib import Path

def gh(*args):
    return subprocess.check_output(["gh",*args], text=True)
def api(path):
    return json.loads(gh("api",path))
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
def require(test,msg):
    if not test: raise ValueError(msg)
def main():
    repo=os.environ["GITHUB_REPOSITORY"]
    kind=os.environ["EXPORT_KIND"]
    branch=os.environ["EXPORT_BRANCH"]
    workflow=os.environ["EXPORT_WORKFLOW"]
    artifact=os.environ["EXPORT_ARTIFACT"]
    run_id=os.environ.get("SOURCE_RUN_ID","")
    if not run_id:
        runs=json.loads(gh("api","--method","GET",f"repos/{repo}/actions/workflows/{workflow}/runs","-f",f"branch={branch}","-f","event=push","-f","status=success","-f","per_page=10"))["workflow_runs"]
        if not runs:
            print("No successful approved push build"); return
        run_id=str(runs[0]["id"])
    require(run_id.isdecimal(),"invalid run id")
    run=api(f"repos/{repo}/actions/runs/{run_id}")
    sha=run["head_sha"]
    require(re.fullmatch("[a-f0-9]{40}",sha) and run["head_branch"]==branch and run["event"]=="push" and run["status"]=="completed" and run["conclusion"]=="success" and run["path"].split("@")[0]==f".github/workflows/{workflow}" and run["head_repository"]["full_name"]==repo,"unapproved source run")
    tag=f"g3-dev-{kind}-{sha}"
    # Published artifacts are immutable by policy. Never replace an existing release.
    existing=subprocess.run(["gh","release","view",tag,"--repo",repo,"--json","isDraft"],capture_output=True,text=True)
    if existing.returncode==0:
        require(not json.loads(existing.stdout)["isDraft"],"existing incomplete draft requires review")
        print("Already exported",tag); return
    arts=api(f"repos/{repo}/actions/runs/{run_id}/artifacts")["artifacts"]
    matches=[a for a in arts if a["name"]==artifact and not a["expired"]]
    require(len(matches)==1,"expected one unexpired artifact")
    with tempfile.TemporaryDirectory() as work:
        d=Path(work)
        subprocess.run(["gh","run","download",run_id,"--repo",repo,"--name",artifact,"--dir",work],check=True)
        if kind=="mcu":
            b=d/"screen_firmware.bin"; m=d/"manifest.json"
            info=json.loads(m.read_text())
            require(info["source"]["commit"]==sha and not info["source"]["dirty"] and info["target"]=="BRY88BBA15G-screen" and info["installable"] is True and not info["recovery_only"] and b.stat().st_size==421888 and info["sha256"]==digest(b),"MCU identity/size/hash mismatch")
            version=info["source"]["version"]; lock=None; frontend=None
            sums=d/"SHA256SUMS"
        else:
            b=d/"daikin_BRY88BBA15G.ota.bin.raw"; m=d/"manifest-daikin-g3.json"
            info=json.loads(m.read_text()); v=info["variants"]["auto"]["version"]
            require(info["hardware_model"]=="BRY88BBA15G" and info["firmware_variant"]=="full" and v["git_commit"]==sha and not v["dirty"] and 32<=b.stat().st_size<=0x1e0000,"ESP32 identity/size mismatch")
            version=v["version"]
            lock=json.loads(base64.b64decode(api(f"repos/{repo}/contents/screen-source.lock.json?ref={sha}")["content"]))
            frontend=json.loads(base64.b64decode(api(f"repos/{repo}/contents/frontend.lock.json?ref={sha}")["content"]))
            require(lock["repository"]=="doa2011/iotcloud-bry88bba15g-screenmcu" and re.fullmatch("[a-f0-9]{40}",lock["commit"]),"unexpected MCU dependency")
            require(info["frontend"]["commit"]==frontend["commit"] and info["frontend"]["sha256"]==frontend["sha256"],"frontend mismatch")
            sums=d/"SHA256SUMS-daikin-g3"
        require(re.fullmatch(r"[A-Za-z0-9._+-]{1,64}",version),"bad version")
        listed={line.split()[1].lstrip("*"):line.split()[0] for line in sums.read_text().splitlines() if len(line.split())==2}
        require(listed.get(b.name)==digest(b) and listed.get(m.name)==digest(m),"artifact checksums mismatch")
        meta={"schema":1,"kind":kind,"repository":repo,"commit":sha,"version":version,"run_id":int(run_id),"created_at":run["created_at"],"artifact_id":matches[0]["id"],"artifact_digest":matches[0].get("digest"),"file":b.name,"size":b.stat().st_size,"sha256":digest(b),"screen_lock":lock,"frontend_lock":frontend}
        p=d/"g3-export.json";p.write_text(json.dumps(meta,indent=2)+"\n")
        # No secret, no raw online OTA. Publish only selected validated binaries.
        subprocess.run(["gh","release","create",tag,str(b),str(m),str(p),"--repo",repo,"--target",sha,"--draft","--prerelease","--title",f"G3 dev {kind} {version}","--notes",f"Verified push CI: https://github.com/{repo}/actions/runs/{run_id}. Dev candidate; hardware validation pending. ESP32 raw is download-only."],check=True)
        subprocess.run(["gh","release","edit",tag,"--repo",repo,"--draft=false","--prerelease","--latest=false"],check=True)
        print("Exported",tag,meta["sha256"])
if __name__=="__main__": main()
