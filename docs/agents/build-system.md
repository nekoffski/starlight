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

## Test target ownership

- Declare each test target's sources, include directories, and linked libraries in the CMake files of the subsystem that owns the test. Apply the [engine and application boundary](engine-invariants.md#engine-and-application-boundary) to test targets and their fixtures.
- When changing test wiring, check the target's source list and all `target_sources`, `target_include_directories`, and `target_link_libraries` calls that affect it, including calls in other directories. Inspect the resolved dependencies and, when an engine-only configuration is available, build and run affected engine tests with the editor and sandbox disabled.
