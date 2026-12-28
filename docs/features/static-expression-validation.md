# Side-effect-free expression validation

**Status:** implemented on the `v0.11.0-language-overhaul` development branch.  
**Entry point:** `cx::validateScriptProgramExpressions(const ScriptProgram&)`.  
**Integration:** called by `ScriptParser::parseDirectory` after project files and function declarations have been combined.

## Purpose

`cx-cli --check` and normal project loading must agree about whether an expression is structurally valid. A parser-only check can accept an expression that would fail when its statement eventually runs, especially when the statement is inside an event, function or branch that is not executed during startup. Running the evaluator as a preflight would be unsafe: it could consume random streams, read or mutate runtime state, perform effects, or write project data.

The validator is therefore a syntax-only pass over the parsed program. It never invokes `Runtime::evaluateValue`, `Runtime::evaluateCondition` or the statement interpreter.

## Traversal

The pass inspects:

- Top-level/bootstrap statements.
- Every event handler body.
- Every function body and every default parameter expression.
- Nested statement bodies and `else` bodies recursively, including branches and loops that will not run in the current session.

Because validation runs after `parseDirectory` has combined the project's script files, calls to functions declared in another project file can be checked against the complete function table. The same parser result and diagnostics flow to `cx-cli --check` and the runtime project loader.

## What it validates

The validator checks the structure of value and condition expressions, including:

- Balanced quotes and delimiters, variable references and supported text interpolation forms, including dynamic variable names.
- Arithmetic expressions and missing operands; natural math/clamp forms; natural random values, list selection and counted random assignment syntax.
- Built-in function names and argument counts, plus custom function calls and required/optional argument counts.
- Comparison operators, boolean composition, presence/type predicates and held-key/held-mouse condition identifiers.
- Expression-bearing command fields: coordinate pairs, RGB triples, path coordinate lists, animation-sheet values, waveform parameters, durations, and values used by lights, beams, movement, tweens and screen effects.

The validator is intentionally aligned with the runtime grammar for built-in function names/arity and waveform parameter order. A syntax error produces the same file/line-oriented `Diagnostic` shape used by other project parser diagnostics.

## What it does not do

This is not a complete semantic compiler or an execution simulation. It does not:

- Evaluate a variable, function result, interpolation value, or numeric expression.
- Prove that a variable currently contains the required type or that a numeric value is within a runtime domain/range.
- Check that a named entity, room, texture or audio asset exists in the current project.
- Check whether a named random stream has been seeded or consume any random values.
- Run `on load`, dispatch events, invoke functions, perform effects, open a window, mutate project state, or write save/config files.

Those checks remain the responsibility of runtime execution and the existing integration/package tests. Valid unseeded random expressions are accepted by the preflight because seeding is runtime state, not syntax.

## Regression coverage

`testDormantExpressionValidation` exercises invalid expressions in a function default, an uncalled function body, an event branch, an `else` branch, and a nested loop body. It also checks a lone arithmetic sign, misordered waveform keywords, incorrect built-in arity, and incorrect custom-function arity. The positive fixture verifies that valid expressions—including unseeded random syntax, function calls, variable interpolation, structured light/beam values, path/animation fields, screen effects and waveform expressions—pass without executing the code.

The core implementation/regression change passed all six native CI targets in [run #225](https://github.com/Decitle/CX/actions/runs/52227062492). The refreshed documentation/handoff head passed all six targets in [run #227](https://github.com/Decitle/CX/actions/runs/52230572985), including platform-applicable CTest, all 19 example source checks, graphical startup where configured, and target-appropriate Number Hunt package checks.

See [testing and validation](../testing.md) for the CLI/CTest workflow and [the Skript syntax audit](../SKRIPT_SYNTAX_AUDIT.md) for the remaining language-wide audit.