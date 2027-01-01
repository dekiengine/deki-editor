<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/brand/deki-editor-logo-horizontal-on-light.svg">
  <img alt="Deki Editor" src="docs/brand/deki-editor-logo-horizontal-on-dark.svg" width="420">
</picture>

# Deki Editor

The visual editor for [Deki](https://dekiengine.com), a modular C++ engine for
apps and games in 2D and 3D. Build a scene, write components in C++, press Play,
then choose a device and flash it.

It builds for the ESP32 family, handhelds such as the Miyoo Mini, the Anbernic
RG40XX H and the PicoCalc, Windows, Linux and the web browser.
[All the devices](https://dekiengine.com/packages/).

![The editor with the demo project open](docs/img/editor.png)

**[Download](https://dekiengine.com/engine/#download)** (Windows and Linux, the
compiler is inside) ·
[Getting started](https://dekiengine.github.io/docs/guide-getting-started.html) ·
[Docs](https://dekiengine.github.io/docs/) ·
[Changelog](https://dekiengine.com/changelog/)

## What it does

- **Your code reloads in place.** Save a C++ file and the editor rebuilds it. New
  components show up in the Inspector with nothing to register.
- **Everything is a package:** drawing, input, sound, physics, every board. The
  Package Manager adds and updates them.
- **The Build panel** makes the firmware or the desktop build, and flashes it.
- **It works without a window too**, for scripts and CI, and has an MCP server
  for AI tools.

## Build it from source

It needs GCC 16, for C++26 reflection. [SETUP.md](SETUP.md) says how to install
it, and has the rest: options, the command line, and what to do when something
fails.

```bash
git clone --recurse-submodules https://github.com/dekiengine/deki-editor.git
cd deki-editor
cmake -B build -S . -G Ninja
cmake --build build
build/bin/DekiEditor --new-project my-game ..
build/bin/DekiEditor ../my-game
```

| Folder | What |
| --- | --- |
| `src/` | The editor application |
| `deki-editor/` | The library packages use to add to the editor |
| `deki-engine/` | [The engine](https://github.com/dekiengine/deki-engine), a git submodule |
| `tests/` | The tests of the editor and the engine |
| `docs/` | The guides, which are also [on the web](https://dekiengine.github.io/docs/) |

To run the tests:

```bash
cmake --build build --target DekiEditorTests
build/bin/DekiEditorTests
```

## Status

0.x: file formats can still change before 1.0, and every breaking change comes
with a way to migrate. See [COMPATIBILITY.md](COMPATIBILITY.md).

## How this is built

I design Deki and direct every change in it, and I pair with AI coding tools.
What makes the code trustworthy is what it has to pass: the tests, checks on the
scenes of real projects, pixel comparisons of what it draws, and a build of a
new project on a clean machine.

## Contributing and licence

Issues and pull requests are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md), and
[SECURITY.md](SECURITY.md) for vulnerabilities. Written and maintained by
**Kirbyrawr**, with early engine and editor work by **@imanol**.

[Apache License 2.0](LICENSE). Bundled fonts and libraries are listed in
[LICENSES/](LICENSES/).
