#include "core/shader_patcher.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace igfx {
namespace {

constexpr const char* kPatchedMarker = "// INFINITYGFX_PATCHED";
constexpr const char* kVsHookMarker  = "/* IGFX_VS_HOOK */";
constexpr const char* kFsHookMarker  = "/* IGFX_FS_HOOK */";

struct UniformSpec {
    const char* type;
    const char* name;
};

constexpr UniformSpec kIgfxUniforms[] = {
    {"vec3",  "u_igfxSunDir"},
    {"vec3",  "u_igfxSunColor"},
    {"vec3",  "u_igfxAmbientColor"},
    {"vec3",  "u_igfxFogColor"},
    {"float", "u_igfxTime"},
    {"float", "u_igfxWind"},
    {"float", "u_igfxExposure"},
    {"float", "u_igfxShadowStrength"},
    {"float", "u_igfxEnabled"},
};

constexpr UniformSpec kWaterFsUniforms[] = {
    {"vec3",      "u_igfxCamPos"},
    {"vec3",      "u_igfxSkyTop"},
    {"vec3",      "u_igfxSkyBottom"},
    {"float",     "u_igfxWaterRefraction"},
    {"float",     "u_igfxWaterAlpha"},
    {"float",     "u_igfxHasDepthCopy"},
    {"vec2",      "u_igfxResolution"},
    {"float",     "u_igfxFarClip"},
    {"sampler2D", "u_igfxSceneColorCopy"},
    {"sampler2D", "u_igfxSceneDepthCopy"},
};

constexpr UniformSpec kFoliageVsUniforms[] = {
    {"vec3",  "u_igfxCamPos"},
    {"float", "u_igfxWindStrength"},
    {"float", "u_igfxProximityBend"},
};

bool IsIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool IsIdentChar(char c) {
    return IsIdentStart(c) || (c >= '0' && c <= '9');
}

bool IsHorizSpace(char c) {
    return c == ' ' || c == '\t';
}

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

bool ContainsRaw(const char* haystack, const char* needle) {
    if (haystack == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    const std::string h(haystack);
    return h.find(needle) != std::string::npos;
}

bool ContainsAny(const char* vs_src, const char* fs_src, const char* const* needles, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (ContainsRaw(vs_src, needles[i]) || ContainsRaw(fs_src, needles[i])) {
            return true;
        }
    }
    return false;
}

size_t SkipLineComment(const std::string& s, size_t i) {
    i += 2;
    while (i < s.size() && s[i] != '\n') {
        ++i;
    }
    return i;
}

size_t SkipBlockComment(const std::string& s, size_t i) {
    i += 2;
    while (i + 1 < s.size()) {
        if (s[i] == '*' && s[i + 1] == '/') {
            return i + 2;
        }
        ++i;
    }
    return s.size();
}

size_t SkipSpaceAndComments(const std::string& s, size_t i) {
    while (i < s.size()) {
        if (IsSpace(s[i])) {
            ++i;
        } else if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            i = SkipLineComment(s, i);
        } else if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            i = SkipBlockComment(s, i);
        } else {
            break;
        }
    }
    return i;
}

size_t SkipPreprocessorLine(const std::string& s, size_t i) {
    while (i < s.size()) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '\n') {
            i += 2;
            continue;
        }
        if (s[i] == '\\' && i + 2 < s.size() && s[i + 1] == '\r' && s[i + 2] == '\n') {
            i += 3;
            continue;
        }
        if (s[i] == '\n') {
            return i + 1;
        }
        ++i;
    }
    return s.size();
}

bool ContainsIdentifierOutsideComments(const std::string& s, const char* ident) {
    if (ident == nullptr || ident[0] == '\0') {
        return false;
    }
    const std::string target(ident);
    size_t i = 0;
    while (i < s.size()) {
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            i = SkipLineComment(s, i);
            continue;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            i = SkipBlockComment(s, i);
            continue;
        }
        if (IsIdentStart(s[i])) {
            const size_t start = i;
            ++i;
            while (i < s.size() && IsIdentChar(s[i])) {
                ++i;
            }
            if (i - start == target.size() && s.compare(start, target.size(), target) == 0) {
                return true;
            }
            continue;
        }
        ++i;
    }
    return false;
}

bool HasDiscardStatement(const char* fs_src) {
    if (fs_src == nullptr) {
        return false;
    }
    const std::string s(fs_src);
    size_t i = 0;
    while (i < s.size()) {
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            i = SkipLineComment(s, i);
            continue;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            i = SkipBlockComment(s, i);
            continue;
        }
        if (IsIdentStart(s[i])) {
            const size_t start = i;
            ++i;
            while (i < s.size() && IsIdentChar(s[i])) {
                ++i;
            }
            if (i - start == 7 && s.compare(start, 7, "discard") == 0) {
                const size_t after = SkipSpaceAndComments(s, i);
                if (after < s.size() && s[after] == ';') {
                    return true;
                }
            }
            continue;
        }
        ++i;
    }
    return false;
}

// Inserts `// INFINITYGFX_PATCHED` on line 2 if line 1 is `#version ...`, else on line 1.
// Returns the byte offset immediately after the inserted marker line.
size_t InsertPatchedMarker(std::string& s) {
    size_t i = 0;
    while (i < s.size() && IsHorizSpace(s[i])) {
        ++i;
    }
    const std::string marker_line = std::string(kPatchedMarker) + "\n";
    if (s.compare(i, 8, "#version") == 0 &&
        (i + 8 == s.size() || IsSpace(s[i + 8]))) {
        size_t eol = i + 8;
        while (eol < s.size() && s[eol] != '\n') {
            ++eol;
        }
        if (eol < s.size() && s[eol] == '\n') {
            const size_t pos = eol + 1;
            s.insert(pos, marker_line);
            return pos + marker_line.size();
        }
        s.push_back('\n');
        const size_t pos = s.size();
        s.append(marker_line);
        return pos + marker_line.size();
    }
    s.insert(0, marker_line);
    return marker_line.size();
}

// Advances past trailing horizontal whitespace, an optional `//...` comment, and newline
// on the current line ONLY if there is no further code token on that line.
size_t ConsumeTrailingLineBreakIfEmpty(const std::string& s, size_t pos) {
    size_t p = pos;
    while (p < s.size() && IsHorizSpace(s[p])) {
        ++p;
    }
    if (p + 1 < s.size() && s[p] == '/' && s[p + 1] == '/') {
        p = SkipLineComment(s, p);
    }
    if (p < s.size() && s[p] == '\r') {
        ++p;
    }
    if (p < s.size() && s[p] == '\n') {
        return p + 1;
    }
    return pos;
}

size_t FindMatchingRParen(const std::string& s, size_t lparen_pos) {
    int depth = 1;
    size_t i = lparen_pos + 1;
    while (i < s.size()) {
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            i = SkipLineComment(s, i);
            continue;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            i = SkipBlockComment(s, i);
            continue;
        }
        if (s[i] == '(') {
            ++depth;
        } else if (s[i] == ')') {
            --depth;
            if (depth == 0) {
                return i;
            }
        }
        ++i;
    }
    return s.size();
}

// Finds a safe top-level insertion offset for InfinityGFX uniforms after all
// `#version` / `precision` / `attribute` / `varying` / `uniform` / `struct`
// declarations and before the first function definition (and outside `#if` blocks).
size_t FindUniformInsertionPoint(const std::string& s, size_t min_pos) {
    size_t safe_after_decls = min_pos;
    int brace_depth = 0;
    int pp_depth = 0;
    bool at_line_start = true;
    size_t i = min_pos;

    while (i < s.size()) {
        if (at_line_start) {
            size_t p = i;
            while (p < s.size() && IsHorizSpace(s[p])) {
                ++p;
            }
            if (p < s.size() && s[p] == '#') {
                size_t dir_start = p + 1;
                while (dir_start < s.size() && IsHorizSpace(s[dir_start])) {
                    ++dir_start;
                }
                size_t dir_end = dir_start;
                while (dir_end < s.size() && IsIdentChar(s[dir_end])) {
                    ++dir_end;
                }
                const std::string dir = s.substr(dir_start, dir_end - dir_start);
                const size_t next_line = SkipPreprocessorLine(s, p);
                if (dir == "if" || dir == "ifdef" || dir == "ifndef") {
                    ++pp_depth;
                } else if (dir == "endif") {
                    if (pp_depth > 0) {
                        --pp_depth;
                    }
                    if (pp_depth == 0 && brace_depth == 0) {
                        safe_after_decls = next_line;
                    }
                } else if (pp_depth == 0 && brace_depth == 0 &&
                           dir != "else" && dir != "elif") {
                    safe_after_decls = next_line;
                }
                i = next_line;
                at_line_start = true;
                continue;
            }
        }

        const char ch = s[i];
        if (ch == '\n') {
            ++i;
            at_line_start = true;
            continue;
        }
        if (IsSpace(ch)) {
            ++i;
            continue;
        }
        if (i + 1 < s.size() && ch == '/' && s[i + 1] == '/') {
            i = SkipLineComment(s, i);
            at_line_start = false;
            continue;
        }
        if (i + 1 < s.size() && ch == '/' && s[i + 1] == '*') {
            i = SkipBlockComment(s, i);
            at_line_start = false;
            continue;
        }

        at_line_start = false;

        if (ch == '{') {
            ++brace_depth;
            ++i;
            continue;
        }
        if (ch == '}') {
            if (brace_depth > 0) {
                --brace_depth;
            }
            ++i;
            continue;
        }
        if (ch == ';' && brace_depth == 0 && pp_depth == 0) {
            i = ConsumeTrailingLineBreakIfEmpty(s, i + 1);
            safe_after_decls = i;
            at_line_start = (i > 0 && s[i - 1] == '\n');
            continue;
        }
        if (ch == '(' && brace_depth == 0) {
            const size_t rparen = FindMatchingRParen(s, i);
            if (rparen < s.size()) {
                const size_t after_rparen = SkipSpaceAndComments(s, rparen + 1);
                if (after_rparen < s.size() && s[after_rparen] == '{') {
                    // First function definition reached; insert uniforms before it
                    // (or before the enclosing `#if` block if inside one).
                    return safe_after_decls;
                }
                i = rparen + 1;
                continue;
            }
        }
        ++i;
    }

    return safe_after_decls;
}

std::string BuildMissingUniformBlock(const std::string& s,
                                     const UniformSpec* specs,
                                     size_t count) {
    std::string block;
    for (size_t i = 0; i < count; ++i) {
        const UniformSpec& u = specs[i];
        if (!ContainsIdentifierOutsideComments(s, u.name)) {
            block += "uniform ";
            block += u.type;
            block += ' ';
            block += u.name;
            block += ";\n";
        }
    }
    return block;
}

std::string BuildStageHeaderExtras(const std::string& s,
                                   ShaderKind kind,
                                   bool is_vertex_stage) {
    std::string block = BuildMissingUniformBlock(
        s, kIgfxUniforms, sizeof(kIgfxUniforms) / sizeof(kIgfxUniforms[0]));

    if (!is_vertex_stage && kind == ShaderKind::Water) {
        block += BuildMissingUniformBlock(
            s, kWaterFsUniforms, sizeof(kWaterFsUniforms) / sizeof(kWaterFsUniforms[0]));
        if (ContainsIdentifierOutsideComments(s, "Out_Tex0") &&
            !ContainsIdentifierOutsideComments(s, "IGFX_HAS_OUT_TEX0")) {
            block += "#define IGFX_HAS_OUT_TEX0 1\n";
        }
    } else if (is_vertex_stage && kind == ShaderKind::Foliage) {
        block += BuildMissingUniformBlock(
            s, kFoliageVsUniforms, sizeof(kFoliageVsUniforms) / sizeof(kFoliageVsUniforms[0]));
        if (ContainsIdentifierOutsideComments(s, "Position") &&
            !ContainsIdentifierOutsideComments(s, "IGFX_HAS_POSITION")) {
            block += "#define IGFX_HAS_POSITION 1\n";
        }
        if (ContainsIdentifierOutsideComments(s, "TexCoord0") &&
            !ContainsIdentifierOutsideComments(s, "IGFX_HAS_TEXCOORD0")) {
            block += "#define IGFX_HAS_TEXCOORD0 1\n";
        }
    }

    return block;
}

bool IsValidMainParamList(const std::string& s, size_t lparen, size_t rparen) {
    const size_t first = SkipSpaceAndComments(s, lparen + 1);
    if (first >= rparen) {
        return true;  // `()`
    }
    if (rparen - first >= 4 &&
        s.compare(first, 4, "void") == 0 &&
        (first + 4 == rparen || !IsIdentChar(s[first + 4]))) {
        const size_t after_void = SkipSpaceAndComments(s, first + 4);
        return after_void >= rparen;  // `(void)`
    }
    return false;
}

// Locates the closing `}` of `void main(...) { ... }`.
bool FindMainClosingBrace(const std::string& s, size_t& out_close_brace_pos) {
    int brace_depth = 0;
    bool at_line_start = true;
    size_t i = 0;

    while (i < s.size()) {
        if (at_line_start) {
            size_t p = i;
            while (p < s.size() && IsHorizSpace(s[p])) {
                ++p;
            }
            if (p < s.size() && s[p] == '#') {
                i = SkipPreprocessorLine(s, p);
                at_line_start = true;
                continue;
            }
        }

        const char ch = s[i];
        if (ch == '\n') {
            ++i;
            at_line_start = true;
            continue;
        }
        if (IsSpace(ch)) {
            ++i;
            continue;
        }
        if (i + 1 < s.size() && ch == '/' && s[i + 1] == '/') {
            i = SkipLineComment(s, i);
            continue;
        }
        if (i + 1 < s.size() && ch == '/' && s[i + 1] == '*') {
            i = SkipBlockComment(s, i);
            at_line_start = false;
            continue;
        }

        at_line_start = false;

        if (ch == '{') {
            ++brace_depth;
            ++i;
            continue;
        }
        if (ch == '}') {
            if (brace_depth > 0) {
                --brace_depth;
            }
            ++i;
            continue;
        }

        if (brace_depth == 0 && IsIdentStart(ch)) {
            const size_t start = i;
            ++i;
            while (i < s.size() && IsIdentChar(s[i])) {
                ++i;
            }
            if (i - start == 4 && s.compare(start, 4, "void") == 0) {
                const size_t p_main = SkipSpaceAndComments(s, i);
                if (p_main + 4 <= s.size() && s.compare(p_main, 4, "main") == 0 &&
                    (p_main + 4 == s.size() || !IsIdentChar(s[p_main + 4]))) {
                    const size_t lparen = SkipSpaceAndComments(s, p_main + 4);
                    if (lparen < s.size() && s[lparen] == '(') {
                        const size_t rparen = FindMatchingRParen(s, lparen);
                        if (rparen < s.size() && IsValidMainParamList(s, lparen, rparen)) {
                            const size_t lbrace = SkipSpaceAndComments(s, rparen + 1);
                            if (lbrace < s.size() && s[lbrace] == '{') {
                                // Scan `main` body for matching closing brace.
                                int body_depth = 1;
                                size_t k = lbrace + 1;
                                bool body_line_start = false;
                                while (k < s.size()) {
                                    if (body_line_start) {
                                        size_t hp = k;
                                        while (hp < s.size() && IsHorizSpace(s[hp])) {
                                            ++hp;
                                        }
                                        if (hp < s.size() && s[hp] == '#') {
                                            k = SkipPreprocessorLine(s, hp);
                                            body_line_start = true;
                                            continue;
                                        }
                                    }
                                    const char bc = s[k];
                                    if (bc == '\n') {
                                        ++k;
                                        body_line_start = true;
                                        continue;
                                    }
                                    if (IsSpace(bc)) {
                                        ++k;
                                        continue;
                                    }
                                    if (k + 1 < s.size() && bc == '/' && s[k + 1] == '/') {
                                        k = SkipLineComment(s, k);
                                        continue;
                                    }
                                    if (k + 1 < s.size() && bc == '/' && s[k + 1] == '*') {
                                        k = SkipBlockComment(s, k);
                                        body_line_start = false;
                                        continue;
                                    }
                                    body_line_start = false;
                                    if (bc == '{') {
                                        ++body_depth;
                                    } else if (bc == '}') {
                                        --body_depth;
                                        if (body_depth == 0) {
                                            out_close_brace_pos = k;
                                            return true;
                                        }
                                    }
                                    ++k;
                                }
                                return false;
                            }
                        }
                    }
                }
            }
            continue;
        }
        ++i;
    }
    return false;
}

void InjectHookBeforeMainClose(std::string& s,
                               const char* hook_marker,
                               const char* extra_hook) {
    size_t close_pos = 0;
    if (!FindMainClosingBrace(s, close_pos)) {
        return;
    }

    // Walk back across leading indentation on the closing brace's line so the
    // closing brace keeps its original indentation.
    size_t line_indent_start = close_pos;
    while (line_indent_start > 0 && IsHorizSpace(s[line_indent_start - 1])) {
        --line_indent_start;
    }
    const bool brace_has_own_line =
        (line_indent_start == 0 || s[line_indent_start - 1] == '\n');
    const size_t insert_pos = brace_has_own_line ? line_indent_start : close_pos;

    std::string payload;
    if (!brace_has_own_line) {
        payload.push_back('\n');
    }
    payload += "    ";
    payload += hook_marker;
    payload.push_back('\n');

    if (extra_hook != nullptr && extra_hook[0] != '\0') {
        payload += extra_hook;
        if (payload.back() != '\n') {
            payload.push_back('\n');
        }
    }

    s.insert(insert_pos, payload);
}

std::string PatchSingleStage(const char* src,
                             ShaderKind kind,
                             bool is_vertex_stage,
                             const char* hook_marker,
                             const char* extra_hook) {
    std::string out(src);

    const size_t after_marker = InsertPatchedMarker(out);

    const std::string uniform_block = BuildStageHeaderExtras(out, kind, is_vertex_stage);
    if (!uniform_block.empty()) {
        const size_t insert_pos = FindUniformInsertionPoint(out, after_marker);
        std::string to_insert;
        if (insert_pos > 0 && out[insert_pos - 1] != '\n') {
            to_insert.push_back('\n');
        }
        to_insert += uniform_block;
        out.insert(insert_pos, to_insert);
    }

    InjectHookBeforeMainClose(out, hook_marker, extra_hook);
    return out;
}

}  // namespace

const char* ShaderKindName(ShaderKind k) {
    switch (k) {
        case ShaderKind::Unknown: return "Unknown";
        case ShaderKind::World:   return "World";
        case ShaderKind::Vehicle: return "Vehicle";
        case ShaderKind::Ped:     return "Ped";
        case ShaderKind::Water:   return "Water";
        case ShaderKind::Foliage: return "Foliage";
        case ShaderKind::Sky:     return "Sky";
    }
    return "Unknown";
}

ShaderKind ClassifyShader(uint32_t rq_flags, const char* vs_src, const char* fs_src) {
    const bool vs_empty = (vs_src == nullptr || vs_src[0] == '\0');
    const bool fs_empty = (fs_src == nullptr || fs_src[0] == '\0');
    if (vs_empty && fs_empty) {
        return ShaderKind::Unknown;
    }

    // 1. Water
    static constexpr const char* kWaterHints[] = {"u_water", "Water"};
    if ((rq_flags & kIgfxFlagWater) != 0 ||
        ContainsAny(vs_src, fs_src, kWaterHints, sizeof(kWaterHints) / sizeof(kWaterHints[0]))) {
        return ShaderKind::Water;
    }

    // 2. Sky
    static constexpr const char* kSkyHints[] = {"Cloud", "Sky", "u_sun"};
    const bool has_normals =
        ContainsRaw(vs_src, "Normal") ||
        ContainsRaw(fs_src, "Normal") ||
        (vs_src != nullptr && ContainsIdentifierOutsideComments(vs_src, "normal")) ||
        (fs_src != nullptr && ContainsIdentifierOutsideComments(fs_src, "normal"));
    const bool has_far_depth =
        ContainsRaw(vs_src, "gl_Position.xyww") || ContainsRaw(vs_src, ".xyww");
    if ((rq_flags & kIgfxFlagSky) != 0 ||
        ContainsAny(vs_src, fs_src, kSkyHints, sizeof(kSkyHints) / sizeof(kSkyHints[0])) ||
        (!has_normals && has_far_depth)) {
        return ShaderKind::Sky;
    }

    // 3. Foliage (alpha-test discard + plant/grass/foliage hint, or explicit flag)
    static constexpr const char* kFoliageHints[] = {"Plant", "Grass", "Foliage"};
    if ((rq_flags & kIgfxFlagFoliage) != 0 ||
        (HasDiscardStatement(fs_src) &&
         ContainsAny(vs_src, fs_src, kFoliageHints, sizeof(kFoliageHints) / sizeof(kFoliageHints[0])))) {
        return ShaderKind::Foliage;
    }

    // 4. Vehicle (environment map / specular reflection).
    // Note: GTA:SA Android v2.10 reuses `EnvMap` on world detail-map shaders that also
    // declare `DetailTiling`; exclude `DetailTiling` so world geometry never gets car paint.
    const bool is_world_detail = ContainsRaw(vs_src, "DetailTiling") || ContainsRaw(fs_src, "DetailTiling");
    static constexpr const char* kVehicleHints[] = {
        "EnvMapCoef", "Reflect", "u_envMap", "EnvXform", "Out_Refl"
    };
    if (!is_world_detail &&
        ContainsAny(vs_src, fs_src, kVehicleHints, sizeof(kVehicleHints) / sizeof(kVehicleHints[0]))) {
        return ShaderKind::Vehicle;
    }

    // 5. Ped (skinning / bone matrices)
    static constexpr const char* kPedHints[] = {
        "Bones", "Weight", "Indices", "Skin", "u_bone"
    };
    if (ContainsAny(vs_src, fs_src, kPedHints, sizeof(kPedHints) / sizeof(kPedHints[0]))) {
        return ShaderKind::Ped;
    }

    // 6. World (general lit/fogged 3D shader)
    // Match both synthetic/generic RenderWare names (Sampler0) and verified
    // GTA:SA Android v2.10 Mobile ES 1.00 names (Diffuse, Out_FogAmt, FogColor).
    static constexpr const char* kWorldSamplerHints[] = {"Sampler0", "Diffuse"};
    static constexpr const char* kWorldXformHints[] = {
        "Proj", "View", "Model", "Out_FogAmt", "FogColor"
    };
    if (ContainsRaw(fs_src, "gl_FragColor") &&
        ContainsAny(vs_src, fs_src, kWorldSamplerHints, sizeof(kWorldSamplerHints) / sizeof(kWorldSamplerHints[0])) &&
        ContainsAny(vs_src, fs_src, kWorldXformHints, sizeof(kWorldXformHints) / sizeof(kWorldXformHints[0]))) {
        return ShaderKind::World;
    }

    return ShaderKind::Unknown;
}

PatchResult PatchShaderSource(uint32_t rq_flags, const char* vs_src, const char* fs_src) {
    return PatchShaderSource(rq_flags, vs_src, fs_src, PatchOptions{});
}

PatchResult PatchShaderSource(uint32_t rq_flags,
                              const char* vs_src,
                              const char* fs_src,
                              const PatchOptions& options) {
    PatchResult result;
    if (vs_src == nullptr || vs_src[0] == '\0' || fs_src == nullptr || fs_src[0] == '\0') {
        result.patched = false;
        result.kind = ShaderKind::Unknown;
        if (vs_src != nullptr) {
            result.vs = vs_src;
        }
        if (fs_src != nullptr) {
            result.fs = fs_src;
        }
        return result;
    }

    result.kind = ClassifyShader(rq_flags, vs_src, fs_src);

    // Idempotency guard: never double-patch if either stage already carries the marker.
    if (ContainsRaw(vs_src, kPatchedMarker) || ContainsRaw(fs_src, kPatchedMarker)) {
        result.patched = false;
        result.vs = vs_src;
        result.fs = fs_src;
        return result;
    }

    if (result.kind == ShaderKind::Unknown) {
        result.patched = false;
        result.vs = vs_src;
        result.fs = fs_src;
        return result;
    }

    const char* vs_hook = options.extra_vs_hook;
    if (result.kind == ShaderKind::Foliage &&
        options.foliage_vs_hook != nullptr &&
        options.foliage_vs_hook[0] != '\0') {
        vs_hook = options.foliage_vs_hook;
    }

    const char* fs_hook = options.extra_fs_hook;
    if (result.kind == ShaderKind::Water &&
        options.water_fs_hook != nullptr &&
        options.water_fs_hook[0] != '\0') {
        fs_hook = options.water_fs_hook;
    } else if (result.kind == ShaderKind::Vehicle &&
               options.vehicle_fs_hook != nullptr &&
               options.vehicle_fs_hook[0] != '\0') {
        fs_hook = options.vehicle_fs_hook;
    } else if (result.kind == ShaderKind::Sky || result.kind == ShaderKind::Foliage) {
        // Never inject world lighting hooks into sky domes, clouds, or alpha-cutout foliage.
        fs_hook = nullptr;
    }

    result.vs = PatchSingleStage(vs_src, result.kind, true, kVsHookMarker, vs_hook);
    result.fs = PatchSingleStage(fs_src, result.kind, false, kFsHookMarker, fs_hook);
    result.patched = true;
    return result;
}

}  // namespace igfx
