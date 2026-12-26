# Builds the native cartridge for THIS machine and packs it.
#   make            → bin/game-<target>.so (Linux), .dylib (macOS) or .dll (Windows), e.g. bin/game-macos-arm64.dylib
#   make kbx        → native-template.kbx (with kirabako-pack from the main build, or from the Windows download)
#   make run        → plays it with kirabako-run
# Cross-compile for the RG CubeXX from Linux:  make CC=aarch64-linux-gnu-gcc TARGET=linux-arm64
# For Windows, from Linux or a Mac:            make CC=x86_64-w64-mingw32-gcc TARGET=windows-x86_64
# On Windows: MinGW-w64's gcc and make (MSYS2, or w64devkit); see docs/WINDOWS.md
KIRABAKO ?= ../..
# the programs: beside the SDK (the Windows download), or in the build folder
KB_BUILD ?= $(shell if [ -e "$(KIRABAKO)/kirabako-run.exe" ]; then echo "$(KIRABAKO)"; else echo "$(KIRABAKO)/build"; fi)
ifeq ($(OS),Windows_NT)
  ifeq ($(origin CC),default)
    CC := gcc
  endif
  TARGET ?= windows-x86_64
endif
CC ?= cc
UNAME := $(shell uname -s)
MACHINE := $(shell uname -m | sed -e 's/aarch64/arm64/' -e 's/amd64/x86_64/')
ifneq ($(filter windows-%,$(TARGET)),)
  EXT := dll
  LDFLAGS += -shared -static
else ifeq ($(UNAME),Darwin)
  EXT := dylib
  LDFLAGS += -dynamiclib
  TARGET ?= macos-$(MACHINE)
else
  EXT := so
  LDFLAGS += -shared
  TARGET ?= linux-$(MACHINE)
endif
LIB := bin/game-$(TARGET).$(EXT)
CFLAGS += -std=c11 -O2 -fPIC -fvisibility=hidden -Wall -Wextra "-I$(KIRABAKO)/engine/include"

$(LIB): src/game.c
	mkdir -p bin
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $<

kbx: $(LIB)
	"$(KB_BUILD)/kirabako-pack" pack . native-template.kbx

run: $(LIB)
	"$(KB_BUILD)/kirabako-run" .

clean:
	rm -rf bin native-template.kbx

.PHONY: kbx run clean
