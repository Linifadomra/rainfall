Known issues
============

These are the differences from Dolphin that `pluviometer` currently reports. The scene named at the end of each item reproduces it. Where the cause is a guess from the diff image and not something confirmed in the code, the item says "probably" because i might be fucking stupid and got it wrong.

## Wrong output

### Logic-op blending does nothing

- `GX_BM_LOGIC` isn't applied. See `pixel/blend_modes`.

### Authored mip levels can be replaced

- If a texture's mip levels are far from a downscale of level 0 (more than about 10% RMS), rainfall drops them and rebuilds every level from level 0. This is on purpose, to hide corrupted game textures (commit `8a5ac08`). Real hardware just samples what's there. The mip scenes use levels a few shades apart so this doesn't kick in.

### GXGetTexObjUserData returns the wrong pointer

- It doesn't give back what `GXInitTexObjUserData` set. The other getters (width, height, format, wraps, mipmap flag) are fine. See `texture/texobj_getters`.

### GXInitTexObjFilterMode has no definition

- `gx.h` declares it but nothing defines it, so calling it fails to link. The SDK name is `GXInitTexObjFilter`, which works. `FilterMode` is libogc's name.

### TEV DECAL and BLEND

- Wrong colors. `GX_MODULATE`, `GX_REPLACE` and `GX_PASSCLR` are fine. See `tev/texture_modes`.

### TEV stages with a large scale or bias

- With clamping off, 6 of the 48 combinations differ. See `tev/color_ops`.

### Fog range adjustment

- `GXSetFogRangeAdj` with a table from `GXInitFogAdjTable` does nothing. Dolphin gets darker fog toward the edges of the screen and moves it with the center value. Rainfall draws flat bands. See `pixel/fog_range_adj`.

### Z textures

- Replace mode (`GXSetZTexture`) gives a different depth result than Dolphin for Z8 and Z16. Add mode and the disabled case match. See `pixel/z_texture`.

### EFB pokes and peeks

- `GXPokeZ` doesn't write depth, so a depth-tested draw after it ignores it, and `GXPeekZ` doesn't return the poked value. See `efb/poke_z`. `GXPokeARGB` isn't declared at all and `GXPeekARGB` is a stub.

### Scissor box offset

- `GXSetScissorBoxOffset` is ignored. Dolphin subtracts the offset from the scissor box. See `efb/scissor_offset`.

### Viewport jitter

- Field 0 of `GXSetViewportJitter` draws like a normal viewport. Dolphin shifts the image by a line. Field 1 matches. See `efb/viewport_jitter`.

### Lighting is slightly off

- Attenuation (`GXInitLightAttnA`/`K`) and specular (`GXInitSpecularDirHA`) look right but are off by up to 4 per channel, probably rounding in the light math. See `lighting/attn_coeffs` and `lighting/specular_ha`.

### GXSetVtxAttrFmtv drops the fraction

- A fixed-point position format set through `GXSetVtxAttrFmtv` is drawn as if it had no fractional bits. Setting the same format one attribute at a time works. Probably the list version ignores `frac`. The display-list run passes. See `primitives/vtx_lists`.

### Preloaded textures

- `GXLoadTexObjPreLoaded` is an empty stub, so the texture never gets loaded. See `texture/tex_preload`.

### Draw sync token

- `GXReadDrawSync` doesn't return what `GXSetDrawSync` set. `GXGetDrawSync` is declared in `gx.h` and never defined. See `efb/sync_calls`.

### Texture buffer size with mipmaps

- `GXGetTexBufferSize` is wrong for mipmapped textures (`128x32 RGB565` with 7 levels, `256x256 CMPR` with 8). Without mipmaps it matches. See `texture/buffer_size`.

### Texture offsets on points and lines

- `GXEnableTexOffsets` moves a few edge pixels compared to Dolphin. See `primitives/tex_offsets`.

### Orthographic fog

- The `GX_FOG_ORTHO_*` types do nothing. Perspective fog matches. See `pixel/fog`.

### Early depth compare

- `GXSetZCompLoc(GX_TRUE)` acts like late compare. See `pixel/z_comp_loc`.

### CMPR interpolated colors

- Blocks with two different endpoint colors get slightly different in-between colors, probably rounding. Shows with nearest and bilinear. See `texture/cmpr` and `texture/formats_filtered`.

### RGBA6 and RGB565 pixel formats

- `GX_PF_RGBA6_Z24` and `GX_PF_RGB565_Z16` get no 6-bit or 5-6-5 rounding and no dithering. See `pixel/format_rgba6` and `pixel/format_rgb565`.

### Destination alpha

- `GXSetDstAlpha` has no effect on blending that reads destination alpha. See `pixel/dst_alpha`.

### EFB copies to I8 and IA8

- These don't match. `RGBA8`, `RGB565` and `RGB5A3` do. See `efb/copy_tex`.

### Scaled and mipmapped EFB copies

- Scaling down (128 to 64) and generating mipmaps don't match. Same-size, region and clear-on-copy copies do. See `efb/copy_modes`.

### Texgen normalize with a post-transform matrix

- Wrong coordinates with the normalize flag set. Without it they match. See `texgen/sources`.

### Manual texcoord scale and cylindrical wrap

- `GXSetTexCoordScaleManually` and `GXSetTexCoordCylWrap` do nothing. I couldn't separate `GXSetTexCoordBias` from the scale in the same scene. Dolphin repeats the texture and wraps coordinates the short way around. See `texgen/coord_modes`.

### Two-stage indirect texturing

- With an indirect first stage and a textured second stage (`GXSetTevIndRepeat` or `GXSetTevDirect`), rainfall draws solid white. Dolphin multiplies the two textures. Probably the second stage's texture isn't sampled. See `tev/ind_repeat`.

### Indirect warp in replace mode

- On top of the edge shifts below, `GXSetTevIndWarp` with unsigned offsets in replace mode has a few blocks inside the shape that differ. See `tev/ind_warp`.

### Integer positions and packed colors

- Immediate vertices with `S16`, `U16`, `U8` or `S8` positions, or packed colors, are drawn wrong, probably because the fractional bits and color layout are ignored. Only float positions with `RGBA8` colors are right. Same for `GXPosition2*`. See `primitives/vertex_formats` and `primitives/position_2d`.

### RGBX8 colors

- A `GX_RGBX8` color sent with `GXColor1u32` comes out wrong, and the alpha byte isn't ignored. See `primitives/color_entry`.

### Per-vertex matrix index

- `GXMatrixIndex1u8` with `GX_VA_PNMTXIDX` doesn't pick the matrix slot, so vertices end up where the wrong matrix puts them. See `primitives/matrix_index`.

## Edge pixels only

Shapes are shifted by a pixel at polygon or texel edges and the insides match. Probably a sub-pixel rounding rule.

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
- `texture/texobj_setters`
- `tev/ind_warp`
- `tev/ind_tile`

## Display lists

### State the parser skips

- The list parser doesn't handle scissor, viewport (including depth range), projection, or line and point size. Lists that set them replay with whatever was set before. This is behind the `@dl` failures in `viewport/scissor_viewport`, `viewport/depth_range`, `pixel/fog_perspective`, `pixel/depth_precision`, `primitives/near_clip`, `texture/perspective`, `primitives/prim_types`, `primitives/line_point_sizes`, `pixel/fog_color`, `pixel/clip_coplanar` and `efb/scissor_offset`.

### No draws without a position array

- The parser skips every draw if no position array is bound, even with inline vertices. The runner binds a dummy array to get around it.
- A list recorded inside the scene with `GXBeginDisplayList` hits the same thing. `primitives/display_list_record` is 110 px off in a full run, where an earlier scene left an array bound, and 86,400 px off (all six quads missing) when run alone.

### Lists are cached by address

- If a host frees a list and reuses the address for another list of the same size, rainfall draws the old one. The runner keeps every list alive to avoid it.

### Texcoord formats in lists

- `texture/texcoord_entry` passes drawn directly and fails from a display list (24,300 px), so the parser handles one-component or small-integer texcoords differently.

### Failures that match the direct run

- The `@dl` runs of `pixel/fog`, `pixel/blend_modes` and `tev/color_ops` fail by the same pixel counts as the direct runs, so they have the same causes.
- `primitives/vertex_formats@dl` fails differently (50,000 px against 232,772) and I haven't looked at it.

## Not covered yet

- Alpha output. The Dolphin side runs RGB8, so alpha isn't compared.
- Copy filter and clamp on display (XFB) copies. Dolphin ignores them for EFB-to-texture copies, so `efb/copy_filter` only checks that rainfall doesn't apply them there.
- Texture anisotropy.
- `GXSetTevIndBumpST` and `GXSetTevIndBumpXYZ`. They need bump texgen with normal, binormal and tangent vertex data.
- The more exotic indirect-texture formats.
