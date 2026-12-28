add_executable(starlight-demo-point-light
    # -- demo
    "main.cpp"
    "PointLightDemo.cpp"
)
target_link_libraries(starlight-demo-point-light PRIVATE starlight-examples-common)
