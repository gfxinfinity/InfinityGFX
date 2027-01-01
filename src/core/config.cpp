#include "core/config.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <locale>
#include <sstream>

namespace igfx {
namespace {

std::string Trim(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

int SnapToNearest(int value, std::initializer_list<int> allowed) {
    int best = *allowed.begin();
    long long best_dist = std::llabs(static_cast<long long>(value) - best);
    for (int candidate : allowed) {
        const long long dist = std::llabs(static_cast<long long>(value) - candidate);
        if (dist < best_dist) {
            best = candidate;
            best_dist = dist;
        }
    }
    return best;
}

bool ParseBool(const std::string& raw, bool& out) {
    const std::string lower = ToLowerAscii(raw);
    if (lower == "true" || lower == "1" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "false" || lower == "0" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

bool ParseInt(const std::string& raw, int& out) {
    if (raw.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const long parsed = std::strtol(raw.c_str(), &end, 10);
    if (end == raw.c_str() || *end != '\0' || errno == ERANGE) {
        return false;
    }
    if (parsed < std::numeric_limits<int>::min() || parsed > std::numeric_limits<int>::max()) {
        return false;
    }
    out = static_cast<int>(parsed);
    return true;
}

bool ParseFloat(const std::string& raw, float& out) {
    if (raw.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(raw.c_str(), &end);
    if (end == raw.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

bool ParsePreset(const std::string& raw, Preset& out) {
    const std::string lower = ToLowerAscii(raw);
    if (lower == "low" || lower == "0") {
        out = Preset::Low;
        return true;
    }
    if (lower == "medium" || lower == "1") {
        out = Preset::Medium;
        return true;
    }
    if (lower == "high" || lower == "2") {
        out = Preset::High;
        return true;
    }
    return false;
}

void AppendMessage(std::string* err, size_t line_num, const std::string& msg) {
    if (!err) {
        return;
    }
    if (!err->empty()) {
        err->push_back('\n');
    }
    *err += "line " + std::to_string(line_num) + ": " + msg;
}

}  // namespace

GraphicsConfig MakePreset(Preset p) {
    GraphicsConfig cfg;
    switch (p) {
        case Preset::Low:
            cfg.preset = Preset::Low;
            cfg.hdr_enabled = false;
            cfg.bloom_enabled = false;
            cfg.mist_intensity = 0.0f;
            cfg.fxaa_enabled = false;
            cfg.shadows_enabled = true;
            cfg.shadow_resolution = 512;
            cfg.shadow_distance = 45.0f;
            cfg.water_refraction = false;
            cfg.foliage_proximity_bend = false;
            cfg.clouds_enabled = true;
            cfg.cloud_scale = 0.25f;
            cfg.cloud_steps = 8;
            cfg.godrays_enabled = false;
            cfg.max_point_lights = 4;
            break;

        case Preset::Medium:
            cfg.preset = Preset::Medium;
            cfg.hdr_enabled = true;
            cfg.bloom_intensity = 0.30f;
            cfg.mist_intensity = 0.55f;
            cfg.fxaa_enabled = true;
            cfg.shadow_resolution = 1024;
            cfg.shadow_distance = 70.0f;
            cfg.water_refraction = true;
            cfg.foliage_proximity_bend = false;
            cfg.cloud_scale = 0.35f;
            cfg.cloud_steps = 16;
            cfg.godrays_strength = 0.40f;
            cfg.max_point_lights = 8;
            break;

        case Preset::High:
        default:
            cfg.preset = Preset::High;
            break;
    }
    return cfg;
}

const char* PresetName(Preset p) {
    switch (p) {
        case Preset::Low:
            return "Low";
        case Preset::Medium:
            return "Medium";
        case Preset::High:
        default:
            return "High";
    }
}

std::string SerializeConfig(const GraphicsConfig& cfg) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());

    auto write_bool = [&oss](const char* key, bool val) {
        oss << key << "=" << (val ? "true" : "false") << "\n";
    };
    auto write_int = [&oss](const char* key, int val) {
        oss << key << "=" << val << "\n";
    };
    auto write_float = [&oss](const char* key, float val) {
        oss << key << "=" << val << "\n";
    };

    oss << "[InfinityGFX]\n";
    oss << "preset=" << PresetName(cfg.preset) << "\n";
    write_bool("hdr_enabled", cfg.hdr_enabled);
    write_bool("bloom_enabled", cfg.bloom_enabled);
    write_float("bloom_intensity", cfg.bloom_intensity);
    write_float("mist_intensity", cfg.mist_intensity);
    write_bool("tone_mapping_enabled", cfg.tone_mapping_enabled);
    write_float("exposure", cfg.exposure);
    write_float("warmth", cfg.warmth);
    write_float("saturation", cfg.saturation);
    write_float("contrast", cfg.contrast);
    write_float("vignette", cfg.vignette);
    write_float("bloom_threshold", cfg.bloom_threshold);
    write_float("split_tone", cfg.split_tone);
    write_bool("fxaa_enabled", cfg.fxaa_enabled);
    write_bool("shadows_enabled", cfg.shadows_enabled);
    write_int("shadow_resolution", cfg.shadow_resolution);
    write_float("shadow_distance", cfg.shadow_distance);
    write_float("shadow_strength", cfg.shadow_strength);
    write_bool("water_enabled", cfg.water_enabled);
    write_bool("water_refraction", cfg.water_refraction);
    write_bool("foliage_wind_enabled", cfg.foliage_wind_enabled);
    write_float("foliage_wind_strength", cfg.foliage_wind_strength);
    write_bool("foliage_proximity_bend", cfg.foliage_proximity_bend);
    write_bool("clouds_enabled", cfg.clouds_enabled);
    write_float("cloud_scale", cfg.cloud_scale);
    write_int("cloud_steps", cfg.cloud_steps);
    write_bool("godrays_enabled", cfg.godrays_enabled);
    write_float("godrays_strength", cfg.godrays_strength);
    write_int("max_point_lights", cfg.max_point_lights);
    write_int("menu_toggle_fingers", cfg.menu_toggle_fingers);
    return oss.str();
}

bool ParseConfig(const std::string& ini, GraphicsConfig& out, std::string* err) {
    if (err) {
        err->clear();
    }

    bool ok = true;
    size_t pos = 0;
    size_t line_num = 0;

    while (pos <= ini.size()) {
        const size_t nl = ini.find('\n', pos);
        const std::string raw_line =
            (nl == std::string::npos) ? ini.substr(pos) : ini.substr(pos, nl - pos);
        ++line_num;

        const std::string line = Trim(raw_line);
        if (!line.empty() && line[0] != '#' && line[0] != ';') {
            if (line[0] == '[') {
                if (line.back() != ']') {
                    AppendMessage(err, line_num, "malformed section header '" + line + "'");
                    ok = false;
                }
            } else {
                const size_t eq = line.find('=');
                if (eq == std::string::npos) {
                    AppendMessage(err, line_num, "missing '=' in line '" + line + "'");
                    ok = false;
                } else {
                    const std::string key = ToLowerAscii(Trim(line.substr(0, eq)));
                    const std::string val = Trim(line.substr(eq + 1));

                    if (key.empty()) {
                        AppendMessage(err, line_num, "empty key");
                        ok = false;
                    } else if (key == "preset") {
                        Preset p = out.preset;
                        if (!ParsePreset(val, p)) {
                            AppendMessage(err, line_num, "invalid preset '" + val + "'");
                            ok = false;
                        } else {
                            out.preset = p;
                        }
                    } else {
                        auto set_bool = [&](bool& target) {
                            bool b = false;
                            if (!ParseBool(val, b)) {
                                AppendMessage(err, line_num, "invalid bool for '" + key + "': '" + val + "'");
                                ok = false;
                            } else {
                                target = b;
                            }
                        };
                        auto set_float = [&](float& target, float lo, float hi) {
                            float f = 0.0f;
                            if (!ParseFloat(val, f)) {
                                AppendMessage(err, line_num, "invalid float for '" + key + "': '" + val + "'");
                                ok = false;
                            } else {
                                target = std::clamp(f, lo, hi);
                            }
                        };
                        auto set_int_clamped = [&](int& target, int lo, int hi) {
                            int i = 0;
                            if (!ParseInt(val, i)) {
                                AppendMessage(err, line_num, "invalid int for '" + key + "': '" + val + "'");
                                ok = false;
                            } else {
                                target = std::clamp(i, lo, hi);
                            }
                        };
                        auto set_int_snapped = [&](int& target, std::initializer_list<int> allowed) {
                            int i = 0;
                            if (!ParseInt(val, i)) {
                                AppendMessage(err, line_num, "invalid int for '" + key + "': '" + val + "'");
                                ok = false;
                            } else {
                                target = SnapToNearest(i, allowed);
                            }
                        };

                        if (key == "hdr_enabled") {
                            set_bool(out.hdr_enabled);
                        } else if (key == "bloom_enabled") {
                            set_bool(out.bloom_enabled);
                        } else if (key == "bloom_intensity") {
                            set_float(out.bloom_intensity, 0.0f, 2.0f);
                        } else if (key == "mist_intensity") {
                            set_float(out.mist_intensity, 0.0f, 2.0f);
                        } else if (key == "tone_mapping_enabled") {
                            set_bool(out.tone_mapping_enabled);
                        } else if (key == "exposure") {
                            set_float(out.exposure, 0.25f, 4.0f);
                        } else if (key == "warmth") {
                            set_float(out.warmth, -0.5f, 0.5f);
                        } else if (key == "saturation") {
                            set_float(out.saturation, 0.5f, 1.6f);
                        } else if (key == "contrast") {
                            set_float(out.contrast, 0.0f, 0.5f);
                        } else if (key == "vignette") {
                            set_float(out.vignette, 0.0f, 0.5f);
                        } else if (key == "bloom_threshold") {
                            set_float(out.bloom_threshold, 0.4f, 1.0f);
                        } else if (key == "split_tone") {
                            set_float(out.split_tone, 0.0f, 2.0f);
                        } else if (key == "fxaa_enabled") {
                            set_bool(out.fxaa_enabled);
                        } else if (key == "shadows_enabled") {
                            set_bool(out.shadows_enabled);
                        } else if (key == "shadow_resolution") {
                            set_int_snapped(out.shadow_resolution, {512, 1024, 2048});
                        } else if (key == "shadow_distance") {
                            set_float(out.shadow_distance, 20.0f, 200.0f);
                        } else if (key == "shadow_strength") {
                            set_float(out.shadow_strength, 0.0f, 1.0f);
                        } else if (key == "water_enabled") {
                            set_bool(out.water_enabled);
                        } else if (key == "water_refraction") {
                            set_bool(out.water_refraction);
                        } else if (key == "foliage_wind_enabled") {
                            set_bool(out.foliage_wind_enabled);
                        } else if (key == "foliage_wind_strength") {
                            set_float(out.foliage_wind_strength, 0.0f, 2.0f);
                        } else if (key == "foliage_proximity_bend") {
                            set_bool(out.foliage_proximity_bend);
                        } else if (key == "clouds_enabled") {
                            set_bool(out.clouds_enabled);
                        } else if (key == "cloud_scale") {
                            set_float(out.cloud_scale, 0.25f, 0.5f);
                        } else if (key == "cloud_steps") {
                            set_int_snapped(out.cloud_steps, {8, 16, 24});
                        } else if (key == "godrays_enabled") {
                            set_bool(out.godrays_enabled);
                        } else if (key == "godrays_strength") {
                            set_float(out.godrays_strength, 0.0f, 2.0f);
                        } else if (key == "max_point_lights") {
                            set_int_snapped(out.max_point_lights, {4, 8, 16});
                        } else if (key == "menu_toggle_fingers") {
                            set_int_clamped(out.menu_toggle_fingers, 2, 5);
                        } else {
                            AppendMessage(err, line_num, "unknown key '" + key + "'");
                        }
                    }
                }
            }
        }

        if (nl == std::string::npos) {
            break;
        }
        pos = nl + 1;
    }

    return ok;
}

}  // namespace igfx
