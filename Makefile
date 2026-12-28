.PHONY: all bootstrap require-bootstrap build build-release build-debug test test-editor test-editor-native clean fmt fmt-check

CLANG_FORMAT ?= clang-format
EDITOR ?= True
EXAMPLES ?= True
FILTER ?= *
BOOTSTRAP_PROFILE := .starlight/bootstrap.profile
CONAN_INSTALL := conan install

# The docking library builds with Qt tools. Apply the same options to both contexts.
CONAN_QT_OPTIONS := -o:a 'qt/*:shared=True' \
	-o:a 'qt/*:with_odbc=False' \
	-o:a 'qt/*:with_pq=False' \
	-o:a 'qt/*:with_sqlite3=False' \
	-o:a 'harfbuzz/*:with_glib=False' \
	-o:a 'qt-advanced-docking-system/*:shared=True'

ifeq ($(shell uname -s),Darwin)
# metal-cpp queries xcrun during dependency resolution, before CMake runs.
CONAN_INSTALL := SDKROOT="$${SDKROOT:-macosx}" $(CONAN_INSTALL)
endif

all: build

build: build-release

bootstrap:
	python3 bin/bootstrap.py

require-bootstrap:
	@test -f $(BOOTSTRAP_PROFILE) || { echo "Run make bootstrap first (or CXX=/path/to/compiler make bootstrap)" >&2; exit 1; }

build-release: build_type := Release
build-release: preset := conan-release
build-debug: build_type := Debug
build-debug: preset := conan-debug

build-release build-debug: require-bootstrap
	$(CONAN_INSTALL) . --build=missing -pr:a $(BOOTSTRAP_PROFILE) -s:a build_type=$(build_type) \
		-o '&:editor=$(EDITOR)' -o '&:examples=$(EXAMPLES)' $(CONAN_QT_OPTIONS)
	cmake --preset $(preset)
	cmake --build --preset $(preset)

fmt:
	python3 bin/format.py --tool "$(CLANG_FORMAT)"

fmt-check:
	python3 bin/format.py --tool "$(CLANG_FORMAT)" --check

test: build-debug
	ctest --preset conan-debug --output-on-failure

test-editor:
	cmake --build --preset conan-debug --target starlight-editor-workspace-tests
	GTEST_FILTER='$(FILTER)' ctest --preset conan-debug --output-on-failure --no-tests=error -R '^starlight-editor-workspace$$'

test-editor-native:
	@test "$(shell uname -s)" = Darwin || { echo "Native editor smoke test requires macOS" >&2; exit 1; }
	SL_EDITOR_TEST_NATIVE=1 $(MAKE) test-editor FILTER='EditorStartup.RestoresSavedSceneWhenReopeningARecentProject:SceneFileActionsTest.ShowsScenePickersWithNativeDialogsEnabled'

clean:
	rm -rf build CMakeUserPresets.json .starlight
