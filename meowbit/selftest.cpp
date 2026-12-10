// Self test for the Meowbit board.
//   Step 1: blink the LEDs (PC8, PC9, PB4, PB5). If they blink, the app runs.
//   Step 2: fill the screen red, green, blue. If nothing shows, the panel is
//           the problem and not the app.
// It runs at 16 MHz from the internal clock, so no PLL is used here.
#include <stdint.h>

namespace {

volatile uint32_t& reg(uint32_t addr) { return *(volatile uint32_t*)addr; }

const uint32_t RCC = 0x40023800;
const uint32_t GPIOA = 0x40020000;
const uint32_t GPIOB = 0x40020400;
const uint32_t GPIOC = 0x40020800;
const uint32_t SPI2 = 0x40003800;

const int PIN_TFT_CS = 12;   // PB12
const int PIN_TFT_DC = 8;    // PA8
const int PIN_TFT_RST = 10;  // PB10
const int PIN_TFT_BL = 3;    // PB3

const int LED_PINS_B[] = {4, 5};     // PB4, PB5
const int LED_PINS_C[] = {8, 9};     // PC8, PC9

void spin(uint32_t count) {
  volatile uint32_t c = count;
  while (c--) {
    __asm__ volatile ("nop");
  }
}

void pinMode(uint32_t port, int pin, uint32_t mode) {
  reg(port) = (reg(port) & ~(3u << (pin * 2))) | (mode << (pin * 2));
}

void pinHigh(uint32_t port, int pin) { reg(port + 0x18) = 1u << pin; }
void pinLow(uint32_t port, int pin) { reg(port + 0x18) = 1u << (pin + 16); }

void spiByte(uint8_t value) {
  while (!(reg(SPI2 + 0x08) & (1u << 1))) {
  }
  *(volatile uint8_t*)&reg(SPI2 + 0x0C) = value;
  while (!(reg(SPI2 + 0x08) & (1u << 0))) {
  }
  (void)*(volatile uint8_t*)&reg(SPI2 + 0x0C);
}

// One command plus its parameters with CS low, like the bootloader.
void cmd(uint8_t value, uint8_t a = 0, uint8_t b = 0, uint8_t c = 0,
         uint8_t d = 0, int n = 0) {
  pinLow(GPIOB, PIN_TFT_CS);
  pinLow(GPIOA, PIN_TFT_DC);
  spiByte(value);
  pinHigh(GPIOA, PIN_TFT_DC);
  uint8_t params[4] = {a, b, c, d};
  for (int i = 0; i < n; i++) spiByte(params[i]);
  pinHigh(GPIOB, PIN_TFT_CS);
}

void fill(uint16_t colour) {
  // CASET = y range (0..127), RASET = x range (0..159) with MADCTL 0x80.
  cmd(0x2A, 0, 0, 0, 127, 4);
  cmd(0x2B, 0, 0, 0, 159, 4);
  cmd(0x2C);
  pinLow(GPIOB, PIN_TFT_CS);
  pinHigh(GPIOA, PIN_TFT_DC);
  for (int i = 0; i < 160 * 128; i++) {
    spiByte((uint8_t)(colour >> 8));
    spiByte((uint8_t)colour);
  }
  pinHigh(GPIOB, PIN_TFT_CS);
}

}  // namespace

int main() {
  reg(RCC + 0x30) |= (1u << 0) | (1u << 1) | (1u << 2);  // GPIOA, B, C

  // Step 1: blink every LED pin. Ten blinks mean the app runs.
  for (int i = 0; i < 2; i++) pinMode(GPIOB, LED_PINS_B[i], 1);
  for (int i = 0; i < 2; i++) pinMode(GPIOC, LED_PINS_C[i], 1);
  pinMode(GPIOB, PIN_TFT_BL, 1);
  for (int n = 0; n < 10; n++) {
    for (int i = 0; i < 2; i++) pinHigh(GPIOB, LED_PINS_B[i]);
    for (int i = 0; i < 2; i++) pinHigh(GPIOC, LED_PINS_C[i]);
    pinHigh(GPIOB, PIN_TFT_BL);
    spin(1200000);
    for (int i = 0; i < 2; i++) pinLow(GPIOB, LED_PINS_B[i]);
    for (int i = 0; i < 2; i++) pinLow(GPIOC, LED_PINS_C[i]);
    pinLow(GPIOB, PIN_TFT_BL);
    spin(1200000);
  }
  pinHigh(GPIOB, PIN_TFT_BL);

  // Step 2: start the panel.
  pinMode(GPIOB, 13, 2);
  pinMode(GPIOB, 15, 2);
  reg(GPIOB + 0x24) = (reg(GPIOB + 0x24) & ~(0xFu << 20)) | (5u << 20);  // PB13 AF5
  reg(GPIOB + 0x24) = (reg(GPIOB + 0x24) & ~(0xFu << 28)) | (5u << 28);  // PB15 AF5
  pinMode(GPIOB, PIN_TFT_CS, 1);
  pinMode(GPIOB, PIN_TFT_RST, 1);
  pinMode(GPIOA, PIN_TFT_DC, 1);
  pinHigh(GPIOB, PIN_TFT_CS);
  pinHigh(GPIOA, PIN_TFT_DC);

  reg(RCC + 0x40) |= 1u << 14;  // SPI2 clock
  // Mode 3 (CPOL=1, CPHA=1), like the bootloader.
  reg(SPI2 + 0x00) = (1u << 2) | (1u << 8) | (1u << 9) | (1u << 3) | (1u << 1) | (1u << 0);
  reg(SPI2 + 0x00) |= 1u << 6;  // SPI on

  pinLow(GPIOB, PIN_TFT_RST);
  spin(200000);
  pinHigh(GPIOB, PIN_TFT_RST);
  spin(200000);

  cmd(0x01);  // reset
  spin(1000000);
  cmd(0x11);  // sleep out
  spin(1000000);
  cmd(0x3A, 0x05, 0, 0, 0, 1);  // 16 bits per pixel
  cmd(0x36, 0x80, 0, 0, 0, 1);  // MADCTL, as in the bootloader
  cmd(0x29);  // display on

  // Step 3: red, green, blue.
  for (;;) {
    fill(0xF800);
    spin(3000000);
    fill(0x07E0);
    spin(3000000);
    fill(0x001F);
    spin(3000000);
  }
}
