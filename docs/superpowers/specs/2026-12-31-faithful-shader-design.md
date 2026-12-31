# InfinityGFX — Design Document

**Date:** 2026-12-31  
**Project Size:** Project (multi-milestone native C++ AML plugin)  
**Target Platform:** Grand Theft Auto: San Andreas Android **v2.10 (64-bit / `arm64-v8a`)**  
**Verified Target APK:** `GTASA 2.10 AML1.2.4 FLA7.6 Unprot.apk` (**AML 1.2.4**, **FLA 7.6**)  
**Visual Reference:** *SkyGFX Deferred — Faithful Shaders for San Andreas* by stephi.tl (`https://youtu.be/mY6HVtuKXVk`)  
**Project Location:** `C:\Users\SHAIKH TAUFIQUE\.gemini\antigravity\scratch\InfinityGFX`  

---

## 1. Intent & Why

Build a custom graphics and shader mod **from scratch** as a standalone AML C++ shared library (`libInfinityGFX.so`) for GTA: San Andreas Android v2.10 (`arm64-v8a`), rather than editing or depending on an existing shader loader like `SAShaderL`.

The visual goal is to faithfully match **SkyGFX Deferred**'s signature look on mobile: keeping San Andreas's classic atmosphere, palette, and art direction intact while upgrading it with modern lighting, real-time shadows, atmospheric depth, volumetric clouds and god rays, reworked water, interactive vegetation, and an in-game tuning menu.

> **Note on visual reference:** Exact visual details were gathered from published documentation and community breakdowns of SkyGFX Deferred (not direct frame-by-frame inspection of the YouTube video). Final shader color grading, contrast, sun warmth, fog curves, and cloud density will be tuned against real device screenshots.

---

## 2. Goals, Non-Goals, and Anti-Goals

### Goals
- Standalone AML **1.2.4** native C++ plugin compiled for **`arm64-v8a`** targeting `GTASA 2.10 AML1.2.4 FLA7.6 Unprot.apk` (`com.rockstargames.gtasa`).
- **Symbol-based hooking (`GetSym` / `HOOKSYM`)** against the unstripped `libGTASA.so` `.dynsym` exports — zero fragile hardcoded offsets.
- **Hot-reloadable GLSL shaders** loaded from Android storage (with embedded fallback shaders so the mod boots cleanly even if external files are missing).
- **Hybrid Forward + Offscreen HDR rendering pipeline** that preserves GTA SA's native forward geometry compatibility (alpha cutouts, glass, particles, interiors, HUD).
- Phased delivery of the SkyGFX Deferred feature set:
  1. **Foundation:** AML lifecycle, EGL/GLES + `RenderScene`/`Render2dStuff` hooks (exact HUD separation from day one), offscreen HDR FBO + depth texture, `RQShader::BuildSource` hook, GLSL hot-reload, crash-safe logging, ImGui menu shell.
  2. **Faithful lighting & atmosphere:** timecyc-aware sun/ambient/hemisphere shading, soft bloom, filmic tone mapping preserving SA's classic palette, atmospheric haze.
  3. **Reworked water & interactive vegetation:** depth-resolved Fresnel/specular/tint water shader, wind/weather-driven vertex sway for foliage (`CGrassRenderer` + alpha-test vegetation) with optional player/vehicle proximity bending.
  4. **Real-time directional shadow map:** camera-centered depth-only shadow pass re-rendering scene casters with PCF soft filtering.
  5. **Rebuilt sky & weather overhaul:** sky dome gradient, half-res raymarched volumetric clouds (ground & fly-through), depth-aware volumetric sun god rays.
  6. **Polish & presets:** GPU profiling, `Low / Medium / High` presets, config persistence, install guide.
- **In-game configuration menu** (ImGui) toggled by touch gesture to enable/disable every effect, tune intensities/quality, hot-reload shaders, and save settings via AML config.

### Non-Goals
- **32-bit (`armeabi-v7a` / v2.00) support** in this project phase (architecture stays clean, only `arm64-v8a` v2.10 is built and verified).
- Depending on `SAShaderL`, `SkyGFX Mobile`, or any closed-source shader loader binary.
- Full 1:1 port of PC DirectX 9 shaders or HLSL bytecode.
- Unlimited dynamic point lights via a full MRT G-buffer.

### Anti-Goals (failures even if it technically compiles)
- **Washing out or over-saturating San Andreas** into a generic glossy/neon "ENB" look that loses the game's original identity and mood.
- **Unplayable frame rates or instant thermal throttling** on Android devices due to desktop-cost multi-pass rendering.
- **Applying post-processing, fog, or color grading over the HUD, radar, or menus.**
- **Breaking Fastman92 Limit Adjuster 7.6 (`libplugin_fastman92limitAdjuster.so`)** or crashing on startup when a shader fails to compile or an optional extension is unavailable.

---

## 3. Verified Target APK & Environment Facts

Inspected `c:\Users\SHAIKH TAUFIQUE\Downloads\GTASA 2.10 AML1.2.4 FLA7.6 Unprot.apk` directly (read-only):

- **Native libraries (`arm64-v8a` only):**
  - `libGTASA.so` (54.7 MB, ELF64 AArch64, **unstripped!** Contains `.dynsym` 526 KB, `.dynstr` 834 KB, `.symtab` 909 KB, `.strtab` 945 KB, `.debug_str` 2.2 MB)
  - `libAML.so` (2.6 MB — AML 1.2.4)
  - `libFastman92pluginLoader.so` + `libplugin_fastman92limitAdjuster.so` (FLA 7.6)
  - `libOpenAL64.so`, `libSCAnd.so`, `libthreadfix.so`
- **Verified `.dynsym` exports in `libGTASA.so` (available to AML `GetSym` / `HOOKSYM`):**

| Area | Exported Symbol(s) | Verified RVA |
|------|--------------------|--------------|
| Shader Pipeline | `_ZN8RQShader11BuildSourceEjPPKcS2_` | `0x264c4c` |
| | `_ZN18ES2RQShaderBinding5SetupEjPKc` | `0x26151c` |
| | `_ZN9ES2Shader17SetMatrixConstantE24RQShaderMatrixConstantIDPKf` | `0x26236c` |
| | `_ZN9ES2Shader17SetVectorConstantE24RQShaderVectorConstantIDPKfi` | `0x262178` |
| | `_Z13RQDrawIndexedP8RQShader10RQDrawModejPv` | `0x268d54` |
| | `_Z16RQDrawNonIndexedP8RQShader10RQDrawModejj` | `0x268e78` |
| Frame & HUD Boundary | `_Z11RenderSceneb` | `0x4d85fc` |
| | `_Z13RenderEffectsv` | `0x4d88a8` |
| | `_Z13Render2dStuffv` | `0x4d8994` |
| | `_Z22Render2dStuffAfterFadev` | `0x4d8b00` |
| | `_Z20OS_ScreenSwapBuffersv` | `0x31e2a4` |
| Scene / Casters | `_ZN9CRenderer11RenderRoadsEv` | `0x4f4f38` |
| | `_ZN9CRenderer24RenderEverythingBarRoadsEv` | `0x4f51ac` |
| | `_ZN9CRenderer22RenderFadingInEntitiesEv` | `0x4f506c` |
| | `_ZN9CRenderer16RenderOneNonRoadEP7CEntity` | `0x4f56e0` |
| Water | `_ZN11CWaterLevel14PreRenderWaterEv` | `0x6bb3a8` |
| | `_ZN11CWaterLevel11RenderWaterEv` | `0x6bbca4` |
| | `_ZN11CWaterLevel22RenderTransparentWaterEv` | `0x6bfac8` |
| Vegetation | `_ZN14CGrassRenderer13DrawTriPlantsEP10PPTriPlantiPP8RpAtomicP11RwMatrixTag` | `0x38ef20` |
| | `_ZN14CGrassRenderer20SetGlobalWindBendingEf` | `0x38ef10` |
| Sky & Weather | `_ZN7CClouds12ms_colourTopE`, `ms_colourBottomE`, `VolumetricClouds_*` | `0xcc4cf8` / `0x6c45ac` |
| | `_ZN8CWeather4WindE`, `UnderWaternessE`, `SunGlareE`, `Foggyness_SFE`, `HeatHazeE` | `0xd2170c–0xd21748` |
| Lighting & Timecyc | `_ZN10CTimeCycle13m_VectorToSunE` | `0xbdc2d4` |
| | `_ZN10CTimeCycle10m_fFarClipE`, `m_nShadowStrengthE`, `m_nAmbient*`, `m_fPostFx1*`, `m_fWaterAlphaE`, `SetConstantParametersForPostFX` | `0xbd7984–0xbdc2d0` |
| | `_ZN12CPointLights7aLightsE`, `NumLightsE` | `0xce9c20` / `0xce9c18` |
| Camera / Clock / Input | `TheCamera`, `RwCameraBeginUpdate`, `RwCameraEndUpdate`, `emu_SetCameraPosition` | `0xbba8d0` / `0x26cf50` / `0x252b70` |
| | `_ZN6CClock20ms_nGameClockMinutesE`, `ms_nGameClockSecondsE` | `0xbbbc1b` / `0xbbbc1c` |
| | `_Z14AND_TouchEventiiii` | `0x31ec0c` |

- **Current PC Build Environment:** `git` and `python` installed; **no Android NDK installed yet**. **Build Toolchain Decision:** Primary build via **GitHub Actions (`arm64-v8a`, pre-installed Android NDK)** for zero local SDK bloat and reproducible CI `.so` artifacts, using standard `CMakeLists.txt` so local NDK builds work identically if installed later.
- **Target Device & Performance Profile:** **Oppo Find X9s** (**MediaTek Dimensity 9500s**, **Arm Immortalis-G925 MC12**, OpenGL ES 3.2, `arm64-v8a`). Default **High (Flagship 60 FPS)** preset targets native-res `RGBA16F` HDR FBO, `2048×2048` `GL_DEPTH_COMPONENT24` shadow map, half-res volumetric clouds & god rays, multi-mip Kawase bloom, and ACES-lite tone mapping; `Medium` and `Low` presets scale these cleanly for thermals or weaker GPUs.
- **FLA 7.6 Coexistence:** Avoid hooking or patching entity pool limits / memory allocators owned by Fastman92 Limit Adjuster; read live `CTimeCycle`, `CPointLights`, and `CRenderer` pointers dynamically at runtime rather than caching fixed pool sizes.

---

## 4. Approaches Considered

| Approach | Summary | Tradeoffs | Decision |
|----------|---------|-----------|----------|
| **1. Full Deferred G-Buffer (OpenGL ES 3.0 MRT)** | Replace world rendering with MRT G-buffer (albedo, normal, depth, material flags), then run lighting, shadow, sky, water, and composite passes. | Closest to textbook PC deferred rendering; scales to many dynamic lights. Heavy bandwidth cost on mobile tile GPUs, transparency still needs a forward pass, and hooking every RenderWare pipeline delays the first playable build drastically. | Rejected |
| **2. Hybrid Forward + Offscreen HDR Passes** | Keep GTA SA's forward geometry flow, hook `RQShader::BuildSource` + RenderWare frame/pass hooks (`RenderScene`, `Render2dStuff`, `RenderWater`, `CGrassRenderer`), render the 3D scene into an offscreen HDR FBO + depth texture, and layer custom GLSL shaders, shadow mapping, water/vegetation shaders, volumetric clouds, god rays, post-processing, and an ImGui menu. | Much friendlier to mobile GPUs; preserves game transparency/particles/UI; mirrors the real-world hybrid evolution of SkyGFX Deferred; delivers a testable mod early and layers features cleanly. Tradeoff: dynamic point lights are capped/culled to the closest N lights. | **Selected** |
| **3. Screen-Space Post-Process Only** | Intercept only `eglSwapBuffers` and run fullscreen color/bloom/sharpening shaders over the backbuffer. | Fastest to build, but cannot achieve real shadow maps, volumetric clouds, reworked water, vegetation sway, or true per-material lighting. | Rejected |

---

## 5. Architecture & Technical Design

### 5.1 Builder-Settled Technical Decisions *(our calls — check & override if you want)*

1. **OpenGL ES Context & Shader Strategy (our call):** Hook `eglCreateContext` to request an **OpenGL ES 3.0** context (every `arm64-v8a` Android device supports ES 3.0+), with graceful fallback to ES 2.0 mode if context creation or `RGBA16F` fails.
   - For **GTA SA's built-in object/world shaders:** **patch in-place inside `RQShader::BuildSource`** so RenderWare's exact vertex attribute locations, matrix/vector uniforms, and sampler bindings stay intact without breaking materials or double-applying fog/lighting.
   - For **our custom fullscreen/offscreen passes** (shadow map, volumetric clouds, god rays, bloom, composite, ImGui): write standalone **GLSL ES 3.00** shaders with explicit precision qualifiers.
2. **Exact HUD Separation from Milestone 1 (our call):** Because `RenderScene`, `RenderEffects`, and `Render2dStuff` are all exported in `.dynsym`, separate the 3D scene FBO and post-processing composite **before `Render2dStuff`** starting in Milestone 1 so the HUD, radar, and menus are never tinted or blurred.
3. **Engine-Level Pass Hooks Enabled by `.dynsym` (our call):**
   - **M3 Water Depth:** Hook `CWaterLevel::RenderWater` / `RenderTransparentWater` to resolve/copy `SceneDepth` and `SceneColor` into readable textures right before water draws (respecting mobile TBDR rules — never read and write the same depth attachment simultaneously).
   - **M3 Foliage Classification & Motion:** Hook `CGrassRenderer::DrawTriPlants` and `SetGlobalWindBending` to tag grass/plant draws cleanly (avoiding swaying fences/signs). Default scope is **wind + weather-driven vertex sway**, with optional player/vehicle proximity bending added as a toggleable enhancement once `game_bridge` feeds player/vehicle positions.
   - **M4 Shadow Casters:** Hook `CRenderer::RenderRoads`, `RenderEverythingBarRoads`, and `RenderFadingInEntities` (or draw-list iteration via `CRenderer`) to submit casters inside the camera shadow frustum into the directional shadow map FBO — never relying on GL-only interception of already-culled draws.
4. **AML 1.2.4 Hooking & Touch Input (our call):** Use `HOOKSYM` / `GetSym` against `libGTASA.so`, `libEGL.so`, and `libGLESv3.so`/`libGLESv2.so`. Hook `AND_TouchEvent` to toggle and drive the ImGui menu (e.g., two-finger or corner tap) without interfering with normal gameplay touches or FLA 7.6.

### 5.2 Per-Frame Pipeline

1. **Frame Update (`game_bridge`):** Read `TheCamera`, `CTimeCycle` (sun vector, ambient/sun/fog colors, far clip, shadow strength, water alpha), `CWeather` (wind, underwaterness, glare, fog, heat haze), `CClock`, and capped closest `CPointLights`.
2. **Directional Shadow Map Pass** *(M4)*: Depth-only FBO (`GL_DEPTH_COMPONENT24` / `16` fallback) around the camera; pass `u_shadowMatrix` + `u_shadowMap` for PCF soft shadows.
3. **Offscreen HDR 3D Scene Pass** *(M1+)*: Bind `SceneFBO` (`RGBA16F` or `R11F_G11F_B10F` / `RGBA8` fallback) + `SceneDepth`. Render GTA SA's forward scene with patched shaders and injected uniforms (`u_sunDir`, `u_sunColor`, `u_ambientColor`, `u_fogColor`, `u_time`, `u_camPos`, `u_wind`, etc.).
   - *Before Water* *(M3)*: Copy/resolve `SceneColor` + `SceneDepth` for water depth absorption and subtle refraction.
   - *Volumetric Clouds / Sky* *(M5)*: Render sky gradient + half-res raymarched volumetric clouds (fly-through safe) integrated with `SceneDepth`.
4. **Atmospheric & Post-Processing Pass** *(M2 & M5, before `Render2dStuff`)*:
   - Depth-aware sun god rays *(M5)*.
   - Half/quarter-res bloom pyramid *(M2)*.
   - Faithful tone mapping (ACES-lite / filmic preserving SA's warm PS2 balance), timecyc-matched grading, haze, optional FXAA *(M2)*.
5. **2D HUD & ImGui Overlay** *(M1+)*: Let `Render2dStuff` / `Render2dStuffAfterFade` draw cleanly to the default backbuffer, then render Dear ImGui inside `OS_ScreenSwapBuffers` / `eglSwapBuffers` when the menu is open.

### 5.3 Project Structure

```text
InfinityGFX/
├── CMakeLists.txt              # arm64-v8a Android NDK build
├── .github/workflows/          # CI build workflow (if using GitHub Actions)
├── deps/
│   ├── aml/                    # AML 1.2.4 headers (amlmod.h, iaml.h, logger.h, config.h)
│   └── imgui/                  # Dear ImGui (GLES3 backend + ES2 fallback if needed)
├── src/
│   ├── main.cpp                # MYMOD metadata, ON_MOD_LOAD, config, hook setup
│   ├── hooks/
│   │   ├── gl_hooks.cpp        # eglCreateContext, eglSwapBuffers, GL state tracking
│   │   └── game_bridge.cpp     # Symbol-resolved v2.10 libGTASA.so hooks & state reader
│   ├── renderer/
│   │   ├── fbo_manager.cpp     # SceneFBO, Depth/Color resolve, ShadowMap, Bloom, Cloud FBOs
│   │   ├── shader_manager.cpp  # RQShader::BuildSource patcher, compile cache, hot-reload
│   │   ├── lighting.cpp        # Timecyc/sun/ambient + capped dynamic light selector
│   │   ├── shadow_pass.cpp     # M4 directional shadow map
│   │   ├── sky_clouds.cpp      # M5 sky dome + raymarched clouds + god rays
│   │   └── post_process.cpp    # M2 bloom, tone mapping, faithful grading, composite
│   ├── ui/
│   │   └── menu.cpp            # ImGui overlay + AND_TouchEvent gesture toggle
│   └── config.cpp              # INI/AML config persistence
├── shaders/                    # Runtime-editable GLSL files (deployed to device)
└── docs/superpowers/specs/
```

### 5.4 Error Handling & Safety Rules
- Every shader compile/link logs full GLSL info logs to `aml.log` and falls back to the unpatched GTA SA shader (never leaves a black screen or aborts).
- Save/restore OpenGL ES state (`FBO`, `viewport`, `blend`, `depth`, `active texture`, `program`, `VAO`) around every custom pass so RenderWare never desyncs.
- Detect optional extensions (`EXT_color_buffer_float`, `EXT_color_buffer_half_float`, `OES_depth_texture`) at init and degrade gracefully.
- Guard all `GetSym` / `HOOKSYM` resolutions with null checks so any missing symbol disables only that feature cleanly with a log entry.

### 5.5 Milestones
1. **M1 — Foundation:** Builds to `libInfinityGFX.so` (`arm64-v8a`), loads cleanly in AML 1.2.4 alongside FLA 7.6, upgrades/checks GLES context, hooks `RQShader::BuildSource`, `RenderScene`, `Render2dStuff`, and `AND_TouchEvent`, routes 3D scene through `SceneFBO` + depth texture, supports external GLSL hot-reload, opens ImGui toggle menu.
2. **M2 — Faithful Lighting & Atmosphere:** In-place world/vehicle/ped shader patching, timecyc sun/ambient lighting, bloom, filmic tone mapping, faithful color grading.
3. **M3 — Water & Interactive Vegetation:** Depth-resolved water shader (ripples, Fresnel, depth tint, sun glint) + `CGrassRenderer` wind sway (plus optional player/vehicle proximity bend).
4. **M4 — Real-Time Shadows:** Camera-centered directional shadow map pass via `CRenderer` hooks with PCF soft shadows and distance fade.
5. **M5 — Volumetric Sky, Clouds & God Rays:** Rebuilt sky gradient, half-res raymarched volumetric clouds (fly-through safe), depth-aware god rays.
6. **M6 — Polish & Presets:** GPU profiling, `Low / Medium / High` presets, config persistence, README + install guide.

---

## 6. Verification Strategy

- **Build check:** Clean `arm64-v8a` compile with zero undefined symbols against NDK/AML 1.2.4 headers (plus GLSL syntax validation via `glslangValidator` if available).
- **Device smoke check (per milestone):** Install `libInfinityGFX.so` + `shaders/` into GTA SA v2.10 AML paths, verify `aml.log` (GL version, extensions, symbol hits, zero shader errors, FLA 7.6 compatibility), test gameplay transitions (load save, pause menu, interiors, day/night/rain), capture screenshots.
- **Visual parity tuning:** Tune dawn/midday/sunset/night/rain/water/forest screenshots against SkyGFX Deferred's faithful look via ImGui + hot-reload.

---

## 7. Resolved Choices

1. **Build toolchain:** **GitHub Actions (`arm64-v8a` NDK build)** as primary reproducible `.so` pipeline, with a standard `CMakeLists.txt` that also works locally if Android NDK is installed later.
2. **Target phone / GPU & FPS goal:** **Oppo Find X9s** (`MediaTek Dimensity 9500s`, `Arm Immortalis-G925 MC12`), targeting **60 FPS** on the default **High** preset (with `Medium` and `Low` thermal/compatibility presets included).
3. **Coexistence:** Tested/verified symbols against **AML 1.2.4** and **FLA 7.6** (`GTASA 2.10 AML1.2.4 FLA7.6 Unprot.apk`).

*(Additional mods like CLEO, custom `timecyc.dat`, or Real Skybox are not assumed to conflict; `timecyc` values are read live each frame rather than overwritten.)*

### Left to the Builder
- Exact CMake flags, NDK API level (`android-24` default for `arm64-v8a`), and build-time shader embedding script.
- Exact ImGui styling, mobile touch font scaling, and gesture thresholds.
- Exact internal FBO resolution scales for bloom, clouds, and god rays per preset.
- Exact PCF kernel taps, shadow bias values, and tone-mapping curve coefficients.
