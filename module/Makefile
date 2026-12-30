# nx2amiibo: virtual amiibo module (source/main.c), built like kaiHEN's attach module.
# Built like kaiHEN's attach/Makefile (GPL-2.0, ouncebrew).
DEVKITPRO ?= /opt/devkitpro
LIBOUNCE ?= $(DEVKITPRO)/libounce
KAIHEN_INC ?= $(DEVKITPRO)/portlibs/switch2/include
include $(LIBOUNCE)/switch2_cpu.mk
PREFIX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-

OUT ?= build
ARCH := $(SWITCH2_CPU) -mtp=soft -fPIC -mbranch-protection=standard
CFLAGS := $(ARCH) $(if $(ATTACH),-DNX2AMIIBO_ATTACH=1) $(if $(GLOBAL),-DNX2AMIIBO_GLOBAL=1) $(if $(FPS),-DNX2AMIIBO_FPS=1 -ffixed-x18) -std=gnu11 -O2 -Wall -Wextra -Werror -fvisibility=hidden \
    -ffunction-sections -fno-stack-protector -MMD -MP \
    -D__SWITCH__ -D__SWITCH2__ -I$(LIBOUNCE)/include -I$(KAIHEN_INC)

all: $(OUT)/subsdk

$(OUT):
	mkdir -p $@

$(OUT)/%.o: source/%.c | $(OUT)
	$(PREFIX)gcc $(CFLAGS) -c $< -o $@

$(OUT)/%.o: source/%.s | $(OUT)
	$(PREFIX)gcc $(ARCH) -c $< -o $@

# FPS=1 (with ATTACH=1, the manager's expert setting): also kaiHEN attach's core sampler and frame
# counter (gamestats.c, fps.c). Builds: build (normal), build-attach (ATTACH=1), build-fps (ATTACH=1 FPS=1),
# build-global (GLOBAL=1: one file for every game, added by the plugin in ../plugin).
OBJS := $(OUT)/crt0.o $(OUT)/main.o $(if $(FPS),$(OUT)/gamestats.o $(OUT)/fps.o)

$(OUT)/nx2amiibo.elf: $(OBJS) module.ld walk.inc
	$(PREFIX)gcc $(ARCH) -nostartfiles -shared -Wl,-T,module.ld -Wl,--gc-sections \
	    -Wl,-z,text -Wl,--build-id=sha1 -Wl,--hash-style=sysv -Wl,-init=nx2amiiboInit \
	    -Wl,-Bsymbolic -Wl,--exclude-libs=ALL \
	    $(OBJS) -L$(LIBOUNCE)/lib -lounce_core -lc -lgcc -o $@

$(OUT)/subsdk: $(OUT)/nx2amiibo.elf
	$(DEVKITPRO)/tools/bin/elf2nso $< $@

clean:
	rm -rf $(OUT)

-include $(OUT)/*.d
.PHONY: all clean
