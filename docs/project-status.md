# Project status

**Published release:** [v0.10.14-preview.8](https://github.com/Decitle/CX/releases/tag/v0.10.14-preview.8)  
**Development milestone:** v0.11.0 Skript-like language overhaul  
**Integration PR:** [#2 — v0.11.0-language-overhaul](https://github.com/Decitle/CX/pull/2) (open, draft, targets `main`)  
**Latest completed six-target CI before the current documentation cleanup:** [run #162](https://github.com/Decitle/CX/actions/runs/51857331527) — all six native targets passed (Linux x86-64/ARM64, macOS ARM64/x86-64, Windows x86-64/ARM64). This run validated the prior branch head `6414b1b8`; the follow-up documentation cleanup will receive its own CI run.

**Package validation (run #144):** [GitHub Actions run 51685298298](https://github.com/Decitle/CX/actions/runs/51685298298) built the native targets and passed CTest on the observed Linux and Windows jobs, but those jobs failed the extracted Number Hunt launch check because the package generator wrote `{}` as `config.json`. CX's configuration reader accepts a multiline object with one quoted setting per line, not an empty one-line object. The newline-only fix in `92d9bf9` corrected the file ending but not its contents.

**Follow-up changes:** key-release events were added in [commit `def94f5`](https://github.com/Decitle/CX/commit/def94f503fb5034c631b6d5e84f2e2291c877fc7); the package-default correction landed in [commit `79d37f2`](https://github.com/Decitle/CX/commit/79d37f2b02ad30fd41808a9864c7fbb989887bd8); [commit `9987292`](https://github.com/Decitle/CX/commit/99872921037ec9629e9a650c0ed5f7f35f1d6447) registers the key-edge runtime regression; and commits [`cc8fe36`](https://github.com/Decitle/CX/commit/cc8fe3663f09c486f3170e1287d485c2c0df6b75), [`961261c`](https://github.com/Decitle/CX/commit/961261c41ead4b2335716b6e4dfc9aa37547137f), [`893e27f`](https://github.com/Decitle/CX/commit/893e27f6ae6b0cf5ed80e8a12e540d671e418bf1), and [`14e7a51`](https://github.com/Decitle/CX/commit/14e7a51f12cb056bccb838df2738523d3aa24d2c) add mouse input, regression tests, held-button conditions and the test API correction. Runs #154 and #157 validate the mouse layer; #157 is the current full six-target green run.

**CI gate:** the valid default package configuration, key press/release events, mouse press/release/move events, held-button conditions and package smoke checks are verified by the full six-target run #157.

**First-run setup:** the regular graphical build uses CMake's defaults; no CX-specific configuration flags are required. An empty project folder is scaffolded automatically, `config.json` is optional, and the getting-started guide now explains that a creator can begin with a folder and a `.cx` script.

## Mouse input increment (validated)

The current increment adds `on press mouse button`, `on release mouse button`, and `on mouse move`, with equivalent `when`/past-tense aliases. Event locals capture window-pixel `{_mouse_x}`/`{_mouse_y}`, canonical `{_mouse_button}`, and signed `{_mouse_delta_x}`/`{_mouse_delta_y}`. `mouse button "LEFT" is down` / `is held` can be polled from any condition block, including `on tick:`. Held-button state is separate from edge notifications and is cleared on focus loss. The SFML host maps native pointer events into the runtime while preserving existing canvas-button clicks. Parser and runtime regressions passed in all six targets in run #157. Run #160 additionally validates the focus-loss pointer-delta reset and the screen-effect documentation correction. The preferred `on file drop:` spelling and `{_dropped_file}` local are implemented; `on file dropped:`, `on file attach:`, `on file attached:`, and `{_attached_file}` remain compatibility aliases. The host integration is optional and native desktop file dropping is currently available only on Linux X11/XWayland; the CLI `/attach` route exercises the same runtime payload on other hosts. The event delivers a resolved filesystem path as a CX string; it does not read or parse file contents. There is no built-in extension/MIME/encoding/size filter or general text-file read API yet. The current audio-import example stores any dropped regular-file path and only attempts audio loading at playback, so it demonstrates path handoff rather than validated import. The runtime's current `is_regular_file` check does not independently prove read access, and filesystem absolute-path conversion errors still need explicit handling.

Automatic dragging is intentionally not included yet. The next design slice should provide stable canvas-element identity, pointer capture, parent-relative transforms, hit-testing and explicit screen-to-world conversion before exposing a high-level draggable property. This avoids conflating UI pixels with camera-transformed room coordinates.

## Repository state

The repository has two branches:

- `main` remains the published v0.10.14 line and has not been modified by the v0.11.0 work.
- `v0.11.0-language-overhaul` contains the active development work and is the head of draft PR #2. The development branch remains ahead of `main` with no commits behind. The ahead count changes as the active work progresses; the branch remains unmerged, and `main` is still the published v0.10.14 line.

The branches are **not merged**. That is intentional. PR #2 must remain a draft until the language acceptance work, documentation, examples, compatibility coverage, release verification and owner review are complete. Do not tag or publish v0.11.0 based on one isolated syntax improvement or a green CI run.

## What is implemented on the development branch

The branch has moved well beyond the original v0.10.14 baseline. Its implemented language work includes:

- Natural single-value random integer and number expressions, plus random item/element selection from CX lists. An automatically initialized default random stream is available, with explicitly seeded named streams as an optional deterministic facility.
- English-first numeric expressions for common operations, including absolute value, square root, floor/ceiling, sine/cosine/tangent, rounding, average/mean/median, sum/product, minimum/maximum and natural clamp syntax. Technical helpers and compact function forms remain available.
- Worded comparison aliases alongside symbolic operators, plus list membership and type/presence conditions; the full implemented comparison vocabulary and sign/parity/type/emptiness predicates now have dedicated runtime regression coverage.
- Skript-style `else if` chains are parsed into nested conditional branches and have runtime tests for first-match behavior, fall-through, final `else`, and nested chains.
- Function signatures accept typed parameters, optional trailing defaults, and declared return types in both `returns type` and Skript `:: type` forms. Runtime checks validate argument counts, value types, and return types while preserving legacy untyped functions. Defaults run at call time from left to right; typed boolean defaults can evaluate comparison expressions such as `{_value} == 5`. This feature set passed six-target run #129.
- Key input now has matching press/release event families: `on press key "SPACE":`, `on release key "SPACE":`, and consistent `on key ... pressed/released` aliases. Edge events stay distinct from held-key state; focus loss clears held keys without synthesizing release events. Parser and runtime regression tests cover the aliases and dispatch behavior.
- Mouse input has symmetrical press/release events plus an unfiltered pointer-move event; event locals carry window-pixel coordinates, canonical button names and signed deltas. Held-button conditions can be polled from tick handlers. The full parser/runtime/package checks passed in run #157.
- `send` and `broadcast` are currently identical developer-log output effects, not player-directed messaging; the docs state this explicitly and the core runtime suite verifies the equivalence.
- Engine setting names remain stable underscore identifiers shared with `config.json`; their technical spelling is intentional rather than an incomplete prose alias.
- Typed sprite/entity object references with live-instance identity, property getters, the shared `<property> of <object>` setter grammar, and its equivalent possessive setter form. Supported getter/setter aliases, texture/visibility writes, maximum-health spellings, type restrictions and stale-handle behavior have expanded runtime test coverage.
- Entity classification and tag collection operations, including whole-set tags, add, remove, clear and has-tag checks.
- Expanded tests for expressions, loops, event syntax and runtime payloads, object-reference property aliases, variable effects, room transitions, screen effects, entity tags, and packaging.
- Cross-platform runtime packaging and six-target validation are covered by the test workflow. The package-default correction, key press/release events, mouse press/release/move events, held-button conditions and packaged Number Hunt smoke tests passed the complete six-target run #157.
- CI now syntax-checks each standalone `.cx` example and every multi-file example project through `tools/check_examples.py`; graphical smoke tests and runtime behavior tests remain separate.

Historical validation: run #144 exposed the invalid default package config; commit `79d37f2` corrected it, and run #153 validated the package change and key-release events. The latest full six-target matrix is run #157. The optional physics-body first slice is a separate v0.12.0 foundation and is not being conflated with v0.11.0 language acceptance.

## v0.12.0 gameplay foundations

The first optional physics-body slice is implemented on the development branch: fixed-tick world-pixel velocity, configurable gravity, per-entity gravity scale, top-down zero-gravity movement, swept AABB tile/room-edge/static-blocker collision, grounded state and movement-ownership guards. It is a separate v0.12.0 foundation. Run #157 also exercised the full current CTest suite and all package checks across the six native targets.

## Remaining v0.11.0 acceptance work

The principal P0 random-expression gap, **count-prefix/plural random list assignment**, has been implemented and covered by runtime tests. Its initial feature milestone passed six-target CI in run #100; the current runtime/source commit was later validated in run #129:

```skript
set {rolls::*} to 5 random integers between 5 and 96
```

The implementation accepts a numeric count expression from 0 through 4096 and expands the results into sequential indexed list entries through the existing scalar `Value` evaluator. It covers integer/number output, `between`/`from`, named streams and zero-count clearing. The current implementation and its full regression suite are included in successful six-target run #157.

Other remaining acceptance work includes:

- Complete the subsystem-by-subsystem grammar audit. Some APIs intentionally retain technical arguments or specialized commands; their language surface still needs a consistency review.
- The natural possessive property setter alias now normalizes to the shared object-property operation and has object-handle regression coverage, including getter/setter aliases and live-instance validation. Event headers are enumerated in the syntax guide and covered by positive alias and negative selector tests. Runs #132 and #134 validate the converted wait/periodic limits, suspended trigger cancellation, effective `engine::tick_rate` checks, balanced key-header grammar, and animation completion across room transitions on all six native targets.
- The first-steps example and quickstart now demonstrate a live canvas score HUD, and the beginner/getting-started guides explain that on-screen text is distinct from developer-log output.
- Added an asset-free first complete game, Number Hunt, with a multi-file example project, step-by-step tutorial, and runtime coverage of a full round lifecycle.
- Expand the initial positive/negative syntax corpus across all advertised language families and compatibility aliases. The current subsystem corpus checks canonical/legacy forms, normalized parser meaning, invalid values, ambiguous anchors, missing selectors, and whitespace-only quoted event selectors. Runtime CTest coverage now checks every documented event payload field and the full implemented English comparison operator vocabulary; broader condition lifecycle cases remain part of the audit.
- Validate Number Hunt through the actual download/extract/launch path using an installed package. This update changes the packaged starter to Number Hunt and adds clean extraction, manifest, packaged-CLI, and Windows/Linux graphical-launch checks; macOS graphical launch remains manual. Then consider a larger follow-up game.
- Pass CI and release/package verification on the final accepted branch head.

## Documentation and public reference

`docs/reference.html` is byte-for-byte unchanged from `main`. It is the searchable **v0.10.14 release reference**, and is intentionally not being rewritten as part of an unaccepted development branch. The branch syntax guide, language charter, compatibility notes and audit describe the in-progress v0.11.0 language separately.

The development documentation changes are still confined to the unmerged branch. They are not part of the published main-branch documentation source yet. The versioned HTML reference shipped with v0.11.0 must be regenerated only after the final syntax surface is accepted.

## Next priorities

1. Complete the final subsystem-by-subsystem grammar audit and resolve any remaining P1 consistency gaps without adding unrelated engine scope.
2. Continue cross-system end-to-end scenarios from `docs/ENGINE_INTEROPERABILITY_AUDIT.md`, prioritizing renderer-level UI layering, mouse-driven UI interaction, and remaining room-bound event-family interactions.
3. Expand the positive/negative syntax corpus to every advertised syntax family and compatibility alias, including invalid mouse/button names and edge cases.
4. Bring examples, beginner materials, feature pages, and versioned reference generation into alignment with accepted canonical grammar.
5. Recheck Number Hunt through the final clean download, extraction, and launch path after the accepted branch head is frozen.
6. Run fresh six-target CI and final clean extraction/launch checks on the final accepted branch head.
7. Present the completed draft for owner review; merge and publish only after acceptance.

CX remains an experimental pre-release engine. The v0.11.0 milestone is not complete and v1.0 readiness is a later milestone.
