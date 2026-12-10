// Focused tests for the Arduboy emulator core.
// Build and run with: make test
#include <stdio.h>
#include <string.h>

#include "machine.h"
#include "rom.h"

namespace {

int gFailures = 0;
int gChecks = 0;

void check(bool ok, const char* what) {
  gChecks++;
  if (!ok) {
    gFailures++;
    printf("FAIL: %s\n", what);
  }
}

// Load a hand assembled program at address 0 and run it.
void runProgram(abe::Machine& m, const uint16_t* words, size_t count, uint64_t cycles) {
  uint8_t image[abe::Machine::kFlashSize];
  memset(image, 0xFF, sizeof(image));
  for (size_t i = 0; i < count; i++) {
    image[i * 2] = (uint8_t)(words[i] & 0xFF);
    image[i * 2 + 1] = (uint8_t)(words[i] >> 8);
  }
  m.loadImage(image, sizeof(image));
  m.reset();
  m.runCycles(cycles);
}

void testMul() {
  // ldi r16,5 ; ldi r17,3 ; mul r16,r17 ; sts 0x0200,r0 ; rjmp .
  const uint16_t prog[] = {0xE005, 0xE013, 0x9F01, 0x9200, 0x0200, 0xCFFF};
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 200);
  check(m.peek(0x0200) == 15, "MUL 5*3 stores 15");
}

// FMULS shifts the product left, MULSU does not.
void testFractionalMultiply() {
  const uint16_t fmuls[] = {0xE400, 0xE410,        // ldi r16,0x40 ; ldi r17,0x40
                            0x0381,                // fmuls r16,r17
                            0x9200, 0x0200,        // sts 0x0200,r0
                            0x9210, 0x0201,        // sts 0x0201,r1
                            0xCFFF};
  abe::Machine m;
  runProgram(m, fmuls, sizeof(fmuls) / sizeof(fmuls[0]), 200);
  check(m.peek(0x0200) == 0x00 && m.peek(0x0201) == 0x20, "FMULS 64*64 shifted");

  const uint16_t mulsu[] = {0xE400, 0xE410,        // ldi r16,0x40 ; ldi r17,0x40
                            0x0301,                // mulsu r16,r17
                            0x9200, 0x0200,        // sts 0x0200,r0
                            0x9210, 0x0201,        // sts 0x0201,r1
                            0xCFFF};
  runProgram(m, mulsu, sizeof(mulsu) / sizeof(mulsu[0]), 200);
  check(m.peek(0x0200) == 0x00 && m.peek(0x0201) == 0x10, "MULSU 64*64 not shifted");
}

// sbi DDRC,6 ; loop: sbi PORTC,6 ; nop ; cbi PORTC,6 ; nop ; rjmp loop
// One edge every 3 cycles is a square wave of 2.67 MHz.
void testSpeakerEdges() {
  const uint16_t prog[] = {0x9A3E, 0x9A46, 0x0000, 0x9846, 0x0000, 0xCFFB};
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 2000);
  check(m.speakerEdges() == 500, "speaker sees both edges");
  check(m.speakerInterval() == 3, "speaker edge spacing is 3 cycles");
}

// Timer3 in CTC mode (Arduino tone()) must raise OCF3A on the wrap tick.
void testTimer3CompareMatch() {
  const uint16_t prog[] = {0xE000, 0x9300, 0x0099,  // ldi r16,0 ; sts OCR3AH,r16
                           0xE019, 0x9310, 0x0098,  // ldi r17,9 ; sts OCR3AL,r17
                           0xE002, 0x9300, 0x0071,  // ldi r16,2 ; sts TIMSK3,r16
                           0xE009, 0x9300, 0x0091,  // ldi r16,9 ; sts TCCR3B,r16
                           0xCFFF};
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 80);
  check((m.peek(0x38) & 0x02) != 0, "Timer3 CTC sets OCF3A");
}

void testCpcKeepsZeroFlag() {
  // cpi must clear Z, then cpc of equal bytes must not set it again.
  // The store must not run: cpc of equal bytes with Z already clear keeps Z clear.
  const uint16_t prog[] = {0xE001,              // ldi r16,1
                           0xE011,              // ldi r17,1
                           0x3002,              // cpi r16,2  -> Z clear
                           0x0711,              // cpc r17,r17 -> Z must stay clear
                           0xF41A,              // brne +3 (skip the store when Z is clear)
                           0xEA2A,              // ldi r18,0xAA
                           0x9320, 0x0200,      // sts 0x0200,r18
                           0xCFFF};
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 200);
  check(m.peek(0x0200) == 0xAA, "CPC keeps the previous zero flag");
}

void testCallRet() {
  // call sub ; sts 0x0201,r0 ; rjmp . ; sub: ldi r16,0x5A ; sts 0x0202,r16 ; ret
  const uint16_t prog[] = {0x940E, 0x0005,        // call word address 5
                           0x9200, 0x0201,        // sts 0x0201,r0
                           0xCFFF,                // rjmp .
                           0xE50A,                // ldi r16,0x5A
                           0x9300, 0x0202,        // sts 0x0202,r16
                           0x9508};               // ret
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 200);
  check(m.peek(0x0202) == 0x5A, "CALL/RET reach the subroutine");
  check(m.peek(0x0201) == 0x00, "CALL/RET come back to the caller");
}

void testLpm() {
  // ldi r30,0x10 ; ldi r31,0 ; lpm r16,Z ; sts 0x0203,r16 ; rjmp .
  const uint16_t prog[] = {0xE1E0, 0xE0F0, 0x9104, 0x9300, 0x0203, 0xCFFF};
  uint8_t image[abe::Machine::kFlashSize];
  memset(image, 0xFF, sizeof(image));
  for (size_t i = 0; i < sizeof(prog) / sizeof(prog[0]); i++) {
    image[i * 2] = (uint8_t)(prog[i] & 0xFF);
    image[i * 2 + 1] = (uint8_t)(prog[i] >> 8);
  }
  image[0x10] = 0x3C;
  abe::Machine m;
  m.loadImage(image, sizeof(image));
  m.reset();
  m.runCycles(200);
  check(m.peek(0x0203) == 0x3C, "LPM reads program memory");
}

// Games on the Arduboy enable the USB PLL and wait for PLOCK.
void testPllLock() {
  const uint16_t prog[] = {0xB509,        // in r16, PLLCSR
                           0x6002,        // ori r16, 2 (PLLE)
                           0xBD09,        // out PLLCSR, r16
                           0xB509,        // in r16, PLLCSR
                           0xFF00,        // sbrs r16, 0 (PLOCK)
                           0xCFFF,        // rjmp . (fail: hang)
                           0xE727,        // ldi r18, 0x77
                           0x9320, 0x0200,// sts 0x0200, r18
                           0xCFFF};
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 200);
  check(m.peek(0x0200) == 0x77, "PLL reports lock after enable");
}

// SPIF must stay set when SPSR is read twice before SPDR.
void testSpiFlagLatch() {
  const uint16_t prog[] = {0xE580,        // ldi r24, 0x50 (SPE|MSTR)
                           0x9380, 0x004C,// sts SPCR, r24
                           0xEA85,        // ldi r24, 0xA5
                           0x9380, 0x004E,// sts SPDR, r24
                           0xB50D,        // in r16, SPSR
                           0xFF07,        // sbrs r16, 7
                           0xC006,        // rjmp fail
                           0xB51D,        // in r17, SPSR (second read)
                           0xFF17,        // sbrs r17, 7
                           0xC003,        // rjmp fail
                           0xE52A,        // ldi r18, 0x5A
                           0x9320, 0x0200,// sts 0x0200, r18
                           0xCFFF};       // fail: hang
  abe::Machine m;
  runProgram(m, prog, sizeof(prog) / sizeof(prog[0]), 300);
  check(m.peek(0x0200) == 0x5A, "SPIF stays set over two SPSR reads");
}

void testIntelHex() {
  const char* hex =
      ":10000000000102030405060708090A0B0C0D0E0F78\n"
      ":00000001FF\n";
  uint8_t out[64];
  memset(out, 0xEE, sizeof(out));
  size_t high = 0;
  check(abe::parseIntelHex(hex, strlen(hex), out, sizeof(out), &high), "HEX parses");
  check(high == 16, "HEX high water mark");
  bool ok = true;
  for (int i = 0; i < 16; i++) ok = ok && out[i] == (uint8_t)i;
  check(ok, "HEX data bytes");
}

// Runs the bundled Arduboy2 demo ROM for a few seconds and looks for a picture.
void testDemoRom() {
  static uint8_t image[abe::Machine::kFlashSize];
  memset(image, 0xFF, sizeof(image));
  size_t loaded = 0;
  if (!abe::loadRomFile("roms/demo.hex", image, sizeof(image), &loaded)) {
    printf("skip: roms/demo.hex not found\n");
    return;
  }
  abe::Machine m;
  m.loadImage(image, loaded);
  m.reset();
  for (int f = 0; f < 400; f++) {
    m.setButtons(0);
    m.runCycles(266667);
  }
  uint8_t pixels[abe::Machine::kScreenW * abe::Machine::kScreenH];
  m.render(pixels);
  int lit = 0;
  for (int i = 0; i < abe::Machine::kScreenW * abe::Machine::kScreenH; i++) {
    lit += pixels[i] ? 1 : 0;
  }
  check(m.displayOn(), "demo turns the display on");
  check(lit > 300, "demo draws a picture");
}

}  // namespace

int main() {
  testMul();
  testFractionalMultiply();
  testSpeakerEdges();
  testTimer3CompareMatch();
  testCpcKeepsZeroFlag();
  testCallRet();
  testLpm();
  testPllLock();
  testSpiFlagLatch();
  testIntelHex();
  testDemoRom();
  printf("%d checks, %d failures\n", gChecks, gFailures);
  return gFailures == 0 ? 0 : 1;
}
