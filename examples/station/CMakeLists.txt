add_executable(starlight-demo-station
    # -- demo
    "main.cpp"
    "StationDemo.cpp"
)
target_link_libraries(starlight-demo-station PRIVATE starlight-examples-common)
target_compile_definitions(starlight-demo-station PRIVATE
    SL_STATION_ASSET_DIR="${PROJECT_SOURCE_DIR}/assets"
)

if(APPLE)
    set_target_properties(starlight-demo-station PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "Starlight Station"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.nekoffski.starlight.station.dev"
    )
endif()
