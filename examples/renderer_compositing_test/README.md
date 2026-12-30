# Renderer compositing and camera-shake test

This is a disposable, self-contained project for testing the renderer's world-space overlay coverage and the existing layer order. It is an ordinary CX project; it does not modify user data. The room JSON is Room Studio's serialized room format, not a hand-authored scripting format; use Room Studio to make room edits. Optional `tileScales` is omitted when every tile uses the default scale of 1.0.

## Run it

Build the `v0.11.0-language-overhaul` branch using the repository's normal CMake instructions. From the repository root, run:

```bash
./build/cx-cli --check examples/renderer_compositing_test
./build/cx-engine examples/renderer_compositing_test
```

On Windows, use `build/Release/cx-cli.exe` and `build/Release/cx-engine.exe`. On macOS, the binaries are normally under `build/`.

## Controls

- **S** — shake the world for 0.9 seconds without a flash. Keep lighting enabled and inspect all four viewport edges.
- **B** — shake and trigger a screen flash together.
- **F** — flash without shake, for comparison.
- **L** — toggle ambient lighting so you can compare the room before and during the shake.

The room is larger than the viewport so its floor always exists beyond the visible area. The floor's thin grid makes an uncovered strip easier to notice. A HUD stays in screen space. The center marker passes behind the `foreground` canopy and the `above_entities` canopy, while a cyan rune is drawn in the background layer.

## What to check on the current branch

The suspected issue is that the ambient-darkness and screen-flash rectangles are positioned around the unshaken camera center while the world view itself is displaced. During **S**, look for a narrow, brighter strip at one viewport edge. During **B**, look for a pale/unflashed strip at the shifted edge. **F** provides a no-shake flash reference. If you see an edge strip, note which edge and whether it appears during S, B, or both.

The HUD should remain unaffected by world lighting and world flash, because canvas UI is drawn in the screen-space pass after those world effects. The marker should be partially occluded by the foreground cover and further covered by the above-entities overlay.

A shake is transient; press the key again after it settles to repeat the test. After the renderer fix is applied, the same test should show complete ambient/flash coverage with no exposed edge. This fixture is intended for manual visual verification as well as CI's normal `cx-cli --check` project check. It is not itself proof of a pixel-perfect screenshot comparison.
