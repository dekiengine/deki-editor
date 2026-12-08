A Linux handheld with a 640 x 480 screen, buttons and two sticks. Your game becomes an app in its Apps list. Provided by Anbernic.

## Status

- **Works:** display, buttons, both sticks.
- **Not yet:** sound, battery reading, brightness, rumble, HDMI out.

## First build

Install CMake, Ninja and GCC 16 yourself. The Build panel's **Install** gets the compiler.

## Install

- **SD card:** put the card in a reader and choose its drive in the targets. The game goes to `Roms/APPS/`, with its own picture. Eject the card before taking it out.
- **Wi-Fi:** turn on the handheld's SSH server and give the platform its address under **Install over Wi-Fi**. It logs in with your SSH key only: [set up the key once](https://github.com/dekiengine/deki-anbernic-boards#install-over-wi-fi).

If the game is running, quit it with Menu first. Each file is checked against the build before it replaces the old game, and apps the editor did not install are left alone.

## Controls

| On the RG40XX H | In your game |
| --- | --- |
| D-pad, left stick | Arrow keys |
| A, Start | Enter |
| B | Esc |
| X | Space |
| Y | Tab |
| Select | Backspace |
| L1, R1 | Q, E |
| L2, R2 | Z, C |
| Menu | Quits to the handheld's menu |

Both sticks are also read as sticks, -1 to 1 on each axis: `DekiInput::GetStick` (see [Input](input.md)).

## Tips

- The game draws at 640 x 480 and 60 frames a second. With the camera's **Pixel Perfect** on, 2x pixel art moves one screen pixel at a time.
- The log is `dekigame.log` in the game's folder on the card.
