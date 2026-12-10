#include "machine.h"

#include <string.h>

namespace abe {

// ---- ATmega32u4 data-space addresses (I/O address + 0x20) ----
enum : uint8_t {
  R_PINB = 0x23, R_DDRB = 0x24, R_PORTB = 0x25,
  R_PINC = 0x26, R_DDRC = 0x27, R_PORTC = 0x28,
  R_PIND = 0x29, R_DDRD = 0x2A, R_PORTD = 0x2B,
  R_PINE = 0x2C, R_DDRE = 0x2D, R_PORTE = 0x2E,
  R_PINF = 0x2F, R_DDRF = 0x30, R_PORTF = 0x31,
  R_TIFR0 = 0x35, R_TIFR1 = 0x36, R_TIFR3 = 0x38,
  R_EECR = 0x3F, R_EEDR = 0x40, R_EEARL = 0x41, R_EEARH = 0x42,
  R_TCCR0A = 0x44, R_TCCR0B = 0x45, R_TCNT0 = 0x46,
  R_OCR0A = 0x47, R_OCR0B = 0x48, R_PLLCSR = 0x49,
  R_SPCR = 0x4C, R_SPSR = 0x4D, R_SPDR = 0x4E,
  R_RAMPZ = 0x5B, R_EIND = 0x5C, R_SPL = 0x5D, R_SPH = 0x5E,
  R_SREG = 0x5F,
  R_WDTCSR = 0x60,
  R_TIMSK0 = 0x6E, R_TIMSK1 = 0x6F, R_TIMSK3 = 0x71,
  R_ADCL = 0x78, R_ADCH = 0x79, R_ADCSRA = 0x7A,
  R_ADCSRB = 0x7B, R_ADMUX = 0x7C,
  R_TCCR1A = 0x80, R_TCCR1B = 0x81,
  R_TCNT1L = 0x84, R_TCNT1H = 0x85, R_ICR1L = 0x86, R_ICR1H = 0x87,
  R_OCR1AL = 0x88, R_OCR1AH = 0x89, R_OCR1BL = 0x8A, R_OCR1BH = 0x8B,
  R_TCCR3A = 0x90, R_TCCR3B = 0x91,
  R_TCNT3L = 0x94, R_TCNT3H = 0x95, R_ICR3L = 0x96, R_ICR3H = 0x97,
  R_OCR3AL = 0x98, R_OCR3AH = 0x99, R_OCR3BL = 0x9A, R_OCR3BH = 0x9B
};

// Instructions that take a second opcode word: LDS, STS, JMP and CALL.
static bool isWideOpcode(uint16_t op) {
  return op == 0x940C || op == 0x940E || (op & 0xFE0F) == 0x9000 ||
         (op & 0xFE0F) == 0x9200;
}

// 12 bit relative jump offset of RJMP / RCALL, in words.
static int16_t jumpOffset(uint16_t op) {
  const int16_t k = (int16_t)(op & 0x0FFF);
  return (k & 0x0800) ? (int16_t)(k - 0x1000) : k;
}

// SSD1306 command byte parameter counts.
static uint8_t oledParamCount(uint8_t cmd) {
  switch (cmd) {
    case 0x20: case 0x81: case 0x8D: case 0xA8:
    case 0xD3: case 0xD5: case 0xD9: case 0xDA: case 0xDB:
      return 1;
    case 0x21: case 0x22:
      return 2;
    default:
      return 0;
  }
}

Machine::Machine() {
  memset(flashRam_, 0xFF, sizeof(flashRam_));
  memset(eeprom_, 0xFF, sizeof(eeprom_));
  reset();
}

void Machine::reset() {
  memset(mem_, 0, sizeof(mem_));
  memset(gddram_, 0, sizeof(gddram_));
  mem_[R_SPL] = 0xFF;
  mem_[R_SPH] = 0x0A;  // RAMEND = 0x0AFF
  mem_[R_ADCH] = 0x02;  // a plausible ADC reading for random seeds
  pc_ = 0;
  cycle_ = 0;
  t0Count_ = 0; t0Base_ = 0;
  t1Count_ = 0; t1Base_ = 0;
  t3Count_ = 0; t3Base_ = 0;
  nextTimerEvent_ = 0;
  oledWrites_ = 0;
  oledCol_ = 0; oledPage_ = 0;
  colStart_ = 0; colEnd_ = 127;
  pageStart_ = 0; pageEnd_ = 7;
  addrMode_ = 2;
  cmdId_ = 0; cmdArgsLeft_ = 0; cmdCount_ = 0;
  displayOn_ = false; invert_ = false; allOn_ = false;
  spiPending_ = false;
  spiSpsrRead_ = false;
  speakerEdgeCycle_ = 0;
  speakerInterval_ = 0;
  speakerEdges_ = 0;
}

void Machine::loadImage(const uint8_t* data, size_t len) {
  memset(flashRam_, 0xFF, sizeof(flashRam_));
  if (len > sizeof(flashRam_)) len = sizeof(flashRam_);
  if (data && len) memcpy(flashRam_, data, len);
  flash_ = flashRam_;
  flashLen_ = kFlashSize;
}

void Machine::setFlash(const uint8_t* data, size_t len) {
  flash_ = data;
  flashLen_ = (uint32_t)len;
}

void Machine::loadEeprom(const uint8_t* data, size_t len) {
  if (len > sizeof(eeprom_)) len = sizeof(eeprom_);
  if (data && len) memcpy(eeprom_, data, len);
}

// ---------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------

uint16_t Machine::nextWord() {
  uint16_t w = fetch16(pc_);
  pc_ = (uint16_t)(pc_ + 2);
  return w;
}

uint8_t Machine::rd(uint16_t addr) {
  if (addr < 0x100) return ioRead((uint8_t)addr);
  if (addr < kDataSize) return mem_[addr];
  return 0;
}

void Machine::wr(uint16_t addr, uint8_t value) {
  if (addr < 0x100) {
    ioWrite((uint8_t)addr, value);
    return;
  }
  if (addr < kDataSize) mem_[addr] = value;
}

uint8_t Machine::pinB() const {
  // B.4 is button B (active low, pull-up).
  uint8_t pins = mem_[R_PORTB];
  if (buttons_ & BTN_B) pins &= (uint8_t)~0x10;
  return pins;
}

uint8_t Machine::pinE() const {
  // E.6 is button A (active low, pull-up).
  uint8_t pins = mem_[R_PORTE];
  if (buttons_ & BTN_A) pins &= (uint8_t)~0x40;
  return pins;
}

uint8_t Machine::pinF() const {
  // F.4 down, F.5 left, F.6 right, F.7 up (active low, pull-ups).
  uint8_t pins = mem_[R_PORTF];
  uint8_t low = 0;
  if (buttons_ & BTN_DOWN) low |= 0x10;
  if (buttons_ & BTN_LEFT) low |= 0x20;
  if (buttons_ & BTN_RIGHT) low |= 0x40;
  if (buttons_ & BTN_UP) low |= 0x80;
  return (uint8_t)(pins & ~low);
}

uint8_t Machine::ioRead(uint8_t a) {
  switch (a) {
    case R_PINB: return pinB();
    case R_PINE: return pinE();
    case R_PINF: return pinF();
    case R_SPSR: return spiStatus();
    case R_SPDR: {
      const uint8_t value = mem_[R_SPDR];
      if (spiSpsrRead_) {
        spiPending_ = false;
        spiSpsrRead_ = false;
      }
      return value;
    }
    case R_TCNT0: return t0Count_;
    case R_ADCSRA: return mem_[R_ADCSRA];
    // The USB PLL locks at once: games wait for PLOCK before they use it.
    case R_PLLCSR:
      return (mem_[R_PLLCSR] & 0x02) ? (uint8_t)(mem_[R_PLLCSR] | 0x01)
                                    : (uint8_t)(mem_[R_PLLCSR] & 0xFE);
    default: return mem_[a];
  }
}

uint8_t Machine::spiStatus() {
  uint8_t status = (uint8_t)(mem_[R_SPSR] & 0x01);
  if (spiPending_) {
    status |= 0x80;  // SPIF
    // SPIF only clears after a read of SPSR followed by a read of SPDR.
    spiSpsrRead_ = true;
  }
  return status;
}

void Machine::spiWrite(uint8_t value) {
  mem_[R_SPDR] = value;
  if (!(mem_[R_SPCR] & 0x40)) return;  // SPI disabled
  spiPending_ = true;
  spiSpsrRead_ = false;
  const bool dataMode = (mem_[R_PORTD] & 0x10) != 0;  // D.4 = OLED D/C
  const bool chipSelect = (mem_[R_PORTD] & 0x40) != 0;  // D.6 = OLED CS (active low)
  if (!chipSelect) {
    if (dataMode) oledData(value);
    else oledCommand(value);
  }
}

void Machine::ioWrite(uint8_t a, uint8_t value) {
  switch (a) {
    case R_SPDR:
      spiWrite(value);
      return;
    case R_TIFR0:
      mem_[R_TIFR0] &= (uint8_t)~value;
      return;
    case R_TIFR1:
      mem_[R_TIFR1] &= (uint8_t)~value;
      return;
    case R_TIFR3:
      mem_[R_TIFR3] &= (uint8_t)~value;
      return;
    case R_SPCR:
      mem_[R_SPCR] = value;
      return;
    case R_EECR: {
      mem_[R_EECR] = (uint8_t)(value & 0x3C);
      const uint16_t ea = (uint16_t)((mem_[R_EEARL] | ((mem_[R_EEARH] & 0x03) << 8)) & 0x3FF);
      if (value & 0x01) mem_[R_EEDR] = eeprom_[ea];           // EERE
      if (value & 0x02) {                                     // EEPE
        eeprom_[ea] = mem_[R_EEDR];
        eepromDirty_ = true;
      }
      return;
    }
    case R_ADCSRA:
      mem_[R_ADCSRA] = (uint8_t)(value & ~0x40);
      if (value & 0x40) {
        mem_[R_ADCSRA] |= 0x10;  // ADIF
        mem_[R_ADCL] = 0x00;
        mem_[R_ADCH] = 0x02;
      }
      return;
    case R_TCCR0B:
      syncTimers();
      mem_[R_TCCR0B] = value;
      t0Base_ = cycle_;
      nextTimerEvent_ = 0;  // timer changed: sync again on the next instruction
      return;
    case R_TCNT0:
      t0Count_ = value;
      mem_[R_TCNT0] = value;
      return;
    case R_TCCR1B:
      syncTimers();
      mem_[R_TCCR1B] = value;
      t1Base_ = cycle_;
      nextTimerEvent_ = 0;  // timer changed: sync again on the next instruction
      return;
    case R_TCCR3B:
      syncTimers();
      mem_[R_TCCR3B] = value;
      t3Base_ = cycle_;
      nextTimerEvent_ = 0;  // timer changed: sync again on the next instruction
      return;
    case R_TCNT1L: case R_TCNT1H:
      syncTimers();
      mem_[a] = value;
      t1Count_ = (uint16_t)(mem_[R_TCNT1L] | (mem_[R_TCNT1H] << 8));
      nextTimerEvent_ = 0;  // timer changed: sync again on the next instruction
      return;
    case R_TCNT3L: case R_TCNT3H:
      syncTimers();
      mem_[a] = value;
      t3Count_ = (uint16_t)(mem_[R_TCNT3L] | (mem_[R_TCNT3H] << 8));
      nextTimerEvent_ = 0;  // timer changed: sync again on the next instruction
      return;
    case R_PLLCSR:
      mem_[R_PLLCSR] = (uint8_t)(value & 0xFE);
      return;
    case R_WDTCSR:
      mem_[R_WDTCSR] = value;
      return;
    case R_PORTC:
      // The speaker is on C.6 (pin 5) and C.7 (pin 13). Keep the time between
      // the last two edges so the viewer can rebuild the tone.
      if ((mem_[R_PORTC] ^ value) & 0xC0) {
        speakerInterval_ = (uint32_t)(cycle_ - speakerEdgeCycle_);
        speakerEdgeCycle_ = cycle_;
        speakerEdges_++;
      }
      mem_[R_PORTC] = value;
      return;
    default:
      mem_[a] = value;
      return;
  }
}

// ---------------------------------------------------------------------------
// OLED (SSD1306 over SPI)
// ---------------------------------------------------------------------------

void Machine::oledCommand(uint8_t value) {
  if (cmdArgsLeft_) {
    cmdArgs_[cmdCount_++] = value;
    if (--cmdArgsLeft_ == 0) oledApply(cmdId_, cmdArgs_);
    return;
  }
  const uint8_t params = oledParamCount(value);
  if (params) {
    cmdId_ = value;
    cmdArgsLeft_ = params;
    cmdCount_ = 0;
    return;
  }
  switch (value) {
    case 0xAE: displayOn_ = false; break;
    case 0xAF: displayOn_ = true; break;
    case 0xA6: invert_ = false; break;
    case 0xA7: invert_ = true; break;
    case 0xA4: allOn_ = false; break;
    case 0xA5: allOn_ = true; break;
    default:
      // Lower and upper column address, page address. Segment and COM remap
      // (0xA0, 0xA1, 0xC0, 0xC8) need no work: the Arduboy panel always uses
      // A1 + C8, so the image is shown exactly as the game draws it.
      if (value <= 0x0F) {
        oledCol_ = (uint8_t)((oledCol_ & 0xF0) | value);
      } else if (value <= 0x1F) {
        oledCol_ = (uint8_t)((oledCol_ & 0x0F) | ((value & 0x0F) << 4));
      } else if (value >= 0xB0 && value <= 0xB7) {
        oledPage_ = (uint8_t)(value & 0x07);
      }
      break;
  }
}

void Machine::oledApply(uint8_t cmd, const uint8_t* args) {
  switch (cmd) {
    case 0x20:
      addrMode_ = (uint8_t)(args[0] & 0x03);
      break;
    case 0x21:
      colStart_ = (uint8_t)(args[0] & 0x7F);
      colEnd_ = (uint8_t)(args[1] & 0x7F);
      if (colEnd_ < colStart_) colEnd_ = colStart_;
      oledCol_ = colStart_;
      break;
    case 0x22:
      pageStart_ = (uint8_t)(args[0] & 0x07);
      pageEnd_ = (uint8_t)(args[1] & 0x07);
      if (pageEnd_ < pageStart_) pageEnd_ = pageStart_;
      oledPage_ = pageStart_;
      break;
    default:
      break;  // contrast, charge pump, clock, precharge, offset: no effect
  }
}

void Machine::oledData(uint8_t value) {
  oledWrites_++;
  const uint16_t index = (uint16_t)((oledPage_ & 0x07) * 128 + (oledCol_ & 0x7F));
  gddram_[index] = value;
  oledCol_++;
  if (oledCol_ > colEnd_) {
    oledCol_ = colStart_;
    if (addrMode_ != 2) {
      if (oledPage_ >= pageEnd_) oledPage_ = pageStart_;
      else oledPage_++;
    }
  }
}

void Machine::renderPages(uint8_t* out) const {
  for (int i = 0; i < kPageBytes; i++) {
    uint8_t value = allOn_ ? 0xFF : gddram_[i];
    if (invert_) value = (uint8_t)~value;
    out[i] = displayOn_ ? value : 0x00;
  }
}

void Machine::render(uint8_t* out) const {
  uint8_t pages[kPageBytes];
  renderPages(pages);
  for (int page = 0; page < 8; page++) {
    for (int bit = 0; bit < 8; bit++) {
      const int y = page * 8 + bit;
      for (int x = 0; x < kScreenW; x++) {
        const bool on = (pages[page * 128 + x] >> bit) & 1;
        out[y * kScreenW + x] = on ? 255 : 0;
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Timers and interrupts
// ---------------------------------------------------------------------------

uint16_t Machine::prescaler(uint8_t cs) {
  switch (cs & 0x07) {
    case 1: return 1;
    case 2: return 8;
    case 3: return 64;
    case 4: return 256;
    case 5: return 1024;
    default: return 0;  // stopped
  }
}

// Ticks that passed since `base`, and move `base` up to the newest tick. The
// division stays 32 bit wide so the firmware needs no 64 bit helpers.
uint32_t Machine::timerTicks(uint64_t& base, uint16_t ps) {
  if (!ps) {
    base = cycle_;
    return 0;
  }
  const uint64_t elapsed = cycle_ - base;
  if (elapsed < ps) return 0;
  if (elapsed > 0x7FFFFFFFull) {  // far behind: drop the backlog
    base = cycle_;
    return 0;
  }
  const uint32_t ticks = (uint32_t)elapsed / ps;
  base += (uint64_t)ticks * ps;
  return ticks;
}

void Machine::syncTimer0() {
  uint32_t ticks = timerTicks(t0Base_, prescaler(mem_[R_TCCR0B]));
  if (!ticks) return;

  const uint8_t wgm = (uint8_t)(((mem_[R_TCCR0B] >> 3) & 1) << 2 |
                                ((mem_[R_TCCR0A] >> 0) & 3));
  const uint8_t top = (wgm == 2 || wgm == 7) ? mem_[R_OCR0A] : 0xFF;
  const uint8_t ocrA = mem_[R_OCR0A];
  const uint8_t ocrB = mem_[R_OCR0B];
  uint8_t tifr = mem_[R_TIFR0];

  while (ticks--) {
    t0Count_++;
    if (t0Count_ == 0) tifr |= 0x01;     // TOV0
    if (t0Count_ == ocrA) tifr |= 0x02;  // OCF0A
    if (t0Count_ == ocrB) tifr |= 0x04;  // OCF0B
    if (top != 0xFF && t0Count_ > top) {
      t0Count_ = 0;
      tifr |= 0x01;
    }
  }
  mem_[R_TIFR0] = tifr;
  mem_[R_TCNT0] = t0Count_;
}

void Machine::syncTimer16(uint16_t& count, uint64_t& base, uint8_t tccrbAddr,
                          uint8_t tifrAddr, uint8_t tcntlAddr,
                          uint8_t icrlAddr, uint8_t ocralAddr) {
  const uint8_t tccrb = mem_[tccrbAddr];
  uint32_t ticks = timerTicks(base, prescaler(tccrb));
  if (!ticks) return;

  const uint8_t tccra = mem_[tccrbAddr - 1];
  const uint8_t wgm = (uint8_t)((((tccrb >> 3) & 3) << 2) | (tccra & 3));

  uint16_t top = 0xFFFF;
  if (wgm == 4 || wgm == 12 || wgm == 15) {
    top = (uint16_t)(mem_[ocralAddr] | (mem_[ocralAddr + 1] << 8));
  } else if (wgm == 14) {
    top = (uint16_t)(mem_[icrlAddr] | (mem_[icrlAddr + 1] << 8));
  } else if (wgm >= 5 && wgm <= 7) {
    top = 0xFF;
  } else if (wgm >= 9 && wgm <= 11) {
    top = 0x1FF;
  }
  if (top == 0) top = 0xFFFF;

  const uint16_t ocrA = (uint16_t)(mem_[ocralAddr] | (mem_[ocralAddr + 1] << 8));
  const uint16_t ocrB = (uint16_t)(mem_[ocralAddr + 2] | (mem_[ocralAddr + 3] << 8));
  uint8_t tifr = mem_[tifrAddr];

  while (ticks--) {
    count++;
    // Compare matches come first: in CTC mode (top is OCR A) the match and the
    // wrap happen on the same tick, and Arduino tone() relies on the match.
    if (count == ocrA) tifr |= 0x02;  // OCFA
    if (count == ocrB) tifr |= 0x04;  // OCFB
    if (count > top) {
      count = 0;
      tifr |= 0x01;  // TOV
    }
  }
  mem_[tifrAddr] = tifr;
  mem_[tcntlAddr] = (uint8_t)count;
  mem_[tcntlAddr + 1] = (uint8_t)(count >> 8);
}

void Machine::syncTimers() {
  syncTimer0();
  syncTimer16(t1Count_, t1Base_, R_TCCR1B, R_TIFR1, R_TCNT1L, R_ICR1L, R_OCR1AL);
  syncTimer16(t3Count_, t3Base_, R_TCCR3B, R_TIFR3, R_TCNT3L, R_ICR3L, R_OCR3AL);
  updateNextTimerEvent();
}

// The CPU only has to look at the timers when the next tick is due. Most
// instructions run with no timer work at all, which is a large speed up.
void Machine::updateNextTimerEvent() {
  uint64_t next = ~0ull;
  uint16_t ps = prescaler(mem_[R_TCCR0B]);
  if (ps) next = t0Base_ + ps;
  ps = prescaler(mem_[R_TCCR1B]);
  if (ps && t1Base_ + ps < next) next = t1Base_ + ps;
  ps = prescaler(mem_[R_TCCR3B]);
  if (ps && t3Base_ + ps < next) next = t3Base_ + ps;
  nextTimerEvent_ = next;
}

void Machine::takeInterrupt(uint8_t vector) {
  pushPc(pc_);
  setFlag(FI, false);
  pc_ = (uint16_t)(vector * 4);
  cycle_ += 4;
}

void Machine::serviceInterrupts() {
  if (!flag(FI)) return;
  // Enable bit, flag bit and vector of every timer interrupt we model.
  struct Source {
    uint8_t timsk, tifr, bit, vector;
  };
  static const Source kSources[] = {
      {R_TIMSK0, R_TIFR0, 0x01, 23},  // Timer 0 overflow (Arduino millis)
      {R_TIMSK0, R_TIFR0, 0x02, 21},  // Timer 0 compare A
      {R_TIMSK0, R_TIFR0, 0x04, 22},  // Timer 0 compare B
      {R_TIMSK1, R_TIFR1, 0x01, 20},  // Timer 1 overflow
      {R_TIMSK1, R_TIFR1, 0x02, 17},  // Timer 1 compare A
      {R_TIMSK3, R_TIFR3, 0x01, 35},  // Timer 3 overflow
      {R_TIMSK3, R_TIFR3, 0x02, 32},  // Timer 3 compare A
  };
  for (const Source& s : kSources) {
    if ((mem_[s.timsk] & s.bit) && (mem_[s.tifr] & s.bit)) {
      mem_[s.tifr] &= (uint8_t)~s.bit;
      takeInterrupt(s.vector);
      return;
    }
  }
}

// ---------------------------------------------------------------------------
// Stack
// ---------------------------------------------------------------------------

void Machine::push8(uint8_t value) {
  uint16_t sp = (uint16_t)(mem_[R_SPL] | (mem_[R_SPH] << 8));
  mem_[sp] = value;
  sp--;
  mem_[R_SPL] = (uint8_t)sp;
  mem_[R_SPH] = (uint8_t)(sp >> 8);
}

uint8_t Machine::pop8() {
  uint16_t sp = (uint16_t)(mem_[R_SPL] | (mem_[R_SPH] << 8));
  sp++;
  mem_[R_SPL] = (uint8_t)sp;
  mem_[R_SPH] = (uint8_t)(sp >> 8);
  return mem_[sp];
}

void Machine::pushPc(uint16_t value) {
  push8((uint8_t)(value >> 8));
  push8((uint8_t)value);
}

uint16_t Machine::popPc() {
  const uint8_t lo = pop8();
  const uint8_t hi = pop8();
  return (uint16_t)((hi << 8) | lo);
}

// ---------------------------------------------------------------------------
// Flags
// ---------------------------------------------------------------------------

void Machine::flagsLogic(uint8_t res) {
  setFlag(FZ, res == 0);
  setFlag(FN, (res & 0x80) != 0);
  setFlag(FV, false);
  setFlag(FS, flag(FN) ^ flag(FV));
}

uint8_t Machine::addFlags(uint8_t a, uint8_t b, uint8_t carry) {
  const uint16_t wide = (uint16_t)(a + b + carry);
  const uint8_t res = (uint8_t)wide;
  setFlag(FC, wide > 0xFF);
  setFlag(FH, ((a & 0x0F) + (b & 0x0F) + carry) > 0x0F);
  setFlag(FV, ((~(a ^ b) & (a ^ res)) & 0x80) != 0);
  setFlag(FN, (res & 0x80) != 0);
  setFlag(FZ, res == 0);
  setFlag(FS, flag(FN) ^ flag(FV));
  return res;
}

uint8_t Machine::subFlags(uint8_t a, uint8_t b, uint8_t carry, bool keepZ) {
  // SBC, SBCI and CPC keep Z clear unless the result is zero and Z was set.
  const bool zPrev = flag(FZ);
  const int16_t wide = (int16_t)((int16_t)a - (int16_t)b - (int16_t)carry);
  const uint8_t res = (uint8_t)wide;
  setFlag(FC, wide < 0);
  setFlag(FH, ((int16_t)(a & 0x0F) - (int16_t)(b & 0x0F) - (int16_t)carry) < 0);
  setFlag(FV, (((a ^ b) & (a ^ res)) & 0x80) != 0);
  setFlag(FN, (res & 0x80) != 0);
  setFlag(FZ, res == 0 && (!keepZ || zPrev));
  setFlag(FS, flag(FN) ^ flag(FV));
  return res;
}

// ---------------------------------------------------------------------------
// CPU
// ---------------------------------------------------------------------------

uint8_t Machine::skipInstruction() {
  const bool wide = isWideOpcode(fetch16(pc_));
  pc_ = (uint16_t)(pc_ + (wide ? 4 : 2));
  return wide ? 3 : 2;
}

void Machine::step() {
  // Interrupt flags only come from the timers here, so the check can follow a
  // timer tick instead of running on every instruction.
  if (cycle_ >= nextTimerEvent_) {
    syncTimers();
    serviceInterrupts();
  }
  const uint16_t op = fetch16(pc_);
  pc_ = (uint16_t)(pc_ + 2);
  cycle_ += execute(op);
}

void Machine::runCycles(uint64_t count) {
  const uint64_t target = cycle_ + count;
  while (cycle_ < target) step();
}

uint8_t Machine::execute(uint16_t op) {
  switch (op >> 12) {
    case 0x0: {
      if (op == 0x0000) return 1;  // NOP
      if ((op & 0xFF00) == 0x0100) {  // MOVW
        const uint8_t d = (uint8_t)(((op >> 4) & 0x0F) * 2);
        const uint8_t r = (uint8_t)((op & 0x0F) * 2);
        mem_[d] = mem_[r];
        mem_[d + 1] = mem_[r + 1];
        return 1;
      }
      if ((op & 0xFF00) == 0x0200) {  // MULS
        const int8_t a = (int8_t)mem_[16 + ((op >> 4) & 0x0F)];
        const int8_t b = (int8_t)mem_[16 + (op & 0x0F)];
        const int16_t p = (int16_t)((int16_t)a * (int16_t)b);
        mem_[0] = (uint8_t)p;
        mem_[1] = (uint8_t)((uint16_t)p >> 8);
        setFlag(FC, (p & 0x8000) != 0);
        setFlag(FZ, p == 0);
        return 2;
      }
      if ((op & 0xFF88) == 0x0300 || (op & 0xFF88) == 0x0308 ||
          (op & 0xFF88) == 0x0380 || (op & 0xFF88) == 0x0388) {
        const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x07));
        const uint8_t r = (uint8_t)(16 + (op & 0x07));
        const uint16_t kind = (uint16_t)(op & 0xFF88);
        // FMUL, FMULS and FMULSU shift the product one bit left, MULSU does not.
        // Only MULSU and FMULSU take an unsigned second operand.
        const bool shift = kind != 0x0300;
        const bool firstSigned = (kind & 0x80) != 0 || kind == 0x0300;
        const int32_t a = firstSigned ? (int32_t)(int8_t)mem_[d] : (int32_t)mem_[d];
        const int32_t b = (kind == 0x0380) ? (int32_t)(int8_t)mem_[r]
                                           : (int32_t)mem_[r];
        const uint16_t product = (uint16_t)(a * b);
        const uint16_t res = shift ? (uint16_t)(product << 1) : product;
        mem_[0] = (uint8_t)res;
        mem_[1] = (uint8_t)(res >> 8);
        setFlag(FC, (product & 0x8000) != 0);  // bit 15 before the shift
        setFlag(FZ, res == 0);
        return 2;
      }
      const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
      const uint8_t r = (uint8_t)((op & 0x0F) | ((op >> 5) & 0x10));
      switch (op >> 10) {
        case 1:  // CPC
          subFlags(mem_[d], mem_[r], flag(FC) ? 1 : 0, true);
          return 1;
        case 2:  // SBC
          mem_[d] = subFlags(mem_[d], mem_[r], flag(FC) ? 1 : 0, true);
          return 1;
        case 3:  // ADD
          mem_[d] = addFlags(mem_[d], mem_[r], 0);
          return 1;
      }
      return 1;
    }
    case 0x1: {
      const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
      const uint8_t r = (uint8_t)((op & 0x0F) | ((op >> 5) & 0x10));
      switch (op >> 10) {
        case 4: {  // CPSE
          if (mem_[d] == mem_[r]) return skipInstruction();
          return 1;
        }
        case 5:  // CP
          subFlags(mem_[d], mem_[r], 0);
          return 1;
        case 6:  // SUB
          mem_[d] = subFlags(mem_[d], mem_[r], 0);
          return 1;
        case 7:  // ADC
          mem_[d] = addFlags(mem_[d], mem_[r], flag(FC) ? 1 : 0);
          return 1;
      }
      return 1;
    }
    case 0x2: {
      const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
      const uint8_t r = (uint8_t)((op & 0x0F) | ((op >> 5) & 0x10));
      switch (op >> 10) {
        case 8:  // AND
          mem_[d] &= mem_[r];
          flagsLogic(mem_[d]);
          return 1;
        case 9:  // EOR
          mem_[d] ^= mem_[r];
          flagsLogic(mem_[d]);
          return 1;
        case 10:  // OR
          mem_[d] |= mem_[r];
          flagsLogic(mem_[d]);
          return 1;
        case 11:  // MOV
          mem_[d] = mem_[r];
          return 1;
      }
      return 1;
    }
    case 0x3: {  // CPI
      const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
      const uint8_t k = (uint8_t)(((op >> 4) & 0xF0) | (op & 0x0F));
      subFlags(mem_[d], k, 0);
      return 1;
    }
    case 0x4: {  // SBCI
      const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
      const uint8_t k = (uint8_t)(((op >> 4) & 0xF0) | (op & 0x0F));
      mem_[d] = subFlags(mem_[d], k, flag(FC) ? 1 : 0, true);
      return 1;
    }
    case 0x5: {  // SUBI
      const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
      const uint8_t k = (uint8_t)(((op >> 4) & 0xF0) | (op & 0x0F));
      mem_[d] = subFlags(mem_[d], k, 0);
      return 1;
    }
    case 0x6: {  // ORI
      const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
      const uint8_t k = (uint8_t)(((op >> 4) & 0xF0) | (op & 0x0F));
      mem_[d] |= k;
      flagsLogic(mem_[d]);
      return 1;
    }
    case 0x7: {  // ANDI
      const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
      const uint8_t k = (uint8_t)(((op >> 4) & 0xF0) | (op & 0x0F));
      mem_[d] &= k;
      flagsLogic(mem_[d]);
      return 1;
    }
    case 0x8:
    case 0xA: {  // LDD / STD (Y or Z + displacement)
      const bool store = (op & 0x0200) != 0;
      const bool useY = (op & 0x0008) != 0;
      const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
      const uint8_t q = (uint8_t)(((op >> 8) & 0x20) | ((op >> 7) & 0x18) | (op & 0x07));
      const uint16_t addr = (uint16_t)((useY ? ptrY() : ptrZ()) + q);
      if (store) wr(addr, mem_[d]);
      else mem_[d] = rd(addr);
      return 2;
    }
    case 0x9: {
      if (op == 0x940C || op == 0x940E) {  // JMP / CALL (k is a word address)
        const uint16_t target = (uint16_t)(nextWord() * 2);
        if (op == 0x940E) {
          pushPc(pc_);
          pc_ = target;
          return 4;
        }
        pc_ = target;
        return 3;
      }
      if ((op & 0xFF0F) == 0x9408 || (op & 0xFF0F) == 0x9488) {  // BSET / BCLR
        const uint8_t bit = (uint8_t)((op >> 4) & 0x07);
        setFlag(bit, (op & 0x0080) == 0);
        return 1;
      }
      // Direct AND pointer loads/stores, PUSH/POP, one-operand ALU ops.
      if ((op & 0xFE00) == 0x9000) {
        const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
        switch (op & 0x000F) {
          case 0x0: {  // LDS Rd, k
            const uint16_t addr = nextWord();
            mem_[d] = rd(addr);
            return 2;
          }
          case 0x1: {  // LD Rd, Z+
            mem_[d] = rd(ptrZ());
            setZ((uint16_t)(ptrZ() + 1));
            return 2;
          }
          case 0x2: {  // LD Rd, -Z
            setZ((uint16_t)(ptrZ() - 1));
            mem_[d] = rd(ptrZ());
            return 2;
          }
          case 0x4:  // LPM Rd, Z
            mem_[d] = fetch8(ptrZ());
            return 3;
          case 0x5:  // LPM Rd, Z+
            mem_[d] = fetch8(ptrZ());
            setZ((uint16_t)(ptrZ() + 1));
            return 3;
          case 0x6:  // ELPM Rd, Z
            mem_[d] = fetch8(ptrZ());
            return 3;
          case 0x7:  // ELPM Rd, Z+
            mem_[d] = fetch8(ptrZ());
            setZ((uint16_t)(ptrZ() + 1));
            return 3;
          case 0x9:  // LD Rd, Y+
            mem_[d] = rd(ptrY());
            setY((uint16_t)(ptrY() + 1));
            return 2;
          case 0xA:  // LD Rd, -Y
            setY((uint16_t)(ptrY() - 1));
            mem_[d] = rd(ptrY());
            return 2;
          case 0xC:  // LD Rd, X
            mem_[d] = rd(ptrX());
            return 2;
          case 0xD:  // LD Rd, X+
            mem_[d] = rd(ptrX());
            setX((uint16_t)(ptrX() + 1));
            return 2;
          case 0xE:  // LD Rd, -X
            setX((uint16_t)(ptrX() - 1));
            mem_[d] = rd(ptrX());
            return 2;
          case 0xF:  // POP Rd
            mem_[d] = pop8();
            return 2;
          default:
            return 1;
        }
      }
      if ((op & 0xFE00) == 0x9200) {
        const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
        switch (op & 0x000F) {
          case 0x0: {  // STS k, Rr
            const uint16_t addr = nextWord();
            wr(addr, mem_[d]);
            return 2;
          }
          case 0x1:  // ST Z+, Rr
            wr(ptrZ(), mem_[d]);
            setZ((uint16_t)(ptrZ() + 1));
            return 2;
          case 0x2:  // ST -Z, Rr
            setZ((uint16_t)(ptrZ() - 1));
            wr(ptrZ(), mem_[d]);
            return 2;
          case 0x9:  // ST Y+, Rr
            wr(ptrY(), mem_[d]);
            setY((uint16_t)(ptrY() + 1));
            return 2;
          case 0xA:  // ST -Y, Rr
            setY((uint16_t)(ptrY() - 1));
            wr(ptrY(), mem_[d]);
            return 2;
          case 0xC:  // ST X, Rr
            wr(ptrX(), mem_[d]);
            return 2;
          case 0xD:  // ST X+, Rr
            wr(ptrX(), mem_[d]);
            setX((uint16_t)(ptrX() + 1));
            return 2;
          case 0xE:  // ST -X, Rr
            setX((uint16_t)(ptrX() - 1));
            wr(ptrX(), mem_[d]);
            return 2;
          case 0xF:  // PUSH Rr
            push8(mem_[d]);
            return 2;
          default:
            return 1;
        }
      }
      if ((op & 0xFF00) == 0x9600 || (op & 0xFF00) == 0x9700) {  // ADIW / SBIW
        const uint8_t d = (uint8_t)(24 + ((op >> 3) & 0x06));
        const uint8_t k = (uint8_t)(((op >> 2) & 0x30) | (op & 0x0F));
        const uint16_t v = (uint16_t)(mem_[d] | (mem_[d + 1] << 8));
        const bool sub = (op & 0x0100) != 0;
        // A borrow shows up as a value above 0xFFFF, like a carry.
        const uint32_t wide = sub ? (uint32_t)v - k : (uint32_t)v + k;
        const uint16_t r16 = (uint16_t)wide;
        mem_[d] = (uint8_t)r16;
        mem_[d + 1] = (uint8_t)(r16 >> 8);
        setFlag(FC, wide > 0xFFFF);
        setFlag(FV, sub ? ((v & 0x8000) && !(r16 & 0x8000))
                        : (!(v & 0x8000) && (r16 & 0x8000)));
        setFlag(FN, (r16 & 0x8000) != 0);
        setFlag(FZ, r16 == 0);
        setFlag(FS, flag(FN) ^ flag(FV));
        return 2;
      }
      if ((op & 0xFF00) == 0x9A00) {  // SBI
        const uint8_t a = (uint8_t)((op >> 3) & 0x1F);
        ioWrite((uint8_t)(a + 0x20), (uint8_t)(mem_[a + 0x20] | (1u << (op & 7))));
        return 2;
      }
      if ((op & 0xFF00) == 0x9800) {  // CBI
        const uint8_t a = (uint8_t)((op >> 3) & 0x1F);
        ioWrite((uint8_t)(a + 0x20), (uint8_t)(mem_[a + 0x20] & ~(1u << (op & 7))));
        return 2;
      }
      if ((op & 0xFF00) == 0x9900 || (op & 0xFF00) == 0x9B00) {  // SBIC / SBIS
        const uint8_t a = (uint8_t)((op >> 3) & 0x1F);
        const uint8_t bit = (uint8_t)(op & 7);
        const bool set = (rd((uint16_t)(a + 0x20)) >> bit) & 1;
        const bool skip = ((op & 0xFF00) == 0x9900) ? !set : set;
        return skip ? skipInstruction() : 1;
      }
      if ((op & 0xFC00) == 0x9C00) {  // MUL Rd, Rr (unsigned)
        const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
        const uint8_t r = (uint8_t)(16 + (op & 0x0F));
        const uint16_t p = (uint16_t)((uint16_t)mem_[d] * (uint16_t)mem_[r]);
        mem_[0] = (uint8_t)p;
        mem_[1] = (uint8_t)(p >> 8);
        setFlag(FC, (p & 0x8000) != 0);
        setFlag(FZ, p == 0);
        return 2;
      }
      // COM, NEG, SWAP, INC, ASR, LSR, ROR (bit 3 clear) and DEC (0x940A).
      if ((op & 0xFE08) == 0x9400 || (op & 0xFE0F) == 0x940A) {
        const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
        uint8_t res;
        switch (op & 0x000F) {
          case 0x0:  // COM
            res = (uint8_t)~mem_[d];
            mem_[d] = res;
            setFlag(FC, true);
            flagsLogic(res);  // also clears V and sets S
            return 1;
          case 0x1: {  // NEG
            const uint8_t old = mem_[d];
            res = (uint8_t)(0 - old);
            mem_[d] = res;
            setFlag(FC, res != 0);
            setFlag(FH, (res & 0x08) != 0 || (old & 0x08) != 0);
            setFlag(FV, res == 0x80);
            setFlag(FN, (res & 0x80) != 0);
            setFlag(FZ, res == 0);
            setFlag(FS, flag(FN) ^ flag(FV));
            return 1;
          }
          case 0x2:  // SWAP
            res = (uint8_t)((mem_[d] >> 4) | (mem_[d] << 4));
            mem_[d] = res;
            return 1;
          case 0x3:  // INC
            res = (uint8_t)(mem_[d] + 1);
            mem_[d] = res;
            setFlag(FV, mem_[d] == 0x80);
            setFlag(FN, (res & 0x80) != 0);
            setFlag(FZ, res == 0);
            setFlag(FS, flag(FN) ^ flag(FV));
            return 1;
          case 0x5:  // ASR
            setFlag(FC, (mem_[d] & 0x01) != 0);
            res = (uint8_t)((mem_[d] >> 1) | (mem_[d] & 0x80));
            mem_[d] = res;
            setFlag(FN, (res & 0x80) != 0);
            setFlag(FZ, res == 0);
            setFlag(FV, flag(FN) ^ flag(FC));
            setFlag(FS, flag(FN) ^ flag(FV));
            return 1;
          case 0x6:  // LSR
            setFlag(FC, (mem_[d] & 0x01) != 0);
            res = (uint8_t)(mem_[d] >> 1);
            mem_[d] = res;
            setFlag(FN, false);
            setFlag(FZ, res == 0);
            setFlag(FV, flag(FC));
            setFlag(FS, flag(FV));
            return 1;
          case 0x7: {  // ROR
            const bool oldC = flag(FC);
            setFlag(FC, (mem_[d] & 0x01) != 0);
            res = (uint8_t)((mem_[d] >> 1) | (oldC ? 0x80 : 0));
            mem_[d] = res;
            setFlag(FN, (res & 0x80) != 0);
            setFlag(FZ, res == 0);
            setFlag(FV, flag(FN) ^ flag(FC));
            setFlag(FS, flag(FN) ^ flag(FV));
            return 1;
          }
          case 0xA:  // DEC
            res = (uint8_t)(mem_[d] - 1);
            mem_[d] = res;
            setFlag(FV, res == 0x7F);
            setFlag(FN, (res & 0x80) != 0);
            setFlag(FZ, res == 0);
            setFlag(FS, flag(FN) ^ flag(FV));
            return 1;
          default:
            return 1;
        }
      }
      switch (op) {
        // Indirect jumps and calls use a word address in Z (PC = Z * 2).
        case 0x9409:  // IJMP
        case 0x9419:  // EIJMP
          pc_ = (uint16_t)(ptrZ() * 2);
          return 2;
        case 0x9509:  // ICALL
        case 0x9519:  // EICALL
          pushPc(pc_);
          pc_ = (uint16_t)(ptrZ() * 2);
          return op == 0x9519 ? 4 : 3;
        case 0x9508:  // RET
          pc_ = popPc();
          return 4;
        case 0x9518:  // RETI
          pc_ = popPc();
          setFlag(FI, true);
          return 4;
        case 0x95C8:  // LPM r0, Z
        case 0x95D8:  // ELPM r0, Z
          mem_[0] = fetch8(ptrZ());
          return 3;
        // SLEEP, BREAK, WDR, SPM: nothing to model, but they take one cycle.
        case 0x9588:
        case 0x9598:
        case 0x95A8:
        case 0x95E8:
        case 0x95F8:
        default:
          return 1;
      }
    }
    case 0xB: {  // IN / OUT
      const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
      const uint8_t a = (uint8_t)(((op >> 5) & 0x30) | (op & 0x0F));
      if (op & 0x0800) {
        ioWrite((uint8_t)(a + 0x20), mem_[d]);
        return 1;
      }
      mem_[d] = ioRead((uint8_t)(a + 0x20));
      return 1;
    }
    case 0xC: {  // RJMP
      pc_ = (uint16_t)(pc_ + jumpOffset(op) * 2);
      return 2;
    }
    case 0xD: {  // RCALL
      pushPc(pc_);
      pc_ = (uint16_t)(pc_ + jumpOffset(op) * 2);
      return 3;
    }
    case 0xE: {  // LDI
      const uint8_t d = (uint8_t)(16 + ((op >> 4) & 0x0F));
      mem_[d] = (uint8_t)(((op >> 4) & 0xF0) | (op & 0x0F));
      return 1;
    }
    case 0xF: {
      const uint8_t d = (uint8_t)((op >> 4) & 0x1F);
      const uint8_t bit = (uint8_t)(op & 0x07);
      if ((op & 0xFC00) == 0xF000 || (op & 0xFC00) == 0xF400) {  // BRBS / BRBC
        const bool wantSet = (op & 0xFC00) == 0xF000;
        if (flag(bit) == wantSet) {
          int16_t k = (int16_t)((op >> 3) & 0x7F);  // branch offset in words
          if (k & 0x40) k = (int16_t)(k - 0x80);
          pc_ = (uint16_t)(pc_ + k * 2);
          return 2;
        }
        return 1;
      }
      if ((op & 0xFE08) == 0xF800) {  // BLD
        if (flag(FT)) mem_[d] |= (uint8_t)(1u << bit);
        else mem_[d] &= (uint8_t)~(1u << bit);
        return 1;
      }
      if ((op & 0xFE08) == 0xFA00) {  // BST
        setFlag(FT, (mem_[d] >> bit) & 1);
        return 1;
      }
      if ((op & 0xFE08) == 0xFC00 || (op & 0xFE08) == 0xFE00) {  // SBRC / SBRS
        const bool set = (mem_[d] >> bit) & 1;
        const bool wantSet = (op & 0xFE08) == 0xFE00;
        return (set == wantSet) ? skipInstruction() : 1;
      }
      return 1;
    }
    default:
      return 1;
  }
}

}  // namespace abe
