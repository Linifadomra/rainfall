<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/rainfall_logo_dark.png" />
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/rainfall_logo_light.png" />
    <img src="docs/assets/rainfall_logo_dark.png" alt="Rainfall" width="580" />
  </picture>
</p>

Rainfall is a cross-platform compatibility layer for GameCube/Wii decompilation projects, supporting modern implementations of original GX, input, audio, and save reading, with minimal changes to game code and while keeping performance in mind.

Originally made for [Courage Reborn](https://github.com/Linifadomra/Courage-Reborn/)

**Supported platforms:** Windows, Linux, macOS, iOS, Android, Switch

### Graphics & Rendering

Game code calls GX exactly as it would on real hardware. Rainfall handles the rest. shaders, pipelines, textures, and submission on a dedicated render thread.

Backends:
- **SDL3 GPU** - Vulkan, D3D12, Metal
- **OpenGL**
- **deko3D**

![SMG](docs/assets/screenshot_galaxy.png)
![SMG](docs/assets/screenshot_tp.png)

### Features

- **Audio:** PC (SDL3) and Switch backends
- **Input:** PAD, WPad, and KPad compatibilty layer
- **Video:** THP video playback supporting THPSimple aswell as a THP player class
- **Saves:** Interface based CARD compatibility layer
- **Texturepacks** Dolphin compatible texturepacks supporting OpenGL and SDL3 GPU.

### Rainfall - Extras

- Discord RPC

### License

Rainfall is licensed under the [MIT](LICENSE).
