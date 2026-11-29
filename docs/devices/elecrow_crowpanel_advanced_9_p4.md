A 9-inch 1024 x 600 touch panel on the ESP32-P4, with 32 MB of PSRAM and Wi-Fi through an ESP32-C6. Support is experimental: the display, touch and Wi-Fi work. The CrowPanel was provided by Elecrow.

## What you need

- A CrowPanel Advanced 9" ESP32-P4.
- A USB-C cable that carries data, to the board's serial port (UART0, through its CH340 chip). The game is flashed and its log is read through it.
- The Build panel's **Install** downloads the ESP-IDF toolchain for you.

## The first time

1. Install `deki-elecrow-boards` and choose **Elecrow CrowPanel Advanced 9" (ESP32-P4)** in the Build panel, as above.
2. Press **Install** for anything the Build panel lists as missing.
3. Plug the board in. Its serial port appears in the list of targets; choose it.
4. Press **Build & Flash**. The first build also compiles ESP-IDF, so it takes longer than the ones after it.

If no port appears, Windows needs the driver for the CH340, from WCH.

## What is set up for you

Display, backlight, touch and Wi-Fi.

Not set up yet: the SD card, sound (the speaker amplifier and the microphone), Bluetooth, the wireless module slot and battery reading.

## Good to know

- The panel refreshes 56 times a second, so 56 frames a second is the most a game shows. The starter scene's full-screen gradient reaches it.
- Frames are drawn a strip at a time in the chip's internal RAM and copied into the frame buffer in PSRAM while the next strip is drawn. The strips' height is the project's **Rendering** setting: 20 rows draws as fast here as the default 40 and leaves 83 KB more internal RAM for your game.
- Wi-Fi works through `deki-wifi`, the same as on any other board. The ESP32-C6 is reached over SDIO with the firmware it ships with. A scan takes about 2.5 seconds, and the link uses about 114 KB of internal RAM. A game that does not use Wi-Fi leaves the C6 alone.
- The build is for chip revisions before 3.0, as Elecrow's own firmware is; the flash log names your chip's revision. On a revision 3 chip, take `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` out of the sdkconfig list in your copy of the platform; it can then run at 400 MHz instead of 360.

## From Elecrow

- [Elecrow's wiki for the board](https://www.elecrow.com/wiki/CrowPanel_Advanced_9inch_ESP32-P4_HMI_AI_Display_1024x600_IPS.html)
- [Elecrow's examples and schematics](https://github.com/Elecrow-RD/CrowPanel-Advanced-9inch-ESP32-P4-HMI-AI-Display-1024x600-IPS-Touch-Screen)

## Pins

| Part | Pins |
| --- | --- |
| Display (EK79007) | MIPI-DSI, 2 lanes; its PHY is powered by LDO channel 3 at 2.5 V, the panel by LDO channel 4 at 3.3 V |
| Backlight | GPIO 31, PWM at 30 kHz |
| I2C bus (port 0) | SDA 45, SCL 46 |
| Touch (GT911) | Address 0x5D, interrupt 42, reset 40 |
| Wi-Fi (ESP32-C6 over SDIO) | CMD 19, CLK 18, D0 17, D1 16, D2 15, D3 14, enable 32 |
