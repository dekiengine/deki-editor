A slim device with a 1.91-inch AMOLED screen, with or without touch. Provided by LilyGO.

## Status

- **Works:** display, touch.

## Tips

- No SD card slot: assets always live in the flash, about 13 MB of the 16 MB.
- An AMOLED has no backlight. Deki sends brightness to the panel when the screen turns off and on.
- On the version without touch, nothing answers and the boot is not slowed.
- No port in the targets? Hold BOOT, press RESET, release BOOT.

## Pins

| Part | Pins |
| --- | --- |
| Panel power | GPIO 38 |
| Quad SPI bus | SCK 47, IO0 18, IO1 7, IO2 48, IO3 5 |
| Display (RM67162) | CS 6, reset 17 |
| I2C bus | SDA 3, SCL 2 |
| Touch (CST816T) | Address 0x15, interrupt 21 |
