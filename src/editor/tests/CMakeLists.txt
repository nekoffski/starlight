find_package(GTest CONFIG REQUIRED)

add_executable(starlight-editor-workspace-tests
    # -- startup
    "EditorStartup.test.cpp"
    # -- launcher
    "LauncherDialog.test.cpp"
    "RecentProjects.test.cpp"
    # -- project
    "Project.test.cpp"
    "ProjectAssets.test.cpp"
    # -- scene
    "SceneSession.test.cpp"
    # -- viewport
    "ViewportCamera.test.cpp"
    # -- workspace
    "AssetsWidget.test.cpp"
    "Workspace.test.cpp"
)
target_link_libraries(starlight-editor-workspace-tests PRIVATE
    starlight-editor-widgets
    ads::qtadvanceddocking-qt6
    GTest::gtest
)

add_test(NAME starlight-editor-workspace COMMAND starlight-editor-workspace-tests)
set_property(TEST starlight-editor-workspace PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(SL_QT_ROOT)
    set_property(TEST starlight-editor-workspace APPEND PROPERTY
        ENVIRONMENT "QT_PLUGIN_PATH=${SL_QT_ROOT}/plugins"
    )
endif()
