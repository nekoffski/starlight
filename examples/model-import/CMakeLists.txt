add_executable(starlight-demo-model-import
    # -- demo
    "main.cpp"
    "ModelImportDemo.cpp"
    "LanternControls.cpp"
)
target_link_libraries(starlight-demo-model-import PRIVATE starlight-examples-common)
