# GTA VI Internal Findings (Xbox Scarlett `v1.0.2.1`)

Observed reverse-engineering findings from `game_scarlett_master.exe`, `RPF9` archives, `.ttpf` (`RDS5`/`ETPF`) texture pools, and `SixNG` / `gta6-explorer` inspection.

## 1. Archive & Encryption Architecture
- **`RPF9` (`0x52504639`)**: Encrypted TOCs and members; decrypted via `gta6-explorer` (`gta6x rpf9 --exe game_scarlett_master.exe`).
  - `common.rpf`: `418` XML/meta files (e.g. `CPedHeadbobIntensitySettings`, `CCombatInfo` `Player_Lucia` / `Player_Jason`, `pedschedules` `bk_jason` / `bk_lucia` / `nm_jason` / `nm_lucia`, and `TILED_TEXTURE_FILE` pool manifests).
  - `packs.rpf` (`4.8 GB`): `172` nested `.rpf` archives (`80,406` entries, `144,402` streams, `27,288` named drawables — holds all `15` `cs_lucia_*` modular head/jacket/tshirt drawables).
  - `pack/story000/story000.rpf` (`20 GB`): `763` nested `.rpf` archives (`95,302` entries, `141,174` streams, `4,205` named drawables; `0` named `lucia` drawables).
  - `levels.rpf` (`76 GB`): `523,524` entries, `1,117,872` streams, `236,604` named (`12` `lucia` prop/belonging drawables, e.g. `prop_am_ped_id_driver_lucia_01a`, `ky35_hse1b_duffle_lucia_*`).
  - Other indexed RPFs: `data.rpf` (`22,763` entries, `2,980` named), `shared_minigame000.rpf` (`2,484` entries, `1,078` named), `textures.rpf` (`1,370` entries, `1,344` named), `core_restofworld.rpf` (`1,125` entries, `1,051` named), `story000_restofworld.rpf` (`455` entries, `1` named), `core_restofworld001.rpf` (`24` entries, `0` named).
- **`RDS5` / `ETPF` (`.ttpf`)**: `352,461` streamed textures across `46` containers under `data/ttdb/`.
  - `data/ttdb/peds/` (`38,988` entries): `peds_loose.ttpf` (`6,204`), `ttdb_peds_0_3..3_3.ttpf` (`25,855`), `decorations_0_3..3_3.ttpf` (`6,929`).
  - `.ttpf` headers store 32-bit/64-bit hashes + descriptors only; plaintext texture names are resolved from `.dr` drawable/material metadata inside `RPF9` archives.

## 2. Character & Clothing System (RAGE9)
- **Modular Ped Slots**: Characters are not a single baked mesh with clothes layered on top. Each slot (`head`, `eyes`, `hair`, `shirt`, `jacket`, `pants`, `shoes`) is an independent `.dr` drawable swapped per component. Playable protagonists in `packs.rpf` use **`player_story000_00_*`** (Lucia, `72` unique drawables incl. `head_fr1_lat_000_m`, `hairponytail_fr1_000_*`, `basetopssports_fr1_000_*`, `pantsjeans_fr1_001_*`, `bootsankle_fr1_000_*`) and **`player_story000_01_*`** (Jason), while shared female wardrobe/body parts use **`_fr1_`** (`feet_fr1_000_full`, `ankletsprison_fr1_000_large_ws00_full`, `eyes_fr1_000`) and `cs_lucia_*` / `cs_jason_*` are cutscene variants.
- **Clip Prevention (`_cull_XX`)**: Overlapping garments use cull variants (e.g. `cs_lucia_tshirtcrop_fr1_000_regular_cc_un_short_cull_00`) and per-region masks so hidden body/under-layer triangles are culled.
- **Cutscene Proxies (`legacypedcs` / `legacyheadcs`)**: Low-poly fallback meshes (`~123 KB`, e.g. `cs_lucia_legacypedcs_fr1_000_fullbody_ws00_full`), distinct from full LOD0 modular assets (`~1.0–1.2 MB`, e.g. `cs_lucia_head_fr1_lat_000_y_full`, `cs_lucia_jacketbiker_fr1_000_regular_c_hl_long_full`).
- **Hair**: Strand-based hair grooms (`~1,984` bytes in `.dr` metadata, e.g. `cs_jason_hairflow_*`).

## 3. Skin Shader & Texture Pipeline (`ped_standard_head`, `379efcef`)
- **glTF Export Coordinate Convention**: `SixNG` converts RAGE Z-up right-handed coordinates to glTF Y-up (`glb(x,y,z) = rage(x,z,-y)`, 1 unit = 1 m); Blender imports back to Z-up (~`0.17 m` head at `Z = +0.42..0.71 m`) with `599` skeleton bones.
- **Material Maps** (e.g. `cs_lucia_head_fr1_lat_000_y_full`):
  - `baseColorTexture`: `1024x1024` sRGB diffuse (`8edb5664da38c47e.png`)
  - `normalTexture`: `1024x1024` tangent normal (`953715153d75447c.png`)
  - `speculartex` (`9f9bc17e41f082b2.png`): R translucency mask, G roughness, B occlusion
  - `speculartex2` (`2c86cd3396dcb618.png`): R detail strength, G skin region (`4x4` `256x256` tile atlas lookup into `skindetail_c_*` / `skindetail_n_*` at `24x24` UV scale)
  - `materialctexture` (`21692cf7d112eec5.png`), face region mask (`901b69dcfca052b5.png`), 3-slice wrinkle region mask (`683c1fcee90d9766_s0..s2.png`).
