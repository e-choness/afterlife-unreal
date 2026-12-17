# Afterlight · Piscine des Ormes, in Unreal Engine 5.9

The [web version](https://afterlight-piscine-des-ormes.openai.chatgpt.site/) rebuilt in Unreal: every mesh, picture, collision limit and viewpoint comes from the running page; light, water, weather, physics, sound and the body are Unreal's.

## Play

Open `Afterlight.uproject` and press Play, or package it with `./tools/package.ps1` (goes to `Packaged/Windows`).

| | |
|---|---|
| Move, look | WASD, mouse or arrows |
| Run, swim faster | Shift |
| Jump, surface, climb out | Space |
| Crouch, dive | C |
| Take, work, sit, knock, climb a ladder | E |
| Push or throw | Click |
| Flashlight | F |
| See yourself | V |
| Menu: chapters (26 starting points), options for picture, camera, sound and controls | Esc |

A gamepad works too.

## What Unreal does

- Lumen with hardware ray tracing replaces the page's baked light; MegaLights and virtual shadow maps carry its lamps; volumetric fog makes the shafts.
- Nanite draws the halls. The page's own surface functions (tiles, rust, leaks, dirt) were ported to HLSL: `Shaders/Ported`.
- Single Layer Water for the pools, with the page's breaking wave; physics for everything that floats.
- NVIDIA WaveWorks' local waves run in the pool the visitor is at, on the GPU through Unreal's render graph: what swims, wades, floats, falls, pours or rains on the water makes waves that spread, fold into froth and die in the gutters, and what floats rides them. `al.Waves 0` turns them off.
- The visitor is a MetaHuman who walks, swims and climbs. Their feet, arms and shadow are seen from within.

## New here

A title screen over the blurred hall and a menu in engraved capitals and strokes of ink, with chapters and tabbed options; the key for what is near shows at the bottom of the screen.

Light switches, shower valve, fountain curtain, phone, radio, ticket bell, projector, stage lamp, neon sign, arcade machines and a pool cover that rolls out; the filter pump, a gramophone, the lifeguard's whistle, the wave machine's button, seats to sit on and cabin doors to knock at; toys to carry, push and throw, in four pools; splashes, rings and wet footprints that dry; rain that wets only what is open to the sky; sound for every hall, step and thing.

## NVIDIA DLSS (optional)

With NVIDIA's DLSS plugin for Unreal 5.9 (DLSS 4.5, version 8.9.1, which NVIDIA marks as a beta not for shipping) copied to `Plugins/DLSS` and `Plugins/StreamlineNGXCommon`, the Picture tab offers DLSS and Ray Reconstruction, which denoises Lumen's ray-traced light. The plugin is NVIDIA's, under its own licence, and is not in git; without it the game builds and uses Unreal's TSR. Nanite ray tracing through RTX Mega Geometry (`r.RayTracing.Nanite.Mode 2`) was tried and stays off: in Unreal 5.9.0 it costs 0.5–3 ms more and crashes the GPU in Les Marées and La Nocturne. Shader Model 6.10 is not in this version of the engine.

## Rebuild the content

`Content/` is not in git. It is built from a capture of the web page, kept in `.work/capture` and `.work/sounds`:

1. `tools/capture/*.js` fetch the page's meshes, pictures and reference stills (only if `.work/capture` is gone; they run in a container with Chromium).
2. `python3 tools/convert/textures.py .work/capture/pictures .work/capture/export .work/textures`
3. `node --max-old-space-size=12000 tools/convert/meshes.js .work/capture/export .work/meshes`
4. `node tools/sounds.js` makes missing sounds with SongForge; `node tools/steps.js` makes the footsteps.
5. `node tools/metahuman.js <other project>/Content /Game/MetaHumans/Builds/MH_Vivian/BP_MH_Vivian` copies the visitor.
6. `./tools/build.ps1`, then `./tools/import.ps1 -Steps textures,masters,materials,meshes,solids,sounds,world,level`

After a change to a shader, run `import.ps1 -Steps masters,world,level` again.

## Check

- `./tools/tour.ps1 -Stops all` photographs all starting points, `./tools/compare.ps1 'basin2,jardin'` lays them beside the web version.
- `./tools/play.ps1 -Start basin2 -Keys "hold;W|wait;2|let;W|tap;E|shot;name"` plays the game from a list of keys.

Caches and temporary files stay in `.cache`, never on C:.

## Licences

The water's waves are NVIDIA WaveWorks 2.2, under the MIT licence (`Source/ThirdParty/WaveWorks`); `node tools/convert/waveworks.js` makes `Shaders/WaveWorks` from its shaders.

The menu's typeface is Cormorant Garamond, under the SIL Open Font License (`Content/Interface/Fonts/OFL-CormorantGaramond.txt`). Its brushes are painted by `tools/ui.py` (how to run it is at its top).
