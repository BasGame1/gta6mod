<h1 align="center">
  <br>
  <a>
  <img src="assets/logo.svg" alt="Leonida" width="500">
</a>
</h1>
<h2 align="center"> <br>

  ![microsoft](https://www.readmecodegen.com/api/social-icon?name=microsoft&size=32)
  ![python](https://www.readmecodegen.com/api/social-icon?name=python&size=32&color=%2310b981)
  ![linux](https://www.readmecodegen.com/api/social-icon?name=linux&size=32)
  ![xbox](https://www.readmecodegen.com/api/social-icon?name=xbox&size=32)
  ![rockstargames](https://www.readmecodegen.com/api/social-icon?name=rockstargames&size=32)
</h2>
<h4 align="center">MDK (Mods Development Kit) — Cross-platform ISO C11 DLL-Proxy Mod Loader, ZIP Mod Package Runtime, GTA-style Mod Menu, and Native SDK for GTA VI (Xbox Scarlett)
</h4>

### Features
- **Multiples languages support**: The mods code can be packed in `.exe`, `.dll`, `.asi` and `.jar` with these languages:
  * Java/Kotlin
  * **C (recommended)**
  * C++/C# 
  * Assembly (why you would?, idk but you can)
  * Rust
> [!IMPORTANT]
> These are the languages thought for compatibility, but any other that can import the header file and work with it will work too. In case you do that and it works please report it to be added to the list

- **Standalone PE Proxy Patcher (`patcher`)**: Backs up any target DLL to `<name>_orig.dll`, builds executable `.edata` x64 jump stubs + `"PXFW01"` metadata (compatible with both Windows loader and VIctory), and preserves `ModSDK_GetAPI`.
- **Virtual Asset Redirector (`mods/`)**: AOB-hooks `FUN_1411348f0` via MinHook with priority resolution (`load_assets()`, `mods/load_order.txt`, `mods/<file>`).
- **`.zip` Mod Package Loader (`mods/*.zip`)**: Built-in PKZIP + RFC-1951 DEFLATE extractor with SHA-256 `"signatures"` verification (`mod.json`), permission gating (`load_assets`, `load_scripts`, `load_code`), `modassets/` link checks, and structured folders (`modassets/`, `assets/`, `script/`, `code/`, `3d/`, `custom/`).
- **GTA V-style Mod Menu (`F4` / `Insert` / `menu`)**: Topmost Win32 overlay (`user32`/`gdi32` resolved dynamically so VIctory HLE stays crash-free) with console fallback.
- **C11 Native MDK SDK (`sdk/game.h`, `sdk/native.h`)**: Flat C `GameAPI` ABI (`api_version == 1`), event watchdogs, sandboxed `.script` interpreter (`#define SCRIPTS true`), and interactive debug console.
- **Container CLI (`rpf_tool`)**: Inspects `"RDS5"` (`.ttpf`) and `"RPF9"` (`.rpf`) archive headers.

### Quick Start
```bash
# Build host tools (patcher, rpf_tool), proxy DLL (gen/template_proxy.dll), and gen/example_mod.asi
make clean && make

# Install onto a non-CRT game DLL (e.g., amd_fidelityfx_loader_xbox.dll)
./patcher /path/to/game/amd_fidelityfx_loader_xbox.dll

# Drop packaged .zip mods or .asi mods into /path/to/game/mods/
cp gen/hello_world_mod.zip /path/to/game/mods/
```

### Documentation
- How it hooks into the game: [hooker](docs/hooker.md)
- Internal architecture and components: [internal](docs/internal.md)
- Installing, packaging `.zip` mods, and using the console: [mods](docs/mods.md)
- C11 `GameAPI` & `sdk/native.h` reference: [sdk](docs/sdk.md)
