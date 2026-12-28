# CX Script / Skript syntax audit

**Comparison baseline:** CX Engine `main` commit `b00b8b6ff851462f58eea3a15ff37e0de419e40f` (v0.10.14-preview.8 source line). Implementation status below is rechecked against the active v0.11.0 development branch.  
**Reference baseline:** official Skript core documentation 2.17.2  
**Purpose:** establish the current CX language surface, identify syntax drift, and set the work required for the v0.11.0 overhaul.

This compares language design and grammar, not Minecraft server APIs. CX should reuse Skript's approachable patterns for portable concepts while using CX-specific room, sprite, entity, input, UI, audio and graphics concepts where Minecraft has no equivalent.

## 1. Verified source inventory

The published v0.10.14 searchable reference contains **128 catalogue entries** across the categories below. The active v0.11.0 parser now defines **17 event kinds**, **58 statement kinds**, and **96 named regular-expression patterns**; these counts describe the implementation, not the number of user-facing aliases. The release reference remains pinned until the overhaul is accepted. Some catalogue entries intentionally group several forms under one heading; the counts are not a count of individual tokens or aliases.

| Catalogue category | Entries | Audit scope |
|---|---:|---|
| Events | 17 | Event header patterns and event-context data |
| Variables | 7 | Lifetimes, lists and discovered asset namespaces |
| Expressions | 11 | Literals, arithmetic, interpolation, numeric helpers and random values |
| Statements | 1 | Named random-stream seeding statement |
| Conditions | 11 | Presence, input, geometry, metadata and comparisons |
| Effects | 15 | Assignment, mutation, output, control and room/tile actions |
| Functions | 2 | Function declaration and return |
| Loops | 7 | Counted/list/while iteration, wait and loop control |
| World/entity | 23 | Rooms, sprites/entities, properties, movement, animation and spatial systems |
| Project | 6 | Project layout, config, assets and persistence |
| UI | 7 | Canvases, elements, layout and open/close |
| Graphics | 7 | Lighting, beams, projection and visual layers |
| Audio | 5 | Asset IDs, generated waves and playback controls |
| Settings | 10 | Window, simulation, console, display, lighting and UI configuration |
| Debug | 4 | CLI checking, reload, diagnostics and optional legacy optional legacy Room Studio tooling |
| **Total** | **128** | |

The current parser's `EventType` enumeration includes `Load`, `Tick`, `Periodic`, `KeyPress`, `KeyRelease`, `MousePress`, `MouseRelease`, `MouseMove`, `ButtonClick`, `FileAttach`, `ProjectileHit`, `TriggerEnter`, `TriggerExit`, `FocusEnter`, `FocusExit`, `TweenComplete`, and `AnimationComplete`.

The 58 `StatementType` values cover variable assignment/deletion/mutation, random seeding, room lifecycle and entrances, tile/overlay edits, light/beam operations, sprite/entity creation and properties, movement/path/animation operations, timed motion, interaction/collision metadata, loops, waits, function returns, canvas operations, audio generation/playback and stop. The parser enum is the implementation inventory; the searchable reference is the author-facing overview.

## 2. Current language catalogue

### Events — 17

- `on load:`
- `on tick:` / `every tick:`
- `every <duration>:`
- `on press key "KEY":` / `on key press "KEY":` and matching `on release key "KEY":` / `on key release "KEY":` forms
- `on press mouse button "LEFT":` / `on release mouse button "LEFT":`
- `on mouse move:`
- `on click button "id":`
- `on file drop:` (aliases: `on file dropped:`, `on file attach:`, `on file attached:`)
- Named target-impact callback event
- `on tween complete for entity "name":`
- `on animation complete "clip" for entity "name":`
- `on entity "actor" enter trigger "area":`
- `on entity "actor" exit trigger "area":`
- `on entity "actor" focus enter entity "target":`
- `on entity "actor" focus exit entity "target":`

**Audit result:** lifecycle and periodic events are already close to Skript. Key and mouse press/release events have matching word orders and aliases; mouse movement exposes captured coordinates and deltas, while held-button state is independently queryable. Window-focus and room-lifecycle events remain future design work. The complete set of existing payload locals is catalogued in [event-context.md](event-context.md) and now has direct runtime field assertions across each payload-bearing event family. The parser rejects missing and whitespace-only required selectors. Some newer event headers name both entities explicitly; this is intentionally retained for trigger pairs because the runtime checks authored pairs rather than scanning every actor/trigger combination each tick. Broader header vocabulary and body-level filtering still need design without introducing unbounded dispatch work.

### Variables — 7

- `{name}` — persistent global
- `{_name}` — event/function-local
- `{^name}` — process-only temporary (CX extension)
- `{$texture_id}` — read-only discovered texture reference
- `{@audio_id}` — read-only discovered audio reference
- `{list::*}` — list wildcard / namespace
- `engine::setting` — reserved setting namespace without braces

**Audit result:** this is one of the strongest parts of CX's Skript lineage. Global/local/list forms are recognizable. The process-only `^` namespace and asset namespaces are legitimate CX extensions, but their lifetime, mutability and interpolation behavior need to stay consistent. `engine::setting` is deliberately special. Its names are stable machine-readable identifiers shared with `config.json`; scripts use the reserved `engine::` prefix, while config keys may include or omit that prefix. Underscores are intentional in this namespace, and no separate word-spaced aliases are planned, so script and config names remain one-to-one.

### Expressions — 11 groups

- Primitive numbers, booleans, `none` and quoted text
- Arithmetic operators and parentheses
- Variable interpolation inside text (including `%{name}%` in supported paths)
- `sin(x)`, `cos(x)`, `tan(x)`
- `sine(hz, seconds[, phase])`
- `noise2d(x, y[, seed])`
- `fbm2d(x, y[, seed[, octaves]])`
- `random_float("stream")`, `random_int("stream", minimum, maximum)` and `random_choice("stream", option1, option2, ...)`
- Natural single-value forms: `a random integer between 1 and 10` and `a random number from 0 to 1`
- Random selection from list variables: `a random element/item out of {items::*}`
- Optional `using random stream "name"` clause for natural forms
- The runtime-local `"default"` stream is initialized automatically; other named streams must be seeded explicitly
- Natural numeric helpers include `the sine of ...`, `the square root of ...`, `the average of ...`, and `clamp value between minimum and maximum`

<badge color="success">P0 expression-validation gate implemented</badge>

Count-prefix/plural random forms are implemented and validated on the development branch for list assignments, for example `set {rolls::*} to 5 random integers between 5 and 96` and `set {fractions::*} to 3 random numbers from 0 to 1`. A count expression may be a number, variable or arithmetic expression and must evaluate to a whole number from 0 through 4096. Zero clears the target list without drawing. Each generated value reuses the single-value evaluator, preserving integer/number types, inclusive integer bounds, the half-open floating-point range and named-stream behavior. The original six-target milestone validation is [run #157](https://github.com/Decitle/CX/actions/runs/51853620098). The same language/runtime suite is included in the all-green branch matrices [run #170](https://github.com/Decitle/CX/actions/runs/51894688236) and [run #186](https://github.com/Decitle/CX/actions/runs/51902530218); run #186 also validates the documentation-snippet parser and expression-driven path/input movement syntax.

The runtime evaluator remains the final authority for runtime values and types. It rejects malformed arithmetic, unbalanced delimiters, unknown function-shaped calls, and unquoted multi-word phrases; single-token bare words remain accepted for compatibility, while multi-word text must be quoted.

**Check-only validation is now shared with project loading.** After `ScriptParser::parseDirectory` has combined all project files and function declarations, it calls `validateScriptProgramExpressions`. The same path is used by `cx-cli --check` and normal project loading. The pass traverses bootstrap statements, every event handler, function default expressions and function bodies, and nested statement/`else` bodies. It checks expression syntax without invoking the runtime evaluator or executing any handler.

The static pass validates delimiter/quote balance, variable and text-interpolation syntax, arithmetic operands, natural math and random forms, built-in/custom function names and arities, comparison/logical/predicate conditions, held-key and held-mouse identifiers, and structured operands used by coordinate pairs, RGB triples, path points, animation sheets, wave layers and screen-effect durations. The implementation and regression coverage are documented in [static expression validation](features/static-expression-validation.md). The complete source/test change passed all six native targets in [run #225](https://github.com/Decitle/CX/actions/runs/52227062492).

This is a syntax preflight, not a complete semantic compiler. It does not evaluate variable values, prove runtime types or numeric domains, check that entities/assets/rooms exist, or require named random streams to be seeded. It does not run `on load`, invoke events/functions, consume random streams, mutate project state or write save/config files. Runtime semantics remain covered by the separate CTest and graphical/package tests. The broader subsystem-by-subsystem grammar and compatibility audit remains open.

The branch already implements natural aliases for common scalar operations (absolute value, square root, floor/ceiling, trigonometry, rounding, averages, min/max and collection aggregates). Natural clamp syntax now accepts `clamp value between minimum and maximum` and reuses the existing range validation. Procedural `noise2d`/`fbm2d` and interpolation `lerp` remain function-call forms for now; they have more technical parameter structures and are not everyday beginner operations. Parentheses remain appropriate for coordinate/vector tuples, grouping and advanced function calls.

### Conditions — 11 groups

- `if condition:` / `else if condition:` / `else:` chains
- `value is set` / `value is not set`
- Held-key state: key "W" is pressed / is not pressed (compatibility aliases: is down, is not down, is up, is not up)
- Held-mouse-button state: `mouse button "LEFT" is down` / `is not down` (also `is held`)
- `mouse cursor is over button "id"`
- Entity AABB overlap query
- Entity distance/proximity query in pixels
- Interaction-focus query
- Entity kind/team query
- Entity tag query
- Comparisons and boolean operators

**Audit result:** symbolic comparisons and the English alias families are implemented and have a runtime regression matrix covering inclusive bounds, equality/inequality, string containment, list membership, and boolean composition. Type/value predicates have positive and negative runtime cases, including article/no-article string forms and type-coercion checks. Held-key and held-mouse conditions are available for polling input from the game tick. Key names are now validated against the graphical host whitelist by both event parsing and held-key condition parsing; unknown names such as Spcae or Banana are rejected. The engine:: namespace is validated against the 22 settings implemented by Runtime::applySetting. Skript-style `else if` chains are parsed as nested conditional branches and tested for first-match, fall-through, final-else, and nested behavior. Their original all-target validation is run #157; the full language test suite was also covered by later six-target green runs #170 and #186. Presence checks, held-key state and existing geometry/focus queries remain distinct condition families.

### Effects — 15 groups

The output effect's canonical spelling is `log`; `broadcast` and `send` remain compatibility aliases. All three normalize to the same runtime developer-log statement, not a player messaging API.

- Set an entity's interaction eligibility or interaction range
- `set {variable} to value`
- `add value to {variable}`
- `subtract value from {variable}`
- `toggle {boolean}`
- `delete {variable}` / `clear {list::*}`
- Rich-text color/gradient formatting
- `log text` (canonical; `broadcast text` and `send text` are compatibility aliases)
- `stop`
- Open/close canvas
- Load/unload/reload room
- Enter room at an entrance
- Place/clear tile
- Place/clear overlay tile
- Immediate screen opacity, timed fades and screen shake

**Audit result:** variable mutation and basic control effects are reasonably Skript-like. The typed object-property grammar now covers entity health as well as common visual/geometry properties, using forms such as `set health of entity "id" to 5`; the older `set entity "id" health to 5` form remains as a compatibility alias. Entity kind and team now use the shared property grammar; tags and advanced collision settings still use command-specific forms. `log` is the canonical spelling for developer output. `broadcast` and `send` remain exact compatibility aliases: all three append evaluated text to the runtime developer log and none accepts a recipient. This is documented and runtime-tested so users do not mistake the old aliases for player-directed chat. A future player-facing message effect should use explicit recipient/audience syntax. Retain good `play sound {@impact}`-style forms.

### Functions and loops

- `function name(parameters):`
- `return value`
- Counted loops, list loops, `while`, `wait`/`halt`, loop exit, loop continue, and loop-number/counter/iteration/value/index context values

**Audit result:** block structure, loop locals, nested list scopes, loop context values, return, typed function signatures, trailing default arguments, call-time parameter/return validation, and the synchronous/no-wait rule are implemented. Runtime tests cover defaults that use earlier parameters, nested calls in defaults, comparison operators inside defaults, sprite/entity/object types, Skript `::` return syntax, legacy untyped compatibility, and invalid argument count/type, default ordering, return type, and malformed return-marker cases. Functions remain project-wide; file-local declarations, first-class list parameters, and suspending functions are deferred until module and scheduler contracts are designed.

### World, UI, graphics, audio, settings and debug

The reference adds 23 world/entity entries, 6 project-structure entries, 7 UI entries, 7 graphics entries, 5 audio entries, 10 settings entries and 4 debug entries. They include named rooms/entrances, sprite and entity operations, properties, collision metadata, movement, paths, animation, timed motion, canvas elements and layout, lights/beams/layers, wave creation/export, sound playback, engine configuration, diagnostics and an optional legacy room editor.

**Audit result:** the API breadth is real, but the wording is uneven. Some operations still expose implementation labels, but canvas font size, anchors, audio sample rate, tween easing and textured-beam properties now accept natural word-spaced forms while preserving the underscored compatibility spellings. Engine setting identifiers such as `engine::ui_reference_width` intentionally remain machine-readable keys shared with `config.json`; they are not command prose. Coordinate tuples such as `(x, y)` are appropriate and should remain. The system-wide task is to unify the surrounding command grammar, not to remove useful technical parameters.

## 3. Main syntax gaps, ranked

| Priority | Gap | Required direction |
|---|---|---|
| [x] P0 validation gate | Count-prefix random list assignment | The implementation and typed output/range/zero-count tests first passed six-target validation in [run #157](https://github.com/Decitle/CX/actions/runs/51853620098); the same suite is included in later complete matrices [run #170](https://github.com/Decitle/CX/actions/runs/51894688236) and [run #186](https://github.com/Decitle/CX/actions/runs/51902530218). |
| [x] | Advanced math helpers retain function-call forms | Common scalar operations have natural-English forms. Parameter-heavy procedural helpers such as `noise2d`, `fbm2d`, and `lerp` intentionally remain function calls; this is a deliberate language-design boundary, not an unfinished alias gap. |
| [x] | Supported object property grammar needs validation | The shared `set <property> of <object> to <value>` grammar, possessive setter alias, live-instance checks, type restrictions, scalar getter aliases, texture/visibility properties, and maximum-health spellings are documented and covered by the object-reference runtime suite. Specialized collision, animation, path and interaction settings intentionally remain subsystem-specific commands. |
| [x] | Typed object references currently cover sprites/entities | This is the deliberate v0.11.0 boundary. Sprites and entities are mutable live instances whose handles need replacement-safe identity; rooms are named resources managed by explicit load/enter/reload operations, while entrances remain ordinary coordinate values. No current operation requires a first-class room handle, so this is not an unfinished object-reference family. Revisit only if a concrete script use case needs identity-bound room values. |
| [x] | Skript-style `else if` chains were missing | The parser represents each `else if` as a nested conditional branch, preserving the existing runtime's mutually exclusive branch-selection semantics. Runtime tests cover first-match, intermediate match, final else, and nested chains; their original six-platform validation is run #157, and the complete language suite was revalidated in runs #170 and #186. |
| [x] P1 | Event headers are inconsistent and sometimes over-specific | Key press/release and mouse press/release/move now use consistent edge/pointer vocabulary with normalized button names and captured coordinates; continue reviewing window-focus and room-lifecycle events and any filtering syntax. Preserve the current named trigger-pair boundary so a future wildcard form cannot reintroduce unbounded actor-by-trigger scanning. |
| [x] | Function signatures lacked types/defaults/return validation | Typed parameters, optional trailing defaults, call-time type checks, declared return types, Skript `:: type` syntax, and compatibility with legacy untyped functions are implemented and have positive/negative runtime tests. File-local functions, list-valued parameters, and async/suspending functions remain deliberate module/runtime design decisions. |
| [x] | English comparison aliases are incomplete | The evaluator's complete English comparison family is documented and covered by a runtime test matrix alongside the symbolic operators. |
| [x] | UI/graphics/audio phrases expose underscore-style implementation terms | Natural `font size`, spaced anchors, `sample rate`, `ease in out`, and spaced beam properties now normalize to existing internal keys; underscored spellings remain aliases. The new CTest corpus checks both. |
| [x] | Event payload and object naming are inconsistent | The event-local contract is published in `event-context.md`; key, mouse, trigger, focus, projectile, tween, animation and file-attachment values have runtime assertions, including suspended payloads; the shared typed object/property grammar is documented and tested. |
| [x] P0 | Side-effect-free value/condition expression validation | Implemented through `validateScriptProgramExpressions`, shared by `ScriptParser::parseDirectory`, runtime project loading and `cx-cli --check`. It traverses bootstrap, events, function defaults/bodies and nested blocks without executing code or consuming random streams; the all-six-target validation is [run #225](https://github.com/Decitle/CX/actions/runs/52227062492). Runtime-value/type semantics and the wider grammar audit remain separate work. |
| P2 | Audio-track/bus controls are absent | Treat named tracks, mixer buses and volume automation as future engine capabilities; design their script surface in the same English-first style. |
| P2 | Weighted random selection is absent | Consider after the natural equal-weight/random-expression syntax is established. |
| P2 | Named cancellable tasks and module/import semantics are incomplete | Keep on roadmap; expose through readable constructs if/when implemented. |

## 4. Skript comparison baseline

The review uses official Skript core documentation 2.17.2. Its expression reference explicitly documents the random-number pattern `[a|%integer%] random (integer|number)[s] (from|between) %number% (to|and) %number%`, with examples using `a random integer between 1 and 10`. It also supports multiple random values in a list assignment. The effects reference uses `(wait|halt) [for] %time span%`; the event reference uses `on load:`/`on unload:` patterns and a broad event catalogue. CX should adopt those portable grammar patterns where the domain matches, not Minecraft-only objects or server behavior.

Official references:

- [Expressions (Skript 2.17.2)](https://docs.skriptlang.org/expressions.html)
- [Effects (Skript 2.17.2)](https://docs.skriptlang.org/effects.html)
- [Events (Skript 2.17.2)](https://docs.skriptlang.org/events.html)
- [Conditions (Skript 2.17.2)](https://docs.skriptlang.org/conditions.html)

## 5. Implementation sequence for v0.11.0

1. Freeze this inventory as the source audit; resolve every item into canonical syntax, aliases, implementation status and tests.
2. Design grammar/AST support for English expressions and property access. Avoid implementing the entire overhaul as one-off regex additions.
3. Validate the implemented count-prefix/plural random list assignment, including count/range rejection, bounded work, integer/number typing, zero-count semantics and deterministic-stream behavior. Retain the existing function-call API.
4. [x] Audit natural math helpers and worded comparisons; the comparison alias matrix now covers all implemented operator spellings and the syntax guide records their semantics. Continue adding edge-case tests as other condition families evolve.
5. [x] Audit the supported typed object-property surface: the shared getter/setter and possessive grammars, type restrictions, and live-instance safety have direct runtime coverage. Keep collision channels, animation, paths, interaction policy and other specialized settings as explicit subsystem commands rather than forcing them into the generic property grammar.
6. [x] Add symmetric mouse press/release and pointer-move events with screen-pixel payloads; the runtime validates button aliases, keeps held-button state separate from edge notifications, and clears held state on focus loss. Continue auditing window-focus and room-lifecycle semantics; generalized trigger/collision forms must preserve bounded dispatch work and room/object lifetime guarantees.
7. Continue auditing UI/graphics/audio/settings wording. This increment normalizes canvas font size and anchors, audio sample rate, tween easing, textured-beam property names, numeric expressions for path-follow/input movement speeds and procedural wave-layer parameters, and a canonical `log` output effect with `broadcast`/`send` compatibility aliases. Remaining settings and subsystem commands still need a complete pass.
8. CI runs every standalone `.cx` example and each multi-file example project through `cx-cli --check`. The positive/negative CTest corpus covers natural and compatibility subsystem forms, parser normalization, invalid values, ambiguous anchors, missing selectors, and mouse aliases. A separate CTest parses fenced `cx`/`skript` examples in public Markdown. Continue expanding direct parser/runtime coverage to remaining advertised syntax families and error boundaries.
9. Update the searchable reference, syntax guide, beginner guide, examples, generated release reference and complete-first-project tutorial together.
10. Pass the native six-target CI matrix and all packaging checks before tagging `v0.11.0`.

The v0.11.0 tag is blocked until the whole language surface has been audited and the acceptance criteria in [language-design.md](language-design.md) pass. No preview/stable release should imply that one random-expression patch alone completes this overhaul.
