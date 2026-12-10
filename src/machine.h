// Arduboy machine: ATmega32u4 core + SSD1306 OLED + buttons + timers.
// Portable C++: no heap, no exceptions, no standard library.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace abe {

// Buttons use the order of Arduboy2's button mask.
enum ButtonMask : uint8_t {
  BTN_UP = 0x01,
  BTN_DOWN = 0x02,
  BTN_LEFT = 0x04,
  BTN_RIGHT = 0x08,
  BTN_A = 0x10,
  BTN_B = 0x20
};

class Machine {
 public:
  static const int kScreenW = 128;
  static const int kScreenH = 64;
  static const int kFlashSize = 0x8000;
  static const int kDataSize = 0x0B00;   // 0x0000-0x0AFF
  static const int kEepromSize = 1024;
  static const int kPageBytes = (kScreenW * kScreenH) / 8;  // 1024

  Machine();

  // Clear RAM and peripherals. EEPROM contents stay.
  void reset();

  // Copy a flash image (raw, 32 KiB or less) into emulated flash.
  void loadImage(const uint8_t* data, size_t len);
  // Point at a const flash image instead of copying (used on the Meowbit,
  // where the game lives in the firmware's own flash).
  void setFlash(const uint8_t* data, size_t len);

  void setButtons(uint8_t mask) { buttons_ = mask; }

  // Run at least `count` more CPU cycles.
  void runCycles(uint64_t count);
  uint64_t cycles() const { return cycle_; }
  uint32_t pc() const { return pc_; }
  // Data space byte (registers, I/O, RAM). Used by tests and debuggers.
  uint8_t peek(uint16_t addr) const { return mem_[addr]; }

  // Visible 128x64 image, one byte per pixel (0 = black, 255 = white).
  void render(uint8_t* out) const;
  // Visible image as 8 pages of 128 bytes, SSD1306 layout.
  void renderPages(uint8_t* out) const;
  bool displayOn() const { return displayOn_; }
  // Number of pixel bytes the game has pushed to the OLED. It lets a viewer
  // wait for the end of a screen update before it draws the frame.
  uint32_t oledWrites() const { return oledWrites_; }

  // Piezo speaker. The Arduboy takes sound from pin 5 (C.6) and pin 13 (C.7),
  // and games make it by toggling those pins. A viewer turns the time between
  // the last two edges into a tone.
  uint64_t lastSpeakerEdge() const { return speakerEdgeCycle_; }
  // Current state of those pins (0x28 = PORTC, bits 6 and 7).
  bool speakerLevel() const { return (mem_[0x28] & 0xC0) != 0; }
  uint32_t speakerInterval() const { return speakerInterval_; }
  uint32_t speakerEdges() const { return speakerEdges_; }

  uint8_t* eeprom() { return eeprom_; }
  void loadEeprom(const uint8_t* data, size_t len);
  bool eepromDirty() const { return eepromDirty_; }
  void clearEepromDirty() { eepromDirty_ = false; }

 private:
  // ---- memory ----
  uint8_t mem_[kDataSize];
  uint8_t flashRam_[kFlashSize];
  const uint8_t* flash_ = flashRam_;
  uint32_t flashLen_ = kFlashSize;
  uint8_t gddram_[kPageBytes];
  uint8_t eeprom_[kEepromSize];
  uint8_t buttons_ = 0;
  bool eepromDirty_ = false;
  uint32_t oledWrites_ = 0;
  uint16_t pc_ = 0;
  uint64_t cycle_ = 0;

  // ---- CPU ----
  void step();
  // Skip the next instruction, return its cycle cost.
  uint8_t skipInstruction();
  uint8_t fetch8(uint16_t addr) const {
    return (addr < flashLen_) ? flash_[addr] : 0xFF;
  }
  uint16_t fetch16(uint16_t addr) const {
    return (uint16_t)(fetch8(addr) | (fetch8((uint16_t)(addr + 1)) << 8));
  }
  uint16_t nextWord();
  uint8_t rd(uint16_t addr);
  void wr(uint16_t addr, uint8_t value);
  uint8_t ioRead(uint8_t addr);
  void ioWrite(uint8_t addr, uint8_t value);

  void push8(uint8_t value);
  uint8_t pop8();
  void pushPc(uint16_t value);
  uint16_t popPc();
  uint8_t execute(uint16_t op);

  // ---- flags ----
  static const uint8_t FC = 0, FZ = 1, FN = 2, FV = 3, FS = 4, FH = 5, FT = 6, FI = 7;
  bool flag(uint8_t bit) const { return (mem_[0x5F] >> bit) & 1; }
  void setFlag(uint8_t bit, bool on) {
    if (on) mem_[0x5F] |= (uint8_t)(1u << bit);
    else mem_[0x5F] &= (uint8_t)~(1u << bit);
  }
  void flagsLogic(uint8_t res);
  uint8_t addFlags(uint8_t a, uint8_t b, uint8_t carry);
  uint8_t subFlags(uint8_t a, uint8_t b, uint8_t carry, bool keepZ = false);

  uint16_t ptrX() const { return (uint16_t)(mem_[26] | (mem_[27] << 8)); }
  uint16_t ptrY() const { return (uint16_t)(mem_[28] | (mem_[29] << 8)); }
  uint16_t ptrZ() const { return (uint16_t)(mem_[30] | (mem_[31] << 8)); }
  void setX(uint16_t v) { mem_[26] = (uint8_t)v; mem_[27] = (uint8_t)(v >> 8); }
  void setY(uint16_t v) { mem_[28] = (uint8_t)v; mem_[29] = (uint8_t)(v >> 8); }
  void setZ(uint16_t v) { mem_[30] = (uint8_t)v; mem_[31] = (uint8_t)(v >> 8); }

  // ---- peripherals ----
  uint8_t pinB() const;
  uint8_t pinE() const;
  uint8_t pinF() const;
  void spiWrite(uint8_t value);
  uint8_t spiStatus();
  void oledCommand(uint8_t value);
  void oledApply(uint8_t cmd, const uint8_t* args);
  void oledData(uint8_t value);

  void syncTimers();
  void updateNextTimerEvent();
  // Timer ticks that passed since `base`, and moves `base` forward.
  uint32_t timerTicks(uint64_t& base, uint16_t prescaler);
  void syncTimer0();
  void syncTimer16(uint16_t& count, uint64_t& base, uint8_t tccrbAddr,
                   uint8_t tifrAddr, uint8_t tcntlAddr, uint8_t icrlAddr,
                   uint8_t ocralAddr);
  void serviceInterrupts();
  void takeInterrupt(uint8_t vector);
  static uint16_t prescaler(uint8_t csBits);

  // ---- OLED state (set in reset) ----
  uint8_t oledCol_ = 0;
  uint8_t oledPage_ = 0;
  uint8_t colStart_ = 0, colEnd_ = 127;
  uint8_t pageStart_ = 0, pageEnd_ = 7;
  uint8_t addrMode_ = 2;  // page addressing mode at power-on
  uint8_t cmdId_ = 0;
  uint8_t cmdArgsLeft_ = 0;
  uint8_t cmdArgs_[2];
  uint8_t cmdCount_ = 0;
  bool displayOn_ = false;
  bool invert_ = false;
  bool allOn_ = false;
  bool spiPending_ = false;
  bool spiSpsrRead_ = false;

  // ---- speaker ----
  uint64_t speakerEdgeCycle_;
  uint32_t speakerInterval_;  // CPU cycles between the last two edges
  uint32_t speakerEdges_;

  // ---- timer state (set in reset) ----
  uint8_t t0Count_ = 0;
  uint16_t t1Count_ = 0, t3Count_ = 0;
  uint64_t t0Base_ = 0, t1Base_ = 0, t3Base_ = 0;
  // Cycle of the next timer tick; syncing is only needed when it is reached.
  uint64_t nextTimerEvent_ = 0;
};

}  // namespace abe
