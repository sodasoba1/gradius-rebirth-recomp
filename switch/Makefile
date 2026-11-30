# Initial Switch toolchain / graphics capability probe.
# This is deliberately separate from the desktop CMake target until the
# Horizon platform layer and guest-memory model have been ported.

ifneq ($(strip $(DEVKITPRO)),)
include $(DEVKITPRO)/libnx/switch_rules
else
$(error DEVKITPRO is not set; use a devkitPro Switch environment)
endif

TARGET      := gradius-switch-probe
BUILD       := build
SOURCES     := source
DATA        :=
INCLUDES    :=
ARCH        := -march=armv8-a -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS      := -O2 -g -Wall -Wextra -ffunction-sections -fdata-sections $(ARCH) -D__SWITCH__
CXXFLAGS    := $(CFLAGS) -std=gnu++17 -fno-rtti -fno-exceptions
ASFLAGS     := $(ARCH)
LDFLAGS     :=
LIBS        := -lEGL -lGL

.PHONY: all clean
all: $(TARGET).nro

include $(DEVKITPRO)/libnx/switch_rules
