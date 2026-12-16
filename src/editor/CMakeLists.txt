find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)
find_package(qtadvanceddocking-qt6 CONFIG REQUIRED)

add_library(starlight-editor-widgets STATIC
    # -- session
    "EditorSession.cpp"
    # -- launcher
    "launcher/LauncherDialog.cpp"
    "launcher/NewProjectDialog.cpp"
    "launcher/RecentProjects.cpp"
    # -- project
    "project/Project.cpp"
    # -- workspace
    "MainWindow.cpp"
    "Workspace.cpp"
    # -- panels
    "panels/InspectorWidget.cpp"
    "panels/OutlinerWidget.cpp"
    # -- scene
    "scene/SceneSession.cpp"
    "scene/SceneSession.hh"
    "scene/StarterScene.cpp"
    # -- viewport
    "viewport/ViewportCamera.cpp"
)
target_include_directories(starlight-editor-widgets PUBLIC .)
target_link_libraries(starlight-editor-widgets PUBLIC starlight Qt6::Widgets ads::qtadvanceddocking-qt6)
target_compile_definitions(starlight-editor-widgets PRIVATE SL_EDITOR_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets")
set_target_properties(starlight-editor-widgets PROPERTIES AUTOMOC ON)
if(NOT TARGET Qt6::moc)
    # Conan CMakeDeps exports the Qt libraries but omits their host tool targets.
    find_program(SL_QT_MOC NAMES moc
        HINTS "${SL_QT_PLUGIN_DIR}/../libexec" "${SL_QT_PLUGIN_DIR}/../bin"
        REQUIRED
    )
    string(REPLACE "." ";" qt_version "${Qt6_VERSION_STRING}")
    list(GET qt_version 0 Qt6Core_VERSION_MAJOR)
    list(GET qt_version 1 Qt6Core_VERSION_MINOR)
    set_target_properties(starlight-editor-widgets PROPERTIES AUTOMOC_EXECUTABLE "${SL_QT_MOC}")
endif()

add_executable(starlight-editor
    # -- app
    "main.cpp"
    "EditorTheme.cpp"
)
target_link_libraries(starlight-editor PRIVATE starlight-editor-widgets)

if(APPLE)
    enable_language(OBJCXX)
    find_library(APPKIT_FRAMEWORK AppKit REQUIRED)
    find_library(QUARTZ_CORE_FRAMEWORK QuartzCore REQUIRED)
    find_library(METAL_FRAMEWORK Metal REQUIRED)
    target_sources(starlight-editor-widgets
        PRIVATE
            # -- viewport
            "viewport/MetalViewportSurface.mm"
            "viewport/ViewportWidget.cpp"
    )
    target_compile_options(starlight-editor-widgets PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(starlight-editor-widgets PRIVATE
        ${APPKIT_FRAMEWORK} ${QUARTZ_CORE_FRAMEWORK} ${METAL_FRAMEWORK}
    )
    set_target_properties(starlight-editor PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "Starlight Editor"
    )
    set_target_properties(starlight-editor-widgets PROPERTIES
        OBJCXX_STANDARD 23
        OBJCXX_STANDARD_REQUIRED TRUE
        OBJCXX_EXTENSIONS OFF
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
        # -- startup
        "tests/EditorStartup.test.cpp"
        # -- launcher
        "tests/LauncherDialog.test.cpp"
        "tests/RecentProjects.test.cpp"
        # -- project
        "tests/Project.test.cpp"
        # -- scene
        "tests/SceneSession.test.cpp"
        # -- viewport
        "tests/ViewportCamera.test.cpp"
        # -- workspace
        "tests/Workspace.test.cpp"
    )
    target_link_libraries(starlight-editor-workspace-tests PRIVATE
        starlight-editor-widgets GTest::gtest
    )
    add_test(NAME starlight-editor-workspace COMMAND starlight-editor-workspace-tests)
    set_tests_properties(starlight-editor-workspace PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${SL_QT_PLUGIN_DIR}"
    )
endif()
