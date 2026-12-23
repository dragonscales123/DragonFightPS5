# DragonFight's own art (not in this repository)

These files are the owner's own assets, all rights reserved, and are kept off GitHub.
A build needs them here; `ps5/assets.json` maps each folder to its place in the title
(`assets/models/dragonfight/...` on the console). Every model is glTF 2.0 with separate
`.bin` and JPEG textures.

| Folder | Files | Made by |
|---|---|---|
| `pip/` | `pip.gltf`, `pip.bin`, `pip_col.jpg`, `pip_mr.jpg`, `pip_nor.jpg`, `pip.dfanim` | image-to-3D from the owner's concept art; rigged with `tools/blender/rig.py`; clips from `tools/blender/anim_clips.py` |
| `thornback/` | `thornback.gltf`, `thornback.bin`, `thornback_col.jpg`, `thornback_mr.jpg`, `thornback_nor.jpg`, `thornback.dfanim` | as Pip |
| `backdrop/` | `backdrop.jpg` (3808 x 2176, the painted coast; 7:4, shoreline 72% down) | local AI image model, enlarged with `tools/ps5sd/ps5sd_upscale.py` and `join_tiles.py` |
| `hazards/shark/`, `hazards/cloud/`, `hazards/spinner/` | `<name>.gltf`, `<name>.bin`, `<name>_col.jpg` | image-to-3D (reference images from `tools/ps5sd/meshy_refs.py`), cut down with `tools/blender/prep_models.py` |
| `font/` | `LilitaOne-Regular.ttf`, `OFL.txt` | not the owner's: [Lilita One](https://fonts.google.com/specimen/Lilita+One) by Juan Montoreano, SIL Open Font License 1.1 |
| `env/tower/`, `env/castle/`, `env/platform/` | `<name>.gltf`, `<name>.bin`, `<name>_col.jpg` | image-to-3D, cut down in Blender, packed with `tools/blender/env_pack.py` |
| `env/isle_autumn/`, `env/isle_dungeon/`, `env/isle_meadow2/`, `env/isle_mushroom/`, `env/isle_ruins/`, `env/isle_hay/`, `env/isle_snow/` | as the scenery above | as the scenery above |

The home-screen pictures (`ps5/sce_sys/icon0.png`, `pic0.dds`, `pic1.dds`) are the owner's art
too: the icon here is a plain stand-in, and a release's ZIP carries the real ones.

Notes on the files the game expects:

- **Dragon models**: 22 bones (`hips` ... `tail3`, see `tools/blender/rig.py`), skinned,
  `JOINTS_0` as unsigned bytes or shorts (the loader reads both).
- **`.dfanim`**: the clip format written by `anim_clips.py`: `DFA1`, the bone names,
  then per clip its name, fps, frame count, loop flag and per frame one model-space
  rotation per bone plus a hips offset.
- **Hazards**: one mesh each, base colour only. Without them the game draws simple shapes.
- **Scenery**: one mesh each, base colour only, the walk line (or the castle's sea
  line) at y = 0 and centred in x and z. The game's tables in `dragonfight.cpp`
  (`TOWER_W`, `ISLE[]`) hold each model's footprint.
