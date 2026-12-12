find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)
find_package(qtadvanceddocking-qt6 CONFIG REQUIRED)

add_executable(starlight-editor
    main.cpp
    MainWindow.cpp
    MainWindow.hh
    Workspace.cpp
    Workspace.hh
)
target_link_libraries(starlight-editor PRIVATE Qt6::Widgets ads::qtadvanceddocking-qt6)

if(APPLE)
    set_target_properties(starlight-editor PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "Starlight Editor"
    )
endif()

if(SL_QT_PLUGIN_DIR)
    # Let the development executable find Conan's platform plugins when launched directly.
    if(APPLE)
        set(qt_config "$<TARGET_BUNDLE_CONTENT_DIR:starlight-editor>/Resources/qt.conf")
    else()
        set(qt_config "$<TARGET_FILE_DIR:starlight-editor>/qt.conf")
    endif()
    file(GENERATE OUTPUT "${qt_config}" CONTENT "[Paths]\nPlugins=\"${SL_QT_PLUGIN_DIR}\"\n")
endif()

if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    add_executable(starlight-editor-workspace-tests
        tests/Workspace.test.cpp
        Workspace.cpp
    )
    target_include_directories(starlight-editor-workspace-tests PRIVATE .)
    target_link_libraries(starlight-editor-workspace-tests PRIVATE
        Qt6::Widgets ads::qtadvanceddocking-qt6 GTest::gtest
    )
    add_test(NAME starlight-editor-workspace COMMAND starlight-editor-workspace-tests)
    set_tests_properties(starlight-editor-workspace PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${SL_QT_PLUGIN_DIR}"
    )
endif()
