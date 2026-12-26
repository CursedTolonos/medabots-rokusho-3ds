# 32-bit PC test build (Linux / WSL). Usage: make -C platform/host -j BUILD=/tmp/medabots-host
ROOT  := $(abspath $(CURDIR)/../..)
BUILD ?= /tmp/medabots-host
CC    := gcc -m32

GAME_SRC := $(shell cd $(ROOT) && find game/src -name '*.c')
PORT_SRC := $(shell cd $(ROOT) && find port -name '*.c')
HOST_SRC := platform/host/main.c platform/host/crt.c platform/host/remote.c platform/host/fighter.c platform/host/live.c platform/host/link.c platform/net/internet.c platform/test/script.c platform/test/give_all.c platform/test/link_play.c
OBJS     := $(patsubst %.c,$(BUILD)/%.o,$(GAME_SRC) $(PORT_SRC) $(HOST_SRC))

COMMON  := -DPORT_GUARD_PAGES -O1 -g -fno-omit-frame-pointer -fno-pic -fno-strict-aliasing -fwrapv -fno-aggressive-loop-optimizations -fno-stack-protector -MMD -MP \
           -mfpmath=sse -msse2 -isystem $(BUILD)/inc -isystem /usr/include/x86_64-linux-gnu \
           -I$(ROOT)/port/include -I$(ROOT)/port/generated $(EXTRA)
GAMEINC := -I$(ROOT)/game/include
GAMEFLG := -std=gnu11 -funsigned-char -fno-builtin -w -Werror=implicit-function-declaration -Werror=implicit-int \
           -Werror=return-type

$(BUILD)/host: $(OBJS)
	@$(CC) -nostdlib -no-pie -Wl,-Ttext-segment=0x10000000 -Wl,--dynamic-linker=/usr/lib32/ld-linux.so.2 -o $@ $(OBJS) \
	  /usr/lib32/libc.so.6 /usr/lib32/libgcc_s.so.1

$(BUILD)/inc/gnu/stubs-32.h:
	@mkdir -p $(@D) && touch $@

$(BUILD)/game/%.o: $(ROOT)/game/%.c | $(BUILD)/inc/gnu/stubs-32.h
	@mkdir -p $(@D)
	@$(CC) $(COMMON) $(GAMEINC) $(GAMEFLG) -c $< -o $@

$(BUILD)/port/%.o: $(ROOT)/port/%.c | $(BUILD)/inc/gnu/stubs-32.h
	@mkdir -p $(@D)
	@$(CC) $(COMMON) $(GAMEINC) -std=gnu11 -Wall -Wno-builtin-declaration-mismatch -c $< -o $@

$(BUILD)/platform/test/give_all.o $(BUILD)/platform/test/link_play.o $(BUILD)/platform/host/fighter.o $(BUILD)/platform/host/live.o: GIVE := $(GAMEINC) $(GAMEFLG)
$(BUILD)/platform/%.o: $(ROOT)/platform/%.c | $(BUILD)/inc/gnu/stubs-32.h
	@mkdir -p $(@D)
	@$(CC) $(COMMON) $(GIVE) -std=gnu11 -Wall -c $< -o $@

-include $(OBJS:.o=.d)
