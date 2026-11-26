# How the ModLoader Hooks Into the Game

> [!IMPORTANT]
> This project has been build around the XBOX version of the game, but it should work with any dll of any version

This document explains the injection and runtime hooking architecture used to intercept file and archive loading in `game_scarlett_master.exe` without modifying the original game executable [totally sure].

## Entry Point:

Instead of using an external process injector, the mod loader disguises itself as a legitimate non-system DLL loaded by the game at startup (such as `amd_fidelityfx_loader_xbox.dll` or `libHttpClient.GDK.dll`) [sure].

1. **Backup:** The original DLL is renamed to `<name>_orig.dll` (e.g., `amd_fidelityfx_loader_xbox_orig.dll`) [sure].
2. **Replacement:** Our compiled proxy DLL takes the original filename (`amd_fidelityfx_loader_xbox.dll`) [sure].
3. **Export Forwarding (`.edata`):** When the Windows/GDK loader maps `game_scarlett_master.exe` into memory, it loads our proxy DLL and resolves all imported functions through a custom `.edata` export section. Every export entry is a forwarder string (`ExportName -> amd_fidelityfx_loader_xbox_orig.ExportName`), so the Windows loader transparently routes legitimate graphics/network calls to the original library while executing our `DllMain` immediately on `DLL_PROCESS_ATTACH` [sure].

## Target Function:

Static analysis of `game_scarlett_master.exe` revealed that both archive mounts (`.rpf` / `"RDS5"` containers via `FUN_140f435f0`, `FUN_1428c8be0`, and `FUN_1428c9cd0`) and individual loose file reads (`FUN_141b98040`) route their paths through a single central conversion routine before calling `GetFileAttributesW` or `CreateFileW` [sure]:

```c
LPWSTR __fastcall FUN_1411348f0(LPWSTR outWidePath, const char *inUtf8Path);
```
## Bypassing ASLR via AOB Scanning

Because Address Space Layout Randomization (ASLR) shifts the base address of `game_scarlett_master.exe` on every launch, hardcoded addresses like `0x1411348f0` cannot be used directly.

On `DLL_PROCESS_ATTACH`, `hook_install()` queries the live base address and image size of the main module using `GetModuleInformation` and scans `.text` memory for the unique 20 byte machine code prologue of `FUN_1411348f0`:

    56 57 48 81 EC 38 01 00 00 48 8D 7C 24 30 48 89 CE 48 89 F9

>[!IMPORTANT]
> The scan stops right before the `E8` relative `CALL` instruction so minor binary patches do not break pattern matching.)*

## MinHook

Once `find_pattern()` locates the live address of `FUN_1411348f0` in RAM:

1. **Trampoline Allocation:** MinHook allocates an executable memory page near the target function and copies the overwritten prologue instructions into it (`Original_ResolvePath`).
2. **Detour Patch:** MinHook overwrites the first bytes of `FUN_1411348f0` with an unconditional `JMP` pointing to `Detour_ResolvePath`.
3. **Execution Flow:**
   Game calls FUN_1411348f0(outBuf, utf8Path)
     -> Jumps to Detour_ResolvePath(outBuf, utf8Path)
          -> Calls Original_ResolvePath(outBuf, utf8Path) (populates outBuf)
          -> Logs resolved path to modloader.log
          -> Checks if mods/<filename> exists on disk
          -> Overwrites outBuf with absolute path to mods/<filename> if found
