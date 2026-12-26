# CX Script syntax guide — v0.11.0 development branch

> This guide describes the syntax currently implemented on the `v0.11.0-language-overhaul` development branch. It is a pre-release guide: these additions are **not** part of the published v0.10.14 release yet. The searchable [`reference.html`](reference.html) and its versioned release snapshot remain intentionally pinned to v0.10.14 until v0.11.0 is accepted and published.
>
> Examples in this guide are intended to match the branch parser/runtime and its tests. The [language design charter](language-design.md) describes the target direction, while the [source-backed syntax audit](SKRIPT_SYNTAX_AUDIT.md) identifies remaining gaps. Feature headings retain their historical introduction versions; they do not imply that the entire guide describes that release.

CX is designed to read like plain English. Indentation is forgiving: CX auto-detects conventional four-space or two-space style per file, treats a tab as one level in the detected style, and normalizes both styles to the same internal block levels. In a two-space file, four spaces count as two levels. Align sibling statements; if an indentation level is ambiguous, the parser points it out. When a line is malformed, the runtime diagnostic output reports its file and line; the graphical runtime also retains reload diagnostics in the Ctrl+Tab drawer, shows the source and a caret, explains the problem, and suggests a correction.

## Events

```skript
on load:
    log "The game started."

on tick:
    add 1 to {^ticks}

on press key "SPACE":
    log "Space was pressed."

on release key "SPACE":
    log "Space was released."

on click button "resume_btn":
    broadcast "The resume button was clicked."

on entity "player" enter trigger "door_area":
    set {near_door} to true

on entity "player" exit trigger "door_area":
    set {near_door} to false

on tween complete for entity "boulder":
    set {last_boulder_x} to {_tween_x}
```

An event header ends with `:`. Its commands are indented under it. Entity, trigger, animation-clip, and canvas-button selectors are quoted and must contain a non-whitespace name. The `on press key` and `on key press` forms also accept an unquoted single-token key name; multi-word key names use the `on key "..." pressed` or `when key "..." is pressed` forms. Key releases have matching `on release key` and `on key release` word orders, plus `on key "..." released` and `when key "..." is released` forms. Quotes must be balanced. Surrounding whitespace in quoted selectors is trimmed and matching is case-insensitive. Key aliases are normalized: `RETURN` maps to `ENTER`, and `ESC` maps to `ESCAPE`. Mouse-button selectors accept quoted or unquoted single-token names and normalize common aliases to the five canonical buttons. `on tick:` uses the fixed logic rate, so avoid file I/O, expensive searches, and unbounded loops there. Use `{^...}` for high-frequency counters that do not need persistence, so they do not trigger unnecessary variable-file writes. Named trigger handlers run once when an actor starts overlapping a trigger area and once when that contact ends. Tween completion handlers run once when a deterministic entity movement finishes. Event-specific local values are catalogued in the [event context reference](event-context.md).

### Currently accepted event headers

| Event | Canonical form | Accepted compatibility aliases |
|---|---|---|
| Startup | `on load:` | `on start:`, `on startup:`, `on project start:`, `on project load:`, `on initialize:` |
| Fixed logic tick | `on tick:` | `every tick:`, `on every tick:`, `each tick:`, `on each tick:` |
| Periodic | `every 1 second:` | Optional `on` prefix; positive numeric intervals in milliseconds, seconds, ticks, minutes, or hours (including documented abbreviations). The converted interval may not exceed seven days; tick intervals use the active `engine::tick_rate` setting. |
| Desktop file drop | `on file drop:` | `on file dropped:`, `on file attach:`, `on file attached:` |
| Key press | `on press key "SPACE":` | `on key press "SPACE":`, `on key "SPACE" pressed:`, `when key "SPACE" is pressed:`, `on press escape:`, `on press key escape:`, `when escape is pressed:` |
| Key release | `on release key "SPACE":` | `on key release "SPACE":`, `on key "SPACE" released:`, `when key "SPACE" is released:`, `on release escape:`, `when escape is released:` |
| Mouse press | `on press mouse button "LEFT":` | `on mouse button "LEFT" pressed:`, `when mouse button "LEFT" is pressed:` |
| Mouse release | `on release mouse button "LEFT":` | `on mouse button "LEFT" released:`, `when mouse button "LEFT" is released:` |
| Mouse movement | `on mouse move:` | `on mouse moved:` |
| Canvas button click | `on click button "resume_btn":` | `on button click "resume_btn":`, `on button "resume_btn" click:`, `on button "resume_btn" clicked:`, `when button "resume_btn" is clicked:` |
| Projectile hit | `on projectile hit entity "warden":` | — |
| Trigger enter/exit | `on entity "player" enter trigger "door":` / `on entity "player" exit trigger "door":` | — |
| Focus enter/exit | `on entity "player" focus enter entity "chest":` / `on entity "player" focus exit entity "chest":` | — |
| Tween completion | `on tween complete for entity "boulder":` | — |
| Animation completion | `on animation complete "wake" for entity "player":` | — |

Entity, clip, key, and button selectors are matched case-insensitively after trimming surrounding whitespace. A quoted selector containing only whitespace is invalid. Key and mouse press/release handlers run only for actual input edges delivered to the game window; focus loss clears held input state without synthesizing release callbacks. `key "W" is pressed` / `key "W" is not pressed` are the preferred held-key conditions; `is down`, `is not down`, `is up`, and `is not up` remain equivalent compatibility aliases. The word `pressed` here means the key is currently held, not just that a one-frame press event occurred. `on press key "W":` remains the separate edge event. Mouse conditions remain `mouse button "LEFT" is down` / `is not down` (also `is held`). This table records what the v0.11.0 development parser accepts today; it is not a claim that the event vocabulary has reached its final Skript-first design. Window-focus, room-lifecycle and wildcard collision events remain future design work.

## Global and event-local variables

```skript
set {player_name} to "Player One"
set {score} to 0

on press key "SPACE":
    add 1 to {score}
    set {_score_after_press} to {score}
    broadcast "{player_name} has {_score_after_press} points."
```

`{score}` persists across event calls and is written to `variables.csv` plus a compressed `variables.cxv` cache. `variables.meta` records the last complete save generation and fingerprints for those exact file bytes. `variables.csv` is authoritative if it exists, so deleting a row while the engine is closed deletes that variable on next launch. If the CSV is missing, a manifest-backed project only reconstructs it from cache bytes that match the last committed generation; older projects without a manifest retain legacy recovery and are upgraded when they next save or reconstruct the CSV. The cache uses zlib when available and a built-in portable fallback otherwise; the fallback cache can be read by either build. A zlib-compressed cache needs zlib to recover if the CSV is missing. Before replacing existing regular save files, the engine keeps one-generation `variables.csv.bak` and `variables.cxv.bak` copies for manual recovery; it does not automatically load those backups. Malformed CSV rows generate line-specific warnings, valid rows remain available, and a warning-only load does not immediately overwrite the source file. `{_score_after_press}` belongs to one event firing and is discarded at the end. `{^session_value}` is shared across event calls during the current process but never saved to disk; it starts empty on the next launch. Each event firing gets a fresh local map. Names are case-insensitive; curly braces are used for user-variable references. Variables with the `engine::` prefix are built-in settings and are assigned without braces. Their underscored names are stable configuration identifiers shared with `config.json`, not ordinary command phrases; keep them exactly as documented in [engine-settings.md](engine-settings.md).

Quoted names in commands such as `create entity "player"` are stable engine object IDs, not ordinary variable values. Use an ID consistently when a command acts on that object. Use `{player_health}` for a variable holding data, `{$hero}` for a read-only texture asset reference, and `{@impact}` for a read-only audio asset reference. This deliberately keeps object identity distinct from values without requiring a new syntax migration.

## Values and changing them

```skript
set {lives} to 3
set {game_started} to true
set {player_name} to "Player One"
set {missing_value} to none
add 1 to {lives}
give 2 to {lives}
subtract 2 from {lives}
reset {player_name}
toggle {game_started}
```

Basic values are numbers, booleans, `none`, quoted text, and variable references. Values inside quoted strings are interpolated. Multi-word literal text must be placed in double quotes; an unknown unquoted phrase is not treated as a valid string. Single-token unquoted words remain accepted temporarily for compatibility. The runtime reports incomplete arithmetic, unmatched grouping/variable delimiters, and unknown function calls rather than silently storing those expressions as text. `cx-cli --check` currently checks parser grammar only and does not evaluate all runtime expression values, so it may not report these errors until the script is executed; this remains a v0.11.0 validation gap. Initialize number variables before using arithmetic for clear behavior. `give amount to {variable}` is an alias for `add amount to {variable}`; `reset {variable}` clears one variable or an entire list namespace, like `delete`/`clear`.

### Output to the developer log

Use `log message` when writing a developer-facing message:

```skript
on load:
    log "The project is ready."

on press key "SPACE":
    log "Score: {score}"
```

`broadcast message` and `send message` remain accepted compatibility aliases and behave exactly like `log message`: all three evaluate the supplied value and append the resulting text to the runtime's developer log. Neither alias means player chat, a canvas message, or delivery to a selected entity; there is no recipient/audience argument. Use the in-game developer terminal or host log to inspect these messages. A future player-facing messaging effect would need an explicit audience/target contract rather than silently changing the old aliases.

### Object references and property getters

```skript
on load:
    set {_hero} to sprite "hero"
    set {hero_x} to x-coordinate of {_hero}
    set {hero_width} to width of {_hero}
    set {hero_height} to height of sprite {_hero}
    set {hero_texture} to texture of sprite "hero"
    set sprite "hero"'s x-coordinate to 15
    set entity "guard"'s health to 25
    set texture of sprite {_hero} to {$hero_alt}
    set visible of sprite {_hero} to false
    set maximum health of entity "guard" to 30
```

Sprite/entity references stored in event/function locals or temporary variables identify a particular live object instance. A quoted object ID or a local/temporary handle can be used as the object operand; the optional kind word is `sprite`, `entity`, or `object`. Property getters and setters use the shared `<property> of <object>` shape, and setters also accept the possessive form `set <object>'s <property> to <value>`.

The supported scalar getters are `x`/`x-coordinate`, `y`/`y-coordinate`, `width`, `height`, `texture`, `rotation`, `speed`, and `visible`/`visibility`. The concise `x` and `y` spellings are getter aliases; coordinate setters use `x-coordinate` and `y-coordinate`. Texture can be read or assigned with a discovered texture reference such as `{$hero_alt}`. `visible` and `visibility` are interchangeable for both reads and writes.

Entity references also expose `health`, `max health`, `maximum health`, `kind`, and `team`; health/classification properties are not available on sprites. Maximum health accepts `max health`, `max-health`, `max_health`, `maximum health`, `maximum-health`, and `maximum_health` in both getters and setters. Use `set kind of entity "guard" to "boss"` and `set team of entity "guard" to "hostile"`; the earlier `set entity "guard" kind/team to ...` commands remain accepted. Compound `position` and `size` values remain coordinate pairs in setters; read their components through the scalar coordinate/dimension getters.

The runtime validates object kind and live instance identity. A stale handle cannot silently target a new object that happens to reuse the same name, and object handles cannot be stored in persistent global variables.

## Conditions

```skript
if {score} >= 5:
    broadcast "Milestone reached!"
else:
    broadcast "Keep going!"
```

CX accepts symbolic and English comparison wording. The word forms are aliases for the same operators; choose the one that makes a particular condition easiest to read.

| Meaning | Accepted wording |
|---|---|
| Greater than | `>`, `greater than`, `is greater than`, `higher than`, `is higher than`, `bigger than`, `is bigger than`, `larger than`, `is larger than`, `more than`, `is more than`, and the corresponding `are greater/higher/bigger/larger/more than` forms |
| Less than | `<`, `less than`, `is less than`, `lower than`, `is lower than`, `smaller than`, `is smaller than`, and the corresponding `are less/lower/smaller than` forms |
| Greater than or equal | `>=`, `greater than or equal to`, `is greater than or equal to`, `at least`, `is at least` |
| Less than or equal | `<=`, `less than or equal to`, `is less than or equal to`, `at most`, `is at most` |
| Equal / not equal | `==`, `is`, `equals`, `equal to`, `is equal to`; `!=`, `is not`, `does not equal`, `is not equal to` |
| Greater / less shorthand | `above`, `is above`, `below`, `is below` |

Numeric range checks use inclusive endpoints: `{score} is between 5 and 10` includes both 5 and 10. Add `not` after `is` to negate the range check.

For text values, `in` and `is in` test whether the left text occurs inside the right text; `contains` tests the reverse. Text matching is case-insensitive. For list variables, `value is in {items::*}` tests list membership, while `{items::*} contains value` searches the list. Use `is not in` or `does not contain` for the inverse.

Presence checks use `value is set` and `value is not set`. Value predicates include `is even`, `is odd`, `is positive`, `is negative`, `is zero`, `is a number`/`is number`, `is text`/`is a text`/`is string`/`is a string`, `is a boolean`/`is boolean`, `is a list`/`is list`, and `is empty`. Put `not` after `is` to negate a predicate. During `on press mouse button`, `on release mouse button`, `on mouse move`, and `on file drop` handlers, `mouse cursor is over button "button_id"` checks whether the event's window-pixel pointer position falls inside that currently open canvas button's resolved viewport rectangle. It is unavailable in unrelated events because they do not carry pointer coordinates.

Conditions can be combined with `and`, `or`, and `not`; parentheses make grouping explicit. A conditional chain can use `else if` for additional mutually exclusive branches before a final `else`:

```skript
if {lives} is at least 3:
    set {rank} to "steady"
else if {lives} is at least 1:
    set {rank} to "last chance"
else:
    set {rank} to "game over"
```

Examples:

```skript
if {lives} is greater than 0 and {score} is at least 100:
    broadcast "Bonus life earned!"

if "chest" is in "Ancient Chest" and {inventory::*} contains "key":
    broadcast "The chest is ready to open."
```


## Loops, wait, and scheduled events

```skript
on press key "SPACE":
    set {_num} to 5
    loop 5 times:
        send "%{_num}%"
        add 1 to {_num}
        wait 1 second
    send "Countdown over!"
```

`loop 5 times:` runs its body five times. `loop {_count} times:` accepts a variable containing a non-negative whole number. Inside a counted, list, or while loop, `loop-number`, `loop-counter`, and `loop-iteration` refer to the current one-based iteration count. The aliases also accept a space instead of a hyphen and an optional leading `the` (for example, `the loop counter`). In a counted loop, `loop-value` also refers to the iteration number; in a list loop it refers to the current list value, while `loop-index` preserves that entry's key. The counter aliases work as expressions and inside Skript-style interpolation such as `"%loop-counter%"` or `"%the loop iteration%"`.

`while condition:` re-checks its condition after each iteration. Use `exit loop` (also `stop loop`) to leave the nearest active loop, or `continue loop` (also `continue`) to skip the remainder of that iteration and move to the next one. Every active loop must have a reachable exit condition unless it intentionally runs over time with a wait.

`wait 1 second` (also `wait 250 milliseconds`, `wait 2 ticks`, or `halt for 1 minute`) yields the current script execution to the scheduler. The engine continues drawing and processing other events, then resumes the suspended statements later. Pending waits are in RAM only and are canceled by `/reload` or process exit; they are not durable timers. One-line terminal commands cannot suspend because their temporary execution tree would not remain valid.

Since v0.9.6, a suspended wait is also tied to the active room context at the moment the `wait` statement is reached. A successful room entry (including entering a different entrance in the same room), active-room reload, or active-room unload cancels continuations suspended in the previous context. If two waits become due on one tick and the first changes rooms, later ready continuations from the old room are skipped. A handler may change rooms and continue normally; if it reaches a new `wait` after that statement, the new suspension belongs to the new room. Failed `/reload` attempts preserve waits in the running program. A successful `/reload` replaces old-program waits but keeps waits created by the new program's successful startup. Cancellation is silent and has no script command or named task handle yet.

Use `every 1 second:` for periodic work, or `on tick:` for lightweight code that belongs to every fixed logic update:

```skript
every 1 second:
    add 1 to {seconds_elapsed}

on tick:
    add 1 to {logic_steps}
```

Periodic events are checked by the scheduler at logic-tick resolution and do not burst-run for every missed interval after a stall. Use `on tick:` only when the work needs that frequency. Large work loops should be reduced, split across frames, or deliberately yield with `wait`.

## List variables and iteration

List variables reuse the normal variable syntax. Entries can have integer indexes or named keys; list wildcard references end in `::*`.

```skript
on load:
    set {_items::*} to "potion", "key", "map"
    set {_items::favorite} to "compass"
    add "torch" to {_items::*}
    give "coin" to {_items::*}

    loop {_items::*}:
        log "%loop-index%: %loop-value%"

    remove "key" from {_items::*}
    remove every "potion" from {_items::*}
    delete {_items::favorite}
    clear {_items::*}
    reset {_items::*}
```

`loop-value` returns the value and `loop-index` returns the original entry key (such as `1` or `favorite`). List loops iterate over a snapshot, so adding/removing entries inside a loop does not alter the current iteration. `set {copy::*} to {source::*}` copies all entries and keeps their keys. `set {_items::*} to "a", "b"` creates sequential numeric entries. `clear {items::*}`, `delete {items::*}`, or `reset {items::*}` removes every entry; `delete {items::key}` removes one entry. `add value to {items::*}` and `give value to {items::*}` append at the next numeric index. `remove value from {items::*}` removes the first matching value; `remove all value from {items::*}` and `remove every value from {items::*}` remove all matches. List entries use the same variable persistence format as other global variables.

## Reusable functions and expressions

Functions can be untyped for compatibility, or declare the types of their parameters and return value. Parameters are local to the function and are read with the event-local spelling `{_name}`.

```skript
function clamp(value: number, minimum: number = 0, maximum: number = 1) returns number:
    if {_value} < {_minimum}:
        return {_minimum}
    if {_value} > {_maximum}:
        return {_maximum}
    return {_value}

on load:
    set {volume} to clamp(1.4)
    set {double_score} to (clamp({score}) + 3) * 2
```

A parameter declaration is `name: type`. A trailing `= expression` makes it optional. Required parameters must come before optional parameters. Defaults are evaluated at call time, from left to right, and can use earlier parameters:

```skript
function add_bonus(score: number, bonus: number = {_score} * 2) returns number:
    return {_score} + {_bonus}
```

Boolean defaults can also use comparison expressions. The comparison is evaluated as a boolean value at call time:

```skript
function is_five(value: number, matches: boolean = {_value} == 5) returns boolean:
    return {_matches}
```

The canonical return declaration is `returns type`. Skript's traditional `:: type` spelling is accepted as an equivalent form:

```skript
function cube(value: integer) :: number:
    return {_value} * {_value} * {_value}
```

Supported function types are:

| Type | Meaning |
|---|---|
| `any` | Any CX value. `value` is an alias. |
| `number` | Numeric value. `integer`, `int`, `real`, `float`, and `double` are aliases; CX currently uses one numeric runtime type. |
| `text` | Text value. `string` is an alias. |
| `boolean` | Boolean value. `bool` is an alias. |
| `object` | Any live sprite or entity reference. |
| `sprite` / `entity` | A live reference of the specified object kind. |
| `none` | No return value. `void` is an alias. |

Parameter and return types are checked when the function is called. A mismatch identifies the function, parameter or return contract, expected type, and actual type. A function declared with `returns number`, for example, must return a number; falling through without a return is a mismatch. A `returns none` function can perform work without returning a value.

Older declarations such as `function clamp(value, minimum, maximum):` remain accepted. Untyped parameters and undeclared return types behave as `any`. Functions remain project-wide, run synchronously, and cannot use `wait`; recursion is limited to 64 nested calls. File-local functions and list-valued function parameters are not part of the current contract: lists are key-based variables rather than first-class runtime values. Those require a deliberate module/list-value design rather than a misleading signature alias.

Arithmetic uses parentheses and conventional precedence: `*`, `/`, `%` before `+` and `-`. `+` concatenates values when either operand is text. Common numeric operations have English-first forms, including `the sine of 90`, `the square root of 81`, `the average of {scores::*}`, and `clamp 15 between 0 and 10`. `sin`, `cos`, `tan`, `sine`, `noise2d`, `fbm2d`, `clamp`, and `lerp` function calls remain available as compact/technical forms. Seeded random functions are documented in the next section.

### Random expressions and streams

```skript
on load:
    seed random stream "encounters" with 4815
    seed random stream "loot" with 90210

on tick:
    if random_float("encounters") < 0.002:
        set {next_encounter_kind} to random_choice("encounters", "slime", "bat", "guard")
    set {ambient_roll} to a random integer between 1 and 100
    set {rolls::*} to 5 random integers between 1 and 6
    set {drop_fractions::*} to 3 random numbers from 0 to 1 using random stream "loot"

on press key "L":
    set {loot_roll} to a random integer from 1 to 100 using random stream "loot"
    set {random_number} to a random number between 0 and 1
    set {random_item} to a random item out of {items::*} using random stream "loot"
```

Natural single-value expressions such as `a random integer between 1 and 10`, `random number from 0 to 1`, and `a random item out of {items::*}` return one value. Count-prefix forms such as `5 random integers between 1 and 6` and `3 random numbers from 0 to 1` generate multiple values when assigned to a list variable (`{rolls::*}`). The count is a numeric expression that must evaluate to a whole number from 0 through 4096. A zero count clears the destination list and makes no random draws. Each generated item uses the same typed single-value random expression and appends to the list in index order. Both single-value and count-prefix forms use the runtime-local `"default"` stream unless they include `using random stream "name"`. The default stream is initialized automatically for each runtime with best-effort runtime entropy, so ordinary random expressions do not need setup but are not reproducible between sessions by default. To make the default stream reproducible, seed it explicitly with `seed random stream "default" with integer`.

`seed random stream "name" with integer` creates or resets a case-insensitive stream. Names are trimmed and limited to 64 characters; separate names do not consume one another's sequences. Seeds must be whole numbers in the exact JavaScript-safe integer range `-9007199254740991` through `9007199254740991`. Seed named streams once during startup (typically in `on load:`), not on every tick unless repeatedly restarting a sequence is intentional. Any named stream other than the pre-created `"default"` stream must be seeded before use.

- `random_float("stream")` returns a number in `[0, 1)` using the high 53 bits of SplitMix64.
- `random_int("stream", minimum, maximum)` returns an unbiased integer in the inclusive range. Both bounds must be finite safe integers and `minimum` must not exceed `maximum`. Even an equal-endpoint range consumes one draw.
- `random_choice("stream", option1, option2, ...)` accepts 1–256 value expressions and returns the selected value without converting its type. With multiple options, one bounded draw selects the option; only that option expression is evaluated. A single-option choice does not advance the stream.
- Random natural expressions also accept the optional `using random stream "name"` clause. `random item` and `random element` are equivalent list-choice forms.

Each runtime instance owns its stream state. A successful `/reload` builds a new default stream and replays the new program's explicit seed statements; a failed reload preserves the last-good runtime and its exact stream positions. Stream states are not written to `variables.csv`. Explicitly seeded streams reproduce their sequences; the automatically initialized default stream is regenerated on runtime reset. SplitMix64 is for game logic, not cryptography or security-sensitive tokens.



## Separate rooms and named entrances

Rooms are stored in `rooms/<name>.room.json`. Use Room Studio to paint a room grid and define named entrances without hand-counting tiles.

```skript
load room "start"
load room "cave"
set {entrance1::start} to an entrance point at (6, 9)
set {entrance1::cave} to an entrance point at (3, 8)

on load:
    enter room "start" at {entrance1::start}

on press key "C":
    enter room "cave" at {entrance1::cave}

on press key "V":
    enter room "start" at {entrance1::start}

on press key "R":
    reload room "start"
```

Room Studio entrance `spawn` in `start.room.json` automatically becomes `{entrance::start::spawn}` when that room is loaded. The variable is a tile coordinate pair such as `(6, 9)`. Room coordinates start at `(0, 0)` in the top-left. `enter room` loads the target if necessary and unloads the previous active room by default. `load room`, `unload room`, and `reload room` can also be used directly.

## Automatic texture IDs and per-tile zoom

Put files such as `grass.png`, `stone_up.png`, or `water.png` in `assets/textures/`. The filename without extension becomes a lowercase texture ID: `stone_up.png` becomes `{$stone_up}`. These texture identifiers are read-only. In room files, a tile stores only a texture ID (or `null` for empty); the image is loaded once by the renderer and reused.

Room Studio's **Texture zoom** control applies a zoom value when painting. Select **Scale** to change the zoom of existing cells. Each room has a `tileScales` grid parallel to `tiles`; older rooms without it default to `1.0`.

- `1.0×`: normal texture mapping.
- Below `1.0×`: repeat the texture more tightly inside the cell.
- Above `1.0×`: zoom in on the texture's center and crop the edges.

The editor disables canvas smoothing; the game defaults to `engine::texture_filter = "nearest"` so scaled pixel art remains crisp.

## Canvas UI: resolution-independent grid and anchors

A canvas keeps the existing panel/text/button declaration system. Grid coordinates are normalized on a 0–128 reference grid, then resolved against the actual viewport. `(0, 0)` is the top-left corner and `(128, 128)` is the bottom-right reference point. Anchors position the element relative to the selected point so, for example, a minimap can remain at the upper-right regardless of window size.

Canvas text and button labels interpolate ordinary global variables such as `{score}` or `%{score}%`. The renderer resolves those placeholders on every frame, so a HUD value updates when a script changes the global without closing or rebuilding the canvas. Event-local values such as `{_amount}` are not global display variables.

```skript
canvas "HUD":
    create panel "map_panel" at grid (127, 1) anchor top right size (220, 150) color (18, 26, 40, 220)
    create button "map_btn" at grid (127, 1) anchor top right size (200, 42) label "Map"
    create button "hotbar" at grid (64, 127) anchor bottom center size (520, 54) label "Hotbar"
    create panel "tooltip_bg" to the left of button "map_btn" gap 10 size (180, 42) color (32, 42, 60, 235)

on press key "H":
    open canvas "HUD"

on press key "ESCAPE":
    open canvas "PauseMenu"

on click button "resume_btn":
    close canvas "PauseMenu"
```

Absolute `at (x, y)` declarations remain useful for pixel layouts and are scaled from the configured reference resolution. `at grid (x, y)` uses coordinates 0–128 and the canonical anchors `top left`, `top center`, `top right`, `center left`, `center`, `center right`, `bottom left`, `bottom center`, and `bottom right`. Underscored aliases such as `top_right` remain accepted for compatibility. `anchor auto` chooses the nearest edge based on the grid coordinate. Relative elements support `to the left/right/above/below of button|panel "id" gap N`; the target must be declared earlier in the same canvas. Use `engine::ui_scale` to scale control sizes globally without changing their edge anchor. `engine::resolution_mode` accepts `"responsive"` (adapt to the resizable window) or `"fixed"` (keep the configured window dimensions). `engine::ui_reference_width` and `engine::ui_reference_height` provide the design reference for legacy absolute-position UI coordinates. World rendering has its own tile-based view: `engine::world_view_height_tiles` defines the view height and view width follows window aspect ratio. The world is not stretched to different aspect ratios; the camera shows more or less world horizontally. Screen UI is resolved separately against the actual viewport dimensions. Panel colors are RGBA channels, each clamped to `0–255`. IDs are unique within a canvas. The canvas/button syntax remains unchanged; GUI left clicks hit-test resolved button bounds and run `on click button "id":`.

## Oblique room projection and transparent overlays

Room JSON supports `projection: "orthogonal"` (default) or `projection: "oblique"`. The oblique view draws each tile as a 2:1 diamond, but does not change the logical `(x, y)` tile coordinates used by entrances, paths, or the collision grid. Room Studio lets you switch the projection without reauthoring the room.

A transparent image needs an overlay when you want to see the ground beneath it. If you place a cut-out PNG into a base tile, that cell replaces the grass and its transparent pixels show the empty background. Use:

```skript
place overlay tile {$rock_cutout} at (8, 6) layer "foreground"
place overlay tile {$grass_fringe} at (8, 6) layer "above_entities"
clear overlay tile at (8, 6) layer "foreground"
```

Layer semantics are important: `background` is drawn above base tiles but behind entities (terrain border/autotile seams); `foreground` is depth-sorted with entities; `above_entities` is always drawn over entities. This naming is about render ordering, not behind/in front of base tile pixels. Different transparent overlays may share a cell/layer. They remain visual-only and do not modify the collision grid.

`assets/autotiles.json` can bind a terrain group to transparent edge/corner texture IDs. On room batch rebuild, exposed sides and corners generate cached `background` overlays. See `../assets/autotiles.json` for a working example and `engine-settings.md` for the detailed graphics controls.

## Sprites, entities, hitboxes, animation, paths, and projectiles (v0.8.0)

CX includes sprites and gameplay entities. `create sprite` is suitable for decorations and simple objects; `create entity` enables gameplay metadata such as hitboxes, health, path following and animation sheets. Entities use world pixel coordinates while room and NPC path points use tile coordinates. `engine::world_view_height_tiles` chooses the vertical number of visible tiles and the camera view derives its width from the window aspect ratio. `engine::camera_follow` can follow a named sprite/entity. This is a lightweight first collision/AI layer, not a complete physics engine.

```skript
set engine::show_debug_overlay to false
set engine::console_enabled to true
set engine::texture_filter to "nearest"
set engine::lighting_enabled to false

on load:
    create sprite "player" with texture {$player}
    set sprite "player" size to (48, 48)
    set sprite "player" position to (616, 336)

on tick:
    if key "W" is pressed:
        move sprite "player" by (0, -3)
    if key "A" is down:
        move sprite "player" by (-3, 0)
    if key "S" is down:
        move sprite "player" by (0, 3)
    if key "D" is down:
        move sprite "player" by (3, 0)
```

`player.png` in `assets/textures/` automatically becomes `{$player}`. Supported commands are:

- `create sprite "name" with texture {$texture}`
- `set sprite "name" position to (x, y)` and `set sprite "name" size to (width, height)`
- `set sprite "name" texture to {$other_texture}`
- `set sprite "name" visible to false` (or `true`)
- `move sprite "name" by (dx, dy)`
- `delete sprite "name"`

The graphical runtime updates keyboard state from key-press and key-release events, enabling conditions such as `if key "W" is pressed:`. Since `on tick:` runs at 60 Hz by default, a delta of 3 logical units per tick moves at approximately 180 logical units per second. Change the delta or `engine::tick_rate` to adjust speed. `set engine::show_debug_overlay to false` leaves a clean dark void with no engine header. When `engine::console_enabled` is true, `Ctrl+Tab` opens/closes the compact black terminal drawer sliding from the top; no terminal bar is shown while closed. The bundled `scripts/menus.cx` provides an in-game display/settings menu on F2.

### Entity classification and collision filtering (v0.10.2)

```cx
create entity "warden" with texture {$boss}
set entity "warden" kind to "boss"
set entity "warden" team to "hostile"
set entity "warden" tags to "boss, flying, armored"
set entity "warden" collision layer to "actors, hazards"
set entity "warden" collision mask to "actors, projectiles, props, triggers"
set entity "warden" collision projectile mask to "actors, props"

if entity "warden" kind is "boss" and entity "warden" team is "hostile":
    set {hostile_boss} to true
if entity "warden" has tag "flying":
    set {boss_can_fly} to true
```

`kind` says what the entity is, `team` says who it belongs to, and `tags` records additional author-defined traits. These are separate metadata fields; the engine does not automatically infer damage, behavior or allegiance from their values. Tag assignment replaces the set, and an empty string clears it. Use `add tag "flying" to entity "warden"` or `remove tag "flying" from entity "warden"` to change one tag, and `clear tags of entity "warden"` to remove them all. Adding an existing tag and removing a missing tag are no-ops. Identifiers are limited to 1–40 letters, digits, underscores or hyphens; an entity can have at most 32 tags.

Collision channels are `actors`, `projectiles`, `props`, `triggers`, `effects`, `pickups`, `hazards` and `sensors`. A layer may contain a comma-separated combination. A mask lists channels an object accepts; `all` and `none` are shortcuts. The relationship is mutual: each object's mask must include at least one channel assigned to the other object. Collision-enabled state and AABB overlap must also pass. `entity "a" overlaps entity "b"` uses this same filter. Room solid-tile collision remains a separate grid system.

Projectiles use the `projectiles` layer, inherit the firing entity's team, and copy that entity's `collision projectile mask`. The target's collision mask must also include `projectiles`. Both default masks are `all`, preserving existing scripts. This does not add team-based damage rules or multi-target selection. See `features/collision-classifications.md` for the v0.10.2 contract.

### Static room tile collision (v0.10.6)

Static tile solidity can be authored with `assets/collision.json` and per-cell `tileCollision` room data. These are room/asset data contracts rather than scripting commands. See `features/room-collision-metadata.md` for the JSON schema and Room Studio workflow. Entity collision layers/masks remain separate.

### Named entity animation clips (v0.10.7)

Configure an entity's spritesheet, define named clips, then explicitly play them. Frame and row indices are zero-based; frame ranges are inclusive.

```cx
set entity "player" animation sheet to (32, 32) columns 6 rows 8
define animation "wake" for entity "player" frames 0 to 3 row 0 at 8 fps once
define animation "walk" for entity "player" frames 0 to 5 row facing at 10 fps looping

on load:
    play animation "wake" for entity "player"

on animation complete "wake" for entity "player":
    play animation "walk" for entity "player"

on press key "S":
    stop animation for entity "player"
```

`row facing` follows the existing eight-way facing-row order and requires at least eight rows. A fixed row selects the same row regardless of movement direction. `once` holds the last frame for a full frame interval and emits a one-shot completion event; `looping` wraps and never completes. Clip playback advances on the logic tick, not the render frame. The completion handler receives `{_animation_entity}`, `{_animation_name}`, `{_animation_frame}`, and `{_animation_row}`. A selected custom clip takes priority over the legacy walk cycle; after a one-shot, it holds its final frame until another clip is played or animation is stopped. Changing an entity's animation sheet clears its clip definitions. See `features/animation-clips.md` for the lifecycle and timing contract.

### Textured beams and endpoint lights (v0.10.11)

A beam is a straight, constant-width textured segment between two world-space pixel coordinates. Put its tileable texture in `assets/textures/` and refer to its discovered asset ID:

```cx
create beam "sun shaft" from (320, -80) to (320, 240) using {$beam_strip}
set beam "sun shaft" width to 48
set beam "sun shaft" opacity to 0.72
set beam "sun shaft" tint to (255, 230, 190)
set beam "sun shaft" texture repeat to 64
set beam "sun shaft" layer to "background" # or "world" / "foreground"
set beam "sun shaft" endpoint light to true
set beam "sun shaft" endpoint light radius to 180
set beam "sun shaft" endpoint light intensity to 0.72
set beam "sun shaft" endpoint light color to (255, 196, 132)
set beam "sun shaft" end to (360, 260)
set beam "sun shaft" lifetime to 2.5 # zero is persistent
remove beam "sun shaft"
```

`width` is 1–2048 pixels; `opacity` and endpoint-light intensity are 0–1; texture repeat length and endpoint-light radius are 1–4096 pixels; lifetime is 0–3600 seconds. Tint and endpoint-light color take integer RGB triples from 0–255. Endpoints must be distinct finite coordinates. A beam created in an active room is associated with that room; one created with no active room is global. The three layers are: `background` after room lighting but before entities; `world` in the stable Y-depth draw order using the segment midpoint; and `foreground` after entities but before explicit `above_entities` overlays. Endpoint light is an independent 360-degree radial light at the projected end point and is rendered only while lighting is enabled. It does not inherit the beam's tint or opacity. See `features/textured-beams.md` for geometry, cache invalidation and limitations, and `examples/textured_beam.cx` for a complete example.

### Screen opacity, fades, and shake

Screen effects are global overlays and continue across room transitions. Opacity controls a black overlay: `0` is fully clear and `1` is fully black. Use an immediate opacity change or a timed fade:

```skript
set screen opacity to 0
fade screen to black over 250 milliseconds
fade screen from black over 0.5 seconds
fade screen to clear over 1 second
fade screen to opacity 0.35 over 400 milliseconds
```

`fade screen in` aliases `fade screen from black`; `fade screen out` aliases `fade screen to black`. `clear` and `transparent` both target opacity `0`. A fade duration must be positive and no longer than 10 minutes; supported units include milliseconds, seconds, ticks, minutes and hours. An opacity value must be finite and within `0`–`1`.

Shake is also available, with a default amplitude when omitted:

```skript
shake screen for 180 milliseconds
shake screen for 0.4 seconds with amplitude 0.35
```

The amplitude must be greater than `0` and at most `4` tiles, measured in fractions of the active room's tile size. Shake duration is positive and limited to 10 minutes. Fade and shake progress on simulation ticks, not render frames. `tests/screen_effect_tests.cpp` covers opacity values, fade directions, shake timing and behavior through room transitions.

### Optional physics bodies

A body is opt-in; older entities remain on their existing scripted movement system until physics is enabled.

```cx
set engine::gravity to 980
set entity "player" physics to true
set entity "player" velocity to (0, 0)
set entity "player" gravity scale to 1
set entity "player" horizontal velocity to 180
set entity "player" vertical velocity to -420
```

All values use world pixels: velocity is pixels per second and gravity is pixels per second squared. Positive vertical values point downward. Gravity scale is from 0 to 10; use 0 for top-down movement. The read-only runtime variables `entity::name::velocity_x`, `entity::name::velocity_y`, and `entity::name::grounded` are refreshed after each body update.

A physics body can be steered horizontally by the existing held-key movement command; the command does not overwrite vertical velocity when gravity scale is positive. With gravity scale zero, held-key movement controls both axes. Physics owns the transform, so position tweens and tile paths are rejected while physics is enabled.

The first body solver uses swept AABB collision against solid room cells, the room boundary and explicit static movement blockers. Dynamic body-vs-body resolution, drag/friction, one-way platforms, slopes, circle/polygon shapes and joints are not yet implemented. See [physics body behavior](features/physics-bodies.md) for the exact boundaries.
### Deterministic entity tweens (v0.10.5)

```cx
on press key "SPACE":
    tween entity "boulder" to (700, 360) over 0.9 seconds easing ease in out with arc height 120

on press key "C":
    cancel tween for entity "boulder"

on tween complete for entity "boulder":
    set {boulder_arrived_x} to {_tween_x}
    set {boulder_arrived_y} to {_tween_y}
    set {boulder_name} to {_tween_entity}
```

The tween moves an ordinary entity's top-left position in world pixels. Canonical easing values are `linear`, `ease in`, `ease out`, and `ease in out`; the earlier underscored forms remain accepted aliases. The optional non-negative `arc height` adds an upward parabola above the straight path, peaking halfway through. Duration is evaluated when the command runs and rounded up to a fixed tick count using the tick rate at that moment; changing the tick rate later does not change the active tween's tick count.

`on tween complete for entity "name":` runs once after the exact destination is reached. Event locals are `{_tween_entity}`, `{_tween_x}`, and `{_tween_y}`. New tweens replace old ones without completing them; cancellation is silent. Explicit position changes, nonzero manual movement, pressed directional input, assigning a tile path, deletion, or same-name replacement cancel the tween. A room-context change discards stale tweens without completion. Successful startup tweens created during a transactional script load are preserved.

Since v0.10.10, tween collision response is explicit and defaults to `ignore` for backward compatibility:

```cx
set entity "crate" blocks movement to true
set entity "player" tween collision response to "stop" # or "slide" / "ignore"
```

Only entities marked `blocks movement true` can obstruct a tween; they must be collision-enabled ordinary entities and pass mutual collision-layer/mask filtering. Resolved solid room tiles and the active room boundary also obstruct `stop` and `slide`. `stop` cancels silently at the last safe tick position without a completion event. `slide` checks X then Y independently, continues its time curve, and completion locals report the actual final coordinates. `ignore` retains the original pass-through behavior. Trigger/focus targets and decorative entities do not block by default. This does not add general physics or swept collision to ordinary input/path movement. See `features/tween-collision-responses.md` for exact timing and limitations.

See [Tween collision responses](features/tween-collision-responses.md) for the exact blocker eligibility, sweep behavior, and response-specific lifecycle. Tweens target ordinary entities, not projectiles or plain sprites.

### Entity proximity queries (v0.10.4)

Use a radius check when a game action depends on how close two gameplay entities are:

```cx
set {interaction_range} to 72
if entity "player" is within {interaction_range} pixels of entity "ancient_altar":
    set {can_interact_with_altar} to true
```

The distance is measured center-to-center using each entity's active hitbox center (or its sprite rectangle center when no hitbox is configured). The boundary is inclusive, so an entity exactly at the requested radius is within range. The distance can be a numeric expression or variable and must evaluate to a finite, non-negative number. Missing names and names that refer to sprites rather than gameplay entities evaluate false. `not` can negate the condition.

This is a geometric query, not a collision test: visibility, collision-enabled state, collision layers and masks do not affect the result. It does not automatically select the nearest entity, dispatch events, or move anything. See `features/entity-proximity.md`.

### Interaction focus (v0.10.8)

Interaction focus is a separate gameplay policy that picks the nearest opted-in entity for each configured actor. It does not pick an activation key or display player-facing text:

```cx
set entity "player" interaction range to 96
set entity "ancient_chest" interactable to true

on entity "player" focus enter entity "ancient_chest":
    set {interaction_hint} to "Press E to open the chest"

on entity "player" focus exit entity "ancient_chest":
    set {interaction_hint} to ""

on press key "E":
    if entity "player" is focused on entity "ancient_chest":
        broadcast "You open the chest."
```

A target defaults to non-interactable. A positive actor interaction range is required; zero disables selection. The range is finite and from 0 to 1,000,000 world pixels. Selection uses inclusive center-to-center distance from the effective hitbox centers and the same mutual collision-layer/mask filter used by entity interactions. The nearest target wins; exact distance ties use ascending entity name. Visibility and physical collision enablement do not disable focus. Focus events run after entity and trigger updates inside each tick; a change dispatches the old target's exit before the new target's enter. Room-context changes clear focus without cross-room exits. The public `is focused on` condition verifies the live target identity and eligibility immediately, even before the next exit event is reconciled. Physical blocking is separate: focused targets remain non-blocking unless explicitly opted into `blocks movement` for collision-aware tweens. See `features/interaction-focus.md` and `examples/interaction_focus.cx` for lifecycle limits and examples.

### Trigger enter/exit events (v0.10.3)

A trigger is an ordinary entity assigned to the `triggers` collision layer. The actor must use the `actors` layer and both sides' masks must accept the other side. For example:

```cx
create entity "player" with texture {$player}
create entity "door_area" with texture {$zone}
set entity "door_area" collision layer to "triggers"
set entity "door_area" collision mask to "actors"
set entity "player" collision mask to "triggers, props, hazards"

on entity "player" enter trigger "door_area":
    set {near_door} to true
    set {last_actor} to {_trigger_actor}
    set {last_area} to {_trigger_entity}

on entity "player" exit trigger "door_area":
    set {near_door} to false
```

`{_trigger_actor}` and `{_trigger_entity}` are local to the event firing. Trigger overlaps are sampled after the tick handler and entity/projectile update; they do not repeat while an actor remains inside. Separation, deletion, collision disablement, a newly incompatible mask, or loss of AABB overlap produces one exit on the next update. The pair is keyed by runtime instance IDs, so replacing an entity with another object under the same name closes the old contact and opens a new one. A room-context transition or successful script reload clears contacts without emitting exits across the scene boundary. Invisible entities can be triggers because visibility does not disable collision.

This first version only handles explicitly named non-projectile entity pairs. It is not swept trigger collision: an actor can cross a thin area between samples. It does not add general collision events or tile-authored triggers. Trigger overlap is independent from the v0.10.10 tween movement-blocker flag: a trigger remains non-blocking unless its author explicitly sets `blocks movement true`. Radius checks are a separate condition; see `features/entity-proximity.md` and `features/trigger-events.md`.

### Entity setup and animation

```skript
on load:
    create entity "player" with texture {$hero_8way}
    set entity "player" size to (32, 32)
    set entity "player" position to (608, 608)
    set entity "player" animation sheet to (32, 32) columns 4 rows 8
    set entity "player" hitbox to (15, 12) offset (8, 17)
    set entity "player" avoids solid tiles to true
    set max health of entity "player" to 6
    set health of entity "player" to 6
    set kind of entity "player" to "hero"
    set team of entity "player" to "adventurer"

on tick:
    set {movement_speed} to 170
    move entity "player" using WASD at speed {movement_speed}
```

The movement speed is a numeric expression in world pixels per second; it is reevaluated each time the statement runs, so a variable can change it during play. It must evaluate to a finite value from 0 through 100,000. Diagonal movement is normalized. A spritesheet declaration gives frame width/height in pixels and the frame grid dimensions. This build advances the frame while moving and uses eight directional rows. Hitboxes are AABBs; hitbox dimensions are followed by an offset from the entity origin. Health can be read with `health of entity "player"` and `max health of entity "player"`, and can be assigned with the matching `set <property> of entity <object> to <number>` form. Both setters keep `{entity::name::health}` and `{entity::name::max_health}` synchronized for existing UI scripts. The legacy `set entity "player" health/max_health to ...` form remains supported.

### NPC paths and obstacle avoidance

```skript
on load:
    create path "patrol" through tiles (10, 8), (16, 8), (16, 13), (10, 13)
    set {_patrol_speed} to 1.25
    set path of "npc" to path "patrol" with speed {_patrol_speed}
    set path of "npc" to path "patrol" with speed 2 + 0.5
    # Legacy literal spelling remains accepted:
    set path of "npc" to path "patrol" with speed "1.25"
    set entity "npc" avoids solid tiles to true
```

Waypoints are room tile coordinates, and path speed is a numeric expression in tiles per second. It is evaluated when the path is assigned and must produce a finite value greater than 0 and no greater than 100. Variables and arithmetic expressions are supported; the old quoted numeric literal form remains a compatibility alias. Avoidance uses four-neighbor breadth-first search around cells resolved as solid by the shared collision metadata rules (or the legacy filename defaults for old projects without a valid manifest). It does not yet route around moving entities or expose an in-editor waypoint painter.

### Projectiles and hit callbacks

```skript
on press key "SPACE":
    fire projectile from "player" toward "warden" with texture {$player_shot} speed 8 damage 1

on projectile hit entity "warden":
    broadcast "The Warden was hit for %{_hit_damage}% damage"
    if {entity::warden::health} <= 0:
        delete entity "warden"
```

A projectile chooses a straight trajectory toward the target's position at launch. Its speed is in tiles per second. It is removed on target hit, contact with a solid tile, or expiry, and its damage decreases target health before the `on projectile hit entity` handler runs. Runtime tile edits are available with `place tile {$cover_stone} at (x, y)` and `clear tile at (x, y)`. Both tile-path routing and projectile obstruction use the shared collision resolver. Asset defaults live in the optional `assets/collision.json`; room cells can override them through `tileCollision` (`inherit`, `solid`, or `none`). Room Studio paints these modes. See `features/room-collision-metadata.md`. The current optional physics-body implementation is an initial fixed-tick swept-AABB solver; broader dynamic physics features remain future work.

### Radial and fan attack patterns (introduced in v0.9.0; impact ordering refined in v0.9.2)

```cx
on press key "1":
    fire projectile pattern radial from "warden" toward "player" with texture {$ember_orb} count 8 speed 4 damage 1

on press key "2":
    fire projectile pattern fan from "warden" toward "player" with texture {$ember_orb} count 5 spread 60 speed 4 damage 1
```

`radial` makes 1–64 shots evenly spaced around 360 degrees, starting toward the target and continuing around the circle. `fan` distributes shots evenly across an arc centered on the target direction; `spread` is the full arc width, from 0 to 180 degrees. Both commands resolve the source and target when fired; individual shots travel straight and do not home. Each shot uses the existing target-specific hit behavior. Same-tick hits resolve in sampled time-of-impact order, with deterministic traversal order for equal sampled times.

A pattern is rejected as a whole if it would exceed the global cap of 4096 active projectiles. High-speed projectile movement is swept in small increments so target and solid-tile contacts between tick endpoints can be detected. The limits are protective guards, not a replacement for a reasonable firing cooldown.

This first version arranges travel directions only. Projectile rings/triangles/polygons spawned on their perimeters, rotating/orbiting/expanding patterns, arbitrary target filters, wall-hit bypass settings, and per-hit persistence choices remain future work. See [`features/projectile-patterns.md`](features/projectile-patterns.md) for examples, implementation notes, and the roadmap.

### World viewport sizing

```skript
set engine::world_view_height_tiles to 22.5
set engine::camera_follow to "player"
# To turn off camera following:
set engine::camera_follow to "none"
```

The view's height is a count of room tiles, independent of physical display resolution. With 32-pixel tiles, `22.5` corresponds to a 720-world-unit-tall view. The width is derived from the actual window aspect ratio, so an ultrawide monitor shows more of the sides rather than stretching the scene. Camera following is clamped to the room bounds. A moving camera smoothing option and editor-authored NPC paths are not yet implemented.

## Project creation, folders and file lookup

`main.cx` is a familiar starting filename, not a required entry point. The runtime recursively loads every `.cx` file under `scripts/`, in stable path order. Top-level statements in those files are bootstrap statements; `on load:` is the startup event after bootstrap. There is no special `init.cx` loader. `config.json` is optional and provides baseline settings; script bootstrap assignments override it.

The interactive runtime scaffolds an empty project folder and fills missing standard folders when it recognizes an existing `.cx` project. It never overwrites existing user files. A single root-level `.cx` script is copied into `scripts/` while preserving the original. `cx-cli --check` is deliberately read-only and does not scaffold.

```text
MyGame/
├── cx-engine                    # graphical executable after GUI build
├── cx-cli                       # optional CLI runtime for script tests
├── config.json                  # optional engine defaults
├── scripts/                     # recursively scanned for .cx files, sorted by path
│   ├── main.cx                  # optional conventional starting file
│   ├── menus.cx                 # optional UI definitions and handlers
│   └── systems/                 # nested .cx scripts are found automatically
├── rooms/                       # <name>.room.json, loaded by room commands
├── assets/
│   ├── textures/                # image filenames become {$name} IDs
│   ├── audio/                   # audio filenames become {@name} IDs
│   ├── fonts/                   # optional TTF/OTF/TTC fonts
│   ├── autotiles.json           # optional transparent edge/corner overlay rules
│   └── spritesheet.png          # legacy/sample image; not auto-sliced yet
├── variables.csv                # editable persistent variable source of truth
├── variables.cxv                # compressed fallback cache
├── variables.meta               # committed generation and integrity fingerprints
├── variables.csv.bak            # previous CSV generation (may exist)
├── variables.cxv.bak            # previous cache generation (may exist)
├── tools/room-editor.html       # browser room editor
├── tools/room_editor_server.py # localhost-only editor API
├── plugins/                    # reserved for future native extensions; not loaded yet
├── audio_plugins/              # reserved for future audio extensions; not loaded yet
├── docs.html                    # searchable static-site-ready language reference
├── docs/engine-settings.md      # complete engine setting reference
├── docs/IMPLEMENTATION_ROADMAP.md # current prioritized roadmap
└── docs/WEB_PUBLISHING.md       # static website publishing guide
```

Launch with the project root as argument (or current working directory): `./cx-engine .`. Configuration is read first, then script top-level statements execute in path-sorted file order, and `on load:` handlers fire after scripts parse. Every `.cx` file under `scripts/` is recursively discovered; a syntax error prevents script execution so startup does not run a half-parsed project. Images in `assets/textures/` and audio files in `assets/audio/` are discovered at runtime and exposed as read-only variable-like references. `rooms/` files are validated when loaded. The `variables.csv` is authoritative if present; edit it only with the engine closed. The web room editor uses the project’s `tools/` server and binds to localhost. `assets/autotiles.json` defines terrain members and transparent edge/corner overlays; it is optional, and missing/malformed rules should be corrected before expecting automatic path smoothing. ``plugins/` and `audio_plugins/` are reserved for future extension/host integration and are not dynamically loaded in the current v0.10.6 release.

## Graphics and performance settings

Use optional `config.json` for baseline settings, or put a `set engine::...` bootstrap statement in whichever `.cx` file owns project initialization. Script settings run after config and override it. You do not need to repeat the built-in window size, tick rate or UI reference dimensions in each game; use the defaults unless the game actually needs a change.

```skript
# Optional overrides: only set values this game actually wants to change.
set engine::window_title to "Ancient Arena"
set engine::console_enabled to false
set engine::ambient_light to 0.35
```

A new project already has a responsive window, 60 Hz logic tick, VSync, nearest texture filtering, pixel-perfect light placement, and the standard UI/world viewport defaults. Repeating those values at the top of `main.cx` is unnecessary. Use the complete table in [`engine-settings.md`](engine-settings.md) when a project needs a deliberate override.

- `target_fps`: `0` means no explicit FPS limit.
- `tick_rate`: fixed logic rate, separate from render FPS.
- `texture_filter`: `"nearest"` (crisp pixel art) or `"linear"` (smoothed textures).
- `pixel_perfect`: snaps light positions to whole pixels; grid tile positions already align to the grid.
- `ambient_light`: `0.0` dark to `1.0` fully bright.
- `lighting_quality`: `1` low, `2` medium, `3` high mesh resolution.
- `console_enabled`: controls the in-game terminal only. Parent-terminal startup diagnostics still work.
- `show_debug_overlay`: true shows the engine title/status and debug backdrop; false gives the game a clean blank-void backdrop.

The lighting pass dims the world by the ambient setting and adds colored, softly faded radial/cone light meshes. It is a light vertex-mesh effect rather than a programmable GLSL shader.

## Light sources

```skript
on load:
    enter room "start" at {entrance1::start}
    create light "torch" at (6, 9)
    set light "torch" radius to 220
    set light "torch" intensity to 0.9
    set light "torch" color to (255, 190, 120)
    set light "torch" direction to 0
    set light "torch" beam to 70

on press key "L":
    remove light "torch"
```

Light positions are tile coordinates. Radius is in screen pixels; intensity is `0–1`; color is three RGB integer channels `0–255`; direction is in degrees (`0` points right and positive values turn clockwise); beam angle is `1–360` (`360` is all-around light). Names are case-insensitive. Lights created while a room is active are associated with that room and appear when it is active.

## Mouse input and desktop file drops

Mouse input is available through ordinary event handlers. Use the canonical forms below; the `when` and past-tense aliases are accepted too:

```skript
on press mouse button "LEFT":
    set {click_x} to {_mouse_x}
    set {click_y} to {_mouse_y}

on mouse move:
    if mouse button "LEFT" is down:
        set {drag_cursor_x} to {_mouse_x}
        set {drag_cursor_y} to {_mouse_y}

on release mouse button "LEFT":
    set {last_drop_x} to {_mouse_x}
    set {last_drop_y} to {_mouse_y}
```

Accepted aliases include `on mouse button "LEFT" pressed:`, `when mouse button "LEFT" is pressed:`, and matching `released` forms. `on mouse moved:` aliases `on mouse move:`. The five canonical buttons are `LEFT`, `RIGHT`, `MIDDLE`, `EXTRA1`, and `EXTRA2`. Accepted aliases normalize as follows: `PRIMARY`, `LMB`, `BUTTON1`, and `MOUSE1` mean left; `SECONDARY`, `RMB`, `BUTTON2`, and `MOUSE2` mean right; `MMB`, `BUTTON3`, and `MOUSE3` mean middle; `X1`, `BUTTON4`, and `MOUSE4` mean extra button 1; and `X2`, `BUTTON5`, and `MOUSE5` mean extra button 2. Matching is case-insensitive.

Mouse event locals are `{_mouse_x}`, `{_mouse_y}`, `{_mouse_button}`, `{_mouse_delta_x}`, and `{_mouse_delta_y}`. Held state can also be queried from any condition block with `mouse button "LEFT" is down` / `mouse button "LEFT" is not down`; `is held` is accepted as an alias for `is down`. These conditions work from `on tick:` too, not only inside pointer events. Coordinates are window/client pixels from the top-left, not room/world coordinates. Deltas are signed pixel movement since the previous pointer event. During `on mouse move:`, `{_mouse_button}` is the latest held button or empty text if none is held. Press/release events always report the button associated with that edge. On focus loss, held state clears without a synthetic release and the next pointer movement starts with zero delta. This provides the input foundation for dragging, but does not automatically move canvas elements or world sprites; a dedicated draggable-object and screen/world transform layer is a separate feature. See [`examples/mouse_input_events.cx`](../examples/mouse_input_events.cx) for a complete gesture-state sample.

### Desktop file-drop event

This event is for dragging a **local file from the desktop into the game window**. It is separate from the in-game mouse press/move/release events above. The preferred header is `on file drop:`; `on file dropped:`, `on file attach:`, and `on file attached:` remain accepted aliases. The preferred event local is `{_dropped_file}` (an absolute path); `{_attached_file}` remains available as a compatibility alias. The event also supplies `{_mouse_x}`, `{_mouse_y}`, and `{_button_under_cursor}` (the ID of an open canvas button under the pointer, or empty text when no button is under it).

```skript
on file drop:
    if {_button_under_cursor} is "sound_import_btn":
        set {buttonsound1::%{project1}%} to {_dropped_file}
        set {import_status} to "File path stored; audio format is checked only when playback is requested."
```

The file-drop event does not copy the file into the project or register an asset ID; it supplies the resolved local path so the script can decide what to do with it. For example, `examples/ui_audio_import.cx` stores the path and uses it for playback. The native desktop file-drop bridge is optional and currently implemented only for Linux X11/XWayland builds with the X11 development files available (`CX_ENABLE_X11_FILE_DROP`). It is not currently implemented on Windows or macOS. Use `/attach "/path/to/file.wav" 320 245` in the CLI to simulate a drop and test the handler. The event payload is a path string, not the file's raw text or bytes; it does not parse the dropped file. Before dispatch, the runtime resolves the path with explicit error handling, normalizes its lexical components, confirms it refers to a regular file, and attempts a read-only open. Missing paths, directories and paths that cannot be opened are rejected with diagnostics. The open is only a point-in-time access check: the file may be moved or permissions may change before the script later uses the path. Built-in file-type/extension/MIME/size filtering and a general-purpose text-file reading operation are not implemented yet, so a script should not treat a path as a validated import just because the event fired.

## Audio file IDs and procedural waves

Drop `.wav`, `.ogg`, `.flac`, `.aiff`, or `.aif` files into `assets/audio/`; their base filename becomes an audio virtual variable with the `@` prefix. For example, `assets/audio/button_click.wav` becomes `{@button_click}`. Texture IDs still use the `$` prefix (such as `{$stone_up}`), so images and sounds do not share a namespace. Duplicate audio basenames are kept addressable by deterministic suffix IDs such as `{@click2}`; renaming duplicates is recommended for clarity. The virtual variables are read-only, but their resolved paths can be assigned to ordinary globals.

```skript
on load:
    create wave "chime" duration 0.35 sample rate 44100
    set {_base_frequency} to 440
    set {_layer_amplitude} to 0.55
    set {_noise_seed} to 37
    add sine wave to "chime" frequency {_base_frequency} amplitude {_layer_amplitude} phase 0
    add square wave to "chime" frequency 220 amplitude 0.08
    add triangle wave to "chime" frequency 330 amplitude 0.08
    add saw wave to "chime" frequency 110 amplitude 0.08
    add noise wave to "chime" amplitude 0.04 seed {_noise_seed} + 1
    set wave "chime" envelope attack 0.01 decay 0.08 sustain 0.55 release 0.18
    normalize wave "chime"
    save wave "chime" to "assets/audio/chime.wav"
    visualize wave "chime" to "assets/audio/chime.svg"
    play sound "chime"
```

A wave is a named reusable sample buffer. Use `sample rate` as the canonical phrase; `sample_rate` remains accepted as a compatibility alias. Add sine, square, triangle, saw, or seeded noise layers. Frequency in Hz, amplitude, phase in radians, and optional noise seed accept numeric expressions, including variables and arithmetic. Parameters are evaluated when the layer is added; a noise seed must be a whole number from 0 to 4294967295. Oscillator frequency must be greater than 0 and no more than 96000 Hz; amplitude must be between -4 and 4; phase must be finite. `sine(hz, seconds[, phase])`, `noise2d(x, y[, seed])`, and `fbm2d(x, y[, seed[, octaves]])` are numeric expressions for procedural synthesis/terrain parameters. `visualize wave` exports an SVG graph; it is not a live audio oscilloscope. Audio generation/export works in the core/CLI, while sound playback requires the optional graphical SFML Audio backend. There is not yet a DAW-grade mixer or VST host.

## Color formatting and fonts

Both terminal logs and canvas text support Minecraft/TAB-style formatting:

```skript
broadcast "<#0099ff>Blue text</#0099ff> and default text"
broadcast "<gradient:#ff6600:#8b5cf6>Orange to purple</gradient>"
broadcast "&#66ff99Green &lbold &oitalic &nunderline &mstrike &rreset"
```

Also supported: `&0`–`&f`, `&l` bold, `&o` italic, `&n` underline, `&m` strikethrough, `&r` reset, `&#RRGGBB`, `<#RRGGBB>... </#RRGGBB>`, and `<gradient:#RRGGBB:#RRGGBB>...</gradient>`. Add a licensed Nerd Font Propo `.ttf`/`.otf` file under `assets/fonts/` to enable Nerd Font glyphs, or set `engine::font_path` explicitly. No font is bundled.

## Debugging and editor workflow

```sh
./build/cx-cli --check .
python3 tools/room_editor_server.py
```

The syntax checker does not run events. Room Studio opens at `http://127.0.0.1:8765/tools/room-editor.html`. It is a project-local web editor served by a localhost-only Python server, not an external website. Press `Ctrl+S` to save and `Ctrl+Z` to undo. Put textures in `assets/textures/`, then use Refresh assets in the editor.

## Optimization notes and known limits

Textures are discovered once per runtime reset, cached when used, and room tile geometry is grouped by texture. Geometry batches rebuild only when the active room's revision changes. The logic accumulator is fixed-rate and caps catch-up work after stalls.

This release remains an early foundation. The basic entity, 8-way spritesheet animation, camera-follow, solid-tile collision/avoidance, scripted NPC paths, directed projectiles, radial/fan direction patterns, sampled projectile sweeps, and an initial fixed-tick AABB physics-body system exist. Broader dynamic physics, generalized wildcard collision events, dynamic obstacle avoidance, editor-authored paths, chunk culling, advanced audio routing, programmable shader effects, VST hosting, and broader cross-platform file-drop support remain future stages.
