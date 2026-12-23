# hosts.mk - the compilers and the libraries of each host the Makefile's
# own rules build for: PLATFORM is macos, linux, windows or ios. It sets
# CC, CFLAGS, OBJCFLAGS, LDFLAGS and HOST_SRC. Each host's libraries are
# only its system's own.

ifeq ($(PLATFORM),macos)
CC        := clang
# MACOS_ARCHS="arm64 x86_64" builds for both kinds of Mac.
MACOS_ARCHS ?=
MACOS_MIN := -mmacosx-version-min=11.0 $(foreach a,$(MACOS_ARCHS),-arch $(a))
CFLAGS    := $(DEFS) -std=c99 -pedantic $(WARN) -g -O2 -Isrc $(MACOS_MIN)
OBJCFLAGS := $(DEFS) -fobjc-arc $(WARN) -g -O2 -Isrc $(MACOS_MIN)
HOST_SRC  := src/platforms/macos.m src/platforms/apple.m $(POSIX_SRC)
LDFLAGS   := $(MACOS_MIN) -framework AppKit -framework CoreGraphics -framework GameController -framework AudioToolbox
else ifeq ($(PLATFORM),linux)
# X11 with XShm, ALSA, evdev; linux.c has main() and calls main.c's.
# glibc shows POSIX to -std=c99 only when asked. gcc's
# -Wformat-truncation guesses at snprintf into fixed buffers, which the
# engine truncates on purpose.
CC        := gcc
CFLAGS    := $(DEFS) -std=c99 -pedantic $(WARN) -Wno-format-truncation -D_POSIX_C_SOURCE=200809L \
             -g -O2 -Isrc -pthread
HOST_SRC  := src/platforms/linux.c src/platforms/linux_pads.c src/platforms/scale.c $(POSIX_SRC)
LDFLAGS   := -pthread -lXext -lX11 -lasound -lm
$(BUILD)/main.o: CFLAGS += -Dmain=slv_main
else ifeq ($(PLATFORM),windows)
# Win32, GDI, WASAPI and waveOut, XInput loaded at run time; windows.c has
# main() and calls main.c's. windows_compat.h, before every file, gives
# the C library's calls UTF-8 paths. The C library is msvcrt.dll, which
# every Windows has: Windows 7 does not come with the newer UCRT, the
# default of some builds of mingw-w64.
WIN_ARCH  ?= x86_64
WIN_CROSS ?= $(WIN_ARCH)-w64-mingw32-
CC        := $(WIN_CROSS)gcc
WINDRES   := $(WIN_CROSS)windres
WIN_CRT   := $(shell $(CC) -mcrtdll=msvcrt-os -E -x c /dev/null > /dev/null 2>&1 && echo -mcrtdll=msvcrt-os)
# 32 bit: SSE2, for the same floats as elsewhere, and the stack aligned
# for it in what the system calls back.
WIN_FLAGS := $(WIN_CRT) $(if $(filter i686,$(WIN_ARCH)),-msse2 -mfpmath=sse -mstackrealign)
CFLAGS    := $(DEFS) $(WIN_FLAGS) -std=c99 -pedantic $(WARN) -Wno-format-truncation -g -O2 -Isrc \
             -D_WIN32_WINNT=0x0601 -DUNICODE -D__USE_MINGW_ANSI_STDIO=1 -include platforms/windows_compat.h
HOST_SRC  := src/platforms/windows.c src/platforms/windows_files.c src/platforms/windows_sound.c \
             src/platforms/scale.c $(FILES_SRC)
LDFLAGS   := $(WIN_FLAGS) -static -mwindows -s -lgdi32 -lole32 -lwinmm -lshell32 -ladvapi32
HOST_OBJ  := $(BUILD)/silver.res.o
$(BUILD)/main.o: CFLAGS += -Dmain=slv_main

$(HOST_OBJ): platforms/windows/silver.rc platforms/windows/silver.manifest platforms/windows/silver.ico VERSION
	@mkdir -p $(dir $@)
	@printf '#define SLV_RC_VERSION %s\n#define SLV_RC_VERSION_STRING "%s"\n#define SLV_RC_ICON "%s"\n' \
	    "$$(echo $(VERSION) | sed 's/^v//; s/[^0-9.].*//' | awk -F. '{ printf "%d,%d,%d,0", $$1, $$2, $$3 }')" \
	    "$(VERSION)" platforms/windows/silver.ico > $(dir $@)version.h
	$(WINDRES) -I$(dir $@) -Iplatforms/windows $< $@
else ifeq ($(PLATFORM),ios)
# UIKit, Metal, GameController, AudioToolbox; ios.m has main() and calls
# main.c's. The iOS SDK comes only with Xcode: when the command line tools
# are the ones selected (xcode-select), Xcode.app is used all the same.
IOS_SDK   ?= iphoneos
IOS_ARCH  ?= arm64
IOS_MIN   := 15.0
ifeq ($(shell xcrun --sdk $(IOS_SDK) --show-sdk-path 2> /dev/null),)
export DEVELOPER_DIR := /Applications/Xcode.app/Contents/Developer
endif
IOS_FLAGS := -target $(IOS_ARCH)-apple-ios$(IOS_MIN)$(if $(filter iphonesimulator,$(IOS_SDK)),-simulator) \
             -isysroot $(shell DEVELOPER_DIR=$(DEVELOPER_DIR) xcrun --sdk $(IOS_SDK) --show-sdk-path)
CC        := xcrun --sdk $(IOS_SDK) clang
CFLAGS    := $(DEFS) $(IOS_FLAGS) -std=c99 -pedantic $(WARN) -g -O2 -Isrc
OBJCFLAGS := $(DEFS) $(IOS_FLAGS) -fobjc-arc $(WARN) -g -O2 -Isrc
HOST_SRC  := src/platforms/ios.m src/platforms/apple.m src/platforms/scale.c $(POSIX_SRC)
LDFLAGS   := $(IOS_FLAGS) $(foreach f,UIKit Foundation CoreGraphics QuartzCore Metal GameController AVFoundation AudioToolbox,-framework $(f))
$(BUILD)/main.o: CFLAGS += -Dmain=slv_main
else
$(error No backend for $(HOST) yet. See docs/platforms.md)
endif
