# DragonFight development notes

How the game is put together, how its art is made, how it is built and deployed, and
what was learned along the way. Written for whoever picks it up next (including a
coding assistant).

## 1. History in short

| Stage | What happened |
|---|---|
| Browser prototype | A 2D canvas game, then a Three.js 3D version (`web/index.html`), first called Gustpop. |
| Characters | Human chibi characters were tried and dropped; the theme became dragons on balloons. Blender-modelled dragons were dropped in favour of image-to-3D from the owner's concept art (Pip and Thornback). |
| Rigging | Both models rigged in Blender with a 22-bone skeleton (`tools/blender/rig.py`); Pip's teal horns, wings and spikes recoloured plum. |
| PS5 build 1 | The game ported to C++ on the PS5 Vulkan Template, title `PPSA99219`. Dragons rendered as shards: the glTF loader read 8-bit joint indices as 16-bit. |
| Builds 2-3 | Sound, bigger dragons, clearer sea, rivals avoid the water; hand-keyed animation clips; the loader fix (also pushed to the template). |
| Builds 4-7 | Painted medieval backdrop; image-to-3D towers, castle and meadow island; the sea matched to the painting; the mirrored tower's lighting fixed. |
| Builds 8-9 | Ray-traced reflections and the new water shader; reflections calmed so they read clearly; foam kept white. |
| Build 10 | Seven more floating islands, chosen per time of day. |
| Builds 11-12 | Title screen with a close-up camera and mode menu, music, two-player co-op and versus, rivals' visible power-up; the title uses the open meadow island. |
| Build 13 | The backdrop repainted at 3808 x 2176; text drawn sharp at 4K; spinners, twelve stages, smarter rivals, arrows across the top. |
| Build 14 | Models for the shark-fish, the storm clouds and the spinners; clouds light up before a spark. |
| Build 15 (v1.001.015) | Nothing hurts a player once the wave is cleared; spinners moved off the islands; rivals under a parachute pass them. |

## 2. The program

Everything is one class, `VulkanExample` in `examples/dragonfight/dragonfight.cpp`, on
the template's base class (dynamic rendering, Vulkan 1.3).

### Game space and world space

- The game runs in a 960 x 540 playfield, y down, as the browser version did.
  `WATER = 488`. `X(x) = (x - 480) / 40`, `Y(y) = (270 - y) / 40` map it to world units.
- Camera: perspective, fov 30 degrees, eye at about (camX, 1.6 + camY, 25.6), drifting
  towards the players. The title screen has its own close-up camera on the middle
  island.
- The ledges and the stage table hold the collision rectangles; the scenery models are
  fitted to them (`drawScenery`).

### Entities and rules

- `Ent` is every dragon: players (`player`, `pid` 0 or 1) and rivals. States: `FLY`,
  `PUMP`, `CHUTE`, `FALL`, `DEAD`, `GONE`.
- Players: `Pl[2]`, `hasP[2]`, `scoreP[2]`, `livesP[2]`, `respawnP[2]`. Solo uses
  player 0 only. Co-op: the two bump. Versus: dropping on the other's balloon pops it
  for 1000. The game ends when every player is out of lives.
- Rivals (`E`): tiers 0-2 (`TIER[]`: flap interval, speed, acceleration, aggression,
  colour, points). A rival that parachutes onto a ledge pumps a new balloon and goes up
  one tier; `tierFrom` holds its old colour so the change blends while it pumps, then
  a "Tougher!" popup and jingle.
- Rivals chase the nearest flying player, never fly into the sea on purpose (they look
  half a second ahead and climb early, with a last-resort lift).
- Hazards: the shark-fish (grabs anything low over the water) and sparks from storm
  clouds. Bubbles are worth 500 points.
- Stages: twelve, each with its platforms, clouds and spinners. Past the last, stages 5
  to 12 come round again, faster each time.
- Spinners (from wave 3): two balls on a turning bar; some glide. Dragons and sparks
  bounce off, nothing pops. A spinner is never over an island, so its top can be walked.
  Rivals under a parachute pass them, or they would bounce on top for ages.
- Arrows: a player who stays at the top of the screen gets a warning at the edge, then an
  arrow at balloon height. Teal and gold rivals wait lower down for such a player.
- From "Wave clear" to the next wave nothing can hurt a player (`safe()`); the sea throws
  them back.
- Fixed 60 Hz update (`update`), drawing at the display rate.

### Rendering

- Pipelines: `pSky` (gradient sky), `pBack` (the painted backdrop: a textured quad at
  z = -40 whose painted shoreline row sits on the waterline), `pPrim`/`pBlend`
  (procedural primitives: balloons, clouds, effects), `pSkin` (dragons), `pMesh`
  (static scenery), `pWater` (the sea with ray queries), and the compute pipeline
  `pSkinCS`.
- Dragons: CPU-computed joint matrices per instance in a dynamic UBO (`InstUBO`:
  model, 24 joints, tint), up to 64 instances a frame. `tint`: x = colour (0 as
  painted, 1 teal rival, 2 gold rival, 3 player 2's blue Pip), y = flash, z = old
  colour (or -1 for a mirrored static model), w = blend to the new colour. The storm
  clouds use x = 4 (y = glow) and the shark-fish x = 5 (`mesh.vert` opens its mouth by y
  and sways its body).
- Animation: clips baked by `tools/blender/anim_clips.py` into `.dfanim` files:
  per frame, each bone's rotation as a model-space delta on its rest pose. The game
  samples the clip for the dragon's state, crossfades over 0.16 s, layers the flap
  clip on top of the fly clip, and adds a live head tilt.
- The frame is drawn in two passes. Pass 1 draws everything opaque and poses every
  dragon. Rendering then pauses: a compute shader skins each drawn dragon into a
  buffer, their BLASes are rebuilt, and the TLAS is rebuilt from the dragons, balloons
  and scenery (up to 64 instances). Pass 2 resumes (load ops) and draws the sea, the
  transparent effects and the HUD.
- The sea (`prim.vert` + `water.frag`): four Gerstner waves in the vertex shader; six
  short ripple waves in the fragment shader; Schlick Fresnel; deep and shallow colour
  and light through the crests; sun glints; foam on crests and around the towers and
  castle; reflections traced with a ray query against the TLAS. Hits are shaded from
  the instance table (`RtInstGPU`: index, position/normal and UV addresses, texture,
  tier). Misses carry on to the painted backdrop plane, so the painting reflects too.
  The reflection normal is much calmer than the lighting normal: at this low camera
  angle full-strength waves scatter the rays and smear the image.
- 60 fps at 4K with reflections on (the owner's measurement, build 10).

### Sound

`Synth` renders on the audio thread (48 kHz stereo). The game queues sound events
through a lock-free single-producer queue; voices are square, triangle, saw and
filtered noise. Music is a sequencer in the same thread: D Dorian, recorder lead,
lute/harp plucks, a drone on D and A, a tabor. Track 1 (title) is a waltz at 84 bpm,
track 2 (game) a 16-bar jig. It crossfades between tracks, is quieter while paused,
and is silent on the game-over screen.

### Input

`ps5_pad()` is player 0. `pad_player(1, ...)` reads player 2, which the console pairs
with a second signed-in user; `pad_players()` says which are connected. Rumble and the
light bar per player through `pad_player_vibrate` / `pad_player_light_bar`.

## 3. The art pipeline (Blender 5.2, driven from scripts)

1. **Concept to model**: concept images made with image models; models made with an
   image-to-3D model (Meshy). They arrive as 40-80 MB GLBs of 1-2 million triangles.
2. **Dragons** (`tools/blender/rig.py`): decimate to 45k triangles, scale so the feet
   sit at z = 0, a voxel-remeshed proxy gets automatic weights from the 22-bone
   armature, and the weights are transferred to the real mesh by nearest point. glTF
   export with skins.
3. **Animation** (`tools/blender/anim_clips.py`): eight clips keyed as real Blender
   actions on both rigs, from key poses written as rotations about model axes; then
   baked to `.dfanim`. To change a clip by hand, edit its action and rerun the script
   with `REBUILD_OVERRIDE = False`.
4. **Scenery**: decimate to 45-60k triangles, find the walk line (median of the top
   surface over the middle of the model), centre it, keep only the base colour, export,
   then `tools/blender/env_pack.py` rebuilds each glTF with only the named mesh
   (Blender's export kept picking up other objects) and a packed buffer.
5. The game's tables (`ISLE[]` footprints, `zoff` to move the walking lane clear of
   props, `ISLE_SET` per time of day) are filled from the measured bounds.

## 4. Building and deploying

- WSL Ubuntu; the template's `ps5/tools/build.sh` builds `dist/PPSA99219/`.
- After a shader change: `ps5/tools/compile-shaders.sh dragonfight`. A build that does
  not relink the program does not copy shaders into `dist/`; copy the `.spv` by hand
  in that case.
- During development the title was deployed file by file over the console's FTP
  server with a SHA-256 check per upload, eboot last. The eboot is a SELF: the console
  shows its decrypted size, so size checks do not apply to it.
- Versions are `1.MMM.BBB`: the game's version, then the build number; build 15 of 1.1 is
  `1.001.015`, tagged `v1.001.015`. For every build that goes out, bump
  `ps5/build-number.txt` (and `ps5/version.txt` for a new game version) **and** set the
  same number as `contentVersion` in `ps5/sce_sys/param.json` (`01.001.015`), in the same
  commit. The console compares `contentVersion`, and ProsperoStore's catalog reads it from
  that committed file at the release tag. The build stops when they disagree.
- The console's address is private: it never goes into the repository or logs.
- The title writes its best score to `dragonfight_best.txt` in its folder.

- Checks on a PC: `ps5/tools/host-reference.sh` renders the real game with a software
  Vulkan driver, ray tracing included. `DF_SOAK=1` plays 24 waves without drawing and
  checks the stage table; `DF_STAGE=<wave>` leaves that stage on screen for the picture.

## 5. Lessons worth keeping

- Enlarge a painting in tiles with a low image-to-image strength; one 4K pass changes the
  scene.
- Bake a font at the size it is drawn; scaling a small one up is what made the title soft.
- A sample is compiled inside a namespace, so it cannot override the template's weak
  functions (`ps5OverlayFont`): load fonts in the constructor.
- The template's glTF loader read `JOINTS_0` as 16-bit only; Blender writes 8-bit for
  small skeletons. Fixed in the loader (both widths, honouring byte stride).
- A model mirrored with a negative scale turns its front faces into back faces; the
  shader must flip its normal test (`tint.z < 0`).
- Giant heads hide raised arms: the string-holding pose points the arm out to the side.
- Rivals need look-ahead to avoid the sea; a last-resort lift catches the rest.
- Reflections at grazing angles need a calm normal; lighting can keep the full waves.
- Time-of-day tints turn white foam into sand: add foam after the tint.
- Blender's glTF exporter can include objects that are not selected: match the wanted
  node by its exact name when repacking.

## 6. Ideas not done yet

- Reflections of the shark-fish and the storm clouds in the sea.
- Wide platforms built from two islands instead of one stretched island.
- More music: a night variation, a wave-clear fanfare.
- Online leaderboard or more game modes.
