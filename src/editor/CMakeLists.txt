include("${CMAKE_CURRENT_LIST_DIR}/QtSupport.cmake")
find_package(qtadvanceddocking-qt6 CONFIG REQUIRED)

add_library(starlight-editor-widgets STATIC
    # -- session
    "EditorSession.cpp"
    "EditorRenderResources.cpp"
    "RenderSettings.cpp"
    "RenderPreferences.cpp"
    # -- launcher
    "launcher/LauncherDialog.cpp"
    "launcher/NewProjectDialog.cpp"
    "launcher/RecentProjects.cpp"
    # -- project
    "project/Project.cpp"
    "project/ProjectAssets.cpp"
    "project/ProjectAssets.hh"
    "project/ProjectScenes.cpp"
    "project/ProjectScenes.hh"
    # -- workspace
    "EditorTheme.cpp"
    "MainWindow.cpp"
    "Workspace.cpp"
    # -- panels
    "panels/AssetsWidget.cpp"
    "panels/InspectorWidget.cpp"
    "panels/ModelPickerDialog.cpp"
    "panels/PanoramaPickerDialog.cpp"
    "panels/SkyWidget.cpp"
    "panels/RenderSettingsWidget.cpp"
    "panels/NumericField.cpp"
    "panels/NumericField.hh"
    "panels/OutlinerWidget.cpp"
    "panels/ScenesWidget.cpp"
    "panels/TransformRow.cpp"
    "panels/TransformRow.hh"
    # -- scene
    "scene/SceneModelResolver.cpp"
    "scene/SceneDocument.cpp"
    "scene/SceneDocument.hh"
    "scene/SceneFileActions.cpp"
    "scene/SceneFileActions.hh"
    "scene/SceneSession.cpp"
    "scene/SceneSession.hh"
    # -- viewport
    "viewport/GizmoToolbar.cpp"
    "viewport/TransformGizmo.cpp"
    "viewport/GizmoLayout.cpp"
    "viewport/GizmoRenderPath.cpp"
    "viewport/GizmoDrag.cpp"
    "viewport/ViewportCamera.cpp"
    "viewport/ViewportPicker.cpp"
)
target_include_directories(starlight-editor-widgets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(starlight-editor-widgets
    PUBLIC
        starlight
        Qt6::Widgets
    PRIVATE
        ads::qtadvanceddocking-qt6
)
target_compile_definitions(starlight-editor-widgets PRIVATE
    SL_EDITOR_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets"
)
set_property(TARGET starlight-editor-widgets PROPERTY AUTOMOC ON)

add_executable(starlight-editor
    # -- app
    "main.cpp"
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
    target_compile_options(starlight-editor-widgets PRIVATE
        $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
    )
    target_link_libraries(starlight-editor-widgets PRIVATE
        "${APPKIT_FRAMEWORK}"
        "${QUARTZ_CORE_FRAMEWORK}"
        "${METAL_FRAMEWORK}"
    )
    set_target_properties(starlight-editor-widgets PROPERTIES
        OBJCXX_STANDARD 23
        OBJCXX_STANDARD_REQUIRED TRUE
        OBJCXX_EXTENSIONS OFF
    )
    set_target_properties(starlight-editor PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "Starlight Editor"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.nekoffski.starlight.editor.dev"
    )
endif()

starlight_editor_configure_qt_runtime(starlight-editor)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
