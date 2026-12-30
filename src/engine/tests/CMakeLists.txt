find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

function(add_starlight_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE starlight GTest::gtest_main)
    gtest_discover_tests(${target})
endfunction()

add_starlight_test(starlight-event-tests
    "event/EventSystem.test.cpp"
)

add_starlight_test(starlight-window-tests
    "window/Window.test.cpp"
)

add_starlight_test(starlight-camera-tests
    "camera/Camera.test.cpp"
)

add_starlight_test(starlight-runtime-tests
    "runtime/ThreadSafeQueue.test.cpp"
    "runtime/EventLoop.test.cpp"
)

add_starlight_test(starlight-core-tests
    "core/FlatMap.test.cpp"
    "core/Error.test.cpp"
    "core/Math.test.cpp"
)

add_starlight_test(starlight-renderer-tests
    "renderer/Textures.test.cpp"
    "renderer/Renderer.test.cpp"
    "renderer/FrameGraph.test.cpp"
    "renderer/ForwardRenderPath.test.cpp"
    "renderer/PostProcessing.test.cpp"
    "renderer/ShaderBindings.test.cpp"
    "renderer/Depth.test.cpp"
    "renderer/DirectionalShadowProjection.test.cpp"
    "renderer/PointShadowProjection.test.cpp"
)

add_starlight_test(starlight-scene-tests
    "scene/Scene.test.cpp"
    "scene/JsonSceneFile.test.cpp"
)

add_starlight_test(starlight-geometry-tests
    "geometry/IndexedPositions.test.cpp"
    "geometry/Cube.test.cpp"
    "geometry/Sphere.test.cpp"
)

add_starlight_test(starlight-asset-tests
    "asset/HdrPanoramaLoader.test.cpp"
    "asset/ShaderReflection.test.cpp"
    "asset/AssetSystem.test.cpp"
    "asset/Model.test.cpp"
)
target_include_directories(starlight-asset-tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)

# Keep the allocation-failure injector in its own executable.
add_starlight_test(starlight-asset-allocation-tests
    "asset/AssetAllocation.test.cpp"
)

if (APPLE)
    add_starlight_test(starlight-app-tests
        "app/Application.test.cpp"
    )

    add_starlight_test(starlight-metal-geometry-tests
        "renderer/MetalGeometry.test.cpp"
        "renderer/MetalDepth.test.cpp"
        "renderer/MetalFrameDepth.test.cpp"
        "renderer/MetalSkybox.test.cpp"
        "renderer/MetalStoredDepth.test.cpp"
    )

    target_compile_definitions(starlight-metal-geometry-tests PRIVATE
        STARLIGHT_TRIANGLE_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/triangle.metallib"
        STARLIGHT_SKYBOX_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/sky/skybox.metallib"
        STARLIGHT_SIMPLE_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/simple.metallib"
        STARLIGHT_UNLIT_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/unlit.metallib"
        STARLIGHT_SHADOW_CASTER_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/shadow_caster.metallib"
        STARLIGHT_SHADOWED_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/shadowed.metallib"
        STARLIGHT_INDEXED_DEPTH_CUBE_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/tests/indexed_depth_cube.metallib"
        STARLIGHT_POINT_SHADOW_VISIBILITY_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/tests/point_shadow_visibility.metallib"
        STARLIGHT_METALLIC_ROUGHNESS_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/metallic_roughness.metallib"
        STARLIGHT_METALLIC_ROUGHNESS_SHADOWED_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/metallic_roughness_shadowed.metallib"
        STARLIGHT_TONE_MAPPING_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/postprocess/tone_mapping.metallib"
    )

    add_starlight_test(starlight-metal-texture-tests
        "renderer/MetalAmbientOcclusion.test.cpp"
        "renderer/MetalBloom.test.cpp"
        "renderer/MetalColorCube.test.cpp"
        "renderer/MetalFrameColor.test.cpp"
        "renderer/MetalHeightFog.test.cpp"
        "renderer/MetalToneMapping.test.cpp"
        "renderer/MetalTextures.test.cpp"
        "renderer/MetallicRoughness.test.cpp"
    )
    target_compile_definitions(starlight-metal-texture-tests PRIVATE
        STARLIGHT_AMBIENT_DEPTH_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/ambient_depth.metallib"
        STARLIGHT_METALLIC_ROUGHNESS_AO_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/metallic_roughness_ao.metallib"
        STARLIGHT_METALLIC_ROUGHNESS_SHADOWED_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/metallic_roughness_shadowed.metallib"
        STARLIGHT_METALLIC_ROUGHNESS_SHADOWED_AO_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/metallic_roughness_shadowed_ao.metallib"
        STARLIGHT_SHADOW_CASTER_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/shadow_caster.metallib"
        STARLIGHT_BLOOM_EXTRACT_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/postprocess/bloom_extract.metallib"
        STARLIGHT_BLOOM_BLUR_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/postprocess/bloom_blur.metallib"
        STARLIGHT_HEIGHT_FOG_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/postprocess/height_fog.metallib"
        STARLIGHT_INDEXED_COLOR_CUBE_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/tests/indexed_color_cube.metallib"
        STARLIGHT_SIMPLE_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/simple.metallib"
        STARLIGHT_UNLIT_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/unlit.metallib"
        STARLIGHT_METALLIC_ROUGHNESS_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/metallic_roughness.metallib"
        STARLIGHT_TONE_MAPPING_SHADER="${PROJECT_SOURCE_DIR}/assets/shaders/postprocess/tone_mapping.metallib"
    )
endif()
