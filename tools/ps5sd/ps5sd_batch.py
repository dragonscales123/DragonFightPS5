#!/usr/bin/env python3
"""Queue image jobs on PS5SD (stable-diffusion.cpp's sd-server on the console) and save the results.

    ps5sd_batch.py PLAN.json OUTDIR            queue every job of the plan, wait, save the images
    ps5sd_batch.py --fetch NAME... OUTDIR      save gallery files by name
    ps5sd_batch.py --gallery N                 list the newest N gallery files

The server's address is read from $PS5SD_URL (http://<console>:7860) and its API key from
~/.config/ps5sd/key (a file only you can read; never put the key in a plan or a command line).
Jobs queue behind whatever the console is already making; nothing running is cancelled.

A plan is a list of jobs:
    [{"name": "icon_a", "prompt": "...", "width": 1024, "height": 1024, "seeds": [11, 12, 13]}]
Each seed is one image. Images are saved as OUTDIR/<name>_s<seed>.png, with a log in OUTDIR/batch.log.
"""
import base64
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

URL = os.environ.get("PS5SD_URL", "").rstrip("/")
KEY_FILE = Path.home() / ".config/ps5sd/key"


def key():
    """The key from ~/.config/ps5sd/key in WSL, or from the same place in a Windows home."""
    import glob
    for f in [KEY_FILE] + [Path(p) for p in glob.glob("/mnt/c/Users/*/.config/ps5sd/key")]:
        if f.is_file():
            return f.read_text(encoding="utf-8-sig").strip()
    sys.exit(f"no API key: put it in {KEY_FILE} (chmod 600), or in .config\\ps5sd\\key in your Windows home")


def call(method, path, body=None, timeout=60):
    data = json.dumps(body).encode() if body is not None else None
    req = urllib.request.Request(URL + path, data=data, method=method)
    req.add_header("Authorization", "Bearer " + key())
    if data is not None:
        req.add_header("Content-Type", "application/json")
    with urllib.request.urlopen(req, timeout=timeout) as r:
        raw = r.read()
    return json.loads(raw) if raw[:1] in (b"{", b"[") else raw


def log(out, msg):
    line = time.strftime("%H:%M:%S ") + msg
    print(line, flush=True)
    if out:
        with open(out / "batch.log", "a") as f:
            f.write(line + "\n")


def run_plan(plan, out):
    queued = []
    for job in plan:
        for seed in job["seeds"]:
            body = {"prompt": job["prompt"], "width": job["width"], "height": job["height"], "seed": seed, "batch_count": 1}
            r = None
            for _ in range(60):
                try:
                    r = call("POST", "/sdcpp/v1/img_gen", body)
                    break
                except urllib.error.HTTPError as e:
                    if e.code == 429:  # queue full: wait for room
                        time.sleep(30)
                        continue
                    raise
            if r is None:
                log(out, f"{job['name']} seed {seed}: the queue stayed full; skipped")
                continue
            queued.append((r["id"], job["name"], seed))
            log(out, f"queued {job['name']} seed {seed}: {r['id']}")
    pending = list(queued)
    while pending:
        time.sleep(20)
        for item in list(pending):
            jid, name, seed = item
            try:
                j = call("GET", f"/sdcpp/v1/jobs/{jid}", timeout=180)
            except Exception as e:  # the console can be busy; try again
                log(out, f"{name} seed {seed}: poll failed ({e}); retrying")
                continue
            st = j.get("status")
            if st in ("queued", "generating"):
                continue
            pending.remove(item)
            if st != "completed":
                log(out, f"{name} seed {seed}: {st} {j.get('error')}")
                continue
            for k, im in enumerate(j["result"]["images"]):
                path = out / f"{name}_s{seed}{'' if k == 0 else '_' + str(k)}.png"
                path.write_bytes(base64.b64decode(im["b64_json"]))
                info = im.get("generation_info", {})
                log(out, f"saved {path.name} ({info.get('width')}x{info.get('height')})")
    log(out, "done")


def main():
    if not URL:
        sys.exit("set PS5SD_URL to the console's address, e.g. http://<console>:7860")
    args = sys.argv[1:]
    if args and args[0] == "--gallery":
        res = call("GET", f"/ps5sd/v1/gallery?limit={int(args[1]) if len(args) > 1 else 10}")
        items = res if isinstance(res, list) else res.get("items", res.get("files", []))
        for g in items:
            print(g.get("name"), g.get("created"), (g.get("prompt") or "")[:70])
        return
    if args and args[0] == "--fetch":
        out = Path(args[-1]); out.mkdir(parents=True, exist_ok=True)
        for n in args[1:-1]:
            (out / n).write_bytes(call("GET", "/ps5sd/v1/gallery/" + urllib.parse.quote(n), timeout=300))
            log(out, f"fetched {n}")
        return
    if len(args) != 2:
        sys.exit(__doc__)
    out = Path(args[1]); out.mkdir(parents=True, exist_ok=True)
    run_plan(json.loads(Path(args[0]).read_text()), out)


if __name__ == "__main__":
    main()
