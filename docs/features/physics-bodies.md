# Physics bodies

CX physics bodies are optional. Ordinary sprites/entities continue using the existing direct movement, tile paths and position tweens until a script enables physics for that entity.

## Enable a body

```cx
set engine::gravity to 980
set entity "player" physics to true
set entity "player" velocity to (0, 0)
set entity "player" gravity scale to 1
```

`engine::gravity` is downward acceleration in world pixels per second squared (default 980, valid 0–10,000). Entity velocity is in world pixels per second; positive vertical velocity means down. `gravity scale` is valid from 0 to 10. Set it to zero for top-down/weightless motion.

## Velocity and jumping

```cx
on press key "SPACE":
    if {entity::player::grounded}:
        set entity "player" vertical velocity to -420
```

A negative vertical velocity launches the entity upward; gravity then reduces that upward speed and eventually pulls the entity down. A jump is currently expressed as a velocity assignment rather than a built-in jump/impulse command.

The runtime publishes these read-only values after each physics update:

| Variable | Meaning |
|---|---|
| `entity::player::velocity_x` | Resolved horizontal velocity, world pixels per second |
| `entity::player::velocity_y` | Resolved vertical velocity, world pixels per second |
| `entity::player::grounded` | True when downward motion is blocked or a one-pixel floor probe finds support |

The actual entity name replaces `player` in those variable paths.

## Input movement

Use the current held-key movement event as before:

```cx
on tick:
    move entity "player" using WASD at speed 180
```

For gravity-affected bodies the input command controls horizontal velocity only, leaving vertical velocity for gravity and jumping. For gravity-scale-zero bodies it controls both axes. If no horizontal key is held, horizontal velocity is set to zero; this first slice does not yet include friction or acceleration-based input.

## Collision and ownership

The first solver runs on fixed simulation ticks. It integrates velocity/gravity, then resolves horizontal and vertical motion separately using swept AABB tests. This prevents fast bodies from skipping through solid room cells. Room boundaries and non-physics entities explicitly marked `blocks movement true` also stop bodies. Contact into a wall/floor clears the corresponding velocity; downward contact sets `grounded`.

Enabling physics cancels any active position tween and clears a tile path. A physics-enabled entity cannot start a position tween or tile path until physics is disabled. Ordinary non-physics entities keep their old movement behavior.

## Current limits

- Dynamic physics body vs. dynamic physics body response is not implemented. Bodies collide with static room geometry and explicitly marked non-physics blockers.
- No friction/drag, mass, restitution, one-way platforms, slopes, circles/polygons, joints, constraints or rigid stacks.
- There is no built-in jump impulse/knockback API yet; assigning vertical velocity provides the initial gameplay hook.
- Input is keyboard-only and has no action mapping, controller support or analog axes yet.
- These are deterministic fixed-tick AABB bodies, not a general-purpose rigid-body solver.

The next acceptance project should be a small platformer scene proving jump/land/wall behavior, camera follow, restart/checkpoint and script-readable contact state.