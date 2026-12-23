# PlayStation Portable, with the PSPSDK's build.mak. Use `make psp` from
# the repository root; it writes build/psp/SILVER/EBOOT.PBP.

ROOT := ../..
include $(ROOT)/sources.mk
OUT  := $(ROOT)/build/psp
SRC  := $(ENGINE_SRC) $(POSIX_SRC) src/platforms/psp.c src/platforms/dither.c

TARGET  = $(OUT)/silver
OBJS    = $(patsubst src/%.c,$(OUT)/obj/%.o,$(SRC))
INCDIR  = $(ROOT)/src
# -G0: the SDK's objects and ours do not share a small-data area.
# -fsigned-char, -fwrapv: the engine is from x86.
CFLAGS  = -O2 -G0 -std=gnu99 -fsigned-char -fwrapv -Wall -Wextra -Wno-unused-parameter \
          -Wno-format-truncation -DSLV_VERSION='"$(VERSION)"'
ASFLAGS = $(CFLAGS)
LIBS    = -lpspgu -lpspge -lpspdebug -lpspdisplay -lpspctrl -lpspaudio -lpsppower -lpsprtc -lm

EXTRA_TARGETS    = EBOOT
PSP_EBOOT_TITLE  = Silver
PSP_EBOOT_ICON   = ICON0.PNG
PSP_LARGE_MEMORY = 1

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

$(OUT)/obj/main.o: CFLAGS += -Dmain=slv_main
$(OUT)/obj/%.o: $(ROOT)/src/%.c $(wildcard $(ROOT)/src/*.h $(ROOT)/src/platforms/*.h) $(ROOT)/VERSION
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -I$(INCDIR) -c $< -o $@

.PHONY: EBOOT
EBOOT: $(TARGET).elf
	@mkdir -p $(OUT)/SILVER
	$(STRIP) $(TARGET).elf -o $(OUT)/silver_strip.elf
	$(MKSFO) -d MEMSIZE=1 '$(PSP_EBOOT_TITLE)' $(OUT)/PARAM.SFO
	$(PACK_PBP) $(OUT)/SILVER/EBOOT.PBP $(OUT)/PARAM.SFO $(PSP_EBOOT_ICON) NULL NULL NULL NULL $(OUT)/silver_strip.elf NULL
