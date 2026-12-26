# 2D engine capability audit

**Scope:** source-backed review of the v0.11.0 development branch, checked against public headers, the parser/runtime, the graphical host, documentation, examples and CTest coverage.

This is a practical inventory of what a game author can build with CX today. It is not a claim that every 2D engine must implement every genre or that every imaginable mechanic needs a built-in command. A capability is considered supported when there is a public script/runtime path and a defined behavior. A feature that can merely be approximated with arbitrary script code is not automatically a first-class engine capability.

## Status key

- **Supported** — a usable public path exists and has meaningful automated coverage.
- **Limited** — a useful subset exists, but known boundaries prevent treating it as a general solution.
- **Missing** — no current public runtime or authoring capability was found.
- **Out of scope** — an intentional product boundary, not a near-term defect.

## Capability matrix

| Area | Capability | Status | Evidence and boundary |
|---|---|---|---|
| Project/runtime | Portable project folders, recursive multi-file `.cx` loading, config defaults, common assets, room JSON | **Supported** | `docs/projects-and-rooms.md`, `src/runtime.cpp`, project-scaffold tests |
| Project/runtime | C++20 headless core, graphical host, CLI checker, source-located diagnostics | **Supported** | `docs/architecture.md`, `src/cli_main.cpp`, parser/runtime tests |
| Language | Variables/interpolation, lists, conditions, loops, functions, returns, typed parameters/defaults, events, waits and periodic handlers | **Supported** | `docs/syntax.md`, expression/loop/event/task tests; exhaustive grammar/alias acceptance remains open |
| Language | Deterministic random streams, natural random scalar/list expressions, math, comparisons and predicates | **Supported** | `docs/features/seeded-random-streams.md`, random-stream and language-expression tests |
| Language tooling | Breakpoints, step-through execution, watch windows, call stack and live variable inspector | **Missing** | Current developer tools are CLI checks, diagnostics/logs, runtime reload and the in-game terminal |
| World | Orthogonal and 2:1 oblique/isometric rooms, textured tiles, collision overrides, overlays, named entrances and transitions | **Supported** | `src/rooms.cpp`, `docs/projects-and-rooms.md`, room collision/transition tests |
| World ownership | Room definitions with runtime-global entities/effects and explicit transition behavior | **Limited** | Room geometry is cached separately. Entities, paths, projectiles, lights, beams, canvases and animation are runtime-owned; there is no general room-owned entity registry or scene graph. See `docs/features/room-transition-lifecycle.md`. |
| Navigation | Tile-waypoint paths around static solid cells | **Limited** | Deterministic grid routing; not general A*, dynamic-obstacle planning, nav meshes or crowd steering |
| World authoring | Canonical cx-room JSON, named entrances, tile layers/overlays, texture scales and collision metadata | **Supported, data-first** | `docs/room-data.md`, `src/rooms.cpp`; experimental Room Studio is optional legacy tooling, not a required workflow |
| World authoring | Prefabs, reusable room templates, infinite/chunk-streamed maps, visual trigger/path authoring | **Missing** | No prefab/instancing or chunk-streaming system was found |
| Rendering | Textured sprites/entities, tiles, overlays, depth ordering, orthogonal and oblique drawing | **Supported** | `src/sfml_main.cpp`, room/render tests |
| Rendering | Pixel-art filtering, pixel-perfect option, responsive logical UI reference size, world-view-height setting | **Supported** | `EngineSettings` in `include/cx/runtime.hpp`, `docs/engine-settings.md` |
| Rendering | Ambient lighting, radial/cone lights, textured beams, endpoint lights, screen opacity/fade/shake | **Supported** | `docs/features/textured-beams.md`, `src/effects.cpp`, beam/screen-effect tests |
| Camera | Hard follow of one named entity, room-bound clamp, configurable vertical tile coverage | **Supported, limited** | Camera behavior is in `src/sfml_main.cpp`; no general camera object/controller is exposed |
| Camera | Smooth follow, scripted pan/zoom/rotation, camera zones, multiple viewports/split screen, general screen-to-world pointer conversion | **Missing** | Pointer events intentionally report window/client pixels; no public camera-control or pointer-coordinate conversion contract exists yet |
| Visual effects | Parallax backgrounds, particle emitters, shader/material graph, blur/bloom/distortion/post-process effects | **Missing** | No general particle or shader/material subsystem was found |
| 3D | 3D models, 3D scene renderer and 3D physics | **Out of scope** | CX is intentionally a lightweight 2D engine |
| Entities | Sprite/entity instances, texture, transform, visibility, health, kind/team/tags, typed runtime handles | **Supported** | `SpriteObject` in `include/cx/runtime.hpp`, object-reference/runtime tests |
| Collision | AABB hitboxes/offsets, eight collision channels/layers/masks, tile solidity metadata | **Supported** | `docs/world-and-entities.md`, collision and room-collision tests |
| Movement | Direct/scripted movement, key-driven movement, tile paths, tweens with easing/arc and ignore/stop/slide responses | **Supported, limited** | `docs/features/entity-tweens.md`, motion tests; commanded movement is not a physical simulation |
| Physics | Optional fixed-tick AABB bodies with world-pixel velocity, gravity scale, top-down zero-gravity movement, grounded state, jump velocity, swept collision against static solid tiles/room boundaries/explicit static blockers | **Limited (first slice)** | Implemented on the development branch with `tests/physics_runtime_tests.cpp`; dynamic body-vs-body response, friction/drag, one-way platforms, slopes, joints and polygon shapes are not yet included |
| Physics/collision | General dynamic entity-vs-entity response, continuous solver, one-way platforms, slopes, circle/polygon colliders, joints/constraints | **Missing** | The first body solver is axis-separated swept AABB against static room geometry and authored static blockers; it is not a general rigid-body engine |
| Projectiles | Single-target projectiles, damage/lifetime, radial/fan patterns, sampled tile/target sweep, ordered hit callbacks | **Supported, limited** | `docs/features/projectile-patterns.md`, projectile/attack-pattern tests; patterns target one named entity, not arbitrary teams or collision pairs |
| Interaction | Pair-specific trigger enter/exit, nearest eligible focus, entity classification/tag queries | **Supported, limited** | Trigger/focus tests; no wildcard/general collision event, line-of-sight query, prompt system or built-in interaction policy |
| Animation | Legacy directional movement frames; named sprite-sheet clips, loop/once, fixed-tick timing and completion payloads | **Supported, limited** | `docs/features/animation-clips.md`, animation tests; no blending, state graph, layered tracks, per-frame events or animation editor |
| Input | Keyboard press/release and held-key state; mouse press/release/move, held-button conditions, window-pixel coordinates and deltas; canvas click hit-testing; desktop file attachment | **Supported, limited** | `src/sfml_main.cpp`, `tests/mouse_input_runtime_tests.cpp`, and event-context tests; no action map, rebinding UI, touch API, or camera-aware pointer conversion |
| Desktop file-drop integration | Native file drop from the desktop into an open CX window | **Supported, platform-limited** | Optional X11/XWayland bridge on Linux; Windows/macOS native drag/drop adapters are not implemented. The CLI `/attach` path tests runtime dispatch independently of the native bridge. |
| Input | Gamepad/joystick hot-plug, analog axes, dead zones, rumble and controller mapping | **Missing** | No controller polling/mapping path was found |
| Input | Touch-first mobile controls, gestures and multi-touch | **Missing** | No mobile/touch host or gesture API was found |
| UI | Screen-space canvases, panels, text, buttons, progress bars; absolute/grid/relative layouts; live text interpolation | **Supported** | `CanvasElementType` in `include/cx/script.hpp`, canvas tests, Number Hunt |
| UI layout | Nested parent/child elements, arbitrary anchors to parent edges, dynamic per-property bindings, per-element corner radius/visibility/fade transitions, and pointer-captured dragging/reparenting | **Missing** | Canvas elements are a flat list with nine named screen anchors and static relative placement beside a previously declared button/panel; there is no parent tree, dynamic layout binding, per-element visibility state or transition model. |
| UI | Text inputs, checkboxes, radio groups, sliders, dropdowns, scrolling lists, and keyboard navigation | **Missing** | The current element model exposes panel/text/button/progress bar; OS file dropping is a separate optional desktop integration, not a built-in widget system |
| UI accessibility | Roles/labels, screen-reader support, predictable focus traversal, high-contrast and scalable text policy | **Missing** | No accessibility interface is present |
| Audio | Audio asset discovery, procedural waveform generation and WAV export, script play/stop requests | **Supported, limited** | `docs/features/audio.md`, audio tests/examples |
| Audio playback | Audible playback in builds configured with SFML audio | **Conditional** | `CX_ENABLE_SFML_AUDIO` defaults OFF and CI disables it; ordinary green CI does not prove audible output |
| Audio production | Music streaming, mixer buses, volume/pan automation, ducking, spatial audio, playback handles and preview backend | **Missing** | No general mixer/playback-handle model was found |
| Persistence | Persistent globals in CSV/cache/manifest with backup and writer recovery rules; RAM-only and event-local lifetimes | **Supported, limited** | `docs/variable-storage-recovery.md`, storage tests |
| Game saves | Save slots, versioned world snapshots, entity/room/inventory/quest serialization, checkpoint restore and cloud sync | **Missing** | Persistence is variable-oriented; world state is rebuilt on start/reload |
| Assets | Texture/audio/font folder discovery, symbolic asset references, runtime package manifest and native dependencies | **Supported, limited** | `tools/package_runtime.py`; no full importer/atlas/dependency graph/live-reload system |
| Authoring | Hand-authored room JSON, example rooms, CLI script checking; optional legacy Room Studio | **Limited** | No maintained complete scene/level editor, visual scripting IDE, or standard editor importer exists yet |
| Performance | Fixed-step simulation separated from drawing, bounded projectile counts, texture caches/batching, storage/collision regression coverage | **Supported, limited** | No general profiler, allocation inspector, frame capture, stress dashboard, spatial broadphase or large-world benchmarks |
| Platform | Native Windows/Linux/macOS packages for x86_64 and ARM64 | **Supported, limited** | Six-target CI is not physical-device QA; Linux uses XWayland and Chromebook arrangements are not universally validated |
| Platform | Native Wayland, mobile, browser/WebAssembly, console and 32-bit packages | **Missing / not validated** | Not in the current native matrix |
| Multiplayer | Local split-screen, network transport, replication, authority, rollback/lockstep and matchmaking | **Missing** | No networking/multiplayer runtime was found |
| Content | Localization catalogs, font fallback pipeline, RTL layout and controller glyph sets | **Missing** | Text is currently direct script text with a configured font path |

## What kinds of games fit today?

| Game shape | Assessment | Why |
|---|---|---|
| Clicker, quiz, button puzzle, score/challenge game | **Good fit** | Canvas UI, events, variables, conditions, random values and Number Hunt demonstrate the core loop |
| Small top-down room adventure | **Possible with limits** | Rooms, scripted movement, AABB/tile collision, triggers, focus, tweens, canvas status text and persistent variables exist; physics, save slots, inventory UI and room-owned lifetimes are missing |
| Small arcade shooter or boss-pattern prototype | **Possible with limits** | Target-bound projectiles and radial/fan patterns exist; arbitrary projectile collisions and actor physics do not |
| Small platformer or physics puzzle | **Prototype possible with limits** | The first fixed-tick AABB body slice provides gravity, jump velocity, grounded state and swept static-world collision. Dynamic body response, acceleration input, friction/drag, slopes and one-way platforms remain missing |
| Rhythm/timing-sensitive action game | **Not ready** | Precise input timestamps, calibrated latency, music streaming and audio verification are absent |
| Visual novel/dialogue-heavy game | **Small projects possible** | Text and buttons can display scenes/choices, but scrolling, richer controls, localization and save slots are missing |
| RTS, crowd simulation or large bullet-hell scene | **Unproven / poor fit** | No general spatial broadphase, dynamic physics solver or large-scene profiler exists |
| Online co-op/competitive game | **Not supported** | No networking, replication, authority or synchronization layer |

These assessments describe built-in workflows, not what an author could approximate with arbitrary script code. A game can be possible without a dedicated engine feature, but reliability, reuse and authoring effort are different questions.

## Priority order

1. **P0 — Finish the first-game/package acceptance gate.** Number Hunt must be the packaged starter; all six archives must extract, pass manifest verification, pass the included CLI, and launch graphically where CI supports it. This proves that an ordinary user can use the engine they receive.
2. **P1 — Broaden deterministic 2D movement physics.** The optional fixed-tick AABB body and static-world collision foundation already exists. Add dynamic body-vs-body response, acceleration-based input, friction/drag, one-way platforms, slopes and richer contact normals while preserving existing direct movement/path/tween defaults. Add dynamic entity response and one-way platforms only after the first contract is stable.
3. **P1 — Complete practical input and camera APIs.** Add action mapping, keyboard rebinding, gamepad axes/dead zones, mouse world-coordinate conversion, camera smoothing and scripted pan/zoom. These should share one coordinate/time contract rather than growing into one-off handlers.
4. **P2 — Save slots and world-state serialization.** Keep the current variable store, but add versioned save games for rooms, entities, inventory/quest state and checkpoints with transactional writes/migration tests.
5. **P2 — Complete common UI controls.** Add text input, toggles, sliders, choice/list controls, scrolling, keyboard/controller focus traversal and accessibility metadata.
6. **P2 — Expand authoring and asset pipeline.** Add entity placement/inspection, visual path/trigger authoring, animation editing, atlas/import validation, dependency reporting and optional hot reload.
7. **P3 — Production audio and visual effects.** Add playback handles, mixer buses, volume/pan/fades, deterministic particle emitters, post-process/material hooks and richer animation blending.
8. **P3 — Profiling, scalability and platform breadth.** Add profiler/stress scenes; use benchmarks to justify spatial indexing, pooling or streaming. Consider native Wayland/mobile/web only when those targets become an explicit project goal.
9. **Later / separate product decision — Multiplayer, consoles and 3D.** These require distinct architecture and should not displace core 2D gameplay reliability.

## Audit rules

- A parser command is not a supported capability unless runtime behavior and lifecycle are defined.
- Mark a feature limited when important use cases depend on workarounds.
- Every new system needs ownership, time-step, event ordering, room-transition, reload, save, diagnostics and test contracts before its script syntax is expanded.
- Revisit this matrix when implementation or test coverage materially changes.
