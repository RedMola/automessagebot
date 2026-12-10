// Demo game for the emulator. Build it with roms/build.sh.
// It uses the real Arduboy2 library, so it also tests the emulator against
// unmodified Arduboy code.
#include <Arduboy2.h>

Arduboy2 arduboy;

uint8_t boxX = 52;
uint8_t boxY = 28;
uint8_t frames = 0;

void setup() {
  arduboy.begin();
  arduboy.setFrameRate(60);
  arduboy.clear();
  arduboy.display();
}

void loop() {
  if (!arduboy.nextFrame()) return;
  arduboy.pollButtons();
  frames++;

  if (arduboy.pressed(LEFT_BUTTON) && boxX > 0) boxX--;
  if (arduboy.pressed(RIGHT_BUTTON) && boxX < 128 - 24) boxX++;
  if (arduboy.pressed(UP_BUTTON) && boxY > 10) boxY--;
  if (arduboy.pressed(DOWN_BUTTON) && boxY < 64 - 17) boxY++;

  arduboy.clear();
  arduboy.setCursor(12, 2);
  arduboy.print(F("ARDUBOY"));
  arduboy.setCursor(12, 11);
  arduboy.print(F("ON MEOWBIT"));

  arduboy.drawRect(boxX, boxY, 24, 16, WHITE);
  arduboy.fillRect((int16_t)(boxX + 7), (int16_t)(boxY + 5), 10, 6,
                   arduboy.pressed(A_BUTTON) ? WHITE : BLACK);
  arduboy.drawPixel(4 + (frames / 4) % 120, 60, WHITE);
  if (arduboy.pressed(B_BUTTON)) arduboy.drawLine(0, 0, 127, 63, WHITE);

  arduboy.display();
}
