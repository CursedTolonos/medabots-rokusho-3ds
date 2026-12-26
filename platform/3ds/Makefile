# Nintendo 3DS build. Needs devkitPro's 3ds-dev packages.
#   make -C platform/3ds -j            the game
#   make -C platform/3ds -j cia        the game as a .cia to install; needs makerom and bannertool as well
#   make -C platform/3ds -j TEST=1     the test build, see test_run.c
#   make -C platform/3ds -j SPEED=1    the speed test, see speed_test.c; also with cia, then a program of its own
ifeq ($(strip $(DEVKITPRO)),)
$(error Please set DEVKITPRO, for example: export DEVKITPRO=/opt/devkitpro)
endif

ROOT   := $(abspath $(CURDIR)/../..)
BUILD  ?= $(ROOT)/build/3ds$(if $(TEST),-test)$(if $(SPEED),-speed)
NAME   := $(if $(SPEED),medabots-speed-test,medabotsRM)
RSF    := $(if $(SPEED),$(BUILD)/speed.rsf,cia.rsf)
TITLE  := $(if $(SPEED),Medabots speed test,Medabots: Rokusho & Metabee)
# The title's version for the console: 1.3 is 1.0.3 there, because makerom 0.19.0 drops the number in the middle. Up to 1.2 it was
# always 1.0.0. The console should see a newer title, or the HOME Menu may go on showing the name and icon that it knows.
TITLE_VERSION := $(shell sed -n 's/^\#define PORT_VERSION "\([0-9]*\)\.\([0-9]*\)".*/-major \1 -minor 0 -micro \2/p' $(ROOT)/port/include/port.h)
BIN    := $(DEVKITPRO)/devkitARM/bin/arm-none-eabi-
CC     := $(BIN)gcc
CTRU   := $(DEVKITPRO)/libctru
TOOLS  := $(DEVKITPRO)/tools/bin
MAKEROM    ?= makerom
BANNERTOOL ?= bannertool

GAME_SRC := $(shell cd $(ROOT) && find game/src -name '*.c')
PORT_SRC := $(shell cd $(ROOT) && find port -name '*.c')
OBJS     := $(patsubst %,$(BUILD)/%.o,$(basename $(GAME_SRC) $(PORT_SRC))) $(BUILD)/main.o $(BUILD)/gpu.o $(BUILD)/flat.o $(BUILD)/link.o $(BUILD)/net.o $(BUILD)/platform/net/internet.o $(BUILD)/division.o
ifneq ($(TEST),)
OBJS     += $(BUILD)/test_run.o $(BUILD)/platform/test/script.o $(BUILD)/platform/test/give_all.o $(BUILD)/platform/test/link_play.o
TESTFLG  := -DTEST_BUILD
endif
ifneq ($(SPEED),)
OBJS     += $(BUILD)/speed_test.o
TESTFLG  += -DSPEED_TEST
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
	$(TOOLS)/smdhtool --create "$(TITLE)" "$(TITLE)" "CursedTolonos" $< $@

$(BUILD)/$(NAME).cia: $(BUILD)/$(NAME).elf $(BUILD)/$(NAME).smdh $(BUILD)/$(NAME).bnr $(RSF)
	$(MAKEROM) -f cia -o $@ -elf $< -rsf $(RSF) -icon $(BUILD)/$(NAME).smdh -banner $(BUILD)/$(NAME).bnr -target t -exefslogo $(TITLE_VERSION)

$(BUILD)/speed.rsf: cia.rsf
	@mkdir -p $(@D)
	sed -e 's/MedaRM/MedaSpeed/' -e 's/CTR-H-MDRM/CTR-H-MDRS/' -e 's/FA24E/FA24F/' -e 's/fa24e/fa24f/' \
	  -e 's/804MHz/268MHz/' -e 's/\(EnableL2Cache *: \)true/\1false/' $< > $@

$(BUILD)/$(NAME).bnr: banner.cgfx jingle.wav
	@mkdir -p $(@D)
	$(BANNERTOOL) makebanner -ci banner.cgfx -a jingle.wav -o $@

$(BUILD)/$(NAME).elf: $(OBJS)
	@$(CC) -specs=3dsx.specs $(ARCH) -g -Wl,--gc-sections,--no-enum-size-warning,-Map,$(BUILD)/$(NAME).map -o $@ $(OBJS) \
	  -L$(CTRU)/lib -lcitro3d -lctru -lm

$(BUILD)/game/%.o: $(ROOT)/game/%.c
	@mkdir -p $(@D)
	@$(CC) $(SHARED) $(GAMEFLG) -c $< -o $@
	@$(BIN)objcopy $(CHECKED) $@

$(BUILD)/port/%.o: $(ROOT)/port/%.c
	@mkdir -p $(@D)
	@$(CC) $(SHARED) $(filter -DSPEED_TEST,$(TESTFLG)) -O2 -Wall -Wno-builtin-declaration-mismatch -c $< -o $@

$(BUILD)/platform/net/%.o: $(ROOT)/platform/net/%.c
	@mkdir -p $(@D)
	@$(CC) $(COMMON) -std=gnu11 -O2 -Wall -Wextra -D__3DS__ -I$(CTRU)/include -I$(ROOT)/port/include -c $< -o $@

$(BUILD)/platform/test/%.o: $(ROOT)/platform/test/%.c
	@mkdir -p $(@D)
	@$(CC) $(SHARED) -O1 -funsigned-char -Wall -Wno-builtin-declaration-mismatch -c $< -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(@D)
	@$(CC) $(COMMON) $(TESTFLG) -std=gnu11 -O2 -Wall -Wextra -D__3DS__ -I$(CTRU)/include -I$(ROOT)/port/include -c $< -o $@

$(BUILD)/flat.o: flat.v.pica
	@mkdir -p $(@D)
	@$(TOOLS)/picasso -o $(BUILD)/flat.shbin $<
	@cd $(BUILD) && $(TOOLS)/bin2s flat.shbin > flat.s && echo >> flat.s
	@$(CC) $(ARCH) -c $(BUILD)/flat.s -o $@

$(BUILD)/division.o: division.s
	@mkdir -p $(@D)
	@$(CC) $(ARCH) -c $< -o $@

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
