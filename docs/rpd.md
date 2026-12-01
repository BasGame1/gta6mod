# rpf_tool

`tools/rpf_tool.c` inspects GTA VI Xbox Scarlett container formats and builds `MDKT` texture lookup indexes.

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

## `rpf_tool` Commands

```bash
./rpf_tool inspect <archive.rpf|container.ttpf>
./rpf_tool list <container.ttpf> [limit]
./rpf_tool dump-header <archive> <out.bin>
./rpf_tool tex-index <game_dir> <out.idx>
./rpf_tool tex-find <index.idx> <name|0xhash>
```

For more info about textures: [textures.md](textures.md).
