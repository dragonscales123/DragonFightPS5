#!/usr/bin/env python3
"""New in-game backdrop candidates on PS5SD: the old painting as a reference image, and from text alone.

    ps5sd_backdrop.py OLD_BACKDROP OUTDIR

Runs the loaded FLUX.3 first, then FLUX.2 Klein, then loads the first model again.
Same address and key as ps5sd_batch.py ($PS5SD_URL, ~/.config/ps5sd/key).
"""
import base64
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ps5sd_batch as B
from ps5sd_animate import models, switch, wait_job

W, H = 1904, 1088          # exactly the old painting's 7:4 shape
STYLE = ("crisp hand-painted fantasy game background art, sharp clean edges, fine clear detail in the stonework, "
         "roof tiles, trees and rocks, vivid storybook colors, bright clear daylight, everything in focus from "
         "foreground to horizon, no people, no creatures, no text")
REF = ("Repaint this same scene in much higher detail, keeping the exact same composition: the same two castles, the "
       "same mountains, the same half-timbered village on the right shore, the same calm blue sea on the lower left, "
       "with the shoreline at the same height. Clear air with only a trace of mist, " + STYLE)
TEXT = ("A wide fantasy coast seen straight on across a calm blue sea. The sea fills the bottom quarter of the picture "
        "with a level shoreline running across. On a green cliff at the left stands a grey stone castle with round "
        "towers and red pennants, on a grassy hill at the right a second castle with blue pointed roofs, below it a "
        "small medieval village of half-timbered houses with red tiled roofs and a wooden pier, dark green pine trees, "
        "tall clear mountains behind, a light blue sky with a few white clouds, " + STYLE)


def main():
    old, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    ref = "data:image/png;base64," + base64.b64encode(old.read_bytes()).decode()
    before = models().get("loaded")
    order = [before] + [m for m in ("flux3-klein-q4", "flux2-klein-4b") if m != before]
    for model in order:
        if not model.startswith("flux"):
            continue
        if models().get("loaded") != model:
            switch(out, model)
        for name, prompt, refs, seed in (("ref", REF, [ref], 701), ("text", TEXT, None, 801),
                                         ("ref", REF, [ref], 702), ("text", TEXT, None, 802)):
            what = f"{model[:5]}_{name}_s{seed}"
            body = {"prompt": prompt, "width": W, "height": H, "seed": seed, "batch_count": 1}
            if refs:
                body["ref_images"] = refs
            try:
                j = wait_job(out, B.call("POST", "/sdcpp/v1/img_gen", body, timeout=120)["id"], what)
            except (SystemExit, OSError) as e:
                B.log(out, f"FAILED {what}: {e}")
                continue
            (out / f"{what}.png").write_bytes(base64.b64decode(j["result"]["images"][0]["b64_json"]))
            B.log(out, f"saved {what}.png")
    if models().get("loaded") != before:
        switch(out, before)
    B.log(out, "done")


if __name__ == "__main__":
    main()
