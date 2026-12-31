#include "hooks/game_bridge.hpp"

#include <mod/iaml.h>
#include <mod/logger.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>

namespace igfx {

namespace {

constexpr const char* kGTASALibName = "libGTASA.so";

// Built-in GTA: SA CPointLights::aLights fixed array capacity (NOT an FLA 7.6 pool).
constexpr int32_t kMaxVanillaPointLights = 32;

// Sanity bounds for reading live runtime floats.
constexpr float kMaxWorldCoord = 100000.0f;
constexpr float kMinValidFarClip = 50.0f;
constexpr float kMaxValidFarClip = 5000.0f;
constexpr float kMaxValidLightRange = 5000.0f;
constexpr uintptr_t kMinPlausiblePtr = 0x10000u;

// GTA: SA RenderWare layouts on LP64 (arm64-v8a).
// These match standard Itanium C++ ABI layouts for GTA: SA's CPlaceable / CMatrix /
// CPointLight / CRGBA types; verify against libGTASA.so unstripped debug/symtab
// during device bring-up if any field appears skewed.
//
// CPlaceable (base of CCamera / TheCamera):
//   +0x00: void* vptr                       (8 bytes)
//   +0x08: CSimpleTransform m_placement     (CVector pos @ +0x08, float heading @ +0x14)
//   +0x18: CMatrixLink* m_matrix            (8 bytes)
// CMatrix (base of CMatrixLink):
//   +0x00: CVector right (+0x0C uint32 flags)
//   +0x10: CVector up    (+0x1C uint32 pad1)
//   +0x20: CVector at    (+0x2C uint32 pad2)
//   +0x30: CVector pos   (+0x3C uint32 pad3)
constexpr std::size_t kCameraPlacementPosOffset = 0x08u;
constexpr std::size_t kCameraMatrixPtrOffset    = 0x18u;
constexpr std::size_t kMatrixPosOffset          = 0x30u;

// Assumed LP64 layout for CPointLight (0x38 bytes per entry).
struct CPointLightRaw {
    Vec3 pos;             // +0x00
    Vec3 dir;             // +0x0C
    float range;          // +0x18
    float red;            // +0x1C
    float green;          // +0x20
    float blue;           // +0x24
    void* entity;         // +0x28 (8-byte pointer on arm64-v8a)
    uint8_t type;         // +0x30 (0=point, 1=spot, 2=dark, 3=shadow)
    uint8_t fog_type;     // +0x31
    uint8_t gen_shadows;  // +0x32
    uint8_t pad[5];       // +0x33..0x37
};

#if defined(__LP64__) || defined(_LP64)
static_assert(sizeof(CPointLightRaw) == 0x38u, "Unexpected LP64 CPointLightRaw size");
static_assert(offsetof(CPointLightRaw, range) == 0x18u, "Unexpected CPointLightRaw::range offset");
static_assert(offsetof(CPointLightRaw, entity) == 0x28u, "Unexpected CPointLightRaw::entity offset");
#endif

// Standard GTA: SA CRGBA (4 bytes, 0..255 per channel).
struct CRGBARaw {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t a;
};

// CTimeCycle::m_VectorToSun (16 x CVector) and m_vecDirnLightToSun (1 x CVector).
// Timecycle table entries are indexed by [hour_slot (0..7)][weather_slot (0..22)] -> 184 entries.
constexpr int kTimeCycleNumHours = 8;
constexpr int kTimeCycleNumWeathers = 23;
constexpr int kTimeCycleTableSize = kTimeCycleNumHours * kTimeCycleNumWeathers;

struct CVectorRaw {
    float x;
    float y;
    float z;
};

struct DataSymbols {
    const uint8_t* the_camera = nullptr;                 // TheCamera
    const CVectorRaw* vec_dirn_light_to_sun = nullptr;   // _ZN10CTimeCycle19m_vecDirnLightToSunE
    const CVectorRaw* vector_to_sun = nullptr;           // _ZN10CTimeCycle13m_VectorToSunE
    const int32_t* current_stored_value = nullptr;       // _ZN10CTimeCycle20m_CurrentStoredValueE
    const int16_t* far_clip = nullptr;                   // _ZN10CTimeCycle10m_fFarClipE (int16_t[8][23])
    const uint8_t* shadow_strength = nullptr;            // _ZN10CTimeCycle17m_nShadowStrengthE (uint8_t[8][23])
    const uint8_t* water_alpha = nullptr;                // _ZN10CTimeCycle13m_fWaterAlphaE (uint8_t[8][23])
    const uint8_t* ambient_green_obj = nullptr;          // _ZN10CTimeCycle19m_nAmbientGreen_ObjE (uint8_t[8][23])
    const float* weather_wind = nullptr;                 // _ZN8CWeather4WindE
    const float* weather_underwaterness = nullptr;       // _ZN8CWeather14UnderWaternessE
    const float* weather_sun_glare = nullptr;            // _ZN8CWeather8SunGlareE
    const float* weather_foggyness_sf = nullptr;         // _ZN8CWeather12Foggyness_SFE
    const float* weather_heat_haze = nullptr;            // _ZN8CWeather8HeatHazeE
    const int16_t* new_weather_type = nullptr;           // _ZN8CWeather14NewWeatherTypeE
    const CRGBARaw* clouds_colour_top = nullptr;         // _ZN7CClouds12ms_colourTopE
    const CRGBARaw* clouds_colour_bottom = nullptr;      // _ZN7CClouds15ms_colourBottomE
    const uint8_t* clock_hours = nullptr;                // _ZN6CClock18ms_nGameClockHoursE
    const uint8_t* clock_minutes = nullptr;              // _ZN6CClock20ms_nGameClockMinutesE
    const uint16_t* clock_seconds = nullptr;             // _ZN6CClock20ms_nGameClockSecondsE
    const CPointLightRaw* point_lights = nullptr;        // _ZN12CPointLights7aLightsE
    const int32_t* num_point_lights = nullptr;           // _ZN12CPointLights9NumLightsE
    int (*screen_get_width)() = nullptr;                 // _Z18OS_ScreenGetWidthv
    int (*screen_get_height)() = nullptr;                // _Z18OS_ScreenGetHeightv
};

struct HookStatus {
    bool render_scene = false;
    bool render_effects = false;
    bool render_2d_stuff = false;
    bool render_water = false;
    bool render_transparent_water = false;
    bool grass_draw_tri_plants = false;
    bool grass_set_wind = false;
    bool renderer_roads = false;
    bool renderer_bar_roads = false;
    bool renderer_fading = false;
    bool touch_event = false;
};

std::mutex g_cb_mutex;
GameBridgeCallbacks g_callbacks;
DataSymbols g_data;
HookStatus g_hooks;

// Frame-local guards (render thread).
// Start latched to true so Render2dStuff/RenderWater never fire before the first RenderScene.
thread_local bool g_in_shadow_pass = false;
thread_local int g_grass_draw_depth = 0;
bool g_water_resolved_this_frame = true;
bool g_scene_ended_this_frame = true;

const std::chrono::steady_clock::time_point g_start_time = std::chrono::steady_clock::now();

double GetMonotonicSeconds() {
    const auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(now - g_start_time).count();
}

GameBridgeCallbacks CopyCallbacks() {
    std::lock_guard<std::mutex> lock(g_cb_mutex);
    return g_callbacks;
}

bool IsFiniteVec3(const Vec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool IsPlausibleCoord(const Vec3& v) {
    return IsFiniteVec3(v) &&
           std::fabs(v.x) < kMaxWorldCoord &&
           std::fabs(v.y) < kMaxWorldCoord &&
           std::fabs(v.z) < kMaxWorldCoord;
}

float LoadClampedFloat(const float* ptr, float fallback, float min_val, float max_val) {
    if (!ptr) {
        return fallback;
    }
    const float v = *ptr;
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, min_val, max_val);
}

void* ResolveGameSymbol(IAML* aml_iface, const char* sym_name) {
    if (!aml_iface || !sym_name) {
        return nullptr;
    }

    void* game_handle = aml_iface->GetLibHandle(kGTASALibName);
    if (game_handle) {
        void* sym = aml_iface->GetSym(game_handle, sym_name);
        if (sym) {
            return sym;
        }
    }

    const uintptr_t game_base = aml_iface->GetLib(kGTASALibName);
    if (game_base == 0) {
        return nullptr;
    }

    const uintptr_t sym_addr = aml_iface->GetSym(game_base, sym_name);
    if (sym_addr == 0) {
        return nullptr;
    }
    return reinterpret_cast<void*>(sym_addr);
}

bool InstallSingleHook(IAML* aml_iface,
                       const char* sym_name,
                       void* hook_fn,
                       void** orig_out,
                       bool& already_hooked) {
    if (already_hooked) {
        return true;
    }
    if (!aml_iface || !sym_name || !hook_fn || !orig_out) {
        return false;
    }

    void* sym = ResolveGameSymbol(aml_iface, sym_name);
    if (!sym) {
        if (logger) {
            logger->Warn("GameBridge: MISS hook symbol %s", sym_name);
        }
        return false;
    }

    *orig_out = nullptr;
    aml_iface->Hook(sym, hook_fn, orig_out);
    if (*orig_out == nullptr) {
        if (logger) {
            logger->Error("GameBridge: Hook(%s @ %p) left orig pointer null", sym_name, sym);
        }
        return false;
    }

    already_hooked = true;
    if (logger) {
        logger->Info("GameBridge: HIT hook symbol %s @ %p (orig=%p)", sym_name, sym, *orig_out);
    }
    return true;
}

template <typename T>
bool ResolveDataSymbol(IAML* aml_iface, const char* sym_name, T*& out_ptr) {
    void* sym = ResolveGameSymbol(aml_iface, sym_name);
    if (!sym) {
        out_ptr = nullptr;
        if (logger) {
            logger->Warn("GameBridge: MISS data symbol %s", sym_name);
        }
        return false;
    }
    out_ptr = reinterpret_cast<T*>(sym);
    if (logger) {
        logger->Info("GameBridge: HIT data symbol %s @ %p", sym_name, sym);
    }
    return true;
}

class ShadowPassScope {
public:
    ShadowPassScope() : prev_(g_in_shadow_pass) { g_in_shadow_pass = true; }
    ~ShadowPassScope() { g_in_shadow_pass = prev_; }

    ShadowPassScope(const ShadowPassScope&) = delete;
    ShadowPassScope& operator=(const ShadowPassScope&) = delete;

private:
    bool prev_;
};

class GrassScopeGuard {
public:
    explicit GrassScopeGuard(const GameBridgeCallbacks& cbs) : cbs_(cbs) {
        if (g_grass_draw_depth == 0 && cbs_.on_grass_scope) {
            cbs_.on_grass_scope(true);
        }
        ++g_grass_draw_depth;
    }
    ~GrassScopeGuard() {
        if (g_grass_draw_depth > 0) {
            --g_grass_draw_depth;
        }
        if (g_grass_draw_depth == 0 && cbs_.on_grass_scope) {
            cbs_.on_grass_scope(false);
        }
    }

    GrassScopeGuard(const GrassScopeGuard&) = delete;
    GrassScopeGuard& operator=(const GrassScopeGuard&) = delete;

private:
    const GameBridgeCallbacks& cbs_;
};

// Hook declarations (resolved dynamically via InstallSingleHook, zero hardcoded offsets).
DECL_HOOKv(RenderScene, bool behind_cam);
DECL_HOOKv(RenderEffects);
DECL_HOOKv(Render2dStuff);
DECL_HOOKv(CWaterLevel_RenderWater);
DECL_HOOKv(CWaterLevel_RenderTransparentWater);
DECL_HOOKv(CGrassRenderer_DrawTriPlants,
           void* tri_plants,
           int num_tris,
           void** atomics,
           void* matrices);
DECL_HOOKv(CGrassRenderer_SetGlobalWindBending, float wind);
DECL_HOOKv(CRenderer_RenderRoads);
DECL_HOOKv(CRenderer_RenderEverythingBarRoads);
DECL_HOOKv(CRenderer_RenderFadingInEntities);
// AND_TouchEvent in libGTASA.so is typically void(int,int,int,int); returning int and
// forwarding orig's return preserves w0 safely if non-void and is harmless for void callers.
DECL_HOOK(int, AND_TouchEvent, int type, int num, int pos_x, int pos_y);

void RunShadowCasters() {
    if (g_in_shadow_pass) {
        return;
    }
    ShadowPassScope scope;
    if (orig_CRenderer_RenderRoads) {
        orig_CRenderer_RenderRoads();
    }
    if (orig_CRenderer_RenderEverythingBarRoads) {
        orig_CRenderer_RenderEverythingBarRoads();
    }
    if (orig_CRenderer_RenderFadingInEntities) {
        orig_CRenderer_RenderFadingInEntities();
    }
}

void HookOf_RenderScene(bool behind_cam) {
    if (!orig_RenderScene) {
        return;
    }
    if (g_in_shadow_pass) {
        orig_RenderScene(behind_cam);
        return;
    }

    g_water_resolved_this_frame = false;
    g_scene_ended_this_frame = false;

    const GameBridgeCallbacks cbs = CopyCallbacks();

    // Pass order (Spec 5.2): shadow map pass runs before main HDR scene pass.
    if (cbs.on_shadow_pass) {
        const std::function<void()> caster_fn = RunShadowCasters;
        cbs.on_shadow_pass(caster_fn);
    }

    if (cbs.on_scene_begin) {
        cbs.on_scene_begin();
    }

    orig_RenderScene(behind_cam);
}

void HookOf_RenderEffects() {
    if (!orig_RenderEffects) {
        return;
    }
    orig_RenderEffects();
}

void HookOf_Render2dStuff() {
    if (!g_in_shadow_pass && !g_scene_ended_this_frame) {
        g_scene_ended_this_frame = true;
        const GameBridgeCallbacks cbs = CopyCallbacks();
        if (cbs.on_scene_end_before_2d) {
            cbs.on_scene_end_before_2d();
        }
    }

    if (orig_Render2dStuff) {
        orig_Render2dStuff();
    }
}

void TriggerBeforeWaterOnce() {
    if (g_in_shadow_pass || g_water_resolved_this_frame) {
        return;
    }
    g_water_resolved_this_frame = true;
    const GameBridgeCallbacks cbs = CopyCallbacks();
    if (cbs.on_before_water) {
        cbs.on_before_water();
    }
}

void HookOf_CWaterLevel_RenderWater() {
    TriggerBeforeWaterOnce();
    if (orig_CWaterLevel_RenderWater) {
        orig_CWaterLevel_RenderWater();
    }
}

void HookOf_CWaterLevel_RenderTransparentWater() {
    TriggerBeforeWaterOnce();
    if (orig_CWaterLevel_RenderTransparentWater) {
        orig_CWaterLevel_RenderTransparentWater();
    }
}

void HookOf_CGrassRenderer_DrawTriPlants(void* tri_plants,
                                         int num_tris,
                                         void** atomics,
                                         void* matrices) {
    if (!orig_CGrassRenderer_DrawTriPlants) {
        return;
    }
    const GameBridgeCallbacks cbs = CopyCallbacks();
    GrassScopeGuard guard(cbs);
    orig_CGrassRenderer_DrawTriPlants(tri_plants, num_tris, atomics, matrices);
}

void HookOf_CGrassRenderer_SetGlobalWindBending(float wind) {
    if (!orig_CGrassRenderer_SetGlobalWindBending) {
        return;
    }
    orig_CGrassRenderer_SetGlobalWindBending(wind);
}

void HookOf_CRenderer_RenderRoads() {
    if (!orig_CRenderer_RenderRoads) {
        return;
    }
    orig_CRenderer_RenderRoads();
}

void HookOf_CRenderer_RenderEverythingBarRoads() {
    if (!orig_CRenderer_RenderEverythingBarRoads) {
        return;
    }
    orig_CRenderer_RenderEverythingBarRoads();
}

void HookOf_CRenderer_RenderFadingInEntities() {
    if (!orig_CRenderer_RenderFadingInEntities) {
        return;
    }
    orig_CRenderer_RenderFadingInEntities();
}

int HookOf_AND_TouchEvent(int type, int num, int pos_x, int pos_y) {
    // GTA: SA Android AND_TouchEvent types:
    //   1 = TOUCH_POP  (UP)   -> TouchEvent::type = 0
    //   2 = TOUCH_PUSH (DOWN) -> TouchEvent::type = 1
    //   3 = TOUCH_MOVE (MOVE) -> TouchEvent::type = 2
    int mapped_type = -1;
    switch (type) {
        case 1: mapped_type = 0; break;
        case 2: mapped_type = 1; break;
        case 3: mapped_type = 2; break;
        default: break;
    }

    if (mapped_type >= 0) {
        const GameBridgeCallbacks cbs = CopyCallbacks();
        if (cbs.on_touch) {
            TouchEvent ev;
            ev.type = mapped_type;
            ev.pointer_id = num;
            ev.x = pos_x;
            ev.y = pos_y;
            ev.time_sec = GetMonotonicSeconds();

            const int sw = g_data.screen_get_width ? g_data.screen_get_width() : 0;
            const int sh = g_data.screen_get_height ? g_data.screen_get_height() : 0;
            if (cbs.on_touch(ev, sw, sh)) {
                return 0;
            }
        }
    }

    if (!orig_AND_TouchEvent) {
        return 0;
    }
    return orig_AND_TouchEvent(type, num, pos_x, pos_y);
}

bool TryReadCameraPos(Vec3& out_pos) {
    if (!g_data.the_camera) {
        return false;
    }

    // Prefer m_matrix->pos when m_matrix is valid; fall back to m_placement.m_vPosn.
    const uint8_t* const matrix_ptr_slot = g_data.the_camera + kCameraMatrixPtrOffset;
    uintptr_t matrix_addr = 0;
    std::copy(matrix_ptr_slot,
              matrix_ptr_slot + sizeof(uintptr_t),
              reinterpret_cast<uint8_t*>(&matrix_addr));

    if (matrix_addr >= kMinPlausiblePtr) {
        const uint8_t* pos_ptr = reinterpret_cast<const uint8_t*>(matrix_addr) + kMatrixPosOffset;
        Vec3 pos{};
        std::copy(pos_ptr, pos_ptr + sizeof(Vec3), reinterpret_cast<uint8_t*>(&pos));
        if (IsPlausibleCoord(pos)) {
            out_pos = pos;
            return true;
        }
    }

    const uint8_t* fallback_ptr = g_data.the_camera + kCameraPlacementPosOffset;
    Vec3 fallback_pos{};
    std::copy(fallback_ptr,
              fallback_ptr + sizeof(Vec3),
              reinterpret_cast<uint8_t*>(&fallback_pos));
    if (IsPlausibleCoord(fallback_pos)) {
        out_pos = fallback_pos;
        return true;
    }
    return false;
}

Vec3 LerpVec3(const Vec3& a, const Vec3& b, float t) {
    return {
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
    };
}

}  // namespace

bool InstallGameBridgeHooks(IAML* aml_iface, GameBridgeCallbacks cbs) {
    {
        std::lock_guard<std::mutex> lock(g_cb_mutex);
        g_callbacks = std::move(cbs);
    }

    if (!aml_iface) {
        if (logger) {
            logger->Error("GameBridge: InstallGameBridgeHooks called with null IAML interface");
        }
        return false;
    }

    int hooks_hit = 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_Z11RenderSceneb",
                                   reinterpret_cast<void*>(&HookOf_RenderScene),
                                   reinterpret_cast<void**>(&orig_RenderScene),
                                   g_hooks.render_scene)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_Z13RenderEffectsv",
                                   reinterpret_cast<void*>(&HookOf_RenderEffects),
                                   reinterpret_cast<void**>(&orig_RenderEffects),
                                   g_hooks.render_effects)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_Z13Render2dStuffv",
                                   reinterpret_cast<void*>(&HookOf_Render2dStuff),
                                   reinterpret_cast<void**>(&orig_Render2dStuff),
                                   g_hooks.render_2d_stuff)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_ZN11CWaterLevel11RenderWaterEv",
                                   reinterpret_cast<void*>(&HookOf_CWaterLevel_RenderWater),
                                   reinterpret_cast<void**>(&orig_CWaterLevel_RenderWater),
                                   g_hooks.render_water)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_ZN11CWaterLevel22RenderTransparentWaterEv",
                                   reinterpret_cast<void*>(&HookOf_CWaterLevel_RenderTransparentWater),
                                   reinterpret_cast<void**>(&orig_CWaterLevel_RenderTransparentWater),
                                   g_hooks.render_transparent_water)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(
                     aml_iface,
                     "_ZN14CGrassRenderer13DrawTriPlantsEP10PPTriPlantiPP8RpAtomicP11RwMatrixTag",
                     reinterpret_cast<void*>(&HookOf_CGrassRenderer_DrawTriPlants),
                     reinterpret_cast<void**>(&orig_CGrassRenderer_DrawTriPlants),
                     g_hooks.grass_draw_tri_plants)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_ZN14CGrassRenderer20SetGlobalWindBendingEf",
                                   reinterpret_cast<void*>(&HookOf_CGrassRenderer_SetGlobalWindBending),
                                   reinterpret_cast<void**>(&orig_CGrassRenderer_SetGlobalWindBending),
                                   g_hooks.grass_set_wind)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_ZN9CRenderer11RenderRoadsEv",
                                   reinterpret_cast<void*>(&HookOf_CRenderer_RenderRoads),
                                   reinterpret_cast<void**>(&orig_CRenderer_RenderRoads),
                                   g_hooks.renderer_roads)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_ZN9CRenderer24RenderEverythingBarRoadsEv",
                                   reinterpret_cast<void*>(&HookOf_CRenderer_RenderEverythingBarRoads),
                                   reinterpret_cast<void**>(&orig_CRenderer_RenderEverythingBarRoads),
                                   g_hooks.renderer_bar_roads)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_ZN9CRenderer22RenderFadingInEntitiesEv",
                                   reinterpret_cast<void*>(&HookOf_CRenderer_RenderFadingInEntities),
                                   reinterpret_cast<void**>(&orig_CRenderer_RenderFadingInEntities),
                                   g_hooks.renderer_fading)
                     ? 1
                     : 0;
    hooks_hit += InstallSingleHook(aml_iface,
                                   "_Z14AND_TouchEventiiii",
                                   reinterpret_cast<void*>(&HookOf_AND_TouchEvent),
                                   reinterpret_cast<void**>(&orig_AND_TouchEvent),
                                   g_hooks.touch_event)
                     ? 1
                     : 0;

    int data_hit = 0;
    data_hit += ResolveDataSymbol(aml_iface, "TheCamera", g_data.the_camera) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle19m_vecDirnLightToSunE", g_data.vec_dirn_light_to_sun) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle13m_VectorToSunE", g_data.vector_to_sun) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle20m_CurrentStoredValueE", g_data.current_stored_value) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle10m_fFarClipE", g_data.far_clip) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle17m_nShadowStrengthE", g_data.shadow_strength) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle13m_fWaterAlphaE", g_data.water_alpha) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN10CTimeCycle19m_nAmbientGreen_ObjE", g_data.ambient_green_obj) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN8CWeather4WindE", g_data.weather_wind) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN8CWeather14UnderWaternessE", g_data.weather_underwaterness) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN8CWeather8SunGlareE", g_data.weather_sun_glare) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN8CWeather12Foggyness_SFE", g_data.weather_foggyness_sf) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN8CWeather8HeatHazeE", g_data.weather_heat_haze) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN8CWeather14NewWeatherTypeE", g_data.new_weather_type) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN7CClouds12ms_colourTopE", g_data.clouds_colour_top) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN7CClouds15ms_colourBottomE", g_data.clouds_colour_bottom) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN6CClock18ms_nGameClockHoursE", g_data.clock_hours) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN6CClock20ms_nGameClockMinutesE", g_data.clock_minutes) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN6CClock20ms_nGameClockSecondsE", g_data.clock_seconds) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN12CPointLights7aLightsE", g_data.point_lights) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_ZN12CPointLights9NumLightsE", g_data.num_point_lights) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_Z18OS_ScreenGetWidthv", g_data.screen_get_width) ? 1 : 0;
    data_hit += ResolveDataSymbol(aml_iface, "_Z18OS_ScreenGetHeightv", g_data.screen_get_height) ? 1 : 0;

    if (logger) {
        logger->Info("GameBridge: resolved %d/11 hooks and %d/23 data/helper symbols from %s",
                     hooks_hit, data_hit, kGTASALibName);
    }

    return g_hooks.render_scene && g_hooks.render_2d_stuff;
}

FrameState CaptureFrameState(const GraphicsConfig& cfg) {
    FrameState fs;

    // Faithful San Andreas daylight fallback palette.
    fs.sun_color = {1.0f, 0.94f, 0.84f};
    fs.ambient_color = {0.35f, 0.38f, 0.44f};
    fs.sky_top = {0.28f, 0.48f, 0.82f};
    fs.sky_bottom = {0.76f, 0.82f, 0.90f};
    fs.fog_color = {0.72f, 0.78f, 0.86f};
    fs.shadow_strength = cfg.shadow_strength;

    const bool has_cam = TryReadCameraPos(fs.cam_pos);

    // Sun direction: prefer live CTimeCycle::m_vecDirnLightToSun, falling back to
    // CTimeCycle::m_VectorToSun[m_CurrentStoredValue] (clamped [0, 15]).
    auto is_valid_sun_vec = [](const CVectorRaw& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
               (static_cast<double>(v.x) * v.x +
                static_cast<double>(v.y) * v.y +
                static_cast<double>(v.z) * v.z) >= 1e-10;
    };
    Vec3 raw_sun{};
    if (g_data.vec_dirn_light_to_sun && is_valid_sun_vec(*g_data.vec_dirn_light_to_sun)) {
        raw_sun = {g_data.vec_dirn_light_to_sun->x,
                   g_data.vec_dirn_light_to_sun->y,
                   g_data.vec_dirn_light_to_sun->z};
    } else if (g_data.vector_to_sun) {
        const int sun_idx = g_data.current_stored_value
                                ? std::clamp<int>(static_cast<int>(*g_data.current_stored_value), 0, 15)
                                : 0;
        raw_sun = {g_data.vector_to_sun[sun_idx].x,
                   g_data.vector_to_sun[sun_idx].y,
                   g_data.vector_to_sun[sun_idx].z};
    }
    fs.sun_dir = SafeNormalizeSunDir(raw_sun);

    // Live CTimeCycle table index: [hour_slot (0..7)][weather_slot (0..22)], bounded < 184.
    const int clock_hour = g_data.clock_hours ? static_cast<int>(*g_data.clock_hours) : 0;
    const int hour_slot = std::min<int>(clock_hour / 3, kTimeCycleNumHours - 1);
    const int weather_slot = g_data.new_weather_type
                                 ? std::clamp<int>(static_cast<int>(*g_data.new_weather_type),
                                                   0,
                                                   kTimeCycleNumWeathers - 1)
                                 : 0;
    const int table_idx = std::clamp<int>(
        hour_slot * kTimeCycleNumWeathers + weather_slot, 0, kTimeCycleTableSize - 1);

    // CTimeCycle tables: m_fFarClip is int16_t[8][23]; m_nShadowStrength, m_fWaterAlpha,
    // and m_nAmbientGreen_Obj are uint8_t[8][23].
    if (g_data.far_clip) {
        fs.far_clip = std::clamp(
            static_cast<float>(g_data.far_clip[table_idx]), kMinValidFarClip, kMaxValidFarClip);
    }
    if (g_data.shadow_strength) {
        fs.shadow_strength = std::clamp(
            static_cast<float>(g_data.shadow_strength[table_idx]) / 255.0f, 0.0f, 1.0f);
    }
    if (g_data.water_alpha) {
        fs.water_alpha = std::clamp(
            static_cast<float>(g_data.water_alpha[table_idx]) / 255.0f, 0.0f, 1.0f);
    }

    if (g_data.ambient_green_obj) {
        // Only m_nAmbientGreen_Obj is in the verified symbol list; use its normalized
        // luminance as neutral ambient until AmbientRed/AmbientBlue are verified.
        const float amb = std::clamp(
            static_cast<float>(g_data.ambient_green_obj[table_idx]) / 255.0f, 0.0f, 1.0f);
        fs.ambient_color = {amb, amb, amb};
    }

    // Weather scalars.
    fs.wind = LoadClampedFloat(g_data.weather_wind, 0.25f, 0.0f, 4.0f);
    fs.underwaterness = LoadClampedFloat(g_data.weather_underwaterness, 0.0f, 0.0f, 1.0f);
    fs.sun_glare = LoadClampedFloat(g_data.weather_sun_glare, 0.0f, 0.0f, 4.0f);
    fs.foggyness_sf = LoadClampedFloat(g_data.weather_foggyness_sf, 0.0f, 0.0f, 4.0f);
    fs.heat_haze = LoadClampedFloat(g_data.weather_heat_haze, 0.0f, 0.0f, 4.0f);

    // Sky/cloud colors (CRGBA bytes -> 0..1 RGB).
    if (g_data.clouds_colour_top) {
        fs.sky_top = {
            static_cast<float>(g_data.clouds_colour_top->r) / 255.0f,
            static_cast<float>(g_data.clouds_colour_top->g) / 255.0f,
            static_cast<float>(g_data.clouds_colour_top->b) / 255.0f,
        };
    }
    if (g_data.clouds_colour_bottom) {
        fs.sky_bottom = {
            static_cast<float>(g_data.clouds_colour_bottom->r) / 255.0f,
            static_cast<float>(g_data.clouds_colour_bottom->g) / 255.0f,
            static_cast<float>(g_data.clouds_colour_bottom->b) / 255.0f,
        };
        // Blend horizon cloud tone slightly with cool atmospheric haze for fog fallback.
        fs.fog_color = LerpVec3(fs.sky_bottom, {0.72f, 0.78f, 0.86f}, 0.25f);
    }

    // Clock (CClock: uint8_t hours, uint8_t minutes, uint16_t seconds).
    if (g_data.clock_hours && g_data.clock_minutes) {
        const float hours = static_cast<float>(std::min<uint8_t>(*g_data.clock_hours, 23u));
        const float mins = static_cast<float>(std::min<uint8_t>(*g_data.clock_minutes, 59u));
        const float secs = g_data.clock_seconds
                               ? static_cast<float>(std::min<uint16_t>(*g_data.clock_seconds, 59u))
                               : 0.0f;
        fs.clock_seconds = hours * 3600.0f + mins * 60.0f + secs;
    } else if (g_data.clock_minutes && g_data.clock_seconds) {
        const float mins = static_cast<float>(std::min<uint8_t>(*g_data.clock_minutes, 59u));
        const float secs = static_cast<float>(std::min<uint16_t>(*g_data.clock_seconds, 59u));
        fs.clock_seconds = mins * 60.0f + secs;
    } else {
        fs.clock_seconds = static_cast<float>(GetMonotonicSeconds());
    }

    // Screen dimensions.
    if (g_data.screen_get_width) {
        const int w = g_data.screen_get_width();
        if (w > 0) {
            fs.screen_w = w;
        }
    }
    if (g_data.screen_get_height) {
        const int h = g_data.screen_get_height();
        if (h > 0) {
            fs.screen_h = h;
        }
    }

    // Dynamic point lights (vanilla fixed CPointLights array; NOT an FLA 7.6 pool).
    if (g_data.point_lights && g_data.num_point_lights && cfg.max_point_lights > 0) {
        const int32_t raw_count = *g_data.num_point_lights;
        const int32_t count = std::clamp<int32_t>(raw_count, 0, kMaxVanillaPointLights);
        std::vector<PointLightData> raw_lights;
        raw_lights.reserve(static_cast<std::size_t>(count));

        for (int32_t i = 0; i < count; ++i) {
            const CPointLightRaw& src = g_data.point_lights[i];
            if (src.type == 2u) {
                continue;  // PLTYPE_DARKLIGHT (subtractive).
            }
            if (!IsPlausibleCoord(src.pos) ||
                !std::isfinite(src.range) || src.range <= 0.0f || src.range > kMaxValidLightRange ||
                !std::isfinite(src.red) || !std::isfinite(src.green) || !std::isfinite(src.blue)) {
                continue;
            }
            const float r = std::max(0.0f, src.red);
            const float g = std::max(0.0f, src.green);
            const float b = std::max(0.0f, src.blue);
            const float intensity = std::max({r, g, b});
            if (intensity <= 0.0f) {
                continue;
            }

            PointLightData out;
            out.pos = src.pos;
            out.color = {r, g, b};
            out.radius = src.range;
            out.intensity = intensity;
            raw_lights.push_back(out);
        }

        fs.lights = SelectClosestLights(
            raw_lights, fs.cam_pos, static_cast<std::size_t>(cfg.max_point_lights));
    }

    fs.valid = has_cam || g_data.vec_dirn_light_to_sun != nullptr ||
               g_data.vector_to_sun != nullptr || g_data.far_clip != nullptr;
    return fs;
}

bool IsInGrassDraw() {
    return g_grass_draw_depth > 0;
}

bool IsInShadowPass() {
    return g_in_shadow_pass;
}

}  // namespace igfx
