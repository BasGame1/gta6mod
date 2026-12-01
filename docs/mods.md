# MDK Mod Creation & Usage Guide

this mod development kit supports native PE plugins (`.asi`, `.dll` from C, C++, ASM, C# NativeAOT, Kotlin/Native, Rust), JVM mods (`.jar`), standalone executables (`.exe`), asset overrides, texture maps, and scripts (`.script`, `.scripts`, `.gtavi`, `.gtascript`).

### Documentation Index
- [loader.md](loader.md) — `patcher` CLI, PE `.edata` proxy forwarding, and boot path resolution
- [format.md](format.md) — `.zip` folder layout, `mod.json` schema, and SHA-256 `"signatures"` signing
- [scripts.md](scripts.md) — `.script` / `.scripts` / `.gtavi` / `.gtascript` VM and console commands
- [textures.md](textures.md) — `MDKT` texture indexer (`352,461` `.ttpf` entries) and overrides
- [menu.md](menu.md) — GTA V-style MDK Mod Menu (`F4` / `Insert` / `menu`)
- [rpd.md](rpd.md) — `RDS5` (`.ttpf`), `ETPF`, `RPF9` (`.rpf`), and `rpf_tool`
- [sdk.md](sdk.md) — `GameAPI` (`sdk/game.h`) and `sdk/native.h`
- [hooker.md](hooker.md) — `FUN_1411348f0` path redirector and MinHook detours
- [internal.md](internal.md) — Repository layout and internal architecture
