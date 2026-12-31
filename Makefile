# Nintendo Wii U (Aroma) build for WIIUpout.
#
# Requirements: devkitPro with devkitPPC, wut, wiiu portlibs (SDL2), and the
# wuhbtool/elf2rpl tools in $(DEVKITPRO)/tools/bin.
#
# Usage:
#   make -j4
#   make DEVKITPRO=/path/to/devkitpro -j4
#   make clean

DEVKITPRO ?= /opt/devkitpro
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
WUT_ROOT  ?= $(DEVKITPRO)/wut
PORTLIBS  ?= $(DEVKITPRO)/portlibs
TOOLS     ?= $(DEVKITPRO)/tools/bin

CC      := $(DEVKITPPC)/bin/powerpc-eabi-gcc
ELF2RPL := $(TOOLS)/elf2rpl
WUHBT   := $(TOOLS)/wuhbtool

APP_NAME       := WIIUpout
APP_SHORTNAME  := WIIUpout
APP_AUTHOR     := gramodrana
APP_CONTENT    := content
APP_ICON       := assets/icon.png
APP_TV_SPLASH  := assets/tv_splash.png
APP_DRC_SPLASH := assets/drc_splash.png

TARGET   := WIIUpout
ELF      := $(TARGET).elf
RPX      := $(TARGET).rpx
WUHB     := $(TARGET).wuhb
BUILD    := build
SRC_REPO := wipeout-rewrite

MACHDEP := -DESPRESSO -mcpu=750 -meabi -mhard-float

CFLAGS := -g -O3 -std=gnu11 \
	-ffast-math -fno-math-errno \
	-ffunction-sections -fdata-sections \
	-Wall -Wno-unused-variable -Wno-unused-but-set-variable \
	-Wno-unused-function -Wno-format-truncation -Wno-stringop-overflow \
	$(MACHDEP) -D__WIIU__ -D__WUT__ -D__PPC__ -DRENDERER_SOFTWARE \
	-I$(SRC_REPO)/src/libs -I$(SRC_REPO)/src \
	-I$(PORTLIBS)/wiiu/include -I$(PORTLIBS)/wiiu/include/SDL2 \
	-I$(PORTLIBS)/ppc/include -I$(WUT_ROOT)/include

LDFLAGS := -g $(MACHDEP) \
	-Wl,-Map,$(BUILD)/$(TARGET).map \
	-L$(WUT_ROOT)/lib -L$(PORTLIBS)/wiiu/lib -L$(PORTLIBS)/ppc/lib \
	-specs=$(WUT_ROOT)/share/wut.specs

LDLIBS := -lSDL2 -lwut -lm

COMMON_SRC := \
	src/wipeout/race.c \
	src/wipeout/camera.c \
	src/wipeout/object.c \
	src/wipeout/droid.c \
	src/wipeout/ui.c \
	src/wipeout/hud.c \
	src/wipeout/image.c \
	src/wipeout/game.c \
	src/wipeout/menu.c \
	src/wipeout/main_menu.c \
	src/wipeout/ingame_menus.c \
	src/wipeout/wiiu_options.c \
	src/wipeout/i18n.c \
	src/wipeout/title.c \
	src/wipeout/intro.c \
	src/wipeout/scene.c \
	src/wipeout/ship.c \
	src/wipeout/ship_ai.c \
	src/wipeout/ship_player.c \
	src/wipeout/track.c \
	src/wipeout/weapon.c \
	src/wipeout/particle.c \
	src/wipeout/sfx.c \
	src/utils.c \
	src/types.c \
	src/system.c \
	src/mem.c \
	src/input.c \
	src/render_software.c

SRC := $(addprefix $(SRC_REPO)/,$(COMMON_SRC)) $(SRC_REPO)/src/platform_wiiu.c
OBJ := $(patsubst %.c,$(BUILD)/%.o,$(SRC))
DEP := $(OBJ:.o=.d)
CONTENT_STAMP := $(BUILD)/content.stamp

.PHONY: all clean
all: $(WUHB)

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(ELF): $(OBJ)
	$(CC) $(LDFLAGS) $(OBJ) $(LDLIBS) -o $@

$(RPX): $(ELF)
	PATH="$(TOOLS):$$PATH" $(ELF2RPL) $< $@

$(CONTENT_STAMP): $(shell find $(APP_CONTENT) -type f 2>/dev/null)
	@mkdir -p $(BUILD)
	@touch $@

$(WUHB): $(RPX) $(CONTENT_STAMP) $(APP_ICON) $(APP_TV_SPLASH) $(APP_DRC_SPLASH)
	PATH="$(TOOLS):$$PATH" $(WUHBT) $< $@ \
		--content=$(APP_CONTENT) \
		--name="$(APP_NAME)" \
		--short-name="$(APP_SHORTNAME)" \
		--author="$(APP_AUTHOR)" \
		--icon=$(APP_ICON) \
		--tv-image=$(APP_TV_SPLASH) \
		--drc-image=$(APP_DRC_SPLASH)
	@ls -lh $@

clean:
	rm -rf $(BUILD) $(ELF) $(RPX) $(WUHB)

-include $(DEP)
