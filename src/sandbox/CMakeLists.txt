
add_executable(starlight-sandbox
    # -- app
    "main.cpp"
    "MaterialScene.cpp"
    # -- demos
    "demo/LanternControls.cpp"
    "demo/MaterialDemo.cpp"
    "demo/ModelImportDemo.cpp"
    "demo/OrbitingLightsDemo.cpp"
    "demo/PointLightDemo.cpp"
    "demo/ShadowDemo.cpp"
    "demo/SkyboxAssets.cpp"
)
target_link_libraries(starlight-sandbox PRIVATE starlight)
