add_subdirectory(engine)

if(SL_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(SL_BUILD_SANDBOX)
    add_subdirectory(sandbox)
endif()
