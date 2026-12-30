# Projects, configuration, assets, and rooms

## Basic project layout

```text
my-game/
├── config.json
├── scripts/
│   └── main.cx
├── rooms/
│   └── start.room.json
├── assets/
│   ├── app_icon.png  # optional window/taskbar icon
│   ├── textures/
│   ├── fonts/
│   └── audio/
└── tools/
```

CX discovers `.cx` files recursively under `scripts/` in stable path order. `main.cx` is a convention, not a mandatory special filename. Room files live under `rooms/`. Asset IDs are derived from asset filenames and loaded by the runtime. Keep filenames simple and consistent in case, especially when projects are moved between case-sensitive and case-insensitive filesystems. The optional `assets/app_icon.png` is used as the window/taskbar icon; set `window_icon` in `config.json` to choose another project-relative image. The built-in CX icon is used when neither is available.

## Configuration precedence

`config.json` supplies defaults for the next runtime launch. Script bootstrap statements can override settings after the project is loaded. The exact settings, accepted values, and application timing are listed in [Engine settings](engine-settings.md).

## First-run initialization

Launching the runtime against an empty project folder can create missing standard project files. Existing user files are not overwritten. Project initialization is conservative: unrelated non-empty directories should not be treated as an empty project. For CI or validation, use `cx-cli --check` because check-only mode does not create or rewrite project files.

## Room data

Rooms are portable JSON data files in the project's rooms/ directory. The cx-room JSON format is the engine's canonical room representation; a visual editor is not required. Start from an included example and edit the grid or metadata directly. The complete field contract and a minimal working example are in [Room data and authoring](room-data.md).

The runtime supports orthogonal and 2:1 oblique projection, tile textures, per-cell collision overrides, texture scales, transparent overlay layers, and named entrances. The optional assets/collision.json file defines asset-level collision defaults.

The load room command loads a room definition and creates point variables such as {entrance::hall::spawn} from its named entrances. Entering a different room unloads the previous active room definition and removes that room's generated entrance variables. To use one of those named entrances later, load the destination again before evaluating its entrance variable; alternatively, pass explicit tile coordinates with enter room "hall" at (1, 1).

Room files are validated transactionally when loaded or reloaded. The cx-cli --check command validates CX scripts only, not room JSON. Runtime tile edits such as place tile and clear tile change the room in memory and do not rewrite the JSON file.
 
## Persistent variables

Persistent global variables are stored in project files such as `variables.csv` and a compact cache. Local variables and transient variables have different lifetimes. See [variable-storage recovery](variable-storage-recovery.md) for how CX treats corrupt or interrupted writes.
