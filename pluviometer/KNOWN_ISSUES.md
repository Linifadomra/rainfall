Known issues
============

These are the differences from Dolphin that `pluviometer` currently reports. The scene named at the end of each item reproduces it. Where the cause is a guess from the diff image and not something confirmed in the code, the item says "probably" because i might be fucking stupid and got it wrong.

## Wrong output

### Logic-op blending does nothing

- `GX_BM_LOGIC` isn't applied. See `pixel/blend_modes`.

### Only the top mip level is sampled

- Rainfall always samples level 0, so LOD bias and LOD clamps have no effect either. See `texture/mipmaps` and `texture/lod_bias`.

### TEV DECAL and BLEND give wrong colors

- `GX_MODULATE`, `GX_REPLACE` and `GX_PASSCLR` are fine. See `tev/texture_modes`.

### TEV stages with large scale or bias

- With clamping off and a large scale or bias, 6 of the 48 combinations differ. See `tev/color_ops`.

### Orthographic fog does nothing

- The `GX_FOG_ORTHO_*` types have no effect. Perspective fog matches. See `pixel/fog`.

### Early depth compare behaves like late compare

- `GXSetZCompLoc(GX_TRUE)` doesn't change the result. See `pixel/z_comp_loc`.

### CMPR interpolated colors differ

- Blocks with two distinct endpoint colors differ in their two interpolated colors, probably because of rounding. It shows with both nearest and bilinear filtering. See `texture/cmpr` and `texture/formats_filtered`.

### RGBA6 and RGB565 pixel formats aren't emulated

- `GX_PF_RGBA6_Z24` and `GX_PF_RGB565_Z16` get no 6-bit or 5-6-5 quantization and no dithering. See `pixel/format_rgba6` and `pixel/format_rgb565`.

### Destination alpha is ignored

- `GXSetDstAlpha` has no effect on blending that reads destination alpha. See `pixel/dst_alpha`.

### EFB copies to I8 and IA8

- These don't match. Copies to `RGBA8`, `RGB565` and `RGB5A3` do. See `efb/copy_tex`.

### Scaled and mipmapped EFB copies

- Copies that scale down (128 to 64) or generate mipmaps don't match. Same-size, region and clear-on-copy copies do. See `efb/copy_modes`.

### Texgen normalize with a post-transform matrix

- Coordinates are wrong when the normalize flag is set. Without it they match. See `texgen/sources`.

### Integer positions and packed colors in immediate mode

- Vertices with `S16`, `U16`, `U8` or `S8` positions, or packed colors, are drawn wrong, probably because the fractional bits and the color layout are ignored. Only float positions with `RGBA8` colors are right. See `primitives/vertex_formats`.

## Edge pixels only

The shapes are shifted by one pixel at polygon or texel boundaries, and the interiors match. This is probably a sub-pixel rounding rule.

- `primitives/vertex_color_triangle`
- `viewport/scissor_viewport`
- `primitives/near_clip`
- `primitives/indexed`
- `primitives/line_point_sizes`
- `lighting/channel_sources`
- `texgen/matrices`
- `texture/wrap_filter`
- `texture/perspective`
- `texture/multi_texture`
- `tev/indirect`

## Display lists

### The parser ignores some state

- The list parser has no handler for scissor, viewport (including depth range), projection, or line and point size, so lists that set them replay with whatever state was already set. This causes the `@dl` failures in `viewport/scissor_viewport`, `viewport/depth_range`, `pixel/fog_perspective`, `pixel/depth_precision`, `primitives/near_clip`, `texture/perspective`, `primitives/prim_types` and `primitives/line_point_sizes`.

### Draws are skipped without a position array

- The parser skips every draw when no position array is bound, even for inline vertices. The runner binds a dummy array to get past this.

### Lists are cached by address

- A host that frees a list and reuses the address for another list of the same size gets the old list's draws. The runner keeps every list alive to avoid this.

### Failures shared with the immediate runs

- The `@dl` runs of `pixel/fog`, `pixel/blend_modes` and `tev/color_ops` fail with the same pixel counts as their immediate runs, so they share those causes.
- `primitives/vertex_formats@dl` fails differently (50,000 px against 232,772) and hasn't been looked at.

## Not covered yet

- Alpha output. The Dolphin side runs RGB8, so alpha isn't compared.
- Texture anisotropy.
- Bump texgen.
- Z textures.
- Copy filters.
- Viewport jitter.
- The more exotic indirect-texture formats and warps.
