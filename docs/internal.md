# Code

This document describes the structure of the standalone `patcher` binary and the embedded proxy DLL (`src/`).

## Layout

    modloader/
    ├── Makefile          # Two-stage build: compiles template DLL -> embeds header -> builds patcher
    ├── patcher.c         # Self-contained CLI installer and PE export table builder
    ├── stub.def      # Minimal export definition for building `template_proxy.dll`
    └── src/
        ├── modloader.h   # Shared internal API between DLL modules
        ├── dllmain.c    # Windows DLL entry point (DllMain)
        ├── hook.c        # AOB memory scanner and MinHook path detour
        └── logger.c      # Win32 UTF-16 file logger (modloader.log)       
## C files of the project

### `src/dll_main.c`
* Exports a dummy symbol (`ModLoader_InitStub`) so the linker generates a valid PE header layout when building `template_proxy.dll`.
* On `DLL_PROCESS_ATTACH`, calls `DisableThreadLibraryCalls()` to suppress thread creation notifications, initializes `modloader.log`, and synchronously calls `hook_install()` so even the earliest boot assets are intercepted.
* On `DLL_PROCESS_DETACH`, removes the MinHook trampoline and closes the log handle.

### `src/hook.c`
* **`find_pattern()`:** Uses `GetModuleHandleW(NULL)` and `GetModuleInformation()` to scan the executable's loaded memory range for `TARGET_AOB`.
* **`Detour_ResolvePath()`:**
  1. Invokes `Original_ResolvePath(outWidePath, inUtf8Path)` so the engine resolves virtual prefixes into a standard Win32 wide path.
  2. Extracts the base filename (`basename_w()`) and checks `mods\<filename>` via `GetFileAttributesW()`.
  3. If the modded file exists and its `GetFullPathNameW()` length fits within the caller's 256-`WCHAR` stack buffer (`< 255` characters), overwrites `outWidePath` in place.

### `src/logger.c`
* Uses raw Win32 `CreateFileW` (`FILE_APPEND_DATA`) and `WriteFile` instead of C stdio streams to avoid CRT initialization locks during `DllMain`.

## `patcher.c`

`patcher.c` compiles into a single binary with zero runtime dependencies (no external compilers, scripts, or source folders required).

1. **Embedded Payload (`src/embedded_dll.h`):** At build time, `Makefile` compiles `src/*.c` and `minhook` into `template_proxy.dll`, then converts it via `xxd -i` into a C byte array (`template_proxy_dll[]`) compiled directly into `patcher`.
2. **PE Export Reader (`read_pe_exports()`):** Parses the target DLL's DOS header (`0x3C`), PE File Header, Optional Header (`PE32` vs `PE32+`), and Section Table to translate the Export Directory RVA into raw file offsets, extracting all function names and ordinals.
3. **Dynamic `.edata` Builder (`write_patched_proxy_dll()`):**
   * Copies `template_proxy_dll[]` into a new buffer aligned to the PE `SectionAlignment` and `FileAlignment`.
   * Constructs a complete `IMAGE_EXPORT_DIRECTORY`, Export Address Table (EAT), Name Pointer Table (NPT), and Ordinal Table inside a newly appended `.edata` section.
   * Sets each EAT entry's RVA to point inside the `.edata` section to an ASCII forwarder string (`<target>_orig.<FunctionName>`), which instructs the Windows PE loader to forward calls automatically.
   * Updates `NumberOfSections`, `SizeOfImage`, and the Export Data Directory entry (`DataDirectory[0]`) before writing the final DLL to disk.

## Building from Source

### Linux (Cross-compiling for Windows x64)
Requires `gcc`, `x86_64-w64-mingw32-gcc`, `xxd`, and `git`:

    make

### Windows (MSYS2 / MinGW-w64)
Requires `gcc`, `xxd` (or `vim` tools), and `git`:

    make
