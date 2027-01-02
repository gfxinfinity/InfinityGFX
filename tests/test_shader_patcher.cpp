#include "test_harness.hpp"
#include "core/shader_patcher.hpp"

#include <cstddef>
#include <string>

namespace {

size_t CountOccurrences(const std::string& haystack, const std::string& needle) {
    size_t count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

std::string FirstLine(const std::string& s) {
    const size_t eol = s.find('\n');
    if (eol == std::string::npos) {
        return s;
    }
    if (eol > 0 && s[eol - 1] == '\r') {
        return s.substr(0, eol - 1);
    }
    return s.substr(0, eol);
}

void ExpectAllIgfxUniformsPresent(const std::string& src) {
    static constexpr const char* kDecls[] = {
        "uniform vec3 u_igfxSunDir;",
        "uniform vec3 u_igfxSunColor;",
        "uniform vec3 u_igfxAmbientColor;",
        "uniform vec3 u_igfxFogColor;",
        "uniform float u_igfxTime;",
        "uniform float u_igfxWind;",
        "uniform float u_igfxExposure;",
        "uniform float u_igfxShadowStrength;",
        "uniform float u_igfxEnabled;",
    };
    for (const char* decl : kDecls) {
        IGFX_EXPECT_EQ(CountOccurrences(src, decl), size_t(1));
    }
}

}  // namespace

IGFX_TEST(ClassifyVehicleEnvMapShader) {
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "uniform mat4 EnvXform;\n"
        "attribute vec3 Position;\n"
        "attribute vec3 Normal;\n"
        "varying vec2 Out_Tex0;\n"
        "varying vec2 Out_EnvTex;\n"
        "void main() {\n"
        "    gl_Position = ProjMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = Position.xy;\n"
        "    Out_EnvTex = (EnvXform * vec4(Normal, 0.0)).xy;\n"
        "}\n";
    const char* fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "uniform sampler2D EnvMap;\n"
        "uniform float EnvMapCoef;\n"
        "varying vec2 Out_Tex0;\n"
        "varying vec2 Out_EnvTex;\n"
        "void main() {\n"
        "    vec4 base = texture2D(Sampler0, Out_Tex0);\n"
        "    vec4 env = texture2D(EnvMap, Out_EnvTex) * EnvMapCoef;\n"
        "    gl_FragColor = base + env;\n"
        "}\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, vs, fs)),
                   static_cast<int>(igfx::ShaderKind::Vehicle));
    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::Vehicle)),
                   std::string("Vehicle"));
}

IGFX_TEST(ClassifySkinnedPedShader) {
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "uniform mat4 Bones[32];\n"
        "attribute vec3 Position;\n"
        "attribute vec4 BoneWeight;\n"
        "attribute vec4 BoneIndices;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    mat4 skin = Bones[int(BoneIndices.x)] * BoneWeight.x;\n"
        "    gl_Position = ProjMatrix * skin * vec4(Position, 1.0);\n"
        "    Out_Tex0 = Position.xy;\n"
        "}\n";
    const char* fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_FragColor = texture2D(Sampler0, Out_Tex0);\n"
        "}\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, vs, fs)),
                   static_cast<int>(igfx::ShaderKind::Ped));
    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::Ped)),
                   std::string("Ped"));
}

IGFX_TEST(ClassifyWorldShader) {
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "uniform mat4 ViewMatrix;\n"
        "attribute vec3 Position;\n"
        "attribute vec2 TexCoord0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_Position = ProjMatrix * ViewMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = TexCoord0;\n"
        "}\n";
    const char* fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_FragColor = texture2D(Sampler0, Out_Tex0);\n"
        "}\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, vs, fs)),
                   static_cast<int>(igfx::ShaderKind::World));
    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::World)),
                   std::string("World"));
}

IGFX_TEST(ClassifyFoliageWithDiscardAndHints) {
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "attribute vec2 TexCoord0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_Position = ProjMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = TexCoord0;\n"
        "}\n";
    const char* fs_grass =
        "#version 100\n"
        "precision mediump float;\n"
        "// Grass alpha cutout\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    vec4 col = texture2D(Sampler0, Out_Tex0);\n"
        "    if (col.a < 0.5) discard;\n"
        "    gl_FragColor = col;\n"
        "}\n";
    const char* fs_generic_alpha =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    vec4 col = texture2D(Sampler0, Out_Tex0);\n"
        "    if (col.a < 0.5) discard;\n"
        "    gl_FragColor = col;\n"
        "}\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, vs, fs_grass)),
                   static_cast<int>(igfx::ShaderKind::Foliage));
    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(igfx::kIgfxFlagFoliage, vs, fs_generic_alpha)),
                   static_cast<int>(igfx::ShaderKind::Foliage));
    // `discard;` without plant/grass/foliage hint or flag falls back to World.
    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, vs, fs_generic_alpha)),
                   static_cast<int>(igfx::ShaderKind::World));
}

IGFX_TEST(ClassifyWaterAndSkyShaders) {
    const char* world_vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() { gl_Position = ProjMatrix * vec4(Position, 1.0); Out_Tex0 = Position.xy; }\n";
    const char* water_fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "uniform vec4 u_waterParams;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() { gl_FragColor = texture2D(Sampler0, Out_Tex0) * u_waterParams; }\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, world_vs, water_fs)),
                   static_cast<int>(igfx::ShaderKind::Water));
    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(igfx::kIgfxFlagWater, world_vs,
                   "precision mediump float; void main() { gl_FragColor = vec4(0.0); }")),
                   static_cast<int>(igfx::ShaderKind::Water));

    const char* sky_vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "varying vec3 v_Dir;\n"
        "void main() {\n"
        "    v_Dir = normalize(Position);\n"
        "    vec4 p = ProjMatrix * vec4(Position, 1.0);\n"
        "    gl_Position = p.xyww;\n"
        "}\n";
    const char* sky_fs =
        "#version 100\n"
        "precision mediump float;\n"
        "varying vec3 v_Dir;\n"
        "void main() { gl_FragColor = vec4(normalize(v_Dir) * 0.5 + 0.5, 1.0); }\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, sky_vs, sky_fs)),
                   static_cast<int>(igfx::ShaderKind::Sky));
    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(igfx::kIgfxFlagSky, world_vs, sky_fs)),
                   static_cast<int>(igfx::ShaderKind::Sky));

    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::Unknown)), std::string("Unknown"));
    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::Water)), std::string("Water"));
    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::Foliage)), std::string("Foliage"));
    IGFX_EXPECT_EQ(std::string(igfx::ShaderKindName(igfx::ShaderKind::Sky)), std::string("Sky"));
}

IGFX_TEST(UnknownMinimalShaderReturnsVerbatim) {
    const char* vs =
        "#version 100\n"
        "attribute vec4 a_pos;\n"
        "void main() {\n"
        "    gl_Position = a_pos;\n"
        "}\n";
    const char* fs =
        "#version 100\n"
        "precision mediump float;\n"
        "void main() {\n"
        "    gl_FragColor = vec4(1.0);\n"
        "}\n";

    const igfx::PatchResult res = igfx::PatchShaderSource(0, vs, fs);
    IGFX_EXPECT_TRUE(!res.patched);
    IGFX_EXPECT_EQ(static_cast<int>(res.kind), static_cast<int>(igfx::ShaderKind::Unknown));
    IGFX_EXPECT_EQ(res.vs, std::string(vs));
    IGFX_EXPECT_EQ(res.fs, std::string(fs));
}

IGFX_TEST(PatchIdempotencyGuard) {
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_Position = ProjMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = Position.xy;\n"
        "}\n";
    const char* fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_FragColor = texture2D(Sampler0, Out_Tex0);\n"
        "}\n";

    const igfx::PatchResult first = igfx::PatchShaderSource(0, vs, fs);
    IGFX_EXPECT_TRUE(first.patched);
    IGFX_EXPECT_EQ(static_cast<int>(first.kind), static_cast<int>(igfx::ShaderKind::World));
    IGFX_EXPECT_TRUE(first.vs.find("// INFINITYGFX_PATCHED") != std::string::npos);
    IGFX_EXPECT_TRUE(first.fs.find("// INFINITYGFX_PATCHED") != std::string::npos);
    IGFX_EXPECT_TRUE(first.vs.find("/* IGFX_VS_HOOK */") != std::string::npos);
    IGFX_EXPECT_TRUE(first.fs.find("/* IGFX_FS_HOOK */") != std::string::npos);
    ExpectAllIgfxUniformsPresent(first.vs);
    ExpectAllIgfxUniformsPresent(first.fs);

    const igfx::PatchResult second =
        igfx::PatchShaderSource(0, first.vs.c_str(), first.fs.c_str());
    IGFX_EXPECT_TRUE(!second.patched);
    IGFX_EXPECT_EQ(static_cast<int>(second.kind), static_cast<int>(igfx::ShaderKind::World));
    IGFX_EXPECT_EQ(second.vs, first.vs);
    IGFX_EXPECT_EQ(second.fs, first.fs);
}

IGFX_TEST(NullAndEmptyInputsReturnSafely) {
    const char* valid_vs =
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "void main() { gl_Position = ProjMatrix * vec4(Position, 1.0); }\n";
    const char* valid_fs =
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "void main() { gl_FragColor = texture2D(Sampler0, vec2(0.0)); }\n";

    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(0, nullptr, nullptr)),
                   static_cast<int>(igfx::ShaderKind::Unknown));
    IGFX_EXPECT_EQ(static_cast<int>(igfx::ClassifyShader(igfx::kIgfxFlagWater, nullptr, "")),
                   static_cast<int>(igfx::ShaderKind::Unknown));

    const igfx::PatchResult r1 = igfx::PatchShaderSource(0, nullptr, nullptr);
    IGFX_EXPECT_TRUE(!r1.patched);
    IGFX_EXPECT_EQ(static_cast<int>(r1.kind), static_cast<int>(igfx::ShaderKind::Unknown));
    IGFX_EXPECT_EQ(r1.vs, std::string(""));
    IGFX_EXPECT_EQ(r1.fs, std::string(""));

    const igfx::PatchResult r2 = igfx::PatchShaderSource(0, "", valid_fs);
    IGFX_EXPECT_TRUE(!r2.patched);
    IGFX_EXPECT_EQ(static_cast<int>(r2.kind), static_cast<int>(igfx::ShaderKind::Unknown));

    const igfx::PatchResult r3 = igfx::PatchShaderSource(0, valid_vs, nullptr);
    IGFX_EXPECT_TRUE(!r3.patched);
    IGFX_EXPECT_EQ(static_cast<int>(r3.kind), static_cast<int>(igfx::ShaderKind::Unknown));
}

IGFX_TEST(Version100StaysLine1AndDeclsStayVerbatim) {
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "uniform mat4 ModelMatrix;\n"
        "attribute vec3 Position;\n"
        "attribute vec2 TexCoord0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main(void) {\n"
        "    gl_Position = ProjMatrix * ModelMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = TexCoord0;\n"
        "}\n";
    const char* fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "uniform float u_igfxTime;\n"
        "varying vec2 Out_Tex0;\n"
        "void main(void) {\n"
        "    gl_FragColor = texture2D(Sampler0, Out_Tex0) + vec4(u_igfxTime * 0.0);\n"
        "}\n";

    igfx::PatchOptions opts;
    opts.extra_vs_hook = "    gl_Position.y += 0.0 * u_igfxWind;";
    opts.extra_fs_hook = "    gl_FragColor.rgb *= u_igfxExposure;";

    const igfx::PatchResult res = igfx::PatchShaderSource(0, vs, fs, opts);
    IGFX_EXPECT_TRUE(res.patched);
    IGFX_EXPECT_EQ(FirstLine(res.vs), std::string("#version 100"));
    IGFX_EXPECT_EQ(FirstLine(res.fs), std::string("#version 100"));

    // Existing declarations must remain verbatim and in original relative order.
    const size_t p_proj = res.vs.find("uniform mat4 ProjMatrix;");
    const size_t p_model = res.vs.find("uniform mat4 ModelMatrix;");
    const size_t p_pos = res.vs.find("attribute vec3 Position;");
    const size_t p_tex = res.vs.find("attribute vec2 TexCoord0;");
    const size_t p_out = res.vs.find("varying vec2 Out_Tex0;");
    IGFX_EXPECT_TRUE(p_proj != std::string::npos);
    IGFX_EXPECT_TRUE(p_model != std::string::npos && p_proj < p_model);
    IGFX_EXPECT_TRUE(p_pos != std::string::npos && p_model < p_pos);
    IGFX_EXPECT_TRUE(p_tex != std::string::npos && p_pos < p_tex);
    IGFX_EXPECT_TRUE(p_out != std::string::npos && p_tex < p_out);

    IGFX_EXPECT_TRUE(res.fs.find("precision mediump float;") != std::string::npos);
    IGFX_EXPECT_TRUE(res.fs.find("uniform sampler2D Sampler0;") != std::string::npos);
    IGFX_EXPECT_TRUE(res.fs.find("varying vec2 Out_Tex0;") != std::string::npos);

    // Pre-existing u_igfxTime in FS must not be duplicated.
    IGFX_EXPECT_EQ(CountOccurrences(res.fs, "uniform float u_igfxTime;"), size_t(1));
    ExpectAllIgfxUniformsPresent(res.vs);
    ExpectAllIgfxUniformsPresent(res.fs);

    // Custom hook snippets injected inside main() right after markers.
    IGFX_EXPECT_TRUE(res.vs.find("/* IGFX_VS_HOOK */\n    gl_Position.y += 0.0 * u_igfxWind;") !=
                     std::string::npos);
    IGFX_EXPECT_TRUE(res.fs.find("/* IGFX_FS_HOOK */\n    gl_FragColor.rgb *= u_igfxExposure;") !=
                     std::string::npos);
}

IGFX_TEST(PatchNoVersionWithIfdefAndHelperFunction) {
    const char* vs =
        "#ifdef GL_ES\n"
        "precision highp float;\n"
        "#endif\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "vec4 TransformPos(vec3 p) {\n"
        "    return ProjMatrix * vec4(p, 1.0);\n"
        "}\n"
        "void main() {\n"
        "    gl_Position = TransformPos(Position);\n"
        "}\n";
    const char* fs =
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "void main() {\n"
        "    gl_FragColor = texture2D(Sampler0, vec2(0.5)); // } brace in comment\n"
        "}\n";

    const igfx::PatchResult res = igfx::PatchShaderSource(0, vs, fs);
    IGFX_EXPECT_TRUE(res.patched);
    IGFX_EXPECT_EQ(FirstLine(res.vs), std::string("// INFINITYGFX_PATCHED"));
    IGFX_EXPECT_EQ(FirstLine(res.fs), std::string("// INFINITYGFX_PATCHED"));

    // Uniforms must be injected after #ifdef/#endif and ProjMatrix, before TransformPos.
    const size_t p_endif = res.vs.find("#endif");
    const size_t p_sun = res.vs.find("uniform vec3 u_igfxSunDir;");
    const size_t p_helper = res.vs.find("vec4 TransformPos");
    IGFX_EXPECT_TRUE(p_endif != std::string::npos);
    IGFX_EXPECT_TRUE(p_sun != std::string::npos && p_endif < p_sun);
    IGFX_EXPECT_TRUE(p_helper != std::string::npos && p_sun < p_helper);

    // Hook must still land before the real closing brace of main().
    const size_t p_comment = res.fs.find("// } brace in comment");
    const size_t p_hook = res.fs.find("/* IGFX_FS_HOOK */");
    IGFX_EXPECT_TRUE(p_comment != std::string::npos);
    IGFX_EXPECT_TRUE(p_hook != std::string::npos && p_comment < p_hook);
}

IGFX_TEST(WaterAndFoliageHooksAreIsolatedByShaderKind) {
    const char* world_vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "attribute vec2 TexCoord0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_Position = ProjMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = TexCoord0;\n"
        "}\n";
    const char* world_fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_FragColor = texture2D(Sampler0, Out_Tex0);\n"
        "}\n";
    const char* grass_fs =
        "#version 100\n"
        "precision mediump float;\n"
        "// Grass plant alpha\n"
        "uniform sampler2D Sampler0;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    vec4 col = texture2D(Sampler0, Out_Tex0);\n"
        "    if (col.a < 0.5) discard;\n"
        "    gl_FragColor = col;\n"
        "}\n";
    const char* water_fs =
        "#version 100\n"
        "precision mediump float;\n"
        "uniform sampler2D Sampler0;\n"
        "uniform vec4 u_waterParams;\n"
        "varying vec2 Out_Tex0;\n"
        "void main() {\n"
        "    gl_FragColor = texture2D(Sampler0, Out_Tex0) * u_waterParams;\n"
        "}\n";

    igfx::PatchOptions opts;
    opts.extra_fs_hook = "    // WORLD_LIGHT_HOOK";
    opts.water_fs_hook = "    // WATER_SNIPPET_HOOK";
    opts.foliage_vs_hook = "    // FOLIAGE_WIND_HOOK";

    // World must NOT receive foliage sway or water hook.
    const igfx::PatchResult world_res = igfx::PatchShaderSource(0, world_vs, world_fs, opts);
    IGFX_EXPECT_TRUE(world_res.patched);
    IGFX_EXPECT_EQ(static_cast<int>(world_res.kind), static_cast<int>(igfx::ShaderKind::World));
    IGFX_EXPECT_TRUE(world_res.vs.find("FOLIAGE_WIND_HOOK") == std::string::npos);
    IGFX_EXPECT_TRUE(world_res.fs.find("WATER_SNIPPET_HOOK") == std::string::npos);
    IGFX_EXPECT_TRUE(world_res.fs.find("WORLD_LIGHT_HOOK") != std::string::npos);

    // Foliage must receive foliage sway hook + foliage uniforms, and NOT water hook.
    const igfx::PatchResult foliage_res =
        igfx::PatchShaderSource(igfx::kIgfxFlagFoliage, world_vs, grass_fs, opts);
    IGFX_EXPECT_TRUE(foliage_res.patched);
    IGFX_EXPECT_EQ(static_cast<int>(foliage_res.kind), static_cast<int>(igfx::ShaderKind::Foliage));
    IGFX_EXPECT_TRUE(foliage_res.vs.find("FOLIAGE_WIND_HOOK") != std::string::npos);
    IGFX_EXPECT_TRUE(foliage_res.vs.find("uniform float u_igfxWindStrength;") != std::string::npos);
    IGFX_EXPECT_TRUE(foliage_res.vs.find("uniform float u_igfxProximityBend;") != std::string::npos);
    IGFX_EXPECT_TRUE(foliage_res.vs.find("#define IGFX_HAS_POSITION 1") != std::string::npos);
    IGFX_EXPECT_TRUE(foliage_res.vs.find("#define IGFX_HAS_TEXCOORD0 1") != std::string::npos);
    IGFX_EXPECT_TRUE(foliage_res.fs.find("WATER_SNIPPET_HOOK") == std::string::npos);

    // Water must receive water hook + resolved copy uniforms, and NOT foliage/world hooks.
    const igfx::PatchResult water_res = igfx::PatchShaderSource(0, world_vs, water_fs, opts);
    IGFX_EXPECT_TRUE(water_res.patched);
    IGFX_EXPECT_EQ(static_cast<int>(water_res.kind), static_cast<int>(igfx::ShaderKind::Water));
    IGFX_EXPECT_TRUE(water_res.fs.find("WATER_SNIPPET_HOOK") != std::string::npos);
    IGFX_EXPECT_TRUE(water_res.fs.find("WORLD_LIGHT_HOOK") == std::string::npos);
    IGFX_EXPECT_TRUE(water_res.vs.find("FOLIAGE_WIND_HOOK") == std::string::npos);
    IGFX_EXPECT_TRUE(water_res.fs.find("uniform float u_igfxHasDepthCopy;") != std::string::npos);
    IGFX_EXPECT_TRUE(water_res.fs.find("uniform sampler2D u_igfxSceneColorCopy;") != std::string::npos);
    IGFX_EXPECT_TRUE(water_res.fs.find("uniform sampler2D u_igfxSceneDepthCopy;") != std::string::npos);
    IGFX_EXPECT_TRUE(water_res.fs.find("#define IGFX_HAS_OUT_TEX0 1") != std::string::npos);
}

IGFX_TEST(ClassifyDetailMapWorldNotVehicle) {
    // Matches verified GTA:SA Android v2.10 detail-map world shader from crash dump,
    // which reuses the `EnvMap` sampler name alongside `DetailTiling`.
    const char* vs =
        "#version 100\n"
        "uniform mat4 ProjMatrix;\n"
        "attribute vec3 Position;\n"
        "attribute vec2 TexCoord0;\n"
        "varying mediump vec2 Out_Tex0;\n"
        "varying mediump float Out_FogAmt;\n"
        "varying lowp vec4 Out_Color;\n"
        "void main() {\n"
        "    gl_Position = ProjMatrix * vec4(Position, 1.0);\n"
        "    Out_Tex0 = TexCoord0;\n"
        "    Out_FogAmt = 0.0;\n"
        "    Out_Color = vec4(1.0);\n"
        "}\n";
    const char* fs =
        "precision mediump float;\n"
        "uniform sampler2D Diffuse;\n"
        "uniform sampler2D EnvMap;\n"
        "uniform float DetailTiling;\n"
        "uniform lowp vec3 FogColor;\n"
        "varying mediump vec2 Out_Tex0;\n"
        "varying mediump float Out_FogAmt;\n"
        "varying lowp vec4 Out_Color;\n"
        "void main() {\n"
        "    vec4 c = texture2D(Diffuse, Out_Tex0);\n"
        "    c.rgb *= texture2D(EnvMap, Out_Tex0 * DetailTiling).rgb * 2.0;\n"
        "    c.rgb = mix(c.rgb, FogColor, Out_FogAmt);\n"
        "    gl_FragColor = c * Out_Color;\n"
        "}\n";

    igfx::PatchOptions opts;
    opts.extra_fs_hook = "    // WORLD_LIGHT_HOOK";
    opts.vehicle_fs_hook = "    // VEHICLE_FLAKE_HOOK";

    const igfx::PatchResult res = igfx::PatchShaderSource(0, vs, fs, opts);
    IGFX_EXPECT_TRUE(res.patched);
    IGFX_EXPECT_EQ(static_cast<int>(res.kind), static_cast<int>(igfx::ShaderKind::World));
    IGFX_EXPECT_TRUE(res.fs.find("VEHICLE_FLAKE_HOOK") == std::string::npos);
    IGFX_EXPECT_TRUE(res.fs.find("WORLD_LIGHT_HOOK") != std::string::npos);
}
