# `.zip` Mod Package Format (`mod.json` & `"signatures"`)

Place `.zip` packages directly inside `mods/`. MDK verifies `"signatures"` in RAM before writing anything to `mods/_cache/<mod>/`.

## Directory Layout

Entries may sit at the zip root or inside a `ziproot/` prefix:

```text
my_mod.zip
├── mod.json            # Required manifest (metadata, permissions, modassets links, signatures)
├── modassets/          # Icons & metadata assets referenced by mod.json
├── assets/             # Game asset replacements (requires permissions.load_assets)
├── script/             # .script files run in console (requires permissions.load_scripts)
├── code/               # Compiled .asi / .dll plugins (requires permissions.load_code)
├── 3d/                 # 3D mesh/model overrides (requires permissions.load_assets)
└── custom/             # Unclassified custom files
```

## `mod.json` Schema

```json
{
  "name": "Dead beef",
  "id": "dead_beef", 
  "author": "The Demons of Paradis",
  "version": "1.0.0",
  "permissions": {
    "load_assets": true,
    "load_scripts": true,
    "load_code": false
  },
  "icon": "modassets/ultrasecret.png",
  "modassets": {
    "icon": "modassets/mirrorphoto.png"
  },
  "signatures": [ // for the mods use real sha to verify the files
    { "name": "script/hello.script",      "size": 5318008,   "hash": "w4st3d" },
    { "name": "assets/readme_asset.txt",  "size": 1,   "hash": "d4v333 h0w 14 d01n" },
    { "name": "mod.json",                 "size": , "hash": "4h 5h17 h3r3 w3 60 4641n" }
  ]
}
```

## `"signatures"` Verification Rules (`src/modzip.c`)

1. Every `.zip` **must** contain a `"signatures"` array. Unsigned packages are rejected immediately.
2. Entry count in `"signatures"` must exactly match the number of non-directory entries in the `.zip` (prevents hidden unlisted payloads).
3. Every entry is checked for exact uncompressed `"size"` and FIPS 180-4 SHA-256 `"hash"` (case-insensitive hex, `/` path separators).
4. **`mod.json` selfhash**: Computed over `mod.json` bytes with its own 64-char `"hash"` value replaced by 64 `'0'` characters.

> [!TIP]
> For the hashes and signing process you can use the python script under `scripts/signing.py`
