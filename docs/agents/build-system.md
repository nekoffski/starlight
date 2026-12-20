# Starlight build system guide

## Build entry points and Conan

- Use `make build-debug` and `make build` to configure Debug and Release and resolve dependencies. Use incremental CMake builds of affected targets when the configuration and dependencies are already available. Optional applications are switches on the Make targets. Declare component options at the CMake root and apply them where the application directories are added.
- Use the bootstrap profile for both Conan contexts. Declare conditional package requirements and forward the component switches to CMake in `conanfile.py`. Set package options needed by both linked libraries and transitive build tools in the common Conan install command with `-o:a`.
- Verify a component switch by checking which targets and package requirements the configuration produces. When changing dependencies, component switches, or engine/application boundaries, test the default build and an engine-only build with both applications disabled. Source renames or relocations within an existing target need a build of the affected target and relevant callers. [Build commands](../build.md)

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

## CMake target setup

- Keep target definitions and usage requirements in the owning subsystem. Set includes, libraries, compile definitions, and compiler flags on the targets that need them. Use `PUBLIC` for requirements consumers inherit through that target's interface.
- Keep package integration with its consumer. Use a CMake module for setup with its own responsibility, such as resolving Qt tools and configuring runtime plugins. Keep test registration with the test sources.

## Test target ownership

- Declare each test target's sources, include directories, and linked libraries in the CMake files of the subsystem that owns the test. Apply the [engine and application boundary](engine-invariants.md#engine-and-application-boundary) to test targets and their fixtures.
- When changing test wiring, check the target's source list and all `target_sources`, `target_include_directories`, and `target_link_libraries` calls that affect it, including calls in other directories. Inspect the resolved dependencies. For engine test dependency changes, run `make test EDITOR=False SANDBOX=False`.
