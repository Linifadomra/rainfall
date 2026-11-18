Known issues
============

These are the differences from Dolphin that `pluviometer` currently reports. The scene named at the end of each item reproduces it. Where the cause is a guess from the diff image and not something confirmed in the code, the item says "probably" because i might be fucking stupid and got it wrong.

## Wrong output

### Logic-op blending does nothing

- `GX_BM_LOGIC` isn't applied. See `pixel/blend_modes`.

### GXInitTexObjFilterMode has no definition

- `gx.h` declares it but nothing defines it, so calling it fails to link. The SDK name is `GXInitTexObjFilter`, which works. `FilterMode` is libogc's name.

### TEV stages with a large scale or bias

- With clamping off, 6 of the 48 combinations differ. See `tev/color_ops`.

### Fog range adjustment

- `GXSetFogRangeAdj` with a table from `GXInitFogAdjTable` does nothing. Dolphin gets darker fog toward the edges of the screen and moves it with the center value. Rainfall draws flat bands. See `pixel/fog_range_adj`.

### Z textures

- Replace mode (`GXSetZTexture`) gives a different depth result than Dolphin for Z8 and Z16. Add mode and the disabled case match. See `pixel/z_texture`.

### EFB pokes and peeks

- `GXPokeZ` doesn't write depth, so a depth-tested draw after it ignores it, and `GXPeekZ` doesn't return the poked value. See `efb/poke_z`. `GXPokeARGB` isn't declared at all and `GXPeekARGB` is a stub.

### Viewport jitter

- Field 0 of `GXSetViewportJitter` draws like a normal viewport. Dolphin shifts the image by a line. Field 1 matches. See `efb/viewport_jitter`.

### Lighting is slightly off

- Attenuation (`GXInitLightAttnA`/`K`) and specular (`GXInitSpecularDirHA`) look right but are off by up to 4 per channel, probably rounding in the light math. See `lighting/attn_coeffs` and `lighting/specular_ha`.

### Texture offsets on points and lines

- `GXEnableTexOffsets` moves a few edge pixels compared to Dolphin. See `primitives/tex_offsets`.

### Orthographic fog

- The `GX_FOG_ORTHO_*` types do nothing. Perspective fog matches. See `pixel/fog`.

### Early depth compare

- `GXSetZCompLoc(GX_TRUE)` acts like late compare. See `pixel/z_comp_loc`.

### RGBA6 and RGB565 pixel formats

- `GX_PF_RGBA6_Z24` and `GX_PF_RGB565_Z16` get no 6-bit or 5-6-5 rounding and no dithering. See `pixel/format_rgba6` and `pixel/format_rgb565`.

### Destination alpha

- `GXSetDstAlpha` has no effect on blending that reads destination alpha. See `pixel/dst_alpha`.

### EFB copies sampled from display lists

- `I8`, `IA8`, `I4` and `IA4` copies are converted to luma like Dolphin when sampled, but only for direct draws. A texture bound inside a display list stays full color. Same limit as paletted EFB textures. `efb/copy_tex` still fails on 360 edge pixels.

### Scaled and mipmapped EFB copies

- Dolphin doesn't downscale when the copy destination is smaller than the source here: it uses the destination size only as the row stride, so the picture is cropped and scrambled. Rainfall scales it down. Dolphin's reference comes from libogc, which may program the copy differently from the SDK the game was built with, so this scene may not reflect what the game does. Copies with mipmap generation differ too. Same-size, region and clear-on-copy copies match. See `efb/copy_modes`.

### Texgen normalize with a post-transform matrix

- Wrong coordinates with the normalize flag set. Without it they match. See `texgen/sources`.

### Manual texcoord scale and cylindrical wrap

- `GXSetTexCoordScaleManually` and `GXSetTexCoordCylWrap` do nothing. I couldn't separate `GXSetTexCoordBias` from the scale in the same scene. Dolphin repeats the texture and wraps coordinates the short way around. See `texgen/coord_modes`.

### Two-stage indirect texturing

- With an indirect first stage and a textured second stage (`GXSetTevIndRepeat` or `GXSetTevDirect`), rainfall draws solid white. Dolphin multiplies the two textures. Probably the second stage's texture isn't sampled. See `tev/ind_repeat`.

### Indirect warp in replace mode

- On top of the edge shifts below, `GXSetTevIndWarp` with unsigned offsets in replace mode has a few blocks inside the shape that differ. See `tev/ind_warp`.

### Packed colors

- Immediate vertices with a packed 16-bit color (`GXColor1u16` in `RGBA4`) are drawn wrong. See `primitives/vertex_formats`.

### RGBX8 colors

- A `GX_RGBX8` color sent with `GXColor1u32` comes out wrong, and the alpha byte isn't ignored. See `primitives/color_entry`.

### Per-vertex matrix index

- `GXMatrixIndex1u8` with `GX_VA_PNMTXIDX` doesn't pick the matrix slot, so vertices end up where the wrong matrix puts them. See `primitives/matrix_index`.

## Edge pixels only

Shapes are off by a pixel at polygon or texel edges and the insides match. Rainfall shifts every draw 1/12 px up and left to match how Dolphin's software renderer covers pixels. The 1/12 was fitted to these scenes, so a pixel here and there can still land on the other side.

- `primitives/line_point_sizes` (2 px)
- `efb/copy_tex` (16 px)
- `texture/perspective` (32 px)
- `primitives/tex_offsets` (160 px)
- `texture/formats_filtered` (173 px, off by 3 or 4, tolerance is 2). Moving the geometry also moves where textures are sampled, and it passed before the shift. Moving the texcoords back with screen-space derivatives made the other texture scenes much worse.
- `texgen/matrices` (264 px)

## Display lists

### Wide lines and points

- The list parser reads the line and point size, but only the direct draw path widens lines and points. Lists draw them one pixel wide. This is behind `primitives/line_point_sizes@dl` and `primitives/prim_types@dl`.

### Lists are cached by address

- If a host frees a list and reuses the address for another list of the same size, rainfall draws the old one. The runner keeps every list alive to avoid it.

### Vertex formats 2 to 7 in lists

- A recorded list that uses vertex format 2 or higher draws nothing for those draws, while format 0 and 1 are fine. This is why `primitives/position_2d@dl` and `primitives/vertex_formats@dl` fail. Not looked into yet.

### Texcoord formats in lists

- `texture/texcoord_entry` passes drawn directly and fails from a display list (24,300 px), so the parser handles one-component or small-integer texcoords differently.

### Failures that match the direct run

- The `@dl` runs of `pixel/fog`, `pixel/blend_modes` and `tev/color_ops` fail by the same pixel counts as the direct runs, so they have the same causes.
- `primitives/vertex_formats@dl` fails differently (50,000 px against 232,772) and I haven't looked at it.

## Not covered yet

- The `GXPoke*` state functions (`GXPokeBlendMode`, `GXPokeZMode` and the rest) are stubs. `efb/poke_state` only checks that setting them doesn't change normal draws, so it can't catch a real implementation going wrong. It needs `GXPokeARGB`, which isn't declared yet.
- Alpha output. The Dolphin side runs RGB8, so alpha isn't compared.
- Copy filter and clamp on display (XFB) copies. Dolphin ignores them for EFB-to-texture copies, so `efb/copy_filter` only checks that rainfall doesn't apply them there.
- Texture anisotropy.
- `GXSetTevIndBumpST` and `GXSetTevIndBumpXYZ`. They need bump texgen with normal, binormal and tangent vertex data.
- The more exotic indirect-texture formats.
