.PHONY: all bootstrap require-bootstrap build build-release build-debug test clean fmt fmt-check

CLANG_FORMAT ?= clang-format
EDITOR ?= True
SANDBOX ?= True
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
		-o '&:editor=$(EDITOR)' -o '&:sandbox=$(SANDBOX)' $(CONAN_QT_OPTIONS)
	cmake --preset $(preset)
	cmake --build --preset $(preset)

fmt:
	git ls-files '*.cpp' '*.hh' '*.h' | xargs -r $(CLANG_FORMAT) -i

fmt-check:
	$(CLANG_FORMAT) --version
	git ls-files '*.cpp' '*.hh' '*.h' | xargs -r $(CLANG_FORMAT) --dry-run --Werror

test: build-debug
	ctest --preset conan-debug --output-on-failure

clean:
	rm -rf build CMakeUserPresets.json .starlight
