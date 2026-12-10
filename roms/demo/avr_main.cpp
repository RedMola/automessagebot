// Minimal Arduino main() without the USB stack, so the demo links against
// the Arduino AVR core only for timing, GPIO and Print.
#include <Arduino.h>

extern void setup();
extern void loop();

int main() {
  init();
  setup();
  for (;;) loop();
  return 0;
}
