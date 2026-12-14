A 9-inch 1024 x 600 touch panel on the ESP32-P4, with 32 MB of PSRAM and Wi-Fi through an ESP32-C6. Experimental. Provided by Elecrow.

## Status

- **Works:** display, backlight, touch, Wi-Fi, SD card, speaker.
- **Not yet:** microphone, Bluetooth, the wireless module slot, battery reading.

## First build

- Use a USB-C cable that carries data, on the serial port (UART0, CH340 chip). The game is flashed and logged through it.
- No port in the targets? On Windows, install WCH's CH340 driver.
- The first build also compiles ESP-IDF, so it takes longer.

## Tips

- The panel refreshes 56 times a second, so 56 frames a second is the top.
- Frames are drawn in strips of 20 rows in internal RAM; the board sets that height itself.
- Fades (pictures drawn partly see-through) are drawn by the chip's hardware. A game made mostly of fades is smoother with **Draw On Both Cores** off, in the project's **ESP32** settings.
- The SD card is `S:/`. The board starts without one too.
- Wi-Fi works through `deki-wifi`. A scan takes about 2.5 seconds; the link uses about 114 KB of internal RAM. A game without Wi-Fi leaves the C6 off.
- The build is for chip revisions before 3.0, like Elecrow's firmware; the flash log names yours. On revision 3, remove `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=y` from your platform copy's sdkconfig list to run at 400 MHz instead of 360.

## From Elecrow

- [Product page](https://www.elecrow.com/crowpanel-advanced-9inch-esp32-p4-hmi-ai-display-1024x600-ips-touch-screen-wifi-6-support.html?idd=5)
- [Wiki](https://www.elecrow.com/wiki/CrowPanel_Advanced_9inch_ESP32-P4_HMI_AI_Display_1024x600_IPS.html)
- [Examples and schematics](https://github.com/Elecrow-RD/CrowPanel-Advanced-9inch-ESP32-P4-HMI-AI-Display-1024x600-IPS-Touch-Screen)

## Pins

| Part | Pins |
| --- | --- |
| Display (EK79007) | MIPI-DSI, 2 lanes; PHY on LDO channel 3 at 2.5 V, panel on LDO channel 4 at 3.3 V |
| Backlight | GPIO 31, PWM at 30 kHz |
| I2C bus (port 0) | SDA 45, SCL 46 |
| Touch (GT911) | Address 0x5D, interrupt 42, reset 40 |
| SD card (SDMMC, 1 data line) | CLK 43, CMD 44, D0 39 |
| Speaker (I2S amplifier) | BCLK 22, LRCLK 21, data 23, enable 30 (low is on) |
| Microphone (PDM, not set up) | Clock 24, data 26 |
| Wi-Fi (ESP32-C6 over SDIO) | CMD 19, CLK 18, D0 17, D1 16, D2 15, D3 14, enable 32 |
