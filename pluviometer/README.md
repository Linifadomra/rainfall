Pluviometer
===========

Pluviometer is a test suite that compares the output of rainfall's GX renderer against Dolphin. Each test is a small C file that draws a scene with the GX API. The same file is built twice: as a GameCube `.dol` that runs in Dolphin, and into the `pluviometer` executable, which draws it with rainfall and compares the frame pixel by pixel.

Every scene is run two ways in rainfall: drawn directly, and replayed from a display list that Dolphin recorded. The game's models are stored as display lists and rainfall parses them with separate code, so both paths need to be checked.

The frames and lists from Dolphin are saved in `expected/`, so running the tests only needs rainfall. Dolphin and devkitPPC are only needed to add or change a scene.

## Running the tests

From the rainfall repo's root

```bash
cmake -S . -B build -G Ninja -DRAINFALL_BUILD_PLUVIOMETER=ON -DCMAKE_BUILD_TYPE=Release
ninja -C build pluviometer
build/pluviometer
```

To run less, pass a scene or an area: `build/pluviometer pixel/zmode` or `build/pluviometer tev`. `ctest --test-dir build -R pluviometer` also works.

The output is a table with one row per scene. The details of each failure (pixel counts, region, diff image path) are only printed when you name a scene or area, or set `GXT_DETAILS=1`. `pluviometer` exits with 1 if any scene fails. It renders headless by default. Set `GXT_WINDOWED=1` if you want a window.

A scene fails if any pixel is more than 2 off from Dolphin in one of its RGB channels. Alpha isn't compared, because the Dolphin side runs in RGB8 and has no framebuffer alpha. Pixels that are off get sorted into "inside shapes" and "along edges". The first kind is almost always a real bug. The second may only be a rasterization rule, but it still fails.

## On pull requests

`.github/workflows/pluviometer.yml` runs the suite on every pull request, on both the head and the base commit, and comments with what changed: runs passing, newly failing and newly passing. The job fails only if a run that passed on the base now fails, so the known failures don't turn it red. `GXT_JSON=file` is what writes the results the report reads.

## Debugging a failure

These environment variables are read by `pluviometer`:

- `GXT_DIFF_DIR=dir` is where the diff image for each failing scene is written. The default is `/tmp`. Red pixels are inside shapes and yellow pixels are on edges.
- `GXT_ACTUAL_DIR=dir` writes rainfall's own frame for every scene.
- `GXT_VERBOSE=1` keeps rainfall's startup logging.
- `GXT_WARMUP=n` is the number of frames rendered before the capture. The default is 3. Use 0 to capture the first, uncached call.
- `GXT_STRICT_DL=1` replays display lists without the workarounds below.

Before a list is replayed, the runner resets the GX state through the API and binds a dummy position array. The reset is needed because rainfall's list parser doesn't handle scissor, viewport, projection, or line and point size. The dummy array is needed because the parser skips every draw when no position array is set, even for inline vertices.

## Adding a scene

Create `tests/<area>/<name>.c` with a `static void draw(void)` and a `GXT_TEST(<area>, <name>);` line. The areas so far are `efb`, `lighting`, `pixel`, `primitives`, `tev`, `texgen`, `texture` and `viewport`.

Scenes start from `gxt_baseline()`, so they only need to set what they change.

If a scene can't be replayed from a display list (for example, because it contains texture addresses), use `GXT_TEST_NO_DISPLAY_LIST` instead.

Then regenerate the reference data. This opens a Dolphin window for a few seconds and rewrites everything in `expected/`:

```bash
DEVKITPRO=/opt/devkitpro DEVKITPPC=/opt/devkitpro/devkitPPC pluviometer/dolphin/bake.sh
```

The bake refuses to write anything if Dolphin's direct frame and display-list frame differ for a scene.

`tools/coverage.py` prints how many GX functions the scenes call. Add `--list` to see the ones they don't.

## Layout

- `include/gxt/` is the test API shared by both builds.
- `tests/` holds the scenes, grouped by area.
- `expected/` holds the PNGs and `.dl` files from Dolphin.
- `runner/` is the rainfall side.
- `dolphin/` builds the `.dol` and has the bake script.
- `tools/` has the generators.

See `KNOWN_ISSUES.md` for what currently fails and why.
