# ModLoader Usage & Mod Creation Guide

This guide covers installing the mod loader onto a target DLL and creating file-replacement mods for the game.

## 1. Installing the ModLoader

Run the standalone `patcher` binary and pass the path to a non-system DLL inside the game's root directory (next to `game_scarlett_master.exe`).

### Recommended Target DLLs
* `amd_fidelityfx_loader_xbox.dll` (Primary recommendation)
* `libHttpClient.GDK.dll` (Alternative if the first DLL is unused in your launch configuration)

*(Avoid patching MSVC runtime DLLs like `msvcp140.dll` or `concrt140.dll`, as the loader itself relies on standard runtime initialization.)*

### Installation Command
On Linux:

    ./patcher "/path/to/game/amd_fidelityfx_loader_xbox.dll"

On Windows:

    patcher.exe "C:\Path\To\Game\amd_fidelityfx_loader_xbox.dll"

### What Happens on Installation
1. The original DLL is backed up to `amd_fidelityfx_loader_xbox_orig.dll` (if a backup already exists, it is preserved).
2. The proxy mod loader DLL is written to `amd_fidelityfx_loader_xbox.dll` with all original exports forwarded to `_orig.dll`.
3. A `mods/` directory is created in the same folder.

## 2. Verifying Installation & Discovering File Paths

1. Launch `game_scarlett_master.exe` normally.
2. Open the newly generated `modloader.log` file in the game's root directory.
3. Confirm the startup lines appear:

       [Init] ModLoader attached.
       [OK] Hooked FUN_1411348f0.

4. Below those lines, every file and archive path resolved by the engine is recorded:

       [Resolve] D:\Game\common.rpf
       [Resolve] D:\Game\script.rpf
       [Resolve] D:\Game\data\levels.meta

## Creating & Installing Mods

> [!IMPORTANT]
> The loader matches files by their **base filename** inside the `mods/` directory.

- **Locate the target filename** from `modloader.log` (for example, `common.rpf`, `script.rpf`, or a loose `.meta` / `.xml` file).
- **Place your modified copy** directly inside the `mods/` folder using that exact filename:

       GameRoot/
       ├── main.exe
       ├── modified.dll       (The patched dll)
       ├── original_orig.dll  (Original dll, just for backup, it is safe to remove (not recommended))
       ├── modloader.log
       └── mods/ (All files to replace with)
           ├── modified.rpf
           └── modified.dll

- **Launch the game.** Check `modloader.log` to confirm the override triggered:

       [Resolve] D:\Game\original.rpf
         -> Redirected: D:\Game\mods\modified.rpf

## Uninstalling
- Delete the modified dll and rename the original with `orig` text tp the original name
> [!TIP]
> **Path Length Limit:** Keep the game's installation path reasonably short (under ~220 characters). The game allocates a fixed 256-character wide buffer for resolved paths; if the full path to `mods\<filename>` exceeds 255 characters, the redirect is safely skipped to prevent buffer truncation.
> **Archive Headers (`RDS5` / `.rpf`):** When replacing `.rpf` containers, ensure your modified archive preserves the expected container header (`RDS5` / RPF structure) and platform encryption/unencrypted flags expected by `FUN_140f435f0` and `DAT_1478f5e78`.
