# MSYS2 delegates to WSL, where CMake and Ninja build the handheld port.
.DEFAULT_GOAL := retro
# The handheld's network name comes from PL_RG_HOST in local/pl.env.
-include local/pl.env
RG_HOST ?= $(PL_RG_HOST)
RG_PORTS ?= //$(RG_HOST)/share/roms/ports
WIN_PRESET ?= windows-native
WIN_BUILD ?= build/$(WIN_PRESET)
SCENE ?= townsweep
RUN_ARGS ?=

.PHONY: retro retro-wsl retro-package-wsl retro-copy win-build win-run win-test
retro:
	wsl.exe --cd "$(shell cygpath -w "$(CURDIR)")" -- make retro-wsl

retro-wsl:
	cmake --preset handheld-arm64
	cmake --build --preset handheld-arm64

retro-package-wsl:
	bash scripts/package_port.sh

retro-copy:
	@test -n "$(RG_HOST)" || { echo "Set PL_RG_HOST in local/pl.env, or pass RG_HOST=..."; exit 1; }
	@test -d "$(RG_PORTS)" || { echo "Samba Ports directory not found: $(RG_PORTS)"; exit 1; }
	wsl.exe --cd "$(shell cygpath -w "$(CURDIR)")" -- make retro-package-wsl
	cp -r build/port/PocketLab.sh build/port/pocketlab "$(RG_PORTS)/"

win-build:
	@if [ ! -f "$(WIN_BUILD)/CMakeCache.txt" ]; then \
		PATH="/ucrt64/bin:$$PATH" cmake --preset "$(WIN_PRESET)"; \
	fi
	PATH="/ucrt64/bin:$$PATH" cmake --build --preset "$(WIN_PRESET)"

win-run: win-build
	./$(WIN_BUILD)/pocket_lab.exe --scene "$(SCENE)" $(RUN_ARGS)

win-test: win-build
	PATH="/ucrt64/bin:$$PATH" ctest --preset "$(WIN_PRESET)"
