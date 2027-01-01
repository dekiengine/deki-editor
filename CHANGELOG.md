# Changelog

Notable changes to the Deki Editor. Format-affecting and behaviour-affecting
changes are listed with what a project has to do, if anything. Engine changes
are in [deki-engine/CHANGELOG.md](https://github.com/dekiengine/deki-engine/blob/master/CHANGELOG.md).

## 0.72.2 - 2027-01-01

### Fixed
- **Games built for a browser use much less of the processor and move evenly.**
  They keep to the project's target frame rate and to the screen's refresh. Build
  your game again to get it.

## 0.72.1 - 2027-01-01

The editor's own windows and tools are as in 0.72.0. What is new is in the
engine.

### Fixed
- **Emptying an image, font or sound field in code frees its memory.**
  `field = {}` and `field = nullptr` looked empty but kept the file, so
  `ReleaseUnusedAssets` could not free it. Build your app again to get it
  ([Assets](https://dekiengine.github.io/docs/guide-assets.html)).

## 0.72.0 - 2027-01-01

Update the editor first, then the packages.

### Added
- **Olimex ESP32-P4-PC** as a build target, in the new deki-olimex-boards
  package: HDMI, USB keyboard and mouse, microSD, sound and Ethernet.
- **The Play view sends right click, middle click and the mouse wheel to the
  game**, as a desktop build and a USB mouse on a board do. The wheel scrolls
  lists. Needs the deki-input and deki-2d released with it.
- **Wired network**, in the new deki-ethernet package: a board's Ethernet port,
  its cable, address and speed.

### Fixed
- **Tactility apps that format numbers build again** (deki-tactility-integration
  0.72.0): one that used `std::format` on a number with a decimal point was
  refused. The Deki Demo was one of them.

## 0.71.1 - 2026-12-27

The editor's own windows and tools are as in 0.71.0. What is new is in the
packages: update the editor first, then the packages.

### Added
- **Heltec Vision Master T190** as a build target, in the new
  deki-heltec-boards package: its 1.9" screen, the BOOT and USER buttons and
  the SX1262 LoRa radio.
- **Push buttons on GPIO pins as keys** (deki-input 0.71.1), which the
  Vision Master T190's two buttons use.

## 0.71.0 - 2026-12-26

The editor's own windows and tools are as in 0.70.0. What is new is in the engine
and the packages: update the editor first, then the packages.

### Changed
- **Pages with many objects open sooner**, in the Play view and on every device:
  the engine finds what a page refers to in a sorted list
  ([deki-engine](https://github.com/dekiengine/deki-engine/blob/master/CHANGELOG.md)).
- **Lists scroll and popups open without the page being drawn again** on MIPI-DSI
  screens of the ESP32-P4 (deki-rendering, deki-display and
  deki-esp32-integration 0.71.0).

## 0.70.0 - 2026-12-20

### Added
- **Touch a connected board's screen from the editor's tools.**
  `device_touch` plays a tap or a drag on it as a finger would, once or there
  and back many times, so an interface can be tried and its scrolling measured
  on the real hardware from the computer. The board's firmware has to be built
  with this version.
- **The Play view types into a game's text boxes.** While a text box in the
  running game has the focus, capitals, symbols and accented letters reach it
  as typed, and Ctrl+V (Cmd+V on a Mac) pastes. Backspace and Delete go on
  deleting while held. The editor's own shortcuts wait meanwhile, as in any
  text field.

### Changed
- **First builds for the desktop, the web and the Linux handhelds compile
  faster**: the standard library headers are compiled once for the engine and
  once for the game, not again for every source.
- **ESP32 builds use more of the processor on computers with little free
  memory.** The number of sources compiled at once allowed 1.5 GB for each,
  which the editor's own files need; firmware sources take half of that at
  most. With 5 GB free, four are compiled at once where it was two.
- **Builds for every target keep what they compiled** (a compiler cache,
  ccache, now shipped beside the editor). A clean build, a build after Clean
  and a new project for the same board read what was compiled before: a
  Miyoo Mini clean build went from about a minute to 15 seconds, the
  desktop's from 71 to 17 and the web's from 130 to 54. The
  reflection generator's compile, most of a first build's setup, is kept too.
  The editor's own build of a project's packages uses it as well (with GCC
  and Clang): a project whose `generated` folder was deleted built again in
  28 seconds instead of about 115. A new project still compiles its packages
  for the editor once. A game that uses `__DATE__` or
  `__TIME__` still gets today's. ccache is GPL-3.0-or-later; its licence is in
  `LICENSES/ccache/`. `-DDEKI_NO_COMPILER_CACHE=ON` turns it off for a build.
- **Play mode rebuilds the game's own code faster after an edit**: it is
  compiled with `-O1` instead of `-O3`, which cut a 2,000-line game source
  from 5.7 seconds to 3.6. The engine, the packages and every build for a device
  keep `-O3`. `-DDEKI_PLAY_FULL_OPTIMISATION=ON` keeps `-O3` for Play mode.

## 0.60.1 - 2026-12-18

### In the packages
Released with this editor; each package's changelog has the details.
- **`deki-esp32-integration` 0.60.1:** the LilyGO boards build again. With
  0.60.0 the T-Deck, T-Deck Plus and T-Display S3 AMOLED stopped with
  `'CONFIG_ESP_CONSOLE_UART_BAUDRATE' was not declared`: after a screenshot,
  the code set the console's UART rate back also on a board whose console is
  on USB, which has no such setting.
- **`deki-sdl3-integration`, `deki-2d` and `deki-input` 0.60.1:** typing in a
  text box on a desktop gives the letters typed. Shift typed nothing, letters
  past English were dropped and an input method could not type Japanese,
  Chinese or Korean. `deki-2d` and `deki-sdl3-integration` need
  `deki-input` 0.60.1.
- **`deki-rendering` and `deki-anbernic-boards` 0.60.1:** examples and hints
  show the device at `192.168.1.50`.

### Changed
- **CI builds firmware for the boards.** A change to `deki-esp32-integration`
  or a board package builds a new project's firmware for its boards, one
  with its console on USB and one on a UART (`package-tests.yml`, `boards`;
  `tools/ci/build-boards.sh`), and a release does not publish until every
  ESP-IDF board's firmware builds (its Board firmware job). The board builds
  ran only at night, and 0.60.0 went out with the LilyGO boards failing.
- **The new-project checks put every package at master**, also when one only
  builds with another's new code: adding them one by one, `deki-2d` went in
  before the `deki-input` it calls, its rebuild failed, and the check
  stopped there (`tools/ci/add-packages.sh`).

## 0.60.0 - 2026-12-13

### Added
- **A failed device build or deploy is explained too.** The Build panel now
  says, in the Activity panel and in a notice, why a build for a board or
  sending it failed: the game is too big for the board, a tool the board
  needs is missing, the board's port is held by another program, the board
  did not answer, or an error in the project's code by file and line.
  `BuildPlace::kind` (`BuildKind::Code`, `Device`, `Deploy`) picks the advice.
- **The first screen warns when the editor cannot build from where it runs.**
  Started from inside the ZIP, or from a folder the build tools cannot read,
  the Project Manager says so above the project list, before any project is
  opened (`CheckEditorPlace`).
- **Build-failure sentences are translated.** What went wrong and what to do
  show in the editor's language in the Console, the notices and the Activity
  panel; the log file and the tools keep the English (`BuildHelp::ShownLine`).
- **A failed build says what happened and what to do, in plain words.**
  Above the compiler's own lines, the Console and `--build-code` now say
  which of the known causes it was and the way out: a full disk, no memory,
  a file another program holds, a folder name the build tools cannot read,
  a path too long, no internet, missing build tools, a package that needs a
  file or does not fit this version of Deki, an include that belongs to a
  package not installed. An error in the project's own code is said by its
  file, line and message ("Your code has an error in Hero.cpp, line 12: ...")
  with no notice on top; something used but never written, a build that
  could not be set up, and a file outside the project each get their own
  sentence, saying when it is not the user's code, and so does a failure Deki
  does not recognise. The raw output of the failed step now goes to the log
  file and the Problem Report only, not the Console. Opening a project checks where it and the editor are
  first (a temporary folder as when started from inside the ZIP, letters
  outside the system's code page, a path too deep, a nearly full or
  read-only disk) and says so before any build. `BuildHelp.h` has both.
- **The first-install check builds the Deki Demo** (`-Demo`), downloaded as
  GitHub's ZIP into a folder with a space in its name, in CI and before a
  release is published. The demo uses nearly every official package, so a
  file the download should carry and does not fails the release.
- **Save a Problem Report.** Help > Save a Problem Report..., also under the
  project list and as `--problem-report [project]`, saves one zip on the
  Desktop to send with a problem: the editor's logs and crash logs, the
  system and the build tools found, and the project's package lists and
  build configuration. None of the project's assets, code or settings go in,
  and every file is scrubbed: the user's, computer's and projects' names and
  folders, and anything shaped like a password, token, key, email, address
  or WiFi network, are replaced by placeholders.
- The release workflow, and CI on pull requests, unpack the Windows archive
  and build a new project with nothing installed but git: only Windows and
  git on `PATH`, no CMake or Python, and an empty user profile
  (`tools/ci/first-install-check.ps1`).
- **`device_code_profile`: which functions a board spends its frames in.**
  The board is sampled for twelve seconds (`DEKI:SAMPLE`) and each sample is
  named from the firmware the editor built, with the toolchain's own
  addr2line: functions by milliseconds a frame, a C library function once
  for each function that called it. `slower_than_ms` counts only the frames
  that took at least that long. `DeviceCodeProfile.h` has the pieces.
- **`device_profile` takes `slower_than_ms`** and returns `frameTimes`,
  `slowFrames` and `counters` with what it returned before.
- **A failed build says its first error.** The Build panel shows the first
  compiler error as `File.cpp:12: message` (and how many more) in place of
  the exit code, and `build_status` returns `errors`, `errorCount` and
  `firstError`.
- `SerialExchange` with `rateFor`: the port moves to the rate a board says it
  moves to, partway through its answer, with nothing lost. deki-rendering's
  Frame Debugger uses it to take a board's frames at 921600 baud.
- **A package can filter textures on every target**: `"*"` in its
  `filtersTexturesWith` (`kFiltersOnAnyTarget`) means it draws them filtered
  even where there is no GPU, on the CPU. A texture's Filter setting then
  holds on a board too, and the inspector no longer warns that it draws
  Point there.
- `frame_timing` returns `framesOver16ms` and `framesOver33ms`: how many
  frames missed 60 and 30 fps while it was collecting.

### Changed

- **Deki asks for Git before anything else, on a Setup screen.** The first
  time it opens, the hub shows **Set up Deki** until every tool Deki needs
  is on the computer; Git is now one of them, as it downloads and updates
  the packages a project uses. Each missing tool comes with its install
  command, a button that starts its installer where the system has one
  (winget on Windows, the Command Line Tools on macOS) and its download
  page. The screen checks again by itself every few seconds and finds a
  tool installed while Deki is open, so it moves on to the projects without
  a restart. Until then no project opens, from the hub, a double-click or
  the command line, and the reason says what to install.

- **The Release button releases everything.** Actions → Release → Run
  workflow takes a branch and a version. Unticked, a dry run: it sets the
  version, builds and packages Windows, Linux and macOS, builds a new project
  and the Deki Demo with each archive on a clean machine, builds the docs,
  and rehearses every release commit, asking GitHub whether each push would
  go through, changing nothing. With publish ticked it then puts the branch
  onto the default branch, commits and tags the version in deki-engine,
  deki-editor and every package with changes since its last release,
  publishes the GitHub release, lists the new package versions in the
  registry, moves the demo onto them, updates the website and publishes the
  docs. A package that cannot be released as it is (no `## Unreleased` in
  its changelog, a `minEngine` the release would refuse) stops it before
  anything is pushed, and a publish that stopped half way can be run again.
  A tag no longer starts a release (`tools/ci/release.py`,
  docs/releasing.md section 4).
- **The Package Manager is laid out around what you do in it.** A selected
  package shows its name, what it is for, where it stands (not installed,
  installed, or an update from one version to another) and, right under
  that, a large **Install v1.2.0**, **Update to v1.2.0** or **Uninstall**
  button, with clear space around it. Its state is a coloured chip, and its
  facts (Requires, Used by, Author, License, URL) one aligned table. The
  filter is a row of tabs, **All**, **Installed**, **Updates**
  and **Available**, with counts; the toolbar says what each button does
  and gains **Update all**; each row of the list ends in an icon for its
  state. The package stays selected after an install, update or removal, and
  a toast reports the result. Typing a version or a branch by hand moved to
  a closed **Other version** section.
- **Projects build from a folder named in any language (Windows).** A
  project, or Deki itself, in a folder with letters outside the PC's own
  language (a Greek name on an English Windows, a Japanese one on a Greek
  Windows) failed every build with "cannot open output file ...: Invalid
  argument". The bundled toolchain's linker and its fellows now read paths as
  UTF-8 (`tools/set-utf8-codepage.ps1`, run when the editor is packaged and
  checked there with a Greek folder), the reflection generator opens its files
  by Unicode path, and builds run in a UTF-8 console so CMake's batch files
  are read correctly. The editor warns about a folder's letters only when the
  toolchain in use cannot read them, as a stock MSYS2 one cannot.
- **The reflection generator is compiled with the project's own compiler.**
  One configure path left the choice to CMake, which took an MSYS2 install's
  g++ over the bundled one when both were present.
- **The Breaking Changes popup is gone; the list waits until you open it.**
  A project from an older Deki used to open behind a dialog of every change
  to tick off. It now opens straight to the scene, with a short notice and
  "N to check after the update" in the status bar (also under Help). The list,
  "After the update", shows one change at a time in plain words, each file as
  a link that opens it at its line, and a Done button; an item leaves the
  list when it is done.
- **Dropdowns show where they stand.** In every dropdown of the editor the
  row of the current choice is tinted, and the box is outlined in the accent
  colour while its list is open. The standard dropdowns, the language picker
  and the per-target settings also mark the current choice with a tick at the
  right of its row (`SchematicComboRow` for a custom one). A package's
  dropdown rows drawn with `EditorUI::Selectable` get the tick with no change
  to the package.
- **The crash window looks like the editor.** It uses the editor's colours,
  fonts and buttons, and says first that the editor has to close. It saves
  a Problem Report by itself (the editor run once more with
  `--problem-report`, as the crashed process is not to be trusted with it),
  names the file to send and has a button that shows it; the copy button is
  gone.
- **A platform nothing can build says why.** The Build panel's "No builder
  for this platform family" is now "The required package is not installed"
  (or "did not build"), with
  the reason under it: the project's code did not build, or no installed
  package builds that kind of platform.
- **Features in device builds reads as a table.** Each feature of a package
  shows a mark, its name, what happens to it in plain words ("Used by your
  project", "Not used, so left out", "Left out: your choice") and a choice
  of **Automatic**, **Always include** or **Never include**, with a line
  on what the section is for and how many features are included.
- **`kDekiBuilderAbiVersion` is 5**, so builder plugins are rebuilt with this
  editor. 0.50.0 gave `FeatureEntry` `defaultEnabled` and `BuildOptions` and
  `ExecutableCMakeOptions` `development` without a bump, and the handshake
  does not see a `FeatureEntry`'s size.
- `check_abi.py` locks the virtual tables of `SetupComponent`,
  `AssetTypeEditor`, `FileInspector`, `CliTool`, `Command`, `ProfilerSource`,
  `IAssetImporter` and `IPackageInstaller` too, and ignores attributes such
  as `[[maybe_unused]]` and `[[nodiscard]]`, which move no slot.

### Fixed

- **A project inside a folder called `tests`, `editor` or `generated` builds
  its games.** Deki judged whether a file was a package's test or editor
  code by its whole path, so in such a project (such as one in
  `D:\deki\tests`) every package file looked like test code: components
  other code needs were left out and the game did not link ("undefined
  reference"), and a board build left out every package file. The same held
  for Deki itself unpacked under a folder called `editor` or `packages`.
  Only the path inside the package, or inside the engine, counts now.

- **Desktop and web builds work under a folder named in any language.** On
  Windows, a project in a folder whose letters are outside the system's
  language (Greek on a Western Windows) failed twice over: a download could
  not be unpacked there, as Windows' tar cannot open such a path by its full
  name (it is now run from the archive's folder), and the reflection step
  stopped with "The system cannot find the path specified", as its long
  command went through a .bat file that cmd.exe misread (its flags now go in
  a response file).
- **A toolchain that cannot build from the project's folder says so first.**
  ESP-IDF's and other boards' own compilers read paths in the system's
  language only, which Deki does not change. A build for such a platform now
  stops at once with what is wrong and what to do, instead of failing a
  minute in on a path of question marks. A backend says it is free of this
  with `ITargetBuilder::BuildsInAnyFolder`; the desktop and web ones do,
  with the editor's own compiler. The folders the tools themselves are in
  are checked too: under a user name in another language they cannot build
  wherever the project is, and the notice says so and names Windows' UTF-8
  option.
- **Board tools install where they can be read.** On Windows, a user whose
  own folder is named in letters outside the system's language (a Greek user
  name on a Western Windows) had ESP-IDF installed into a folder its own
  compilers cannot read, so no ESP32 or Tactility build could work. Deki now
  installs board tools for such a user under
  `%ProgramData%\deki-editor\users\<number>\toolchains`, one folder per
  user, named by a number rather than the name. Tools already installed in the
  old folder are not moved (their own settings hold its path): install them
  again from the Build panel.
- **Japanese and Chinese letters that break paths are caught.** In the
  two-byte encodings of Japanese, Chinese and Korean Windows, some letters
  (表, ソ, 能 in Japanese) end in the byte of `\`, which old tools take for a
  folder break. A folder with one is now treated like one with letters the
  tools cannot read: board builds say so first, and board tools install
  elsewhere when the user's own folder has one.
- **A device build warns before it makes paths Windows would stop.** Each
  backend says how deep its build goes (`ITargetBuilder::LongestBuildPath`,
  measured from real builds: ESP-IDF and Tactility 236 characters past the
  project's folder, Pico 220, Desktop and Web 145). When the project's folder
  plus that passes 260 and Windows' long paths option is off, the Build
  panel says so before the build, names the option, and builds anyway: the
  length is an estimate.
- **The Desktop toolchain lists only the compiler it builds with.** It
  showed Visual Studio and any MinGW found as installed, though a Desktop
  build always uses the editor's own compiler.
- **Closing the crash window never waits** for the Problem Report it is
  saving: the report is a process of its own and is saved anyway.
- The Package Manager's buttons and text were cut off in a narrow or docked
  panel. The buttons now stack and shrink to the pane, the toolbar falls
  back to icons, and the text wraps.
- After an install or a removal the Package Manager listed only the
  installed packages until the registry was checked again.
- **A project with audio builds from the downloaded editor.** The Windows,
  Linux and macOS downloads carried only stb's headers, but the Audio
  package includes `stb_vorbis.c`, so the Deki Demo, and any project with
  `deki-audio`, failed its first build with "stb_vorbis.c: No such file or
  directory". The downloads carry it now.
- **A project's build recovers from a build folder that no longer fits.**
  Moving or re-extracting the editor left every project's build pointing at
  the old folder's CMake and compilers: configure failed with "is not a full
  path to an existing compiler tool", and each build after with "rebuilding
  'build.ninja': subcommand failed", whatever was rebuilt or cleaned. A
  compile that finds no `CMakeCache.txt` ("not a CMake build directory")
  stopped there too. The editor now starts the build folder again when its
  cache names a tool that is gone, and a compile that finds the folder
  unusable configures and compiles once more. Rebuilding a changed package
  configures with the editor's full command, so a build folder it finds
  empty is set up as every other build sets it up.
- **Device screenshots arrive whole over a CH340 bridge.** At 921600 baud
  the CH340 drops a few characters of every big frame, so a 1024x600 board
  such as the CrowPanel Advanced 9" failed with "CRC mismatch" each time.
  The editor now asks for the frame in numbered lines and asks again for
  any line that came damaged, while the game is still paused on that frame.
  A screenshot takes about a tenth longer. Firmware from before this sends
  the frame as it did. `SerialExchange` gained an overload that can answer
  the board mid-exchange.
- **A project inside a folder called `tests` builds again.** Package and
  firmware builds left out every source whose full path held `/tests/`, so
  a project at `D:/deki/tests/<name>` built its package DLLs empty and
  deki-rendering failed to link. Only `tests/` and `generated/` inside the package itself
  are left out now.
- **Moving around the Scene View no longer stutters on a big scene.** A pan
  or a zoom drew the whole canvas again, about 100 ms on a full-screen
  dashboard, so the picture lagged behind the mouse and the editor hitched.
  The picture now moves with the view and only the edges that come into
  sight are drawn. In play, a slow picture is drawn again a band at a time,
  so the editor and the game keep their frame rate (home-50 in a Debug
  editor: 13 fps to about 40). Needs `deki-rendering` to draw edges; without
  it the Scene View draws whole, as before.
- The `SafeDllCall` tests run on Linux and macOS too, where a placeholder that
  checked nothing stood in for them.
- `DekiSDL3IntegrationTests` gets `SDL3.dll` beside it, so a build folder
  that builds the tests without the editor can list and run them.
- **A project or editor checkout moved or copied by hand opens and builds.**
  CMake trees keep absolute paths, so a moved project failed to build with
  `CMakeCache.txt directory is different`, firmware builds kept compiling
  the engine in its old place, and after the checkout moved, package builds
  looked for SDL3's headers where the editor's build folder used to be.
  Opening a project now removes the trees under `generated/build` that were
  made for another place (all of them when the project moved, the firmware
  trees when the engine moved), and the next build makes them again. Paths
  read from the editor's own CMake cache follow its build folder to where it
  is now (`ReadCMakeCachePath`, `PathRelocation.h`), so a moved editor needs
  no new configure. Nothing to do in a project.
- A crash-recovery snapshot records its scene's place in the project too, so
  restoring it after the project moved saves into the project, not into the
  folder it was in.
- A package link (junction) whose folder is gone is reported, with what to
  do, instead of the install cloning into it.
- Deleting a folder (a package clone, a moved build tree) no longer stops at
  paths longer than 260 characters. A firmware tree a few folders deeper
  than usual passes that inside ESP-IDF's managed components, and the
  delete failed there with "Access denied" and left the tree half removed.
- Restoring a project's missing packages no longer deletes a
  `CMakeLists.txt` in the project's own folder. It meant to delete the
  generated one under `generated/`, so the next build would pick up the new
  packages, and looked in the wrong folder.
- The desktop build's configure check reads the generated `CMakeLists.txt`
  too; it looked for one in the project's own folder, which is not there.
- A project's generated `PluginExports.cpp` no longer has comments after
  code on the same line.
- **A field removed from a base class no longer breaks the packages that
  build on it.** A package's reflection was only generated again when its own
  headers changed, so taking a field out of a component in another package
  left the old generated code naming it, and the build failed with
  `has no member named`. The generator's compiler now lists every header it
  read, and a change to any of them generates the reflection again.
- The new-project scene no longer writes `pixelSnap` on its sprites: Pixel
  Snap moved to the camera (deki-rendering).

## 0.50.1 - 2026-12-06

### In the packages
Released with this editor; each package's changelog has the details.
- **`deki-display` 0.50.1:** a board whose first scene is full of objects
  keeps its memory for drivers. The display made its 15 KB of send buffers
  on the first frame, after that scene had used internal RAM down to what
  is kept for drivers, which left a T-Deck 1.1 KB for SD-card transfers and
  audio. It now makes them before a scene loads. Needs `deki-rendering`
  0.50.1.
- **`deki-rendering` 0.50.1:** builds for a Pico again (0.50.0 failed on
  `std::mutex`, which the Pico SDK's C++ library does not have), and tells
  the display before a scene loads that frames are drawn whole.

### Fixed
- **Updating a package installs what its new version requires.** The editor
  kept the old version's list of requirements, so a requirement the new
  version added was never installed: updating `deki-lilygo-boards` to 0.50.0
  left out `deki-audio`, and the T-Deck's speaker with it. The list is read
  from the installed version's `package.json` after every install.

## 0.50.0 - 2026-12-05

### In the packages
Released with this editor; each package's changelog has the details. The
new 3D and world packages are experimental: their settings and file formats
may change.
- **A 3D world on a handheld.** Seven new packages, all drawn on the GPU and
  measured on the Anbernic RG40XX H:
  - **`deki-terrain`**: ground from heightmaps with eight painted layers,
    brushes in the Scene view, water with reflections and shores, mountain
    shadows.
  - **`deki-sky`**: Sky and Time of Day, clouds, sun, moon, stars, fog and
    weather, and the Stylized look.
  - **`deki-placement`**: models laid over the ground with a brush, drawn in
    batches with levels of detail, a far model and a far impostor.
  - **`deki-trees`**: trees grown from a few numbers (Oak, Aspen, Tupelo,
    Fir, or your own).
  - **`deki-grass`**: solid mesh grass round the camera, bent by the wind.
  - **`deki-impostors`**: far objects drawn as one lit card, baked in the
    Impostor Baker window.
  - **`deki-mali`**: what each shader costs on an Arm Mali GPU, from Arm's
    Mali Offline Compiler, and the GPU's counters on the device.
- **New boards:** the ClockworkPi PicoCalc (`deki-clockworkpi-boards`) on
  the Raspberry Pi Pico SDK (`deki-raspberrypi-integration`, RP2040 and
  RP2350), and the Elecrow CrowPanel Advanced 9" with an ESP32-P4
  (`deki-elecrow-boards`; MIPI-DSI panels and GT911 touch in `deki-display`,
  the P4 in `deki-esp32-integration`).
- **Sound** (`deki-audio`): audio assets, a mixer and the Audio Player,
  `.wav`, `.ogg` and `.mp3` imported per target, and an MP3 decoder of
  Deki's own. It plays on the desktop, the T-Deck, Tactility and the
  RG40XX H.
- **The RG40XX H draws on its GPU** (`deki-anbernic-boards`), with sound, a
  volume that follows the launcher and a zip for the Deki store.
- **3D** (`deki-3d`): far shadows, low fog, reflection probes, a mesh laid
  over another, and each draw's GPU time.
- **Frame Debugger, Render Profiler and Shader Cost** (`deki-rendering`), on
  the desktop and on a device over its development build.
- **Text at any size** and an **FPS Counter** (`deki-2d`).
- **Tactility**: HTTP downloads, LoRa through Tactility's radio, and the
  game's sound and volume through Tactility.
- `deki-lovyangfx-integration` is deprecated in favour of `deki-display`.

### Added
- **A device's own settings.** A platform can have its own value of any
  project setting, in files laid out as the project's `settings/` inside its
  directory: `platforms/<id>/settings/core.json` and
  `platforms/<id>/settings/packages/<package>/<section>.json`, each naming
  only what that device changes. Its builds read the project's settings with
  those laid over them; the editor and every other target keep the project's.
  A package that ships a device ships these files with it, so the board says
  what it can afford and packages offer one plain setting for each thing.
  Update and Restore treat them as the rest of the platform. Project Settings
  lists, under each section, the devices that change something in it, and
  edits them: with a device picked in Devices, Values For, the sections show
  the settings as that device has them, a value changed becomes its own
  (marked with a bar), and its row menu gives the project's value back.
  `set_project_setting` takes `platform_id`. See
  [platforms.md](docs/platforms.md).
- **A device's own values in a scene.** A platform can have its own value of
  a property of a scene's object (a handheld's ground coarser, its far models
  sooner), in the project's `platforms/<id>/scenes.json`. The values are laid
  over the scene when that device's build compiles it: the scene file never
  changes. `set_platform_property`, an MCP tool, sets and clears them.
- **`scene_view_camera`**, an MCP tool: reads where the Scene view's 3D
  camera is (eye, the point it orbits, yaw, pitch, distance, field of view,
  fly speed) and moves it: an eye looking at a point, a new point to look
  at, or a new angle, and switches the Scene view to 3D. The camera is the
  editor's own, so an agent can look round a scene without changing it.
- **Fly speed in the 3D Scene view.** Right-drag with W A S D flies at a
  speed of its own, in metres a second, kept between sessions; the wheel
  sets it while the right button is held, and the speed shows for a moment
  at the view's corner. Shift flies four times as fast, and a held key
  speeds up to twice as fast. It used to follow the distance to the point
  looked at, so close up it crawled and far off it shot away.
- **Development Build**, a build option (the Build panel, `build_firmware`'s
  `development`): the game is built with `DEKI_DEVELOPMENT` and keeps the
  tools that look inside it from the editor. The Frame Debugger can then
  take its frames on the device.
- Play mode pauses when the game pauses itself (`Engine::SetPaused`, the
  Frame Debugger on a frame it took), runs a frame the game steps, and goes
  on when the game does.
- **One pixel format for the Scene and Play views.** The Scene view draws in
  the previewed screen's format, as Play does, so banding and colour loss show
  while editing; it was always RGB565. Its toolbar has the same picker as the
  Play view's, and a choice in either is the choice for both, kept per project.
- **E-ink previews** in that picker: black and white, 4 greys, 16 greys, and
  black, white and red. The views show the picture in the panel's inks,
  ordered-dithered; the game still draws in colour.
- **Frame Debugger** (deki-rendering, Tools > Rendering): a frame of the Play
  view taken apart step by step, documented in docs/performance.md.
- **The Profiler's Timeline.** One frame laid out in time: the CPU's events
  where they ran, and under them what the GPU did and when, with the budget
  and the frame's end marked; zoom with the wheel, pan by dragging. It is the
  Profiler's first view. The frame bars have a line for how long the GPU was
  busy, and the summary says it too. Desktop OpenGL 3.3.
- **The engine's and packages' profiling scopes in the Profiler.** While it
  records, `DEKI_PROFILE_SCOPE_C` and the other profiling macros are events
  in its frame, on the frame's thread, so the Timeline shows what the render
  system, its passes, deki-3d, the terrain and the trees spend inside it.
- **`ProfilerSource`** (`deki-editor/ProfilerSources.h`): a package hands the
  Profiler work timed off the CPU, as spans on its clock, drawn as a lane of
  the Timeline. The Profiler's clock is now steady (`ProfilerClockUs`).
- Shaders compile again the first time a project opens (`kShaderCompileVersion`
  5): the mesh head has `uTextureArray`, and deki-3d's haze.
- **Package gizmos in the 3D Scene view.** The selected object's editors get
  OnDrawGizmosSelected over the 3D picture too, and SceneView tells them where
  the view is: `Is3D()`, `MouseRay()` and `WorldToScreen()`. A gizmo that
  claims the mouse keeps a press from picking objects. deki-terrain's brushes
  work through it.
- The Play view's toolbar has a sound switch: the speaker beside the touch
  cell mutes the game's sound, and the choice is kept. It sets the SDL hint
  `DEKI_AUDIO_MUTED`, which SDL3 Integration's sound outputs obey.
- Packages hear when the Play view pauses and resumes: the editor calls
  `DekiPluginOnPlayModePause()` and `DekiPluginOnPlayModeResume()` on those
  that export them, as it calls `DekiPluginOnPlayModeStart` and `Stop`. SDL3
  Integration pauses the game's sound with it.
- A package feature can be off until a project turns it on:
  `"defaultEnabled": false` in its package.json. The Package Manager shows it
  as "off" under Auto. deki-rendering's splash screen is one.
- The `set_build_feature` tool turns a package feature on, off or back to
  Auto for a project's device builds (settings/build.json), as the Package
  Manager's switch does.
- **`half` in shaders is 16-bit math.** A shader's `half`, `half3` and the
  rest compile to OpenGL ES's `mediump`, which a GPU with 16-bit arithmetic
  (Mali, Adreno, PowerVR) runs twice as fast and keeps in half the registers.
  Desktop OpenGL has no precisions and runs them as `float`. Use it for
  colours, light, normals and weights, not for positions, distances or
  texture coordinates. Write a half vector's constants with an `h`
  (`half3(0.5h, 0.5h, 0.5h)`): plain ones warn that a float becomes a half.
  Shaders compile again the first time a project opens.
- Shaders compile again the first time a project opens
  (`kShaderCompileVersion` 16): deki-3d's mesh use reads the shadow maps at
  places worked out at a triangle's corners, and map 2 only for a light
  that casts into it.

### Changed
- Compiled shaders take `min`, `max` and `clamp` as GLSL has them, without
  the checks that pick the number when one side is not a number. Every
  shader ran them on every pixel: the Terrain package's ground on an
  Anbernic RG40XX H went from 26 to 24 ms a frame. Shaders compile again by
  themselves the first time a project opens, as they do whenever the
  compiler changes what it makes (`kShaderCompileVersion`).
- The new Deki logo replaces the pixel cat: the app icon, the window's icon on
  Linux and macOS, the mark in the title bar and the docs' header are the new
  Deki icon, and Help > About shows the editor logo.

## 0.40.1 - 2026-11-15

### Fixed
- **The 3D Scene view no longer cuts off the distance close up.** Its far
  plane was 50 times the distance to the point looked at, so 2 m from it
  nothing past 100 m was drawn. It now reaches at least as far as the
  scene camera's far plane.
- **The wheel in the 3D Scene view keeps moving in.** Each notch halved the
  way to the point looked at, so the view slowed to a stop in front of it;
  from half a metre the wheel now carries the view on past it.
- **The 3D Scene view no longer shakes while the right button is held.**
  Holding it still turned the view by rounding each frame and counted as
  moving, so the picture was drawn small; and the size drawn while moving
  followed each frame's timing, so the stretched picture changed size from
  frame to frame. The view now turns only when the mouse moves, counts as
  moving only when it changed, and steps between a few sizes.
- **The macOS editor no longer crashes now and then as it starts.** Every
  command the editor ran set the build's job count in the editor's own
  environment, and the check for build tools runs commands while SDL starts,
  which copies that environment. On macOS and Linux the job count now goes
  into the command itself, so nothing changes the environment while it is
  read.
- **A project updated from 0.30 loads its own code again.** The library the
  older editor built for the project's code was kept, refused because of its
  older reflection ABI, and stayed in use, so the new build could not replace
  it; restarting did not help. The editor now removes libraries that an
  editor with another reflection ABI built, before anything loads them, and
  builds them again. The first time 0.40.1 opens a project, it builds the
  project's libraries once more for this reason.
- **Upgrading a project from 0.30 updates its packages again.** The upgrade
  refused every package with "the registry has no release of it for this
  editor yet (needs engine ?)": it read the engine the latest release needs
  from the installed package's entry, which the registry's never filled. It
  now reads it from the registry.
- **`--build-code` fails when a package could not be installed**, and names
  it. It said "Build OK" when nothing failed to compile, even with every
  package missing.

## 0.40.0 - 2026-11-14

### In the packages
Released with this editor; each package's changelog has the details.
- **The Web platform** (`deki-desktop-integration`): **Build & Open in
  Browser** builds a project with Emscripten into a web page, which the Build
  panel installs the first time.
- **`deki-physics-2d`**, new: rigid bodies, box, circle, capsule and polygon
  colliders, triggers, raycasts, hinges and ropes, on a fixed step.
- **`deki-anbernic-boards`**, new: the Anbernic RG40XX H as a build target,
  installed on its SD card or over Wi-Fi.
- **Tiled maps** (`deki-tiledmapeditor-integration`) come in as drawn:
  isometric, hexagonal and staggered maps, tile objects, animated tiles,
  image and group layers, parallax and blend modes.
- **glTF models** (`deki-3d`), gamepad sticks (`deki-input`,
  `deki-sdl3-integration`), sprite batches (`deki-2d`) and **Pixel Grid** on
  the camera (`deki-rendering`).

### Breaking
- **Positive rotation now draws counter-clockwise** (`deki-rendering`), the
  way children, lights, 3D and physics already turned. A sprite whose rotation
  was set by eye needs the sign of that rotation flipped. Saved scenes are not
  converted; the checklist below lists what to look at.

### Added
- **A gamepad's sticks in the Play view.** Besides the arrow keys, its
  sticks reach the game as sticks (`DekiInput::GetStick`), so a game that
  walks the way a stick points plays the same in the editor as on a
  handheld.
- **What each object in the scene costs to draw.** The `device_profile` MCP
  tool measures a board for a few seconds and returns its `DEKI:PROFILE`
  report as JSON: the frame's stages, each kind of component, the drawing
  paths, and each object (its share of finding what changed, of making and
  drawing its pixels, and why it was drawn again). Plugins reach the same
  through `DeviceProfile.h` (`QueryDeviceProfile`, `ParseDeviceProfile`) and
  `SerialExchange` in `SerialPorts.h`, the serial request the screenshot,
  stats and memory tools use.
- A Getting started guide, from downloading the editor to code running on a
  board. The documentation's front page and sidebar group the guides and
  packages by what they are for.
- **Your first game**, a guide that builds a tiny farm on a Tiled island step
  by step: walking with keys, buttons or taps that find their way round the
  fences, a tower of picked turnips carried to the house to sell, and a HUD
  with a help popup that stays in its corners on any screen. Its soil and turnips are sprite batches and its panels one raised
  procedural sprite, which is what keeps it fast on a small board. **Your first
  app** builds a countdown timer the same way.
- **A checklist of breaking changes when an older project opens.** Each
  breaking change since 0.22 that the editor cannot convert has an entry saying
  what to do, and most scan the project and name what is affected, such as the
  rotated objects in its scenes and the lines of its code that call
  `SetRotation`. A project sees the changes newer than the version that last
  saved it, oldest first, and one with nothing affected sees no checklist. Ticks are kept in
  `deki.json` (`projectChecks`). MCP reads the same list: `run_project_checks`,
  `set_project_check`, and `get_dialog` / `answer_dialog` "close".
- **Update from the project launcher.** A downloaded editor offers a newer
  release there: it downloads it, checks its SHA-256, unpacks it beside the
  install and swaps the folders when you restart.
- A gizmo can take the mouse from the Scene View while the pointer is on one of
  its handles (`SceneView::ClaimMouse`, `IsPointerOnCanvas`).
- Tests that damage valid scene and settings files thousands of ways and load
  them, and a nightly CI job that runs them under AddressSanitizer.
- The Play view reads gamepads, as the keys a desktop build reads them as.
- MCP `get_console`: the Console's newest entries, with level, time, repeats
  and source line, filtered by level and text.

### Fixed
- **`--render-scenes` gives the engine its screen size in every mode.** In
  the default buffer mode the engine said 0x0, so game code that asks for it,
  such as a camera's pixels per meter, got 0 and moved objects to NaN.
- A project opened in a rebuilt editor while its code had a build error now
  gets its packages back once the error is fixed. The failed rebuild at open
  removes the package libraries built for the previous editor, and later
  builds only built the game's code, so sprites, maps and the rest stayed
  missing until the editor was restarted. The next build now builds and loads
  the packages too.
- Files of a type a package brings are imported when the package loads, or
  loads again after a failed rebuild, not only once they change. A project
  opened before its packages had built (a fresh copy, say), or one whose code
  failed to build for a while, left its maps, fonts and the like out of the
  asset list, so the scene drew without them and a firmware build failed
  with "Missing asset" for each.
- The editor no longer crashes when a file in the project's assets is
  removed while it is being imported, as a tool's temporary file often is.
  Reading its time threw an exception nothing caught.
- An image's **Open in Sprite Slicer** button, formerly **Open in Spritesheet
  Editor**, opens the Sprite Slicer. It opened the 9-Slice Editor.
- A click in the Play view reaches the game as an input event, as a touch does
  on a device, and input sources and listeners a game registered are removed
  when Play stops. A rebuild after Play could crash the next run.
- MCP `get_dialog` reports the crash-recovery window (`recoveryDialog`) and
  counts it as blocking: the game stands still behind it.
- MCP `open_scene` says why it did not open: the unsaved-changes dialog is
  asking first (and answering it opens the scene), there is no file, or the
  file could not be read. It named all three each time.
- When the OS drops file change events, as a large checkout can, the editor
  checks the assets against the disk and every package's sources, so nothing
  that changed is left stale.
- A configure no longer stops on one failed download of Ninja, sccache or the
  shader tools. Each is tried up to five times, and its hash is still checked.
- macOS: a file renamed right after the asset watcher started is no longer
  missed. efsw 1.7.3 registers its kqueue watch when it is added; 1.4.1 waited
  for the watcher thread's first pass.

### Changed
- **A version change rebuilds 12 files instead of the whole editor.** The
  editor's and the engine's versions are in generated headers, not compile
  definitions on every file; on this machine a bump went from a full rebuild
  to 3 minutes, two of them CMake's configure.
- The release workflow's Windows and Linux builds reuse CI's compiler caches
  from master (read only), so a release whose commit has been through CI
  mostly compiles from the cache. Linux now compiles through ccache there.
- The release checklist says to build the demo's boards in `deki-demo`,
  whose build folders are warm, rather than in a fresh copy.
- **A configure with nothing changed takes 8 seconds instead of two
  minutes** (engine: the reflection codegen's PCH check works now).
- **Windows CI and the Windows release build cache the editor executable
  and the tests too.** They build without the precompiled header, which
  sccache cannot cache for GCC, and the tests go through sccache like the
  libraries. On this machine a clean rebuild from a warm cache took 1 min
  53 s for the editor and its tests, against 10 min cold; CI's Windows job
  spent 15 min on the two. A local build keeps the precompiled header.
- `EditorBoot.h` includes `<string>` itself rather than through the
  precompiled header.

## 0.30.3 - 2026-11-07

### Fixed
- **Opening a project on a fresh cache no longer warns "AssetRef 'font'
  failed to load" for each text** (engine 0.30.3). The editor makes a text's
  font size a moment after its scene opens, and the miss before that was
  reported as a failure. A file that is there and does not load still warns.
- With deki-3d 0.30.3, the 3D Renderer list says "GPU" in English, not
  "Gpu". Scenes keep their choice; code naming `Mesh3DRenderer::Gpu` changes
  to `GPU`.
- With deki-display 0.30.3, a display destroyed right after its async
  present is turned off no longer races the worker's last signal.

## 0.30.2 - 2026-11-07

### Fixed
- **A Desktop build works on a computer with no compiler of its own**, with
  deki-desktop-integration 0.30.2: it builds with the toolchain the editor's
  download carries (GCC, CMake and Ninja), as the editor's own builds do.
  Before, it looked only for a compiler installed on the computer, and Make
  on Linux, and stopped with "No C++ compiler found".
- `<deki-editor/BundledToolchain.h>` is in the editor library, for package
  builders: `ResolveTool`, `ProjectCxxCompiler`, `ProjectCCompiler` and the
  bundled toolchain's folder, the tools the editor builds everything with.
- `--tool` no longer takes a dead editor's record for a running one when its
  process number has gone to another program; it checks the process is an
  editor.
- **A package switched to a branch stays on it.** `--packages-add <id>
  --version branch:master` checked the branch out but recorded the nearest tag
  below it in deki-packages.json, so the next open or build put the tag back.
  A checkout is recorded as its tag only when it is on one, else as
  `branch:<name>`. And the branch is the one on the remote: a local branch
  made earlier is brought up to it, and left alone, with a message, when it
  has commits of its own.

### Changed
- The release workflow builds a new project from each archive, with the
  packages' master, for the editor and for Desktop, before it publishes
  anything; `dry_run` checks without publishing. CI's Project smoke jobs
  build Desktop too.

## 0.30.1 - 2026-11-07

### Fixed
- **A new project builds for Desktop again** (and the Miyoo Mini, and any
  game built as a program). The build joined the sources it leaves out into
  one regular expression, and CMake takes at most ten groups in one: a
  project leaving out more than ten components, as a new project does,
  stopped at configure with "RegularExpression::compile(): Too many
  parentheses". They are tested one at a time now.
- **An editable package the upgrade renamed updates.** The upgrade changes
  `desktop-os` and `SIMULATOR` in an editable package's files, and a package
  update then refused it for uncommitted changes, while reverting them by
  hand brought the old names, and the upgrade, back. Changes that are only
  those renames are discarded now, since the new version has them, and the
  log says so; any other change still stops the update.
- `--new-project`'s help says the Desktop platform, not "the simulator
  platform".

## 0.30.0 - 2026-11-07

### Fixed
- **A build leaves out a feature that nothing really uses.** The scan for
  which components a game uses read text the compiler never sees as code:
  a string (the demo's keyboard scene prints "Light %d%%"), a comment, an
  enum value of the same name in another scope (`SleepMode::Light`), or code
  inside `#ifdef DEKI_FEATURE_*` or `#ifdef DEKI_EDITOR`. Each kept a feature
  on, deki-rendering's lights in every ESP32 build. A name in a Deki
  namespace, or with none, still counts.
- **Inspector names after a run of capitals read as words**: `draw2DOnGpu` is
  "Draw 2D On GPU" (it was "Draw 2DOn Gpu"), `presentThroughOpenGL` "Present
  Through OpenGL", `HTTPServer` "HTTP Server". A single capital before a word
  stays with it, as a unit's does ("Bandwidth KHz"). GPU and CPU are written
  in capitals. A translation table keyed by an old name needs the new one;
  `tools/ci/check_translations.py` lists any.
- **Wrapped text broke words anywhere** ("Sce nes") in every dialog and
  package window: deki-editor.dll's own copy of ImGui never filled in its
  table of which characters are spaces, since only the editor's copy builds a
  font atlas, so every character counted as one. `Deki::SetImGuiContext` fills
  it in (`ImTextInitClassifiers`).
- **A `--tool` run no longer starts a second editor** on a project whose
  editor is still opening it, or closing it: it waits for that editor, then
  runs in it, or starts one once the project is free.
- **`rebuild`'s errors name what failed**: the package, the project code or
  the engine, from the file the error is in, rather than the step's progress
  text ("Compiling...:").
- **The `main()` check counts only a `main()` the build compiles**: one that
  compiles only with `SIMULATOR` defined (an older package the upgrade did not
  touch) does not stop the build; one under `#else` of that test still does.
- **The `desktop-os` warning names the file** that says it, and for a
  package's own platform file says the package's update renames it, instead
  of always pointing at the project's `platforms/<id>/<id>.json`.

### A project made before this release
- **It opens only once someone agrees to upgrade it.** Before opening, the
  editor works out what it needs, changing nothing (`ProjectUpgrade`): the
  files below, and packages it pins from a release older than this editor
  builds. If anything, the project does not open and the **Upgrade Project**
  dialog lists it; Upgrade does it and opens the project, Cancel leaves it
  closed and unchanged. MCP: `get_dialog` reports it (`upgradeDialog`, with
  the files and packages), `answer_dialog` takes "upgrade" or "cancel", and
  `open_project` takes `"upgrade": true` (without it, such a project is
  refused, saying what the upgrade would change). Command line: `--upgrade`
  (and `--upgrade-project`) agree to it; a `--tool` run that would start an
  editor on such a project says so and stops instead. Editable packages from
  an older release are listed as their developer's to update, and alone do
  not ask, since the upgrade cannot change them.
- **The upgrade gives its own files this release's names**: `desktop-os` is
  `hosted` in its platform files and its editable packages' `package.json`,
  and `SIMULATOR` is `DEKI_HOSTED` on the `#if`/`#ifdef`/`#ifndef`/`#elif`
  lines of `src/` and the editable packages, and in the platform files'
  `defines`. That define is what lets a build by an older package's builder,
  which defines only `SIMULATOR` itself, compile the renamed code: a project
  still on 0.22 packages builds after the change, as checked with deki-demo's
  0.22 set. The Console names each file changed (`HostedRename`). Packages
  from the registry are left to their own release; the editor still reads
  `desktop-os` there, with a warning.
- **And moves its packages from an older release** to the registry's release
  for this editor (`UpdateToThisEditorsRelease`), once the project is open.
- **A package with its own `main()`** (deki-desktop-integration before this
  release) stops a program's build before it compiles, naming the file,
  instead of the linker's "multiple definition of main".
- **A package whose code tests a `DEKI_CAPABILITY_` define it does not
  declare** gets it defined anyway where the platform provides it, with a
  warning to declare it; one from before `filtersTexturesWith` that tests the
  OpenGL define keeps drawing textures filtered, as the old editor did.

### The build says why it failed
- The `rebuild` tool returns `errors` beside `hasErrors`: each failed step's
  error lines (the compiler's, or a command's own output when it could not
  run), led by the package or step (`HotReloadService::GetLastBuildErrors`,
  `BuildErrorLines`). It returned only `hasErrors: true`.
- When no build backend claims a platform because the project's packages did
  not build, the error says so and what they failed on
  (`BuilderRegistry::SetPackageBuildErrors`). It said only "No build backends
  are registered at all", which read as a missing install; with nothing failed
  it says to install the package that builds for that framework.

### Capabilities mean what the packages say
- A package names the capabilities its code tests at compile time in
  `package.json` `capabilityDefines`; a build for a platform that provides one
  defines `DEKI_CAPABILITY_<NAME>` (`CMakeGen::CapabilityDefinesFor`). It names
  the capabilities it draws textures filtered with in `filtersTexturesWith`;
  an image's Filter applies on a platform that provides one
  (`TargetSamplesTextures`, `SetTextureFilteringCapabilities`, read when a
  project opens). The editor no longer names `opengl` itself;
  `PlatformConfig::CapabilityDefines` is gone. deki-rendering, deki-3d and
  deki-sdl3-integration declare `opengl`: a project needs their versions from
  this release, or its desktop build compiles without its OpenGL code.
- `kDekiBuilderAbiVersion` is 4 (`CMakeGen::PackageEntry` gained the two
  lists), so builder plugins are rebuilt with this editor.

### A project can be renamed
- **Project Settings > Project > Name**, and the `set_project_name` tool. The
  name is what the editor's lists and a build's app show (a Miyoo app's label
  and folder); the project's folder keeps its name, as the editor finds a
  project by its folder. Spaces around it are dropped; an empty name, one over
  64 characters or one with a control character is refused, saying why
  (`CleanProjectName`, `Project::SetName`). Before, the name was fixed when
  the project was made.
- A project whose `deki.json` has no name is called after its folder, as the
  project list already showed it, instead of "Unnamed Project".

### `desktop-os` is called `hosted`, `SIMULATOR` is `DEKI_HOSTED`
- The capability a platform provides when an operating system starts the
  game as a program and gets control back when it quits (the desktop
  simulator, the Miyoo Mini) is `hosted`. It was `desktop-os`, which the
  Miyoo Mini, a handheld, provided too. A board whose firmware is the game,
  RTOS included, is not hosted. The engine's entry for such a game is
  `deki-engine-hosted`.
- The old name is read as `hosted` for one release, in a platform's
  `provides`, a package's `platformRequires` and an object's `requires`. A
  platform or package that still says it gets a warning naming the file, and
  the editor saves a platform with the new name
  (`CurrentCapabilityName`, PlatformConfig.h).
- A game built as a program compiles with `DEKI_HOSTED` in place of
  `SIMULATOR` (`CMakeGen::GenerateExecutableCMakeLists`). Nothing in the
  engine or the packages read `SIMULATOR`; code of a project's own that did
  checks `DEKI_HOSTED` now.

### One CMake project for every game built as an executable
- `CMakeGen::GenerateExecutableCMakeLists` (ExecutableCMakeGen.h) writes the
  CMake project for a game built as one program for an operating system: the
  engine as a static library, the packages, the reflection codegen and the
  package init file. It was NativeBuilder's, in deki-desktop-integration; it
  is in the editor library now so another backend builds the same project
  without a copy of it. What differs between them is an option: the
  libraries a backend links (the desktop's SDL3), every installed package or
  only the active ones, engine logs always on or as the build options say,
  and whether the platform's flags are the build's only optimisation (Release
  without CMake's `-O3`, the flags on the engine too). The desktop
  simulator's file is the same as before.
- It builds in the packages a platform's `requiresPackages` names, as the
  ESP-IDF and Tactility builders do (`CMakeGen::AddRequiredPackageDefines`),
  and fails, saying which package to install, when one is not installed.
- It reads the platform it is given for the strip plan and the capabilities,
  not the one the builder was last told about, so regenerating another
  platform's build files from the Build panel uses that platform's.
- Used by deki-miyoo-boards' new Miyoo builder; deki-desktop-integration
  needs this release.

### Assets compile again once
- `kDekiCacheVersion` 9: a model reduced for a board is compiled again (8
  held models whose Detail had collapsed texture seams, which deki-3d no
  longer does: it broke the shape of models like Sponza).

### A settings file that cannot be saved says why, once
- When `settings.json` cannot be replaced, the warning says whether another
  program holds it open (an antivirus, an indexer or a sync tool can) or the
  editor has no permission, that settings are not being saved until it is
  fixed, and where the latest are (`settings.json.tmp`). It is said once, not
  at every save, and again only after a save has worked. Any atomic write
  (`ReplaceFileWith`) names the cause the same way.

### Recover Scenes only when there is something to recover
- A recovery snapshot the same as the scene saved at its path holds no
  unsaved work, so it is no longer offered: opening the project removes it,
  and says so in the editor log. The editor stopped with the scene saved, or a
  crash postponed with Later and saved since, offered the same copy at every
  open. A snapshot that differs, or whose scene is untitled, missing or
  unreadable, is offered as before (`EditorRecovery::SnapshotMatchesSavedScene`).

### Texture filtering, and editing several images at once
- An image's Filter: Point, Bilinear or Trilinear, Default and per platform,
  in the image inspector's Targets cards (`TextureSettings::filter`,
  `"filter"` in its `.data`). A platform without a GPU shows Point, with the
  reason, whatever is set (`TargetSamplesTextures`, `ResolveTextureFilter`).
  The compiled image carries it, and a model's textures follow their images'.
- Selecting several images in the Asset Browser edits them together: a change
  in the image inspector goes to each, leaving their other settings as they
  are, and the inspector says how many it applies to.
- What an asset is compiled from besides its own file
  (`AssetPipeline::RegisterSourceFilesReporter`: a model's material library
  and images) is part of its cache stamp, so a change to one, or to its
  settings, rebuilds it. A change to many at once rebuilds it once, at the
  next tick, and the Console says how many of its files changed.
  `kDekiCacheVersion` 7: every asset is compiled again once.

### One list of a project's platforms
- `ProjectTargets` (TargetCards.h) is every platform the project can build
  for: its own, those its packages offer, and the board packs', the Build
  panel's list. The image and model Targets cards and the Memory panel listed
  only platforms already copied into the project, so a board a package offers
  (deki-lilygo-boards' T-Deck) had no card. The Memory panel's copy of the
  function is gone.
- Choosing the active platform is one operation,
  `BuildPanel::ChooseActivePlatform`: the Build panel's dropdown, the Build
  Platform menu and `set_active_platform` all copy a package's platform into
  the project, save, apply it to the editor and generate its build files. The
  menu only changed the panel's selection, and the tool skipped the build
  files.
- `create_platform`, `set_platform_provides` and `set_active_platform` fill the
  platform registry as the editor does (`ReloadProjectPlatforms`), and put the
  open project's back when they work on another. `set_platform_provides` on a
  platform a package offers copies it into the project first, so the package
  can still update or restore it.
- `memory_report` starts from the same target as the Memory panel: the active
  platform, else the first board (`DefaultEstimateTarget`).

### One form of a property everywhere
- The Inspector's edits and their undo, copy, paste and duplicate, the
  "modified" and "unsaved" markers, the settings files and the MCP tools read
  and write a property through the scene file's own functions
  (`Deki::Scene::PropertyToJson` / `PropertyFromJson`), so a value has one
  form everywhere. `PropertyTypeHandlers.h` is gone.
- Fixed by it:
  - `set_property` and `set_project_setting` set an enum given by name to the
    named value; they used its position in the list, wrong for an enum whose
    values skip numbers.
  - The scene resource read an enum as 4 bytes whatever its size, every asset
    reference as null, and only a component's own properties.
  - Copy, paste and the undo of a delete kept only a few property types:
    Int8/16/64, unsigned, Double and Vector2/3 properties (a mesh's
    `shaderParams`) were dropped, and with them an object's depth (z, tilt,
    scaleZ). They keep everything now.
  - The general property edit command ignored asset references; it sets
    them now.
- Changed for scripts: `get_properties`, `set_property` (its result) and the
  scene resource give values as a scene file holds them: an enum by name, a
  colour as `"#RRGGBBAA"`, an asset by GUID. `set_property` takes those and an
  enum's number or a colour as `[r, g, b, a]`, and refuses anything else,
  saying why, instead of setting nothing.
- Project settings files are written with enums by name from now on.

### Packages bring everything they need
- Installing a package installs its dependencies' dependencies too. Only the
  first level was installed once the registry had been listed:
  deki-lilygo-boards brought deki-display and deki-gps without the deki-spi
  and deki-uart they need, so the project's package build failed.
- Asking to install a package that is already there installs whatever it
  needs that is missing, so a project left short repairs by asking again
  (`PackageManager::InstallMissingDependencies`).

### Depth in the MCP tools follows the project
- `get_object`, `list_objects` and the scene resource show z, rotationX,
  rotationY and scaleZ in a project that declares transform_3d (deki-3d
  does), and only there. `set_position`'s z, `set_rotation`'s x and y and
  `set_scale`'s sz are refused, saying why, in a 2D project, where depth would
  be lost on export. One `WriteTransform` (src/mcp/McpTransform.h) writes an
  object's transform for both the tools and the resource.

### Asset settings per platform, for any asset type
- `deki-editor/TargetCards.h`: the Targets section an image's inspector
  draws (Default, then a card per platform, each able to override it), now in
  the editor library, so a package draws its own asset type's per-platform
  settings the same way (deki-3d's models). The image inspector uses it.
- `SectionAlignedCursorX` and `PropertyLabelWidth` are the theme's
  (`EditorTheme.h`), so the library and the application share one layout.
- An asset encoder can warn as well as fail: `AssetExportContext::warnings`,
  listed in the build's output. Kept beside the platform's version of the
  asset, so a build that reuses it says the same.
- Cache version 6: the editor builds its cache again once (deki-3d's mesh
  files are version 5).

### Builds say what a board does without
- `AssetPipeline::RegisterSceneExportCheck`: a package looks at the scenes a
  build ships, for what its target goes without that the build still allows
  (deki-rendering: a light's shadows on a board without OpenGL). What a check
  says is logged, and listed in the firmware build's output as a warning; the
  build goes on.
- `ShaderCompiler.h` says how an array uniform is named in the GLSL:
  `float4 uLights[16];`'s element i is "u.uLights.data[i]".

### Added
- **HLSL shaders.** `ShaderCompiler` (`deki-editor/ShaderCompiler.h`)
  compiles HLSL to the GLSL OpenGL devices run, GLSL ES 3.00 and GLSL 3.30:
  Slang, Khronos's shader compiler, to SPIR-V, then SPIRV-Cross. The build
  downloads both, pinned (`cmake/DekiShaderTools.cmake`), for Windows, Linux
  and macOS (Apple Silicon); Slang's libraries go beside the editor. Both are
  Apache-2.0. Errors and warnings name the file and line.

### Changed
- An asset an export encoder cannot store for the target stops the build and
  is listed with the encoder's reason (`AssetExportContext::error`). Before,
  one with no cached copy was left out of the build silently.

## 0.22.0 - 2026-10-31

### Added
- **Memory panel** (Window > PERFORMANCE > Memory). Scene works out what the
  open scene takes on a target without running it: the frame buffer or render
  strip, every asset at the size and format it is stored in there, every
  object, against the target's RAM, biggest first, all labelled as estimates.
  Live measures a running game, from Play mode or from a board over its serial
  port: each region with its peak and free space, and every call site grouped
  into the frame buffer, the display driver, images, fonts, tilemaps and so on.
  The Profiler's Memory tab opens it. MCP: `memory_report`, `device_memory`.
- **Help** opens the documentation, the Discord and the page to support Deki,
  in the editor's language where the page has one.
- `--background` opens the editor minimized, never taking focus.
- `EditorTexture` (`deki-editor/EditorTexture.h`): the textures editor code and
  packages draw in the editor, with `AddImageNearest` for sharp pixels.
- The editor has an app icon, the Deki cat, in Explorer, the taskbar and the
  window (`tools/make-app-icon.py` makes it).
- **The editor builds on macOS** (Apple Silicon, Homebrew GCC 16), and CI
  builds and tests it there. SDL3 is built by Apple's clang as a dylib; the
  file watcher uses kqueue. Nobody has run it on a Mac yet. See SETUP.md.

- `EditorUI::ValueText`, `Hint` and `ActionButton`, so a package's own
  inspector rows match the rest: a read-only value in a row, help text lined
  up with the labels, and the outlined button Add Component uses.
- `copy_from_scene` (MCP and `--tool`) copies objects with their children and
  components from another scene file into the open scene, as one undo step.
  References between the copied objects move to the copies.
- Guides: UI widgets (every widget, how to add, style and wire it up, keys
  and focus) and Coming from LVGL (what each LVGL idea and widget is called
  in Deki).

### Changed
- **Agents work where you can see them.** `--tool`, `--script` and
  `--list-tools` on a project no editor has open used to run in a hidden
  editor that closed afterwards. They now open the editor, minimized and
  without focus, run there and leave it open, as they already ran in an
  editor that had the project open. `--headless` never opens one, keeping the
  hidden run, and CI jobs and machines with no display still get it.
- **The editor draws with SDL's GPU API**: Direct3D 12 on Windows, Vulkan on
  Linux, Metal on macOS. OpenGL is gone. A minimized editor still answers tool
  calls and takes screenshots, which OpenGL could not: NVIDIA's driver stalls
  for a minimized OpenGL window, and an editor opened by `--tool` hung on its
  second call. A machine with none of the three gets an error that says so.
- Packages no longer link OpenGL. A package that made textures with `gl*`
  calls makes them with `EditorTexture` instead; `EditorAssets` and
  `EditorUI` texture ids are `EditorTexture` ids.
- Subpixel (ClearType-style) text is drawn in three passes, one per colour
  channel, as SDL's GPU API has no dual-source blending. Direct3D 12 and
  Vulkan have it; macOS shows greyscale text, as macOS itself does.

- **Inspector rows line up.** Arrays (their size, + Add and the empty note),
  the Text box, the sprite's 9-slice borders, Clip's Edit Rect, the tween's
  total and the font asset's settings sit on the label and value columns
  like every other field, with the kit's buttons instead of plain ImGui ones.
- Values too wide for their box: a number drops its unit ("-114" rather than
  "-114 p") and keeps its digits; other text ends in "...".
- Property names keep their acronyms: "I2C Port", "SPI Host", "DIO1 Pin",
  "TX Power dBm", "Use PSRAM" rather than "I 2c Port", "Spi Host". Package
  translations are keyed by the new names.
- Builds the editor starts run at below-normal priority, so a game or a call
  gets the CPU first, and run as many compile jobs as free memory holds
  (about 1.5 GB each) rather than one per core. On an idle machine with
  memory to spare they are as fast as before. `CMAKE_BUILD_PARALLEL_LEVEL` or
  `IDF_PY_BUILD_JOBS` set before the editor starts still win.

### Fixed
- GCC builds no longer fuse `a*b+c` into one rounding (`-ffp-contract=off`),
  so an arm64 build computes the same floats as x86-64.
- A scene's preview in the Inspector shows the whole screen with its anchored
  objects in place; it cropped the top and bottom and drew a HUD title over
  the rest.
- Builds bake the font sizes their scenes use when the editor has not baked
  them yet. The export could always do it, but was never given the package
  that bakes fonts, so a scene never opened since fonts started baking by
  themselves failed the build with missing assets. Baked sizes a project
  force-includes are baked too.
- The editor no longer freezes ("not responding") while an agent waits on a
  build or flash with `wait_for_operation`, or rebuilds with `rebuild`. Both
  waited on the main thread; in a running editor the reply now waits instead,
  and the editor keeps drawing.
- `--render-scenes` bakes the font sizes its scenes use before drawing. Since
  fonts started baking by themselves, a size no text had asked for in the
  editor was missing, and its texts drew as nothing: every text from a fresh
  checkout, and four deki-demo scenes' 11 px captions locally.
- Saving a scene re-saves only the scenes that instance it. Every scene that
  merely named it (a Back button's Scene Link to the menu) was loaded and
  written again too, picking up new default values.
- The Play view passes Tab, Delete, the digit row and common punctuation to
  the game, so widgets can be tabbed between and numbers typed into a spinbox
  or text area. Shifted characters still do not reach it.

## 0.21.0 - 2026-10-28

### Added
- Packages can say which assets an asset uses
  (`AssetPipeline::RegisterDependencyReporter`, per file type), and a build
  ships those too, and theirs in turn: a tilemap's tilesets and their images.
  Before, only the assets a scene named were shipped (and an animation's
  sheet), so such an asset loaded on a board and drew nothing.
- The demo's meadow draws its terrain and hills as two Tiled maps instead of
  112 sprites: on a T-Deck Plus it leaves 43.8 KB of internal RAM free instead
  of 7.5 KB, at 60 fps, and its frames are the same as before on every board.

### Changed
- **Scenes open faster on boards.** Switching scenes on a T-Deck Plus took
  about 0.8 s and now takes about 65 ms: gradients bake far faster (deki-2d),
  and an ESP32 reads the game's data from one image in flash instead of
  LittleFS (deki-esp32-integration). Games can write their own files under
  `F:/`, kept across updates; the game's data is never written. See
  [Platforms](docs/platforms.md#files-the-game-writes).

## 0.20.3 - 2026-10-24

### Fixed
- **The demo loads as a Tactility app again.** Its firmware called the
  engine's GUID code, which used C++ streams that Tactility does not give
  apps, so a T-Deck running Tactility would have refused to load it. The
  engine now prints GUIDs without them, with the same text as before.
- With deki-2d 0.20.1: a short line of text at the start of a wide text box
  no longer hangs the game, and text drawn scaled is back where it was.

## 0.20.2 - 2026-10-24

### Fixed
- **The Windows download is back.** Neither 0.20.0's nor 0.20.1's Windows
  archive was built: the packaging script stopped on removing a scratch
  folder CMake leaves behind (gone in one run, still in use in the next).
  Removing it can no longer stop the script. 0.20.2 is 0.20.0 with that
  fixed, and is the first 0.20 release with downloads.

## 0.20.1 - 2026-10-24

Not released: its Windows archive failed to build, as 0.20.0's did.

## 0.20.0 - 2026-10-24

A release about performance. The packages that carry most of it, released
with it: deki-display (new) and deki-spi (new), deki-rendering, deki-2d,
deki-particles, deki-esp32-integration and deki-lilygo-boards. Each one's
CHANGELOG has the details.

- **Frames that never tear.** A display waits for its panel's refresh: from
  the panel's TE line, or, on a board that does not wire it, from the
  panel's scanline read back (deki-display, `scanlineSync`). The LilyGO
  T-Deck Plus and T-Display S3 AMOLED both run every demo scene at 60 fps
  (the T-Display at its panel's 59.6) without tearing.
- **Faster drawing.** Text, gradients, scaled images and particles cost much
  less; a screen too big for internal RAM is drawn in strips inside it, of
  rows or of columns along the panel's refresh (deki-rendering, deki-2d).
- **More screens.** deki-display drives ILI9341, ILI9488, ST7735, ST7735S,
  ST7789, ST7789P3, ST7796, GC9A01, SSD1351, RM67162 and CO5300 over SPI,
  quad SPI, or 8- and 16-bit parallel buses, and reads GT911, CST816,
  FT5x06 and XPT2046 touch. The LilyGO boards no longer need LovyanGFX.
- **Less to set.** A board package carries its board's tuning; the rest is
  chosen on the device, and its boot log says what and why. The Rendering
  settings `halfWidthFramebuffer` and `interlaced60hz`, never built, are
  gone. New guide: [docs/performance.md](docs/performance.md).
- **A scene opened from Update starts before it is drawn** (engine): its
  first frame is no longer an empty one of the clear colour, and the scene
  it replaces is deleted first.

### Added
- The **Making it fast** guide, [docs/performance.md](docs/performance.md),
  in English, Japanese, Chinese and Korean.
- **A platform can say how big its screen is.** `screenDiagonalInches` in a
  platform file (optional; absent is unknown) is the diagonal the board's
  maker gives. A panel cannot report its size, so the board does, and a build
  carries it to the device, where `Deki::Engine` turns it into pixels per inch
  and meters of glass for layouts that fit a physically small screen. The
  platform editor (Screen Size), the MCP platform tools
  (`screen_diagonal_inches`) and the Build panel show it. The Play view uses
  the previewed platform's, a resolution added with Add... can have one, and
  `--render-scenes` takes `DEKI_RENDER_INCHES`. Nothing to do for existing
  projects: a platform that does not say behaves as before, and an older
  editor reads the new key without complaint. See
  [docs/screens.md](docs/screens.md#size-on-the-glass).

## 0.19.1 - 2026-10-17

### Fixed
- **The Linux download is back.** 0.19.0's Linux archive was never built: the
  packaging script asked CMake for its install folder in a way that needs a C
  compiler named `cc`, and the new build image has only `gcc-16`. 0.19.1 is
  0.19.0 with that fixed, and is the first 0.19 release with downloads.
- Component names set with `DEKI_DISPLAY_NAME` (Desktop GPS, Trackball, ...)
  and the names of the Units and Rendering settings sections are translated.
  `tools/ci/check_translations.py` checks both now.

## 0.19.0 - 2026-10-17

### Added
- **Languages.** Edit > Editor Settings > Language, and the project list,
  switch the editor's language at once and remember it: English, Japanese,
  Simplified Chinese and Korean. Text not yet translated shows in English.
  Noto Sans JP, SC and KR ship with the editor, so Japanese, Chinese and
  Korean file and project names show in any language, and the characters the
  three share take the current language's shapes. How to translate
  editor and package text: [docs/localization.md](docs/localization.md).
- Japanese covers every screen, the Inspector's component and property names,
  tooltips and enum values, the Add Component picker, the Create menu, asset
  type names and the Undo/Redo descriptions. A package translates its own
  names in `editor/lang/<language>.json`, read when a project opens, and its
  own translation wins for its own components and nodes, so two packages (or
  a package and the editor) can translate the same English word differently.
  Logs stay in English.
- **Docs in four languages.** The docs site is built in English, Japanese,
  Chinese and Korean (`/docs/ja/`, `/zh/`, `/ko/`, the same for each
  package's site), with a language menu in the bar that keeps the page. The
  editor guides in `docs/` are on the site now, translated in
  `docs/<language>/`. Component names, descriptions and tooltips come from
  the same tables the editor reads; the API reference stays in English.
  `tools/docs/build_docs.py --languages` builds some of them.
- The Play view's screen size can change while playing or paused. The game
  gets a display of the new size, as if the device's screen changed; the
  pixel format stays the one play started with.
- Screen Anchor's **Update**: Always (every frame, as before) or Once (placed
  on the game's first frame, then left where it is).

### Fixed
- Property names with a digit before a word read as words: `stop1Position` is
  "Stop 1 Position", not "Stop 1Position" (`texture2D` stays "Texture 2D").
- Screen Anchors in the Play view moved to a newly picked screen size only
  after a visit to the Scene view.
- `tools/ci/check_translations.py` skipped every component category and
  description: the comment the codegen writes after a field hid the next one.
  Those texts, shown in the Add Component picker, are translated now.

## 0.18.4 - 2026-10-16

### Fixed
- **A project whose package pins changed builds against the new versions.**
  A pin was applied only when a package was installed, so after pulling a
  project with newer pins (or downloading it again over an old copy) the old
  checkouts stayed, and the project failed to compile against an API they did
  not have yet. Opening a project now moves every intact package onto its
  pin before the first build: one still on the commit the editor installed,
  with no file changed. A package that is not intact (local edits or commits,
  another commit checked out, an editable package on a branch, or a link to
  another folder) is left as it is, with a warning saying why.

## 0.18.3 - 2026-10-15

### Added
- Device screenshots read `RGB565_BE` and `RGB565A8_BE`, from a board built
  with `DEKI_RGB565_BIG_ENDIAN`.
- Package tests: `deki_add_package_tests(... BIG_ENDIAN)` builds a package's
  tests again with `DEKI_RGB565_BIG_ENDIAN`. deki-rendering, deki-2d,
  deki-3d and deki-particles are, and `run-pkgtests-<pkg>` runs both.

### Fixed
- Device screenshots read an RGB565A8 framebuffer at two bytes a pixel; it is
  three.
- **The download builds projects.** A project's code compiles against the
  engine source, the editor's headers, the third-party headers and import
  libraries, which the editor found only in a source checkout around its
  build folder, so every project made with a downloaded editor failed its
  first build at "DEKI_ENGINE_PATH and DEKI_EDITOR_DIR must be supplied". The
  archive now carries them in `sdk/`, and packaging builds a new project with
  the packaged editor, with a PATH of only the system and git, before it
  writes the archive.
- **Windows: the download starts without MSYS2.** The editor links OpenSSL,
  zlib and brotli, which the archive did not carry; it started only where
  MSYS2 was on PATH, and there loaded whichever `zlib1.dll` came first. The
  bundled `cmake.exe` lacked its DLLs (libcurl, libarchive, libuv, ...) the
  same way, and elsewhere exited at once with no output. The packaging now
  ships every MinGW DLL the editor and the build tools need.
- **No crash at startup without OpenGL 3.3.** Where Windows has no OpenGL
  driver for the graphics card (a broken driver install), it gives software
  OpenGL 1.1, which SDL accepts and ImGui's GL backend refuses, and the first
  frame crashed. The editor now says so in an error box, with the displays,
  their adapters and what OpenGL Windows offers, and saves the same text to
  `deki_gl_report.txt` beside the executable. The crash dialog falls back to
  a plain message box the same way.

## 0.18.2 - 2026-10-11

### Added
- `capture_sequence` takes `pointer`: the frames show the agent pointer, to
  record an agent at work. Screenshots still never show it.

### Fixed
- A frame sequence recorded play mode jumping ahead: the game ran on the wall
  clock while each frame was slow to write. While `capture_sequence` records,
  the game now advances one 60 fps frame per captured frame, as the editor's
  own animations already did, and so does the agent pointer's glide.
- **Windows: the download builds projects.** The bundled compiler found the
  C++ headers but not the C ones (`wchar.h`), so the 0.18.0 archive failed its
  own check and was never published. MSYS2's GCC finds the C headers through
  its sysroot, `/mingw64`, which it relocates as `bin/../../mingw64`: the
  toolchain is now bundled as `toolchain/mingw64/`, where that resolves.
- **A sprite that shows one frame of a sprite sheet draws on a device.** A
  scene can name the frame by its own GUID, which the editor resolves but a
  device looked up as a file that is not there, so the sprite drew nothing and
  its animation never ran (the meadow's alien and flyer). Compiled scenes now
  name the sheet, with the frame in `source`, as the runtime expects; scenes
  are compiled again once (`kSceneCompileVersion`).
- A build or flash started from MCP shows in the Activity panel, its output
  and how it ended, like one started from the Build panel. Its output used to
  go nowhere, so a failed build could not be read in the editor.
- A build that fails exporting its assets says which assets, in the build's
  output and its error, not only in the Console.
- `build_status` reports a finished toolchain install or setup as
  `completed` (or `failed`); it said `idle`.
- `set_property` and `get_properties` reach a component's inherited
  properties, such as `sortingOrder` on a sprite or text.
- Windows: a project's packages now build however the editor was started.
  It looked for cmake and ninja only on PATH, so an editor started from a
  terminal opened before MSYS2 was installed, or with MSYS2 not on PATH,
  failed with "'cmake' is not recognized" and left the packages' components
  missing. The editor now puts its toolchain's folder (the bundled one, the
  compiler it was built with, or MSYS2's) on its own PATH for the builds it
  starts, and finds the tools there.
- A window or popup fading out while the font atlas grew drew from a
  texture that had just been destroyed: an ImGui assert in debug builds
  (every frame, so the editor could not be used), blank text in release.
  Its fading picture is now dropped a few frames early instead.
- **Scenes opened during play work.** A scene play mode opens (a scene
  link, `SetRootScene`) loads compiled from the asset cache, and a project
  opened before its packages were built compiled its scenes then: every
  package component was written without its properties - no sprites, no
  text, no references - and the cache counted as current from then on, since
  only the .scene file was checked. A scene's cache now also records the
  component types registered and their properties, play mode recompiles any
  scene compiled against others first, and a scene using a component type
  nothing registers is not compiled at all (a warning names the type; an
  export reports it) rather than compiled without that component's data.
  Projects need nothing: their scenes recompile on the next Play.
- A compiled scene points each text at the font baked for its size, as the
  embedded runtime loads it (`source:size`, or `source:bdf` for a BDF font).
  The step looked TextComponent up by a GUID from before type ids were class
  names, so since 0.11 it did nothing and a text kept the font GUID it was
  saved with.
- **BDF fonts on a device.** An export treated every font as TrueType: it ran
  the TrueType compiler on a BDF file (which fails, logged as an error the
  export then ignored) and looked for a baked form per size, so the BDF
  font's atlas (`source:bdf:atlas`) was never copied or packed and its text
  drew nothing. The export, the asset packs and Deploy Analysis now take a
  BDF font's one baked form and its atlas (`BakedFontGuid`), import the font
  again if they are missing from the cache, and report the export as failed
  if it still cannot be baked.
- **Windows: the ESP-IDF toolchain installs.** Its archive holds symbolic
  links, which tar.exe cannot create without administrator rights or
  Developer Mode, and failing on them failed the whole install ("Failed to
  extract ESP-IDF SDK"): the archive was deleted, its setup never ran, and
  the SDK was left a folder too deep to be found. Links are now left out of
  the extract and put in as copies of what they point to, so an install
  needs no prompt and runs unattended (from MCP too). An extract that still
  fails says why: the error carries tar's last lines.
- A toolchain download is kept until its install succeeds (in
  `toolchains/.downloads`, named by component and version), and an install
  uses an archive already there when it matches the pinned SHA-256. A failed
  install used to delete it, so every retry downloaded it again (ESP-IDF is
  1.8 GB).
- Windows: a tool the editor runs and reads the output of (tar, git) no
  longer crawls when it prints a lot. Its output went through a pipe of about
  4 KB that was drained every 50 ms, some 80 KB/s: listing ESP-IDF's archive
  took over two minutes and ran past its time limit. The pipe now holds 1 MB;
  extracting ESP-IDF takes under 20 s.
- A toolchain install replaces the component's previous copy instead of
  unpacking over it, so an update or a change of archive leaves no mix of
  old and new files.
- Windows: a toolchain's batch files get CRLF line endings when it is
  installed and before its setup runs. ESP-IDF's release archive carries
  them with LF only, and cmd then cannot find their `:labels`: export.bat
  failed every build with "The system cannot find the batch label
  specified", hiding the error it meant to show.

### Changed
- **MCP calls return when their work is done.** `screenshot` returns once the
  PNG is written (or with why it could not be, such as a panel that is not
  drawn); `click`, `drag`, `hover`, `scroll`, `key` and `type_text` once their
  input has played and the editor has drawn a frame after it; `focus_panel`
  once the tab is drawn. They used to return "queued" at once, so a client
  slept for a guessed time or polled for the file. A held reply never holds
  up other calls. `capture_sequence` still returns at once (it records the
  input that follows); poll for its `done.txt`.
- Screenshots are 4 to 5 times faster: a panel about 0.13 s, the whole window
  about 0.26 s. PNGs are written without the per-row filter search and with
  light deflate (files about 4% larger), and the encoder is compiled
  optimised in every build.
- `tools/setup-workspace.sh` is now `tools/get-packages.sh`: it downloads
  the Deki packages (plus the demo and registry) to develop with, and installs
  nothing, which the old name did not say. Same options; call it by the new
  name.

### Added
- **`device_stats`** (MCP): frames per second and the average frame,
  update, render and present times of a connected board over the last second,
  and its free memory, for measuring what makes a game slow on the hardware.
- **`device_screenshot`** (MCP): saves the frame a connected board is showing
  to a PNG, fetched over its serial port, about a second for 320x240. What the
  hardware drew can be looked at, which play mode cannot show. The board's
  firmware answers the request (`DEKI:SCREENSHOT`; the ESP32 HAL does from
  this release); the port defaults to the only one there is.
- `build_status` returns the operation's last output lines (`output`,
  `output_lines` to choose how many, up to 500), so the reason a build failed,
  such as the compiler's error, can be read over MCP.
- Toolchain definitions: a component's `pathEntries` (per platform) are put
  first on PATH while a component's setup script runs, so the script finds
  the toolchain's own tools. ESP-IDF's install.bat runs `python`, and a fresh
  Windows has only the Microsoft Store's stub, which exits with 9009.
- `tools/setup-windows.ps1` and `tools/setup-linux.sh` set a machine up from
  a menu: install the build prerequisites (GCC 16, CMake, Ninja, git-lfs;
  MSYS2 on Windows, SDL3's build dependencies on Linux), build the editor,
  and download the Deki packages. Options (`--build`, `--get-packages`, ...)
  skip the menu for CI. See SETUP.md §2.
- Agent pointer: when an agent works in the editor over MCP, a pointer and a
  label show what each call does and where - the Hierarchy row, Inspector
  property, asset or exact pixel it acts on - and the call runs once the
  pointer is there (0.3 s). It follows drags, does not hold input into a
  running game, and stays out of screenshots. Editor Settings > MCP turns it
  off. MCP clients see each changing call take that much longer.
- A `--script` step can use what an earlier step returned: `"as": "panel"`
  saves a step's result, and a later argument `"${panel.id}"` is replaced by
  its `id`. A script can now create an object and then add components to it.
- `set_startup_scene` CLI and MCP tool: sets the scene the game starts in.
- `set_property` takes a colour as `"#RRGGBBAA"` or `"#RRGGBB"`, as scene files
  write it, as well as `[r, g, b, a]`. Before, a colour given as text was
  ignored and no error was reported.

## 0.18.1 - 2026-10-06

### Fixed
- `--packages-update` installs a project's packages that are missing, at the
  newest version. A project pinned to versions this editor refuses (0.17
  packages in 0.18) could neither restore them nor update them.
- An updated package is marked installed at its new version. A later package
  that required it installed it again at the version the lock remembered,
  undoing the update.
- Updating or restoring a package that another one requires keeps it out of
  deki-packages.json; only packages asked for directly are declared there.
- `--packages-update` skips a package folder linked to a checkout and says so.
  It reported such packages as updated without changing them.
- A package restore that fails says why (for example, a version this editor
  refuses) instead of only naming the package.

## 0.18.0 - 2026-10-06

### Changed
- **New projects start in the current scene format**: qualified component
  names, colours as `#RRGGBBAA`, enum values by name, `formatVersion` 1.
- The asset cache is rebuilt once (cache version 5).
- **Code style.** The editor's code is formatted with clang-format 22 and
  named to the style in deki-engine/docs/codestyle; `.clang-format` and
  `.clang-tidy` at the root are copies of the engine's.
- Public names follow it. Breaking for packages' editor code:
  - `AssetPipeline` callbacks are `onAssetChanged`, `onAssetCreated`,
    `onAssetDeleted`, `onAssetDiscovered`, `onImportAllFinished`.
  - `EditorTheme::Metrics` and `Motion` constants take `k`
    (`Metrics::kInspectorIndent`, `Motion::kFast`).
  - A builder plugin exports `DekiBuilderGetAbi`, `DekiBuilderCreateBuilder`,
    ... and an installer `DekiInstallerCreate`, ...
    `PostInstallDef::unix` is `unixLike` (`unix` is a macro under GCC).
- **Builder ABI 3.** Builders built before this are rebuilt.
- A package or project plugin without the reflection layout export is skipped
  rather than loaded with a warning, the same as one with a different layout.
### Removed
- The project folder migrations: `modules/` to `packages/`, the `project/`
  folder, and the move into `generated/`. A project from before 0.9 is opened
  once with 0.17 first.
- Reading settings from a `packageSettings` block in `deki.json`.
- Looking for crash recoveries under the folder names older editors used.
- The Inspector's editor for `PropertyType::Asset` fields, which nothing used.
- The editor-extension exports `DekiEngineGetEditorCount` and
  `DekiEngineGetEditor`; the factory exports are the only ones.
- The `--flash` and `--port` aliases. Use `--deploy` and `--deploy-target`.
- Readers for forms of these files that the editor no longer writes:
  - a scene's `"class"` key, and 0.10 GUID component types resolved by it;
  - the camera framing read from `settings/framebuffer.json`;
  - platform files with `psramSize`, and lock entries spelled
    `<installer>_component`;
  - a texture target saved as a plain format string, and an asset reference
    stored as a path;
  - the `deki.json` keys `flashGuids`, `displaySettings`, `profilingSettings`,
    `unitSettings` and `assetSettings`, which a save used to drop;
  - the old `.trash` folder, the Play view's old "custom" screen setting, and
    origin records for platforms adopted before origins existed.

### Added
- `move_asset` CLI and MCP tool: moves or renames an asset or folder under
  assets/ with its sidecar, so its GUID and every reference keep working.
- CI checks deki-demo on every board it targets: on pull requests and nightly
  each board's render is compared with tools/ci/golden-demo.txt, and nightly
  each board's firmware is built (`demo-boards`, `demo-firmware`).
- **Screen Anchor** pins an object to a point on the screen, for a HUD. Its
  Inspector picks the point from a 3x3 grid; the Transform's position shows
  greyed out, since the anchor sets it. In the Scene view anchored objects sit
  where they would on the screen the Play view shows, dragging one changes its
  offset, and a line joins the selected one to its point. `--render-scenes`
  places them for the size it renders at. See docs/screens.md.
- `set_platform_provides` takes `cxx_flags`, the platform's C++ compiler
  flags.
- **`--upgrade-project`** re-saves a project in the current format: every
  scene and boot scene, the platform files, deki.json and settings/, and an
  id on every atlas frame (each frame keeps its GUID). It removes the old
  `settings/framebuffer.json`. It first checks that every scene loads with
  every component known and that each file loads back the same; if anything
  fails, it writes nothing and names the file. Keys no component reads are
  listed and kept.
- **Touchscreen controls.** A tap clicks, a drag drags, holding a finger still
  for half a second right-clicks (context menus), and two fingers scroll the
  panel under them. In the Scene view two fingers pan and pinch to zoom, and a
  one-finger drag in the Select tool pans instead of moving the selected
  object (a tap still selects; move by touch with the Move tool's gizmo). A
  finger on a running game in the Play view is the game's touch, pressed at
  once. SDL's own touch-to-mouse emulation is off in the editor window, since
  it pressed the button the moment a finger landed.
- **Panels and buttons move.** A panel fades in when it opens or its tab is
  picked; a floating window also grows into place and fades away when it
  closes. Buttons, menu items and toolbar cells ease into their pressed look
  and back out. Quick (about a tenth of a second) and off with View > Reduce
  Motion, like the rest of the editor's motion.
- **Editor Settings** (Edit > Editor Settings...): Reduce Motion, text
  smoothing, the daily update check and a detailed editor log, in one window.
  Reduce Motion moved there from the View menu.
- The View menu groups its panels: Scene, Project, Build & Deploy and
  Performance.
- The Console's Editor and Debug filters moved into a menu at the right end
  of its toolbar.
- Switching between Assets and Scripts slides the list in from that side,
  and the tab underline glides across.
- The loading screen's bar moves at about 60 fps instead of 20, and the
  Build and SD Card progress bars glide between steps.
- The MCP `click` tool takes `hold_seconds` to keep the button down, and
  `capture_sequence` now records input as it plays instead of waiting for it.

### Fixed
- On Linux the editor loaded a package library a second time when a package
  that links to it loaded first (deki-2d before deki-rendering), so the two
  copies kept separate state. Gradients then baked without the screen's size
  and drew one pixel off at 3x. Package libraries load after the ones they
  link to now, read from each library's own dependency list.
- Package restore works with MSYS2's git. It asked git for the repository's
  root and compared paths, and MSYS2's git answers with paths Windows cannot
  open, so every package was skipped as "not the root of its repository".
- Adding a package installs every package it requires. Requirements after the
  first new one could be skipped: adding deki-lilygo-boards left out
  deki-lovyangfx-integration.
- Moving or renaming the startup scene, or the open scene, in the Asset
  Browser updates deki.json and the editor's path to it. The game started a
  scene that no longer existed, and a save wrote the old file back.
- CI clones the packages its tests read (deki-rendering and the three that
  ship platform templates) with git; the checkout step it used cannot write
  outside the workspace and failed on every run.
- Editors built into the editor (Screen Anchor's Inspector, the asset pack
  editor) are kept when a project opens or packages reload. Opening a project
  with no plugins dropped them.
- A firmware build picks up engine and package source files added after it
  was first configured. It kept the list of files from its first build, so an
  update that added one failed to link.
- **Removing a package works on Windows.** Git keeps its pack files
  read-only, so the delete stopped partway: `--packages-remove` failed with
  "access denied", and a failed install left half a clone behind. Read-only
  files are deleted now, and a linked package folder is removed as a link
  without touching what it points to.
- **A failed build is built again on the next open.** A library whose build
  failed was missing, so nothing counted as stale: the next open built
  nothing, loaded the project without those packages or its own components,
  and `--build-code` printed "Build OK".
- The crash-recovery preview lists the components of scenes saved in the
  current format. It read a key those scenes no longer have.
- The Inspector takes a sprite sheet's frame size from `settings.sprite`, where
  the sidecar keeps it. It read the place older sidecars used, so it showed
  the whole texture's size.
- **Every command on a command line runs.** Only the first verb the
  editor recognised ran and the rest were dropped without a word:
  `--export --verify-scenes` verified and exported nothing, and
  `--clean --build-firmware` only cleaned. They now run in a fixed order
  (package changes, the code build, checks, export, firmware, deploy) and
  stop at the first failure. `--packages-list`, `--list-platforms` and
  `--new-project` cannot be combined with other commands, and say so.
- **`--verify-scenes` and `--render-scenes` fail when something is wrong.**
  Both exited 0 when the project's code did not build (they read the
  previous binaries), when a scene did not load, and when a component's
  type was provided by no package; verify printed "OK" before exiting 1 in
  one of those cases. Each now exits 1 and says which, naming the unknown
  component types. Render still prints a hash for every scene it drew.
- `--render-scenes` honours `--platform`: it rendered the active
  platform's screen (or the 320x240 fallback) whatever target was named.
- **A package pinned in `deki-packages.json` to another version than the one
  installed is reported.** A pin is applied when a package is installed, so
  changing it later did nothing and nothing said so. Opening the project
  warns, `--packages-list` shows the pin next to the installed version, and
  `--packages-restore` exits 1, each with the command that installs the pin.
- `--packages-list` on a folder that is not a project exits 1 instead of
  listing "No packages declared".
- The Build panel no longer slows the editor down while it is open: it
  asked the disk whether the toolchain was installed on every frame.
- Clicking the title of an open menu (File, Edit, ...) closes it. It used
  to close and reopen in the same click.
- Console rows line up: the time and message start at the same place on
  every row, whatever the severity label (WARN, INFO, ERROR...).
- Monospace text (console, inspector values, Play view, build output) is
  crisp and evenly spaced. JetBrains Mono is sized so each character is a
  whole number of pixels wide (a fractional width was rounded up, spreading
  the letters apart) and hinted on both axes. Four panels that drew it
  about a quarter too small now use the intended size.
- **Sharp text everywhere.** Text drawn at a size that was not a whole pixel
  (the console, inspector values, every hand-drawn label) was rasterized at
  the rounded size and then resampled to fit, which blurred it. ImGui now
  draws text at the size its glyphs were rasterized at.
- **ClearType-style text on Windows.** When Windows uses ClearType the editor
  renders subpixel text in the panel's stripe order, and thickens light text
  on the dark theme slightly, as Chromium and DirectWrite do. Greyscale
  otherwise. `DEKI_TEXT_AA=gray|rgb|bgr` overrides it. This is ImGui patch G
  (`cmake/patches/imgui-subpixel-text.patch`), applied at configure time.
- No false "checked out at 0.16.0 but the lock pins 0.17.0" warnings after
  a `git pull` in a package checkout: the editor asks git which release the
  checkout is on and fixes its install record. A real mismatch is reported
  once, not on every refresh.
- **Undo after removing a component no longer crashes.** Remove Component,
  undo it, then undo an earlier change to that component: the editor wrote
  into a deleted component. Undo now restores the same component, in its old
  place. Steps that refer to something deleted are dropped from the history,
  and the history is cleared when packages hot reload.
- A crash saves the recovery copy of your scene first, before it writes the
  crash report. A second fault while reporting used to lose it.
- New Project asks about unsaved changes before opening the new project. The
  MCP `open_project` and `create_project` tools refuse while the scene has
  unsaved changes, unless given `discard_changes: true`.
- A `.data` file that does not parse (a git merge conflict) is never written
  over. The asset keeps the GUID still written in it, and the error says
  which file to fix. The Sprite Slicer and 9-slice editor refuse to save over
  one too.
- A lost `.data` file is recreated with the GUID the asset had, so scenes
  that use the asset keep working.
- Copying an asset together with its `.data` file no longer overwrites the
  original's cache: the copy gets its own GUID first.
- Renaming or moving an asset outside the editor while it is open keeps its
  GUID and cache. Scenes that used it showed nothing until a restart.
- **Export and firmware builds fail when something is wrong**, and say what:
  a scene that does not load, an asset a scene uses that is not in the
  project, a boot scene that does not compile, or project code that did not
  build. They used to report success and ship without it.
- An unknown command-line option is an error. It used to be ignored, and the
  editor opened its window instead of running the command.
- A project whose `packages/` or `generated/` folders are links to another
  folder is not opened: the editor deletes files in them, and those deletes
  would land in the linked folder.
- Quitting with MCP requests still queued no longer hangs for up to 15
  minutes.
- The package lock lists the project's packages only, not every package in
  the registry.
- **Sprite frames keep their identity.** A frame's GUID comes from an id kept
  in the image's `.data` file, not from its position, so a new grid size or a
  fresh auto-detect no longer points scenes and animations at a different
  frame. Frames that keep their rectangle (or mostly overlap) keep their id;
  per-frame 9-slice borders follow it. Sheets that were never re-sliced keep
  the file and the GUIDs they had.
- Saving a scene keeps a prefab instance's overrides when the prefab cannot
  be loaded at that moment (a merge conflict, a newer editor). They were
  dropped.
- A component no longer picks up property values of a deleted component that
  happened to sit at the same memory address. They were written into the
  scene on every save.
- **Projects under folders with non-ASCII letters work on Windows**
  (`C:\Users\José\...`): the editor runs with UTF-8 as its code page, so
  scenes and `.data` files there load. Folder names with spaces or such
  letters also build: the code's build target replaces what CMake does not
  allow.
- New GUIDs use 122 random bits; they had 32, so two assets could collide in
  a big project. When two `.data` files carry one GUID, the same file keeps it
  on every machine (the first by path), not whichever the folder listing
  showed first.
- A compiled cache is rebuilt whenever its source or `.data` file is not the
  one it was built from, also when a backup restored an older file. Caches
  are written in one step, so a crash cannot leave a cut-off one that looks
  current. Exports also rebuild a target's copy when the screen's colour
  format changes.
- The strip plan works with packages that are links to a checkout (it
  stripped nothing), and an unknown `--platform` is an error.
- Platform files with an unsafe id (`../`) are not loaded; line breaks are
  removed from display names, which are written into build files.
- The package lock records the commit of each package's version, and a
  restore refuses when that version now points at a different commit.
- Fixed races: SD card deploy progress, Serial Monitor Clear, a toolchain
  install finishing, a firmware build's status after a package reload,
  package restores on a slow network, and symbol lookup during a crash
  report. The MCP server no longer keeps every reply for an event stream
  nobody opened.
- **Devices refuse damaged files instead of crashing.** Sizes read from a
  texture, sprite, Tiled map or mesh file are checked in 64 bits, so a
  corrupt one can no longer wrap to a small buffer on a 32-bit board and be
  written past; the allocator refuses impossible sizes. Maps need chunk
  sides of 1 to 1024 tiles (the baker says so when a map has more). A scene
  or a pinned asset too big for the free RAM fails to load instead of
  resetting the board.
- **Opening a project from someone else cannot run code it carries.**
  Libraries in `generated/runtime/` that this editor did not build on this
  machine are removed before anything loads; the build makes them again
  (usually a relink, a few seconds once). A project's own git settings
  (hooks, fsmonitor) never run when the editor uses git in its packages, and
  git is not run at all in a package whose `.git/config` has filters or
  other commands.
- Board pack downloads work on Windows: every download stopped at the first
  zero byte, so their zips arrived cut off. Downloads also give up after 5 s
  without a connection or 30 s without data, as on Linux.
- Project settings, platform files, prefab apply and crash-recovery notes are
  written in one step. A settings file that does not parse (a merge
  conflict) is reported and left alone; it used to be reset to defaults on
  the next save.
- **Deleted assets can be recovered for 7 days**, from
  `generated/trash/` (it was `.trash/`, which could end up in git). They
  were removed for good when the undo history let go of the delete, or on
  the next open.
- Crash recovery keeps scenes with the same file name apart (two
  `main.scene` files overwrote each other's snapshot), and the list shows
  each scene's path in the project. The recovery folder's name no longer
  depends on the compiler, so a recovery survives an editor update.
- When packages cannot be rebuilt after an editor or engine update, the
  libraries built for the old version are not loaded (they crashed the
  editor); the error says to fix the build. A package that fails to load no
  longer takes every other package's components with it.
- On Linux, the file that lets other programs drive the editor (its MCP
  token) is readable only by you.
- ESP32 boards: PSRAM works on the classic ESP32 (every PSRAM allocation
  failed there), WiFi initialises the flash storage it needs, and Bluetooth
  starts on first use instead of before FreeRTOS was running.

## 0.17.0 - 2026-09-30

### Added
- **Drive a running editor from the command line.** Every windowed editor
  runs its MCP server on a free loopback port and publishes it per user
  (`%APPDATA%/DekiEditor/sessions/<pid>.json`). `DekiEditor --tool`, `--script`
  and `--list-tools` on a project an editor has open run in that editor, so
  their changes show up live. See [SETUP.md](SETUP.md#8-mcp).
- **MCP `frame_timing`**: where an editor frame's time goes. The first call
  starts counting; the next reports the average and longest frame, the main
  loop's phases, and every panel and custom editor, slowest first.
- **Started minimized, the editor stays in the background.** Launched with
  `start /min`, a "Run: Minimized" shortcut or `-WindowStyle Minimized`, it no
  longer maximizes itself into the foreground; it comes up inactive and
  restores to maximized when clicked.
- **Opening a project shows what it is doing, every time.** The progress card
  (installing packages, building, loading packages, importing assets, with the
  package or file) used to show only while the editor itself started; opening
  a project from the project list, a dialog or MCP sat on a window that did
  not repaint. It now covers every open, including the plugin build after it,
  and names two steps that were silent ("Checking platforms", "Checking build
  tools").
- **Simulate a board.** The Build panel's **Simulate in QEMU** (or `--simulate`
  with `--build-firmware`/`--deploy`, or `simulate` on the MCP `build_firmware`
  and `deploy_build`) builds a board's firmware for its backend's simulator:
  the board's boot steps plus the simulator's, in a copy of the boot scene, in
  its own build directory, with an SD card holding the assets of a target
  that keeps them on one. The board's `boot.scene` and firmware are not
  changed. `--build-firmware --deploy` now builds, then deploys. See
  [docs/platforms.md](docs/platforms.md#simulating-a-board).
  - Builder ABI 2 gains `BuildOptions::simulate` and
    `ITargetBuilder::SupportsSimulation`, `GetSimulatorName`,
    `MakeSimulationBootScene`; the SDK gains `AddSimulationSteps`.
- **Images are stored for the screen they are shown on.** A texture's Format
  is Automatic by default (RGB565 or RGB565A8 on an RGB565 target, RGB888 or
  RGBA8888 on a full-colour one), can be fixed for every target, and can be
  overridden for one target: the texture inspector's **Targets** section is a
  stack of foldable cards, Default (for every target) first, then one per
  target (its name and the memory the image takes there, then its own
  values); picking a value in a target's card overrides it
  (`settings.texture.targets`). The Data section (the editor cache's size, alpha flags and source
  size) is gone: it described a copy no target ships. The export stores each image as its target
  wants it; `--export --platform <id>` exports for a target other than the
  active one. The editor's cache follows the active platform. 3D models take
  the same settings. See [docs/screens.md](docs/screens.md).
  - Packages add an asset type's per-target encoding with
    `AssetPipeline::RegisterExportEncoder`, next to their cache handler.
  - The Play view has a pixel-format dropdown next to its screen picker; play
    renders in it. `--render-scenes` takes `DEKI_RENDER_FORMAT`.
- **Max Size**, like Unity's: an image whose larger side is over it is stored
  scaled so that side is exactly Max Size. Set in the Targets section's
  Default card for every target (None, the default, never shrinks) and
  overridden in a target's card. A shrunk sprite keeps its world
  size and its frames, and the editor shows the active target's size. See
  [docs/screens.md](docs/screens.md).
  - The sidecar's per-target entry is an object, `{"format", "maxSize"}`; the
    older `"<id>": "<format>"` still reads, and a save writes the object form.
    `<deki-editor/TextureSettings.h>` reads and writes it (`ReadTextureSettings`,
    `WriteTextureTarget`, `MaxSizeDims`).
  - A shrunk texture has a SourceSize chunk (type 4) with its image's size;
    `TextureImporter::WriteTexFile` takes it and `ReadSourceSize` reads it.
    Frames, nine-slice borders and tilesets stay in the image's pixels.
    `EditorAssets::LoadTexture` and the asset browser report the image's size.
- MCP input tools: `click` (left, right, middle, double), `hover`, `scroll`,
  `key` (with Ctrl, Shift, Alt) and `type_text`. A point is given in the pixels
  of a panel's screenshot, so it can be read off one and clicked. Input goes
  through Dear ImGui's own queue: the window needs no focus and the real
  cursor does not move. A screenshot asked for after input waits for it.
- MCP `select_asset` (`path` or `guid`) selects an asset as clicking it in the
  Asset Browser does, so the inspector shows its settings.
- **One project, any screen.** Each target renders at its own resolution and
  the camera decides how much world that shows: its **Ortho Height** (meters,
  top to bottom; the width follows the screen) or a vertical field of view,
  and **Pixel Perfect** for whole-number scaling and art-grid snapping. A
  bigger screen of the same shape shows the same world, drawn bigger. See
  [docs/screens.md](docs/screens.md).
  - The Play view's toolbar picks the screen to preview, as Unity's Game view
    does: Free Aspect (the panel's size), an aspect ratio (16:9, 16:10, 4:3,
    3:2, 21:9, 9:16), any platform's screen, or a custom resolution. Play runs
    at it, and the view shows it pixel for pixel, cropped to the panel, never
    resized to fit. The choice is remembered per project.
  - The camera's inspector says what it shows on the previewed screen, and
    its gizmo outlines it.
  - `DEKI_RENDER_SIZE=WxH` makes `--render-scenes` render another screen size.
  - Scene migrations: `Deki::RegisterComponentsMigration` lets a package
    rewrite an object's saved components before they load, for changes a
    rename cannot express.
- **A platform adopted from a package can be updated and restored.** Choosing
  a platform a package offers still copies it into the project, where it is
  edited like any other. The copy now remembers what it was copied from
  (`platforms/<id>/origin.json`: the package, and the template as adopted), so
  the Build panel shows `From package <id>`, whether the project has modified
  it, and whether the package has changed it since.
  - **Update** takes what the package changed and keeps what the project
    changed, setting by setting, and file by file for the boot scene. Where
    both changed the same thing the project's is kept and named.
  - **Restore defaults** replaces the copy with the package's version. Files
    only the project has are left.
  - A copy the editor merely re-saved, or whose line endings git changed, does
    not count as modified.
  - Platforms adopted before this get a record the next time they are used,
    if they still match the package. One that differs can be restored, not
    updated: nothing says whose change it was.
  - CLI: `update_platform`, `restore_platform`, and `origin` on each entry of
    `list_platforms`.
- [docs/platforms.md](docs/platforms.md): what a platform is, how a package
  ships boards, and adopting, updating and restoring one. `deki-lilygo-boards`
  (T-Deck Plus, T-Display S3 AMOLED) is the first package that is only boards.
- CLI `open_panel`: open or close a panel by id, as the Window menu does.
  `list_panels` and `focus_panel` only see panels that are already open.
- **Packages can add command-line tools.** A `CliTool` (`deki-editor/CliTool.h`),
  registered with `REGISTER_EDITOR`, appears in `--list-tools` and the MCP
  server while its package is loaded, and is callable from `--tool` /
  `--script` like the editor's own. A package that brings its own kind of
  content brings the tools that author it: deki-nodegraph's graph tools are
  the first.
- CLI `create_asset`: a new asset of any registered type (e.g. `FsmGraph`),
  with the content the Asset Browser's Create menu gives it, imported at once.
- CLI `open_asset`: open an asset in the window that edits it, as a
  double-click in the Asset Browser does.
- CLI `answer_dialog` also answers the crash-recovery window with `later`
  (dismiss, keep every recovered file). Restore and Discard are not offered:
  they overwrite or delete a person's work.

### Changed
- **A target keeps its assets in internal or external storage**
  (`assetStorage` in the platform, **Storage > Assets on** in the platform
  editor; only a platform that provides `external-storage` can choose
  external). Internal, the default, ships the assets in the build: an ESP32
  board flashes them with the game, its data partition taking the rest of the
  flash (about 13 MB on a 16 MB board), and the build says so if they do not
  fit. The desktop simulator and Tactility take them the same way, so neither
  needs `--export` first any more. External leaves them to SD Card Deploy. A
  board with no SD card can now run a game. See
  [docs/platforms.md](docs/platforms.md#where-the-assets-go).
  - The per-asset **Flash / SD Card** choice is gone: no build ever read it.
    `flashGuids` is dropped from `deki.json` on save, and the Deploy Analysis
    panel loses its Target column.
  - `dproject.bin` is `project_data.bin`.
  - `set_platform_provides` takes `asset_storage`.
- Deploy's **Referenced** and **Force Include** rows are one row, **Included
  in builds**: ticked and locked when a scene uses the asset, a checkbox
  otherwise.
- The asset inspector's heading is the asset's name as a title, set like an
  object's: `dirt_a.png` reads **Dirt A**.
- **No project-wide colour format.** The framebuffer takes the display's
  format; the Framebuffer settings' `colorFormat` is gone and `dproject.bin`
  no longer carries one. A platform's `colorFormat` is its screen's, which
  Automatic images are stored in.
- Frame capture (F9), `--render-scenes` PPMs and the editor display handle
  every framebuffer format; ARGB8888 frames were shown with red and blue
  swapped.
- **Project Settings > Framebuffer is gone.** Its size becomes every camera's
  framing: a scene's camera converts when the scene loads, to an ortho height
  of the old `targetHeight` in meters, divided by how close the camera was
  (its `pixelsPerMeter` over the project's), so it looks the same on a screen
  of the old shape. `framebuffer.json` stays on disk for scenes that have not
  loaded yet; nothing reads it otherwise.
- **The scene view shows the world at the project's pixels per meter**,
  whatever the scene camera shows. The rectangle drawn when a scene has no
  camera is the previewed screen; it used the hard-coded 320x240 as meters.
  `--render-scenes` and a scene's thumbnail render at the active platform's
  screen.
- A target's framebuffer is its display's size, so the exporter no longer
  writes the platform's screen size into `dproject.bin`, and ESP-IDF builds no
  longer define `DEKI_SCREEN_WIDTH`/`HEIGHT`. The desktop and Tactility window
  builds still do: they are the size of the screen those windows emulate.
- MCP `project` info no longer reports `displayWidth`/`displayHeight`: the
  project has no screen size of its own.
- **"Strip unused packages" is on by default.** A package none of whose
  components a target uses is left out of that target's build, not only its
  unused features. Packages without components (buses, drivers) are kept
  whenever something kept needs them. A project that saved the setting keeps
  its choice (`settings/build.json`); others get the new default. On the
  LilyGO targets it took FSM, tilemap and tween out of the firmware, about
  49 KB each.
- **A package feature can name its own `requires`.** Those packages are not
  installed with the package; whoever uses the feature brings them (a board
  package, typically). A build pulls them in only while the feature is on,
  and says so when a feature in use lacks one. `deki-input`'s keyboard needs
  `deki-i2c` and its trackball `deki-gpio` this way, so a desktop project
  installs neither.
- `deki-editor/ShellCommand.h`: `RunShellCommand`, one shell command line with its
  output streamed back line by line and a cancel that reaches the whole process
  tree, for the tool steps a build backend drives (an SDK installer, a checkout,
  a vendor build script). The editor's toolchain setup step now uses it
  instead of its own process-and-pipe code, and so can a backend.
- **A toolchain component installed at a version other than the one its
  backend pins shows as needing an update**, without a network check. It used
  to count as installed. The ESP32 package uses this to require ESP-IDF 6.1.
- MCP `set_platform_provides` also takes `external_memory_size` and
  `display_name`, so an existing platform's memory can be changed without
  editing its JSON, and `screen_width` with `screen_height` (both or
  neither) for its resolution.
- MCP `set_project_setting` sets a Project Settings value (e.g. section
  `Core`, `targetFps`) and saves the project.
- MCP `duplicate_object` also takes `name`, `x`/`y` and `parent_id` for the
  copy. A `--script` cannot hand one call's returned id to the next, so
  laying out copies from the command line was not possible before.
- **The editor ships no build backend, and knows none.** Building for a target
  is done by a backend that arrives in a package's editor-side DLL (or as a
  plugin under `~/.deki-editor/builders/`, or a directory named by
  `DEKI_BUILDER_PATH`) and claims a framework id; a platform names its
  `framework` and gets whichever backend claims it. The ESP-IDF backend is in
  deki-esp32-integration and the desktop one in deki-desktop-integration, so a
  project has to have the package for a target installed to build for it. A
  platform that names no framework gets no backend: there is no default, and
  none is guessed from the platform's other settings any more. Builder ABI 2;
  the public interface is `deki-editor/build/TargetBuilder.h`.
- **A framework's own package manager comes from a package too.** Installers
  are found by an id they declare, which the lock file records as
  `"installer"`. Existing project files need no change: a `"source"` that is
  not `github` or `custom` is the installer's id (`espidf` always was), and an
  older lock's `"<id>_component"` type is read for the id in it.
- **A platform file describes a platform, not a microcontroller.** `mcuChip`,
  `flashSize`, `cpuFreqHz`, `displayDriver`, `displayBus`, `pins`,
  `requiredLibraries`, `uploadBaudRate` and the rest are settings of the
  backend that builds for such a board, in `frameworkOptions`. **Nothing to do:**
  every top-level key the editor does not own is read as the framework's, so
  existing files load as they are, and saving one writes them nested.
  `psramSize` is now `externalMemorySize` (the old key is still read); it is
  what grants packages `memory:external`.
- **The editor has no platform of its own.** The desktop simulator's platform
  file and boot scene are offered by deki-desktop-integration
  (`<package>/platforms/<id>/`), and any package can offer platforms the same
  way. A project adopts one by having it copied in - when it is opened on that
  platform, switched to it, or built for it - after which it is the project's
  own file. Two packages offering the same id is reported, not resolved by
  guessing, and a platform nobody offers is an error rather than a substitute.
  **Projects that already have `platforms/native_simulator/` are unaffected;**
  one that relied on the built-in fallback gets the same files copied in the
  next time it is opened, provided deki-desktop-integration is installed.
- **What a new project starts with is `resources/starter.json`** beside the
  editor: its packages and its platform id. There is no built-in list behind it.
- **"Flash" is the backend's word, not the editor's.** A backend defines its
  deploy step: its verb ("Flash" for a board, "Run" for the desktop), and what
  it can be aimed at (serial ports for a board; nothing to choose for the
  desktop, which used to be handed a port and ignore it). The Build panel shows
  that verb and those targets. CLI: `--deploy` and `--deploy-target <id>`;
  `--flash` and `--port` are accepted as the same thing. MCP: `flash_firmware`
  is now `deploy_build`, and takes `target` where it took `port`.
- MCP `create_platform` takes `framework_options` and `external_memory_size`;
  `mcu_chip`, `cpu_freq_hz`, `flash_size`, `psram_size` and `psram_mode` are
  gone. `set_platform_provides` takes `framework_options` (merged key by key)
  where it took `sdkconfig`. `--list-platforms` no longer reports `mcuChip`.
- The profiler's memory view says "External" where it said "PSRAM", following
  the engine.

### Fixed
- **The editor crawled on a scene with many sprites.** Sizing a sprite (which
  the scene view does for every sprite, every frame) logged two lines when the
  sprite shows a whole image rather than a sheet frame: thousands of
  "SubAsset not found" lines a minute in Editor.log and the Console.
- **An open project rebuilt itself every few seconds.** The source watcher
  took changes inside a package's `.git` for source edits, and the package
  check it triggers runs git, which changes `.git` again.
- **Play mode refused any screen but the one it last had** ("Play mode could
  not get a 320x240 framebuffer" after picking 320x240 in the Play view): the
  engine resized its framebuffer for a new display only after an
  `Initialize` the editor never runs. Fixed in the engine.
- **Opening a project is several times faster.** A warm open of deki-demo went
  from 6.7 s to under 1 s (Debug build):
  - the asset cache threw its format stamp away as an orphan, so every open
    wiped the cache and recompiled every asset;
  - every launch copied every package library to its working copy again;
    copies are now kept and refreshed only when stale;
  - the package scans walked each package's `.git` (and `generated/`, build
    output) file by file;
  - an import refreshed the asset browser once per asset, and wrote
    `guids.json` once per asset; both now happen once;
  - the build tool check started a process per probe and asked again on every
    open; it looks tools up on PATH itself, keeps its answers for the session
    and runs in the background while the window comes up;
  - the progress card redraws at most every 50 ms, not once per asset.
- **No more console windows flashing on project open.** The build tool check
  used `_popen`, which opens a console per call in a windowed program.
- **Every editor close crashed during exit** (a crash box after the window
  closed): the builder registry's static destructor destroyed builders whose
  package libraries were already gone. The live session file is also removed
  on exit now.
- A project configured by another editor build (a different compiler path)
  failed its first build after minutes, "DEKI_ENGINE_PATH and DEKI_EDITOR_DIR
  must be supplied": CMake discards such a cache and the values passed with
  it. The editor now wipes the build directory and configures again.
- The MCP server bound its port on its own thread and failed silently when it
  was taken, reporting itself running while nothing answered. It binds before
  `Start` returns and says so when it cannot.
- **A project opens in one editor at a time.** Any number of editors can run,
  but opening a project another editor has open is refused with a message
  naming that editor's process (a toast on the project list, an error line on
  the command line, an error from MCP `open_project`), and the editor keeps
  the project it had. Two editors on one project rebuilt the same package
  libraries and wrote the same scenes. The lock is the operating system's, on
  `generated/editor.lock`, so an editor that exits or crashes releases it.
- A package with no code, only boards (a `package.json` and `platforms/`,
  like deki-lilygo-boards), could not be installed: the installer wanted a
  `package.cmake` and refused it as "Not a valid Deki package".
- The MCP `build_firmware` built without the editor, so the firmware had no
  boot payload and no defines from the project's scenes. It builds as the
  Build panel and `--build-firmware` do.
- Changing a texture's settings in the inspector did not rebuild its editor
  cache. The sidecar was reimported while its file was still open, so the
  import read it empty (and made up a GUID for the image), and under its
  absolute path, which the pipeline does not key assets by.
- **Every dropdown opened with its options invisible.** The list's fade-in
  asked whether the combo's own id was an open popup, but Dear ImGui opens the
  list under a different id, so the fade never started and the options were
  drawn fully transparent. Found by the new MCP `click`.
- Saving a platform in the platform editor dropped what the dialog does not
  show (its capabilities, required packages, colour format and backend
  options); it now starts from the platform as loaded.
- Force-included assets now ship in every export (`--export`, the
  simulator, Tactility), not only in an SD card deploy.
- A texture set to RGB888 failed to import: the writer had no RGB888 case.
- **A component renamed or moved to another package was stripped from builds**
  while scenes still used it. The usage scan counted the name the scene was
  saved with; the scene loaded as the new component through
  `DEKI_FORMER_NAME`, but its code was left out. Found on the LilyGO boards,
  whose power pin step moved from the ESP32 package to deki-gpio: the pin
  would never have been driven. The scan resolves former names now.
- The Package Manager shows what each feature needs beyond its package, and
  whether that is installed.
- **A package's boards did not appear until the project was reopened.** The
  platforms a package offers under `platforms/` were only read when a project
  opened or a build started, so installing a board package left the Build
  panel's target list unchanged. Installing or removing a package now reloads
  the list at once. Boards the project has already adopted stay.
- Editing a platform that a package offers but the project had not adopted yet
  saved only its JSON, leaving it without its boot scene. It is adopted first.
- Deleting a platform that came from a package removed it from the target list
  until the project was reopened. It goes back to being on offer.
- **A failed package rebuild was invisible on the command line.** Opening a
  project whose package sources changed rebuilds them first; when that build
  failed, its errors went only to the Console panel, which a command-line run
  never shows, and the "rebuilding" notice was an editor-level log line it
  does not print. The verb then ran on the previous binaries as if nothing had
  changed. A headless run now says it is rebuilding and, on failure, prints
  the compiler's own error lines. Linker errors ("undefined reference to",
  "multiple definition of") are recognised as errors too; only their closing
  "ld returned 1" was, which names nothing.
- **Animated characters were missing on every exported target.** A sprite
  that shows one frame of a sheet refers to the frame's own id, and the
  export scan read scenes as saved, so it never added the sheet the frame is
  cut from (nor the sheet an `.anim` plays). The compiled scene already loads
  a frame through its sheet, so on a device the sheet was simply absent and
  the sprite drew nothing, with no error. The export now adds each frame's
  sheet and each animation's sheet. Re-export (`--export`) to pick it up.
- **No project configured on Linux.** The generated project build ordered the
  game DLL after its reflection codegen through a variable named for the
  tag's old spelling (`project/src`), which is never set. CMake 4.4 accepts the
  empty `add_dependencies()` that left, so on Windows the ordering was simply
  missing; Ubuntu 24.04's CMake 3.28 rejects it, so every project failed to
  configure and opened with no components. It now names the tag it registers.
- A build backend is told which platform it is serving before it is asked
  anything about it. One backend serves every platform of its framework, and
  the toolchain status and install, and whether and where it can deploy, were
  asked of it with no platform or with the last one it built - so a backend
  whose platforms differ (a device app needing ESP-IDF, its simulator not)
  answered for the wrong one. The Build panel binds it too, though never
  under a running build.
- `BuilderRegistry.h` did not include `<cstdint>` for `SIZE_MAX`, which only
  MinGW's headers happened to supply; the Linux editor did not compile.
- A toolchain's setup step did nothing and reported success when the editor
  was started from Git Bash or MSYS2: ESP-IDF's installer exits quietly when
  it sees `MSYSTEM`, so a new ESP-IDF was left without compilers. Setup
  scripts run with `MSYSTEM` cleared, as the builds already did.
- `tools/ci/check_allocations.py` still looked for packages in `../modules`
  after the checkout was renamed to `../packages`, and passed while checking
  only the engine.
- `--toolchain-status` and `--install-toolchain` answered "No build backends
  are registered at all" for every project once backends had moved into
  packages, because they ran without opening the project. They open it now.
- A backend built against another layout of the structs it exchanges with the
  editor crashed the editor instead of being refused. The load handshake now
  covers `CMakeGen::PackageEntry` as well as `PlatformConfig`.
- The simulator's engine was compiled for 320x240 RGB565 whatever the platform
  said, so the renderer was set up at one size while the game was built for
  another. See the engine changelog.
- A package's dependencies declared under any framework other than the two the
  editor used to ship were reduced to bare names; a declaration is now handed
  to its backend exactly as written.

### Removed
- The serial "storage mode" half of the asset deployer (send `STORAGE_MODE`,
  wait for the device to reappear as a USB drive, copy, send `EXIT_STORAGE`).
  It was one target's firmware protocol, it lived in the editor, and nothing
  called it; the SD Card Deploy panel only ever copied to a drive, and still
  does. A device-link transfer belongs in a backend's deploy step.
- `ProjectTemplate::CopyBundledComponents`, whose source directory nothing ever
  populated; the `"esp32-"` release-asset special case; the pre-0.10 platform
  `"type"` key.

## 0.16.0 - 2026-09-16

### Changed
- **A setup that reaches outside the editor now waits for Play.** Package
  setups used to run at one moment, when packages finished loading, so opening
  a project was enough to make deki-gps ask a third party where the machine
  was. A package chooses its moment now, and the editor runs the Play ones from
  InitPlayMode. Both are still idempotent, so a second Play repeats nothing.
- **Packages live in their own namespace.** Every package component was
  declared at global scope, which made a component's identity a bare class
  name: the name a scene file stores and the name the registry keys on. Two
  packages defining one name collided there, and the loser's instances were
  then read through the winner's field table. Each package now has a namespace
  (`Deki2D`, `DekiRendering`, and so on) and every component carries
  `DEKI_FORMER_NAME` with the name it used to be saved under, so existing
  scenes load unchanged and are written back qualified on the next save.
- **Enums are stored by name.** A scene held a bare integer, so appending to an
  enum or reordering one silently changed what every saved file meant. The
  reflection tables now carry each enumerator's underlying value beside its
  name, scenes and settings write the name, and a number still reads. This also
  fixed the inspector writing a list position where the loader read a value,
  which is silently wrong on any enum not numbered 0, 1, 2.
- **A component can be renamed.** `DEKI_FORMER_NAME("Old::Name")` above a class
  records a name it was saved under, repeatable so a class renamed twice still
  loads a file older than either rename. `DEKI_RENAMED_FROM` already did this
  for a field; there was nothing for the class.
- Reflection ABI 17. Packages must be rebuilt.

### Added
- **The engine says how old a package may be.** `minEngine` was a floor with
  nothing above it, so a package from an older generation installed, failed the
  ABI handshake, was rebuilt from source, and failed to compile - a compile
  error deep in a project build with nothing naming the package. The engine now
  declares the oldest package generation it can build and the editor refuses
  anything below it, by name and version.
- That check also runs when a project OPENS, not only when a package is added.
  Cloning a project whose packages are committed, or restoring them from the
  lock, never went through an install and so was never checked.
- Registration reports two different components claiming one name instead of
  silently replacing the first.
- **A project says which editor last saved it.** `deki.json` now carries
  `lastSavedBy`, rewritten on every save. Opening a project whose value is
  above the running editor is refused, naming both versions, rather than
  saving its scenes back in the older format and dropping what the newer
  editor stored. A project without the key, which is every project written
  before this release, opens anywhere. It is a new key rather than the
  existing `engineVersion` because that one was stamped once at scaffold time
  and never updated, and its fallback wrote a literal `1.0.0` that outranks
  every shipped version. `engineVersion` is still written and still read by
  the ESP-IDF toolchain and the doc generator.

### Fixed
- **The project filesystem is mounted before packages load.** It used to be
  created near the end of opening a project, but loading a package runs its
  editor-auto setup components, and a setup may read or write `S:/`. Those
  writes landed on no filesystem at all and vanished without an error. What it
  broke in practice: deki-gps caches its last location there, so the lookup ran
  again on every project open, which is the one thing the cache exists to stop.
  Only the mount moved; the asset path resolver still attaches later, where the
  pipeline it needs is ready.
- **A simulator or firmware build compiles and links again.** Three separate
  breaks had accumulated, none of them visible to any gate, because the package
  compile check builds packages the editor's way and nothing built a game.
  The generated project asked for C++17, which had been true since the first
  release and stopped being true in 0.15.0 when the engine's allocation context
  started including `<source_location>`; it now asks for C++23, like every
  other build here, and a platform's own flags may no longer set the standard,
  since those land last and silently win. The simulator platform carried
  exactly such a flag, and still does in every project already created, so it
  is now dropped with a warning rather than honoured.
- **A rename now carries the references to the component, not just the
  component.** A scene stores a component's identity three ways: the `type`
  name, `ObjectRef`'s numeric `typeId`, and `PropertyRef`'s `component` name.
  `DEKI_FORMER_NAME` only reached the first, so moving every package component
  into a namespace changed the other two and broke them silently - the
  component loaded, the object resolved, and the reference pointed at nothing.
  Saving then wrote the dead id back, so the file never healed. A hash cannot
  be turned back into the name it came from, so the registry now also indexes
  former names by hash, and both reference kinds resolve through it and are
  rewritten to the current identity on load. Affects any project using an
  object or property reference to a package component, which is most of them.
- The boot scene a new project is created with named the SDL3 display and
  input setup by their pre-namespace ids, so on a brand new project neither
  ran. A test now checks every id in that scene against the name written
  beside it.
- Only the first codegen precompiled header ever got a rebuild rule, so editing
  an engine reflection header left the others stale. A stale one surfaces as a
  wall of "redefinition of struct" errors pointing at a header that is correct.
- The package compile check put only a package's own generated directory on the
  include path, so a header including a sibling's generated output resolved by
  accident against whatever an earlier project build had left in the source
  tree.
- The lock no longer caches `availableVersions`. Nothing refreshed it, so it
  went stale silently and a package could resolve to a version deleted from
  every remote.


## 0.15.0 - 2026-09-14

### Added
- Stripping. A device or simulator build leaves out what the project does
  not use. A package's features already name the component types they
  provide; the editor scans the project's scenes and sources for those names,
  and a feature none of them mentions stays out of the build: its sources out
  of the package glob, its header out of the reflection codegen, its define
  unset. Two switches in the Build panel: strip unused components (on by
  default) and strip unused packages (off; a package none of whose components
  any scene or source names, and that nothing kept requires). The Package
  Manager's
  details view shows every feature's fate with a reason, and lets a feature
  be pinned on, for a component a script creates in a way the scan cannot
  see, or forced off. A feature marked `required` in its descriptor is never
  offered. The scan reads the platforms' boot scenes as well as the project's,
  so a platform's setup components count as used. Settings live in
  `settings/build.json`. The build log says what was stripped, and
  `--strip-plan <project>` prints every decision with its reason. The
  editor's own builds never strip.
- A feature that includes another's header keeps it: the resolver reads the
  package's sources, so roller keeps clip without the descriptor saying so.
- Firmware: when something is stripped, the firmware build regenerates the
  reflection tables itself with the same exclusions, since the copies the
  editor leaves in each package were made with every feature present. That
  path needs GCC 16 on the building machine and says so if it is missing.
  When nothing is stripped, firmware builds are exactly what they were.
- `ResolveTransformWidth` also honours a required feature whose define is
  `DEKI_TRANSFORM_2D` or `DEKI_TRANSFORM_3D`, so a package may declare the
  transform in its features list instead of a tag.
