# Testing and validation

CX uses CTest for its C++ and Python regression suite. The development branch is validated on six native targets: Linux x86_64/ARM64, Windows x86_64/ARM64, and macOS x86_64/ARM64. The latest completed six-target green run is [run #187](https://github.com/Decitle/CX/actions/runs/51903361110). It passed native builds, CTest, documentation-snippet parsing, all-example syntax checks, runtime packaging, extracted Number Hunt package checks, and the configured platform-appropriate smoke tests. Run [#188](https://github.com/Decitle/CX/actions/runs/51903799133) is validating this final documentation synchronization.

The CI workflow runs CTest on every native target. Graphical startup smoke tests run on Linux and Windows runners; macOS graphical startup is not currently covered by that automated smoke step. Native build/test evidence is separate from physical-device checks of rendering, scaling, mouse behavior, compositors, and performance.

## Build and run tests

    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel
    ctest --test-dir build --output-on-failure

For Visual Studio generators, add -C Release to CTest:

    ctest --test-dir build -C Release --output-on-failure

## What the suite covers

The current CTest targets cover the scripting runtime, project scaffolding, persistent-variable manifests, cross-platform threaded save locking, attack-pattern geometry, projectiles, collision channels, motion/tweens, textured-beam geometry, animation clips, room collision, interaction focus, deterministic random streams and language expressions (including the complete natural comparison alias matrix), typed object references and property aliases, event syntax and runtime event-context payloads, variable-effect syntax, room transitions, loops, screen effects, delayed-task lifecycle, the positive/negative subsystem syntax corpus, documentation-snippet parsing, and room transitions. Linux-only tests additionally cover process-level save/recovery behavior and Wayland startup guarding. The suite also includes Room Studio server validation and source/runtime packaging tests.

The process-level storage interruption tests are intentionally Linux-only because they use POSIX process and file-lock APIs. A separate cross-platform threaded-save test exercises the project lock and verifies that the final CSV/cache/manifest generation remains coherent; native Windows CI runs that test through the LockFileEx implementation. Multi-process Windows crash/recovery coverage remains a separate future improvement.

The subsystem syntax corpus checks both canonical word-spaced forms and legacy aliases, verifies normalized parser fields, and rejects malformed values, ambiguous anchors, missing event selectors, and invalid mouse-button names. It also verifies numeric expressions, variable-backed path and movement speeds, and the legacy quoted path-speed spelling. Mouse event syntax coverage includes canonical names and the documented `PRIMARY`/`SECONDARY`, `LMB`/`RMB`, `MMB`, `X1`/`X2`, `BUTTON1`–`BUTTON5`, and `MOUSE1`–`MOUSE5` spellings. Runtime integration tests separately assert every documented payload field across trigger, focus, projectile-hit, tween-completion, animation-completion and file-attachment events. The file-attachment test verifies both a matching open-canvas button and the no-button case, and checks that captured event locals survive a `wait` suspension and are available after resumption. Existing lifecycle cases exercise object replacement/deletion and room-context invalidation; parser acceptance alone is not treated as proof of runtime behavior. The language-expression runtime suite executes every implemented English comparison operator spelling alongside symbolic operators, including string/list membership, inclusive ranges, boolean composition, and natural sign, parity, zero, text/string (with and without the article), number, boolean, list, and empty-value predicates with negative type-coercion cases. It also verifies the canonical held-key conditions `is pressed` / `is not pressed` alongside `down` / `up` aliases, plus runtime rejection of incomplete arithmetic, unmatched delimiters, unknown function-shaped calls, and unquoted multi-word phrases. It also exercises mutually exclusive `else if` chains, including nested branches and a final `else`. The same suite now validates typed/defaulted function signatures, Skript `::` return declarations, object-handle types, legacy untyped functions, and negative argument-count/type, return-type, malformed-marker, and default-order cases. The core runtime suite also verifies that `send` and `broadcast` normalize to the same statement and append output to the same developer log sink. The object-reference suite exercises `x`/`y` getter aliases, texture and visibility writes, maximum-health spelling variants, entity-only properties, and stale-handle validation. The new `examples/first_game` project is syntax-checked as a multi-file project, and the core runtime suite exercises a full Number Hunt round: wrong/correct guesses, post-win input blocking, and a new-round reset that preserves the score. The first-steps and quickstart projects are included in the all-example script-validation pass; they now demonstrate a live canvas score HUD rather than using developer-log output as player-facing UI. The core runtime suite separately verifies that canvas display interpolation reflects the initial global value, a key-handler update, and a later inline update.

The Python packaging tests exercise source archive verification, Windows runtime ZIP contents, and release-reference tag pinning. They verify the expected package layout, bundled SFML license, manifest entries, checksum sidecar, exclusion of Windows system components, and correct versioned guide links. These checks validate packaging logic, not the architecture or launchability of a real Windows executable; native Windows CI covers the actual build and graphical startup smoke test.

## Syntax-check every example script

The development CI workflow runs:

    python tools/check_examples.py --cli ./build/cx-cli --examples examples

On Windows CI, the equivalent command points to ./build/Release/cx-cli.exe. The helper finds every .cx file under examples/. A directory containing a scripts/ folder is checked as one multi-file project; each remaining standalone .cx file is copied into a fresh temporary project and checked independently.

This invokes `cx-cli --check`, which parses script files and reports parser/grammar diagnostics without starting the graphical runtime or modifying the example project. It does not execute startup handlers or fully validate runtime-valued expressions. In particular, an expression that is structurally invalid but accepted by the statement grammar may still fail only when the script runs; unknown setting/key identifiers are also not yet checked through a shared preflight. This is a known v0.11.0 release gate. Runtime semantics are covered by CTest; graphical initialization is covered separately by the smoke tests. The required follow-up is a side-effect-free validation pass shared by this command and runtime startup.

## Syntax-check documentation snippets

CTest runs `tools/check_documentation_snippets.py` against every fenced `cx` or `skript` block in `docs/**/*.md` and the root README. The helper creates one temporary project per snippet and invokes `cx-cli --check`, reporting the source Markdown file and line on failure. It intentionally checks parsing only: examples may be fragments, and this test does not execute their gameplay logic, load referenced assets, or open a window.

## Graphical smoke tests

A passing CTest suite does not prove that a window opens or that rendering looks correct. CI separately launches the graphical runtime in a display-capable environment on Linux and Windows and confirms that it remains alive long enough to initialize a starter project. macOS graphical startup is not currently covered by that automated smoke step. Manual checks on physical displays are still needed for mouse behavior, scaling, fonts, resize behavior, compositors, and performance.

## Before a release

The tag-triggered release workflow runs a native build, CTest, starter-project validation, runtime dependency installation, and package creation for each of six targets. A separate documentation job creates a self-contained HTML reference from the exact tag. The publish job depends on all six runtime jobs and this versioned reference job. GitHub supplies its standard automatic source-code ZIP/TAR.GZ snapshots; the workflow uploads only six native runtime packages and the matching HTML reference.

The published v0.10.14-preview.8 release workflow completed successfully in [run 42961733306](https://github.com/Decitle/CX/actions/runs/42961733306). The v0.11.0 development branch is not ready to tag. Remaining release gates include completion of the subsystem-by-subsystem grammar audit, final public-documentation and example accuracy review, a green six-target run on the accepted final head, clean download/extraction/launch verification, and maintainer acceptance. Run #187 is the latest completed green matrix. Run #188 is validating the final status/compatibility documentation update.
