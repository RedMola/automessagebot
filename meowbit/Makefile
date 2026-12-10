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
# Where the app starts. It depends on the bootloader: 0x08010000 for
# bootloader v2.8.2 and newer, 0x08004000 for older ones.
APP_BASE ?= 0x08010000
BUILD := build
TARGET := $(BUILD)/arduboy-meowbit

CORE := ../src/machine.cpp
SOURCES := main.cpp startup.c $(CORE)
OBJECTS := $(BUILD)/main.o $(BUILD)/startup.o $(BUILD)/machine.o

CXXFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 -std=c++11 \
            -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti \
            -Wall -Wextra -I. -I../src
CFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -O2 \
          -ffunction-sections -fdata-sections -Wall -Wextra -fno-builtin
LDSCRIPT := $(BUILD)/linker.ld
LDFLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -nostdlib \
           -T $(LDSCRIPT) -Wl,--gc-sections -Wl,-Map=$(BUILD)/firmware.map -lgcc

.PHONY: all flash template selftest probe clean

all: $(TARGET).uf2

$(BUILD):
	mkdir -p $(BUILD)

$(LDSCRIPT): linker.ld | $(BUILD)
	sed 's/0x08010000/$(APP_BASE)/' $< > $@

$(BUILD)/main.o: main.cpp rom_slot.h | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/machine.o: $(CORE) ../src/machine.h | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c $< -o $@

$(BUILD)/startup.o: startup.c | $(BUILD)
	$(CROSS)gcc $(CFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJECTS) $(LDSCRIPT)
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
	python3 ../tools/bin2uf2.py $(TARGET).bin $@ $(APP_BASE)
	@ls -l $@

# Board self test: blinks the backlight, then cycles red, green, blue.
$(BUILD)/selftest.elf: selftest.cpp startup.c $(BUILD)/startup.o $(LDSCRIPT) | $(BUILD)
	$(CROSS)g++ $(CXXFLAGS) -c selftest.cpp -o $(BUILD)/selftest.o
	$(CROSS)gcc $(LDFLAGS) $(BUILD)/selftest.o $(BUILD)/startup.o -o $@

selftest: $(BUILD)/selftest.elf ../tools/bin2uf2.py
	$(CROSS)objcopy -O binary $(BUILD)/selftest.elf $(BUILD)/selftest.bin
	python3 ../tools/bin2uf2.py $(BUILD)/selftest.bin $(BUILD)/selftest.uf2 $(APP_BASE)
	@ls -l $(BUILD)/selftest.uf2

# One file with the self test at three app addresses. The bootloader jumps to
# its own app address, so the matching copy is the one that runs. Blocks below
# the bootloader's app address are refused by the bootloader itself.
BASES := 0x08004000 0x08008000 0x08010000
probe: $(BUILD)/startup.o ../tools/bin2uf2.py
	@for b in $(BASES); do \
	  sed 's/0x08010000/'$$b'/' linker.ld > $(BUILD)/linker-$$b.ld; \
	  $(CROSS)g++ $(CXXFLAGS) -c selftest.cpp -o $(BUILD)/st-$$b.o; \
	  $(CROSS)gcc -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -nostdlib \
	    -T $(BUILD)/linker-$$b.ld -Wl,--gc-sections \
	    $(BUILD)/st-$$b.o $(BUILD)/startup.o -lgcc -o $(BUILD)/st-$$b.elf; \
	  $(CROSS)objcopy -O binary $(BUILD)/st-$$b.elf $(BUILD)/st-$$b.bin; \
	done
	python3 ../tools/bin2uf2.py --multi $(BUILD)/probe.uf2 --no-family \
	  $(BUILD)/st-0x08004000.bin@0x08004000 \
	  $(BUILD)/st-0x08008000.bin@0x08008000 \
	  $(BUILD)/st-0x08010000.bin@0x08010000
	@ls -l $(BUILD)/probe.uf2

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
