add_executable(starlight-demo-orbiting-lights
    # -- demo
    "main.cpp"
    "OrbitingLightsDemo.cpp"
)
target_link_libraries(starlight-demo-orbiting-lights PRIVATE starlight-examples-common)
