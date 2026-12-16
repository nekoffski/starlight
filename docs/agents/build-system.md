# Starlight build system guide

## CMake source lists

List target sources explicitly in `add_library`, `add_executable`, and `target_sources`. Put one double-quoted path on each line. Group the paths by module or responsibility and start each group with a `# -- <name>` comment.

```cmake
add_library(starlight-editor-widgets STATIC
    # -- launcher
    "launcher/LauncherDialog.cpp"
    "launcher/NewProjectDialog.cpp"
    "launcher/RecentProjects.cpp"
    # -- project
    "project/Project.cpp"
)
```

See the engine and editor target source lists. [Engine CMake](../../src/engine/CMakeLists.txt), [editor CMake](../../src/editor/CMakeLists.txt)
