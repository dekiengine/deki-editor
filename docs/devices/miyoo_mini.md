A Linux handheld. Your game becomes an app in its Apps menu.

## Status

- **Works:** display, buttons.
- **Not yet:** sound, battery reading, brightness, rumble.

## First build

Install CMake, Ninja and GCC 16 yourself. The Build panel's **Install** gets the compiler.

## Install

Put the Miyoo's SD card in a reader and choose its drive in the targets. The game goes to `App/`. Eject the card before taking it out.

It works with the stock menu and with [Onion OS](https://onionui.github.io); it has only been tested on Onion.

## Controls

| On the Miyoo | In your game |
| --- | --- |
| D-pad | Arrow keys |
| A, Start | Enter |
| B | Esc |
| X | Space |
| Y | Tab |
| Select | Backspace |
| L1, R1 | Q, E |
| L2, R2 | Z, C |
| Menu | Quits to the Miyoo's menu |

## Tips

- A game can use about 80 MB. The build checks each 3D model against that and names any that does not fit.
- The game draws at 320 x 240, scaled 2x onto the 640 x 480 panel.
