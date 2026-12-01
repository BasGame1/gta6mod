# ModLoader Usage & Mod Creation Guide

This guide covers installing the mod loader onto a target DLL, creating file-replacement mods, writing C11 `.asi` mods using `sdk/game.h`, and using the live debug console.

## 1. Installing the ModLoader

Run the standalone `patcher` binary and pass the path to a non-system DLL inside the game's root directory (next to `game_scarlett_master.exe`).

### Recommended Target DLLs
* `amd_fidelityfx_loader_xbox.dll` (Primary recommendation)
* `libHttpClient.GDK.dll` (Alternative if the first DLL is unused in your launch configuration)

*(Avoid patching MSVC runtime DLLs like `msvcp140.dll` or `concrt140.dll`, as the loader relies on standard runtime initialization.)*

### Installation Command
On Linux:

    ./patcher "/path/to/game/amd_fidelityfx_loader_xbox.dll"

On Windows:

    patcher.exe "C:\Path\To\Game\amd_fidelityfx_loader_xbox.dll"

### What Happens on Installation
1. Prints the ASCII `logo()` banner and `GTALoader Patcher v1` (`VERSION`).
2. Backs up the original DLL to `<name>_orig.dll` (preserving any existing backup).
3. Installs the proxy mod loader DLL with all original exports forwarded to `_orig.dll` and preserves the local `ModSDK_GetAPI` export.
4. Creates a `mods/` directory in the same folder.

## 2. File & Asset Replacement (`mods/` & `load_order.txt`)

On launch, `modloader.log` records every file and archive path resolved by `FUN_1411348f0`:

    [Init] ModLoader attached.
    [OK] Hooked FUN_1411348f0.
    [Resolve] D:\Game\common.rpf
      -> Redirected: D:\Game\mods\common.rpf

Override resolution order:
1. Dynamic paths registered via `load_assets(path)` (supports `"mods/my_mod/file.rpf"`, `"virtual.rpf=mods/my_mod/override.rpf"`, or directory paths).
2. Priority subdirectories listed one per line in `mods/load_order.txt`.
3. Default fallback `mods/<basename>`.

> [!TIP]
> Keep the game path short (under ~220 chars): the engine allocates a 256-`WCHAR` path buffer, so redirects exceeding 254 characters are safely skipped.

## 3. Creating C11 `.asi` Mods (`sdk/game.h`)

Compile native mods against `sdk/game.h` (`MODLOADER_API_VERSION == 1`) into `.asi` DLLs and place them in `mods/`:

```c
#define SCRIPTS true
#include "game.h"

MOD_EXPORT void __cdecl Mod_Entry(const GameAPI *api) {
    g_api = api;
    debug(true);
    load_assets("mods/my_mod/custom_car.rpf");
    script("mods/my_mod/startup.script");
}
```

### Key `GameAPI` Functions
* **Assets & Code:** `load_assets(path)`, `load_code(path, trigger, filter_arg)` (`X_BOOT`, `X_LOADASSET`, `X_EVENT`, `X_LOADCODE`), `script(path)` (blocked unless `#define SCRIPTS true` is set before `#include "game.h"`).
* **Events & Watchdogs:** `start_game(cb, ud)`, `death(cb, ud)`, `action(type, cb, ud)`, `env_action(type, cb, ud)`, `destroy(handle)`.
* **Hooking:** `hook(rva_or_addr, detour_fn, &original_fn)`, `destroy_fun(target_addr)`.
* **Gameplay & Telemetry:** `day()`, `night()`, `money(delta)`, `tp(x, y, z)`, `spawn_npc(model, x, y, z)`, `spawn(item, x, y, z)`, `get_player_pos(&x, &y, &z)`, `get_fps()`, `log(msg)`, `debug(enable)`.

*(Gameplay functions resolve RVAs from `sdk/native.h` with `GetModuleInformation().SizeOfImage` bounds validation: `day`/`night` target `RVA_FN_SET_TIME_OF_DAY` [`0x01AB9B20ULL`] and `get_player_pos` targets `RVA_FN_GET_PLAYER_POS` [`0x04F93C60ULL`]; unconfirmed `0x00000000ULL` mutators safely log a notice and return `false` / `0` without crashing.)*

Build the included example (`sdk/example/test.c` -> `gen/example_mod.asi`) via:

    make

## 4. GTA-Style Mod Menu & Live Debug Console

Press **`F4`** or **`Insert`** to toggle the GTA V-style **MDK Mod Menu** overlay (`Up`/`Down` or `Numpad 8/2` to navigate, `Enter`/`Numpad 5` to select, `Backspace`/`Numpad 0` to go back). On headless/HLE hosts without `user32.dll`/`gdi32.dll`, type `menu` in the debug console.

Calling `debug(true)` opens an interactive Win32 console displaying `logo()`, `VERSION`, and a live FPS/position title-bar HUD. Supported commands:

* `menu` — Toggle MDK Mod Menu
* `tex_find <name|0xhash>` — O(log N) texture container lookup in `mods/texture_map.idx`
* `tex_map <name|0xhash> <path>` — Map/override a texture to a replacement file
* `day` / `night` — Set time of day
* `money <delta>` — Adjust player cash
* `tp <x> <y> <z>` — Teleport player
* `spawn_npc <id> <x> <y> <z>` / `spawn <id> <x> <y> <z>` — Spawn ped/entity
* `load_assets <path>` — Register dynamic asset override
* `death` — Trigger `EVT_DEATH` watchdogs
* `script <path>` — Execute a `.script` command file
* `echo <text>` — Print a message to the console and `modloader.log`
* `pos` / `fps` — Print player coordinates / FPS
* `logo` / `info` / `help` — Print banner, `VERSION`, or command list

## 5. `.zip` Mod Package Format (`mods/*.zip`)

Place packaged `.zip` mods directly inside `mods/` (unpacked into `mods/_cache/<mod>/`):

```
my_mod.zip
├── mod.json            # Mod manifest: name, id, author, permissions, modassets links
├── modassets/          # Icon and metadata files referenced by mod.json
├── assets/             # Game asset replacements (requires permissions.load_assets)
├── script/             # .script files executed in console (requires permissions.load_scripts)
├── code/               # Compiled .asi/.dll plugins (requires permissions.load_code)
├── 3d/                 # 3D mesh/model asset overrides (requires permissions.load_assets)
└── custom/             # Unclassified custom files
```

Example `mod.json` (with required `"signatures"` block):

```json
{
  "name": "Hello World Test Mod",
  "id": "hello_world_mod",
  "author": "gtaloader",
  "version": "1.0.0",
  "permissions": {
    "load_assets": true,
    "load_scripts": true,
    "load_code": true
  },
  "icon": "modassets/icon.png",
  "modassets": {
    "icon": "modassets/icon.png"
  },
  "signatures": [
    { "name": "script/hello.script",      "size": 42,   "hash": "<sha256-hex>" },
    { "name": "assets/readme_asset.txt",  "size": 18,   "hash": "<sha256-hex>" },
    { "name": "mod.json",                 "size": 1374, "hash": "<sha256-hex>" }
  ]
}
```

### `"signatures"` Requirement

Every `.zip` mod **must** include a `"signatures"` JSON array listing every file inside the zip. Without it the loader rejects the package before writing anything to disk.

Each entry:
```json
{ "name": "<path-with-forward-slashes>", "size": <uncompressed-byte-count>, "hash": "<64-char-lower-hex-sha256>" }
```

Rules:
1. **All entries** in the zip must appear in `"signatures"` and vice versa. Extra or missing files cause rejection.
2. **`"mod.json"` self-hash**: The `"hash"` for `"mod.json"` is computed over the manifest bytes with the 64-character hash field replaced by 64 `'0'` characters. No other fields are modified.
3. **`"size"`** is the uncompressed byte length.
4. The comparison is case-insensitive; path separators are normalised to `/`.

Use `gen/sign_zip.py` (or the Python snippet below) to sign a zip:

```python
import hashlib, json, zipfile

ZERO = "0" * 64

with zipfile.ZipFile("my_mod.zip", "r") as z:
    files = {i.filename: z.read(i.filename) for i in z.infolist() if not i.is_dir()}

sigs = []
for name, data in sorted(files.items()):
    if name == "mod.json":
        continue
    sigs.append({"name": name, "size": len(data), "hash": hashlib.sha256(data).hexdigest()})

manifest = json.loads(files["mod.json"])
manifest["signatures"] = sigs + [{"name": "mod.json", "size": 0, "hash": ZERO}]

for _ in range(4):   # stabilize size digits
    draft = json.dumps(manifest, indent=2).encode()
    manifest["signatures"][-1]["size"] = len(draft)

manifest_hash = hashlib.sha256(draft).hexdigest()
files["mod.json"] = draft.replace(ZERO.encode(), manifest_hash.encode(), 1)

with zipfile.ZipFile("my_mod_signed.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for name, data in files.items():
        z.writestr(name, data)
```

## 6. Container Inspection & Texture Map (`rpf_tool` & `mods/texture_map.idx`)

Inspect `"RDS5"` (`.ttpf`) DirectStorage containers or `"RPF9"` (`.rpf`) archives from the command line:

    ./rpf_tool inspect path/to/script.rpf
    ./rpf_tool list path/to/peds_loose.ttpf 25
    ./rpf_tool dump-header path/to/script.rpf header.bin

Build an O(log N) binary texture index (`texture_map.idx`) across all `data/ttdb/**/*.ttpf` (`ETPF`) databases so mods and devs can look up or override any texture without scanning 350k+ entries:

    ./rpf_tool tex-index /path/to/game gen/texture_map.idx
    ./rpf_tool tex-find gen/texture_map.idx 0x62DBE4EA
    cp gen/texture_map.idx /path/to/game/mods/

Map overrides declaratively in `mods/textures/map.txt` (`<name_or_0xhash>=<replacement_path>`), or at runtime via `tex_map` in the debug console.
