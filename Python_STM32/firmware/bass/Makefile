# bass — firmware for the onboard DSP board in the bass (STM32H725RGV6)
#
# Targets:
#   make         build/bass.elf, .bin, .hex, .map
#   make size    arm-none-eabi-size on the elf
#   make clean   rm -rf build/
#
# No `make upload` target — flashing is done from STM32CubeIDE's debug launcher
# (J-Link), which loads build/bass.elf into internal flash over SWD.
#
# Board drivers and services come from ../onboard, the application from src/.

TARGET   := bass
ONBOARD  := ../onboard
BUILDDIR := build

# ----- toolchain -----
TOOLCHAIN_PREFIX ?= arm-none-eabi-
CC      := $(TOOLCHAIN_PREFIX)gcc
CXX     := $(TOOLCHAIN_PREFIX)g++
LD      := $(TOOLCHAIN_PREFIX)g++
OBJCOPY := $(TOOLCHAIN_PREFIX)objcopy
SIZE    := $(TOOLCHAIN_PREFIX)size

# ----- paths -----
INCLUDES := \
  -Isrc \
  -I$(ONBOARD) \
  -I$(ONBOARD)/cmsis/core \
  -I$(ONBOARD)/cmsis/device

# ----- flags -----
CPU      := -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard
DEFINES  := -DSTM32H725xx -DHSE_VALUE=24000000
WARNINGS := -Wall -Wextra -Wshadow -Wundef
OPT      := -O2 -g3

CFLAGS  := $(CPU) $(OPT) $(WARNINGS) $(DEFINES) $(INCLUDES) \
           -ffreestanding -nostdlib -nostartfiles -fno-common \
           -fdata-sections -ffunction-sections \
           -std=gnu11

CXXFLAGS := $(CPU) $(OPT) $(WARNINGS) $(DEFINES) $(INCLUDES) \
            -ffreestanding -nostdlib -nostartfiles -fno-common \
            -fdata-sections -ffunction-sections \
            -std=c++17 \
            -fno-exceptions -fno-rtti \
            -fno-use-cxa-atexit -fno-threadsafe-statics \
            -Wno-register

LDSCRIPT := $(ONBOARD)/linker/stm32h725_flash.ld
LDFLAGS  := $(CPU) -nostdlib -nostartfiles \
            -T $(LDSCRIPT) \
            -Wl,--gc-sections \
            -Wl,-Map=$(BUILDDIR)/$(TARGET).map \
            -Wl,--print-memory-usage

# ----- sources -----
APP_SRCS       := $(wildcard src/*.cpp)
ONBOARD_C_SRCS := $(wildcard $(ONBOARD)/*.c)
ONBOARD_SRCS   := $(wildcard $(ONBOARD)/*.cpp)

OBJS := $(patsubst %.cpp, $(BUILDDIR)/%.o, $(APP_SRCS)) \
        $(patsubst $(ONBOARD)/%.c,   $(BUILDDIR)/onboard/%.o, $(ONBOARD_C_SRCS)) \
        $(patsubst $(ONBOARD)/%.cpp, $(BUILDDIR)/onboard/%.o, $(ONBOARD_SRCS))
DEPS := $(OBJS:.o=.d)

# ----- rules -----
.PHONY: all clean size
all: $(BUILDDIR)/$(TARGET).elf $(BUILDDIR)/$(TARGET).bin $(BUILDDIR)/$(TARGET).hex size

# Editing the makefile forces a full rebuild so stale objects can't linger.
$(OBJS): $(MAKEFILE_LIST)

$(BUILDDIR)/onboard/%.o: $(ONBOARD)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILDDIR)/onboard/%.o: $(ONBOARD)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILDDIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILDDIR)/$(TARGET).elf: $(OBJS) $(LDSCRIPT)
	$(LD) $(OBJS) $(LDFLAGS) -lgcc -o $@

$(BUILDDIR)/$(TARGET).bin: $(BUILDDIR)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(BUILDDIR)/$(TARGET).hex: $(BUILDDIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

size: $(BUILDDIR)/$(TARGET).elf
	$(SIZE) $<

clean:
	rm -rf $(BUILDDIR)

-include $(DEPS)
