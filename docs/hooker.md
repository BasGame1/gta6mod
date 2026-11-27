# How the ModLoader Hooks Into the Game

> [!IMPORTANT]
> Built around the Xbox Scarlett (`game_scarlett_master.exe`) version of the game, while remaining compatible with any PE/x64 game DLL.

This document explains the injection and runtime hooking architecture used to intercept file/archive loading and attach mod detours in `game_scarlett_master.exe` without modifying the game executable.

## Entry Point

Instead of using an external process injector, the mod loader disguises itself as a legitimate non-system DLL loaded by the game at startup (such as `amd_fidelityfx_loader_xbox.dll` [5 exports], `amd_fidelityfx_upscaler_xbox.dll` [5], `XboxBvhBuilder.dll` [12], `XCurl.dll` [61], `Bink2Scarlett.dll` [74], or `libHttpClient.GDK.dll` [129]).

1. **Backup:** The original DLL is renamed to `<name>_orig.dll` (e.g., `amd_fidelityfx_loader_xbox_orig.dll`).
2. **Replacement:** Our compiled proxy DLL takes the original filename (`amd_fidelityfx_loader_xbox.dll`).
3. **Export Forwarding (`.edata` Stubs) & SDK Export:** When the loader maps `game_scarlett_master.exe` into memory, our `.edata` export directory maps every original symbol to an executable x64 indirect jump stub (`FF 25 <disp32>`, stored outside `ExportDir.Size`) resolved dynamically at `DLL_PROCESS_ATTACH` from `<name>_orig.dll`, alongside the local `ModSDK_GetAPI` export so `.asi`/`.dll` mods can query `GameAPI` regardless of which DLL or runner (`victory`) was used.

## Target Path Resolver

Static analysis of `game_scarlett_master.exe` revealed that `"RDS5"` (`0x35534452`) `.ttpf` container reads (`FUN_140f435f0`), `"RPF9"` (`0x52504639`) `.rpf` archive mounts (`FUN_140fc21c0`, `FUN_141fb2600`), DirectStorage mounts (`FUN_1428c8be0`, `FUN_1428c9cd0`, `FUN_1428c9460`), and loose file reads route their paths through a single central UTF-8 to UTF-16 conversion routine before `GetFileAttributesW` / `CreateFileW`:

```c
LPWSTR __fastcall FUN_1411348f0(LPWSTR outWidePath, const char *inUtf8Path);
```

## Bypassing ASLR via Multi-Module AOB Scanning

Because ASLR shifts base addresses and compatibility runners (such as VIctory) map `game_scarlett_master.exe` as an in-process module rather than the process EXE, `hook_install()` checks `GetModuleHandleW(NULL)` first and then enumerates loaded modules via `EnumProcessModules()` + `VirtualQuery()` to locate the 20-byte machine code prologue of `FUN_1411348f0` and cache the resolved game module handle:

    56 57 48 81 EC 38 01 00 00 48 8D 7C 24 30 48 89 CE 48 89 F9

## MinHook & Multi-Mod Redirect Resolution

Once `find_pattern()` locates `FUN_1411348f0` in RAM, MinHook installs a trampoline (`Original_ResolvePath`) and routes calls through `Detour_ResolvePath`:

1. Calls `Original_ResolvePath(outWidePath, inUtf8Path)` so the engine populates `outWidePath`.
2. Logs `[Resolve] <outWidePath>` to `modloader.log`.
3. Resolves overrides in priority order:
   - Dynamic virtual-to-modded mappings registered at runtime via `GameAPI.load_assets(path)` (supports `"mods/my_mod/file.rpf"`, `"virtual.rpf=mods/my_mod/override.rpf"`, or directory paths).
   - Priority directories listed in `mods/load_order.txt` (`mods/<dir>/<basename>`).
   - Default fallback `mods/<basename>`.
4. If the replacement file exists and its `GetFullPathNameW()` path is `< 255` characters, overwrites `outWidePath` in place and notifies any pending `X_LOADASSET` code triggers.

## General Runtime Detours (`hook` / `destroy_fun`)

Mods can install and remove arbitrary MinHook detours via `GameAPI`:
- `hook(rva_or_addr, detour_fn, &original_fn)`: Automatically resolves RVAs `< SizeOfImage` against the game module base (or uses absolute addresses directly), then calls `MH_CreateHook` + `MH_EnableHook`.
- `destroy_fun(target_addr)`: Calls `MH_DisableHook` + `MH_RemoveHook` to cleanly detach a mod detour.
