# Loader and pacther (user side)

the mdk injects into `game_scarlett_master.exe` by replacing a non critica game DLL with a self contained proxy DLL that forwards all original exports to `<name>_orig.dll`.

## Installing MDK onto a Game Directory

```bash
# Linux
./patcher /path/to/file.dll

# Windows
patcher.exe "C:\Path\To\file.dll"
```

Recommended target DLLs:
- `amd_fidelityfx_loader_xbox.dll` (the one tested on)
- `libHttpClient.GDK.dll`

Avoid MSVC runtime DLLs (`msvcp140.dll`, `concrt140.dll`).

### What `patcher` Does
1. Backs up `<name>.dll` to `<name>_orig.dll` (never overwrites an existing `_orig.dll`).
2. Reads the target DLL export directory (`read_pe_exports()`).
3. Writes `gen_template_proxy_dll[]` (`gen/template_proxy.dll`) as `<name>.dll`.
4. Appends an `.edata` section (`0xE0000060`) containing:
   - Executable x64 indirect jump thunks (`FF 25 <disp32>`) for every original export, placed outside `ExportDir.Size` so Windows/VIctory do not mistake them for string forwarders.
   - `"PXFW01"` metadata block storing the `<name>_orig.dll` path and slot RVAs.
   - Preserved local export `ModSDK_GetAPI` (plus `ModLoader_InitStub`).
5. Creates `mods/` in the target directory.

## Runtime Initialization (`src/dllmain.c`)

On `DLL_PROCESS_ATTACH`:
1. `mod_init_paths(hinstDLL)` resolves the `mods/` root in priority order:
   1. Local `mods/` in CWD
   2. Directory of `GetModuleFileNameW(hinstDLL)` (Wine/Windows real host path)
   3. `%THE GAME DIR%\mods`
   4. Virtual `G:\mods`
2. `resolve_proxy_forwards(hinstDLL)` parses `"PXFW01"`, loads `<name>_orig.dll`, and populates all `FF 25` jump slots.
3. `log_init()` opens `modloader.log` (UTF-16LE) and writes `[Init] MDK (Mods Development Kit) attached.`.
4. `hook_install()` hooks `FUN_1411348f0` via MinHook (`src/hooker.c`).
5. `menu_init()` starts the GTA-style Mod Menu thread (`src/menu.c`).
6. `boot_mods_worker()` runs `texmap_init()`, `modzip_boot_packages()`, `code_notify_boot_dir()`, and fires `EVT_START_GAME`.
