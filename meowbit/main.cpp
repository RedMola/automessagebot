// Arduboy emulator firmware for the Meowbit (STM32F401RE + ST7735 160x128).
//
// The game ROM sits in the firmware's own flash (see rom_slot.h), so no SD card
// is needed. The 128x64 Arduboy picture is shown centred on the panel and the
// game's speaker pin drives the Meowbit buzzer.
#include <stdint.h>
#include <string.h>

#include "../src/machine.h"
#include "rom_slot.h"

// A game is not part of the source tree. tools/patch_rom.py and the page in
// web/ write one into this slot after the build.
__attribute__((section(".rom"), used))
const RomSlot gRomSlot = {{'A', 'R', 'D', 'U', 'B', 'O', 'Y', '1'}, 0, {}};

namespace {

// ---------------------------------------------------------------------------
// Registers
// ---------------------------------------------------------------------------

struct Reg {
  volatile uint32_t MODER, OTYPER, OSPEEDR, PUPDR, IDR, ODR, BSRR, LCKR, AFR[2];
};

volatile uint32_t& reg(uint32_t addr) { return *(volatile uint32_t*)addr; }

const uint32_t RCC_BASE = 0x40023800;
const uint32_t GPIOA_BASE = 0x40020000;
const uint32_t GPIOB_BASE = 0x40020400;
const uint32_t GPIOC_BASE = 0x40020800;
const uint32_t SPI2_BASE = 0x40003800;

Reg& GPIOA = *(Reg*)GPIOA_BASE;
Reg& GPIOB = *(Reg*)GPIOB_BASE;
Reg& GPIOC = *(Reg*)GPIOC_BASE;

const uint32_t FLASH_ACR = 0x40023C00;
const uint32_t RCC_CR = RCC_BASE + 0x00;
const uint32_t RCC_PLLCFGR = RCC_BASE + 0x04;
const uint32_t RCC_CFGR = RCC_BASE + 0x08;
const uint32_t RCC_AHB1ENR = RCC_BASE + 0x30;
const uint32_t RCC_APB1ENR = RCC_BASE + 0x40;

const uint32_t TIM4_BASE = 0x40000800;
const uint32_t TIM4_CR1 = TIM4_BASE + 0x00;
const uint32_t TIM4_CCMR2 = TIM4_BASE + 0x1C;
const uint32_t TIM4_CCER = TIM4_BASE + 0x20;
const uint32_t TIM4_PSC = TIM4_BASE + 0x28;
const uint32_t TIM4_ARR = TIM4_BASE + 0x2C;
const uint32_t TIM4_CCR3 = TIM4_BASE + 0x3C;

const uint32_t SPI_CR1 = SPI2_BASE + 0x00;
const uint32_t SPI_SR = SPI2_BASE + 0x08;
const uint32_t SPI_DR = SPI2_BASE + 0x0C;

// Pins (Meowbit v1.2 schematic).
const int PIN_TFT_CS = 12;   // PB12
const int PIN_TFT_DC = 8;    // PA8
const int PIN_TFT_RST = 10;  // PB10
const int PIN_TFT_BL = 3;    // PB3
const int PIN_BUZZER = 8;    // PB8, TIM4 channel 3 (passive buzzer)

const int BTN_A = 9;      // PB9
const int BTN_RIGHT = 2;  // PB2
const int BTN_B = 3;      // PC3
const int BTN_UP = 6;     // PA6
const int BTN_DOWN = 5;   // PA5
const int BTN_LEFT = 7;   // PA7
const int BTN_MENU = 15;  // PC15

// 0x80 matches the Meowbit bootloader's own panel setup (see screen.c in
// the uf2 bootloader). With this value the column address range is the
// 128 side of the panel and the row address range is the 160 side, so a
// window's x range goes to RASET and its y range to CASET.
const uint8_t kMadctl = 0x80;

const int kOffsetX = (160 - abe::Machine::kScreenW) / 2;
const int kOffsetY = (128 - abe::Machine::kScreenH) / 2;

// 84 MHz / 60 fps.
const uint32_t kFrameBudget = 1400000;

// ---------------------------------------------------------------------------
// Cycle counter (DWT), used for frame timing
// ---------------------------------------------------------------------------

const uint32_t DEMCR = 0xE000EDFC;
const uint32_t DWT_CTRL = 0xE0001000;
const uint32_t DWT_CYCCNT = 0xE0001004;

void cycleCounterInit() {
  reg(DEMCR) |= 1u << 24;
  reg(DWT_CYCCNT) = 0;
  reg(DWT_CTRL) |= 1u;
}

uint32_t nowCycles() { return reg(DWT_CYCCNT); }

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

void delay(volatile uint32_t count) {
  while (count--) {
  }
}

void setMode(Reg& port, int pin, uint32_t mode) {
  port.MODER = (port.MODER & ~(3u << (pin * 2))) | (mode << (pin * 2));
}

void setAltFunc(Reg& port, int pin, uint32_t af) {
  const int shift = (pin & 7) * 4;
  port.AFR[pin >> 3] = (port.AFR[pin >> 3] & ~(0xFu << shift)) | (af << shift);
}

void setPullUp(Reg& port, int pin) {
  port.PUPDR = (port.PUPDR & ~(3u << (pin * 2))) | (1u << (pin * 2));
}

void pinHigh(Reg& port, int pin) { port.BSRR = 1u << pin; }
void pinLow(Reg& port, int pin) { port.BSRR = 1u << (pin + 16); }

// ---------------------------------------------------------------------------
// Clocks: HSI 16 MHz -> PLL -> 84 MHz system clock, 42 MHz APB1
// ---------------------------------------------------------------------------

void clockInit() {
  reg(RCC_CR) |= 1u << 16;  // HSE off, HSI on
  reg(RCC_CR) |= 1u;        // HSI on
  while (!(reg(RCC_CR) & (1u << 1))) {
  }
  // 2 wait states plus the caches, needed above 60 MHz.
  reg(FLASH_ACR) = 2u | (1u << 8) | (1u << 9) | (1u << 10);
  // PLL from HSI: PLLM = 16, PLLN = 336, PLLP = 4 (84 MHz), PLLQ = 7.
  reg(RCC_PLLCFGR) = 16u | (336u << 6) | (1u << 16) | (7u << 24);
  reg(RCC_CR) |= 1u << 24;  // PLL on
  while (!(reg(RCC_CR) & (1u << 25))) {
  }
  // AHB /1, APB1 /2, APB2 /1, PLL as source.
  reg(RCC_CFGR) = (4u << 8) | (2u << 0);
  while (((reg(RCC_CFGR) >> 2) & 3u) != 2u) {
  }
}

// ---------------------------------------------------------------------------
// SPI2 and the ST7735 panel
// ---------------------------------------------------------------------------

void spiInit() {
  GPIOB.MODER = (GPIOB.MODER & ~((3u << (13 * 2)) | (3u << (15 * 2)))) |
                (2u << (13 * 2)) | (2u << (15 * 2));
  setAltFunc(GPIOB, 13, 5);
  setAltFunc(GPIOB, 15, 5);

  setMode(GPIOB, PIN_TFT_CS, 1);
  setMode(GPIOB, PIN_TFT_RST, 1);
  setMode(GPIOB, PIN_TFT_BL, 1);
  setMode(GPIOA, PIN_TFT_DC, 1);
  pinHigh(GPIOB, PIN_TFT_CS);
  pinHigh(GPIOA, PIN_TFT_DC);

  reg(RCC_APB1ENR) |= 1u << 14;  // SPI2

  // Master, software slave select, mode 3, 8 bit, clock = APB1 / 4.
  // Mode 3 matches the bootloader's panel setup (CPOL=1, CPHA=1).
  reg(SPI_CR1) = (1u << 2) | (1u << 8) | (1u << 9) | (1u << 3) | (1u << 1) | (1u << 0);
  reg(SPI_CR1) |= 1u << 6;
}

void spiWait() {
  while (!(reg(SPI_SR) & (1u << 1))) {
  }
}

void spiSend(uint8_t value) {
  spiWait();
  *(volatile uint8_t*)&reg(SPI_DR) = value;
  while (!(reg(SPI_SR) & (1u << 0))) {
  }
  (void)*(volatile uint8_t*)&reg(SPI_DR);
}

// One command followed by its parameters, the way the bootloader's
// sendCmd does it. CS stays low for the whole command and its parameters.
void tftCommand(uint8_t cmd, const uint8_t* params = nullptr, int count = 0) {
  pinLow(GPIOB, PIN_TFT_CS);
  pinLow(GPIOA, PIN_TFT_DC);
  spiSend(cmd);
  pinHigh(GPIOA, PIN_TFT_DC);
  for (int i = 0; i < count; i++) spiSend(params[i]);
  pinHigh(GPIOB, PIN_TFT_CS);
}

void tftData(uint8_t value) { spiSend(value); }

// RAM write data stays selected (CS low, DC high) for one window.
void tftDataBegin() {
  pinLow(GPIOB, PIN_TFT_CS);
  pinHigh(GPIOA, PIN_TFT_DC);
}

void tftDataEnd() { pinHigh(GPIOB, PIN_TFT_CS); }

void tftInit() {
  pinLow(GPIOB, PIN_TFT_RST);
  delay(200000);
  pinHigh(GPIOB, PIN_TFT_RST);
  delay(200000);

  tftCommand(0x01);  // software reset
  delay(1000000);
  tftCommand(0x11);  // sleep out
  delay(1000000);

  { const uint8_t p[] = {0x01, 0x2C, 0x2D}; tftCommand(0xB1, p, 3); }
  { const uint8_t p[] = {0x03}; tftCommand(0xB4, p, 1); }
  { const uint8_t p[] = {0xA2, 0x02, 0x84}; tftCommand(0xC0, p, 3); }
  { const uint8_t p[] = {0xC5}; tftCommand(0xC1, p, 1); }
  { const uint8_t p[] = {0x0A, 0x00}; tftCommand(0xC2, p, 2); }
  { const uint8_t p[] = {0x8A, 0x2A}; tftCommand(0xC3, p, 2); }
  { const uint8_t p[] = {0x8C, 0x8A}; tftCommand(0xC4, p, 2); }
  { const uint8_t p[] = {0x0E}; tftCommand(0xC5, p, 1); }

  tftCommand(0x20);  // no inversion
  { const uint8_t p[] = {kMadctl}; tftCommand(0x36, p, 1); }
  { const uint8_t p[] = {0x05}; tftCommand(0x3A, p, 1); }

  const uint8_t gammaP[] = {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29,
                            0x2D, 0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10};
  tftCommand(0xE0, gammaP, 16);
  const uint8_t gammaN[] = {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C, 0x29,
                            0x2D, 0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10};
  tftCommand(0xE1, gammaN, 16);

  tftCommand(0x29);  // display on
  pinHigh(GPIOB, PIN_TFT_BL);
}

void tftWindow(int x, int y, int w, int h) {
  // With MADCTL 0x80, as in the bootloader's setAddrWindow, CASET carries
  // the y range (0..127 side) and RASET carries the x range (0..159 side).
  // After CASET + RASET the write pointer is at the window origin, and
  // pixels advance along y first, then x. So RAMWR data must be sent
  // with y fastest.
  const uint8_t caset[] = {0, (uint8_t)y, 0, (uint8_t)(y + h - 1)};
  const uint8_t rset[] = {0, (uint8_t)x, 0, (uint8_t)(x + w - 1)};
  tftCommand(0x2A, caset, 4);  // CASET: columns = window y range
  tftCommand(0x2B, rset, 4);   // RASET: rows = window x range
  tftCommand(0x2C);            // RAMWR
}

// ---------------------------------------------------------------------------
// Buzzer: TIM4 channel 3 on PB8, PWM mode 1. A 1 MHz counter makes the tone
// period easy to set.
// ---------------------------------------------------------------------------

void buzzerInit() {
  setAltFunc(GPIOB, PIN_BUZZER, 2);  // TIM4_CH3
  setMode(GPIOB, PIN_BUZZER, 2);
  reg(RCC_APB1ENR) |= 1u << 2;  // TIM4
  reg(TIM4_PSC) = 84 - 1;       // 84 MHz / 84 = 1 MHz
  reg(TIM4_ARR) = 1000 - 1;
  reg(TIM4_CCR3) = 0;                        // silent
  reg(TIM4_CCMR2) = (6u << 4) | (1u << 3);   // PWM mode 1, preload
  reg(TIM4_CCER) = 1u << 8;                  // channel 3 output on
  reg(TIM4_CR1) = 1u;                        // counter on
}

void buzzerTone(uint32_t freq) {
  if (freq < 50 || freq > 6000) {
    reg(TIM4_CCR3) = 0;  // duty 0 = silent
    return;
  }
  uint32_t period = 1000000u / freq;
  if (period < 8) period = 8;
  reg(TIM4_ARR) = period - 1;
  reg(TIM4_CCR3) = period / 2;
}

// The core only reports the time between the last two edges of the game's
// speaker pin. A tone that is still toggling is played at that rate. The
// emulator is slower than real time, so a note lasts longer than on hardware.
void updateBuzzer(const abe::Machine& machine) {
  const uint32_t half = machine.speakerInterval();
  const uint64_t age = machine.cycles() - machine.lastSpeakerEdge();
  if (half < 10 || half > 160000 || age > 4ull * half) {
    buzzerTone(0);
    return;
  }
  buzzerTone(8000000u / half);  // 16 MHz / (2 * half period)
}

// ---------------------------------------------------------------------------
// Buttons
// ---------------------------------------------------------------------------

uint8_t readButtons() {
  const uint32_t a = GPIOA.IDR, b = GPIOB.IDR, c = GPIOC.IDR;
  uint8_t mask = 0;
  if (!((a >> BTN_UP) & 1)) mask |= abe::BTN_UP;
  if (!((a >> BTN_DOWN) & 1)) mask |= abe::BTN_DOWN;
  if (!((a >> BTN_LEFT) & 1)) mask |= abe::BTN_LEFT;
  if (!((b >> BTN_RIGHT) & 1)) mask |= abe::BTN_RIGHT;
  if (!((b >> BTN_A) & 1)) mask |= abe::BTN_A;
  if (!((c >> BTN_B) & 1)) mask |= abe::BTN_B;
  return mask;
}

bool menuPressed() { return !((GPIOC.IDR >> BTN_MENU) & 1); }

// ---------------------------------------------------------------------------
// Frame output
// ---------------------------------------------------------------------------

uint8_t gPages[abe::Machine::kPageBytes];
uint8_t gLastPages[abe::Machine::kPageBytes];
bool gLastValid = false;

void sendColour(uint16_t colour) {
  spiSend((uint8_t)(colour >> 8));
  spiSend((uint8_t)colour);
}

void fillRect(int x, int y, int w, int h, uint16_t colour) {
  tftWindow(x, y, w, h);
  tftDataBegin();
  for (int i = 0; i < w * h; i++) sendColour(colour);
  tftDataEnd();
}

// Push only the 8 pixel bands that changed since the last frame.
void drawFrame(const abe::Machine& machine) {
  machine.renderPages(gPages);
  for (int page = 0; page < 8; page++) {
    const uint8_t* row = gPages + page * abe::Machine::kScreenW;
    uint8_t* lastRow = gLastPages + page * abe::Machine::kScreenW;
    if (gLastValid && memcmp(row, lastRow, abe::Machine::kScreenW) == 0) continue;
    tftWindow(kOffsetX, kOffsetY + page * 8, abe::Machine::kScreenW, 8);
    tftDataBegin();
    for (int x = 0; x < abe::Machine::kScreenW; x++) {
      for (int bit = 0; bit < 8; bit++) {
        sendColour(((row[x] >> bit) & 1) ? 0xFFFF : 0x0000);
      }
    }
    tftDataEnd();
    memcpy(lastRow, row, abe::Machine::kScreenW);
  }
  gLastValid = true;
}

// Shown for a moment at power on. It tells you if the panel is rotated or
// mirrored: red top left, green top right, blue bottom left, white bottom
// right, yellow bar on top and cyan bar on the left.
void drawOrientationTest() {
  fillRect(0, 0, 160, 128, 0x0000);
  fillRect(0, 0, 160, 4, 0xFFE0);
  fillRect(0, 0, 4, 128, 0x07FF);
  fillRect(0, 0, 32, 24, 0xF800);
  fillRect(128, 0, 32, 24, 0x07E0);
  fillRect(0, 104, 32, 24, 0x001F);
  fillRect(128, 104, 32, 24, 0xFFFF);
}

void waitCycles(uint32_t cycles) {
  const uint32_t start = nowCycles();
  while (nowCycles() - start < cycles) {
  }
}

}  // namespace

int main() {
  clockInit();

  reg(RCC_AHB1ENR) |= (1u << 0) | (1u << 1) | (1u << 2);  // GPIOA, B, C
  delay(1000);

  setMode(GPIOA, BTN_UP, 0);
  setMode(GPIOA, BTN_DOWN, 0);
  setMode(GPIOA, BTN_LEFT, 0);
  setPullUp(GPIOA, BTN_UP);
  setPullUp(GPIOA, BTN_DOWN);
  setPullUp(GPIOA, BTN_LEFT);

  setMode(GPIOB, BTN_A, 0);
  setMode(GPIOB, BTN_RIGHT, 0);
  setPullUp(GPIOB, BTN_A);
  setPullUp(GPIOB, BTN_RIGHT);

  setMode(GPIOC, BTN_B, 0);
  setMode(GPIOC, BTN_MENU, 0);
  setPullUp(GPIOC, BTN_B);
  setPullUp(GPIOC, BTN_MENU);

  spiInit();
  tftInit();
  buzzerInit();
  cycleCounterInit();

  // Read through a volatile pointer: the slot is all zeros here, and the
  // compiler would otherwise remove the whole emulator as dead code.
  const uint32_t romSize = *(const volatile uint32_t*)&gRomSlot.size;
  const bool hasGame = romSize > 0 && romSize <= (uint32_t)kRomMaxBytes;

  drawOrientationTest();
  waitCycles(84u * 1000 * 1200 / 1000);  // about 1.2 s
  if (!hasGame) {
    // No game in the slot: keep the colour pattern so the panel is not blank.
    for (;;) waitCycles(kFrameBudget);
  }
  fillRect(0, 0, 160, 128, 0x0000);

  static abe::Machine machine;
  machine.setFlash(gRomSlot.data, romSize);
  machine.reset();

  const uint32_t kCyclesPerFrame = 266667;  // 16 MHz / 60 fps
  int drawDiv = 1;  // push the screen on 1 of every drawDiv frames
  int drawCount = 0;
  for (;;) {
    const uint32_t frameStart = nowCycles();
    machine.setButtons(readButtons());
    machine.runCycles(kCyclesPerFrame);
    updateBuzzer(machine);
    const uint32_t emulated = nowCycles() - frameStart;

    // The AVR core cannot always run at 60 fps. When a frame takes too long,
    // draw less often so the SPI transfer does not add more delay.
    if (emulated > 2 * kFrameBudget) drawDiv = 3;
    else if (emulated > kFrameBudget) drawDiv = 2;
    else drawDiv = 1;

    if (++drawCount >= drawDiv) {
      drawCount = 0;
      drawFrame(machine);
    }
    if (menuPressed()) {  // MENU restarts the game
      machine.reset();
      buzzerTone(0);
      gLastValid = false;
      waitCycles(kFrameBudget * 10);
    }
  }
}
