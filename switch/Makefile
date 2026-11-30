# Switch toolchain, Horizon guest-memory and graphics capability probe.
# The guest-memory module is shared with the eventual game runtime.

ifeq ($(strip $(DEVKITPRO)),)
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
