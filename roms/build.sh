#!/bin/sh
# Build the Arduboy demo ROM into roms/demo.hex.
#
# Needs avr-gcc (Arduino AVR toolchain works), the Arduino AVR core and the
# Arduboy2 library:
#   ARDUINO_CORE=~/Arduino/hardware/arduino/avr \
#   ARDUBOY2=~/Arduino/libraries/Arduboy2 ./roms/build.sh
set -e

: "${ARDUINO_CORE:?set ARDUINO_CORE to the ArduinoCore-avr folder}"
: "${ARDUBOY2:?set ARDUBOY2 to the Arduboy2 folder}"
CXX=${CXX:-avr-g++}
CC=${CC:-avr-gcc}
OUT=$(dirname "$0")

FLAGS="-mmcu=atmega32u4 -DF_CPU=16000000L -DARDUINO=10819 -DARDUINO_AVR_LEONARDO \
-DARDUINO_ARCH_AVR -Os -ffunction-sections -fdata-sections -fno-exceptions \
-fno-threadsafe-statics -fno-rtti -Wall \
-I$ARDUINO_CORE/cores/arduino -I$ARDUINO_CORE/variants/leonardo \
-I$ARDUINO_CORE/libraries/EEPROM/src -I$ARDUINO_CORE/libraries/SPI/src -I$ARDUBOY2/src"

BUILD=$(mktemp -d)
trap 'rm -rf "$BUILD"' EXIT

$CC $FLAGS -x c -c "$ARDUINO_CORE/cores/arduino/wiring.c" -o "$BUILD/wiring.o"
$CC $FLAGS -x c -c "$ARDUINO_CORE/cores/arduino/wiring_digital.c" -o "$BUILD/wiring_digital.o"
$CC $FLAGS -x c -c "$ARDUINO_CORE/cores/arduino/hooks.c" -o "$BUILD/hooks.o"

$CXX $FLAGS -c "$ARDUINO_CORE/cores/arduino/Print.cpp" -o "$BUILD/Print.o"
$CXX $FLAGS -c "$ARDUINO_CORE/libraries/SPI/src/SPI.cpp" -o "$BUILD/SPI.o"
$CXX $FLAGS -c "$OUT/demo/avr_main.cpp" -o "$BUILD/main.o"
$CXX $FLAGS -c "$OUT/demo/demo.cpp" -o "$BUILD/demo.o"
for src in "$ARDUBOY2"/src/Arduboy2*.cpp; do
  $CXX $FLAGS -c "$src" -o "$BUILD/$(basename "$src" .cpp).o"
done

$CXX $FLAGS -Wl,--gc-sections -o "$BUILD/demo.elf" "$BUILD"/*.o -lm
avr-objcopy -O ihex -R .eeprom "$BUILD/demo.elf" "$OUT/demo.hex"
avr-size "$BUILD/demo.elf"
echo "wrote $OUT/demo.hex"
