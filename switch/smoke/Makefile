#---------------------------------------------------------------------------------
# SSSVRecomp-NX — M01 toolchain smoke test
#
# Derived from the official libnx application template shipped with
# devkitPro switch-examples 20260201-1:
#   /opt/devkitpro/examples/switch/templates/application/Makefile
# and the libnx rules in $(DEVKITPRO)/libnx/switch_rules.
#
# Project deltas are marked [D1]-[D3] and explained in
# docs/milestones/M01-toolchain-smoke.md (T04).
#
# M01 smoke test only. Production build root is switch/CMakeLists.txt (M03).
#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

#---------------------------------------------------------------------------------
# [D1] Artifact placement.
# Everything generated is relocated to <repo>/out/smoke so the source tree stays
# clean. BUILD is no longer a single path component, which the template's
# "BUILD != notdir(CURDIR)" recursion guard cannot express, so that guard is
# replaced by an explicit sub-make sentinel (SSSVNX_SUBMAKE) below.
#---------------------------------------------------------------------------------
MAKEFILE_DIR	:=	$(dir $(abspath $(firstword $(MAKEFILE_LIST))))
ROOT		:=	$(abspath $(MAKEFILE_DIR)/../..)
OUTDIR		?=	$(ROOT)/out/smoke

# [D1] Target name and relocated artifacts. Overridable on the make command
# line so the M04A C0 control reuses this build system without touching the
# frozen M01 smoke source or its out/smoke artifacts.
TARGET		?=	sssvnx-smoke
BUILD		:=	$(OUTDIR)/obj
SOURCES		?=	source
DATA		?=	data
INCLUDES	?=	include
#ROMFS		:=	romfs

#---------------------------------------------------------------------------------
# [D2] Application metadata written into the .nacp.
#---------------------------------------------------------------------------------
APP_TITLE	?=	SSSVRecomp-NX M01
APP_AUTHOR	?=	SSSVRecomp-NX
APP_VERSION	?=	0.1.0-m01

#---------------------------------------------------------------------------------
# [D3] Traceable, reproducible build identity.
# GIT_REV is the short HEAD hash, suffixed -dirty when the work tree differs.
# SOURCE_DATE_EPOCH, when set, fixes the UTC stamp; otherwise build time is used.
#---------------------------------------------------------------------------------
GIT_REV		:=	$(shell git -C "$(ROOT)" rev-parse --short=12 HEAD 2>/dev/null || echo unknown)
GIT_DIRTY	:=	$(shell test -n "$$(git -C "$(ROOT)" status --porcelain 2>/dev/null)" && echo -dirty)
BUILD_ID	?=	$(GIT_REV)$(GIT_DIRTY)
BUILD_EPOCH	:=	$(if $(SOURCE_DATE_EPOCH),$(SOURCE_DATE_EPOCH),$(shell date -u +%s))
BUILD_UTC	:=	$(shell date -u -d @$(BUILD_EPOCH) +%Y-%m-%dT%H:%M:%SZ)

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS	:=	-g -Wall -O2 -ffunction-sections \
			$(ARCH) $(DEFINES)

CFLAGS	+=	$(INCLUDE) -D__SWITCH__
CFLAGS	+=	-DSSSVNX_BUILD_ID=\"$(BUILD_ID)\" -DSSSVNX_BUILD_UTC=\"$(BUILD_UTC)\"
CFLAGS	+=	-ffile-prefix-map="$(ROOT)"=.

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,"$(OUTPUT).map"

LIBS	:= -lnx

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:= $(PORTLIBS) $(LIBNX)


#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifeq ($(SSSVNX_SUBMAKE),)
#---------------------------------------------------------------------------------

# [D1] Refuse invocation from outside switch/smoke: sources are CWD-relative.
ifneq ($(abspath $(CURDIR)),$(patsubst %/,%,$(MAKEFILE_DIR)))
$(error run make from switch/smoke, or with: make -C switch/smoke)
endif

# [D3] Fail closed if the identity inputs are unusable.
ifeq ($(strip $(BUILD_UTC)),)
$(error invalid SOURCE_DATE_EPOCH '$(SOURCE_DATE_EPOCH)')
endif
ifeq ($(GIT_REV),unknown)
$(warning build ID unavailable: git not found or not a repository)
endif

export SSSVNX_SUBMAKE	:=	1
export OUTPUT		:=	$(OUTDIR)/$(TARGET)
export TOPDIR		:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES 	:=	$(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(DEPSDIR)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(CONFIG_JSON)),)
	jsons := $(wildcard *.json)
	ifneq (,$(findstring $(TARGET).json,$(jsons)))
		export APP_JSON := $(TOPDIR)/$(TARGET).json
	else
		ifneq (,$(findstring config.json,$(jsons)))
			export APP_JSON := $(TOPDIR)/config.json
		endif
	endif
else
	export APP_JSON := $(TOPDIR)/$(CONFIG_JSON)
endif

ifeq ($(strip $(ICON)),)
	icons := $(wildcard *.jpg)
	ifneq (,$(findstring $(TARGET).jpg,$(icons)))
		export APP_ICON := $(TOPDIR)/$(TARGET).jpg
	else
		ifneq (,$(findstring icon.jpg,$(icons)))
			export APP_ICON := $(TOPDIR)/icon.jpg
		endif
	endif
else
	export APP_ICON := $(TOPDIR)/$(ICON)
endif

ifeq ($(strip $(NO_ICON)),)
	export NROFLAGS += --icon=$(APP_ICON)
endif

# [D1] .nacp and .map follow the artifact, not the source tree.
ifeq ($(strip $(NO_NACP)),)
	export NROFLAGS += --nacp=$(OUTPUT).nacp
endif

ifneq ($(APP_TITLEID),)
	export NACPFLAGS += --titleid=$(APP_TITLEID)
endif

ifneq ($(ROMFS),)
	export NROFLAGS += --romfsdir=$(CURDIR)/$(ROMFS)
endif

.PHONY: $(BUILD) clean all

#---------------------------------------------------------------------------------
all: $(BUILD)

$(BUILD):
	@[ -d "$@" ] || mkdir -p "$@"
	@$(MAKE) --no-print-directory -C "$(BUILD)" -f "$(CURDIR)/Makefile"

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr "$(BUILD)" "$(OUTPUT).nro" "$(OUTPUT).nacp" "$(OUTPUT).elf" "$(OUTPUT).map" \
		"$(OUTPUT).nsp" "$(OUTPUT).nso" "$(OUTPUT).npdm"


#---------------------------------------------------------------------------------
else

# [D1] A recursive make must receive the top-level export.
ifeq ($(strip $(OUTPUT)),)
$(error OUTPUT unset: recursive make invoked without the top-level environment)
endif

.PHONY:	all

DEPENDS	:=	$(OFILES:.o=.d)

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
ifeq ($(strip $(APP_JSON)),)

all	:	$(OUTPUT).nro

ifeq ($(strip $(NO_NACP)),)
$(OUTPUT).nro	:	$(OUTPUT).elf $(OUTPUT).nacp
else
$(OUTPUT).nro	:	$(OUTPUT).elf
endif

else

all	:	$(OUTPUT).nsp

$(OUTPUT).nsp	:	$(OUTPUT).nso $(OUTPUT).npdm

$(OUTPUT).nso	:	$(OUTPUT).elf

endif

$(OUTPUT).elf	:	$(OFILES)

$(OFILES_SRC)	: $(HFILES_BIN)

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

-include $(DEPENDS)

#---------------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------------
