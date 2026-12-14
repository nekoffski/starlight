
add_executable(starlight-sandbox
    main.cpp
    MaterialScene.cpp
    demo/LanternControls.cpp
    demo/MaterialDemo.cpp
    demo/ModelImportDemo.cpp
    demo/OrbitingLightsDemo.cpp
    demo/PointLightDemo.cpp
    demo/ShadowDemo.cpp
    demo/SkyboxAssets.cpp
)
target_link_libraries(starlight-sandbox PUBLIC starlight)


# The existing model-import scene round-trip uses the demo's input handler.
if (TARGET starlight-asset-tests)
    target_sources(starlight-asset-tests PRIVATE demo/LanternControls.cpp)
    target_include_directories(starlight-asset-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
