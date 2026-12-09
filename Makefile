#---------------------------------------------------------------------------------
# BrewShop - eShop-style Universal-DB storefront for Nintendo 3DS
# Author: MikePinku (pinkythegawd)           License: MIT
#
# Targets:
#   make        -> BrewShop.3dsx + BrewShop.smdh + BrewShop.cia
#   make cia    -> rebuild the CIA only
#   make clean
#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)

APP_TITLE       := BrewShop
APP_AUTHOR      := MikePinku (pinkythegawd)
APP_DESCRIPTION := eShop-style Universal-DB storefront for Nintendo 3DS
APP_VERSION     := 1.0.0
APP_ICON        := $(TOPDIR)/meta/icon.png
APP_BANNER_IMG  := $(TOPDIR)/meta/banner.png
APP_BANNER_WAV  := $(TOPDIR)/meta/banner.wav
APP_BANNER      := $(TOPDIR)/meta/banner.bnr

TARGET		:=	$(APP_TITLE)
BUILD		:=	build
SOURCES		:=	source
INCLUDES	:=	include

ifeq ($(wildcard $(APP_ICON)),)
$(error "$(APP_ICON) is missing. Run 'python3 .github/gen_icon.py' or drop any 48x48 PNG at that path.")
endif

BANNERTOOL ?= bannertool
MAKEROM    ?= makerom

#---------------------------------------------------------------------------------
TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

# Link the SMDH into the 3DSX so the Homebrew Launcher shows the icon, and
# bundle the UI icon spritesheet as romfs into both the 3DSX and the CIA.
_3DSXFLAGS = --smdh=$(OUTPUT).smdh
ROMFS_DIR := $(TOPDIR)/romfs
ifneq ($(wildcard $(ROMFS_DIR)/gfx/icons.png),)
_3DSXFLAGS += --romfs=$(ROMFS_DIR)
endif

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS	:=	-g -Wall -O2 -mword-relocations \
			$(ARCH) $(INCLUDE) -D__3DS__

CXXFLAGS :=	$(CFLAGS) -std=gnu++17 -fno-rtti

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=3dsx.specs $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS	:=	-lcitro2d -lcitro3d -lcurl -lmbedtls -lmbedx509 -lmbedcrypto \
			-ljansson -lpng -ljpeg -lz -lctru -lm

LIBDIRS	:=	$(CTRULIB) $(PORTLIBS)

#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(INCLUDES),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))

export OFILES	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(CPPFILES)),)
export LD := $(CC)
else
export LD := $(CXX)
endif

.PHONY: $(BUILD) clean all cia

#---------------------------------------------------------------------------------
all: $(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile all

cia: $(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile cia

#---------------------------------------------------------------------------------
$(BUILD):
	@[ -d $@ ] || mkdir -p $@

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr build $(TARGET).3dsx $(TARGET).smdh $(TARGET).elf $(TARGET).cia

#---------------------------------------------------------------------------------
else
DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
all: $(OUTPUT).3dsx $(OUTPUT).cia

$(OUTPUT).3dsx	:	$(OUTPUT).elf $(OUTPUT).smdh
$(OUTPUT).smdh	:	$(APP_ICON)
$(OUTPUT).elf	:	$(OFILES)
$(OUTPUT).cia	:	$(OUTPUT).elf $(OUTPUT).smdh $(APP_BANNER)

.PHONY: all banner cia

banner: $(APP_BANNER)

# bannertool converts banner.png (+ optional banner.wav) into a .bnr payload.
$(APP_BANNER)	:	$(APP_BANNER_IMG) $(APP_BANNER_WAV)
	@echo bannertool $@
	@$(BANNERTOOL) makebanner -i $< -a $(APP_BANNER_WAV) -o $@

#---------------------------------------------------------------------------------
CIA_ROMFS_DEP := $(if $(CIA_ROMFS),$(OUTPUT).romfs)

#---------------------------------------------------------------------------------
%.cia:
	@echo makerom $@
	@cd $(TOPDIR) && $(MAKEROM) -f cia -o $(OUTPUT).cia -elf $(OUTPUT).elf \
		-rsf $(TOPDIR)/meta/cia.rsf -icon $(APP_ICON) -banner $(APP_BANNER)

-include $(DEPSDIR)/*.d

#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
