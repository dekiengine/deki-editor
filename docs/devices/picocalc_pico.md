A pocket computer with a 320 x 320 screen and a full keyboard, on a Raspberry Pi Pico. Provided by ClockworkPi.

## Status

- **Works:** screen, keyboard, both backlights, battery reading, SD card.
- **Not yet:** the engine's sound (`deki-audio`), the 8 MB PSRAM, and the keys listed under Controls.

## First build

- It runs on the Pico (RP2040) the PicoCalc ships with, or a Pico H. Pico 2, Pico 2 W and Luckfox Lyra do not run Deki yet.
- Windows x86_64 only for now.
- Install CMake, Ninja and GCC 16 or newer yourself. The Build panel's **Install** gets the Arm toolchain, the Pico SDK and picotool.

## Install

The PicoCalc starts in a boot menu that loads programs from its SD card.

1. **Build** makes `DekiGame.bin`.
2. Copy it into the `firmware` folder on the SD card.
3. Turn the PicoCalc on and choose it in the menu.

## Controls

The keyboard arrives like a desktop keyboard: a key is down from press to release.

| On the PicoCalc | In your game |
| --- | --- |
| Arrows | Arrow keys |
| Enter, Esc, Backspace, Tab, Del | The same keys |
| Letters, digits, symbols | Their keys, with the character typed (`InputEvent::character`) |

Not reported yet: F1 to F10, Shift, Ctrl, Alt, Sym, Home, End, Page Up, Page Down, Insert and Caps Lock. [Input](input.md) has no key for them.

## Backlights and battery

```cpp
#include "PicoCalc.h"

DekiClockworkPi::PicoCalc::SetScreenBacklight(128);   // 16 to 240, in steps of 16
DekiClockworkPi::PicoCalc::SetKeyboardBacklight(0);   // off, up to 224 in steps of 32
int percent = DekiClockworkPi::PicoCalc::GetBatteryPercent();  // -1 when unknown
bool charging = DekiClockworkPi::PicoCalc::IsCharging();
DekiClockworkPi::PicoCalc::PowerOff(6);               // off after 6 seconds
```

**PicoCalc Setup** in the boot scene sets both backlights when the game starts.

## Tips

- The Pico has 264 KB of RAM. Frames go out a strip of rows at a time, and only changed rows are sent. A 3D dungeon crawler runs at 32 frames a second.
- Game data is read-only, in flash as `F:/`. Keep saves on the SD card, `S:/`. Cards must be FAT32 or FAT16, not exFAT (most cards over 32 GB).
- The build output shows the program and data sizes and how much of the 2 MB flash is left.
- Turn the PicoCalc on from its batteries before plugging in USB, or the battery reads as unknown.
- The log comes out of the Pico's USB serial port and its UART.
- `PicoCalcSpeaker.h` plays samples your game makes, on GPIO 26 and 27, until the engine's sound runs here.

## From ClockworkPi

- [Wiki](https://github.com/clockworkpi/PicoCalc/wiki)
- [Assembly guide, schematics and firmware](https://github.com/clockworkpi/PicoCalc)
- [Forum](https://forum.clockworkpi.com/)

## Pins

| Part | Pins |
| --- | --- |
| Display SPI bus (spi1) | SCK 10, MOSI 11, MISO 12 |
| Display (ST7365P, driven as an ILI9488) | CS 13, DC 14, RST 15 |
| I2C bus (i2c1), 10 kHz | SDA 6, SCL 7 |
| Keyboard, backlights, battery | Keyboard controller at 0x1F |
| SD card SPI bus (spi0) | SCK 18, MOSI 19, MISO 16, CS 17, card detect 22 |
| Speakers | GPIO 26, 27 |
