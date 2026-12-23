# Integrating Rainfall

Welcome to the Integration Guide!

This guide walks through adding Rainfall to your project.

If your still not fully sure how to use rainfall after this guide feel free to look at one of Linifadomra's ports for refrence

# Table of Contents

<details open>
<summary>Contents</summary>

* [Part 1: Adding Rainfall to Your Build](#part-1-adding-rainfall-to-your-build)
  * [Add the Submodule](#add-the-submodule)
  * [SDL3](#sdl3)
  * [Set the Options](#set-the-options)
  * [Link Rainfall](#link-rainfall)
* [Part 2: Starting the Renderer](#part-2-starting-the-renderer)
  * [Renderer Config](#renderer-config)
  * [Backends](#backends)
  * [Settings You Can Change at Runtime](#settings-you-can-change-at-runtime)
  * [Bloom Blur](#bloom-blur)
  * [Pixel Format Emulation](#pixel-format-emulation)
  * [Post-Processing](#post-processing)
* [Part 3: The Frame Loop](#part-3-the-frame-loop)
* [Part 4: Input](#part-4-input)
* [Part 5: Endianness](#part-5-endianness)
  * [Let Rainfall Swap](#let-rainfall-swap)
  * [Swap Assets statically](#swap-assets-statically)
    * [Using gcesfa](#using-gcesfa)
    * [Tell GX the Assets Are Native](#tell-gx-the-assets-are-native)
* [Part 6: Saves](#part-6-saves)
* [Part 7: Dev Tools](#part-7-dev-tools)
* [Part 8: Extras](#part-8-extras)
  * [Discord Rich Presence](#discord-rich-presence)
* [Closing](#closing)

</details>

# Part 1: Adding Rainfall to Your Build

## Add the Submodule

```
git submodule add https://github.com/Linifadomra/rainfall external/rainfall
git submodule update --init --recursive
```

Then add it from your top level `CMakeLists.txt`:

```cmake
add_subdirectory(external/rainfall)
```

## SDL3

Rainfall needs the `SDL3::SDL3` target. It looks for it in this order:

1. A `SDL3::SDL3` target your project already defined before `add_subdirectory(external/rainfall)`.
2. `find_package(SDL3 CONFIG)`, which finds an installed SDL3 through `CMAKE_PREFIX_PATH`, `SDL3_DIR` or vcpkg.
3. If neither finds it, Rainfall downloads SDL3 and builds it as a static library.

To stop step 3, set `RAINFALL_FETCH_SDL3` to `OFF`. Rainfall then stops with an error when SDL3 is missing. Set it before `add_subdirectory`:

```cmake
set(RAINFALL_FETCH_SDL3 OFF CACHE BOOL "" FORCE)
```

The Switch build (`RAINFALL_SWITCH_BUILD`) does not use SDL3.

## Set the Options

Rainfall reads its options from the CMake cache, so set them before `add_subdirectory`.

```cmake
set(RAINFALL_INCLUDE_AUDIO ON CACHE BOOL "" FORCE)
set(RAINFALL_INCLUDE_MOVIE ON CACHE BOOL "" FORCE)
set(RAINFALL_HOST_USES_SSYSTEM ON CACHE BOOL "" FORCE)
set(RAINFALL_HOST_USES_JSYSTEM ON CACHE BOOL "" FORCE)

add_subdirectory(external/rainfall)
```

The options a host usually sets:

| Option | What it does |
|---|---|
| `RAINFALL_INCLUDE_AUDIO` | Includes the audio system. |
| `RAINFALL_INCLUDE_MOVIE` | Includes THP movie playback. |
| `RAINFALL_HOST_USES_SSYSTEM` | Tells Rainfall that your project uses the SSystem library. |
| `RAINFALL_HOST_USES_JSYSTEM` | Tells Rainfall that your project uses the JSystem library. |
| `RAINFALL_INCLUDE_GX_API` | On by default. Turn it off if your project provides the GX functions for some reason. |
| `RAINFALL_USE_INICPP` | Uses the bundled ini-cpp parser. |
| `RAINFALL_DEV_MODE` | Includes the debug overlay, capture and crash dumps. |
| `RAINFALL_DEV_IMGUI` | Includes the ImGui dev menu. Needs `RAINFALL_DEV_MODE`. |
| `RAINFALL_STRATUS_RENDERER` | Renders through Stratus instead of SDL3 GPU. Work in progress. |
| `RAINFALL_POST_PROCESSING` | Includes [post-processing](#post-processing). Needs `RAINFALL_STRATUS_RENDERER`. |
| `RAINFALL_INCLUDE_EXTRAS` | Includes optional extras. |
| `RAINFALL_EXTRAS_DISCORD_RPC` | Includes Discord Rich Presence. Needs `RAINFALL_INCLUDE_EXTRAS`. |

The [Building](CONTRIBUTING.md#building) section of the contributing guide lists the rest.

## Link Rainfall

Link your executable against the `rainfall` target. Rainfall's include directories are public, so the `rainfall/...`, `dolphin/...` and `revolution/...` headers resolve once you link it.

```cmake
target_link_libraries(your_game PRIVATE rainfall)
```

# Part 2: Starting the Renderer

## Renderer Config

Create an `RFRendererConfig`, fill in what you need, and pass it to `rainfall::renderer::init`. It returns `false` if the renderer could not start.

```cpp
#include "rainfall/render/rf/renderer.h"

RFRendererConfig config;
memset(&config, 0, sizeof(config));

config.gameWidth     = 608;
config.gameHeight    = 448;
config.windowWidth   = 1280;
config.windowHeight  = 960;
config.renderScale   = 1.0f;
config.windowMode    = RF_WINDOW_MODE_WINDOWED;
config.windowTitle   = "My Port";
config.shaderCacheDir = "/path/to/shader/cache";
config.backendChoice = RF_BACKEND_CHOICE_AUTO;

config.getClearColor = [](float* r, float* g, float* b, float* a) {
    *r = 0.0f; *g = 0.0f; *b = 0.0f; *a = 1.0f;
};
config.onEvent = MyEventHandler;

if (!rainfall::renderer::init(&config)) {
    exit(1);
}
```

| Field | What it does |
|---|---|
| `gameWidth`, `gameHeight` | The resolution the game renders at. |
| `windowWidth`, `windowHeight` | The size of the window. |
| `renderScale` | Scales the internal render resolution. |
| `windowMode` | `RF_WINDOW_MODE_WINDOWED`, `RF_WINDOW_MODE_BORDERLESS` or `RF_WINDOW_MODE_FULLSCREEN`. |
| `windowTitle` | The window title. |
| `gpuDriver` | The GPU driver name for SDL3 GPU. Leave it null for the default. |
| `shaderCacheDir` | Where compiled shaders are cached. |
| `backendChoice` | Which renderer to use. See [Backends](#backends). |
| `getClearColor` | Returns the color the frame is cleared to. |
| `onEvent` | Called with each SDL event, so your project can handle input. |
| `hostWindow` | A window your project already created, as an `RFWindow`, for Rainfall to use. |
| `mirrorMode` | Mirrors the final output. |
| `onSwapchainOverlay`, `onGLPresentOverlay`, `onDeko3dPresentOverlay` | Let your project draw on top of the final image, one for each backend. |

## Backends

Set `backendChoice` to one of these.

| Value | Backend |
|---|---|
| `RF_BACKEND_CHOICE_AUTO` | Rainfall automaticly picks one. |
| `RF_BACKEND_CHOICE_SDL3GPU` | SDL3 GPU (Vulkan, D3D12, Metal). |
| `RF_BACKEND_CHOICE_OPENGL` | OpenGL. |
| `RF_BACKEND_CHOICE_DEKO3D` | deko3D, on Switch. |

## Settings You Can Change at Runtime

Call these after `rainfall::renderer::init`.

| Function | What it does |
|---|---|
| `rainfall::renderer::setVSync(bool)` | Turns vsync on or off. |
| `rainfall::renderer::setRenderScale(float)` | Changes the render scale. |
| `rainfall::renderer::setBloomBlur(bool)` | Turns on bloom blur. |
| `rainfall::renderer::setMirrorMode(bool)` | Mirrors the image. |
| `rainfall::renderer::setWindowMode(int)` | Switches between windowed, borderless and fullscreen. |
| `rainfall::renderer::setGameAspectRatio(float)` | Sets the aspect ratio of the game image. |
| `rainfall::renderer::setClipDepthRemapEnabled(int)` | Turns the clip depth remap on or off. |
| `rainfall::renderer::setPixelFormatEmulation(bool)` | Turns pixel format emulation on or off. |

## Bloom Blur

Rainfall can blur the game's bloom to look way better at higher resolutions. It is off by default. Turn it on with:

```cpp
rainfall::renderer::setBloomBlur(true);
```

## Pixel Format Emulation

The console draws into a framebuffer with a reduced color depth. When a game calls `GXSetPixelFmt` with `GX_PF_RGB565_Z16` or `GX_PF_RGBA6_Z24`, the image is rounded to 5-6-5 or 6-6-6-6 bits per pixel, which gives the ugly banding you see on real hardware.

Rainfall ignores that setting by default. Turn the emulation on to get the console's rounding. Turn it on with:

```cpp
rainfall::renderer::setPixelFormatEmulation(true);
```

## Post-Processing

```cmake
set(RAINFALL_POST_PROCESSING ON CACHE BOOL "" FORCE)
```

### Write an Effect

Effects are written in [Slang](https://shader-slang.org), which reads like HLSL. You write one function, `effect`, that takes a position on screen and returns its color. `uv` starts at the top left.

```hlsl
struct Params {
    float4 tint;
};
EFFECT_PARAMS(Params, params)

float4 effect(float2 uv) {
    return sampleColor(uv) * params.tint;
}
```

Every effect has these:

| Name | What it is |
|---|---|
| `sampleColor(uv)` | The picture so far, including earlier effects. |
| `sampleDepth(uv)` | Depth from 0 (near) to 1 (far). It is not linear. |
| `frame.size`, `frame.texelSize` | The render size in pixels, and the size of one pixel in `uv`. |
| `frame.time` | Time in seconds. |
| `EFFECT_PARAMS(Type, name)` | Your own settings, up to 256 bytes. Leave it out if you have none. |

### Register It

Register effects after `rainfall::renderer::init`. They run in the order you register them.

```cpp
#include "rainfall/render/rf/post_process.h"

struct Params {
    float tint[4];
};

rainfall::postprocess::EffectDesc desc = {};
desc.source          = tintSource;
desc.uniformDataSize = sizeof(Params);
desc.debugName       = "tint";

const rainfall::postprocess::EffectID tint = rainfall::postprocess::registerEffect(&desc);
if (tint != rainfall::postprocess::kEffectInvalid) {
    auto* params = static_cast<Params*>(rainfall::postprocess::effectGetUniforms(tint));
    params->tint[0] = 1.0f;
    params->tint[1] = 0.8f;
    params->tint[2] = 0.6f;
    params->tint[3] = 1.0f;
}
```

`registerEffect` returns `kEffectInvalid` if the shader does not compile.

You can change the settings at any time from the game thread. The renderer picks them up at the next `endFrame`.

| Function | What it does |
|---|---|
| `setEnabled(id, bool)` | Turns an effect on or off. |
| `unregisterEffect(id)` | Removes one effect. |
| `clearAll()` | Removes them all. |

You can register up to 16 effects.

### Keep the HUD Out

The console's graphics API has no idea which draws are the HUD, so your game has to say where the 3D ends. Call this once per frame, just before drawing the HUD and menus:

```cpp
rainfall::postprocess::endScene();
```

Effects then run at that point and the HUD is drawn on top, untouched. An effect that should cover the HUD too, such as a CRT filter, sets `includeHud`:

```cpp
desc.includeHud = true;
```

If your game never calls `endScene`, every effect covers the whole frame.

> [!NOTE]
> Only the first `endScene` call in a frame counts. In split screen games, call it after the last view is drawn.


# Part 3: The Frame Loop

Game code calls GX the way it does on console. Rainfall collects those calls between `rainfall::renderer::beginFrame` and `rainfall::renderer::endFrame`, and draws them on a render thread.

```cpp
while (rainfall::renderer::processEvents()) {
    rainfall::renderer::beginFrame();

    // Run one game tick and draw. Your games GX calls go here.

    rainfall::renderer::endFrame();
}

rainfall::renderer::shutdown();
```

The loop ends when `rainfall::renderer::processEvents` returns `false`.

# Part 4: Input

Send each SDL event to Rainfall from your `onEvent` callback.

```cpp
#include "rainfall/input/backend/input_backend.h"

void MyEventHandler(void* event) {
    rainfall::input::processEvent(event);
}
```

After the renderer starts, set up the controllers. Then tick them once per game tick.

```cpp
#include "rainfall/input/gamepad.h"
#include "rainfall/input/local_source.hpp"

rainfall::input::gamepadInitAttached();
rainfall::pad::initLocalSources();
rainfall::pad::updateGamepadAssignments();

// Every game tick:
rainfall::pad::tickAll();
rainfall::pad::updateGamepadAssignments();
```

Game code then reads the pads through the normal PAD functions.

# Part 5: Endianness

GameCube and Wii data is big endian, and your PC is little endian (at least i hope so :p). You have two ways to deal with that.

## Let Rainfall Swap

This is the default. If you leave your assets big endian, Rainfall reads the vertex arrays the game sets with `GXSetArray` as big endian and swaps them as it draws.

Your game's own data is separate. When game code reads a big endian field, you handle that in your code. 

## Swap Assets statically

You can also swap your assets once, so the game reads them as native with no swapping at runtime. Use gcesfa.

### Using gcesfa

[gcesfa](https://github.com/Linifadomra/gcesfa) is a library that swaps GameCube and Wii asset formats statically, so your game code reads them without any byte swapping at runtime. See its README and documentation for how to use it.

### Tell GX the Assets Are Native

Once your assets are swapped, tell GX the arrays are native, so it stops swapping them. Call it once during startup, before the game draws:

```cpp
GXSetArrayNativeEndian_PC(GX_TRUE);
```

You don't have to swap your whole project. The flag is read each time the game calls `GXSetArray`, and it applies to that array. You can swap some assets, such as the models, and leave the rest big endian. Set the flag to match the data before each `GXSetArray`:

```cpp
GXSetArrayNativeEndian_PC(GX_TRUE);
GXSetArray(GX_VA_POS, swappedPositions, stride);

GXSetArrayNativeEndian_PC(GX_FALSE);
GXSetArray(GX_VA_POS, bigEndianPositions, stride);
```

> [!CAUTION]
> The flag stays set until you change it. If you turn it on for one array, turn it off again before you set an array that is still big endian.

# Part 6: Saves

Rainfall implements the CARD functions on top of a `MemcardBackend`. The default backend is a null backend that stores nothing. Subclass `MemcardBackend` from `rainfall/mem/card.hpp` and install it.

Your subclass has to implement these functions:

| Function | What it does |
|---|---|
| `resolveGciPath` | Returns the path of the save file for a channel and name. |
| `isRecognizedHeader` | Says whether a save file header belongs to your game. |
| `swapToNative` | Converts save data from the file's byte order to the host's. |
| `swapToDisk` | Converts save data from the host's byte order to the file's. |
| `writeHeader` | Fills in the file header. |

`prepareNewFile`, `headerSize`, `ensureStorage` and `onFlushed` are optional.

Here is a trimmed example of a backend for a game that stores its saves as `.gci` files in a folder:

```cpp
#include "rainfall/mem/card.hpp"

namespace card = rainfall::card;

class MyMemcardBackend final : public card::MemcardBackend {
protected:
    // The game asks for a file by name. Map it to a .gci file on disk.
    std::string resolveGciPath(int channel, std::string_view name) override {
        return saveFolder + "/" + std::string(name) + ".gci";
    }

    // Accept a save only if its game code and company code are yours.
    bool isRecognizedHeader(const u8 header[card::kGciHeaderSize]) override {
        return std::memcmp(header, "GZ2E", 4) == 0 && std::memcmp(header + 4, "01", 2) == 0;
    }

    void swapToNative(u8* data, size_t size) override { /* big-endian to native */ }
    void swapToDisk(u8* data, size_t size) override { /* native to big-endian */ }

    // Fill in the 64-byte GCI header for a new or updated file.
    void writeHeader(u8 header[card::kGciHeaderSize], const card::File& file) override {
        std::memset(header, 0, card::kGciHeaderSize);
        std::memcpy(header, file.gameName, 4);
        std::memcpy(header + 4, file.company, 2);
        // Banner format, file name, time, icon and comment addresses, block count.
    }

    // Optional. Set the defaults for a file the game creates.
    void prepareNewFile(card::File& file) override {
        std::memcpy(file.gameName, "GZ2E", 4);
        std::memcpy(file.company, "01", 2);
    }

    // Optional. Create the save folder before the game reads or writes.
    void ensureStorage(int channel) override { /* create saveFolder */ }
};

static MyMemcardBackend s_backend;
rainfall::card::SetBackend(&s_backend);
```

# Part 7: Dev Tools

Build with `RAINFALL_DEV_MODE` and `RAINFALL_DEV_IMGUI` to get the validation, debug overlay, capture and crash dump tools. The headers are in `rainfall/dev`. For example, `rainfall::dev::overlaySetFpsCounterVisible` shows or hides the FPS counter.

```cpp
#include "rainfall/dev/overlay.h"

#if RAINFALL_DEV_MODE
rainfall::dev::overlaySetFpsCounterVisible(true);
#endif
```

# Part 8: Extras

Extras are optional features

## Discord Rich Presence

Turn on `RAINFALL_INCLUDE_EXTRAS` and `RAINFALL_EXTRAS_DISCORD_RPC` before `add_subdirectory`.

```cmake
set(RAINFALL_INCLUDE_EXTRAS ON CACHE BOOL "" FORCE)
set(RAINFALL_EXTRAS_DISCORD_RPC ON CACHE BOOL "" FORCE)
```

You need a Discord application ID. Create an application in the Discord Developer Portal and copy its ID. Rainfall does not define a macro for the feature, so guard your own calls with one of your own.

The calls are in `rainfall/extras/discord/rpc.hpp`:

| Function | What it does |
|---|---|
| `Init(applicationId)` | Connects to Discord. Call it once at startup. |
| `Update()` | Processes Discord's callbacks. Call it every frame. |
| `SetPresence(presence)` | Sets what the profile shows. |
| `ClearPresence()` | Clears it. |
| `IsAvailable()` | Says whether Discord is running and connected. |
| `Shutdown()` | Disconnects. Call it when the game exits. |

A `Presence` has these fields. Set the ones you want and leave the rest zeroed:

| Field | What it shows |
|---|---|
| `details` | The top line. |
| `state` | The second line. |
| `startTimestamp`, `endTimestamp` | A time elapsed or remaining counter. |
| `largeImageKey`, `largeImageText` | The large image and its tooltip. |
| `smallImageKey`, `smallImageText` | The small image and its tooltip. |
| `partyId`, `partySize`, `partyMax` | Party information. |

```cpp
#include <rainfall/extras/discord/rpc.hpp>

// At startup.
rainfall::discord::Init("YOUR_APPLICATION_ID");
const int64_t startTime = static_cast<int64_t>(std::time(nullptr));

// Every frame.
rainfall::discord::Update();

// When what you show changes.
rainfall::discord::Presence presence = {};
presence.details = "3/10 Hearts";
presence.state = "In Hyrule Field";
presence.startTimestamp = startTime;
rainfall::discord::SetPresence(presence);

// At exit.
rainfall::discord::Shutdown();
```

Update the presence only when the text changes.

# Closing

If something here is missing or wrong, open an issue.
