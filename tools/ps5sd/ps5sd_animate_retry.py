#!/usr/bin/env python3
"""Animate an existing start frame with Wan 2.2 at a smaller size, then load FLUX.3 again.

    ps5sd_animate_retry.py KEYFRAME.png OUTDIR [WIDTH HEIGHT]     (832 x 480 by default)

The 1280 x 704 run ran out of memory while decoding the video (std::bad_alloc after the last
step); 832 x 480 is the other size PS5SD's notes measured clean from a picture.
"""
import base64
import importlib.util
import io
import sys
from pathlib import Path

from PIL import Image

here = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("ps5sd_animate", here / "ps5sd_animate.py")
A = importlib.util.module_from_spec(spec)
spec.loader.exec_module(A)
B = A.B


def main():
    if len(sys.argv) not in (3, 5):
        sys.exit(__doc__)
    key, out = Path(sys.argv[1]), Path(sys.argv[2])
    w, h = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) == 5 else (832, 480)
    img = Image.open(key).convert("RGB")
    iw, ih = img.size
    cw = min(iw, round(ih * w / h)); ch = min(ih, round(iw * h / w))   # crop to the target aspect, centred
    l, t = (iw - cw) // 2, (ih - ch) // 2
    img = img.crop((l, t, l + cw, t + ch)).resize((w, h), Image.LANCZOS)
    buf = io.BytesIO(); img.save(buf, "PNG")
    if B.call("GET", "/ps5sd/v1/app/models").get("loaded") != A.VIDEO_MODEL:
        A.switch(out, A.VIDEO_MODEL)
    body = {"prompt": A.MOTION, "width": w, "height": h, "video_frames": 33, "output_format": "webm",
            "init_image": "data:image/png;base64," + base64.b64encode(buf.getvalue()).decode(), "seed": 601}
    r = B.call("POST", "/sdcpp/v1/vid_gen", body, timeout=120)
    A.log(out, f"video {w}x{h} queued: {r['id']}")
    try:
        j = A.wait_job(out, r["id"], "video", every=30)
        res = j["result"]
        name = f"pip_flight_{w}x{h}.webm"
        (out / name).write_bytes(base64.b64decode(res["b64_json"]))
        A.log(out, f"saved {name} ({res.get('frame_count')} frames at {res.get('fps')} fps)")
    finally:
        A.switch(out, "flux3-klein-q4")       # leave the console with the image model, as before
        A.log(out, "done")


if __name__ == "__main__":
    main()
