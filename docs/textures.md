# Textures engine

GTA VI stores **352,461** textures across **46** `.ttpf` (`RDS5` / `ETPF`) databases under `data/ttdb/`. The MDK indexes these hashes into a compact binary table (`texture_map.idx`, ~5.4 MB) for **O(log N)** lookup, provides catalog/pull/export tooling, and enforces a Minecraft-style namespace rule for mod `.zip` packages.

## 1. Generating `texture_map.idx` & Classified Catalog

```bash
./rpf_tool tex-index /path/to/game gen/texture_map.idx
./rpf_tool tex-catalog gen/texture_map.idx gen/texture_catalog.txt
cp gen/texture_map.idx /path/to/game/mods/
```

`tex-index` scans `data/ttdb/**/*.ttpf` and writes an `MDKT` file (`hash`, `file_id`, `tex_idx`, `desc0`, `desc1`).
`tex-catalog` exports all entries classified by container category (`<category>_<file>_<entry>=data/ttdb/<container> # hash=0x<hex> desc=(0x...,0x...)`).

## 2. Looking Up & Pulling Textures

```bash
./rpf_tool tex-find gen/texture_map.idx 0x62DBE4EA
./rpf_tool tex-pull /path/to/game gen/texture_map.idx 0x62DBE4EA pulled.bin
./rpf_tool tex-export /path/to/game "shotgun_glass" out_dir --png
```

Runtime console/script:
```text
tex_find 0x62DBE4EA
tex_map 0x62DBE4EA mods/my_mod/assets/gtavi_glass.ttpf
```

## 3. Friendly Aliases (`mods/textures/names.txt`)

`.ttpf` databases store 32-bit/64-bit hashes without plaintext asset names. Map readable aliases in `mods/textures/names.txt`:

```text
jason_right_arm=data/ttdb/peds/peds_loose.ttpf
lucia_head=0x62DBE4EA
```

## 4. Texture Namespace Rule (`gtavi_` vs `<modid>_`)

To prevent filename collisions between mods and stock game assets (`src/modzip.c`):
- **Stock overrides** (`gtavi_<name>.<ext>`): Stripped of `gtavi_` + extension, resolved via `mods/textures/names.txt` or JOAAT lookup in `mods/texture_map.idx`, and routed to the target `.ttpf` container at boot. Unknown `gtavi_*` textures are skipped.
- **Custom mod textures** (`<modid>_<name>.<ext>`): Registered directly for the mod's own custom assets/3D models.
- **Unprefixed textures** (`.ttpf`, `.dds`, `.ytd`, `.png`, `.tga`, `.jpg` lacking `gtavi_` or `<modid>_`): Rejected at mod load and by `./rpf_tool --pack --check`.

## 5. Declarative Override (`mods/textures/map.txt`)

```text
0x62DBE4EA=mods/my_mod/assets/gtavi_custom_graphics.ttpf
```
