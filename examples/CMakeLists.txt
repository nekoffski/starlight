add_library(starlight-examples-common STATIC
    # -- shared scene
    "common/MaterialScene.cpp"
    "common/SkyboxAssets.cpp"
)
target_include_directories(starlight-examples-common PUBLIC "common")
target_link_libraries(starlight-examples-common PUBLIC starlight)

add_subdirectory(material)
add_subdirectory(model-import)
add_subdirectory(orbiting-lights)
add_subdirectory(point-light)
add_subdirectory(shadow)
add_subdirectory(station)
