
add_executable(starlight-sandbox
    main.cpp
    MaterialScene.cpp
    demo/MaterialDemo.cpp
    demo/ModelImportDemo.cpp
    demo/OrbitingLightsDemo.cpp
    demo/PointLightDemo.cpp
    demo/ShadowDemo.cpp
    demo/SkyboxAssets.cpp
)
target_link_libraries(starlight-sandbox PUBLIC starlight)
