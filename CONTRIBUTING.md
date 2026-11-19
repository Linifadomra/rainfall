# Contributing to Rainfall

Welcome to the Contributing Guide!

Rainfall is the compatibility layer for PC ports of a GameCube or Wii decompilation projects.

> [!IMPORTANT]
> Rainfall works with decompiled Nintendo SDK code, and AI tools may reproduce proprietary code from their training data. **AI-generated or otherwise automated contributions will be rejected.** You must be able to explain any work you submit.

# Table of Contents

<details open>
<summary>Contents</summary>

* [Part 1: Getting Started](#part-1-getting-started)
  * [Integration Guide](#integration-guide)
  * [Project Layout](#project-layout)
  * [Requirements](#requirements)
  * [Building](#building)
  * [Options](#options)
  * [Working on Rainfall](#working-on-rainfall)
* [Part 2: Issues](#part-2-issues)
  * [Reporting a Bug](#reporting-a-bug)
* [Part 3: Pull Requests](#part-3-pull-requests)
  * [Opening a Pull Request](#opening-a-pull-request)
  * [Code Style](#code-style)
  * [Logging and Docs](#logging-and-docs)
  * [Third Party Code and Licensing](#third-party-code-and-licensing)
* [Closing](#closing)

</details>

# Part 1: Getting Started

## Integration Guide

See [INTEGRATION.md](INTEGRATION.md).

## Project Layout

- `src/rainfall` and `include/rainfall` hold Rainfall's own code: rendering, audio, input, window, movie playback, saves and the dev tools.
- `src/dolphin`, `src/revolution`, `include/dolphin` and `include/revolution` implement the GameCube and Wii SDK APIs that game code calls.
- `pluviometer` holds the test suite that compares Rainfall's GX output against hardware.
- `docker` holds the build stuff CI uses.
- `docs` holds the Sphinx setup. `Doxyfile` reads the headers in `include`.
- `external` holds bundled third party code.

## Requirements

Rainfall builds with CMake. Your host normally builds it for you, and you can also build it on its own.

- CMake 3.20 or newer and a compiler with C++20 and C11 support. Ninja is optional.
- SDL3 and SDL3_shadercross. Install them with vcpkg, which reads `vcpkg.json`, or point `SDL3_DIR` or `CMAKE_PREFIX_PATH` at an existing SDL3 install. If SDL_shadercross is not installed, CMake builds the copy in `external/SDL_shadercross`.
- The submodules: `git submodule update --init --recursive`.

> [!TIP]
> On Windows and 64-bit Linux, CMake downloads a pre-built DirectX Shader Compiler for you.

## Building

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Options

Set these with `-D<name>=ON` or `-D<name>=OFF`.

| Option | Default | What it does |
|---|---|---|
| `RAINFALL_USE_SDL3_GPU` | ON | Builds the SDL3 GPU renderer. Needs SDL_shadercross. |
| `RAINFALL_INCLUDE_GX_API` | ON | Includes the GX API implementations. Turn it off if the host provides them. |
| `RAINFALL_INCLUDE_AUDIO` | OFF | Includes the audio system. |
| `RAINFALL_INCLUDE_MOVIE` | OFF | Includes THP movie playback. |
| `RAINFALL_INCLUDE_EXTRAS` | OFF | Includes optional extras. |
| `RAINFALL_EXTRAS_DISCORD_RPC` | OFF | Includes Discord Rich Presence. |
| `RAINFALL_DEV_MODE` | OFF | Includes the debug overlay, capture and crash dumps. |
| `RAINFALL_DEV_IMGUI` | OFF | Includes the ImGui dev menu. Needs `RAINFALL_DEV_MODE`. |
| `RAINFALL_SHARED` | OFF | Builds a shared library. |
| `RAINFALL_OBJECT` | OFF | Builds an object library. |
| `RAINFALL_SWITCH_BUILD` | OFF | Builds for Nintendo Switch with deko3D. |

`CMakeLists.txt` and the files in `cmake` list the rest.

## Working on Rainfall

Make your changes in the Rainfall checkout inside your host, and build and run the host to try them. If your host sets `RAINFALL_DEV_MODE` and `RAINFALL_DEV_IMGUI`, you get the debug overlay, capture and crash dump tools.

Before you open a pull request, build every platform your change touches. If you change the Switch backend, build with `RAINFALL_SWITCH_BUILD=ON`.

# Part 2: Issues

## Reporting a Bug

Open an issue on the [issue tracker](https://github.com/Linifadomra/rainfall/issues). Include:

- What went wrong, the steps to reproduce it, and what you expected.
- The host project and game version you saw it in.
- Your OS, CPU, RAM, GPU and VRAM, and which render backend you used (SDL3 GPU, OpenGL or deko3D).
- Screenshots or video, if they help.

# Part 3: Pull Requests

## Opening a Pull Request

1. Fork Rainfall and create a branch from `main`. Branches in this repo are named `feat/...`, `fix/...` and `chore/...`, for example `fix/vsync` and `feat/bloom-blur`.
2. Make your change, then build and run it in your host.
3. Push the branch to your fork and open a pull request against `main`.
4. In the pull request, say what you changed and why, and what you tested on which host, platform and backend.

> [!CAUTION]
> Avoid using your fork's default branch (`main` in this case) for your PR. This is considered an [anti-pattern](https://jmeridth.com/posts/do-not-issue-pull-requests-from-your-master-branch/) by GitHub themselves!
> Instead, make a separate branch for your additions (ex. `fix/fix-bug`).

## Code Style

- Put C++ code in the `rainfall` namespace, with a sub namespace per area, such as `rainfall::gx`, `rainfall::gpu`, `rainfall::pad` and `rainfall::wpad`.

More to come...

## Logging and Docs

- The logging macros are `RF_DEBUG`, `RF_INFO`, `RF_WARN`, `RF_ERROR` and `RF_FATAL`. Each takes a tag as the first argument.
- `RF_STUB()` marks an unimplemented function. It logs a warning once.
- `Doxyfile` builds the API docs from the headers in `include`.

## Third Party Code and Licensing

Rainfall is licensed under the MIT License. By sending a pull request, you agree that your work is licensed under it too.

# Closing

If something in this guide is unclear, or you are unsure whether a change fits, open an issue.
