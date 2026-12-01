# Textures engine

GTA VI stores over **352,461** textures across **46** `.ttpf` (`RDS5` / `ETPF`) databases under `data/ttdb/`. this engine indexes these hashes once into a compact binary table (`texture_map.idx`, ~5.4 MB) so mods can locate or override a texture in **O(log N)** (~19 comparisons) instead of cycling through 20,000+ entries.

## 1. Generating `texture_map.idx`

```bash
./rpf_tool tex-index /path/to/game gen/texture_map.idx
cp gen/texture_map.idx /path/to/game/mods/
```

`tex-index` scans `data/ttdb/**/*.ttpf`, reads each `RDS5` + `ETPF` header (`tex_cnt`, descriptor array, and 32-byte hash records), sorts all entries by 32-bit hash, and writes an `MDKT` file:
- `0x00`: `"MDKT"` (`0x544B444D`)
- `0x04`: `u32 file_count`
- `0x08`: `u32 tex_count`
- Null-terminated relative paths under `data/ttdb/`
- Sorted `TexIdxEntry` array (`16` bytes each: `hash`, `file_id`, `tex_idx`, `desc0`, `desc1`)

## 2. Looking Up a Texture

### CLI
```bash
./rpf_tool tex-find gen/texture_map.idx 0x62DBE4EA
# MATCH hash=0x62DBE4EA container=data/ttdb/graphics/ttdb_graphics.ttpf entry=0 desc=(0x1007C01F, 0x012000E0)

./rpf_tool tex-find gen/texture_map.idx my_texture_name
```

### Runtime Console / Script
```text
tex_find 0x62DBE4EA
tex_find my_texture_name
```

Queries starting with `0x` / `0X` parse as hex hashes; all other strings are hashed with lowercase JOAAT (`texmap_joaat`, matching `RVA_FN_AT_STRING_HASH`).

## 3. Mapping & Overriding Textures

### Declarative Override (`mods/textures/map.txt`)
Create `mods/textures/map.txt` with one `<name_or_0xhash>=<replacement_path>` rule per line:

```text
0x62DBE4EA=mods/my_mod/assets/custom_graphics.ttpf
custom_logo=mods/my_mod/assets/logo.dds
```

### Runtime Override (`tex_map` or `texmap_override`)
```text
tex_map 0x62DBE4EA mods/my_mod/assets/custom_graphics.ttpf
```

When a hash resolves to a `.ttpf` container in `mods/texture_map.idx`, `texmap_override()` registers `<container_basename>=<replacement_path>` in `src/hooker.c` so `FUN_1411348f0` redirects the container load automatically.
