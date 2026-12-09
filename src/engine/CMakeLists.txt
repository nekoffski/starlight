
add_library(starlight STATIC
    # -- app
    "starlight/app/Application.cpp"
    # -- asset
    "starlight/asset/AssetSystem.cpp"
    "starlight/asset/Material.cpp"
    "starlight/asset/MaterialBuilder.cpp"
    "starlight/asset/Geometry.cpp"
    "starlight/asset/Shader.cpp"
    "starlight/asset/Sampler.cpp"
    "starlight/asset/loaders/GltfFileReader.cpp"
    "starlight/asset/loaders/GltfLoader.cpp"
    "starlight/asset/loaders/HdrPanoramaLoader.cpp"
    "starlight/asset/loaders/ImageLoader.cpp"
    "starlight/asset/loaders/ShaderLoader.cpp"
    "starlight/asset/loaders/ShaderReflection.cpp"
    "starlight/asset/Mesh.cpp"
    "starlight/asset/Model.cpp"
    "starlight/asset/Texture.cpp"
    # -- camera
    "starlight/camera/EulerCamera.cpp"
    "starlight/camera/FlyCameraController.cpp"
    "starlight/camera/OrbitCameraController.cpp"
    # -- core
    "starlight/core/Error.cpp"
    # -- event
    "starlight/event/EventBus.cpp"
    "starlight/event/EventSystem.cpp"
    "starlight/event/details/EventBroker.cpp"
    # -- geometry
    "starlight/geometry/ProceduralGeometry.cpp"
    "starlight/geometry/Vertex.cpp"
    # -- renderer
    "starlight/renderer/core/Texture.cpp"
    "starlight/renderer/core/Depth.cpp"
    "starlight/renderer/core/Shader.cpp"
    "starlight/renderer/core/ShaderDataLayout.cpp"
    "starlight/renderer/core/TransformParameters.cpp"
    "starlight/renderer/RendererProxy.cpp"
    "starlight/renderer/RenderingSystem.cpp"
    "starlight/renderer/frontend/Renderer.cpp"
    "starlight/renderer/frontend/ForwardRenderPath.cpp"
    "starlight/renderer/frontend/DrawListEncoder.cpp"
    "starlight/renderer/frontend/DrawParameters.cpp"
    "starlight/renderer/frontend/RendererResourcePool.cpp"
    "starlight/renderer/frontend/graph/FramePassValidation.cpp"
    "starlight/renderer/frontend/graph/FramePassRecorder.cpp"
    "starlight/renderer/frontend/graph/FrameTextureWrites.cpp"
    "starlight/renderer/frontend/graph/FrameTextures.cpp"
    "starlight/renderer/postprocess/ToneMapping.cpp"
    "starlight/renderer/postprocess/Bloom.cpp"
    "starlight/renderer/sky/SkyboxDrawFactory.cpp"
    "starlight/renderer/lighting/DirectionalShadowProjection.cpp"
    "starlight/renderer/lighting/PointShadowProjection.cpp"
    "starlight/renderer/lighting/ForwardLightingParameters.cpp"
    "starlight/renderer/lighting/ForwardLighting.cpp"
    "starlight/renderer/lighting/DirectionalLight.cpp"
    "starlight/renderer/lighting/PointLight.cpp"
    "starlight/renderer/executor/RenderExecutor.cpp"
    "starlight/renderer/executor/RendererCommandDispatcher.cpp"
    "starlight/renderer/executor/RendererCommandSubmitter.cpp"
    # -- scene
    "starlight/scene/RenderRequestBuilder.cpp"
    "starlight/scene/Scene.cpp"
    "starlight/scene/ecs/Registry.cpp"
    # -- platform
    "starlight/platform/Platform.cpp"
    "starlight/platform/sdl/SDLWindow.cpp"
    # -- runtime
    "starlight/runtime/EventLoop.cpp"
)

target_include_directories(starlight
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

find_package(stb CONFIG REQUIRED)
find_package(fastgltf CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)


target_link_libraries(starlight
    PRIVATE
        fastgltf::fastgltf
    PUBLIC
        kcore::kcore
        stb::stb
        sdl::sdl
        glm::glm
)

if (APPLE)
    find_package(metal-cpp CONFIG REQUIRED)
    find_library(CORE_GRAPHICS_FRAMEWORK CoreGraphics REQUIRED)

    target_sources(starlight
        PRIVATE
            "starlight/platform/metal/Metal.cpp"
            "starlight/platform/metal/MetalDevice.cpp"
            "starlight/platform/metal/MetalFrameTextures.cpp"
            "starlight/platform/metal/MetalResourcePool.cpp"
            "starlight/platform/metal/MetalRenderFrameLatch.cpp"
            "starlight/platform/metal/MetalRenderPassRecorder.cpp"
            "starlight/platform/metal/MetalRenderPass.cpp"
            "starlight/platform/metal/MetalShader.cpp"
            "starlight/platform/metal/MetalGraphicsPipeline.cpp"
            "starlight/platform/metal/MetalBuffer.cpp"
    )

    target_compile_definitions(starlight PUBLIC
        SL_PLATFORM_DARWIN=1
        SL_USE_METAL=1
    )

    target_link_libraries(starlight
        PUBLIC
            metal-cpp::metal-cpp
        PRIVATE
            ${CORE_GRAPHICS_FRAMEWORK}
    )

    target_compile_options(starlight PRIVATE -fblocks)
endif()

if (LINUX)

    target_sources(starlight
        PRIVATE
            "starlight/platform/vulkan/Vulkan.cpp"
            # "starlight/platform/vulkan/VulkanDevice.cpp"
            # "starlight/platform/vulkan/VulkanResourcePool.cpp"
            # "starlight/platform/vulkan/VulkanRenderFrameLatch.cpp"
            # "starlight/platform/vulkan/VulkanRenderPassRecorder.cpp"
            # "starlight/platform/vulkan/VulkanRenderPass.cpp"
            # "starlight/platform/vulkan/VulkanShader.cpp"
            # "starlight/platform/vulkan/VulkanGraphicsPipeline.cpp"
            # "starlight/platform/vulkan/VulkanBuffer.cpp"
    )

    target_compile_definitions(starlight PUBLIC
        SL_PLATFORM_LINUX=1
        SL_USE_VULKAN=1
    )

    target_compile_options(starlight PRIVATE -pthread)

endif()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif()
