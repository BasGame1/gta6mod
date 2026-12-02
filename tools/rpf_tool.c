#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC_RDS5 0x35534452u
#define MAGIC_RPF9 0x52504639u
#define MAGIC_ETPF 0x46505445u
#define MAGIC_MDKT 0x544B444Du

static uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd_u64(const uint8_t *p) {
    return (uint64_t)rd_u32(p) | ((uint64_t)rd_u32(p + 4) << 32);
}

static uint64_t file_size_u64(FILE *f) {
    long pos = ftell(f);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, pos, SEEK_SET);
    return sz > 0 ? (uint64_t)sz : 0ULL;
}

static int inspect_rds5(FILE *f, uint64_t fsz, const uint8_t *hdr, int list_limit) {
    uint32_t count = rd_u32(hdr + 4);
    uint64_t param1 = rd_u64(hdr + 8) & 0xFFFFFFFFFFULL;
    uint32_t dw3 = rd_u32(hdr + 12);
    uint64_t table_bytes = (uint64_t)count * 8ULL;

    printf("Container : RDS5 (0x%08X) DirectStorage / TTPF\n", MAGIC_RDS5);
    printf("FileSize  : %llu bytes\n", (unsigned long long)fsz);
    printf("Entries   : %u (table=%llu bytes)\n", count, (unsigned long long)table_bytes);
    printf("HeaderMeta: u64_masked=0x%010llX dw3=0x%08X\n", (unsigned long long)param1, dw3);

    if (16ULL + table_bytes + 16ULL <= fsz && count <= 10000000u) {
        uint8_t tail[16];
        if (fseek(f, (long)(16ULL + table_bytes), SEEK_SET) == 0 && fread(tail, 1, 16, f) == 16) {
            printf("TailTag   : %016llX %016llX (%c%c%c%c)\n",
                   (unsigned long long)rd_u64(tail), (unsigned long long)rd_u64(tail + 8),
                   tail[8] >= 32 && tail[8] < 127 ? (char)tail[8] : '.',
                   tail[9] >= 32 && tail[9] < 127 ? (char)tail[9] : '.',
                   tail[10] >= 32 && tail[10] < 127 ? (char)tail[10] : '.',
                   tail[11] >= 32 && tail[11] < 127 ? (char)tail[11] : '.');
        }
    }

    if (list_limit > 0 && count > 0) {
        uint32_t show = count < (uint32_t)list_limit ? count : (uint32_t)list_limit;
        fseek(f, 16, SEEK_SET);
        for (uint32_t i = 0; i < show; i++) {
            uint8_t row[8];
            if (fread(row, 1, 8, f) != 8) break;
            uint32_t lo = rd_u32(row);
            uint32_t hi = rd_u32(row + 4);
            printf("  [%5u] lo=0x%08X hi=0x%08X (u64=0x%016llX)\n",
                   i, lo, hi, (unsigned long long)rd_u64(row));
        }
    }
    return 0;
}

static int inspect_rpf9(FILE *f, uint64_t fsz, const uint8_t *hdr) {
    uint32_t hdr_size = rd_u32(hdr + 4);
    uint32_t toc_end = rd_u32(hdr + 8);
    uint32_t meta_off = rd_u32(hdr + 12);
    uint32_t id_lo = rd_u32(hdr + 16);
    uint32_t id_hi = rd_u32(hdr + 20);
    uint32_t align = rd_u32(hdr + 24);
    uint32_t flags = rd_u32(hdr + 28);

    printf("Container : RPF9 (0x%08X)\n", MAGIC_RPF9);
    printf("FileSize  : %llu bytes\n", (unsigned long long)fsz);
    printf("HeaderSize: 0x%X (%u bytes)\n", hdr_size, hdr_size);
    printf("TocEnd    : 0x%X (delta=0x%X)\n", toc_end, hdr_size >= toc_end ? hdr_size - toc_end : 0u);
    printf("MetaOffset: 0x%X\n", meta_off);
    printf("ArchiveId : 0x%08X_%08X\n", id_hi, id_lo);
    printf("BlockMeta : align=0x%X flags=0x%X\n", align, flags);
    if (fsz > hdr_size) {
        printf("PayloadOff: 0x%X (%llu payload bytes; signed/encrypted RPF9 TOC)\n",
               hdr_size, (unsigned long long)(fsz - hdr_size));
    }
    (void)f;
    return 0;
}

static int dump_header_bin(FILE *f, uint64_t fsz, const uint8_t *hdr, const char *out_path) {
    uint32_t magic = rd_u32(hdr);
    uint64_t dump_sz = 0;

    if (magic == MAGIC_RPF9) {
        dump_sz = rd_u32(hdr + 4);
    } else if (magic == MAGIC_RDS5) {
        dump_sz = 16ULL + (uint64_t)rd_u32(hdr + 4) * 8ULL + 16ULL;
    } else {
        fprintf(stderr, "Unsupported container magic: 0x%08X\n", magic);
        return 1;
    }

    if (dump_sz == 0 || dump_sz > fsz || dump_sz > 64ULL * 1024ULL * 1024ULL) {
        fprintf(stderr, "Invalid header size: %llu\n", (unsigned long long)dump_sz);
        return 1;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)dump_sz);
    if (!buf) return 1;
    fseek(f, 0, SEEK_SET);
    if (fread(buf, 1, (size_t)dump_sz, f) != (size_t)dump_sz) {
        free(buf);
        return 1;
    }

    FILE *out = fopen(out_path, "wb");
    if (!out) {
        free(buf);
        return 1;
    }
    fwrite(buf, 1, (size_t)dump_sz, out);
    fclose(out);
    free(buf);
    printf("Dumped %llu header bytes to %s\n", (unsigned long long)dump_sz, out_path);
    return 0;
}

typedef struct {
    uint32_t hash;
    uint16_t file_id;
    uint16_t tex_idx;
    uint32_t desc0;
    uint32_t desc1;
} TexIdxEntry;

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static uint32_t joaat_lower(const char *s) {
    uint32_t h = 0;
    for (; *s; s++) {
        h += (uint8_t)tolower((unsigned char)*s);
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

static int cmp_tex_entry(const void *a, const void *b) {
    const TexIdxEntry *x = (const TexIdxEntry *)a;
    const TexIdxEntry *y = (const TexIdxEntry *)b;
    if (x->hash < y->hash) return -1;
    if (x->hash > y->hash) return 1;
    if (x->file_id != y->file_id) return (x->file_id < y->file_id) ? -1 : 1;
    return (x->tex_idx < y->tex_idx) ? -1 : (x->tex_idx > y->tex_idx);
}

typedef struct {
    char **paths;
    uint32_t file_count;
    uint32_t file_cap;
    TexIdxEntry *entries;
    uint32_t tex_count;
    uint32_t tex_cap;
} TexIndexBuilder;

static void index_ttpf_file(TexIndexBuilder *b, const char *full_path, const char *rel_path) {
    FILE *f = fopen(full_path, "rb");
    if (!f) return;
    uint8_t hdr[24];
    if (fread(hdr, 1, 24, f) != 24 || rd_u32(hdr) != MAGIC_RDS5 || rd_u32(hdr + 4) == 0) {
        fclose(f);
        return;
    }
    uint64_t e0_off = (uint64_t)(rd_u32(hdr + 16) & 0x0FFFFFFFu) * 256ULL;
    uint8_t eh[16];
    if (fseek(f, (long)e0_off, SEEK_SET) != 0 || fread(eh, 1, 16, f) != 16 || rd_u32(eh) != MAGIC_ETPF) {
        fclose(f);
        return;
    }
    uint32_t tex_cnt = rd_u32(eh + 8);
    uint32_t f3 = rd_u32(eh + 12);
    if (tex_cnt == 0 || tex_cnt > 200000u) {
        fclose(f);
        return;
    }

    if (b->file_count == b->file_cap) {
        b->file_cap = b->file_cap ? b->file_cap * 2 : 64;
        b->paths = (char **)realloc(b->paths, b->file_cap * sizeof(char *));
    }
    uint16_t fid = (uint16_t)b->file_count++;
    b->paths[fid] = xstrdup(rel_path);

    uint8_t *descs = (uint8_t *)malloc((size_t)tex_cnt * 16);
    uint8_t *hashes = (uint8_t *)malloc((size_t)tex_cnt * 32);
    if (!descs || !hashes) {
        free(descs);
        free(hashes);
        fclose(f);
        return;
    }
    if (fread(descs, 16, tex_cnt, f) != tex_cnt ||
        fseek(f, (long)(e0_off + 16ULL + f3), SEEK_SET) != 0 ||
        fread(hashes, 32, tex_cnt, f) != tex_cnt) {
        free(descs);
        free(hashes);
        fclose(f);
        return;
    }
    fclose(f);

    if (b->tex_count + tex_cnt > b->tex_cap) {
        while (b->tex_cap < b->tex_count + tex_cnt) {
            b->tex_cap = b->tex_cap ? b->tex_cap * 2 : 4096;
        }
        b->entries = (TexIdxEntry *)realloc(b->entries, (size_t)b->tex_cap * sizeof(TexIdxEntry));
    }
    for (uint32_t i = 0; i < tex_cnt; i++) {
        TexIdxEntry *e = &b->entries[b->tex_count++];
        e->hash = rd_u32(hashes + (size_t)i * 32);
        e->file_id = fid;
        e->tex_idx = (uint16_t)i;
        e->desc0 = rd_u32(descs + (size_t)i * 16);
        e->desc1 = rd_u32(descs + (size_t)i * 16 + 4);
    }
    free(descs);
    free(hashes);
}

static void scan_ttdb_dir(TexIndexBuilder *b, const char *root_dir, const char *sub) {
    char dir_path[1024];
    if (sub[0]) snprintf(dir_path, sizeof(dir_path), "%s/%s", root_dir, sub);
    else snprintf(dir_path, sizeof(dir_path), "%s", root_dir);

    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char rel[1024];
        char full[2060];
        if (sub[0]) snprintf(rel, sizeof(rel), "%s/%s", sub, ent->d_name);
        else snprintf(rel, sizeof(rel), "%s", ent->d_name);
        snprintf(full, sizeof(full), "%s/%s", root_dir, rel);

        DIR *subd = opendir(full);
        if (subd) {
            closedir(subd);
            scan_ttdb_dir(b, root_dir, rel);
        } else {
            size_t len = strlen(ent->d_name);
            if (len > 5 && strcmp(ent->d_name + len - 5, ".ttpf") == 0) {
                index_ttpf_file(b, full, rel);
            }
        }
    }
    closedir(d);
}

static int cmd_tex_index(const char *game_dir, const char *out_idx) {
    TexIndexBuilder b = {0};
    char ttdb_dir[1024];
    snprintf(ttdb_dir, sizeof(ttdb_dir), "%s/data/ttdb", game_dir);
    scan_ttdb_dir(&b, ttdb_dir, "");
    if (b.file_count == 0 || b.tex_count == 0) {
        fprintf(stderr, "No ETPF .ttpf textures found under %s\n", ttdb_dir);
        return 1;
    }
    qsort(b.entries, b.tex_count, sizeof(TexIdxEntry), cmp_tex_entry);

    FILE *out = fopen(out_idx, "wb");
    if (!out) {
        perror("fopen");
        return 1;
    }
    uint32_t hdr[3] = {MAGIC_MDKT, b.file_count, b.tex_count};
    fwrite(hdr, sizeof(uint32_t), 3, out);
    for (uint32_t i = 0; i < b.file_count; i++) {
        fwrite(b.paths[i], 1, strlen(b.paths[i]) + 1, out);
        free(b.paths[i]);
    }
    fwrite(b.entries, sizeof(TexIdxEntry), b.tex_count, out);
    fclose(out);
    printf("Indexed %u textures across %u .ttpf files -> %s\n", b.tex_count, b.file_count, out_idx);
    free(b.paths);
    free(b.entries);
    return 0;
}

static int load_mdkt(const char *idx_path, char ***out_paths, uint32_t *out_fcnt, TexIdxEntry **out_entries, uint32_t *out_tcnt) {
    FILE *f = fopen(idx_path, "rb");
    if (!f) { perror("fopen"); return 1; }
    uint32_t hdr[3];
    if (fread(hdr, sizeof(uint32_t), 3, f) != 3 || hdr[0] != MAGIC_MDKT) {
        fprintf(stderr, "Invalid MDKT index: %s\n", idx_path);
        fclose(f);
        return 1;
    }
    uint32_t file_cnt = hdr[1], tex_cnt = hdr[2];
    char **paths = (char **)calloc(file_cnt, sizeof(char *));
    char buf[512];
    for (uint32_t i = 0; i < file_cnt; i++) {
        size_t pos = 0;
        int c;
        while ((c = fgetc(f)) != EOF && c != 0) {
            if (pos + 1 < sizeof(buf)) buf[pos++] = (char)c;
        }
        buf[pos] = '\0';
        paths[i] = xstrdup(buf);
    }
    TexIdxEntry *entries = (TexIdxEntry *)malloc((size_t)tex_cnt * sizeof(TexIdxEntry));
    if (!entries || fread(entries, sizeof(TexIdxEntry), tex_cnt, f) != tex_cnt) {
        fprintf(stderr, "Failed reading entries\n");
        fclose(f);
        return 1;
    }
    fclose(f);
    *out_paths = paths;
    *out_fcnt = file_cnt;
    *out_entries = entries;
    *out_tcnt = tex_cnt;
    return 0;
}

static void free_mdkt(char **paths, uint32_t fcnt, TexIdxEntry *entries) {
    for (uint32_t i = 0; i < fcnt; i++) free(paths[i]);
    free(paths);
    free(entries);
}

static int cmd_tex_find(const char *idx_path, const char *query) {
    char **paths = NULL;
    TexIdxEntry *entries = NULL;
    uint32_t file_cnt = 0, tex_cnt = 0;
    if (load_mdkt(idx_path, &paths, &file_cnt, &entries, &tex_cnt) != 0) return 1;

    uint32_t target = (strncmp(query, "0x", 2) == 0 || strncmp(query, "0X", 2) == 0)
        ? (uint32_t)strtoul(query, NULL, 16)
        : joaat_lower(query);

    uint32_t lo = 0, hi = tex_cnt;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (entries[mid].hash < target) lo = mid + 1;
        else hi = mid;
    }

    int hits = 0;
    while (lo < tex_cnt && entries[lo].hash == target) {
        const TexIdxEntry *e = &entries[lo];
        printf("MATCH hash=0x%08X container=data/ttdb/%s entry=%u desc=(0x%08X, 0x%08X)\n",
               e->hash, paths[e->file_id], e->tex_idx, e->desc0, e->desc1);
        lo++;
        hits++;
    }
    if (hits == 0) {
        printf("NOT FOUND hash=0x%08X (searched %u textures)\n", target, tex_cnt);
    }
    free_mdkt(paths, file_cnt, entries);
    return hits > 0 ? 0 : 1;
}

static int cmd_tex_catalog(const char *idx_path, const char *out_txt) {
    char **paths = NULL;
    TexIdxEntry *entries = NULL;
    uint32_t file_cnt = 0, tex_cnt = 0;
    if (load_mdkt(idx_path, &paths, &file_cnt, &entries, &tex_cnt) != 0) return 1;

    FILE *out = fopen(out_txt, "w");
    if (!out) { perror("fopen"); free_mdkt(paths, file_cnt, entries); return 1; }
    fprintf(out, "# MDK Classified Texture Catalog (%u textures, %u containers)\n", tex_cnt, file_cnt);
    fprintf(out, "# Format: <category>_<file>_<entry>=data/ttdb/<container> # hash=0x<hex> desc=(0x...,0x...)\n");
    for (uint32_t i = 0; i < tex_cnt; i++) {
        const TexIdxEntry *e = &entries[i];
        const char *rel = paths[e->file_id];
        const char *slash = strchr(rel, '/');
        char cat[64] = "misc";
        if (slash && (size_t)(slash - rel) < sizeof(cat)) {
            memcpy(cat, rel, (size_t)(slash - rel));
            cat[slash - rel] = '\0';
        }
        fprintf(out, "%s_%u_%u=data/ttdb/%s # hash=0x%08X desc=(0x%08X,0x%08X)\n",
                cat, e->file_id, e->tex_idx, rel, e->hash, e->desc0, e->desc1);
    }
    fclose(out);
    printf("Exported %u classified texture entries -> %s\n", tex_cnt, out_txt);
    free_mdkt(paths, file_cnt, entries);
    return 0;
}

static int cmd_tex_pull(const char *game_dir, const char *idx_path, const char *query, const char *out_file) {
    char **paths = NULL;
    TexIdxEntry *entries = NULL;
    uint32_t file_cnt = 0, tex_cnt = 0;
    if (load_mdkt(idx_path, &paths, &file_cnt, &entries, &tex_cnt) != 0) return 1;

    uint32_t target = (strncmp(query, "0x", 2) == 0 || strncmp(query, "0X", 2) == 0)
        ? (uint32_t)strtoul(query, NULL, 16)
        : joaat_lower(query);

    uint32_t lo = 0, hi = tex_cnt;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (entries[mid].hash < target) lo = mid + 1;
        else hi = mid;
    }
    if (lo >= tex_cnt || entries[lo].hash != target) {
        fprintf(stderr, "Texture 0x%08X not found in %s\n", target, idx_path);
        free_mdkt(paths, file_cnt, entries);
        return 1;
    }

    const TexIdxEntry *e = &entries[lo];
    char ttpf_path[2048];
    snprintf(ttpf_path, sizeof(ttpf_path), "%s/data/ttdb/%s", game_dir, paths[e->file_id]);
    FILE *in = fopen(ttpf_path, "rb");
    if (!in) { perror("fopen"); free_mdkt(paths, file_cnt, entries); return 1; }

    uint8_t hdr[16];
    if (fread(hdr, 1, 16, in) != 16 || rd_u32(hdr) != MAGIC_RDS5) {
        fprintf(stderr, "Not RDS5: %s\n", ttpf_path);
        fclose(in);
        free_mdkt(paths, file_cnt, entries);
        return 1;
    }
    uint32_t rds_cnt = rd_u32(hdr + 4);
    uint64_t fsz = file_size_u64(in);
    uint32_t chunk_idx = (uint32_t)e->tex_idx + 1u;
    if (chunk_idx >= rds_cnt) chunk_idx = rds_cnt > 1 ? 1 : 0;

    uint8_t rec[16];
    if (fseek(in, 16L + (long)chunk_idx * 8L, SEEK_SET) != 0 || fread(rec, 1, 8, in) != 8) {
        fclose(in);
        free_mdkt(paths, file_cnt, entries);
        return 1;
    }
    uint64_t start_off = (uint64_t)(rd_u32(rec) & 0x0FFFFFFFu) * 256ULL;
    uint64_t end_off = fsz;
    if (chunk_idx + 1u < rds_cnt && fread(rec + 8, 1, 8, in) == 8) {
        uint64_t nxt = (uint64_t)(rd_u32(rec + 8) & 0x0FFFFFFFu) * 256ULL;
        if (nxt > start_off && nxt <= fsz) end_off = nxt;
    }
    if (start_off >= end_off) start_off = 0;
    uint64_t len = end_off - start_off;
    if (len > 64ULL * 1024ULL * 1024ULL) len = 64ULL * 1024ULL * 1024ULL;

    uint8_t *buf = (uint8_t *)malloc((size_t)len);
    FILE *out = fopen(out_file, "wb");
    if (!buf || !out || fseek(in, (long)start_off, SEEK_SET) != 0 || fread(buf, 1, (size_t)len, in) != (size_t)len) {
        fprintf(stderr, "Failed extracting chunk from %s\n", ttpf_path);
        free(buf); if (out) fclose(out); fclose(in); free_mdkt(paths, file_cnt, entries);
        return 1;
    }
    fwrite(buf, 1, (size_t)len, out);
    fclose(out);
    fclose(in);
    free(buf);
    printf("Pulled 0x%08X (%llu bytes from data/ttdb/%s chunk=%u) -> %s\n",
           e->hash, (unsigned long long)len, paths[e->file_id], chunk_idx, out_file);
    free_mdkt(paths, file_cnt, entries);
    return 0;
}

static int run_gta6x(const char *args) {
    char cmd[4096];
#ifdef _WIN32
    snprintf(cmd, sizeof(cmd),
             "set PYTHONPATH=gta6-explorer&& set GTA6X_SIXNG=SixNG\\target\\release\\sixng.exe&& python -m gta6x %s",
             args);
#else
    snprintf(cmd, sizeof(cmd),
             "PYTHONPATH=gta6-explorer GTA6X_SIXNG=${GTA6X_SIXNG:-SixNG/target/release/sixng} python3 -m gta6x %s",
             args);
#endif
    return system(cmd);
}

static int cmd_rpf9_names(const char *game_dir, const char *out_json) {
    char args[3072];
    snprintf(args, sizeof(args), "--root \"%s\" names build --out \"%s\"", game_dir, out_json);
    return run_gta6x(args);
}

static int cmd_rpf9_unpack(const char *game_dir, const char *archive, const char *out_dir, const char *names_json) {
    char args[3584];
    if (names_json && names_json[0]) {
        snprintf(args, sizeof(args),
                 "rpf9 --exe \"%s/game_scarlett_master.exe\" --names \"%s\" --extract-all --output-dir \"%s\" \"%s\"",
                 game_dir, names_json, out_dir, archive);
    } else {
        snprintf(args, sizeof(args),
                 "rpf9 --exe \"%s/game_scarlett_master.exe\" --extract-all --output-dir \"%s\" \"%s\"",
                 game_dir, out_dir, archive);
    }
    return run_gta6x(args);
}

static int cmd_tex_export(const char *game_dir, const char *pattern, const char *out_dir, int png) {
    char args[3584];
    snprintf(args, sizeof(args),
             "--root \"%s\" textures --embedded --full --name \"%s\" --out \"%s\"%s",
             game_dir, pattern, out_dir, png ? " --png" : "");
    return run_gta6x(args);
}

static int cmd_models_index(const char *game_dir, const char *archive) {
    char args[3584];
    snprintf(args, sizeof(args), "--root \"%s\" models index --archive \"%s\"", game_dir, archive);
    return run_gta6x(args);
}

static int cmd_models_list(const char *game_dir, const char *pattern) {
    char args[3584];
    snprintf(args, sizeof(args), "--root \"%s\" models list --name \"%s\" --max 50", game_dir, pattern);
    return run_gta6x(args);
}

static int cmd_models_extract(const char *game_dir, const char *pattern, const char *out_dir) {
    char args[3584];
    snprintf(args, sizeof(args), "--root \"%s\" models extract --name \"%s\" --textures --out \"%s\"",
             game_dir, pattern, out_dir);
    return run_gta6x(args);
}

static void print_usage(const char *argv0) {
    fprintf(stderr,
            "Usage:\n"
            "  %s inspect <archive.rpf|container.ttpf>\n"
            "  %s list <container.ttpf> [limit]\n"
            "  %s dump-header <archive> <out.bin>\n"
            "  %s tex-index <game_dir> <out.idx>\n"
            "  %s tex-find <index.idx> <name|0xhash>\n"
            "  %s tex-catalog <index.idx> <out.txt>\n"
            "  %s tex-pull <game_dir> <index.idx> <name|0xhash> <out.bin>\n"
            "  %s rpf9-names <game_dir> <out_names.json>\n"
            "  %s rpf9-unpack <game_dir> <archive.rpf> <out_dir> [names.json]\n"
            "  %s tex-export <game_dir> <regex> <out_dir> [--png]\n"
            "  %s models-index <game_dir> <archive>\n"
            "  %s models-list <game_dir> <regex>\n"
            "  %s models-extract <game_dir> <regex> <out_dir>\n",
            argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        print_usage(argv[0]);
        return 1;
    }

    const char *cmd = argv[1];
    if (strcmp(cmd, "tex-index") == 0) {
        if (argc < 4) { print_usage(argv[0]); return 1; }
        return cmd_tex_index(argv[2], argv[3]);
    }
    if (strcmp(cmd, "tex-find") == 0) {
        if (argc < 4) { print_usage(argv[0]); return 1; }
        return cmd_tex_find(argv[2], argv[3]);
    }
    if (strcmp(cmd, "tex-catalog") == 0) {
        if (argc < 4) { print_usage(argv[0]); return 1; }
        return cmd_tex_catalog(argv[2], argv[3]);
    }
    if (strcmp(cmd, "tex-pull") == 0) {
        if (argc < 6) { print_usage(argv[0]); return 1; }
        return cmd_tex_pull(argv[2], argv[3], argv[4], argv[5]);
    }
    if (strcmp(cmd, "rpf9-names") == 0) {
        if (argc < 4) { print_usage(argv[0]); return 1; }
        return cmd_rpf9_names(argv[2], argv[3]);
    }
    if (strcmp(cmd, "rpf9-unpack") == 0) {
        if (argc < 5) { print_usage(argv[0]); return 1; }
        return cmd_rpf9_unpack(argv[2], argv[3], argv[4], argc >= 6 ? argv[5] : NULL);
    }
    if (strcmp(cmd, "tex-export") == 0) {
        if (argc < 5) { print_usage(argv[0]); return 1; }
        int png = (argc >= 6 && strcmp(argv[5], "--png") == 0) ? 1 : 0;
        return cmd_tex_export(argv[2], argv[3], argv[4], png);
    }
    if (strcmp(cmd, "models-index") == 0) {
        if (argc < 4) { print_usage(argv[0]); return 1; }
        return cmd_models_index(argv[2], argv[3]);
    }
    if (strcmp(cmd, "models-list") == 0) {
        if (argc < 4) { print_usage(argv[0]); return 1; }
        return cmd_models_list(argv[2], argv[3]);
    }
    if (strcmp(cmd, "models-extract") == 0) {
        if (argc < 5) { print_usage(argv[0]); return 1; }
        return cmd_models_extract(argv[2], argv[3], argv[4]);
    }
    const char *path = argv[2];
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror("fopen");
        return 1;
    }

    uint64_t fsz = file_size_u64(f);
    uint8_t hdr[64];
    if (fsz < 32 || fread(hdr, 1, 32, f) != 32) {
        fprintf(stderr, "File too small: %s\n", path);
        fclose(f);
        return 1;
    }

    uint32_t magic = rd_u32(hdr);
    int rc = 1;

    if (strcmp(cmd, "inspect") == 0) {
        if (magic == MAGIC_RDS5) rc = inspect_rds5(f, fsz, hdr, 0);
        else if (magic == MAGIC_RPF9) rc = inspect_rpf9(f, fsz, hdr);
        else fprintf(stderr, "Unknown magic: 0x%08X\n", magic);
    } else if (strcmp(cmd, "list") == 0) {
        int limit = (argc >= 4) ? atoi(argv[3]) : 25;
        if (limit <= 0) limit = 25;
        if (magic == MAGIC_RDS5) rc = inspect_rds5(f, fsz, hdr, limit);
        else if (magic == MAGIC_RPF9) rc = inspect_rpf9(f, fsz, hdr);
        else fprintf(stderr, "Unknown magic: 0x%08X\n", magic);
    } else if (strcmp(cmd, "dump-header") == 0) {
        if (argc < 4) {
            print_usage(argv[0]);
        } else {
            rc = dump_header_bin(f, fsz, hdr, argv[3]);
        }
    } else {
        print_usage(argv[0]);
    }

    fclose(f);
    return rc;
}
