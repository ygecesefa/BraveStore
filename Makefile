# SPDX-License-Identifier: GPL-2.0-only
# Switch 2 BraveStore — Native Switch 2 .nro Makefile (libounce + ounce-devkit)

DEVKITPRO ?= /opt/devkitpro
LIBOUNCE  ?= $(DEVKITPRO)/libounce
PORTLIBS  ?= $(DEVKITPRO)/portlibs/switch
VERSION   ?= 0.3.0
APP_NAME  ?= BraveStore
AUTHOR    ?= SW2 Homebrew

include $(LIBOUNCE)/switch2_cpu.mk

PREFIX    := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
OUT       := build
SRCS      := $(wildcard source/*.c)
OBJECTS   := $(patsubst source/%.c,$(OUT)/%.o,$(SRCS))

ARCH      := $(SWITCH2_CPU) -mtp=soft -fPIE
CFLAGS    := $(ARCH) -std=gnu11 -O2 -Wall -Wextra -Werror \
             -ffunction-sections -fdata-sections -MMD -MP \
             -D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE \
             -Ithird_party/libkaihen -I$(LIBOUNCE)/include -isystem $(PORTLIBS)/include
LDFLAGS   := $(ARCH) -specs=$(OUT)/switch.specs -Wl,--gc-sections
LIBS      := -L$(LIBOUNCE)/lib -L$(PORTLIBS)/lib -ljson-c -lminizip -lz -lounce_core -lm

all: $(OUT)/bravestore.nro

$(OUT):
	mkdir -p $@

$(OUT)/switch.specs: $(LIBOUNCE)/switch.specs | $(OUT)
	sed 's|%:getenv(DEVKITPRO /libnx/switch.ld)|$(abspath $(LIBOUNCE))/switch.ld|' $< > $@

$(OUT)/%.o: source/%.c | $(OUT)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

$(OUT)/bravestore.elf: $(OBJECTS) $(OUT)/switch.specs
	$(PREFIX)gcc $(LDFLAGS) $(OBJECTS) $(LIBS) -o $@

$(OUT)/bravestore.nacp: Makefile | $(OUT)
	$(DEVKITPRO)/tools/bin/nacptool --create "$(APP_NAME)" "$(AUTHOR)" "$(VERSION)" $@

$(OUT)/bravestore.nro: $(OUT)/bravestore.elf $(OUT)/bravestore.nacp assets/icon.jpg
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(OUT)/bravestore.nacp --icon=assets/icon.jpg

clean:
	rm -rf $(OUT)

-include $(OBJECTS:.o=.d)
.PHONY: all clean
