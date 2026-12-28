# Project status

**Published release:** [v0.10.14-preview.8](https://github.com/Decitle/CX/releases/tag/v0.10.14-preview.8)  
**Development milestone:** v0.11.0 Skript-first language overhaul  
**Integration PR:** [#2 — v0.11.0-language-overhaul](https://github.com/Decitle/CX/pull/2) (open, draft, targets `main`)

**Latest completed six-target CI:** [run #225](https://github.com/Decitle/CX/actions/runs/52227062492) passed Linux x86-64/ARM64, Windows x86-64/ARM64, and macOS x86-64/ARM64 on the expression-validation source/test head. All six targets passed their platform-applicable CTest suites (34 tests on Linux; 32 on Windows and macOS), all-example syntax checks, package creation and their configured extracted Number Hunt package checks; Linux/Windows also passed their graphical startup smoke tests, while macOS uses archive/CLI package validation rather than an automated graphical startup test.

Run #225 includes the check-only expression preflight and its dormant-code regressions: malformed expressions in uncalled functions, event branches, `else` branches and nested loops are detected without running those bodies. It also validates valid unseeded random syntax without consuming a random stream. The documentation/handoff refresh in this commit is being rechecked by the follow-up native matrix.

## Repository state

- `main` remains the v0.10.14 release line. The v0.11.0 branch is unmerged and contains the active language overhaul.
- The development branch is synchronized with `main` and remains isolated behind draft PR #2.
- The PR must stay a draft until syntax acceptance, public documentation, examples, clean package checks, and owner review are complete. Do not tag or publish v0.11.0 based on an isolated change or a green CI run.

## Mouse and desktop file-drop input

The mouse API supports press, release and movement events, normalized button names, held-state conditions, window-pixel coordinates and deltas. Focus loss clears held state without fabricating release events. Desktop file drop is a separate optional native integration, currently available only through the Linux X11/XWayland adapter; `/attach` simulates the same runtime event on other hosts.

The file-drop event delivers an absolute filesystem path, not file contents. The runtime now checks path resolution errors, normalizes lexical components, rejects non-regular files, and attempts to open the file for reading before dispatch. It does not read or retain file contents, validate an extension/MIME family, or guarantee the path will remain available when a script later uses it. Missing-path and directory rejection have regression coverage. Windows/macOS native drag-and-drop, target-level file filters, and a general text-file reader remain unimplemented.

## Current validation gate

A green native matrix covers builds, CTest, standalone and multi-file example syntax checks, documentation snippets, packaging and the smoke tests configured in CI. `cx-cli --check` and project loading share a side-effect-free expression syntax pass over bootstrap statements, all event/function bodies and nested branches/loops. That pass checks syntax, not runtime values, types, asset/entity existence or seeded-stream availability; it does not execute handlers or mutate project state. The matrix does not prove physical-device rendering quality or native macOS/Windows file-drop integration. The v0.11.0 searchable release reference remains pinned to v0.10.14 until the complete language surface is accepted.

## What is implemented on the development branch

The branch has moved well beyond the original v0.10.14 baseline. Its implemented language work includes:

- Natural single-value random integer and number expressions, plus random item/element selection from CX lists. An automatically initialized default random stream is available, with explicitly seeded named streams as an optional deterministic facility.
- English-first numeric expressions for common operations, including absolute value, square root, floor/ceiling, sine/cosine/tangent, rounding, average/mean/median, sum/product, minimum/maximum and natural clamp syntax. Technical helpers and compact function forms remain available.
- Worded comparison aliases alongside symbolic operators, plus list membership and type/presence conditions; the full implemented comparison vocabulary and sign/parity/type/emptiness predicates now have dedicated runtime regression coverage.
- Skript-style `else if` chains are parsed into nested conditional branches and have runtime tests for first-match behavior, fall-through, final `else`, and nested chains.
- Function signatures accept typed parameters, optional trailing defaults, and declared return types in both `returns type` and Skript `:: type` forms. Runtime checks validate argument counts, value types, and return types while preserving legacy untyped functions. Defaults run at call time from left to right; typed boolean defaults can evaluate comparison expressions such as `{_value} == 5`. This feature set passed six-target run #129.
- Key input now has matching press/release event families: `on press key "SPACE":`, `on release key "SPACE":`, and consistent `on key ... pressed/released` aliases. Edge events stay distinct from held-key state; focus loss clears held keys without synthesizing release events. Parser and runtime regression tests cover the aliases and dispatch behavior.
- Mouse input has symmetrical press/release events plus an unfiltered pointer-move event; event locals carry window-pixel coordinates, canonical button names and signed deltas. Held-button conditions can be polled from tick handlers. The full parser/runtime/package checks passed in run #157.
- `log` is the canonical developer-output effect. `broadcast` and `send` remain exact compatibility aliases; all three append evaluated text to the developer log and are not player-directed messaging. Parser and runtime tests cover the three spellings.
- Entity path-follow and held-key movement speeds accept numeric expressions, including variables and arithmetic. Path speeds are validated at assignment; movement speeds are reevaluated each time the movement statement runs.
- CTest syntax-checks fenced `cx`/`skript` snippets in the public Markdown documentation and README in addition to checking standalone and multi-file examples.
- Engine setting names remain stable underscore identifiers shared with `config.json`; their technical spelling is intentional rather than an incomplete prose alias.
- Typed sprite/entity object references with live-instance identity, property getters, the shared `<property> of <object>` setter grammar, and its equivalent possessive setter form. Supported getter/setter aliases, texture/visibility writes, maximum-health spellings, type restrictions and stale-handle behavior have expanded runtime test coverage.
- Entity classification and tag collection operations, including whole-set tags, add, remove, clear and has-tag checks.
- Expanded tests for expressions, loops, event syntax and runtime payloads, object-reference property aliases, variable effects, room transitions, screen effects, entity tags, and packaging.
- Cross-platform runtime packaging and six-target validation are covered by the test workflow. The package-default correction, key press/release events, mouse press/release/move events, held-button conditions and packaged Number Hunt smoke tests passed the complete six-target run #157.
- CI now syntax-checks each standalone `.cx` example and every multi-file example project through `tools/check_examples.py`; graphical smoke tests and runtime behavior tests remain separate.
- A shared, side-effect-free expression preflight now checks values and conditions in bootstrap code, event handlers, function defaults/bodies and recursively nested branches/loops. It is used by both `cx-cli --check` and normal project loading. It validates syntax and function call arity without evaluating script values, executing handlers or consuming random streams; runtime-value/type semantics remain separate.

Historical validation: run #144 exposed the invalid default package config; commit `79d37f2` corrected it, and run #153 validated the package change and key-release events. Runs #186 and #187 completed the all-six-target language, documentation-snippet, package, and repository-cleanup validation. Run #203 later exposed a test-fixture error: `true` is a valid numeric value for `engine::ambient_light`, so the diagnostic-history test did not generate an error; commit `005a616` changed the fixture to non-numeric text. Run #204 confirmed six-target builds and CTest, then identified the Windows ARM64 package-cleanup lock described above. The current branch hardens process-tree shutdown and cleanup retries; fresh CI is still required. The optional physics-body first slice is a separate v0.12.0 foundation and is not being conflated with v0.11.0 language acceptance.

## v0.12.0 gameplay foundations

The first optional physics-body slice is implemented on the development branch: fixed-tick world-pixel velocity, configurable gravity, per-entity gravity scale, top-down zero-gravity movement, swept AABB tile/room-edge/static-blocker collision, grounded state and movement-ownership guards. It is a separate v0.12.0 foundation. Run #157 also exercised the full current CTest suite and all package checks across the six native targets.

## Remaining v0.11.0 acceptance work

The principal P0 random-expression gap, **count-prefix/plural random list assignment**, has been implemented and covered by runtime tests. Its initial feature milestone passed six-target CI in run #100; the current runtime/source commit was later validated in run #129:

```skript
set {rolls::*} to 5 random integers between 5 and 96
```

The implementation accepts a numeric count expression from 0 through 4096 and expands the results into sequential indexed list entries through the existing scalar `Value` evaluator. It covers integer/number output, `between`/`from`, named streams and zero-count clearing. The current implementation and its full regression suite are included in successful six-target run #157.

Other remaining acceptance work includes:

- Continue the subsystem-by-subsystem grammar and compatibility audit. The P0 side-effect-free expression syntax pass is now implemented and covered by dormant-code regression tests, but specialized UI, graphics, audio, settings and command families still need their complete source-to-documentation review.
- The natural possessive property setter alias now normalizes to the shared object-property operation and has object-handle regression coverage, including getter/setter aliases and live-instance validation. Event headers are enumerated in the syntax guide and covered by positive alias and negative selector tests. Runs #132 and #134 validate the converted wait/periodic limits, suspended trigger cancellation, effective `engine::tick_rate` checks, balanced key-header grammar, and animation completion across room transitions on all six native targets.
- The first-steps example and quickstart now demonstrate a live canvas score HUD, and the beginner/getting-started guides explain that on-screen text is distinct from developer-log output.
- Added an asset-free first complete game, Number Hunt, with a multi-file example project, step-by-step tutorial, and runtime coverage of a full round lifecycle.
- Expand the initial positive/negative syntax corpus across all advertised language families and compatibility aliases. The current subsystem corpus checks canonical/legacy forms, normalized parser meaning, invalid values, ambiguous anchors, missing selectors, and whitespace-only quoted event selectors. Runtime CTest coverage now checks every documented event payload field and the full implemented English comparison operator vocabulary; broader condition lifecycle cases remain part of the audit.
- Number Hunt's package, manifest, packaged-CLI and target-appropriate launch checks have passed across the six CI targets in runs #170, #171, #186 and #187. Repeat those checks on the final frozen v0.11.0 head after owner acceptance; a tagged public release remains a separate workflow.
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
