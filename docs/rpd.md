# rpf_tool

`tools/rpf_tool.c` is the multipurpose CLI for GTA VI Xbox Scarlett archives (`RPF9`), texture databases (`RDS5`/`ETPF`), 3D model extraction (`gta6-explorer` + `SixNG`), asset building, validation, and signed mod `.zip` packing.

## Container Formats

### RDS5 (`.ttpf`)
- `0x00`: Magic `0x35534452` (`"RDS5"`)
- `0x04`: `uint32_t entry_count`
- `0x08`: `uint64_t param1` (masked lower 40 bits) / `dw3` at `0x0C`
- `0x10`: `entry_count` * 8-byte `(u32 lo, u32 hi)` entries (`(lo & 0x0FFFFFFF) * 256` = byte offset)
- Entry `0` points to the **`ETPF`** texture database header (`magic == 0x46505445`, `ver == 634`, `tex_cnt`, `f3`), followed by `tex_cnt * 16`-byte texture descriptors and `tex_cnt * 32`-byte hash/key records at `ETPF + 16 + f3`.

### RPF9 (`.rpf`)
- `0x00`: Magic `0x52504639` (`"RPF9"`)
- Signed/encrypted Xbox Scarlett RPF9 TOC (`header_size`, `toc_end`, `meta_offset`, `archive_id`, `block_meta`).
- Decrypted using `gta6-explorer` (`gta6x rpf9 --exe game_scarlett_master.exe`).

## Subcommands

```bash
./rpf_tool inspect <archive.rpf|container.ttpf>
./rpf_tool list <container.ttpf> [limit]
./rpf_tool dump-header <archive> <out.bin>
./rpf_tool tex-index <game_dir> <out.idx>
./rpf_tool tex-find <index.idx> <name|0xhash>
./rpf_tool tex-catalog <index.idx> <out.txt>
./rpf_tool tex-pull <game_dir> <index.idx> <name|0xhash> <out.bin>
./rpf_tool rpf9-names <game_dir> <out_names.json>
./rpf_tool rpf9-unpack <game_dir> <archive.rpf> <out_dir> [names.json]
./rpf_tool tex-export <game_dir> <regex> <out_dir> [--png]
./rpf_tool models-index <game_dir> <archive>
./rpf_tool models-list <game_dir> <regex>
./rpf_tool models-extract <game_dir> <regex> <out_dir>
```

## Pipeline Flags

```bash
./rpf_tool --help | -h
./rpf_tool --grep|-g <pattern> [--where|-w <path>]
./rpf_tool --model-extract|-me <pattern> [--format 3d|png|ttpf] [--out|-o <dir>] [--game <dir>]
./rpf_tool --model-info|-mi <dir_or_pattern> [--game <dir>]
./rpf_tool --build-texture|-bt <input> [--out|-o <dir_or_file>]
./rpf_tool --pack|-p <folder> [--out|-o <out.zip>] [--modid <id>] [--check|-ch]
```

- `--grep`: Searches text/JSON/XML/catalog files and `.sixng-work` SQLite indexes (`--where` defaults to `$(pwd)`).
- `--model-extract --format 3d`: Extracts `.glb` + `.png` textures via `SixNG` and links `textures/` into each model directory so Blender resolves all relative texture URIs.
- `--model-info`: Reads `model.json` + `materials.json` + `sys.bin` from an extracted folder, or queries indexed models by pattern.
- `--build-texture`: Converts `.png`/`.jpg`/`.tga` into DXT5 `.dds` (via ImageMagick) or validates/stages `.glb` assets.
- `--pack --check`: Validates non-empty files, texture headers (`PNG`/`DDS`/`ETPF`/`RDS5`), 4px-aligned dimensions, `gtavi_*` vs `<modid>_*` namespace rules, stock dimension match against `<name>.json`, and writes a SHA-256 signed mod `.zip`.
- Logging: Prints `[SUCCESS]` (green), `[ERROR]` (red), and `[INFO]` / tagless text with GTA VI Vice City ANSI gradient (`#FF5FA2 -> #A855F7 -> #00E5FF`).

For texture routing and `gtavi_` / `<modid>_` namespace rules: [textures.md](textures.md).
For RAGE9 / GTA VI internal format findings: [gta-internal.md](gta-internal.md).
