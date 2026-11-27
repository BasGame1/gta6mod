# ModLoader C11 SDK Reference (`sdk/game.h` & `sdk/native.h`)

Mods are compiled against `sdk/game.h` (`MODLOADER_API_VERSION == 1`) with `-std=c11` into `.asi` / `.dll` binaries or packaged inside `ziproot/code/` or `mods/*.asi`.


> [!WARNING]
> This document about the sdk has been AI written under human supervision due to not having time to write it, could expect some errors

## Entry Point & Security Guard

Define `#define SCRIPTS true` before including `game.h` only if the mod permits `script()` execution:

```c
#define SCRIPTS true
#include "game.h"

MOD_EXPORT void __cdecl Mod_Entry(const GameAPI *api) {
    g_api = api;
    debug(true);
}
```

Native modules may also resolve the active `GameAPI` pointer dynamically via `GetProcAddress(hProxyDll, "ModSDK_GetAPI")`.

## Enums & Signatures

### `ExecTrigger`
* `X_BOOT` (`0`) — Execute immediately at startup.
* `X_LOADASSET` (`1`) — Trigger when a resolved asset path contains `filter_arg`.
* `X_EVENT` (`2`) — Trigger when `GameEventType` matching `filter_arg` fires.
* `X_LOADCODE` (`3`) — Execute after loading another code path matching `filter_arg`.

### `GameEventType`
`EVT_START_GAME` (`0`), `EVT_DEATH` (`1`), `EVT_PICKUP` (`2`), `EVT_DROP` (`3`), `EVT_BUY` (`4`), `EVT_MONEY_DECREASE` (`5`), `EVT_MONEY_INCREASE` (`6`), `EVT_DAY_START` (`7`), `EVT_NIGHT_START` (`8`), `EVT_NPC_SPAWNED` (`9`), `EVT_CUSTOM` (`10`).

### `GameAPI` Table (`api_version == 1`)
| Field | Macro | Purpose |
| :--- | :--- | :--- |
| `load_assets(path)` | `load_assets(path)` | Registers a directory, file path, or `"virtual=target"` mapping in `hooker.c`. |
| `load_code(path, trig, filter)` | `load_code(...)` | Loads `.asi`/`.dll` (`Mod_Entry`) or `.script` immediately or on trigger. |
| `script(path, allowed)` | `script(path)` | Runs `.script` via `script_vm.c` when `SCRIPTS == true`. |
| `on_start_game(cb, ud)` | `start_game(cb, ud)` | Registers startup watchdog; returns non-zero handle. |
| `on_death(cb, ud)` | `death(cb, ud)` | Registers `EVT_DEATH` watchdog; returns handle. |
| `on_action(type, cb, ud)` | `action(type, cb, ud)` | Registers action event callback with integer/detail payload. |
| `on_env_action(type, cb, ud)` | `env_action(type, cb, ud)` | Registers environment event callback (`EVT_DAY_START`, etc.). |
| `destroy(handle)` | `destroy(handle)` | Unregisters an active watchdog handle. |
| `hook(rva_or_addr, detour, orig)` | `hook(...)` | Resolves RVA `< SizeOfImage` against `mod_get_game_module()` and attaches MinHook detour. |
| `destroy_fun(target_addr)` | `destroy_fun(addr)` | Calls `MH_DisableHook` + `MH_RemoveHook`. |
| `day()` / `night()` | `day()` / `night()` | Calls `RVA_FN_SET_TIME_OF_DAY` (`12,0,0` / `0,0,0`) and fires `EVT_DAY_START`/`EVT_NIGHT_START`. |
| `get_player_pos(&x, &y, &z)` | `g_api->get_player_pos(...)` | Calls `RVA_FN_GET_PLAYER_POS` with `_Alignas(16)` `float[4]`. |
| `money(delta)` / `tp(x,y,z)` / `spawn_npc(...)` / `spawn(...)` | same | Bound to `sdk/native.h`; log and return `false`/`0` if RVA is `0x00000000ULL`. |
| `get_fps()` / `debug(en)` / `log(msg)` | `debug(en)` | Frame-delta FPS counter, console toggle, UTF-8 logger. |

## Verified RVAs in `sdk/native.h` (`game_scarlett_master.exe`)

| Constant | RVA | Function / Global |
| :--- | :--- | :--- |
| `RVA_FN_RESOLVE_PATH` | `0x011348F0ULL` | `FUN_1411348f0`: central UTF-8 to UTF-16 path resolver |
| `RVA_FN_RDS5_READ` | `0x00F435F0ULL` | `FUN_140f435f0`: `"RDS5"` `.ttpf` container reader |
| `RVA_FN_RPF9_OPEN` | `0x00FC21C0ULL` | `FUN_140fc21c0`: `"RPF9"` `fiPackfile9` opener |
| `RVA_FN_RPF9_READ_HEADER` | `0x01FB2600ULL` | `FUN_141fb2600`: `"RPF9"` header/TOC reader |
| `RVA_FN_SET_TIME_OF_DAY` | `0x01AB9B20ULL` | `FUN_141ab9b20`: `CClock::SetTimeOfDay(h, m, s)` |
| `RVA_FN_SET_CLOCK_TIME` | `0x04EBB720ULL` | `FUN_144ebb720`: `CClock::SetTimeStruct(msTime, h, m, s, ms)` |
| `RVA_PTR_CLOCK_TIME` | `0x0AB5CDD0ULL` | `DAT_14ab5cdd0`: `CClock::ms_Time` (`int32[4]`) |
| `RVA_FN_GET_PLAYER_POS` | `0x04F93C60ULL` | `FUN_144f93c60`: `GetLocalPlayerPos(align16 float out[4])` |
| `RVA_FN_DECODE_SECTOR_POS` | `0x04DC3790ULL` | `FUN_144dc3790`: `DecodeEntitySectorVec3V(src16, out16)` |
| `RVA_PTR_PLAYER_PED` | `0x0AB56E38ULL` | `DAT_14ab56e38`: `g_LocalPlayerPed` (`CPed *`) |

## Unconfirmed / Zero-RVA Gameplay Mutators

The following `sdk/native.h` macros remain `0x00000000ULL`. Static analysis of `game_scarlett_master.exe` could not confirm any internal function with an ABI matching the `GameAPI` signatures required for safe invocation:

| Constant | Reason `0x00000000ULL` |
| :--- | :--- |
| `RVA_FN_ADD_PLAYER_MONEY` | `CStatsMgr` stat mutators use vtable dispatch + internal JOAAT stat hash; no `(int64_t delta)` wrapper found |
| `RVA_FN_TELEPORT_PLAYER` | Entity position is packed as a sector-offset `int16[4]` at `CPed+0x70`; no `(float x, float y, float z)` setter confirmed |
| `RVA_FN_SPAWN_PED` | CPed factory (`FUN_142eb0750`) is a 9-byte entity-type setter, not a `(const char*, float, float, float)` constructor |
| `RVA_FN_SPAWN_ENTITY` | Same as above — no confirmed `CEntity` creator with matching ABI |
| `RVA_PTR_PLAYER_COORDS` | Coords at `*(g_LocalPlayerPed+0x70)` are sector-encoded `float+int16` pairs, not plain world-space floats |

Calls via `GameAPI.money`, `.tp`, `.spawn_npc`, `.spawn` with zero RVAs log a notice and return `false`/`0` without crashing.

## `"signatures"` Self-Hash Specification

Mod zip manifests must include a `"signatures"` block. For the `"mod.json"` self-entry the SHA-256 is computed over the manifest bytes with the 64-character `"hash"` field value replaced by 64 `'0'` characters before hashing, then the zeros are replaced back with the resulting hex digest. See `docs/mods.md §5` for the full signing recipe and `src/modzip.c:verify_zip_signatures()` for the verifier implementation.
