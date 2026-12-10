# Meowbit용 Arduboy 에뮬레이터

Meowbit(STM32F401RE, 160x128 ST7735 TFT)에서 Arduboy 게임을 실행합니다.
Arduboy(ATmega32u4, 128x64 OLED)를 소프트웨어로 흉내 냅니다: AVR 명령어
인터프리터 + SSD1306 OLED + 버튼 + 타이머 0/1/3 + EEPROM.

게임 ROM은 펌웨어에 넣습니다. SD 카드는 쓰지 않습니다.

## 폴더

| 경로 | 내용 |
| --- | --- |
| `src/machine.*` | AVR 코어, OLED/버튼/타이머 모델 |
| `src/rom.*` | HEX / `.arduboy` / `.bin` 로더 (호스트 전용) |
| `src/host.cpp` | PC에서 ROM을 돌리는 도구 (PPM 캡처, 키 입력, 벤치) |
| `meowbit/` | Meowbit 펌웨어 (startup, 링커 스크립트, TFT/버튼 코드) |
| `tools/embed_rom.py` | ROM을 C 배열로 바꿈 |
| `tools/ppm2png.py` | PPM 프레임을 PNG로 바꿈 |
| `roms/` | Arduboy2로 만든 데모 ROM과 빌드 스크립트 |
| `web/` | HEX를 펌웨어로 바꾸는 브라우저 도구 |
| `tests/` | 코어 테스트 |

## PC에서 실행

```sh
make
make test                                  # 코어 테스트 + 데모 ROM 스모크 테스트
./build/arduboy-emu roms/demo.hex --frames 400 --dump 400 --out /tmp/frames
python3 tools/ppm2png.py /tmp/frames/frame_00400.ppm /tmp/frames/demo.png
```

옵션:

```
--frames N        실행할 60Hz 프레임 수 (기본 120)
--dump F[,F...]   해당 프레임을 PPM으로 저장
--out DIR         PPM 저장 폴더
--scale N         PPM 확대 비율
--keys "20:UP;30:A+LEFT;40:"   프레임별 버튼 (누르고 있는 동안 유지)
--eeprom FILE     EEPROM을 파일에서 읽고/저장
--wav FILE        스피커 소리를 22kHz WAV로 저장
--bench           초당 에뮬레이션 사이클 출력
```

## ROM 넣기

지원 형식: Intel HEX, 예전 256바이트 헤더 `.arduboy`, raw `.bin`
(모두 32KB 이하).

최근 Arduboy 도구로 저장한 `.arduboy`는 ZIP 파일입니다. 이 에뮬레이터는
ZIP을 풀지 못하므로, 먼저 HEX로 내보낸 뒤 넣으세요. 대부분의 배포 게임은
이미 `game.hex`를 같이 제공합니다.

### 브라우저 도구 (컴파일 없이)

`web/index.html`을 열고 게임 파일을 넣으면 바로 굽는 `.uf2`가 나옵니다.
게임은 펌웨어 안의 고정된 ROM 자리(`meowbit/rom_slot.h`)에 들어갑니다.

```sh
python3 -m http.server -d web 8000
# 브라우저에서 http://localhost:8000
```

이 페이지는 펌웨어 템플릿(`web/arduboy-template.bin`)을 읽습니다.
펌웨어를 다시 만들었으면 `make -C meowbit template`로 템플릿을 갱신하세요.

같은 일을 명령줄에서 하려면:

```sh
make -C meowbit                                  # 게임 없는 펌웨어
python3 tools/patch_rom.py game.hex arduboy-meowbit.bin
python3 tools/bin2uf2.py arduboy-meowbit.bin arduboy.uf2
```

## Meowbit 펌웨어 빌드

arm-none-eabi-gcc(10 이상)와 python3가 필요합니다.

```sh
make -C meowbit ROM=game.hex
# 결과: meowbit/build/arduboy-meowbit.uf2 (굽는 파일)
#       meowbit/build/arduboy-meowbit.bin, .elf
```

굽는 방법:

- Meowbit를 USB로 연결하고 리셋 버튼을 누르면 드라이브(`ARCADE-F4`)가
  나타납니다. 그 드라이브에 만든 `.uf2` 파일을 복사합니다.
- **Meowbit 부트로더는 `.uf2`만 받습니다. `.bin`을 복사해도 인식하지
  않습니다.**
- 디버거가 있으면 `pyocd flash -t stm32f401re meowbit/build/arduboy-meowbit.elf`

펌웨어는 0x08010000에 둡니다. 앞쪽 64KB는 부트로더 자리라서, 그 곳에
굽으면 드라이브가 사라집니다.

## 소리

Arduboy의 스피커 핀(5번 = PC6, 13번 = PC7)을 흉내 냅니다. 게임이 그 핀을
토글하면 코어가 마지막 두 번의 간격을 기록합니다. Arduino의 `tone()`과
ArduboyTones가 이 방식을 씁니다.

Meowbit에서 그 주파수를 PB8의 패시브 부저로 냅니다(TIM4 채널 3, PWM).
PC에서는 `--wav`로 소리를 파일로 들어 볼 수 있습니다.

에뮬레이터가 실기보다 느리기 때문에 음높이는 맞지만 음의 길이는 늘어납니다.

## Meowbit에서의 속도 (계산값)

60fps 한 프레임은 AVR 16MHz에서 266,667 사이클입니다. 데모 ROM을 PC에서
돌려 세어 보니 이 시간에 AVR 명령어 약 167,000개를 실행합니다.

Cortex-M4(84MHz)에서 인터프리터 한 명령어 처리 비용을 20~35 사이클로
가정하면:

```
프레임당 비용 = 167,000 × 20~35 = 3.3M~5.9M 사이클
프레임당 시간  = 40~70 ms   (84MHz 기준)
예상 속도     = 14~25 fps
```

즉 **60fps보다 느리고, 대략 14~25fps**로 보입니다. 이 값은 계산값이며
실기에서 측정한 값은 아닙니다. (속도 향상 후 PC에서 스텝당 17.7ns →
7.8ns, 2.3배 빨라진 것을 확인했습니다.)

그래서 펌웨어에 두 가지를 넣었습니다.

1. **프레임 스킵**: 한 프레임을 에뮬레이션하는 데 16.7ms(1,400,000
   사이클)보다 오래 걸리면, 화면 전송을 2~3프레임에 한 번만 합니다.
   느린 게임에서 화면 전송(약 12.5ms)이 지연을 더하지 않습니다.
2. **바뀐 부분만 전송**: 화면 8픽셀 띠(128×8)마다 이전 프레임과 비교해,
   바뀐 띠만 보냅니다. 정지 화면이 많으면 SPI 시간이 크게 줄어듭니다.

더 빠르게 하려면 `meowbit/main.cpp`의 AVR 명령어 처리 루프를 더 다듬거나,
SPI 클럭을 올리면 됩니다(패널 한계 약 15MHz).

## 화면 방향 확인 (테스트 화면)

전원을 켜면 약 1.2초 동안 색 테스트 화면이 나옵니다.

| 위치 | 색 |
| --- | --- |
| 왼쪽 위 | 빨강 |
| 오른쪽 위 | 초록 |
| 왼쪽 아래 | 파랑 |
| 오른쪽 아래 | 흰색 |
| 위쪽 띠 | 노랑 |
| 왼쪽 띠 | 청록 |

이 배치와 다르면 화면이 돌아갔거나 뒤집힌 것입니다.
`meowbit/main.cpp`의 `kMadctl`을 `0xC8`, `0xA8`, `0x68`, `0x08` 중에서
바꿔 보세요.

## 버튼

| Meowbit | Arduboy |
| --- | --- |
| 방향키 | UP / DOWN / LEFT / RIGHT |
| A | A |
| B | B |
| MENU | 게임 리셋 |

## Meowbit 핀

| 기능 | 핀 |
| --- | --- |
| TFT SCK | PB13 (SPI2) |
| TFT MOSI | PB15 (SPI2) |
| TFT CS | PB12 |
| TFT DC | PA8 |
| TFT RST | PB10 |
| 백라이트 | PB3 |
| A / RIGHT | PB9 / PB2 |
| B | PC3 |
| UP / DOWN / LEFT | PA6 / PA5 / PA7 |
| MENU | PC15 |

## 실제 게임 테스트

Arduboy 게임 19개를 내려받아 400프레임씩 PC에서 실행했습니다.
Helii, Jet Pac, ArduIndy, Choplifter, Siege, Pyoro, Mazogs, Cascade Path,
Arduboy3D, 1943, Armageddon, TheQuestForTruth, FirePanic, Star Honor,
selfdestructmessage, Starduino, 101 Starships, Tris, Arcodia.

모든 게임이 부팅해 타이틀 화면을 그렸고, 버튼을 누르면 시작 메뉴와
게임 화면으로 넘어갔습니다. 끝까지 플레이해 본 게임은 없습니다.

이 테스트에서 찾아서 고친 것:

- USB PLL 대기(`PLLCSR`의 `PLOCK`)를 흜내지 않아 일부 게임이 부팅 중
  멈추던 문제
- `SPIF` 플래그를 `SPSR` 읽기만으로 지우던 문제 (실제 칩은 `SPSR` 다음
  `SPDR`을 읽어야 지워짐). 자체 SPI 코드를 쓰는 게임이 멈추던 문제

## 한계

- 소리는 한 주파수씩만 냅니다 (화음 없음)
- SD 카드 로딩 없음 (ROM은 펌웨어에 포함)
- EEPROM은 RAM에만 있어 전원을 끄면 게임 저장이 사라짐
- `.arduboy` ZIP 형식 미지원 (HEX로 변환 필요)
- 속도: 60fps보다 느립니다. 위 계산으로 14~25fps 정도이며, 실기 측정값은
  아닙니다. 프레임 스킵으로 화면이 2~3프레임에 한 번 갱신될 수 있습니다.

## 데모 ROM 다시 빌드

Arduino AVR 코어와 Arduboy2 라이브러리가 있으면:

```sh
ARDUINO_CORE=~/ArduinoCore-avr ARDUBOY2=~/Arduboy2 \
PATH=<avr-gcc 폴더>/bin:$PATH sh roms/build.sh
```
