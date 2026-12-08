The first T-Deck: a pocket computer with a keyboard, a trackball, a touch screen and a LoRa radio. Provided by LilyGO.

## Status

- **Works:** display, backlight, touch, keyboard, trackball, SD card, LoRa.
- **Not yet:** speaker, microphone, battery reading.

## Controls

- The keyboard arrives like a desktop keyboard.
- The trackball moves a pointer and clicks. For arrow keys and Enter, set its **Mode** to **Keys** in your copy of the boot scene.

## Tips

- Assets live in the flash, so no SD card is needed. A game too big for the flash can use **Storage > Assets: External storage**, and then needs a card.
- LoRa is set for Europe: 868.1 MHz, 14 dBm, 1% duty cycle. Change **Frequency** in your copy for your region, such as 915 MHz in the Americas.
- GPIO 43 and 44 are the Grove port, free for you.
- Dark colours pink and white green? Turn on **Swap Bytes** in the display's settings.
- No port in the targets? Hold BOOT (the trackball click), press RESET, release BOOT.
- It also runs your game as an app inside Tactility OS: see [deki-tactility-integration](https://dekiengine.com/packages/tactility-integration/).

## Pins

| Part | Pins |
| --- | --- |
| Power switch for display, touch and keyboard | GPIO 10 |
| SPI bus | SCK 40, MOSI 41, MISO 38 |
| Display (ST7789) | DC 11, CS 12, backlight 42 |
| I2C bus | SDA 18, SCL 8 |
| Touch (GT911) | Address 0x5D, interrupt 16 |
| Keyboard | Address 0x55 |
| Trackball | Up 3, down 15, left 1, right 2, click 0 |
| SD card | CS 39 |
| Grove port | GPIO 43, 44 |
| LoRa (SX1262) | CS 9, BUSY 13, RESET 17, DIO1 45 |
