find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets)

if(SL_QT_ROOT AND NOT TARGET Qt6::moc)
    # Conan CMakeDeps exposes the Qt libraries. Find moc in the same package.
    find_program(qt_moc_executable NAMES moc
        PATHS "${SL_QT_ROOT}/libexec" "${SL_QT_ROOT}/bin"
        NO_DEFAULT_PATH
        NO_CACHE
        REQUIRED
    )
    string(REPLACE "." ";" qt_version "${Qt6_VERSION_STRING}")
    list(GET qt_version 0 Qt6Core_VERSION_MAJOR)
    list(GET qt_version 1 Qt6Core_VERSION_MINOR)

    add_executable(Qt6::moc IMPORTED)
    set_property(TARGET Qt6::moc PROPERTY IMPORTED_LOCATION "${qt_moc_executable}")
endif()

function(starlight_editor_configure_qt_runtime target)
    if(NOT SL_QT_ROOT)
        return()
    endif()

    # Let the development app find Conan's plugins when launched directly.
    if(APPLE)
        set(qt_config "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources/qt.conf")
    else()
        set(qt_config "$<TARGET_FILE_DIR:${target}>/qt.conf")
    endif()
    file(GENERATE OUTPUT "${qt_config}"
        CONTENT "[Paths]\nPlugins=\"${SL_QT_ROOT}/plugins\"\n"
    )
endfunction()
