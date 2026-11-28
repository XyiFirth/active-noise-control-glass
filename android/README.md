# Device apps

Two Android apps that take the visual noise cancelling idea from the web demo onto real hardware.
The hardware decides what "cancelling" can mean, so the two apps work very differently.

| | Ray-Ban Meta (`meta-rayban/`) | Galaxy XR (`galaxy-xr/`) |
|---|---|---|
| What it is | Phone app; the glasses are a camera and speakers | Headset app, native OpenXR |
| Display | None. Nothing can be hidden from view | Video passthrough. The app decides every pixel |
| How it cancels | Sound mask that follows visual motion, a nudge when you look away, phone notifications held | Replaces everything except your desk and hands with a study space or a frosted blur |
| SDK | Meta Wearables Device Access Toolkit 1.1.0 | OpenXR 1.1 + Android XR (Camera2 NDK, `XR_EXT_hand_tracking`) |
| Min. Android | 12 (phone) | Android XR (Android 14) |

Neither app has been run on hardware yet. Both build in CI, and the platform-free parts
(frame analysis, gestures, work area math, shaders) have tests.

## Install

Builds from `main` are published to the
[`apps-latest` release](https://github.com/XyiFirth/active-noise-control-glass/releases/tag/apps-latest):

```bash
adb install -r focus-guard-ray-ban-meta.apk   # on the phone paired with the glasses
adb install -r focus-xr-galaxy-xr.apk         # on the Galaxy XR headset (developer mode, USB or wireless adb)
```

Both APKs are signed with the debug key in `android/debug.keystore`, so newer builds install over older ones.

## Ray-Ban Meta: Focus Guard

Ray-Ban Meta (Gen 2 and similar) have a camera, open-ear speakers and microphones, but no display.
Focus Guard streams the glasses camera to the phone at 360x640, 15 fps, and works on a 72x128 grayscale
thumbnail:

1. **Head motion** between frames is estimated by block matching and removed.
2. **Visual noise** is what still moves outside a task zone in the middle of the view (people walking
   past, a screen flickering at the edge) while your head is still. It is smoothed with a fast attack
   and slow release and turned into events.
3. **Task view**: after you hold still on your work for 1.5 s, that view is remembered. Low normalized
   cross-correlation with it for more than 2 s means you looked away.

What it does about it:

- **Sound mask**: brown noise in the glasses speakers that swells when the edges of your view get busy
  and fades out slowly once they calm down. Silent when nothing moves.
- **Nudge**: one quiet chime if you have been looking away for 20 s.
- **Hold notifications**: priority-only Do Not Disturb on the phone for the length of the session
  (needs Do Not Disturb access, which the app links to).

Frames stay on the phone and are never stored.

### Setup

1. Install the Meta AI app, pair the glasses, and turn on **Developer Mode** for the glasses in Meta AI.
   Developer Mode accepts the app without a Wearables Developer Center registration (the manifest
   values are `0`). To share the app with others, register it in the
   [Wearables Developer Center](https://wearables.developer.meta.com/) and put
   `mwdat_application_id` and `mwdat_client_token` in `android/local.properties`.
2. Open Focus Guard, tap **Connect glasses**, approve in Meta AI.
3. Tap **Start focus session** and approve camera access in Meta AI.

**Try without glasses** uses the SDK's Mock Device Kit with the phone's back camera as the glasses
camera, so the whole flow can be tried on any phone.

## Galaxy XR: Focus XR

Galaxy XR shows the room through cameras, and OpenXR apps on Android XR blend their layers over that
passthrough by alpha. Focus XR draws, every frame:

1. **The replaced world**. Either a defocused study space (Library, Window seat, Night study) wrapped
   around you, or **Frost**: the headset's world camera (Camera2 NDK, camera `0`) downsampled to
   160x120 and blurred, so the room is still there but unreadable.
2. **Soft holes** that let passthrough through: two windows on the work area, the desk surface and the
   back of the desk up to about the top of a monitor, and a chain of spheres along each hand from
   `XR_EXT_hand_tracking`. Edges fade over 7 cm (desk) and 2 cm (hands). People beside the desk or
   above the monitor fall outside both windows, so they stay hidden.

When the app starts it waits until your head is still for 1.5 s, then places the work area in front of
you (desk 50 cm below your eyes, from 25 cm to 105 cm ahead, 1.3 m wide) and closes the replaced world
in from behind you toward the desk.

| Gesture | Action |
|---|---|
| Right pinch, hold about half a second, release | Next mode: Library, Window seat, Night study, Frost, Off |
| Left pinch and hold | Peek: the room comes back while you hold |
| Both pinches for 1 s | Move the work area to where you are looking |

**Safety**: if the world camera sees large movement around you for more than 1.2 s (someone walking
up), the replaced world drops to 30% for at least 4 s. Smaller movement is counted as "held back".

A small HUD sits low on the left: mode, deep work time, held back and peeks.

### Known limits

- The work area is two flat windows, not a depth test. Whatever is seen through them shows, including a
  person standing right behind your monitor. The desk height and depth are seated defaults.
- Frost maps the camera image with an estimated field of view and no lens calibration, and it lags head
  turns by the camera latency. The heavy blur hides most of this, but it is approximate.
- Camera orientation, the HUD placement and the gesture thresholds are first guesses that need tuning on
  the device.

## Build

```bash
cd android
./gradlew :meta-rayban:testDebugUnitTest :meta-rayban:assembleRelease :galaxy-xr:assembleRelease
```

Needs JDK 17 and the Android SDK; AGP downloads the NDK and CMake it needs. The Galaxy XR app uses the
Khronos OpenXR loader from Maven Central and vendors the OpenXR 1.1.65 headers
(`galaxy-xr/src/main/cpp/third_party/openxr`, Apache-2.0 OR MIT) for the newer Android extensions.

Host tests for the XR logic:

```bash
g++ -std=c++17 -Igalaxy-xr/src/main/cpp galaxy-xr/src/test/cpp/focus_logic_test.cpp -o t && ./t
```

## Layout

```
meta-rayban/   Focus Guard (Kotlin, Compose)
  analysis/    FrameAnalyzer (head motion, visual noise, task view) and Luma (YUV to thumbnail)
  audio/       sound mask and chime
  focus/       Do Not Disturb
galaxy-xr/     Focus XR (C++ OpenXR + GLES3, Kotlin host activity)
  cpp/main.cpp           OpenXR session, frame loop, hands, HUD layer
  cpp/renderer.cpp       replaced world and soft holes (GLSL ES 3.00)
  cpp/camera_feed.cpp    world camera: blurred image and motion
  cpp/focus_logic.h      gestures, modes, fades, safety (host-tested)
```
