# Projectile hit ordering and visibility semantics (introduced v0.9.1; refined v0.9.2)

## Why this change exists

Two related behaviors in the first projectile implementation were surprising and could make game logic unreliable:

1. The shared AABB overlap helper treated `visible = false` as if collision were disabled. That mixed a render setting with gameplay collision. A hidden actor may still be intended to receive attacks, act as a trigger, or remain present during a fade/animation.
2. The runtime detected every projectile impact in a tick and applied all damage before it ran any hit callbacks. With multiple projectiles crossing one target during the same tick, the first callback could already see the final health after every shot. If it deleted the target, later queued callbacks could still run against the now-missing entity and repeat a death effect or produce a stale-delete diagnostic.

## Current behavior

The v0.9.1 changes separated visibility from collision and moved hit callbacks out of sprite-map traversal. A later v0.9.2 refinement changed same-tick hit priority from projectile-name/map order to **sampled time-of-impact order**. The rules below describe the current runtime behavior, not only the initial v0.9.1 implementation.

- `visible` affects drawing; it does not by itself disable overlap or projectile hit detection. Collision checks still require collision to be enabled on the two objects.
- During projectile map traversal, the runtime records the target, projectile ID, and damage, and marks the projectile for removal. It does not run script callbacks while traversing the sprite map.
- After traversal, removed projectiles are erased and live-projectile accounting is updated.
- The current runtime resolves queued hits in ascending sampled time-of-impact within the tick. This orders a projectile that reaches the target earlier ahead of one that reaches it later, regardless of lexical projectile ID. A stable sort preserves deterministic sprite-map traversal order when two sampled impact times are equal.
- Before each queued hit is applied, the runtime revalidates that the same target instance still exists, remains an entity with positive health, still has collision enabled, still mutually accepts the projectile's collision channels, and still overlaps the captured sampled contact bounds. A prior callback can therefore invalidate a later queued hit by deleting/replacing the target, defeating it, disabling collision, changing its filters, or moving its hitbox away.
- If a callback deletes the target or an earlier hit reduces its health to zero, later queued impacts are skipped. The projectiles that had already collided are still consumed; they do not later fly through the scene.

## Projectile-hit event context

    on projectile hit entity "warden":
        set {last_hit_target} to {_hit_entity}
        set {last_hit_projectile} to {_hit_projectile}
        set {last_hit_damage} to {_hit_damage}
        set {warden_health_after_hit} to {entity::warden::health}

These locals belong to that single hit-handler invocation. The health read reflects the current hit after its damage has been applied. The same names and meanings are listed in the [event context reference](../event-context.md).

## Generated projectile IDs and live-count invariant

The engine uses names such as `projectile_1` for generated shots, but sprite names are user-controlled. If a user sprite already occupied the next generated name, the old insertion attempt could be silently ignored while the active count still increased. The generator now advances past names already present in the sprite map and increments the count only if insertion succeeds. This keeps the safety cap aligned with actual live projectile objects. `testGeneratedProjectileNamesAvoidUserSpritesAndKeepCountAccurate` covers the occupied first ID, deletion, and the next spawn.

## Example consequence

For a target with 2 health and three one-damage shots that reach the same sampled contact time:

1. The first accepted callback sees health 1.
2. The second accepted callback sees health 0 and can run the defeat logic.
3. The third queued impact is skipped because the target is now defeated or has been removed; it cannot repeat the defeat callback.

When the projectiles reach the target at different sampled times, the earlier contact resolves first instead. Equal sampled times use deterministic traversal order; lexical projectile names do not determine priority.

This avoids death-event duplication while preserving one callback for each accepted nonlethal hit. It also makes the callback's health value correspond to the individual hit rather than the final sum of all hits in the tick.

## Validation

`tests/projectile_runtime_tests.cpp` covers an invisible target that still receives a hit and the three-shot/two-health ordering case. The latter checks the first callback's health, the number of executed callbacks, successful target deletion, and absence of stale-target diagnostics.

## Limits

Collision is still AABB-based, uses bounded path sampling rather than analytical continuous collision detection, and projectiles only target the entity named when fired. This is not a general arbitrary target-filter, homing, multi-target, or rigid-body physics system. Collision candidates are detected before callbacks. Callbacks can invalidate later queued contacts through the revalidation rules above, but they do not retroactively resweep a projectile path or create a new candidate when a callback moves an entity into a path that was originally clear. A room-context change stops the remaining queued impacts from the prior context.
