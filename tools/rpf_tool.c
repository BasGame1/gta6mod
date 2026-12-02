#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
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

static void print_gtavi_gradient(const char *s) {
    if (!s || !s[0]) return;
    size_t len = strlen(s);
    for (size_t i = 0; i < len; i++) {
        double t = (len <= 1) ? 0.0 : (double)i / (double)(len - 1);
        int r, g, b;
        if (t < 0.5) {
            double u = t * 2.0;
            r = (int)(255.0 + u * (168.0 - 255.0));
            g = (int)(95.0  + u * (85.0  - 95.0));
            b = (int)(162.0 + u * (247.0 - 162.0));
        } else {
            double u = (t - 0.5) * 2.0;
            r = (int)(168.0 + u * (0.0   - 168.0));
            g = (int)(85.0  + u * (229.0 - 85.0));
            b = (int)(247.0 + u * (255.0 - 247.0));
        }
        printf("\033[38;2;%d;%d;%dm%c", r, g, b, s[i]);
    }
    printf("\033[0m");
}

static void log_info(const char *msg) {
    print_gtavi_gradient("[INFO] ");
    print_gtavi_gradient(msg);
    printf("\n");
}

static void log_ok(const char *msg) {
    printf("\033[32m[SUCCESS]\033[0m ");
    print_gtavi_gradient(msg);
    printf("\n");
}

static void log_err(const char *msg) {
    fprintf(stderr, "\033[31m[ERROR]\033[0m ");
    fprintf(stderr, "\033[38;2;255;140;140m%s\033[0m\n", msg);
}

static const char *resolve_game_dir(const char *explicit_dir) {
    if (explicit_dir && explicit_dir[0]) return explicit_dir;
    const char *env = getenv("GTA6_ROOT");
    if (env && env[0]) return env;
    FILE *probe = fopen("data/ttdb/peds/peds_loose.ttpf", "rb");
    if (probe) { fclose(probe); return "."; }
    probe = fopen("/home/basgame1/Downloads/GTA6.Xbox.v1.0.2.1-CYBERLEEK/data/ttdb/peds/peds_loose.ttpf", "rb");
    if (probe) { fclose(probe); return "/home/basgame1/Downloads/GTA6.Xbox.v1.0.2.1-CYBERLEEK"; }
    return ".";
}

static int run_py_inline(const char *py_code, const char *a1, const char *a2, const char *a3, const char *a4) {
    char cmd[4096];
    const char *p1 = a1 ? a1 : "";
    const char *p2 = a2 ? a2 : "";
    const char *p3 = a3 ? a3 : "";
    const char *p4 = a4 ? a4 : "";
#ifdef _WIN32
    snprintf(cmd, sizeof(cmd), "python - \"%s\" \"%s\" \"%s\" \"%s\"", p1, p2, p3, p4);
    FILE *p = _popen(cmd, "w");
    if (!p) return 1;
    fputs(py_code, p);
    return _pclose(p);
#else
    snprintf(cmd, sizeof(cmd), "python3 - \"%s\" \"%s\" \"%s\" \"%s\"", p1, p2, p3, p4);
    FILE *p = popen(cmd, "w");
    if (!p) return 1;
    fputs(py_code, p);
    int rc = pclose(p);
    return (rc == -1) ? 1 : (rc >> 8);
#endif
}

static int cmd_flag_grep(const char *pattern, const char *where_path) {
    const char *w = (where_path && where_path[0]) ? where_path : ".";
    const char *py =
        "import os,re,sqlite3,sys\n"
        "pat=re.compile(sys.argv[1],re.I); root=sys.argv[2]; hits=0\n"
        "def scan_file(p):\n"
        " global hits\n"
        " try:\n"
        "  with open(p,'r',errors='ignore') as f:\n"
        "   for i,l in enumerate(f,1):\n"
        "    if pat.search(l):\n"
        "     print(f'{p}:{i}: {l.strip()[:160]}'); hits+=1\n"
        "     if hits>=200: return\n"
        " except Exception: pass\n"
        "if os.path.isfile(root): scan_file(root)\n"
        "else:\n"
        " for dp,dn,fn in os.walk(root):\n"
        "  dn[:]=[d for d in dn if d not in ('.git','minhook','SixNG','gta6-explorer')]\n"
        "  for n in fn:\n"
        "   p=os.path.join(dp,n)\n"
        "   if n.endswith('.sqlite'):\n"
        "    try:\n"
        "     c=sqlite3.connect(p)\n"
        "     for tbl, in c.execute(\"SELECT name FROM sqlite_master WHERE type='table'\"):\n"
        "      for row in c.execute(f'SELECT * FROM \"{tbl}\" LIMIT 200000'):\n"
        "       s=' | '.join(str(x) for x in row if x is not None)\n"
        "       if pat.search(s):\n"
        "        print(f'{p}[{tbl}]: {s[:160]}'); hits+=1\n"
        "        if hits>=200: break\n"
        "    except Exception: pass\n"
        "   elif n.endswith(('.txt','.json','.jsonl','.meta','.xml','.cfg','.h','.c','.txtignore')):\n"
        "    scan_file(p)\n"
        "   if hits>=200: break\n"
        "  if hits>=200: break\n"
        "print(f'Total grep matches: {hits}')\n"
        "sys.exit(0 if hits>0 else 1)\n";
    return run_py_inline(py, pattern, w, "", "");
}

static int cmd_flag_model_extract(const char *game_dir, const char *pattern, const char *fmt, const char *out_dir) {
    const char *f = (fmt && fmt[0]) ? fmt : "3d";
    const char *o = (out_dir && out_dir[0]) ? out_dir : "gen/extracted";
    char args[3584];
    if (strcmp(f, "3d") == 0) {
        snprintf(args, sizeof(args),
                 "--root \"%s\" models extract --name \"%s\" --textures --out \"%s\"",
                 game_dir, pattern, o);
    } else if (strcmp(f, "png") == 0) {
        snprintf(args, sizeof(args),
                 "--root \"%s\" models extract --name \"%s\" --textures --out \"%s\"",
                 game_dir, pattern, o);
    } else if (strcmp(f, "ttpf") == 0) {
        snprintf(args, sizeof(args),
                 "--root \"%s\" models extract --name \"%s\" --raw --out \"%s\"",
                 game_dir, pattern, o);
    } else {
        fprintf(stderr, "Unknown --format '%s' (expected: 3d, png, ttpf)\n", f);
        return 1;
    }
    int rc = run_gta6x(args);
    if (rc == 0 && strcmp(f, "3d") == 0) {
        /* Ensure relative textures/ttpf/... URIs inside model.glb resolve alongside ../../../textures/ttpf/... */
        const char *fix_py =
            "import os,shutil,sys\n"
            "out=sys.argv[1]; tex=os.path.join(out,'textures')\n"
            "mroot=os.path.join(out,'models')\n"
            "if os.path.isdir(tex) and os.path.isdir(mroot):\n"
            " for dp,dn,fn in os.walk(mroot):\n"
            "  if 'model.glb' in fn:\n"
            "   dst=os.path.join(dp,'textures')\n"
            "   if not os.path.exists(dst):\n"
            "    try: os.symlink(os.path.abspath(tex), dst)\n"
            "    except Exception: shutil.copytree(tex, dst)\n";
        run_py_inline(fix_py, o, "", "", "");
        log_ok("Extracted 3D models and linked textures.");
    } else if (rc != 0) {
        log_err("Model extraction failed.");
    }
    return rc;
}

static int cmd_flag_model_info(const char *game_dir, const char *target) {
    char mjson[2048];
    snprintf(mjson, sizeof(mjson), "%s/model.json", target);
    FILE *fp = fopen(mjson, "rb");
    if (fp) {
        fclose(fp);
        const char *py =
            "import json,os,sys\n"
            "d=sys.argv[1]\n"
            "mj=json.load(open(os.path.join(d,'model.json')))\n"
            "print('Model dir:', d)\n"
            "print('Buffers:', mj.get('buffer_files',[]))\n"
            "sysb=os.path.join(d,'sys.bin')\n"
            "if os.path.exists(sysb): print('sys.bin bytes:', os.path.getsize(sysb))\n"
            "glb=os.path.join(d,'model.glb')\n"
            "if os.path.exists(glb): print('model.glb bytes:', os.path.getsize(glb))\n"
            "matp=os.path.join(d,'materials.json')\n"
            "if os.path.exists(matp):\n"
            " mats=json.load(open(matp)).get('materials',[])\n"
            " print('Materials:', len(mats))\n"
            " for m in mats[:8]:\n"
            "  print('  mat', m.get('index'), m.get('class'), 'base=', m.get('base_color'), 'norm=', m.get('normal'))\n";
        return run_py_inline(py, target, "", "", "");
    }
    return cmd_models_list(game_dir, target);
}

static int cmd_flag_build_texture(const char *input, const char *out_path) {
    const char *o = (out_path && out_path[0]) ? out_path : "gen/built_assets";
    const char *py =
        "import os,shutil,struct,subprocess,sys\n"
        "inp,out=sys.argv[1],sys.argv[2]\n"
        "os.makedirs(out if os.path.isdir(inp) or not os.path.splitext(out)[1] else os.path.dirname(out) or '.', exist_ok=True)\n"
        "def conv_img(src,dst_dds):\n"
        " tool=shutil.which('magick') or shutil.which('convert')\n"
        " if tool:\n"
        "  subprocess.check_call([tool,src,'-define','dds:compression=dxt5',dst_dds])\n"
        " else:\n"
        "  raise RuntimeError('ImageMagick (magick/convert) required to encode DDS')\n"
        " print('Built texture:', dst_dds)\n"
        "if os.path.isdir(inp):\n"
        " for n in os.listdir(inp):\n"
        "  p=os.path.join(inp,n); ln=n.lower()\n"
        "  if ln.endswith(('.png','.jpg','.tga')):\n"
        "   conv_img(p, os.path.join(out, os.path.splitext(n)[0]+'.dds'))\n"
        "  elif ln.endswith(('.glb','.dds','.ttpf')):\n"
        "   shutil.copy2(p, os.path.join(out,n)); print('Staged:', os.path.join(out,n))\n"
        "elif inp.lower().endswith(('.png','.jpg','.tga')):\n"
        " dst=out if out.lower().endswith('.dds') else os.path.join(out, os.path.splitext(os.path.basename(inp))[0]+'.dds')\n"
        " conv_img(inp,dst)\n"
        "elif inp.lower().endswith('.glb'):\n"
        " with open(inp,'rb') as f: magic=f.read(4)\n"
        " if magic!=b'glTF': sys.exit('Invalid GLB magic')\n"
        " dst=out if out.lower().endswith('.glb') else os.path.join(out, os.path.basename(inp))\n"
        " shutil.copy2(inp,dst); print('Staged GLB:', dst)\n"
        "else:\n"
        " sys.exit(f'Unsupported input: {inp}')\n";
    return run_py_inline(py, input, o, "", "");
}

static int cmd_flag_pack(const char *folder, const char *out_zip, const char *mod_id, int do_check) {
    char default_zip[2048];
    if (!out_zip || !out_zip[0]) {
        snprintf(default_zip, sizeof(default_zip), "%s.zip", folder);
        out_zip = default_zip;
    }
    const char *id = (mod_id && mod_id[0]) ? mod_id : "custom_mod";
    const char *chk = do_check ? "1" : "0";
    const char *py =
        "import hashlib,json,os,struct,sys,zipfile\n"
        "src,out_zip,mod_id,chk=sys.argv[1],sys.argv[2],sys.argv[3],sys.argv[4]=='1'\n"
        "TEX_EXT=('.png','.dds','.ttpf','.ytd','.tga','.jpg')\n"
        "def img_dims(p):\n"
        " with open(p,'rb') as f: h=f.read(32)\n"
        " if h[:8]==b'\\x89PNG\\r\\n\\x1a\\n' and len(h)>=24: return struct.unpack('>II',h[16:24]),'PNG'\n"
        " if h[:4]==b'DDS ' and len(h)>=20: return struct.unpack('<II',h[12:20])[::-1],'DDS'\n"
        " if h[:4] in (b'ETPF',b'RDS5'): return (0,0),'TTPF'\n"
        " return None,'UNKNOWN'\n"
        "files={}\n"
        "for dp,_,fn in os.walk(src):\n"
        " for n in fn:\n"
        "  p=os.path.join(dp,n); rel=os.path.relpath(p,src).replace('\\\\','/')\n"
        "  if rel=='mod.json': continue\n"
        "  ln=n.lower()\n"
        "  if chk:\n"
        "   if os.path.getsize(p)==0: sys.exit(f'[CHECK] FAIL empty file: {rel}')\n"
        "   if ln.endswith(TEX_EXT):\n"
        "    if not (ln.startswith('gtavi_') or ln.startswith(mod_id.lower()+'_')):\n"
        "     sys.exit(f'[CHECK] FAIL texture {rel}: must start with gtavi_ or {mod_id}_')\n"
        "    dims,kind=img_dims(p)\n"
        "    if kind=='UNKNOWN': sys.exit(f'[CHECK] FAIL bad texture header: {rel}')\n"
        "    if dims and dims!=(0,0) and (dims[0]%4!=0 or dims[1]%4!=0):\n"
        "     sys.exit(f'[CHECK] FAIL dims {dims} not 4px-aligned: {rel}')\n"
        "    ref_j=os.path.splitext(p)[0]+'.json'\n"
        "    if ln.startswith('gtavi_') and os.path.exists(ref_j):\n"
        "     rj=json.load(open(ref_j))\n"
        "     if dims and (dims[0]!=rj.get('width') or dims[1]!=rj.get('height')):\n"
        "      sys.exit(f'[CHECK] FAIL {rel} dims {dims} != stock {rj.get(\"width\")}x{rj.get(\"height\")}')\n"
        "   elif ln.endswith('.glb'):\n"
        "    with open(p,'rb') as f: m=f.read(4)\n"
        "    if m!=b'glTF': sys.exit(f'[CHECK] FAIL bad GLB magic: {rel}')\n"
        "  sub='assets/'+rel if ln.endswith(TEX_EXT) and not rel.startswith(('assets/','3d/')) else ('3d/'+rel if ln.endswith('.glb') and not rel.startswith(('assets/','3d/')) else rel)\n"
        "  files[sub]=open(p,'rb').read()\n"
        "if chk: print(f'[CHECK] PASS ({len(files)} file(s) validated)')\n"
        "sigs=[{'name':k,'size':len(v),'hash':hashlib.sha256(v).hexdigest()} for k,v in files.items()]\n"
        "man={'id':mod_id,'name':mod_id,'version':'1.0.0','author':'basgame1','description':'Packed with rpf_tool','permissions':{'load_assets':True,'load_scripts':False,'load_code':False},'signatures':sigs+[{'name':'mod.json','size':0,'hash':'0'*64}]}\n"
        "while True:\n"
        " raw0=json.dumps(man,indent=2).encode()\n"
        " if man['signatures'][-1]['size']==len(raw0): break\n"
        " man['signatures'][-1]['size']=len(raw0)\n"
        "man['signatures'][-1]['hash']=hashlib.sha256(raw0).hexdigest()\n"
        "raw=json.dumps(man,indent=2).encode()\n"
        "os.makedirs(os.path.dirname(out_zip) or '.', exist_ok=True)\n"
        "with zipfile.ZipFile(out_zip,'w',zipfile.ZIP_DEFLATED) as zf:\n"
        " zf.writestr('mod.json',raw)\n"
        " for k,v in files.items(): zf.writestr(k,v)\n"
        "print(f'Packed {len(files)} file(s) -> {out_zip}')\n";
    return run_py_inline(py, folder, out_zip, id, chk);
}

static void print_usage(const char *argv0) {
    char hdr[256];
    snprintf(hdr, sizeof(hdr), "MDK Multipurpose Tool (%s) - RPF9 / TTPF / 3D / Mod Packer", argv0);
    print_gtavi_gradient(hdr);
    printf("\n\n");
    print_gtavi_gradient("Subcommands:");
    printf("\n");
    fprintf(stdout,
            "  %s inspect <archive.rpf|container.ttpf>          Inspect RPF9/RDS5 archive header\n"
            "  %s list <container.ttpf> [limit]                 List ETPF texture entries\n"
            "  %s dump-header <archive> <out.bin>               Dump raw archive header\n"
            "  %s tex-index <game_dir> <out.idx>                Build MDKT texture index\n"
            "  %s tex-find <index.idx> <name|0xhash>            Find texture container by name/hash\n"
            "  %s tex-catalog <index.idx> <out.txt>             Export classified texture catalog\n"
            "  %s tex-pull <game_dir> <index.idx> <q> <out>     Extract raw texture bytes\n"
            "  %s rpf9-names <game_dir> <out_names.json>        Build RPF9 identifier dictionary\n"
            "  %s rpf9-unpack <game_dir> <rpf> <out> [names]    Decrypt & extract RPF9 archive\n"
            "  %s tex-export <game_dir> <regex> <out> [--png]   Export embedded DDS/PNG textures\n"
            "  %s models-index <game_dir> <archive>             Index 3D models via SixNG\n"
            "  %s models-list <game_dir> <regex>                List indexed 3D models\n"
            "  %s models-extract <game_dir> <regex> <out_dir>   Extract GLB models + textures\n\n",
            argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0, argv0);
    print_gtavi_gradient("Pipeline Flags:");
    printf("\n");
    fprintf(stdout,
            "  -h,  --help                                      Show this help message\n"
            "  -g,  --grep <pattern> [-w|--where <path>]        Search files & .sixng-work indexes (default: pwd)\n"
            "  -me, --model-extract <pattern>                   Extract model (--format 3d|png|ttpf, --out <dir>)\n"
            "  -mi, --model-info <dir_or_pattern>               Show model buffers, materials & texture info\n"
            "  -bt, --build-texture <input> [--out|-o <dir>]    Convert PNG/JPG/TGA/GLB into game-ready DDS/assets\n"
            "  -p,  --pack <folder> [--out <zip>] [--check|-ch] Validate (--check) and pack signed mod .zip\n"
            "       --game <dir> | --modid <id>                 Optional game root / mod ID override\n");
}

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    if (argv[1][0] == '-') {
        const char *grep_pat = NULL, *where_path = NULL, *me_pat = NULL;
        const char *fmt = "3d", *out_dir = NULL, *mi_target = NULL;
        const char *bt_in = NULL, *pack_dir = NULL, *game_dir = NULL, *mod_id = NULL;
        int do_check = 0;

        for (int i = 1; i < argc; i++) {
            const char *a = argv[i];
            if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
                print_usage(argv[0]);
                return 0;
            }
            else if ((strcmp(a, "--grep") == 0 || strcmp(a, "-g") == 0) && i + 1 < argc) grep_pat = argv[++i];
            else if ((strcmp(a, "--where") == 0 || strcmp(a, "-w") == 0) && i + 1 < argc) where_path = argv[++i];
            else if ((strcmp(a, "--model-extract") == 0 || strcmp(a, "-me") == 0) && i + 1 < argc) me_pat = argv[++i];
            else if (strcmp(a, "--format") == 0 && i + 1 < argc) fmt = argv[++i];
            else if ((strcmp(a, "--out") == 0 || strcmp(a, "-o") == 0) && i + 1 < argc) out_dir = argv[++i];
            else if ((strcmp(a, "--model-info") == 0 || strcmp(a, "-mi") == 0) && i + 1 < argc) mi_target = argv[++i];
            else if ((strcmp(a, "--build-texture") == 0 || strcmp(a, "-bt") == 0) && i + 1 < argc) bt_in = argv[++i];
            else if ((strcmp(a, "--pack") == 0 || strcmp(a, "-p") == 0) && i + 1 < argc) pack_dir = argv[++i];
            else if ((strcmp(a, "--game") == 0 || strcmp(a, "--root") == 0) && i + 1 < argc) game_dir = argv[++i];
            else if ((strcmp(a, "--modid") == 0 && i + 1 < argc)) mod_id = argv[++i];
            else if (strcmp(a, "--check") == 0 || strcmp(a, "-ch") == 0) do_check = 1;
            else { log_err("Unknown or incomplete flag. Use --help."); print_usage(argv[0]); return 1; }
        }

        const char *gdir = resolve_game_dir(game_dir);
        if (grep_pat) { log_info("Running --grep search..."); return cmd_flag_grep(grep_pat, where_path); }
        if (me_pat)   { log_info("Extracting model..."); return cmd_flag_model_extract(gdir, me_pat, fmt, out_dir); }
        if (mi_target) { log_info("Inspecting model info..."); return cmd_flag_model_info(gdir, mi_target); }
        if (bt_in)    { log_info("Building texture/asset..."); return cmd_flag_build_texture(bt_in, out_dir); }
        if (pack_dir) { log_info("Packing mod archive..."); return cmd_flag_pack(pack_dir, out_dir, mod_id, do_check); }
        print_usage(argv[0]);
        return 1;
    }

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
