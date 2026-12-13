# PSL1GHT application Makefile, based on the official blitting sample.
.SUFFIXES:

PROJECT_ROOT := $(CURDIR)
export PKGFILES := $(PROJECT_ROOT)/package_files

ifeq ($(strip $(PSL1GHT)),)
$(error "Please set PSL1GHT in your environment. export PSL1GHT=<path>")
endif

include $(PSL1GHT)/ppu_rules

TARGET    := ps3-arduino-studio
BUILD     := build
SOURCES   := source
INCLUDES  := include

TITLE     := PS3 Arduino Studio
APPID     := ARDUINO1
CONTENTID := UP0001-$(APPID)_00-0000000000000000

CFLAGS    = -Wall -Wextra -mcpu=cell $(MACHDEP) $(INCLUDE) -I$(PS3DEV)/portlibs/ppu/include
CXXFLAGS  = $(CFLAGS)
CXXFLAGS += -I$(PS3DEV)/portlibs/ppu/include -I$(PS3DEV)/portlibs/ppu/include/freetype2
LDFLAGS   = $(MACHDEP) -Wl,-Map,$(notdir $@).map

LIBS      := -L$(PS3DEV)/portlibs/ppu/lib -lfreetype -lz -lrsx -lgcm_sys -lio -lsysutil -lrt -llv2 -lm
LIBDIRS   :=

ifneq ($(BUILD),$(notdir $(CURDIR)))
export OUTPUT  := $(CURDIR)/$(TARGET)
export VPATH   := $(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR := $(CURDIR)/$(BUILD)
export BUILDDIR:= $(CURDIR)/$(BUILD)

CFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
sFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
SFILES   := $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.S)))

ifeq ($(strip $(CPPFILES)),)
export LD := $(CC)
else
export LD := $(CXX)
endif

export OFILES := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(sFILES:.s=.o) $(SFILES:.S=.o)
export INCLUDE := $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) $(LIBPSL1GHT_INC) -I$(CURDIR)/$(BUILD) -I$(PS3DEV)/portlibs/ppu/include
export LIBPATHS := $(LIBPSL1GHT_LIB) -L$(PS3DEV)/portlibs/ppu/lib

.PHONY: $(BUILD) clean bin run pkg stage-assets
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

stage-assets:
	@rm -rf "$(PROJECT_ROOT)/package_files/USRDIR/assets"
	@mkdir -p "$(PROJECT_ROOT)/package_files/USRDIR"
	@cp -R "$(PROJECT_ROOT)/assets" "$(PROJECT_ROOT)/package_files/USRDIR/assets"

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).fake.self $(OUTPUT).pkg

run:
	ps3load $(OUTPUT).self

pkg: stage-assets $(BUILD) $(OUTPUT).pkg

else
DEPENDS := $(OFILES:.o=.d)
$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)
-include $(DEPENDS)
endif
