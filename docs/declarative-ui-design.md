# Declarative screen-space UI — design proposal

**Status:** proposal only. This records a possible post-v0.11.0 direction; it does not describe syntax accepted by the current parser or expand the current language-overhaul milestone.

## What exists today

CX already has a useful screen-space canvas foundation:

- A canvas is a named, independently opened/closed screen-space layer.
- Panels, text, buttons and progress bars can be placed at absolute coordinates or on a responsive 0–128 reference grid.
- Nine named anchors position grid-based panels/buttons at the top, center or bottom edges.
- A panel or button can be placed to the left, right, above or below a previously declared panel/button with a fixed gap.
- `engine::resolution_mode`, the UI reference width/height and `engine::ui_scale` control viewport adaptation and global UI sizing.
- Text interpolates global CX variables while the canvas is drawn, so labels and HUD values update without rebuilding the canvas.
- Sprite/entity visibility and global screen opacity/fade are separate existing features; neither provides per-canvas-element visibility or per-element fade transitions.

These capabilities are useful, but they are not a QML-like parent/child layout model.

## What is not currently supported

The canvas element list is flat. It does not have a nested parent/child object tree. In particular, current canvas declarations do not support:

- `anchors.left: parent.left`, `anchors.fill: parent`, `anchors.centerIn: parent`, or arbitrary constraints against sibling edges;
- nested layout containers with padding, spacing, clipping and inherited coordinates;
- dynamic bindings for each element property (such as visibility, enabled state, size, color or opacity);
- per-element corner radius, opacity, visibility state or animated show/hide behavior;
- pointer capture for dragging a particular element, moving it between panels or reparenting it;
- conversion between window-pixel input, logical canvas coordinates and camera-transformed world coordinates.

Existing `visible`/`visibility` properties refer to sprites/entities, and existing screen fades affect the whole screen. Neither should be mistaken for a canvas-element property.

## Proposed direction

Prefer a **single CX language with a declarative UI substructure**, rather than a second JavaScript/QML runtime for ordinary UI work. CX should keep one variable model, one event system, one debugger/diagnostic path and one portable runtime. The canvas language could gain nested blocks and QML-inspired property syntax while continuing to use CX expressions and variables.

Illustrative only — **not current parser syntax**:

```cx
canvas "Inventory":
    panel "inventory":
        anchors.centerIn: parent
        size: (720, 480)
        radius: 14
        visible: {inventory_open}
        transition on visible:
            fade over 160 milliseconds

        panel "slots":
            anchors.fill: parent
            margins: 18
```

The precise grammar should be chosen only after the engine model and layout rules are specified. A first implementation should cover:

1. **A real element tree.** Every element has a stable ID and an optional parent. A canvas root represents the logical screen-space viewport. Siblings can target named sibling elements without relying on declaration order.
2. **Constraint anchors.** Support left/right/top/bottom edges, centers, fill, center-in and margins against parent or sibling bounds. Detect cycles and invalid references at parse/load time. Keep current absolute/grid forms as convenient shorthands.
3. **Logical coordinate spaces.** Resolve anchors in logical canvas space after viewport/reference scaling. Keep window pixels for OS pointer events and world pixels for game entities. Add explicit, tested screen-to-world conversion only when camera transforms are well-defined.
4. **Reactive CX bindings.** Bind properties to CX globals and supported expressions, for example visibility or opacity from an inventory-open variable. Update the evaluated value without writing to persistent storage every frame. Event-local values should not silently outlive their event.
5. **Visual properties and transitions.** Add corner radius, opacity, clipping, padding, gap, enabled state and per-element visibility. Provide bounded show/hide transitions. Hidden elements should stop receiving pointer hits immediately even if their fade-out remains visible until the transition completes.
6. **Pointer capture and dragging.** Hit-test visible interactive elements in z-order, capture the dragged element until release/focus loss, preserve pointer offset, and make reparenting an explicit operation. Do not confuse desktop file dropping with dragging an element inside the game.
7. **Tests before feature expansion.** Cover resize/aspect-ratio changes, nested anchors, cyclic constraints, variable updates, fade interruption, hit-testing while hidden, drag capture, focus loss, reparenting and screen/world separation.

## Relationship to the existing scripting language

Event handlers and game logic should remain ordinary CX Script:

- `on press mouse button "LEFT":` begins an interaction.
- `on mouse move:` reports the cursor and signed movement deltas.
- `on release mouse button "LEFT":` ends the interaction.
- `mouse button "LEFT" is down` can be polled from a tick handler.
- A future UI element could expose click, drag-start, drag, drag-end, enter and exit events; exact names and payloads need a separate design decision.

The layout block should describe structure and constraints. Ordinary CX Script should change shared variables and respond to events. This borrows the useful declarative part of QML without requiring a second general-purpose JavaScript VM.

## Native frameless windows are a separate feature

A frameless **desktop window** is not the same thing as a frameless in-game panel. It requires native host-window behavior: draggable titlebar regions, resizing, maximize/minimize/close controls, focus/activation and platform-specific hit-testing. If CX adds a custom titlebar, it should be a host-level feature with one documented cross-platform API and native acceptance tests on Windows, Linux and macOS. Do not promise identical behavior before those tests pass. The UI layout system can later provide the titlebar content, but it cannot replace native window integration.

## Scope recommendation

Do not add these features to v0.11.0. Finish and accept the language overhaul first. Then choose one representative game with a substantial inventory/menu HUD, identify which capabilities it actually needs, and implement the smallest reusable layout/interaction layer before building the game. This tests the UI system through a real use case without creating a second language prematurely.
