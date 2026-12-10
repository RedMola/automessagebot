# Arduboy emulator firmware for the Meowbit.
#
#   make ROM=../roms/demo.hex          build/build/arduboy-meowbit.elf + .bin
#   make ROM=game.hex flash            build, then copy the .bin to the board
#
# A .bin is written to the board as a mass storage copy (FAT12). Use
#   pyocd flash -t stm32f401re build/arduboy-meowbit.bin
# if you prefer a debug probe.

CROSS ?= arm-none-eabi-
ROM ?= ../roms/demo.hex
BUILD := build
TARGET := $(BUILD)/arduboy-meowbit

CORE := ../src/machine.cpp
SOURCES := main.cpp startup.c $(CORE)
OBJECTS := $(BUILD)/main.o $(BUILD)/startup.o $(BUILD)/machine.o

CXXFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 -std=c++11 \
            -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti \
            -Wall -Wextra -I$(BUILD) -I../src
CFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 \
          -ffunction-sections -fdata-sections -Wall -Wextra
LDFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -nostdlib \
           -T linker.ld -Wl,--gc-sections -Wl,-Map=$(BUILD)/firmware.map -lgcc

.PHONY: all flash clean FORCE

all: $(TARGET).bin

$(BUILD):
	mkdir -p $(BUILD)

# FORCE: a different ROM path does not change any timestamp, so the header is
# always regenerated. Without it the previous game stays in the build.
$(BUILD)/rom_data.h: $(ROM) ../tools/embed_rom.py FORCE | $(BUILD)
	python3 ../tools/embed_rom.py $(ROM) $@ arduboy_rom

FORCE:

$(BUILD)/main.o: main.cpp $(BUILD)/rom_data.h | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/machine.o: ../src/machine.cpp | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/startup.o: startup.c | $(BUILD)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJECTS) linker.ld
	$(CROSS)gcc $(LDFLAGS) $(OBJECTS) -o $@

$(TARGET).bin: $(TARGET).elf
	$(CROSS)objcopy -O binary $< $@
	@ls -l $@

flash: $(TARGET).bin
	pyocd flash -t stm32f401re $(TARGET).bin

clean:
	rm -rf $(BUILD)
