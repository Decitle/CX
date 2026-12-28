# Roadmap

**Product goal:** a lightweight, reusable 2D game engine with an approachable Skript-inspired language, a modular C++ core, and a workflow that lets a beginner make a complete game without first learning C++.

The roadmap is dependency-ordered, not a delivery-date promise. It distinguishes a parser command from a tested, usable game capability. The [engine capability audit](ENGINE_CAPABILITY_AUDIT.md) is the broad inventory of supported, limited and missing 2D-engine features; the [interoperability audit](ENGINE_INTEROPERABILITY_AUDIT.md) tracks which existing systems have been proven together.

## Published baseline

- Published runtime: [v0.10.14-preview.8](https://github.com/Decitle/CX/releases/tag/v0.10.14-preview.8).
- `main` and the public versioned reference remain on v0.10.14 until the development branch is accepted.
- The active branch is `v0.11.0-language-overhaul`; draft PR [#2](https://github.com/Decitle/CX/pull/2) remains open and unmerged.
- Current all-six-target CI status and the verified branch head are tracked in [project status](project-status.md); mouse press/release/move events, held-button conditions and focus-loss pointer reset have already passed cross-platform validation.

## v0.11.0 — language consistency and first-game acceptance

**Purpose:** complete the English-first/Skript-like language surface, keep older accepted syntax working where practical, and prove a user can run the first complete game from the distributed runtime.

### Completed language/runtime work

- Natural random scalar/list expressions, seeded streams, natural math, comparisons and predicates.
- Typed sprite/entity references, common property getter/setter contracts and possessive setter alias.
- Typed function parameters, optional trailing defaults, return types and runtime validation.
- Event payload contracts, positive/negative event-header corpus, suspended-handler lifecycle and room-context safety; mouse press/release/move events expose cursor coordinates and drag deltas, and held-button conditions support tick polling.
- Fixed-step tweens, paths, collision filters, triggers, focus, projectiles, named animation clips, lights/beams, screen effects and canvas UI.
- Cross-system tests for animation completion across room transitions and fade/shake interruption across room transitions.
- CI syntax checks for standalone examples and multi-file projects, plus parse-checking fenced `cx`/`skript` snippets in Markdown documentation and the README.
- A side-effect-free value/condition expression preflight shared by `ScriptParser::parseDirectory`, runtime project loading and `cx-cli --check`; it traverses bootstrap code, event handlers, function defaults/bodies and nested branches/loops without executing script code or consuming random streams.
- Path-follow and held-key movement commands accept evaluated numeric expressions; legacy quoted numeric path speeds remain accepted.
- The canonical developer-output effect is `log`; `broadcast` and `send` remain compatibility aliases.

### Remaining v0.11.0 gates

1. Number Hunt's extracted package, manifest, packaged-CLI and target-appropriate launch checks passed on all six native targets in [run #225](https://github.com/Decitle/CX/actions/runs/52227062492) and again on the refreshed documentation/handoff head in [run #227](https://github.com/Decitle/CX/actions/runs/52230572985). Repeat this validation on any later frozen release candidate; macOS physical-device graphical testing remains a manual platform check.
2. Finish the broader syntax-family and compatibility audit. The shared expression syntax preflight is implemented and covered by dormant-code tests; remaining UI/graphics/audio/settings families and their runtime/error boundaries still need a complete source-to-doc review.
3. Align examples, beginner material, feature pages and the searchable versioned reference after canonical grammar is frozen. The release reference stays pinned to v0.10.14 until acceptance.
4. Run final six-target CI on the final accepted head, including documentation-snippet checks and clean package extraction/launch, then present the draft for owner review.

**Release rule:** do not merge PR #2, tag v0.11.0 or publish a release until these gates and owner review are complete.

## v0.12.0 — gameplay fundamentals

This is the next major engine-capability milestone after v0.11.0 acceptance. It is ordered by how many ordinary 2D game workflows each gap blocks.

### P1 — deterministic 2D physics and movement

Add an **optional** physical-body model. Existing sprites, direct movement, paths and tweens keep their behavior unless a body is explicitly enabled. The first bounded body/tile-collision slice is now implemented on the development branch; all-six-target CI is pending.

Implemented first contract:
- world-pixel velocity, configurable downward gravity in pixels/second², and per-entity gravity scale;
- fixed-tick integration tied to `engine::tick_rate`;
- swept AABB resolution against solid room cells, the active room boundary and explicitly marked static movement blockers;
- grounded/contact state plus script-readable velocity and grounded values;
- explicit movement ownership: an enabled body cannot also follow a tile path or position tween;
- a top-down/weightless mode using gravity scale `0` and held-key movement on both axes;
- regression tests for falling, landing, jump velocity, high-speed wall contact, top-down movement and ownership/range validation.

Still required for a broader platformer/physics workflow: dynamic body-vs-body response, acceleration-based input, friction/drag, one-way platforms, slopes, mass/restitution and richer contact normals. The first solver intentionally stays AABB/static-world based.

Keep the first solver intentionally bounded: AABB bodies and static room geometry first. General polygon/circle collision, joints, body stacks and fluids are not prerequisites for the first platformer slice. Add entity-vs-entity response and one-way platforms only after the basic body/tile contract is stable.

**Acceptance slice:** a small asset-free platforming project with gravity, jump, landing, walls, camera follow, restart/checkpoint and automated lifecycle tests. The first movement/landing kernel exists; the platformer project should be added after CI validates the body contract and after a clear checkpoint/restart behavior is chosen. A moving platform is deferred until moving-obstacle ownership is settled.

### P1 — practical input and camera contracts

- Action mapping that can bind multiple keys and gamepad controls to named actions.
- Gamepad hot-plug, analog axes, dead zones and button edges; configurable keyboard rebinding.
- Mouse-wheel events and explicit logical-screen-to-world coordinate conversion; mouse press/release/move events and held-button polling are already implemented. Keep window pixels, logical canvas coordinates and camera-transformed world pixels as distinct coordinate spaces.
- Camera smoothing, target offsets, scripted pan/zoom and room bounds; keep current hard-follow behavior for compatibility.
- Integration tests for focus loss, device disconnect, room transitions, aspect-ratio changes and UI/world coordinate separation.

### P2 — complete game state and common UI

- Versioned save slots for room, entity, inventory/quest and progression state, while retaining the current variable CSV/cache format as a lower-level store.
- Transactional save/checkpoint/restore and migration tests.
- Text input, toggles, sliders, choice/list widgets, scrolling and focus navigation.
- Candidate declarative UI-layout slice: parent/child anchors, dynamic bindings to CX variables, corner radius, per-element conditional visibility, show/hide fades and pointer-captured drag/reparenting. Keep these in the existing CX language rather than adding a second scripting runtime unless a concrete need emerges. This remains future work after v0.11.0 language acceptance; the exact grammar and architecture are intentionally unsettled.
- Keyboard/controller focus order, accessibility labels/roles, high-contrast and larger-text controls.

### P2 — authoring and assets
Native frameless desktop window chrome/titlebar dragging is a separate host-windowing feature, not part of in-game canvas layout. If pursued, it must have a cross-platform host contract and explicit drag-region, resize, maximize, minimize and close tests on Windows, Linux and macOS before it is described as supported.


- Evaluate a Tiled JSON-to-cx-room converter as the standard external authoring path. Define tileset mapping, projection, layer/depth conversion, entrances, collision metadata and unsupported-feature diagnostics before implementation. Direct Tiled import is not currently supported.
- Animation clip/sheet editing, origin/pivot editing and atlas validation.
- Asset import/dependency report, stable IDs and optional hot reload.
- Prefab/template workflow only after object ownership and save semantics are stable.

## v0.13.0 — presentation and scale

- Audio playback handles, mixer buses, volume/pan automation, ducking, streamed music and a testable null-audio backend.
- Particle emitters with deterministic fixed-step simulation, bounded counts and room/global lifetime rules.
- More complete animation: cross-fade, state machine, layered tracks and frame events.
- Profiler, memory/allocation counters, frame/tick breakdown and representative stress scenes.
- Spatial broadphase and object pooling only when benchmarks show the current data structures limit real projects.

## Later / separate product decisions

- Native Wayland backend or a different host backend; native touch/mobile; WebAssembly/browser; consoles.
- Multiplayer transport, replication, authority, rollback/lockstep, matchmaking and networking security.
- 3D rendering/physics is intentionally outside the current lightweight 2D product scope.

## Dependency rules

- Do not build dynamic physics on top of the current tween API; define body ownership and fixed-step time explicitly.
- Do not add generalized collision events before bounded filtering, ordering, identity and cancellation are specified.
- Do not serialize every runtime object until room/global ownership and asset identity are stable.
- Do not promise audio behavior from builds where `CX_ENABLE_SFML_AUDIO=OFF`.
- Do not infer performance from CI runner timings; profile representative projects on modest physical hardware.
