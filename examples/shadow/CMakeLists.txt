add_executable(starlight-demo-shadow
    # -- demo
    "main.cpp"
    "ShadowDemo.cpp"
)
target_link_libraries(starlight-demo-shadow PRIVATE starlight-examples-common)
