# Script support

This mdk script VM (`src/script_vm.c`) executes line-oriented `.script`, `.gtavi` (recommended) or `.gtascript` files and interactive debug console commands (`src/console.c`).

## Security

Script execution from native `.asi`/`.dll` mods is blocked unless the mod explicitly enables it before including `sdk/game.h`:

```c
#define SCRIPTS true
#include "game.h"

MOD_EXPORT void __cdecl Mod_Entry(const GameAPI *api) {
    g_api = api;
    script("mods/my_mod/startup.gtavi");
}
```

When packaged in a `.zip` mod (`mods/*.zip`), `.script` files inside `script/` are executed automatically only if `"permissions": { "load_scripts": true }` is set in `mod.json` and `"signatures"` verification passes.

## `.script` Syntax

- One command per line (`max 511` chars).
- Blank lines and lines starting with `#` or `;` are ignored.
- `\r` and `\n` line endings are both supported.

Example `script/hello.script`:

```text
# Startup script
echo hello world
day
pos
fps
```

## Supported Commands

| Command | Arguments | Behavior |
| :--- | :--- | :--- |
| `menu` | none | Toggles the GTA V-style MDK Mod Menu (`menu_toggle()`). |
| `tex_find` | `<name\|0xhash>` | Binary-searches `mods/texture_map.idx` and overrides for container + entry index. |
| `tex_map` | `<name\|0xhash> <path>` | Registers a runtime texture override in `src/texmap.c`. |
| `day` | none | Sets time of day to `12:00:00` via `RVA_FN_SET_TIME_OF_DAY`. |
| `night` | none | Sets time of day to `00:00:00` via `RVA_FN_SET_TIME_OF_DAY`. |
| `money` | `<delta>` | Calls `GameAPI.money(delta)` (logs notice if `RVA_FN_ADD_PLAYER_MONEY == 0`). |
| `tp` | `<x> <y> <z>` | Calls `GameAPI.tp(x, y, z)` (logs notice if `RVA_FN_TELEPORT_PLAYER == 0`). |
| `spawn_npc` | `<id> <x> <y> <z>` | Calls `GameAPI.spawn_npc(...)` (logs notice if `RVA_FN_SPAWN_PED == 0`). |
| `spawn` | `<id> <x> <y> <z>` | Calls `GameAPI.spawn(...)` (logs notice if `RVA_FN_SPAWN_ENTITY == 0`). |
| `load_assets` | `<path>` | Registers an asset file, folder, or `virtual=target` mapping in `hooker.c`. |
| `death` | none | Fires `EVT_DEATH` event watchdogs. |
| `script` | `<path>` | Executes another `.script` file. |
| `echo` / `print` / `log` / `say` | `<text>` | Prints `<text>` to stdout and writes it to `modloader.log`. |
| `pos` | none | Prints player world coordinates from `RVA_FN_GET_PLAYER_POS`. |
| `fps` | none | Prints current frame-delta FPS. |
| `logo` | none | Prints the MDK ASCII banner. |
| `info` | none | Prints `logo()`, `MDK - MODS DEVELOPMENT KIT`, and `VERSION`. |
| `help` | none | Lists all supported commands. |
