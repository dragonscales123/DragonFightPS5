# DragonFight

A balloon-popping arcade game for a jailbroken PS5, written as homebrew on Vulkan
(RADV). Two little dragons, Pip and Thornback, float on balloons above a medieval
harbour: climb above a rival, drop onto its balloon, then bump it off its parachute
before it lands and comes back tougher.

Title ID `PPSA99219`, rendered at 4K and 60 fps on the console.

**[Latest release](https://github.com/dragonscales123/DragonFightPS5/releases/latest)**, the PPSA99219 folder ready to copy to the console, with the source of every part.

- **Your dragon**: Pip, a rigged model with hand-keyed animations (idle, walk, fly,
  flap, parachute, pump, tumble, cheer), blended per dragon.
- **Rivals**: Thornback dragons that power up when they land safely: pink, then
  teal, then gold, each faster and worth more.
- **Twelve stages**: each with its own platforms; after the last, the spinner stages come
  round again, faster. Spinning bouncers (from wave 3) throw off anyone who touches them.
- **Hazards**: a shark-fish that leaps at anything low over the water, storm clouds that
  light up and crackle before they let a spark go, and arrows for anyone who hides at the
  top of the screen. Nothing hurts you between "Wave clear" and the next wave.
- **The world**: a painted medieval coast behind the sea, stone towers for the side
  ledges, a castle island, and eight floating-island designs picked per time of day.
- **The sea**: Gerstner swell, fine ripples, Fresnel, foam, sun glints, and
  **ray-traced reflections** (Vulkan ray queries) of the dragons, balloons, islands and
  the painting.
- **Sound**: every sound effect and both music tracks (a title waltz and a jig) are
  synthesized live by the game, in D Dorian.
- **Modes**: 1 player, 2 players co-op, 2 players versus. Both two-player modes have
  been tested and work on the console.

## Controls

| | |
|---|---|
| Left stick / D-pad | steer (and choose on the title menu) |
| CROSS | flap (hold for repeated flaps); start |
| OPTIONS | pause |
| TRIANGLE (paused) | quit |
| SQUARE | ray-traced reflections on/off, with the frame rate |
| CIRCLE (game over) | back to the title |

Player 2 uses a second controller signed in as a second PS5 user.

## What is in this repository, and what is not

Everything that is code or notes is here: the game (`examples/dragonfight/`), its
shaders (`shaders/glsl/dragonfight/`), the PS5 layer and build tools (`ps5/`), the
Blender tools that rig, animate and prepare the models (`tools/blender/`), the image
scripts (`tools/ps5sd/`), the earlier
browser version (`web/`), and the development notes ([`docs/NOTES.md`](docs/NOTES.md)).

**The art is not**: the Pip and Thornback models and textures, their animation clips,
the scenery, shark, cloud and spinner models, the home-screen pictures and the painted backdrop are the owner's own assets, all rights
reserved, and are kept off GitHub. A build needs them in `ps5/assets/dragonfight/`;
[`ps5/assets/dragonfight/README.md`](ps5/assets/dragonfight/README.md) lists every file
and where each comes from. Without them the build stops at the asset step.

## Building and running

It builds in WSL (Ubuntu) against the PS5 stack checked out beside it: PS5_Vulkan (the
RADV release archive, the link recipe, the native tool and `libc.prx`) and the payload
SDK fork (`ps5/tools/setup-sdk.sh` installs it at the pinned revision).

```bash
ps5/tools/compile-shaders.sh dragonfight   # after changing a shader: GLSL -> SPIR-V
ps5/tools/build.sh                         # dist/PPSA99219/: eboot.bin, sce_sys, shaders, assets
ps5/tools/deploy.sh                        # upload what changed, over the console's FTP server
```

The title goes in `/data/homebrew/PPSA99219/` on the console. `docs/NOTES.md` describes
the deploy path used during development (per-file uploads with SHA-256 checks).

## Where it comes from

DragonFight grew from the [PS5 Vulkan Template](https://github.com/mihawk-99/PS5_VulkanTemplate)
at `91179df7`: Sascha Willems' Vulkan example base class with its PS5 hooks and the PS5
layer (the launch, the pad, klog, test runs, the build and the console tools). The
game is one program on that base, `examples/dragonfight/dragonfight.cpp`. One fix made
here also went back to the template: the glTF loader now reads 8-bit as well as 16-bit
joint indices (`base/VulkanglTFModel.cpp`).

## Version numbers

Releases are numbered `1.MMM.BBB`: the game's version (1.1 is `1.001`), then the PS5
build number (`015`). The PS5 sees this number as the game's version, so an update is
recognised as one, and the log names it. Releases are tagged the same way: `v1.001.015`.
The first release, v1.0.0, came before this scheme.

## Licences

The foundation is MIT (`LICENSE.md`, Sascha Willems'; the template's PS5 layer is under
the same licence). The built title links the PS5 platform layer of the payload SDK fork,
which is GPL-3.0, so the title as distributed is under GPL-3.0. Fonts and other
downloaded assets keep their own licences (`ps5/assets.json`, `ps5/ASSETS.md`). The
DragonFight art kept off GitHub is the owner's, all rights reserved.
