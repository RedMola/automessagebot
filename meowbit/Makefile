# Arduboy emulator firmware for the Meowbit.
#
#   make                       build the firmware (the ROM slot stays empty)
#   make ROM=game.hex          build, then put the game into the firmware
#   make template              copy the firmware to ../web/arduboy-template.bin
#   make flash                 write the firmware with a debug probe
#
# Copy the .uf2 to the drive that appears when the Meowbit is in bootloader
# mode. A debug probe can flash the .elf with pyocd.

CROSS ?= arm-none-eabi-
ROM ?=
BUILD := build
TARGET := $(BUILD)/arduboy-meowbit

CORE := ../src/machine.cpp
SOURCES := main.cpp startup.c $(CORE)
OBJECTS := $(BUILD)/main.o $(BUILD)/startup.o $(BUILD)/machine.o

CXXFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 -std=c++11 \
            -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti \
            -Wall -Wextra -I. -I../src
CFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 \
          -ffunction-sections -fdata-sections -Wall -Wextra
LDFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -nostdlib \
           -T linker.ld -Wl,--gc-sections -Wl,-Map=$(BUILD)/firmware.map -lgcc

.PHONY: all flash template clean

all: $(TARGET).uf2

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/main.o: main.cpp rom_slot.h | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/machine.o: $(CORE) ../src/machine.h | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/startup.o: startup.c | $(BUILD)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJECTS) linker.ld
	$(CROSS)gcc $(LDFLAGS) $(OBJECTS) -o $@

ifeq ($(ROM),)
$(TARGET).bin: $(TARGET).elf
	$(CROSS)objcopy -O binary $< $@
	@ls -l $@
else
# The ROM path does not change any timestamp, so always rebuild and patch.
$(TARGET).bin: $(TARGET).elf $(ROM) ../tools/patch_rom.py FORCE
	$(CROSS)objcopy -O binary $< $@
	python3 ../tools/patch_rom.py $(ROM) $@
	@ls -l $@
endif

# The Meowbit bootloader only flashes .uf2 files copied to its drive.
$(TARGET).uf2: $(TARGET).bin ../tools/bin2uf2.py
	python3 ../tools/bin2uf2.py $(TARGET).bin $@
	@ls -l $@

FORCE:

# The template always comes from the .elf, so a game patched into the .bin
# never ends up in web/.
template: $(TARGET).elf
	mkdir -p ../web
	$(CROSS)objcopy -O binary $(TARGET).elf ../web/arduboy-template.bin
	@ls -l ../web/arduboy-template.bin

flash: $(TARGET).elf
	pyocd flash -t stm32f401re $(TARGET).elf

clean:
	rm -rf $(BUILD)
