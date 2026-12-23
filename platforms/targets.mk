# targets.mk - one target for each platform (see docs/platforms.md). They
# write only into build/<platform>/, over what an earlier build left.

.PHONY: app linux deck-install windows windows32 ios ios-sim vita vita-test psp win9x dos web web-serve

# macOS: build/macos/Silver.app, signed for this computer only ("ad hoc").
APP := $(BUILD)/macos/Silver.app
app:
	@$(MAKE) BUILD=$(BUILD)/macos/obj TARGET=$(BUILD)/macos/silver MACOS_ARCHS="$(MACOS_ARCHS)" all
	mkdir -p $(APP)/Contents/MacOS $(APP)/Contents/Resources
	sed 's/>VERSION</>$(VERSION)</' platforms/macos/Info.plist > $(APP)/Contents/Info.plist
	cp $(BUILD)/macos/silver $(APP)/Contents/MacOS/
	cp platforms/macos/silver.icns $(APP)/Contents/Resources/
	codesign --force --sign - $(APP)

# Linux x86_64, from any host with Docker, in a Debian 12 container:
# build/linux/silver. deck-install copies it with its launcher to
# ~/Games/silver on DECK (an ssh host); DATA=1 copies DECK_SOURCE too.
DECK_DIR := Games/silver
DECK_SOURCE ?= data/Steam
linux:
	sh platforms/linux/build.sh $(VERSION)

deck-install: linux
	@test -n "$(DECK)" || { echo "usage: make deck-install DECK=<ssh host> [DATA=1]"; exit 2; }
	ssh $(DECK) mkdir -p $(DECK_DIR)
	rsync -av --progress $(BUILD)/linux/silver platforms/linux/silver.sh $(DECK):$(DECK_DIR)/
	$(if $(filter 1,$(DATA)),rsync -av --progress $(DECK_SOURCE)/ $(DECK):$(DECK_DIR)/data/)

# Windows 7 and later, from any host with mingw-w64 (macOS: brew install
# mingw-w64; Debian: gcc-mingw-w64): one program with no DLLs beyond the
# system's.
windows:
	@$(MAKE) PLATFORM=windows WIN_ARCH=x86_64 VERSION="$(VERSION)" BUILD=$(BUILD)/windows/x86_64 \
	    TARGET=$(BUILD)/windows/silver.exe all

windows32:
	@$(MAKE) PLATFORM=windows WIN_ARCH=i686 VERSION="$(VERSION)" BUILD=$(BUILD)/windows/i686 \
	    TARGET=$(BUILD)/windows/silver-x86.exe all

# iPhone and iPad, on a Mac with Xcode: an app bundle with no Xcode
# project, in an .ipa that is not signed (the program that installs it
# signs it), or for the simulator.
define ios_app
	@$(MAKE) PLATFORM=ios IOS_SDK=$(2) IOS_ARCH=$(3) VERSION="$(VERSION)" BUILD=$(BUILD)/$(1)/obj \
	    TARGET=$(BUILD)/$(1)/silver all
	mkdir -p $(BUILD)/$(1)/Payload/Silver.app
	sed 's/>VERSION</>$(VERSION)</; s/>PLATFORM</>$(4)</' platforms/ios/Info.plist \
	    > $(BUILD)/$(1)/Payload/Silver.app/Info.plist
	cp platforms/ios/*.png $(BUILD)/$(1)/Payload/Silver.app/
	strip -S -x -o $(BUILD)/$(1)/Payload/Silver.app/silver $(BUILD)/$(1)/silver
endef

ios:
	$(call ios_app,ios,iphoneos,arm64,iPhoneOS)
	cd $(BUILD)/ios && zip -qryX -FS silver.ipa Payload

ios-sim:
	$(call ios_app,ios-sim,iphonesimulator,$(shell uname -m),iPhoneSimulator)
	codesign --force --sign - $(BUILD)/ios-sim/Payload/Silver.app

# PlayStation Vita and PS TV: build/vita/silver.vpk, with VitaSDK
# (platforms/vita/CMakeLists.txt). vita-test checks the backend's own code
# on this computer.
VITASDK ?= $(HOME)/vitasdk
vita:
	VITASDK=$(VITASDK) PATH="$(VITASDK)/bin:$$PATH" cmake -S platforms/vita -B $(BUILD)/vita \
	    -DCMAKE_BUILD_TYPE=Release -DSLV_VERSION="$(VERSION)"
	VITASDK=$(VITASDK) PATH="$(VITASDK)/bin:$$PATH" cmake --build $(BUILD)/vita --parallel

vita-test:
	@mkdir -p $(BUILD)/vita-test
	for d in "" -DVITA_PLAIN_C; do \
	    cc $$d $(DEFS) -std=c99 -pedantic $(WARN) -g -O2 -Isrc platforms/vita/test_core.c \
	        src/platforms/vita_core.c src/platforms/scale.c -lm -o $(BUILD)/vita-test/test_core \
	    && $(BUILD)/vita-test/test_core || exit 1; \
	done

# PlayStation Portable: build/psp/SILVER/EBOOT.PBP, with pspdev
# (platforms/psp/Makefile).
PSPDEV ?= $(HOME)/pspdev
psp:
	@mkdir -p $(BUILD)/psp
	PSPDEV=$(PSPDEV) PATH="$(PSPDEV)/bin:$$PATH" $(MAKE) -C platforms/psp VERSION="$(VERSION)" EBOOT

# Web browsers, with Emscripten: a static site in build/web/.
EMCC     ?= emcc
WEB_SRC  := src/platforms/web.c $(POSIX_SRC) $(ENGINE_SRC)
WEB_OBJ  := $(patsubst src/%.c,$(BUILD)/web-obj/%.o,$(WEB_SRC))
web: $(BUILD)/web/silver.js $(BUILD)/web/index.html $(BUILD)/web/icon.png
$(BUILD)/web/silver.js: $(WEB_OBJ)
	@mkdir -p $(dir $@)
	$(EMCC) $(WEB_OBJ) -O2 -sASYNCIFY -sASYNCIFY_STACK_SIZE=131072 -sSTACK_SIZE=4194304 \
	    -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=134217728 -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -sFORCE_FILESYSTEM \
	    -Wl,--wrap=fopen,--wrap=fclose \
	    -sEXPORTED_FUNCTIONS=_main,_web_event,_web_pad,_web_audio_read,_malloc,_free \
	    -sEXPORTED_RUNTIME_METHODS=callMain,ccall,FS,HEAPU8 -o $@
$(BUILD)/web/%: platforms/web/%
	@mkdir -p $(dir $@)
	cp $< $@
$(BUILD)/web-obj/main.o: WEB_DEFS := -Dmain=slv_main
$(BUILD)/web-obj/%.o: src/%.c $(HEADERS) VERSION
	@mkdir -p $(dir $@)
	$(EMCC) $(DEFS) $(WEB_DEFS) -std=gnu99 -O2 $(WARN) -fsigned-char -fwrapv -Isrc -c $< -o $@
web-serve: web
	cd $(BUILD)/web && python3 -m http.server 8080

# Windows 95/98 and MS-DOS, with Open Watcom 2.0 in ~/watcom (or
# WATCOM=<folder>). tools/watcom_src.py rewrites the few things of C99 its
# compiler does not take. -s: no stack probes; -fp5: a Pentium.
WATCOM     ?= $(HOME)/watcom
WATCOM_BIN ?= $(firstword $(wildcard $(if $(filter Darwin,$(HOST)),$(if $(filter arm64,$(shell uname -m)),$(WATCOM)/armo64 $(WATCOM)/bino64,$(WATCOM)/bino64),$(WATCOM)/binl64 $(WATCOM)/binl)))
WCC        = WATCOM=$(WATCOM) $(WATCOM_BIN)/wcc386
WLINK      = PATH="$(WATCOM_BIN):$$PATH" WATCOM=$(WATCOM) $(WATCOM_BIN)/wlink
WCC_FLAGS  = -zq -za99 -5r -fp5 -fpi87 -zp8 -obilmrt -s -wcd=111 -wcd=201 -wcd=202 -fr=$(@:.obj=.err) \
             -dSLV_VERSION='"$(VERSION)"' -fi=src/platforms/watcom.h -i=src

# The engine's folders come before the system's, which has a control.h too.
# $(1) the platform, $(2) its system's options, $(3) its own sources.
define watcom_objects
$(1)_OBJ := $$(patsubst src/%.c,$$(BUILD)/$(1)/obj/%.obj,$$(ENGINE_SRC) $$(FILES_SRC) $(3))
$$(BUILD)/$(1)/obj/main.obj: WCC_MAIN := -dmain=slv_main
$$(BUILD)/$(1)/obj/%.obj: src/%.c $$(HEADERS) tools/watcom_src.py VERSION
	@mkdir -p $$(dir $$@)
	@python3 -B tools/watcom_src.py $$< $$(@:.obj=.c)
	$$(WCC) -i=$$(dir $$<) $$(WCC_FLAGS) $(2) $$(WCC_MAIN) -fo=$$@ $$(@:.obj=.c)
endef

$(eval $(call watcom_objects,win9x,-bt=nt -bm -i=$$(WATCOM)/h -i=$$(WATCOM)/h/nt,src/platforms/win9x.c))
$(BUILD)/win9x/obj/platforms/win9x.obj: WCC_MAIN := -dSLV_KEEP_NEAR
win9x: $(BUILD)/win9x/silver.exe
$(BUILD)/win9x/silver.exe: $(win9x_OBJ)
	@for o in $(win9x_OBJ); do echo "file $$o"; done > $(BUILD)/win9x/silver.lnk
	$(WLINK) option quiet system nt_win option stack=1m name $@ \
	    library user32.lib,gdi32.lib,winmm.lib,shell32.lib @$(BUILD)/win9x/silver.lnk

$(eval $(call watcom_objects,dos,-bt=dos -i=$$(WATCOM)/h,src/platforms/dos.c src/platforms/dither.c))
dos: $(BUILD)/dos/silver.exe
$(BUILD)/dos/silver.exe: $(dos_OBJ)
	@for o in $(dos_OBJ); do echo "file $$o"; done > $(BUILD)/dos/silver.lnk
	$(WLINK) option quiet system dos4g option stub=$(WATCOM)/binw/stub32a.exe option stack=1m name $@ \
	    @$(BUILD)/dos/silver.lnk
	cp $(WATCOM)/binw/dos32a.exe $(BUILD)/dos/
