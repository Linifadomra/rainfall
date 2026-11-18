Known issues
============

These are the differences from Dolphin that `pluviometer` currently reports. The scene named at the end of each item reproduces it. Where the cause is a guess from the diff image and not something confirmed in the code, the item says "probably" because i might be fucking stupid and got it wrong.

## Wrong output

### Logic-op blending does nothing

- `GX_BM_LOGIC` isn't applied. See `pixel/blend_modes`.

### Only the top mip level is sampled

- Rainfall always samples level 0, so LOD bias and LOD clamps have no effect either. See `texture/mipmaps`, `texture/lod_bias` and `texture/texobj_lod`.

### GXGetTexObjUserData

- It doesn't return the pointer set with `GXInitTexObjUserData`. The other getters (width, height, format, wraps, mipmap flag) match. See `texture/texobj_getters`.

### GXInitTexObjFilterMode isn't defined

- `gx.h` declares it but nothing defines it, so a program that calls it fails to link. The SDK's name is `GXInitTexObjFilter`, which works; `FilterMode` is libogc's name.

### TEV DECAL and BLEND give wrong colors

- `GX_MODULATE`, `GX_REPLACE` and `GX_PASSCLR` are fine. See `tev/texture_modes`.

### TEV stages with large scale or bias

- With clamping off and a large scale or bias, 6 of the 48 combinations differ. See `tev/color_ops`.

### Fog range adjustment does nothing

- `GXSetFogRangeAdj` with a table from `GXInitFogAdjTable` has no effect. Dolphin darkens the fog toward the screen edges and shifts it with the center value; rainfall draws flat bands. See `pixel/fog_range_adj`.

### Z textures

- `GXSetZTexture` in replace mode gives a different depth result from Dolphin for Z8 and Z16 textures. Add mode and the disabled case match. See `pixel/z_texture`.

### EFB pokes and peeks

- `GXPokeZ` doesn't write depth, so a later depth-tested draw ignores it, and `GXPeekZ` doesn't return the poked value. See `efb/poke_z`. `GXPokeARGB` isn't declared at all, and `GXPeekARGB` is a stub.

### Scissor box offset

- `GXSetScissorBoxOffset` is ignored. Dolphin subtracts the offset from the scissor box. See `efb/scissor_offset`.

### Viewport jitter

- `GXSetViewportJitter` with field 0 draws like a plain viewport, where Dolphin shifts the image by a line. Field 1 matches. See `efb/viewport_jitter`.

### Small lighting differences

- Attenuation with `GXInitLightAttnA`/`K` and specular with `GXInitSpecularDirHA` look the same as Dolphin but differ by up to 4 per channel inside shapes, probably in how the light math rounds. See `lighting/attn_coeffs` and `lighting/specular_ha`.

### GXSetVtxAttrFmtv ignores the fraction

- A fixed-point position format given through `GXSetVtxAttrFmtv` is drawn as if it had no fractional bits, where the same format set one attribute at a time works. Probably the list version drops the `frac` field. The display-list run passes. See `primitives/vtx_lists`.

### Preloaded textures

- Textures loaded with `GXPreLoadEntireTexture` and `GXLoadTexObjPreLoaded` come out different from Dolphin. I haven't looked into why. See `texture/tex_preload`.

### Draw sync token

- `GXReadDrawSync` doesn't return the token set with `GXSetDrawSync`. `GXGetDrawSync` is declared in `gx.h` but never defined. See `efb/sync_calls`.

### Texture buffer size with mipmaps

- `GXGetTexBufferSize` returns a different size from Dolphin for mipmapped textures (`128x32 RGB565` with 7 levels, `256x256 CMPR` with 8). Sizes without mipmaps match. See `texture/buffer_size`.

### Texture offsets on points and lines

- `GXEnableTexOffsets` changes a few edge pixels compared to Dolphin. See `primitives/tex_offsets`.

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

### Manual texcoord scale and cylindrical wrapping

- `GXSetTexCoordScaleManually` and `GXSetTexCoordCylWrap` have no effect, and `GXSetTexCoordBias` couldn't be told apart from the scale in the same scene. Dolphin repeats the texture and wraps coordinates the short way around. See `texgen/coord_modes`.

### Two-stage indirect texturing

- With an indirect first stage and a second textured stage (`GXSetTevIndRepeat` or `GXSetTevDirect`), the output is solid white where Dolphin shows the two textures multiplied. Probably the second stage's texture isn't sampled. See `tev/ind_repeat`.

### Indirect warp in replace mode

- Besides the edge shifts below, `GXSetTevIndWarp` with unsigned offsets in replace mode has a few blocks inside the shape that differ. See `tev/ind_warp`.

### Integer positions and packed colors in immediate mode

- Vertices with `S16`, `U16`, `U8` or `S8` positions, or packed colors, are drawn wrong, probably because the fractional bits and the color layout are ignored. Only float positions with `RGBA8` colors are right. The same happens with 2-component positions (`GXPosition2*`). See `primitives/vertex_formats` and `primitives/position_2d`.

### RGBX8 colors

- A `GX_RGBX8` color sent with `GXColor1u32` comes out wrong, and the alpha byte isn't ignored. See `primitives/color_entry`.

### Per-vertex matrix index

- `GXMatrixIndex1u8` with `GX_VA_PNMTXIDX` doesn't select the matrix slot. Vertices land where the wrong matrix puts them. See `primitives/matrix_index`.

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
- `texture/texobj_setters`
- `tev/ind_warp`
- `tev/ind_tile`

## Display lists

### The parser ignores some state

- The list parser has no handler for scissor, viewport (including depth range), projection, or line and point size, so lists that set them replay with whatever state was already set. This causes the `@dl` failures in `viewport/scissor_viewport`, `viewport/depth_range`, `pixel/fog_perspective`, `pixel/depth_precision`, `primitives/near_clip`, `texture/perspective`, `primitives/prim_types`, `primitives/line_point_sizes`, `pixel/fog_color`, `pixel/clip_coplanar` and `efb/scissor_offset`.

### Draws are skipped without a position array

- The parser skips every draw when no position array is bound, even for inline vertices. The runner binds a dummy array to get past this.

### Lists are cached by address

- A host that frees a list and reuses the address for another list of the same size gets the old list's draws. The runner keeps every list alive to avoid this.

### Texcoord formats in lists

- `texture/texcoord_entry` passes when drawn directly and fails from a display list (24,300 px), so the list parser handles one-component or small-integer texcoords differently.

### Failures shared with the immediate runs

- The `@dl` runs of `pixel/fog`, `pixel/blend_modes` and `tev/color_ops` fail with the same pixel counts as their immediate runs, so they share those causes.
- `primitives/vertex_formats@dl` fails differently (50,000 px against 232,772) and hasn't been looked at.

## Not covered yet

- Alpha output. The Dolphin side runs RGB8, so alpha isn't compared.
- The copy filter and clamp on display (XFB) copies. Dolphin ignores them for EFB-to-texture copies, so `efb/copy_filter` only checks that rainfall doesn't apply them there.
- Texture anisotropy.
- Bump texgen.
- `GXSetTevIndBumpST` and `GXSetTevIndBumpXYZ`, which need bump texgen with normal, binormal and tangent vertex data.
- The more exotic indirect-texture formats.
