# Nintendo 3DS build. Needs devkitPro's 3ds-dev packages.
#   make -C platform/3ds -j            the game
#   make -C platform/3ds -j cia        the game as a .cia to install; needs makerom and bannertool as well
#   make -C platform/3ds -j TEST=1     the test build, see test_run.c
ifeq ($(strip $(DEVKITPRO)),)
$(error Please set DEVKITPRO, for example: export DEVKITPRO=/opt/devkitpro)
endif

ROOT   := $(abspath $(CURDIR)/../..)
BUILD  ?= $(ROOT)/build/3ds$(if $(TEST),-test)
NAME   := medabots-rokusho
VERSION := 1.1
BIN    := $(DEVKITPRO)/devkitARM/bin/arm-none-eabi-
CC     := $(BIN)gcc
CTRU   := $(DEVKITPRO)/libctru
TOOLS  := $(DEVKITPRO)/tools/bin
MAKEROM    ?= makerom
BANNERTOOL ?= bannertool

GAME_SRC := $(shell cd $(ROOT) && find game/src -name '*.c')
PORT_SRC := $(shell cd $(ROOT) && find port -name '*.c')
OBJS     := $(patsubst %,$(BUILD)/%.o,$(basename $(GAME_SRC) $(PORT_SRC))) $(BUILD)/main.o $(BUILD)/link.o $(BUILD)/net.o $(BUILD)/platform/net/internet.o $(BUILD)/division.o
ifneq ($(TEST),)
OBJS     += $(BUILD)/test_run.o $(BUILD)/platform/test/script.o $(BUILD)/platform/test/give_all.o $(BUILD)/platform/test/link_play.o
TESTFLG  := -DTEST_BUILD
endif

ARCH    := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfp -mtp=soft
# -fno-short-enums, -funsigned-char: the layouts and types of the GBA compiler.
COMMON  := $(ARCH) -g -ffunction-sections -fdata-sections -fno-strict-aliasing -fwrapv \
           -fno-aggressive-loop-optimizations -MMD -MP
SHARED  := $(COMMON) -std=gnu11 -fno-short-enums -I$(ROOT)/port/include -I$(ROOT)/port/generated -I$(ROOT)/game/include
GAMEFLG := -O1 -funsigned-char -fno-builtin -w -Werror=implicit-function-declaration -Werror=implicit-int -Werror=return-type
CHECKED := --redefine-sym __aeabi_idiv=port_idiv --redefine-sym __aeabi_uidiv=port_uidiv \
           --redefine-sym __aeabi_idivmod=port_idivmod --redefine-sym __aeabi_uidivmod=port_uidivmod

.PHONY: all cia clean
all: $(BUILD)/$(NAME).3dsx
cia: $(BUILD)/$(NAME).cia

$(BUILD)/$(NAME).3dsx: $(BUILD)/$(NAME).elf $(BUILD)/$(NAME).smdh
	$(TOOLS)/3dsxtool $< $@ --smdh=$(BUILD)/$(NAME).smdh

$(BUILD)/$(NAME).smdh: icon.png
	@mkdir -p $(@D)
	$(TOOLS)/smdhtool --create "Medabots: Rokusho" "Medabots: Rokusho Version for New 3DS" "medabots-rokusho-3ds" $< $@

$(BUILD)/$(NAME).cia: $(BUILD)/$(NAME).elf $(BUILD)/$(NAME).smdh $(BUILD)/$(NAME).bnr cia.rsf
	$(MAKEROM) -f cia -o $@ -elf $< -rsf cia.rsf -icon $(BUILD)/$(NAME).smdh -banner $(BUILD)/$(NAME).bnr -target t -exefslogo

$(BUILD)/$(NAME).bnr: banner.png jingle.wav
	@mkdir -p $(@D)
	$(BANNERTOOL) makebanner -i banner.png -a jingle.wav -o $@

$(BUILD)/$(NAME).elf: $(OBJS)
	@$(CC) -specs=3dsx.specs $(ARCH) -g -Wl,--gc-sections,--no-enum-size-warning,-Map,$(BUILD)/$(NAME).map -o $@ $(OBJS) \
	  -L$(CTRU)/lib -lctru -lm

$(BUILD)/game/%.o: $(ROOT)/game/%.c
	@mkdir -p $(@D)
	@$(CC) $(SHARED) $(GAMEFLG) -c $< -o $@
	@$(BIN)objcopy $(CHECKED) $@

$(BUILD)/port/%.o: $(ROOT)/port/%.c
	@mkdir -p $(@D)
	@$(CC) $(SHARED) -O2 -Wall -Wno-builtin-declaration-mismatch -c $< -o $@

$(BUILD)/platform/net/%.o: $(ROOT)/platform/net/%.c
	@mkdir -p $(@D)
	@$(CC) $(COMMON) -std=gnu11 -O2 -Wall -Wextra -D__3DS__ -I$(CTRU)/include -I$(ROOT)/port/include -c $< -o $@

$(BUILD)/platform/test/%.o: $(ROOT)/platform/test/%.c
	@mkdir -p $(@D)
	@$(CC) $(SHARED) -O1 -funsigned-char -Wall -Wno-builtin-declaration-mismatch -c $< -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	@$(CC) $(COMMON) $(TESTFLG) -DVERSION='"$(VERSION)"' -std=gnu11 -O2 -Wall -Wextra -D__3DS__ -I$(CTRU)/include -I$(ROOT)/port/include -c $< -o $@

$(BUILD)/division.o: division.s
	@mkdir -p $(@D)
	@$(CC) $(ARCH) -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
