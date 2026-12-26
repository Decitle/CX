# Optional legacy Room Studio

Room Studio is an experimental, optional legacy tool retained for people who already use it. It is not part of the required CX project workflow, is not hosted on GitHub Pages, and is not the recommended long-term direction for room authoring.

The engine's canonical room format is cx-room JSON. You can edit rooms/<name>.room.json directly using the [Room data and authoring guide](room-data.md). No Studio process is needed to run a game, load a room, or use named entrances.

## Existing local tool

From the engine repository root, run:

```sh
python3 tools/room_editor_server.py --project-root /path/to/my-game
```

Then open http://127.0.0.1:8765/tools/room-editor.html. The HTML frontend uses the local Python API to read textures and rooms and save room JSON.

The current utility supports tile painting, texture scales, overlays, per-cell collision overrides, entrances, resizing, undo, load/save, and JSON export. It does not author entities, paths, triggers, animation, or complete scenes. Its UI and data model are not treated as stable engine interfaces.

## Safety and limitations

- The server binds to 127.0.0.1 (loopback) and must not be exposed to a public network.
- It writes into the selected game's rooms/ directory and reads that project's texture/collision data.
- Back up important room files before editing with this tool.
- Hosting the HTML alone on Pages would not provide the Python API or local-project access. A static browser editor would need an explicit user-selected import/export flow, which is a separate product and browser-compatibility decision.
- The current tool is preserved for compatibility, not actively expanded as the default authoring workflow.
