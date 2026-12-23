# silver - a reimplementation of the Silver engine (Spiral House, 1999) in C99
#
# The engine is plain C99 with no third party code. Each host has a backend
# in src/platforms/ that uses only the libraries of its system.
#
#   make            the host's own build (macOS or Linux): ./silver
#   make run        build and run the game
#   make check      read every scene, sprite bank, text file and video
#   make shots      render sample scenes into build/shots (4:3, 16:10, 16:9)
#   make clean
#
#   make app        macOS: build/macos/Silver.app
#   make linux      Linux x86_64 (the Steam Deck), in Docker
#   make windows    Windows 7 and later, 64 bit, with mingw-w64; windows32
#   make win9x      Windows 95 and 98, with Open Watcom
#   make dos        MS-DOS, with Open Watcom
#   make android    the Android APK
#   make ios        iPhone and iPad: build/ios/silver.ipa, not signed; ios-sim
#   make vita       PlayStation Vita: build/vita/silver.vpk, with VitaSDK
#   make psp        PSP: build/psp/SILVER/EBOOT.PBP, with pspdev
#   make web        a static site in build/web/, with Emscripten
#
# The compilers are in platforms/hosts.mk, these targets in
# platforms/targets.mk. platforms/dist.sh packages them for a release. See
# docs/platforms.md.

include sources.mk

VERSION := $(shell cat VERSION 2>/dev/null || echo dev)
TARGET  := silver
BUILD   := build

HOST := $(shell uname -s)
ifeq ($(HOST),Darwin)
PLATFORM ?= macos
else ifeq ($(HOST),Linux)
PLATFORM ?= linux
else
PLATFORM ?= unsupported
endif

WARN := -Wall -Wextra -Wno-unused-parameter
DEFS := -DSLV_VERSION='"$(VERSION)"'

include platforms/hosts.mk

OBJ := $(patsubst src/%.c,$(BUILD)/%.o,$(patsubst src/%.m,$(BUILD)/%.o,$(ENGINE_SRC) $(HOST_SRC))) $(HOST_OBJ)
HEADERS := $(wildcard src/*.h src/platforms/*.h)

.PHONY: all clean run shots check
.DEFAULT_GOAL := all

include platforms/targets.mk

all: $(TARGET)

$(TARGET): $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(BUILD)/%.o: src/%.c $(HEADERS) VERSION
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: src/%.m $(HEADERS) VERSION
	@mkdir -p $(dir $@)
	$(CC) $(OBJCFLAGS) -c $< -o $@

run: $(TARGET)
	./$(TARGET)

# Every scene background must unpack (size and CRC) and parse.
check: $(TARGET)
	@mkdir -p $(BUILD)
	@./$(TARGET) --list > $(BUILD)/scenes.txt; status=$$?; \
	    total=$$(wc -l < $(BUILD)/scenes.txt | tr -d ' '); \
	    bad=$$(grep -c damaged $(BUILD)/scenes.txt); \
	    echo "$$total scene backgrounds, $$bad damaged (list in $(BUILD)/scenes.txt)"; \
	    test $$status -eq 0 -a $$bad -eq 0
	@./$(TARGET) --banks > $(BUILD)/banks.txt; status=$$?; \
	    total=$$(wc -l < $(BUILD)/banks.txt | tr -d ' '); \
	    bad=$$(grep -c damaged $(BUILD)/banks.txt); \
	    echo "$$total sprite banks, $$bad damaged (list in $(BUILD)/banks.txt)"; \
	    test $$status -eq 0 -a $$bad -eq 0
	@./$(TARGET) --texts
	@./$(TARGET) --control-texts | tail -1
	@./$(TARGET) --scripts > $(BUILD)/scripts.txt
	@./$(TARGET) --items > $(BUILD)/items.txt; status=$$?; \
	    grep "items$$" $(BUILD)/items.txt; test $$status -eq 0
	@./$(TARGET) --map > $(BUILD)/map.txt; status=$$?; \
	    tail -1 $(BUILD)/map.txt; test $$status -eq 0
	@./$(TARGET) --scene-scripts > $(BUILD)/scene-scripts.txt; status=$$?; \
	    head -1 $(BUILD)/scene-scripts.txt; grep "^[0-9]* doors" $(BUILD)/scene-scripts.txt; test $$status -eq 0
	@./$(TARGET) --script=levels/verdante/DOCKSIDE/DOCKSIDE.SCT > $(BUILD)/dockside.txt
	@./$(TARGET) --sounds > $(BUILD)/sounds.txt; status=$$?; \
	    tail -2 $(BUILD)/sounds.txt; test $$status -eq 0
	@./$(TARGET) --models > $(BUILD)/models.txt; status=$$?; \
	    tail -1 $(BUILD)/models.txt; test $$status -eq 0
	@./$(TARGET) --anims > $(BUILD)/anims.txt; status=$$?; \
	    tail -1 $(BUILD)/anims.txt; test $$status -eq 0
	@./$(TARGET) --movies > $(BUILD)/movies.txt; \
	    total=$$(wc -l < $(BUILD)/movies.txt | tr -d ' '); \
	    bad=$$(grep -c damaged $(BUILD)/movies.txt); \
	    echo "$$total videos, $$bad not decoded (list in $(BUILD)/movies.txt)"; \
	    test $$bad -le $(MOVIES_NOT_DONE)

# Videos the decoder does not do yet: line doubled (levels/CHAINS/BIGROOM8
# torch1.smk, torch2.smk). docs/formats.md
MOVIES_NOT_DONE := 2

# Sample scenes in the 4:3 view, 16:10 and 16:9: fixed 640 x 480 scenes,
# a wide one, a tall one. Then characters: the hero standing and
# running, a creature.
SHOT_SCENES := haven/PATH haven/GLADE ATRO/ATRO1 ATRO/ATRO9 ATRO/ATRO8
shots: $(TARGET)
	@mkdir -p $(BUILD)/shots
	@for s in $(SHOT_SCENES); do \
	    n=$$(echo $$s | tr / -); \
	    ./$(TARGET) --scene=$$s --letterbox --shot=$(BUILD)/shots/$$n-4x3.ppm || exit 1; \
	    for a in 16:10 16:9; do \
	        ./$(TARGET) --scene=$$s --aspect=$$a --wide \
	            --shot=$(BUILD)/shots/$$n-$$(echo $$a | tr : x).ppm || exit 1; \
	    done; \
	done
	@for a in 4:3 16:10 16:9; do \
	    ./$(TARGET) --aspect=$$a --wide --shot=$(BUILD)/shots/menu-$$(echo $$a | tr : x).ppm || exit 1; \
	    ./$(TARGET) --aspect=$$a --wide --new-game --shot=$(BUILD)/shots/start-$$(echo $$a | tr : x).ppm || exit 1; \
	done
	@./$(TARGET) --model=DAVID --shot=$(BUILD)/shots/model-david.ppm
	@./$(TARGET) --model=DAVID --anim=Run --frame=5 --shot=$(BUILD)/shots/model-david-run.ppm
	@./$(TARGET) --model=WYVERN --shot=$(BUILD)/shots/model-wyvern.ppm
	@echo "shots in $(BUILD)/shots"

# Android: build/android/silver.apk (arm64-v8a, armeabi-v7a, x86_64), with
# the SDK's NDK and build-tools, no Gradle; see docs/platforms.md.
# android-install installs it on the device adb sees; android-data copies
# the game's files (ANDROID_SOURCE, the Steam release's folder by default:
# silver/, fixed.pal and languages/) to the app's folder there.
# ADB_SERIAL picks a device when more than one is connected.
ADB := adb $(if $(ADB_SERIAL),-s $(ADB_SERIAL))
ANDROID_DATA := /sdcard/Android/data/io.github.xesf.silver/files
ANDROID_SOURCE ?= data/Steam

.PHONY: android android-install android-data
android:
	sh platforms/android/build.sh $(VERSION)

android-install: android
	$(ADB) install -r $(BUILD)/android/silver.apk

android-data:
	$(ADB) shell mkdir -p $(ANDROID_DATA)
	$(ADB) push $(ANDROID_SOURCE)/. $(ANDROID_DATA)/

clean:
	rm -rf $(BUILD) $(TARGET)
