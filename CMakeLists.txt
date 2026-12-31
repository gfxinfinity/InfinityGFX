cmake_minimum_required(VERSION 3.18)
project(InfinityGFX LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(INFINITYGFX_HOST_TESTS "Build host C++ unit tests" OFF)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(EMBEDDED_SHADERS_HPP "${CMAKE_CURRENT_SOURCE_DIR}/src/generated/embedded_shaders.hpp")
file(GLOB_RECURSE IGFX_SHADER_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.glsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vert"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.frag"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.vs"
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.fs"
)

add_custom_command(
    OUTPUT "${EMBEDDED_SHADERS_HPP}"
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_shaders.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
            "${EMBEDDED_SHADERS_HPP}"
    DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/embed_shaders.py"
        ${IGFX_SHADER_FILES}
    COMMENT "Embedding GLSL shaders into src/generated/embedded_shaders.hpp"
    VERBATIM
)

add_custom_target(generate_embedded_shaders DEPENDS "${EMBEDDED_SHADERS_HPP}")

if(ANDROID)
    add_library(InfinityGFX SHARED
        src/main.cpp
        src/core/config.cpp
        src/core/gesture.cpp
        src/core/lighting_math.cpp
        src/core/shader_patcher.cpp
        src/hooks/game_bridge.cpp
        src/hooks/gl_hooks.cpp
        src/renderer/fbo_manager.cpp
        src/renderer/shader_manager.cpp
    )
    set_target_properties(InfinityGFX PROPERTIES OUTPUT_NAME "InfinityGFX")
    add_dependencies(InfinityGFX generate_embedded_shaders)
    target_include_directories(InfinityGFX PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/deps/aml"
    )
    target_compile_options(InfinityGFX PRIVATE
        -Wall
        -Wextra
        -Wno-unused-parameter
        -fvisibility=hidden
    )
    target_link_libraries(InfinityGFX PRIVATE
        EGL
        GLESv3
        log
        android
        dl
    )
endif()

if(INFINITYGFX_HOST_TESTS AND NOT ANDROID)
    enable_testing()

    file(GLOB IGFX_HOST_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp"
    )

    if(NOT IGFX_HOST_TEST_SOURCES)
        set(IGFX_SMOKE_TEST "${CMAKE_CURRENT_BINARY_DIR}/generated_smoke_test.cpp")
        file(WRITE "${IGFX_SMOKE_TEST}" [=[
#include "test_harness.hpp"
#include "generated/embedded_shaders.hpp"

IGFX_TEST(EmbeddedShadersFallbackSmoke) {
    IGFX_EXPECT_TRUE(igfx::embedded::Find("nonexistent.frag") == nullptr);
}

int main() {
    return IGFX_RUN_TESTS();
}
]=])
        set(IGFX_HOST_TEST_SOURCES "${IGFX_SMOKE_TEST}")
    else()
        set(IGFX_TEST_MAIN "${CMAKE_CURRENT_BINARY_DIR}/generated_test_main.cpp")
        file(WRITE "${IGFX_TEST_MAIN}" [=[
#include "test_harness.hpp"

int main() {
    return IGFX_RUN_TESTS();
}
]=])
        list(APPEND IGFX_HOST_TEST_SOURCES "${IGFX_TEST_MAIN}")
    endif()

    add_executable(infinitygfx_tests
        ${IGFX_HOST_TEST_SOURCES}
        src/core/config.cpp
        src/core/gesture.cpp
        src/core/lighting_math.cpp
        src/core/shader_patcher.cpp
    )
    add_dependencies(infinitygfx_tests generate_embedded_shaders)
    target_include_directories(infinitygfx_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests"
    )
    if(MSVC)
        target_compile_options(infinitygfx_tests PRIVATE /W4)
    else()
        target_compile_options(infinitygfx_tests PRIVATE -Wall -Wextra)
    endif()

    add_test(NAME infinitygfx_tests COMMAND infinitygfx_tests)
endif()
