# active-noise-control-glass

Visual noise cancelling for smart glasses. Keeps your hands and task sharp, blurs the rest or swaps it for a study space. Wearer's-eye web prototype.

The demo is called **Focus Glasses**. The moment you put the glasses on, only your task and your hands stay sharp. Everything else blurs away or turns into a study space, shown from the wearer's point of view.

There are no frames on screen. Worn glasses sit too close to the eye to be in focus, so the demo only shows them passing as a dark blur while you put them on, then a faint shadow at the edge of vision.

It is a static web page with no build step, so any static server can run it.

```bash
python3 -m http.server 8000
# http://localhost:8000           wearer's-eye demo (index.html)
# http://localhost:8000/lab.html  device comparison lab
```

Camera input only works on `localhost` or over HTTPS (for example GitHub Pages).

## Two pages

| Page | What it does |
|---|---|
| `index.html` | Recreates putting the glasses on, over a real first-person desk photo. Blur or study space (reading room, window study, night study), tap objects to keep or remove them, held-notification HUD, hold to compare with the real view. Also takes your own video, photo or camera. |
| `lab.html` | Shows the same processing through four outputs: passthrough, segmented dimming, additive HUD and no display. Includes a visual noise score and an intervention log. |

## Pipeline

1. **Keep mask.** For the demo photo, masks for 14 objects are precomputed (hand landmarks + GrabCut). For your own video or camera, it is built live from MediaPipe hand tracking and a work area you drag out.
2. **Head-motion compensation.** Keyframe SAD matching with sub-pixel refinement estimates whole-frame motion, so the work area and the study space stay locked to the world.
3. **Background**
   - Blur: a clean plate with the laptop and hands removed gets a disc (lens) blur at three strengths, mixed by the strength slider. Kept objects get no halo.
   - Study space: only the room beyond the desk changes. Desk clutter is removed from a clean plate (multi-scale normalized-convolution fill), the far room is an HDR bokeh plate, and the whole view is relit for the new room while the laptop screen keeps its glow.
4. **Wearing.** No frames are drawn once the glasses are on. The processed view covers the field of view and fades into raw reality at the far corners; the head-locked HUD floats in the periphery, clear of the task.

## Layout

```
index.html            wearer's-eye demo
lab.html              device comparison lab
src/main.js           state, inputs (demo / video / camera), compositing
src/glasses.js        put-on blur of the frames, field-of-view coverage, edge shadow
src/hud.js            HUD and task brackets
src/tracking.js       head-motion estimation, hand geometry
src/util.js
assets/demo/          demo photo, blur levels, clean desk, far-room mask, object masks (objects.json)
assets/spaces/        study-space plates (far_* = room beyond the desk, others include a table)
vendor/mediapipe/     MediaPipe Tasks Vision bundle, wasm, hand landmark model (base64 JS)
tools/                scripts that rebuild every asset
```

## Rebuilding assets

```bash
pip install opencv-python-headless numpy
python3 tools/build_masks.py desk.png             # assets/demo/masks/* (first 9 objects)
python3 tools/build_scene.py desk.png             # 5 more objects + far-room mask
python3 tools/build_blur.py desk.png assets/demo/masks assets/demo
python3 tools/clean_plate.py desk.png             # clutter-free desk
python3 tools/render_spaces.py assets/spaces      # plates with a table (your own video)
python3 tools/render_spaces.py assets/spaces --far  # room beyond the desk (demo)
```

`desk.png` is the original 626×417 photo. To use another photo, update the object polygons in `tools/build_masks.py` and the hand landmarks in `tools/demo_hands.json`.

## Device apps

`android/` holds two real apps built from the same idea, one per device class. APKs from `main` are on the [`apps-latest` release](https://github.com/XyiFirth/active-noise-control-glass/releases/tag/apps-latest). Details in [`android/README.md`](android/README.md).

| App | Device | How it cancels |
|---|---|---|
| Focus XR | Galaxy XR (Android XR, native OpenXR) | Replaces everything except the desk and your hands with a study space or a frosted camera blur. Soft passthrough holes, pinch gestures, safety lift when someone walks up. |
| Focus Guard | Ray-Ban Meta (phone app, Meta Wearables Device Access Toolkit) | No display, so nothing can be hidden. Detects motion around your task from the glasses camera and covers it with a sound mask in the glasses speakers, nudges you back when you look away, holds phone notifications. |

Both build in CI but have not been run on hardware yet.

## What real devices can do

Erasing the background like this only works on passthrough devices that redraw the camera feed.

| Device | Erase background | Notes |
|---|---|---|
| Galaxy XR | Yes | Apps can read the front camera with camera permission. This pipeline ports as is. |
| Vision Pro | Yes | Regular apps can't read the raw camera feed. |
| Magic Leap 2 | Partly | Low-res segmented dimming plus overlay. Edges bleed. |
| Meta Ray-Ban Display | No | One-eye 600×600 additive HUD. Detection and alerts only. |
| Galaxy Glasses | No | No display. Sound only. |

## License and notes

- Code is MIT licensed (`LICENSE`). The two items below are not covered by it.
- `assets/demo/desk.jpg` and the blur and mask images made from it come from a stock photo used for prototyping. Check usage rights before relying on it in a public project.
- `vendor/mediapipe` is Google MediaPipe (Apache 2.0). The hand landmark model is wrapped in a base64 JS module because the artifact host does not serve binary model extensions.
- The phone and chat alerts are staged for the demo.
