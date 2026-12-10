// Command line runner for the Arduboy emulator core.
// It runs a ROM headless and can dump frames as PPM images, which makes it
// possible to check the emulator without a screen.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "machine.h"
#include "rom.h"

namespace {

const double kCpuHz = 16000000.0;
const uint64_t kCyclesPerFrame = 266667;  // 16 MHz / 60 fps

uint8_t maskFromName(const std::string& name) {
  if (name == "UP") return abe::BTN_UP;
  if (name == "DOWN") return abe::BTN_DOWN;
  if (name == "LEFT") return abe::BTN_LEFT;
  if (name == "RIGHT") return abe::BTN_RIGHT;
  if (name == "A") return abe::BTN_A;
  if (name == "B") return abe::BTN_B;
  return 0;
}

uint8_t parseMask(const std::string& text) {
  uint8_t mask = 0;
  size_t start = 0;
  while (start <= text.size()) {
    const size_t plus = text.find('+', start);
    const std::string part = text.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
    if (!part.empty()) mask |= maskFromName(part);
    if (plus == std::string::npos) break;
    start = plus + 1;
  }
  return mask;
}

struct KeyEvent {
  int frame;
  uint8_t mask;
};

bool parseKeys(const std::string& spec, std::vector<KeyEvent>& out) {
  size_t start = 0;
  while (start < spec.size()) {
    size_t end = spec.find(';', start);
    if (end == std::string::npos) end = spec.size();
    const std::string item = spec.substr(start, end - start);
    if (!item.empty()) {
      const size_t colon = item.find(':');
      if (colon == std::string::npos) return false;
      KeyEvent ev;
      ev.frame = atoi(item.substr(0, colon).c_str());
      ev.mask = parseMask(item.substr(colon + 1));
      out.push_back(ev);
    }
    start = end + 1;
  }
  return true;
}

void writePpm(const std::string& path, const uint8_t* rgb, int scale) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return;
  const int w = 128 * scale, h = 64 * scale;
  fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const uint8_t v = rgb[(y / scale) * 128 + (x / scale)];
      fputc(v, f);
      fputc(v, f);
      fputc(v, f);
    }
  }
  fclose(f);
}

// Games push the frame byte by byte. Wait until the screen update stops so a
// dumped image shows one whole frame instead of a half updated one.
void settleOled(abe::Machine& machine) {
  uint32_t last = machine.oledWrites();
  uint64_t lastChange = machine.cycles();
  for (int i = 0; i < 800; i++) {
    machine.runCycles(256);
    if (machine.oledWrites() != last) {
      last = machine.oledWrites();
      lastChange = machine.cycles();
    } else if (machine.cycles() - lastChange > 8192) {
      return;
    }
  }
}

// The Arduboy speaker is sampled with a mono WAV file. The emulator is stepped
// once per sample so the pin level is the real one, not a guess.
const int kSampleRate = 22050;
const uint64_t kCyclesPerSample = (uint64_t)(kCpuHz / kSampleRate + 0.5);

struct Audio {
  std::vector<int16_t> samples;

  void sample(const abe::Machine& machine) {
    samples.push_back(machine.speakerLevel() ? 8000 : -8000);
  }
};

void writeWav(const std::string& path, const std::vector<int16_t>& samples) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return;
  const uint32_t dataBytes = (uint32_t)(samples.size() * 2);
  const uint32_t rate = 22050;
  fwrite("RIFF", 1, 4, f);
  const uint32_t riffSize = 36 + dataBytes;
  fwrite(&riffSize, 4, 1, f);
  fwrite("WAVEfmt ", 1, 8, f);
  const uint32_t fmtSize = 16, fmt = 1, byteRate = rate * 2;
  const uint16_t channels = 1, bits = 16, blockAlign = 2;
  fwrite(&fmtSize, 4, 1, f);
  fwrite(&fmt, 4, 1, f);
  fwrite(&channels, 2, 1, f);
  fwrite(&rate, 4, 1, f);
  fwrite(&byteRate, 4, 1, f);
  fwrite(&blockAlign, 2, 1, f);
  fwrite(&bits, 2, 1, f);
  fwrite("data", 1, 4, f);
  fwrite(&dataBytes, 4, 1, f);
  fwrite(samples.data(), 1, dataBytes, f);
  fclose(f);
  printf("wrote %s (%u samples)\n", path.c_str(), (unsigned)samples.size());
}

void usage() {
  printf(
      "usage: arduboy-emu <rom.hex|rom.arduboy|rom.bin> [options]\n"
      "  --frames N        number of 60 Hz frames to run (default 120)\n"
      "  --dump F[,F...]   write PPM frames at these frame numbers\n"
      "  --out DIR         directory for PPM files (default .)\n"
      "  --scale N         PPM scale factor (default 1)\n"
      "  --keys SPEC       button script, e.g. \"20:UP;30:UP+A;40:\"\n"
      "                    (buttons held from that frame until the next entry)\n"
      "  --eeprom FILE     load EEPROM at start, save it if the game wrote\n"
      "  --wav FILE        write the speaker output as a 22 kHz WAV file\n"
      "  --bench SECONDS   measure emulation speed instead of running frames\n");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    usage();
    return 2;
  }

  const char* romPath = argv[1];
  int frames = 120;
  int scale = 1;
  std::string outDir = ".";
  std::string eepromPath;
  std::string wavPath;
  std::string keySpec;
  std::vector<int> dumpFrames;
  double benchSeconds = 0;

  for (int i = 2; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--frames" && i + 1 < argc) frames = atoi(argv[++i]);
    else if (arg == "--out" && i + 1 < argc) outDir = argv[++i];
    else if (arg == "--scale" && i + 1 < argc) scale = atoi(argv[++i]);
    else if (arg == "--keys" && i + 1 < argc) keySpec = argv[++i];
    else if (arg == "--eeprom" && i + 1 < argc) eepromPath = argv[++i];
    else if (arg == "--wav" && i + 1 < argc) wavPath = argv[++i];
    else if (arg == "--bench" && i + 1 < argc) benchSeconds = atof(argv[++i]);
    else if (arg == "--dump" && i + 1 < argc) {
      const char* p = argv[++i];
      while (*p) {
        dumpFrames.push_back(atoi(p));
        const char* comma = strchr(p, ',');
        if (!comma) break;
        p = comma + 1;
      }
    } else {
      fprintf(stderr, "unknown option: %s\n", arg.c_str());
      usage();
      return 2;
    }
  }

  abe::Machine machine;
  uint8_t image[abe::Machine::kFlashSize];
  memset(image, 0xFF, sizeof(image));
  size_t loaded = 0;
  if (!abe::loadRomFile(romPath, image, sizeof(image), &loaded)) {
    fprintf(stderr, "cannot load ROM: %s\n", romPath);
    return 1;
  }
  machine.loadImage(image, loaded);
  printf("ROM %s: %zu bytes\n", romPath, loaded);

  if (!eepromPath.empty()) {
    FILE* f = fopen(eepromPath.c_str(), "rb");
    if (f) {
      uint8_t buf[abe::Machine::kEepromSize];
      const size_t got = fread(buf, 1, sizeof(buf), f);
      machine.loadEeprom(buf, got);
      fclose(f);
      printf("EEPROM loaded: %zu bytes\n", got);
    }
  }

  std::vector<KeyEvent> keys;
  if (!keySpec.empty() && !parseKeys(keySpec, keys)) {
    fprintf(stderr, "bad --keys value\n");
    return 2;
  }

  if (benchSeconds > 0) {
    const uint64_t startCycle = machine.cycles();
    const int loops = (int)(benchSeconds * 60);
    for (int i = 0; i < loops; i++) machine.runCycles(kCyclesPerFrame);
    const uint64_t emulated = machine.cycles() - startCycle;
    printf("emulated %.1f MHz (%.0f frames/s at 16 MHz), PC=0x%04X\n",
           (double)emulated / benchSeconds / 1e6,
           (double)emulated / benchSeconds / kCpuHz * 60.0, machine.pc());
    return 0;
  }

  uint8_t running = 0;
  size_t nextKey = 0;
  Audio audio;
  for (int frame = 0; frame <= frames; frame++) {
    while (nextKey < keys.size() && keys[nextKey].frame <= frame) {
      running = keys[nextKey].mask;
      nextKey++;
    }
    machine.setButtons(running);
    if (wavPath.empty()) {
      machine.runCycles(kCyclesPerFrame);
    } else {
      // One emulator step and one sample at a time, so the wave is exact.
      const uint64_t end = machine.cycles() + kCyclesPerFrame;
      while (machine.cycles() < end) {
        machine.runCycles(kCyclesPerSample);
        audio.sample(machine);
      }
    }

    for (size_t d = 0; d < dumpFrames.size(); d++) {
      if (dumpFrames[d] == frame) {
        settleOled(machine);
        uint8_t pixels[abe::Machine::kScreenW * abe::Machine::kScreenH];
        machine.render(pixels);
        char name[512];
        snprintf(name, sizeof(name), "%s/frame_%05d.ppm", outDir.c_str(), frame);
        writePpm(name, pixels, scale);
        printf("wrote %s\n", name);
      }
    }
  }

  uint8_t pixels[abe::Machine::kScreenW * abe::Machine::kScreenH];
  machine.render(pixels);
  int lit = 0;
  for (int i = 0; i < abe::Machine::kScreenW * abe::Machine::kScreenH; i++) lit += pixels[i] ? 1 : 0;
  printf("done: %d frames, PC=0x%04X, display=%s, lit pixels=%d, speaker edges=%u\n",
         frames + 1, machine.pc(), machine.displayOn() ? "on" : "off", lit,
         (unsigned)machine.speakerEdges());

  if (!wavPath.empty()) writeWav(wavPath, audio.samples);

  if (!eepromPath.empty() && machine.eepromDirty()) {
    FILE* f = fopen(eepromPath.c_str(), "wb");
    if (f) {
      fwrite(machine.eeprom(), 1, abe::Machine::kEepromSize, f);
      fclose(f);
      printf("EEPROM saved\n");
    }
  }
  return 0;
}
