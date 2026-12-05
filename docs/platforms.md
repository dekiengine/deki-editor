# Platforms

A **platform** is one thing a project builds for: a device, the desktop, a console.
This page says what a platform is made of, where platforms come from, how a package ships
devices, and what happens to a device once a project is using it.

## What a platform is

A directory under the project's `platforms/`, named by the platform's id:

```
<project>/platforms/<id>/<id>.json    the platform
<project>/platforms/<id>/boot.scene   the scene a build of it boots
<project>/platforms/<id>/origin.json  only if it came from a package (see below)
```

The JSON says what the editor needs to know and nothing about how to build:

| Key | Meaning |
| --- | --- |
| `id`, `displayName` | The id is also the directory name. |
| `framework` | Which build backend builds it (`espidf`, `native`, ...). No default: a platform that does not say has no backend, and the build says so. |
| `frameworkOptions` | That backend's own settings: chip, flash size, sdkconfig lines, pins. The editor carries them and does not read them; the backend validates them when it builds. |
| `family` | Descriptive only. Becomes the capability `family:<x>`. |
| `screenWidth`, `screenHeight`, `colorFormat` | The screen this target has. The editor previews it, the desktop build opens a window of it, and images set to Automatic are stored in `colorFormat` for it. A device renders at its display's own size and format; see [screens.md](screens.md). |
| `screenDiagonalInches` | The screen's diagonal in inches, as the device's maker gives it (`2.8`, `1.91`). Optional; absent means unknown. A panel cannot report its own size, so the device says, and the build carries it to the device for layouts that fit a physically small screen; see [screens.md](screens.md#size-on-the-glass). |
| `externalMemorySize` | Bytes of memory beyond the internal heap (PSRAM on a microcontroller). Grants packages `memory:external`. |
| `provides` | What the target can offer a package: `wifi`, `spi`, `hosted`, ... `hosted`: an operating system starts the game as a program and gets control back when it quits (a desktop, the Miyoo Mini). A device whose firmware is the game, RTOS included, is not hosted. Its old name, `desktop-os`, is read for one release. |
| `requiresPackages` | Packages the target always needs, whatever the scenes use. Its hardware abstraction layer, typically. |
| `defines`, `cFlags`, `cxxFlags`, `linkFlags` | Compiler settings for the game's own code. |
| `bootScene` | Path of the boot scene, relative to the project. |
| `assetStorage` | Where a build keeps the game's assets: `internal` (the default) or `external`. See below. |

What a capability means is the packages' to say, not the editor's. A package whose code tests one at compile time names it in its `package.json` `capabilityDefines`, and a build for a platform that provides it defines `DEKI_CAPABILITY_<NAME>` (`opengl` is `DEKI_CAPABILITY_OPENGL`, named by deki-rendering, deki-3d and deki-sdl3-integration).

A package that draws textures filtered names the capability it does that with in `filtersTexturesWith`, so an image's Filter setting applies on a platform that provides it and is drawn Point elsewhere.

The **boot scene** holds a `Deki::PlatformSetupComponent` whose `setupComponents` list names,
in order, the setup steps that bring the hardware up: a power pin, the display, an I2C bus,
touch. Each entry is `{id, typeId}`: the id of the child object holding the step, and the
hash of the step's qualified class name (`Deki::HashString`).

A wrong `typeId` does not fail;
the step silently never runs. `ShippedPlatformTemplates` in the editor's tests checks every
boot scene the packages ship.

## Where the assets go

A build keeps the game's assets in one of two places:

- **Internal storage**, the default: part of the device. The build carries them, in `assets/`
  next to the boot scene (`F:/assets/` at runtime). On an ESP32 that is the flash: the game's
  data is packed into one image that the device reads in place, so finding a file takes
  microseconds. It gets the rest of the chip but the user data (about 12 MB on a 16 MB device),
  and the build fails if the game does not fit. The desktop build and Tactility apps keep
  the assets in the same place.
- **External storage**: removable, an SD card. The build carries only the boot scene and
  `project_data.bin`; the **SD Card Deploy** panel copies the assets to the card, and the
  card's storage package loads them (`S:/`) once it is mounted.

Only a platform that `provides` `external-storage` can choose external; the platform editor
shows the choice (**Storage > Assets on**) only for those. Choose it only for a game too big
for the flash: with external storage and no card in the slot, the game has no assets. The
LilyGO T-Deck Plus can choose; it keeps its assets in its flash unless told otherwise.

`project_data.bin` records the choice, so the engine knows where to look.

### Files the game writes

A game writes its own files, such as saves, under `F:/` too (`F:/save.bin`). On an ESP32 they
go to the user data partition at the end of the flash (1 MB on a 16 MB device, 512 KB on 8 MB,
128 KB on 4 MB). Flashing a new build never touches it, so saves survive updates.

The game's
own data is never written: opening one of its files to write fails, and the log says why.

In the desktop build they go to `userdata/` beside it, and in a Tactility app to `internal/`
in the app's user data, with the same rule.

## Simulating a device

A device whose backend has a simulator (QEMU for an ESP32 or ESP32-S3) can be built to run
there: tick **Simulate in QEMU** in the Build panel, then Build and **Run**. From the command
line:

```
DekiEditor --build-firmware --deploy --simulate --platform lilygo_t_deck_plus <project>
```

The simulated build keeps every step of the device's boot scene and adds the simulator's own
after them (the QEMU screen), in a copy under its build directory
(`generated/build/<platform>_qemu/simulation/boot.scene`).

Where the simulator has to run a
step another way, the copy says so: an SD card wired for SPI goes on QEMU's SD host. The build
log lists each change.

The platform's `boot.scene`, its normal build and the firmware flashed
to the device are not changed, and nothing the simulator needs is compiled into them.

The simulated device has an SD card, made fresh for each build in `simulation/sd_card`: the
assets, as the SD Card Deploy panel would copy them, for a target that keeps them on the card;
empty for one that keeps them inside.

A backend offers this with `ITargetBuilder::SupportsSimulation`, `GetSimulatorName` and
`MakeSimulationBootScene` (with `AddSimulationSteps` from
`deki-editor/build/SimulationBootScene.h`), and reads `BuildOptions::simulate` for the rest:
its own build directory, the card, and what deploy does.

## Where platforms come from

The Build panel's target list is three sources, later ones overriding earlier:

![The Build panel with a device chosen](img/gs-build-panel.png)

![The platforms a project can build for](img/platform-manager.png)

1. **Board packs** under `~/.deki-editor/board-packs/`.
2. **Packages** installed in the project: every `<package>/platforms/<id>/`.
3. **The project's own** `platforms/`.

Installing or removing a package updates the list at once.

## Shipping devices in a package

Put one directory per device in the package:

```
deki-lilygo-boards/
├── package.json
└── platforms/
    ├── lilygo_t_deck_plus/
    │   ├── lilygo_t_deck_plus.json
    │   └── boot.scene
    └── lilygo_t_display_s3_amoled/
        ├── lilygo_t_display_s3_amoled.json
        └── boot.scene
```

That is the whole mechanism. The package needs no code: no `package.cmake`, no entry point.
Its `package.json` should list under `requires` the packages its devices' boot scenes use, so
installing the devices installs them too, and each platform should repeat its hardware
abstraction layer in `requiresPackages`.

Rules that are checked:

- **The directory name is the platform id**, and the JSON is `<id>.json` inside it. It must be
  a plain name; anything that looks like a path is skipped.
- **An id offered by two installed packages is an error**, reported when someone chooses it.
  Prefix ids with the vendor (`lilygo_...`).
- **`defines` may not name `DEKI_PACKAGE_*` or `DEKI_FEATURE_*`.** Which packages a build has
  is the resolver's answer. A device that always needs a package says so in `requiresPackages`.
- **`bootScene` is relative to the project**, not the package: `platforms/<id>/boot.scene`.
  It is the adopted copy that gets built.

### Features that need other packages

A package feature can name packages it needs on its own, in the feature's
`requires`:

```json
{ "id": "trackball", "componentTypes": ["TrackballComponent"],
  "requires": ["deki-gpio"] }
```

Those are not installed with the package. The device, or the project, that
uses the feature brings them: `deki-lilygo-boards` requires `deki-i2c` and
`deki-gpio` because the T-Deck has an I2C bus and pins, and that is what lets
`deki-input`'s keyboard and trackball build. A desktop project that installs
`deki-input` gets neither.

A build pulls a feature's packages in only while a target uses the feature.
A feature in use whose package is missing builds as a step that logs what to
install, and the build warns. The feature's code checks for the package with
`__has_include` so it compiles either way.

`deki-lilygo-boards` is the example to copy. `deki-desktop-integration` ships the simulator
the same way, and `deki-tactility-integration` its two targets.

## Adopting: the project gets a copy

Choosing a package's platform - in the Build panel, with `set_active_platform`, or by building
for it - copies its directory into the project's `platforms/`. From then on it is the
project's file: edit it in the platform editor, open its boot scene like any scene, commit
it. A project never builds from inside a package.

A platform the project already defines is never overwritten by an adoption, and files
already in that directory are kept.

## Origin: edit, update, restore

An adoption also writes `origin.json` beside the platform. It names the package and holds the
template **as adopted**: the platform JSON, and a hash of every other file. Commit it with the
rest.

With what was adopted, what the project has now, and what the package offers now all known,
the Build panel shows under the target list:

```
From package deki-lilygo-boards 0.17.0 - modified - update available
[Update] [Restore defaults]
```

- **modified**: the project's copy differs from what was adopted. Hover for what.
- **update available**: the package offers something other than what was adopted.
- **Update** takes what the package changed and keeps what the project changed. Platform
  settings merge one by one, a backend's `frameworkOptions` included; other files, the boot
  scene among them, are taken or kept whole. Where both sides changed the same thing the
  project's is kept and named, and the package's version becomes the new baseline, so the
  question is asked once.
- **Restore defaults** replaces the copy with the package's version as it is now, after
  confirming. Files only the project has (an asset sidecar, a scene of its own) are left.

What does not count as a modification: the editor re-saving the JSON in its own form (older
files keep backend settings at the top level; a save nests them under `frameworkOptions`),
and line endings changed by git.

A platform adopted before origins were recorded gets its record the next time it is used, if
it still matches what the package offers. If it differs there is nothing to say whose change
that was, so no baseline is invented: it shows as *differs from the package* and can be
restored, not updated.

If the package is removed, the platform stays and still builds. The line reads
*(not installed)* until the package is back.

Deleting an adopted platform puts it back on offer; choosing it again copies the package's
current version in.

## A device's own settings

Packages offer what can be turned off or down as ordinary project settings, one for each
thing: Terrain's **Photos** and **Relief**, Rendering's **Redraw Changes**, Core's
**Target FPS**. The project holds one value of each for every target. A device that needs
another value has it in files of its own, in its platform directory, laid out as the project's
`settings/` is:

```
platforms/anbernic_rg40xx_h/
├── anbernic_rg40xx_h.json
├── boot.scene
└── settings/
    ├── core.json                          engine sections (Core, Units)
    └── packages/
        └── deki-terrain/
            └── terrain.json               one file for each package's section
```

```json
{ "Terrain": { "relief": false } }
```

A file names only what that device changes; everything else is the project's. A build for the
device reads the project's settings with these laid over them, and says so in its log
(`Terrain.relief = false`). The editor, and every other target, keep the project's values.

**The device sets them.** The package that ships a device ships these files in the device's
directory, so the board says what it can afford and no package has to know which boards
exist. They come into the project with the platform, and from there they are the project's:
edit them, and Update and Restore treat them as the rest of the directory. A file for a
package the project does not have is passed over.

In **Project Settings**, each section lists the devices that change something in it. To
change a device's values there, pick it in **Devices → Values For**: the sections then show
the settings as that device has them, and a value you change becomes its own, marked with a
bar beside its name. Right-click a marked value's name and choose **Use the Project's
Value** to give it the project's again. **The Project** shows the values every device has.
Each change can be undone.

### Its own values in a scene

Some values belong to a scene's objects, not to a package: how coarse this ground may get,
how soon these trees become their far models. A device can have its own value for any
property of a component. They are the project's (a device's package cannot know the scenes),
in `platforms/<id>/scenes.json`:

```json
{ "<scene guid>": {
    "scene": "assets/scenes/meadow.scene",
    "objects": { "911": {
        "name": "Ground",
        "components": { "DekiTerrain::TerrainComponent": { "pixelError": 5.0 } } } } } }
```

The values are laid over the scene when that device's build compiles it. The scene file never
changes, and the editor shows and plays the project's values. A value whose object or
component is gone is left out and named in the build's warnings.

## From the command line

| Tool | Does |
| --- | --- |
| `list_platforms` (or `--list-platforms`) | Every target, with `origin` on the ones from a package: `package`, `modified`, `updateAvailable`, `canUpdate`, `canRestore`. |
| `set_active_platform` | Choose the project's default target, adopting it if needed. |
| `create_platform`, `set_platform_provides` | Make or change a platform of the project's own. `set_platform_provides` takes `asset_storage` and `cxx_flags`. |
| `update_platform` | Update from the package. Returns `taken` and `kept`. |
| `restore_platform` | Restore the package's version. Returns `taken`. |
| `set_project_setting` with `platform_id` | Give one device its own value of a project setting; a `null` value gives it the project's again. |
| `set_platform_property` | Give one device its own value of a property of a scene's object (`object_id`, `component_type`, `property_name`, `value`; `null` clears it). |

```
DekiEditor --tool update_platform --args '{"platform_id":"lilygo_t_deck_plus"}' <project>
```

## In the code

`deki-editor/build/PlatformConfig.h` is the platform and the registry.
`deki-editor/build/PlatformTemplates.h` is everything on this page about packages: finding
offers, adopting, the origin record, update and restore. Both are in the editor's SDK, so a
package's build backend can use them.
