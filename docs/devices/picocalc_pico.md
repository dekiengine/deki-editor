A pocket computer with a 320 x 320 screen and a full keyboard, built around a Raspberry Pi Pico. Your game and its data become one `.uf2` file on the Pico. The PicoCalc was provided by ClockworkPi.

## What you need

- A PicoCalc with the Raspberry Pi Pico (RP2040) it ships with, a Pico or a Pico H. Other modules in its socket (Pico 2, Pico 2 W, Luckfox Lyra) do not run Deki yet.
- A micro-USB cable that carries data, to the Pico's port.
- A Windows x86_64 computer: the Pico's compiler is only pinned for it so far.
- CMake, Ninja and GCC 16 or newer for your computer, installed yourself. The Build panel's **Install** downloads the rest and checks each file: the Arm GNU Toolchain, the Pico SDK and picotool.

## The first time

1. Install `deki-clockworkpi-boards` and choose **ClockworkPi PicoCalc (Pico)** in the Build panel, as above.
2. Press **Install** for anything the Build panel lists as missing.
3. Put the Pico in BOOTSEL mode: hold its BOOTSEL button while plugging the cable in. A drive called `RPI-RP2` appears on your computer.
4. Choose that drive in the list of targets and press **Build & Flash**. The `.uf2` is copied onto the drive, and the Pico restarts into your game.

After that, leave the cable in. The running game shows up as a serial port in the list of targets; flashing to it restarts the Pico in BOOTSEL mode by itself and flashes it the same way.

## What is set up for you

Screen, keyboard, both backlights, battery reading and the SD card.

Not set up yet: the engine's sound (`deki-audio`), the 8 MB PSRAM on the mainboard, and the keys listed below as not reported.

## Keys

The keyboard arrives in your game like a desktop keyboard's: a key is down from its press until its release.

| On the PicoCalc | In your game |
| --- | --- |
| Arrows | Arrow keys |
| Enter, Esc, Backspace, Tab, Del | The same keys |
| Letters, digits, symbols | Their keys, with what they typed: `A` with Shift, `a` without (`InputEvent::character`) |

F1 to F10, Shift, Ctrl, Alt, Sym, Home, End, Page Up, Page Down, Insert and Caps Lock are not reported yet: [Input](input.md) has no key for them.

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

## Good to know

- The Pico has 264 KB of RAM and no other memory Deki can use. A full frame would take 200 KB, so frames are drawn and sent a strip of rows at a time, and only the rows that changed are sent. A 3D dungeon crawler runs at 32 frames a second.
- The game's data is in the Pico's flash as `F:/`, which cannot be written. Keep saves on the SD card, `S:/`. Cards must be FAT32 or FAT16; exFAT (most cards over 32 GB) is not read.
- The build output says how big the program and the data are, and how much of the 2 MB flash is left.
- Turn the PicoCalc on from its batteries before plugging the cable in, or the battery reads as unknown.
- The game's log comes out of the Pico's USB serial port and its UART.
- `PicoCalcSpeaker.h` plays samples your game makes itself, on GPIO 26 and 27, until the engine's sound runs here.

## From ClockworkPi

- [The PicoCalc wiki](https://github.com/clockworkpi/PicoCalc/wiki)
- [Assembly guide, schematics and firmware](https://github.com/clockworkpi/PicoCalc)
- [The ClockworkPi forum](https://forum.clockworkpi.com/)

## Pins

| Part | Pins |
| --- | --- |
| Display SPI bus (spi1) | SCK 10, MOSI 11, MISO 12 |
| Display (ST7365P, driven as an ILI9488) | CS 13, DC 14, RST 15 |
| I2C bus (i2c1), 10 kHz | SDA 6, SCL 7 |
| Keyboard, backlights, battery | Keyboard controller at 0x1F |
| SD card SPI bus (spi0) | SCK 18, MOSI 19, MISO 16, CS 17, card detect 22 |
| Speakers | GPIO 26, 27 |
