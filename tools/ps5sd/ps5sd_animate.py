#!/usr/bin/env python3
"""Pip's animated clip on PS5SD, unattended:

1. wait for a running batch (its log says "done");
2. FLUX.3 Klein makes a 16:9 start frame (Pip with his balloons over the sea);
3. switch to Wan 2.2 TI2V 5B and animate that frame (image to video, 1280x704, 33 frames);
4. save the WebM, then switch back to the model that was loaded before.

    ps5sd_animate.py WAIT_FOR_LOG OUTDIR

Same address and key as ps5sd_batch.py ($PS5SD_URL, ~/.config/ps5sd/key).
"""
import base64
import importlib.util
import io
import sys
import time
from pathlib import Path

here = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("ps5sd_batch", here / "ps5sd_batch.py")
B = importlib.util.module_from_spec(spec)
spec.loader.exec_module(B)

W, H = 1280, 704
IMAGE_MODEL_HINT = "flux3"
VIDEO_MODEL = "wan22-ti2v-5b"
KEYFRAME = ("A wide 16:9 game scene, a small chubby orange baby dragon with a cream belly, plum-purple wings and "
            "plum horns, big friendly eyes, flying in the center of the frame holding the strings of two shiny red "
            "balloons above its head, a bright sky with soft fluffy clouds and a calm sparkling sea below, a distant "
            "castle on a cliff on the horizon, plenty of open sky around the dragon, stylized hand-painted fantasy "
            "game art, soft rounded chunky shapes, warm storybook colors, gentle bevels, clean readable silhouette")
MOTION = ("The chubby orange baby dragon gently flaps its purple wings and bobs up and down in the air while holding "
          "the strings of two red balloons that sway in the breeze, soft clouds drift slowly behind, the calm sea "
          "sparkles below, static camera, smooth gentle cartoon animation, stylized hand-painted fantasy art")


def log(out, msg):
    B.log(out, msg)


def wait_job(out, jid, what, every=20):
    while True:
        time.sleep(every)
        try:
            j = B.call("GET", f"/sdcpp/v1/jobs/{jid}", timeout=300)
        except Exception as e:
            log(out, f"{what}: poll failed ({e}); retrying")
            continue
        st = j.get("status")
        if st in ("queued", "generating"):
            p = j.get("progress") or {}
            log(out, f"{what}: {st} {p.get('stage', '')} {p.get('completed', '')}/{p.get('total', '')}")
            continue
        if st != "completed":
            raise SystemExit(f"{what}: {st} {j.get('error')}")
        return j


def models():
    m = B.call("GET", "/ps5sd/v1/app/models", timeout=60)
    return m


def switch(out, model_id):
    try:
        B.call("POST", "/ps5sd/v1/app/models/active", {"id": model_id}, timeout=120)
    except B.urllib.error.HTTPError as e:
        if e.code != 409:
            raise
        log(out, "a switch is already running; waiting")
    for _ in range(180):                      # up to 30 minutes
        time.sleep(10)
        try:
            m = models()
        except Exception:
            continue
        if m.get("load_error") and not m.get("switching"):
            raise SystemExit(f"{model_id} did not load: {m['load_error']}")
        if m.get("loaded") == model_id and not m.get("switching"):
            log(out, f"loaded {model_id}")
            return
    raise SystemExit(f"{model_id} did not load")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    wait_log, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    log(out, "waiting for the batch to finish")
    while "done" not in (wait_log.read_text() if wait_log.exists() else ""):
        time.sleep(20)
    before = models().get("loaded")
    log(out, f"batch done; loaded model: {before}")
    if not str(before).startswith(IMAGE_MODEL_HINT):
        switch(out, "flux3-klein-q4")

    # 1. the start frame
    r = B.call("POST", "/sdcpp/v1/img_gen", {"prompt": KEYFRAME, "width": W, "height": H, "seed": 501, "batch_count": 1})
    log(out, f"start frame queued: {r['id']}")
    j = wait_job(out, r["id"], "start frame")
    png = base64.b64decode(j["result"]["images"][0]["b64_json"])
    (out / "pip_keyframe_s501.png").write_bytes(png)
    log(out, "saved pip_keyframe_s501.png")

    # 2. animate it with Wan 2.2
    switch(out, VIDEO_MODEL)
    body = {"prompt": MOTION, "width": W, "height": H, "video_frames": 33, "output_format": "webm",
            "init_image": "data:image/png;base64," + base64.b64encode(png).decode(), "seed": 601}
    r = B.call("POST", "/sdcpp/v1/vid_gen", body, timeout=120)
    log(out, f"video queued: {r['id']}")
    j = wait_job(out, r["id"], "video", every=30)
    res = j["result"]
    (out / "pip_flight.webm").write_bytes(base64.b64decode(res["b64_json"]))
    log(out, f"saved pip_flight.webm ({res.get('frame_count')} frames at {res.get('fps')} fps)")

    # 3. leave the console as it was
    if before and before != VIDEO_MODEL:
        switch(out, before)
    log(out, "done")


if __name__ == "__main__":
    main()
