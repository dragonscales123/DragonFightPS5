#!/usr/bin/env python3
"""Reference pictures for Meshy (image to 3D), on PS5SD with FLUX.2 Klein.

    meshy_refs.py OUTDIR SEEDS(comma separated) [NAME...]
"""
import base64, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ps5sd_batch as B
from ps5sd_animate import models, switch, wait_job

END = (", glossy vinyl toy look, soft rounded chunky shapes, stylized 3D fantasy game character asset, smooth clean surfaces, "
       "one single object, whole object in view and centered with space around it, plain light grey background, "
       "soft even studio lighting, no ground, no shadow, no text")
P = {
 "fish": "A chunky cartoon shark fish monster leaping straight up, body vertical with the head at the top, huge mouth wide open "
         "toward the sky full of big white triangular teeth, dark red mouth inside with a pink tongue, angry yellow eyes with heavy "
         "brows, ocean blue back with darker stripes, cream belly, one tall dorsal fin, two wide side fins spread out, a crescent "
         "tail at the bottom, three quarter front view" + END,
 "cloud": "A chunky cartoon storm cloud, wide and puffy, many round billowing lobes piled up, flat ragged base, lavender grey on top "
          "fading to deep indigo underneath, solid sculpted shape like modelling clay, matte surface, front view, no face, no rain, "
          "no lightning" + END.replace("glossy vinyl toy look, ", "").replace("character ", ""),
 "cloud2": "A stylized cumulonimbus thundercloud for a fantasy cartoon game, wide and low, fluffy cauliflower billows of many different "
           "sizes flowing into each other with soft swirling edges, bright pale lavender highlights on the upper edges, slate blue "
           "middle, dark stormy indigo flat underside, hand-painted texture, one solid sculpted 3D shape, front view, whole object in "
           "view and centered with space around it, plain light grey background, soft even studio lighting, no ground, no shadow, "
           "no face, no rain, no lightning, no text",
 "spinner": "A cartoon dumbbell shaped object lying perfectly horizontal, two big shiny red leather balls with brass studs, one ball at "
            "the left end and one ball at the right end, joined by a long thin straight oak wood bar wrapped with iron bands, a round "
            "polished gold hub cap fixed in the middle of the bar facing the viewer, medieval fantasy style, perfectly symmetrical left "
            "and right, flat front view" + END.replace("character ", ""),
 "spinner2": "A medieval wooden spinner obstacle, a thick horizontal oak beam with a round iron hub in the exact center, a big round "
             "padded red leather bumper with brass studs at each end, iron bands around the wood, perfectly symmetrical, seen exactly "
             "from the front" + END.replace("character ", ""),
 "spinner4": "A medieval wooden pinwheel obstacle, four short thick oak paddles in a plus shape around a round golden iron hub, each "
             "paddle ending in a round padded red leather bumper with brass studs, iron bands around the wood, perfectly symmetrical, "
             "seen exactly from the front" + END.replace("character ", ""),
}
out = Path(sys.argv[1]); before = models().get("loaded")
if before != "flux2-klein-4b": switch(out, "flux2-klein-4b")
for name in sys.argv[3:] or P:
    for seed in map(int, sys.argv[2].split(",")):
        w = f"{name}_s{seed}"
        j = wait_job(out, B.call("POST", "/sdcpp/v1/img_gen", {"prompt": P[name], "width": 1024, "height": 1024, "seed": seed, "batch_count": 1}, timeout=120)["id"], w, every=5)
        (out / f"{w}.png").write_bytes(base64.b64decode(j["result"]["images"][0]["b64_json"])); B.log(out, f"saved {w}.png")
B.log(out, "refs done")
