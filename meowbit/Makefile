# Arduboy emulator firmware for the Meowbit.
#
#   make                       build the firmware (the ROM slot stays empty)
#   make ROM=game.hex          build, then put the game into the .bin
#   make template              copy the .bin to ../web/arduboy-template.bin
#   make flash                 write the .bin with a debug probe
#
# A .bin is written to the board as a mass storage copy (FAT12), or with
#   pyocd flash -t stm32f401re build/arduboy-meowbit.bin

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

all: $(TARGET).bin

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

FORCE:

# The template always comes from the .elf, so a game patched into the .bin
# never ends up in web/.
template: $(TARGET).elf
	mkdir -p ../web
	$(CROSS)objcopy -O binary $(TARGET).elf ../web/arduboy-template.bin
	@ls -l ../web/arduboy-template.bin

flash: $(TARGET).bin
	pyocd flash -t stm32f401re $(TARGET).bin

clean:
	rm -rf $(BUILD)
