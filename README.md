# InfinityGFX

A standalone, from-scratch **AML 1.2.4** native C++17 (`arm64-v8a`) graphics and shader mod for **Grand Theft Auto: San Andreas Android v2.10**, inspired by *SkyGFX Deferred — Faithful Shaders for San Andreas*.

InfinityGFX keeps San Andreas's classic atmosphere and timecyc palette while adding modern lighting, real-time directional shadows, depth-resolved water, wind-reactive vegetation, fly-through volumetric clouds, depth-aware god rays, Kawase bloom, ACES-lite tone mapping, and an in-game Dear ImGui touch menu.

---

## Compatibility & Tested Target

- **Game:** GTA: San Andreas Android **v2.10** (`com.rockstargames.gtasa`, `arm64-v8a`)
- **Verified APK:** `GTASA 2.10 AML1.2.4 FLA7.6 Unprot.apk`
  - **AndroidModLoader (AML):** **1.2.4** (all hooks resolved dynamically via `.dynsym` export names — zero hardcoded offsets)
  - **Fastman92 Limit Adjuster (FLA):** **7.6** (entity pools and allocators are untouched)
- **Target Device Profile:** **Oppo Find X9s** (`MediaTek Dimensity 9500s`, `Arm Immortalis-G925 MC12`, OpenGL ES 3.2)

---

## Features by Milestone

- **M1 — Foundation:** `eglCreateContext` ES 3.0 upgrade (with ES 2.0 fallback), RAII `GLStateGuard`, offscreen HDR `SceneFBO` + depth texture, exact HUD separation before `Render2dStuff`, external GLSL hot-reload with embedded fallbacks, and Dear ImGui touch menu.
- **M2 — Faithful Lighting & Atmosphere:** World/vehicle/ped shader patcher (`RQShader::BuildSource`), hemisphere/sun lighting snippet, Dual-Kawase bloom pyramid, ACES-lite tone mapping preserving classic SA warmth, distance/timecyc haze, and optional FXAA.
- **M3 — Reworked Water & Interactive Vegetation:** TBDR-safe `SceneCopy` color/depth resolve before water draws (dual-layer ripples, Schlick Fresnel, sun specular, depth absorption/refraction) and `CGrassRenderer` wind/weather + optional proximity sway.
- **M4 — Real-Time Directional Shadows:** Camera-centered, texel-snapped directional shadow map (`2048×2048` on `High`) with 9-tap PCF soft filtering and distance fade.
- **M5 — Volumetric Sky, Clouds & God Rays:** Half-res fly-through raymarched volumetric clouds driven by `CClouds::ms_colourTop` / `ms_colourBottom` and depth-aware radial sun god rays.
- **M6 — Presets & Packaging:** `High / Medium / Low` presets, INI config persistence, and automated GitHub Actions `arm64-v8a` release zip packaging.

---

## Installation (AML 1.2.4)

1. Build or download `InfinityGFX-v2.10-arm64-v8a.zip` from GitHub Actions artifacts (see **Building** below).
2. Extract the archive and copy:
   - `libInfinityGFX.so` → `/sdcard/Android/data/com.rockstargames.gtasa/mods/libInfinityGFX.so`
   - `shaders/` → `/sdcard/Android/data/com.rockstargames.gtasa/configs/InfinityGFX/shaders/`
3. Launch GTA: San Andreas v2.10. InfinityGFX writes its config to:
   - `/sdcard/Android/data/com.rockstargames.gtasa/configs/InfinityGFX.ini`

> **Tip:** External `.glsl` / `.vert` / `.frag` files are optional — every shader is also embedded inside `libInfinityGFX.so` as a safe fallback.

---

## In-Game Menu & Shader Hot-Reload

- **Toggle menu:** Tap **3 fingers simultaneously** (quick release within `0.6s`), or **triple-tap the top-right corner** (top-right 15% box). Gameplay touches are passed straight through untouched while the menu is closed.
- **Hot-reload shaders:** Edit any file under `configs/InfinityGFX/shaders/`, open the InfinityGFX menu, and tap **Reload Shaders**. Errors are logged cleanly to `aml.log` and fall back to the unpatched shader instead of crashing.
- **Save settings:** Tap **Save Config** to persist toggles, sliders, and presets to `InfinityGFX.ini`.

---

## Presets (Oppo Find X9s Reference)

| Preset | HDR | Shadows | Clouds | God Rays | Max Point Lights | Target |
|--------|-----|---------|--------|----------|------------------|--------|
| **High** *(default)* | On (`RGBA16F`) | `2048×2048` PCF | `0.5x`, 24 steps | On | 16 | Oppo Find X9s / flagship 60 FPS |
| **Medium** | On | `1024×1024` PCF | `0.35x`, 16 steps | On | 8 | Mid-range / cool thermals |
| **Low** | Off (`RGBA8`) | `512×512` PCF | `0.25x`, 8 steps | Off | 4 | Older devices / max battery |

---

## Building

> **Note:** On machines without a local C++ compiler or Android NDK (Python + Git only), C++17 host tests and `libInfinityGFX.so` compilation run via **GitHub Actions CI**.

### GitHub Actions (Recommended)
1. Push this repository to GitHub (branches `main` or `feat/infinitygfx`, or trigger `workflow_dispatch`).
2. Wait for **Build and Test InfinityGFX** (`.github/workflows/build.yml`) to complete:
   - Python unit tests & GLSL shader validation
   - Host C++17 unit tests (`infinitygfx_tests`)
   - Android NDK `r26d` `arm64-v8a` `android-24` `Release` build with pinned Dear ImGui `v1.91.5`
3. Download the **`InfinityGFX-v2.10-arm64-v8a`** artifact containing `InfinityGFX-v2.10-arm64-v8a.zip`.

### Local Build (if Android NDK is installed)
```bash
# Python checks & shader validation
python -m unittest discover -s tests -p "test_*.py" -v
python scripts/check_shaders.py shaders

# Host C++17 unit tests
cmake -B build-host -DINFINITYGFX_HOST_TESTS=ON
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure

# Android arm64-v8a build
cmake -B build-android \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE=Release \
  -DINFINITYGFX_IMGUI_DIR="deps/imgui"
cmake --build build-android -j
```

---

## Troubleshooting (`aml.log`)

Check `/sdcard/Android/data/com.rockstargames.gtasa/aml.log` (or `files/aml/aml.log`):
1. Confirm `InfinityGFX v1.0.0 (arm64-v8a) loaded` appears.
2. Confirm `EGL`/`GLES` version shows `3.0+` (on ES 2.0 fallback, HDR/bloom/clouds/god rays disable cleanly).
3. Check for `ShaderManager` compile/link errors if you edited a file under `configs/InfinityGFX/shaders/`.
4. Confirm zero missing `.dynsym` hook warnings for `RenderScene`, `Render2dStuff`, `RQShader::BuildSource`, and `AND_TouchEvent`.
5. If a third-party mod conflicts with an effect, toggle it off in the ImGui menu and tap **Save Config**.
