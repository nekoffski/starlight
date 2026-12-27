find_package(GTest CONFIG REQUIRED)

add_executable(starlight-editor-workspace-tests
    # -- startup
    "EditorStartup.test.cpp"
    "RenderSettings.test.cpp"
    "RenderPreferences.test.cpp"
    "RenderSettingsWidget.test.cpp"
    # -- launcher
    "LauncherDialog.test.cpp"
    "RecentProjects.test.cpp"
    # -- project
    "Project.test.cpp"
    "ProjectAssets.test.cpp"
    "ProjectScenes.test.cpp"
    # -- scene
    "SceneDocument.test.cpp"
    "SceneFileActions.test.cpp"
    "SceneSession.test.cpp"
    # -- viewport
    "GizmoLayout.test.cpp"
    "GizmoDrag.test.cpp"
    "TransformGizmo.test.cpp"
    "GizmoToolbar.test.cpp"
    "ViewportCamera.test.cpp"
    "ViewportPicker.test.cpp"
    # -- workspace
    "AssetsWidget.test.cpp"
    "SkyWidget.test.cpp"
    "ScenesWidget.test.cpp"
    "NumericField.test.cpp"
    "Workspace.test.cpp"
)
target_link_libraries(starlight-editor-workspace-tests PRIVATE
    starlight-editor-widgets
    ads::qtadvanceddocking-qt6
    GTest::gtest
)
target_include_directories(starlight-editor-workspace-tests PRIVATE
    "${PROJECT_SOURCE_DIR}/src/engine/tests/fixtures"
)

if(APPLE)
    target_sources(starlight-editor-workspace-tests PRIVATE
        # -- viewport
        "ModelViewport.test.mm"
    )
    target_compile_definitions(starlight-editor-workspace-tests PRIVATE
        SL_EDITOR_TEST_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets"
    )
    target_compile_options(starlight-editor-workspace-tests PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
    )
    target_link_libraries(starlight-editor-workspace-tests PRIVATE
        "${QUARTZ_CORE_FRAMEWORK}"
        "${METAL_FRAMEWORK}"
    )
    set_target_properties(starlight-editor-workspace-tests PROPERTIES
        OBJCXX_STANDARD 23
        OBJCXX_STANDARD_REQUIRED TRUE
        OBJCXX_EXTENSIONS OFF
    )
endif()

add_test(NAME starlight-editor-workspace COMMAND starlight-editor-workspace-tests)
set_property(TEST starlight-editor-workspace PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_property(TEST starlight-editor-workspace PROPERTY TIMEOUT 120)
if(SL_QT_ROOT)
    set_property(TEST starlight-editor-workspace APPEND PROPERTY
        ENVIRONMENT "QT_PLUGIN_PATH=${SL_QT_ROOT}/plugins"
    )
endif()
