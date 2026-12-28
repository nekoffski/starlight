add_executable(starlight-demo-material
    # -- demo
    "main.cpp"
    "MaterialDemo.cpp"
)
target_link_libraries(starlight-demo-material PRIVATE starlight-examples-common)
