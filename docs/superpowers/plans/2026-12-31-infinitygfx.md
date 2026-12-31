# InfinityGFX Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build **InfinityGFX** (`libInfinityGFX.so`), a standalone from-scratch AML 1.2.4 C++ graphics and shader mod for GTA: San Andreas Android v2.10 (`arm64-v8a`) delivering a SkyGFX Deferred-inspired faithful look tuned for 60 FPS on the Oppo Find X9s (`Immortalis-G925 MC12`).

**Architecture:** Hybrid Forward + Offscreen HDR (`RGBA16F` with `R11F_G11F_B10F`/`RGBA8` fallback) pipeline built around verified `.dynsym` exports in the unstripped v2.10 `libGTASA.so`. World/vehicle/ped/water/foliage shaders are patched in-place inside `RQShader::BuildSource` to preserve RenderWare's exact attribute/uniform contracts; custom FBO passes (directional shadow map, sky/volumetric clouds, depth-aware god rays, Kawase bloom, ACES-lite composite, ImGui menu) run standalone GLSL ES 3.00 shaders with full GL state save/restore. Pure core logic (config, shader classifier/patcher, lighting/point-light selector, shadow matrix, gesture detector) is separated from GL/Android hooks so it can be unit-tested cleanly on host Python/C++ alongside NDK `arm64-v8a` builds.

**Tech Stack:** C++17, CMake + Android NDK (`arm64-v8a`, `android-24`), OpenGL ES 3.0/3.2, GLSL ES 1.00 patchers + GLSL ES 3.00 passes, AML 1.2.4 headers, Dear ImGui (GLES3 + ES2 fallback), GitHub Actions CI, Python test/verification scripts.

**Spec:** `docs/superpowers/specs/2026-12-31-faithful-shader-design.md`

## Global Constraints

- **Target binary:** `GTASA 2.10 AML1.2.4 FLA7.6 Unprot.apk` (`arm64-v8a` only, `libGTASA.so` unstripped 54.7 MB).
- **Library name:** `libInfinityGFX.so` (`MYMOD` name `InfinityGFX`).
- **No hardcoded offsets:** Resolve every `libGTASA.so`, `libEGL.so`, and `libGLESv3.so`/`libGLESv2.so` hook via `GetSym` / `HOOKSYM` against verified `.dynsym` names.
- **No third-party shader loader dependencies:** Zero dependency on `SAShaderL`, `SkyGFX Mobile`, or closed-source binaries.
- **FLA 7.6 safety:** Never hook or patch entity pool limits or allocators owned by `libplugin_fastman92limitAdjuster.so`.
- **Exact HUD separation from M1:** Composite the 3D HDR scene FBO **before `_Z13Render2dStuffv`** so post-processing never touches radar, HUD, or menus.
- **Faithful art direction:** Preserve San Andreas's classic timecyc palette and mood (no neon/over-saturated wash).
- **Flagship 60 FPS default:** Default `High` preset tuned for **Oppo Find X9s** (`Dimensity 9500s`, `Arm Immortalis-G925 MC12`): `RGBA16F` scene FBO, `2048×2048` `GL_DEPTH_COMPONENT24` shadow map, half-res volumetric clouds & god rays, multi-mip Kawase bloom, ACES-lite tone mapping; `Medium` and `Low` presets included.
- **Graceful degradation:** Shader compile/link failures log to `aml.log` and fall back to the original GTA SA shader; missing GLES extensions step down cleanly; missing symbols disable only that feature.

## Review Focus

1. **Missing or malformed external GLSL file on Android storage:** Loader must log the error, fall back to embedded shader source, and never crash or render black.
2. **Patching an unrecognized or already-patched `RQShader::BuildSource` shader string:** Classifier/patcher must detect non-matching or already-patched shaders cleanly and return the unmodified source verbatim (idempotent, never corrupts syntax).
3. **Mobile TBDR depth/color read-write hazard during water pass:** Water pass must resolve/copy `SceneDepth` and `SceneColor` into separate textures *before* drawing water; if resolve FBO creation fails, water degrades gracefully without depth tinting.
4. **OpenGL ES state leak into RenderWare / FLA 7.6:** Every custom FBO pass must save and restore `FBO`, `viewport`, `scissor`, `blend`, `depth test/mask`, `cull`, `active texture`, `bound textures`, `program`, and `VAO`.
5. **Touch event hijacking while ImGui menu is closed:** `AND_TouchEvent` hook must pass 100% of single/gameplay touches straight through when the menu is closed, triggering toggle only on the dedicated corner/three-finger gesture.

---

## File Structure

- `CMakeLists.txt` — Android NDK `arm64-v8a` shared library build (`libInfinityGFX.so`) + optional host unit-test target (`INFINITYGFX_HOST_TESTS`).
- `.github/workflows/build.yml` — Reproducible `arm64-v8a` NDK build + shader lint + unit test run uploading `libInfinityGFX.so` + `shaders/` artifact.
- `scripts/embed_shaders.py` — Generates `src/generated/embedded_shaders.hpp` from `shaders/` so fallback GLSL is always compiled in.
- `scripts/check_shaders.py` — Validates all `.glsl` files (precision qualifiers, matching `#version`, balanced braces, optional `glslangValidator`).
- `deps/aml/` — AML 1.2.4 public headers (`amlmod.h`, `iaml.h`, `logger.h`, `config.h`) fetched/vendored cleanly.
- `deps/imgui/` — Dear ImGui core + `imgui_impl_opengl3` (GLSL ES 3.00 / ES 2.0 compatible).
- `src/core/config.hpp` / `src/core/config.cpp` — Presets (`Low`, `Medium`, `High`), effect toggles, sliders, INI serialize/parse (platform-agnostic core).
- `src/core/shader_patcher.hpp` / `src/core/shader_patcher.cpp` — Pure C++ shader classification (`World`, `Vehicle`, `Ped`, `Water`, `Foliage`, `Sky`, `Unknown`) and idempotent GLSL ES 1.00 in-place patcher.
- `src/core/lighting_math.hpp` / `src/core/lighting_math.cpp` — Pure C++ sun/timecyc normalization, capped closest-N point-light selection, and camera-centered directional shadow matrix (texel-snapped to prevent swimming).
- `src/core/gesture.hpp` / `src/core/gesture.cpp` — Pure C++ touch-gesture detector (3-finger tap / top-right triple-tap toggle) that never steals gameplay touches when closed.
- `src/hooks/game_bridge.hpp` / `src/hooks/game_bridge.cpp` — Symbol-resolved v2.10 `libGTASA.so` hooks (`RenderScene`, `RenderEffects`, `Render2dStuff`, `RenderWater`, `RenderTransparentWater`, `CGrassRenderer::DrawTriPlants`, `CRenderer::*`, `AND_TouchEvent`) and live state reader (`TheCamera`, `CTimeCycle`, `CWeather`, `CClock`, `CPointLights`, `CClouds`).
- `src/hooks/gl_hooks.hpp` / `src/hooks/gl_hooks.cpp` — `eglCreateContext` (request ES 3.0, fallback ES 2.0), `eglSwapBuffers` / `OS_ScreenSwapBuffers`, extension detection, RAII `GLStateGuard`.
- `src/renderer/fbo_manager.hpp` / `src/renderer/fbo_manager.cpp` — `SceneFBO` (`RGBA16F` / `R11F_G11F_B10F` / `RGBA8`), `SceneDepth`, `SceneColorCopy` + `SceneDepthCopy` (water TBDR resolve), `ShadowFBO`, bloom mip pyramid, half-res cloud & god-ray FBOs.
- `src/renderer/shader_manager.hpp` / `src/renderer/shader_manager.cpp` — `RQShader::BuildSource` hook integration, external `.glsl` hot-reload with embedded fallback, compile/link cache + `aml.log` error reporting.
- `src/renderer/post_process.hpp` / `src/renderer/post_process.cpp` — Kawase bloom pyramid, ACES-lite filmic tone mapping preserving SA warmth, timecyc haze, optional FXAA, fullscreen composite.
- `src/renderer/water_foliage.hpp` / `src/renderer/water_foliage.cpp` — Water depth-resolve orchestration & uniforms + `CGrassRenderer` wind/weather + optional proximity bend uniforms.
- `src/renderer/shadow_pass.hpp` / `src/renderer/shadow_pass.cpp` — M4 directional shadow map pass using `CRenderer` caster hooks and texel-snapped ortho matrix.
- `src/renderer/sky_clouds.hpp` / `src/renderer/sky_clouds.cpp` — M5 sky dome gradient, half-res raymarched volumetric clouds (fly-through safe), depth-aware sun god rays.
- `src/ui/menu.hpp` / `src/ui/menu.cpp` — Dear ImGui touch overlay with preset switcher, per-effect toggles, sliders, FPS/frame-time readout, shader hot-reload button, and save action.
- `src/main.cpp` — `MYMOD(InfinityGFX)`, `ON_MOD_LOAD`, subsystem initialization, shutdown safety.
- `shaders/common/`, `shaders/world/`, `shaders/water/`, `shaders/foliage/`, `shaders/sky/`, `shaders/post/` — Runtime-editable GLSL sources.
- `tests/test_*.cpp` — Host-side C++17 unit test suite covering pure core modules (runnable without an Android device).
- `README.md` — Install paths for AML 1.2.4, shader hot-reload instructions, preset tuning guide for Oppo Find X9s.

---

### Task 1: Project Scaffold, Embedded Shader Pipeline & CI Build

**Files:**
- Create: `CMakeLists.txt`
- Create: `.github/workflows/build.yml`
- Create: `scripts/embed_shaders.py`
- Create: `scripts/check_shaders.py`
- Create: `deps/aml/` (AML 1.2.4 headers)
- Create: `src/main.cpp`
- Test: `tests/test_shader_tools.py`

**Interfaces:**
- Produces:
  - CMake targets: `InfinityGFX` (`SHARED`, outputs `libInfinityGFX.so` on Android `arm64-v8a`) and `infinitygfx_tests` (host executable when `-DINFINITYGFX_HOST_TESTS=ON`).
  - `embed_shaders.py` CLI: `python scripts/embed_shaders.py <shaders_dir> <out_hpp>` emitting `namespace igfx::embedded { const char* Find(const char* rel_path); }`.
  - `check_shaders.py` CLI: `python scripts/check_shaders.py <shaders_dir>` exiting non-zero on missing precision qualifier, unbalanced braces, or invalid `#version`.

- [ ] **Step 1: Initialize git repository and write `scripts/embed_shaders.py` + `scripts/check_shaders.py` + failing test `tests/test_shader_tools.py`**
  - Test asserts: `embed_shaders.py` generates a header containing `igfx::embedded::Find("post/composite.frag")` with exact GLSL content; `check_shaders.py` rejects a `.frag` missing `precision` and accepts a valid ES 3.00 `.frag` with `precision highp float;`.
- [ ] **Step 2: Run `python -m unittest tests/test_shader_tools.py` to verify failure**
- [ ] **Step 3: Implement `scripts/embed_shaders.py`, `scripts/check_shaders.py`, `CMakeLists.txt`, `.github/workflows/build.yml`, vendor AML 1.2.4 headers into `deps/aml/`, and create minimal `src/main.cpp` (`MYMOD` + `ON_MOD_LOAD` logging boot banner)**
- [ ] **Step 4: Run `python -m unittest tests/test_shader_tools.py` and verify PASS**
- [ ] **Step 5: Commit `chore: scaffold InfinityGFX CMake, AML headers, shader tools, and CI`**

---

### Task 2: Configuration & Presets (`Low / Medium / High`)

**Files:**
- Create: `src/core/config.hpp`
- Create: `src/core/config.cpp`
- Test: `tests/test_config.cpp`

**Interfaces:**
- Produces:
  - `enum class Preset { Low = 0, Medium = 1, High = 2 };`
  - `struct GraphicsConfig` with fields for: `preset`, `hdr_enabled`, `bloom_enabled`, `bloom_intensity`, `tone_mapping_enabled`, `exposure`, `warmth`, `saturation`, `fxaa_enabled`, `shadows_enabled`, `shadow_resolution` (`512/1024/2048`), `shadow_distance`, `shadow_strength`, `water_enabled`, `water_refraction`, `foliage_wind_enabled`, `foliage_wind_strength`, `foliage_proximity_bend`, `clouds_enabled`, `cloud_scale` (`0.25/0.35/0.5`), `cloud_steps` (`8/16/24`), `godrays_enabled`, `godrays_strength`, `max_point_lights` (`4/8/16`), `menu_toggle_fingers`.
  - `GraphicsConfig MakePreset(Preset p);` — `High` matches Oppo Find X9s 60 FPS defaults (`shadow_resolution=2048`, `cloud_scale=0.5f`, `cloud_steps=24`, `hdr_enabled=true`, `fxaa_enabled=true`).
  - `std::string SerializeConfig(const GraphicsConfig& cfg);`
  - `bool ParseConfig(const std::string& ini, GraphicsConfig& out, std::string* err);`

- [ ] **Step 1: Write `tests/test_config.cpp`** asserting preset defaults (`High` = 2048 shadows / 0.5 clouds / HDR on; `Low` = 512 shadows / 0.25 clouds / HDR fallback friendly), round-trip serialize→parse equality, and graceful clamping/handling of corrupted values.
- [ ] **Step 2: Run host build/test (or verify via CI if no local C++ compiler) to confirm fail-before-implement**
- [ ] **Step 3: Implement `src/core/config.hpp` and `src/core/config.cpp`**
- [ ] **Step 4: Verify `test_config` passes**
- [ ] **Step 5: Commit `feat: add GraphicsConfig presets and INI persistence`**

---

### Task 3: Pure GLSL Classifier & Idempotent `RQShader::BuildSource` Patcher

**Files:**
- Create: `src/core/shader_patcher.hpp`
- Create: `src/core/shader_patcher.cpp`
- Test: `tests/test_shader_patcher.cpp`

**Interfaces:**
- Produces:
  - `enum class ShaderKind { Unknown, World, Vehicle, Ped, Water, Foliage, Sky };`
  - `ShaderKind ClassifyShader(uint32_t rq_flags, const char* vs_src, const char* fs_src);`
  - `struct PatchResult { bool patched; ShaderKind kind; std::string vs; std::string fs; };`
  - `PatchResult PatchShaderSource(uint32_t rq_flags, const char* vs_src, const char* fs_src);`
  - Guards every patch with `// INFINITYGFX_PATCHED` marker so double-patching returns `patched=false` and unmodified input verbatim (**Review Focus #2**).
  - Injects uniform declarations (`u_igfxSunDir`, `u_igfxSunColor`, `u_igfxAmbientColor`, `u_igfxFogColor`, `u_igfxTime`, `u_igfxWind`, `u_igfxExposure`) without renaming or dropping any RenderWare attribute/uniform.

- [ ] **Step 1: Write `tests/test_shader_patcher.cpp`** covering: vehicle envmap shader classification, world/alpha-test classification, unknown shader passthrough (`patched==false`), and idempotency (patching an already-patched shader returns identical output with `patched==false`).
- [ ] **Step 2: Verify test fails**
- [ ] **Step 3: Implement `src/core/shader_patcher.hpp` and `src/core/shader_patcher.cpp`**
- [ ] **Step 4: Verify test passes**
- [ ] **Step 5: Commit `feat: add idempotent RQShader classifier and ES 1.00 patcher`**

---

### Task 4: Lighting Math, Capped Point Lights & Texel-Snapped Shadow Matrix

**Files:**
- Create: `src/core/lighting_math.hpp`
- Create: `src/core/lighting_math.cpp`
- Test: `tests/test_lighting_math.cpp`

**Interfaces:**
- Produces:
  - `struct Vec3 { float x, y, z; };`
  - `struct Mat4 { float m[16]; };`
  - `struct PointLightData { Vec3 pos; Vec3 color; float radius; float intensity; };`
  - `std::vector<PointLightData> SelectClosestLights(const std::vector<PointLightData>& all, Vec3 cam_pos, size_t max_count);`
  - `Vec3 SafeNormalizeSunDir(Vec3 raw_sun_dir);` (defaults to upward warm angle when vector is zero/NaN)
  - `Mat4 BuildTexelSnappedShadowVP(Vec3 cam_pos, Vec3 sun_dir, float half_extent, int shadow_res, float z_near, float z_far);` (snaps light-space ortho origin to exact texel increments to prevent shadow swimming)

- [ ] **Step 1: Write `tests/test_lighting_math.cpp`** testing: `SelectClosestLights` returns strictly closest `max_count` lights and ignores zero-intensity lights; `SafeNormalizeSunDir` handles `(0,0,0)` and `NaN` safely; `BuildTexelSnappedShadowVP` produces identical matrix outputs for sub-texel camera shifts.
- [ ] **Step 2: Verify test fails**
- [ ] **Step 3: Implement `src/core/lighting_math.hpp` and `src/core/lighting_math.cpp`**
- [ ] **Step 4: Verify test passes**
- [ ] **Step 5: Commit `feat: add lighting math, point-light selector, and texel-snapped shadow matrix`**

---

### Task 5: Touch Gesture Detector (Non-Intrusive ImGui Toggle)

**Files:**
- Create: `src/core/gesture.hpp`
- Create: `src/core/gesture.cpp`
- Test: `tests/test_gesture.cpp`

**Interfaces:**
- Produces:
  - `struct TouchEvent { int type; int pointer_id; int x; int y; double time_sec; };` (type: `0=UP, 1=DOWN, 2=MOVE`)
  - `class GestureDetector`: `bool OnTouch(const TouchEvent& ev, int screen_w, int screen_h, bool menu_open);` returns `true` only when the toggle gesture completes (3 simultaneous fingers tapped briefly, or configurable corner triple-tap). Single gameplay touches ALWAYS return `false` (**Review Focus #5**).

- [ ] **Step 1: Write `tests/test_gesture.cpp`** testing: normal single-finger drag returns `false`; 3-finger simultaneous tap toggles once on release; held 3-finger input longer than `0.6s` does not toggle.
- [ ] **Step 2: Verify test fails**
- [ ] **Step 3: Implement `src/core/gesture.hpp` and `src/core/gesture.cpp`**
- [ ] **Step 4: Verify test passes**
- [ ] **Step 5: Commit `feat: add non-intrusive touch gesture detector for menu toggle`**

---

### Task 6: GL Hooks, RAII `GLStateGuard` & `FBOManager` (M1)

**Files:**
- Create: `src/hooks/gl_hooks.hpp`
- Create: `src/hooks/gl_hooks.cpp`
- Create: `src/renderer/fbo_manager.hpp`
- Create: `src/renderer/fbo_manager.cpp`

**Interfaces:**
- Consumes: `GraphicsConfig`
- Produces:
  - `struct GLCaps { int major_version; bool has_rgba16f; bool has_r11g11b10f; bool has_depth_texture; bool has_oes_depth24; };`
  - `class GLStateGuard` (RAII saves/restores `FBO`, `viewport`, `scissor`, `blend`, `depth_test`, `depth_mask`, `cull_face`, `active_texture`, `bound_tex2d[4]`, `program`, `vao` — **Review Focus #4**)
  - `bool InstallGLHooks(aml_t* aml);` hooks `eglCreateContext` (requests ES 3.0, falls back to ES 2.0) and `eglSwapBuffers`.
  - `class FBOManager`: manages `SceneFBO` (`RGBA16F` -> `R11F_G11F_B10F` -> `RGBA8` fallback), `SceneDepth`, `SceneColorCopy` + `SceneDepthCopy` (for M3 water TBDR resolve — **Review Focus #3**), `ShadowFBO`, bloom mip chain (5 levels), half-res `CloudFBO` and `GodRayFBO`. Exposes `bool EnsureTargets(int w, int h, const GraphicsConfig& cfg, const GLCaps& caps);`, `bool ResolveSceneForWater();`, `void Destroy();`.

- [ ] **Step 1: Implement `src/hooks/gl_hooks.hpp/.cpp`** with `eglCreateContext` ES 3.0 upgrade + ES 2.0 fallback, runtime extension probe logging to `aml.log`, and `GLStateGuard`.
- [ ] **Step 2: Implement `src/renderer/fbo_manager.hpp/.cpp`** with completeness checks (`glCheckFramebufferStatus`), clean resize recreation, TBDR-safe water resolve copy (`glBlitFramebuffer` with fallback), and safe teardown.
- [ ] **Step 3: Wire into `CMakeLists.txt` and verify `arm64-v8a` build passes cleanly**
- [ ] **Step 4: Commit `feat: add GL hooks, GLStateGuard, and FBO manager`**

---

### Task 7: `game_bridge` (v2.10 `.dynsym` Hooks) & `ShaderManager` (M1)

**Files:**
- Create: `src/hooks/game_bridge.hpp`
- Create: `src/hooks/game_bridge.cpp`
- Create: `src/renderer/shader_manager.hpp`
- Create: `src/renderer/shader_manager.cpp`

**Interfaces:**
- Consumes: `PatchShaderSource`, `SafeNormalizeSunDir`, `SelectClosestLights`, `GestureDetector`
- Produces:
  - `struct FrameState` (camera pos, view/proj mats, far clip, `sun_dir`, `sun_color`, `ambient_color`, `fog_color`, `water_alpha`, `shadow_strength`, `wind`, `underwaterness`, `sun_glare`, `foggyness_sf`, `heat_haze`, `clock_seconds`, `lights[]`, `screen_w`, `screen_h`).
  - `bool InstallGameBridgeHooks(aml_t* aml);` resolves all verified `.dynsym` exports from Spec Section 3 via `GetSym` / `HOOKSYM` with null guards (logs hit/miss per symbol; zero hardcoded offsets; untouched FLA 7.6 pools).
  - Hooks: `_Z11RenderSceneb`, `_Z13RenderEffectsv`, `_Z13Render2dStuffv` (exact HUD boundary!), `_ZN11CWaterLevel11RenderWaterEv`, `_ZN11CWaterLevel22RenderTransparentWaterEv`, `_ZN14CGrassRenderer13DrawTriPlantsEP10PPTriPlantiPP8RpAtomicP11RwMatrixTag`, `_ZN14CGrassRenderer20SetGlobalWindBendingEf`, `_ZN9CRenderer11RenderRoadsEv`, `_ZN9CRenderer24RenderEverythingBarRoadsEv`, `_ZN9CRenderer22RenderFadingInEntitiesEv`, `_Z14AND_TouchEventiiii`.
  - `class ShaderManager`: hooks `_ZN8RQShader11BuildSourceEjPPKcS2_`, runs `PatchShaderSource`, loads external GLSL overrides from `<aml_config_dir>/InfinityGFX/shaders/` with fallback to `igfx::embedded::Find(...)` (**Review Focus #1**), logs full GLSL info logs on compile/link errors and falls back to original shader on failure, exposes `void ReloadCustomShaders();` and `GLuint GetProgram(const char* name);`.

- [ ] **Step 1: Implement `src/hooks/game_bridge.hpp/.cpp`** with callback registration (`OnSceneBegin`, `OnBeforeWater`, `OnSceneEndBefore2D`, `OnShadowCasterPass`, `OnGrassDraw`) and safe live `FrameState` snapshot.
- [ ] **Step 2: Implement `src/renderer/shader_manager.hpp/.cpp`** integrating `RQShader::BuildSource` hook, hot-reloadable external `.glsl` + embedded fallback loader, compile/link cache, and uniform helper setters.
- [ ] **Step 3: Wire into `CMakeLists.txt` and verify `arm64-v8a` build passes cleanly**
- [ ] **Step 4: Commit `feat: add v2.10 symbol-based game_bridge and ShaderManager`**

---

### Task 8: Dear ImGui Touch Menu & M1 End-to-End Wiring (M1 Complete)

**Files:**
- Create: `deps/imgui/` (Dear ImGui core + `imgui_impl_opengl3`)
- Create: `src/ui/menu.hpp`
- Create: `src/ui/menu.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `GraphicsConfig`, `GestureDetector`, `ShaderManager::ReloadCustomShaders`, `FBOManager`, `game_bridge`
- Produces:
  - `class MenuUI`: `Init(const GLCaps&)`, `HandleTouch(const TouchEvent&, int w, int h)`, `Render(GraphicsConfig& cfg, float frame_ms, const std::function<void()>& on_reload, const std::function<void()>& on_save)`, `IsOpen() const`.

- [ ] **Step 1: Vendor minimal Dear ImGui + GLES3 backend into `deps/imgui/`**
- [ ] **Step 2: Implement `src/ui/menu.hpp/.cpp`** with touch-friendly scaling, FPS/frame-time header, `Low / Medium / High` preset buttons, collapsible sections (Lighting, Water & Foliage, Shadows, Sky & Clouds, Post-Process), `Reload Shaders` & `Save Config` buttons.
- [ ] **Step 3: Wire M1 pipeline in `src/main.cpp`** (`RenderScene` binds `SceneFBO`, `Render2dStuff` triggers composite back to default FBO before HUD draws, `eglSwapBuffers` draws `MenuUI` only when open).
- [ ] **Step 4: Verify CI/NDK `arm64-v8a` build succeeds and produces `libInfinityGFX.so` artifact**
- [ ] **Step 5: Commit `feat: complete M1 foundation with ImGui menu and exact HUD separation`**

---

### Task 9: Faithful Lighting, Kawase Bloom & ACES-Lite Composite (M2)

**Files:**
- Create: `shaders/post/fullscreen.vert`
- Create: `shaders/post/bloom_down.frag`
- Create: `shaders/post/bloom_up.frag`
- Create: `shaders/post/composite.frag`
- Create: `shaders/world/faithful_lighting.glsl`
- Create: `src/renderer/post_process.hpp`
- Create: `src/renderer/post_process.cpp`
- Modify: `src/core/shader_patcher.cpp` (enable World/Vehicle/Ped lighting injection)
- Modify: `src/main.cpp`

**Interfaces:**
- Produces:
  - `class PostProcess`: `Init(ShaderManager&)`, `Render(const FBOManager&, const FrameState&, const GraphicsConfig&, int backbuffer_w, int backbuffer_h)`.
  - Preserves SA's classic warm timecyc mood via subtle ACES-lite filmic curve, timecyc-driven haze, multi-mip Kawase bloom, and optional FXAA.

- [ ] **Step 1: Write GLSL ES 3.00 post-process shaders + world lighting patch fragment**
- [ ] **Step 2: Run `python scripts/check_shaders.py shaders/` and verify PASS**
- [ ] **Step 3: Implement `src/renderer/post_process.hpp/.cpp` and wire into `main.cpp` before `Render2dStuff`**
- [ ] **Step 4: Verify `arm64-v8a` build + shader check pass**
- [ ] **Step 5: Commit `feat: implement M2 faithful lighting, Kawase bloom, and ACES-lite composite`**

---

### Task 10: Reworked Water & Interactive Vegetation (M3)

**Files:**
- Create: `shaders/water/water.frag`
- Create: `shaders/foliage/wind_sway.glsl`
- Create: `src/renderer/water_foliage.hpp`
- Create: `src/renderer/water_foliage.cpp`
- Modify: `src/core/shader_patcher.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `FBOManager::ResolveSceneForWater()`, `FrameState`, `GraphicsConfig`
- Produces:
  - `class WaterFoliagePass`: `OnBeforeWater(FBOManager&, const FrameState&, const GraphicsConfig&)`, `UpdateFoliageUniforms(const FrameState&, const GraphicsConfig&)`.
  - Dual-layer animated water ripples, Fresnel sky reflection, sun specular glint, depth-based absorption/refraction using resolved `SceneDepthCopy` + `SceneColorCopy` (degrading cleanly if resolve failed).
  - `CGrassRenderer` vertex sway driven by `u_igfxTime` + `CWeather::Wind` + toggleable player/vehicle proximity bending.

- [ ] **Step 1: Write `shaders/water/water.frag` and `shaders/foliage/wind_sway.glsl`**
- [ ] **Step 2: Run `python scripts/check_shaders.py shaders/` and verify PASS**
- [ ] **Step 3: Implement `src/renderer/water_foliage.hpp/.cpp` and hook into `OnBeforeWater` / `OnGrassDraw`**
- [ ] **Step 4: Verify `arm64-v8a` build + shader check pass**
- [ ] **Step 5: Commit `feat: implement M3 depth-resolved water and wind-reactive vegetation`**

---

### Task 11: Real-Time Directional Shadow Map (M4)

**Files:**
- Create: `shaders/world/shadow_depth.vert`
- Create: `shaders/world/shadow_depth.frag`
- Create: `src/renderer/shadow_pass.hpp`
- Create: `src/renderer/shadow_pass.cpp`
- Modify: `src/core/shader_patcher.cpp` (add PCF shadow sampling + distance fade)
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `BuildTexelSnappedShadowVP`, `FBOManager::ShadowFBO`, `game_bridge` caster hooks
- Produces:
  - `class ShadowPass`: `Render(FBOManager&, const FrameState&, const GraphicsConfig&, const std::function<void()>& render_casters)`, `GetShadowVP() const`.
  - Depth-only `2048×2048` (`High`), `1024×1024` (`Medium`), `512×512` (`Low`) directional shadow map with slope-scaled bias, 9-tap PCF soft filtering, and smooth fade-out at `shadow_distance`.

- [ ] **Step 1: Write `shaders/world/shadow_depth.vert/.frag` and add PCF shadow lookup to world/vehicle/ped patcher**
- [ ] **Step 2: Run `python scripts/check_shaders.py shaders/` and verify PASS**
- [ ] **Step 3: Implement `src/renderer/shadow_pass.hpp/.cpp` with re-entrancy guard (never recurses inside caster draw) and wire into `main.cpp`**
- [ ] **Step 4: Verify `arm64-v8a` build + shader check pass**
- [ ] **Step 5: Commit `feat: implement M4 texel-snapped directional shadow map with PCF`**

---

### Task 12: Rebuilt Sky, Volumetric Clouds & Depth-Aware God Rays (M5)

**Files:**
- Create: `shaders/sky/volumetric_clouds.frag`
- Create: `shaders/sky/godrays.frag`
- Create: `src/renderer/sky_clouds.hpp`
- Create: `src/renderer/sky_clouds.cpp`
- Modify: `src/renderer/post_process.cpp` (composite cloud + god-ray buffers before bloom/tone-map)
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `FBOManager` (`CloudFBO`, `GodRayFBO`, `SceneDepth`), `FrameState`, `GraphicsConfig`
- Produces:
  - `class SkyCloudsPass`: `RenderClouds(FBOManager&, const FrameState&, const GraphicsConfig&)`, `RenderGodRays(FBOManager&, const FrameState&, const GraphicsConfig&)`.
  - Half-res (`High`: 0.5x, 24 steps) raymarched volumetric clouds with blue-noise/temporal jitter, timecyc top/bottom sky colors (`CClouds::ms_colourTop`/`ms_colourBottom`), fly-through safe height bounds, and depth-aware radial god rays anchored to projected sun screen coordinates.

- [ ] **Step 1: Write `shaders/sky/volumetric_clouds.frag` and `shaders/sky/godrays.frag`**
- [ ] **Step 2: Run `python scripts/check_shaders.py shaders/` and verify PASS**
- [ ] **Step 3: Implement `src/renderer/sky_clouds.hpp/.cpp` and wire into `PostProcess` + `main.cpp`**
- [ ] **Step 4: Verify `arm64-v8a` build + shader check pass**
- [ ] **Step 5: Commit `feat: implement M5 volumetric clouds and depth-aware god rays`**

---

### Task 13: Final Verification, Presets Tuning & Install Guide (M6)

**Files:**
- Create: `README.md`
- Modify: `.github/workflows/build.yml` (package release zip with `libInfinityGFX.so`, `shaders/`, and `README.md`)

- [ ] **Step 1: Run full shader verification (`python scripts/check_shaders.py shaders/`) and all host unit tests (`tests/test_*.py` + `infinitygfx_tests`)**
- [ ] **Step 2: Verify GitHub Actions / NDK `arm64-v8a` release build compiles with zero undefined symbols and packages `InfinityGFX-v2.10-arm64-v8a.zip`**
- [ ] **Step 3: Write `README.md`** covering: install paths for **AML 1.2.4** (`Android/data/com.rockstargames.gtasa/mods/` + `configs/InfinityGFX/shaders/`), gesture toggle for ImGui menu, hot-reload workflow, `High / Medium / Low` preset notes for **Oppo Find X9s (`Immortalis-G925 MC12`)**, and troubleshooting (`aml.log` checklist).
- [ ] **Step 4: Commit `docs: add InfinityGFX install guide and release packaging`**

---

## Self-Review Notes

- **Spec coverage:** Every milestone (M1–M6), every verified `.dynsym` export, AML 1.2.4 + FLA 7.6 coexistence, Oppo Find X9s 60 FPS `High` defaults, GitHub Actions CI + local NDK CMake, graceful degradation, and exact HUD separation are mapped to explicit tasks.
- **Review Focus coverage:**
  1. Missing/malformed GLSL fallback → Task 1 & Task 7
  2. Idempotent/unrecognized `RQShader::BuildSource` patching → Task 3
  3. TBDR water depth/color resolve hazard → Task 6 & Task 10
  4. RAII `GLStateGuard` → Task 6
  5. Non-intrusive `AND_TouchEvent` gesture → Task 5 & Task 8
- **Proportion:** Concise task contracts with exact interfaces, file paths, and verification gates — zero bloated code transcripts.
