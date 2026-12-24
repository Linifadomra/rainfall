<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/rainfall_logo_dark.png" />
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/rainfall_logo_light.png" />
    <img src="docs/assets/rainfall_logo_dark.png" alt="Rainfall" width="580" />
  </picture>
</p>

Rainfall is a cross-platform compatibility layer for GameCube/Wii decompilation projects, supporting modern implementations of original GX, input, audio, and save reading, with minimal changes to game code and while keeping performance in mind.

Originally made for [Courage Reborn](https://github.com/Linifadomra/Courage-Reborn/)

> [!NOTE]
> This project works with decompiled Nintendo SDK code, and AI tools may reproduce proprietary code from their training data. AI-generated or otherwise automated contributions will be rejected. Contributors should be able to explain any work they submit.

**Supported platforms:** Windows, Linux, macOS, iOS, Android, Switch

### Graphics & Rendering

Game code calls GX exactly as it would on real hardware. Rainfall handles the rest. shaders, pipelines, textures, and submission on a dedicated render thread.

Backends:
- **[Stratus](https://github.com/Pucas01/Stratus)** - Vulkan, OpenGL, OpenGL ES, Metal
- **deko3D**

### Features

- **Audio:** PC (SDL3) and Switch backends
- **Input:** PAD compatibilty layer
- **Video:** THP video playback
- **Saves:** CARD compatibility layer
- **Texturepacks** Dolphin compatible texturepacks
- **Bloom Blur** Modifies bloom to blur it to native resolution

### Rainfall - Extras

- **Discord RPC**

### License

Rainfall is licensed under the [MIT](LICENSE).
