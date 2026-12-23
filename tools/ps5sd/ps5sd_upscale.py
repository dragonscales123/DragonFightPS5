#!/usr/bin/env python3
"""Double a picture's size on PS5SD, tile by tile: FLUX.2 Klein repaints each tile sharper, at a size it handles well.

    ps5sd_upscale.py PICTURE OUTDIR MODE [TILE...]

MODE is "ref" (the tile as reference image), "init:S" (image to image at strength S) or "both:S".
Tiles are saved as OUTDIR/tile_<mode>_<n>.png (n = row * 3 + column). Join them with join_tiles.py.
A 4K picture in one go does not work: the model paints a different scene.
Same address and key as ps5sd_batch.py ($PS5SD_URL, ~/.config/ps5sd/key). Load flux2-klein-4b first.
"""
import base64
import io
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ps5sd_batch as B
from ps5sd_animate import wait_job

TW, TH, COLS, ROWS = 1408, 800, 3, 3
PROMPT = ("Redraw this exact picture as a sharp high resolution image, every shape in exactly the same place, same "
          "colors, same lighting, same style: crisp clean ink outlines, clean smooth surfaces, hand-painted cartoon "
          "fantasy game background. Do not add or remove anything.")


def spots(W, H):
    return [(round(c * (W - TW) / (COLS - 1)), round(r * (H - TH) / (ROWS - 1))) for r in range(ROWS) for c in range(COLS)]


def uri(im):
    b = io.BytesIO()
    im.save(b, "PNG")
    return "data:image/png;base64," + base64.b64encode(b.getvalue()).decode()


def main():
    pic, out, mode = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
    want = [int(a) for a in sys.argv[4:]] or range(COLS * ROWS)
    out.mkdir(parents=True, exist_ok=True)
    kind, _, s = mode.partition(":")
    im = Image.open(pic).convert("RGB")
    im = im.resize((im.width * 2, im.height * 2), Image.LANCZOS)
    for n in want:
        x, y = spots(*im.size)[n]
        t = uri(im.crop((x, y, x + TW, y + TH)))
        body = {"prompt": PROMPT, "width": TW, "height": TH, "seed": 911, "batch_count": 1}
        if kind in ("ref", "both"):
            body["ref_images"] = [t]
        if kind in ("init", "both"):
            body.update(init_image=t, strength=float(s))
        what = f"tile_{mode.replace(':', '')}_{n}"
        j = wait_job(out, B.call("POST", "/sdcpp/v1/img_gen", body, timeout=300)["id"], what, every=8)
        (out / f"{what}.png").write_bytes(base64.b64decode(j["result"]["images"][0]["b64_json"]))
        B.log(out, f"saved {what}.png")
    B.log(out, "tiles done")


if __name__ == "__main__":
    main()
