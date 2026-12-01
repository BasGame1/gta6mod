# Internal Architecture

This document describes the structure of the standalone `patcher` binary, the embedded proxy DLL (`src/`), and the C11 mod SDK (`sdk/`).

## Layout

    mods/
    ├── Makefile              # Builds gen/template_proxy.dll -> gen/embedded_dll.h -> patcher, rpf_tool, gen/example_mod.asi
    ├── bin.c                 # Self-contained CLI installer and PE export table (.edata) builder
    ├── stub.def              # Base export definition (ModLoader_InitStub, ModSDK_GetAPI)
    ├── tools/
    │   └── rpf_tool.c        # CLI inspector/header dumper for RDS5 (.ttpf) and RPF9 (.rpf) containers
    ├── src/
    │   ├── modloader.h       # Internal declarations and #define VERSION 1
    │   ├── logo.c            # ASCII banner printed by patcher and debug console
    │   ├── dllmain.c         # DllMain, ModSDK_GetAPI, bounds-checked resolve_rva(), and GameAPI implementation
    │   ├── hooker.c          # AOB scanner, FUN_1411348f0 path redirector, load_order.txt & MinHook detours
    │   ├── logger.c          # Win32 UTF-16 file logger (modloader.log)
    │   ├── events.c          # Event watchdogs and code trigger loader (X_BOOT/X_LOADASSET/X_EVENT/X_LOADCODE)
    │   ├── modzip.c          # ISO C11 ZIP/DEFLATE mod package extractor, SHA-256 verifier, and folder router
    │   ├── script_vm.c       # Sandboxed .script command interpreter
    │   ├── console.c         # Live interactive Win32 debug console and title-bar telemetry HUD
    │   ├── menu.c            # GTA V-style MDK Mod Menu (dynamic user32/gdi32 + console fallback)
    │   └── texmap.c          # O(log N) MDKT texture index reader and runtime override mapper
    └── sdk/
        ├── game.h            # Portable flat C ABI (GameAPI, MODLOADER_API_VERSION, SCRIPTS guard)
        ├── native.h          # Game native RVAs (RVA_FN_SET_TIME_OF_DAY, RVA_FN_GET_PLAYER_POS, RVA_PTR_PLAYER_PED, etc.)
        └── example/test.c    # Example mod built to gen/example_mod.asi

## Core Components

### `src/modloader.h` & `src/logo.c`
* Defines `#define VERSION 1` and `void logo(void)`.
* Compiled into both `patcher` (`bin.c`) and `gen/template_proxy.dll` so both display the startup banner and version.

### `src/dllmain.c`
* Exports `ModLoader_InitStub` and `ModSDK_GetAPI()` returning `&g_exposed_api` (`api_version = VERSION`).
* Resolves `"PXFW01"` `.edata` jump-table forwarder slots from `<name>_orig.dll` and locates the `mods/` root (`CWD`, `G:\`, or `VICTORY_GAME_DIR`).
* Implements the full `GameAPI` vtable wired to `hooker.c`, `events.c`, `script_vm.c`, `console.c`, `logger.c`, and `sdk/native.h`.
* On `DLL_PROCESS_ATTACH`, resolves forwarders, initializes `modloader.log`, installs the `FUN_1411348f0` hook, and launches a boot worker thread to process `mods/*.zip`, load `mods/*.asi`, and fire `EVT_START_GAME`.
* On `DLL_PROCESS_DETACH`, closes the debug console, uninitializes MinHook detours, and closes `modloader.log`.

### `src/hooker.c`
* **`find_pattern()`:** Scans `GetModuleHandleW(NULL)` and then `EnumProcessModules()` via `VirtualQuery()` for `TARGET_AOB` (`FUN_1411348f0`) and binds `mod_set_game_module()`.
* **`Detour_ResolvePath()`:** Resolves `outWidePath` via `Original_ResolvePath()`, then checks dynamic `load_assets()` mappings, `mods/load_order.txt` priority directories, and `mods/<basename>` before notifying `X_LOADASSET` triggers.
* **`hook_add_detour()` / `hook_remove_detour()`:** Backs `GameAPI.hook` and `GameAPI.destroy_fun` via `MH_CreateHook` + `MH_EnableHook` and `MH_DisableHook` + `MH_RemoveHook`.

### `src/modzip.c`, `src/events.c` & `src/script_vm.c`
* `modzip.c` extracts `mods/*.zip` packages (Stored and RFC-1951 Deflate) into `mods/_cache/<mod>/`, parses the root JSON manifest (`name`, `id`, `author`, `permissions`, `modassets/` links), and enforces `load_assets`, `load_scripts`, and `load_code` permissions across `modassets/`, `assets/`, `script/`, `code/`, `3d/`, and `custom/`.
* `events.c` manages up to 256 active event watchdogs (`on_start_game`, `on_death`, `on_action`, `on_env_action`, `destroy`) and deferred `load_code()` triggers (`X_BOOT`, `X_LOADASSET`, `X_EVENT`, `X_LOADCODE`).
* `script_vm.c` runs `.script` files only when the caller sets `#define SCRIPTS true`, the ZIP manifest grants `load_scripts`, or commands run via the live debug console (`echo`, `day`, `night`, `pos`, `fps`, etc.).

### `src/console.c`
* Reuses an attached CUI console (such as VIctory) or calls `AllocConsole()` on GUI targets, synchronously prints `logo()` and `VERSION`, updates the window title with live FPS/player coordinates (`debug_update_telemetry_title()`), and dispatches interactive commands to `vm_exec_command()`.

### `bin.c`
* Prints `logo()` and `GTALoader Patcher v<VERSION>`.
* Embeds `gen/embedded_dll.h` (`gen_template_proxy_dll[]`) with zero runtime dependencies.
* Parses target DLL exports (`read_pe_exports()`), preserves `ModSDK_GetAPI`'s local RVA from the template DLL, emits executable x64 indirect jump thunks (`FF 25 <disp32>`) outside `ExportDir.Size` alongside a `"PXFW01"` metadata block, and appends `.edata` (`0xE0000060`) to forward original calls to `<name>_orig.dll`.

## Building from Source

Requires `gcc`, `x86_64-w64-mingw32-gcc`, `xxd`, and `git` (Linux) or MSYS2/MinGW-w64 (Windows):

    make clean && make

All generated artifacts (`template_proxy.dll`, `embedded_dll.h`, `example_mod.asi`) are placed in `gen/`.
