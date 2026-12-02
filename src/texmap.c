#include "modloader.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC_MDKT 0x544B444Du
#define MAX_TEX_OVERRIDES 256

typedef struct {
    uint32_t hash;
    uint16_t file_id;
    uint16_t tex_idx;
    uint32_t desc0;
    uint32_t desc1;
} TexIdxEntry;

typedef struct {
    uint32_t hash;
    char key[64];
    char path[MAX_PATH];
} TexOverride;

static char **g_idxFiles = NULL;
static uint32_t g_idxFileCount = 0;
static TexIdxEntry *g_idxEntries = NULL;
static uint32_t g_idxTexCount = 0;

static TexOverride g_overrides[MAX_TEX_OVERRIDES];
static uint32_t g_overrideCount = 0;

static TexOverride g_names[MAX_TEX_OVERRIDES];
static uint32_t g_nameCount = 0;

uint32_t texmap_joaat(const char *s) {
    uint32_t h = 0;
    if (!s) return 0;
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

static uint32_t parse_query_hash(const char *q) {
    if (!q) return 0;
    if ((q[0] == '0') && (q[1] == 'x' || q[1] == 'X')) {
        return (uint32_t)strtoul(q, NULL, 16);
    }
    return texmap_joaat(q);
}

static bool idx_find_hash(uint32_t target, char *out_container, size_t cap, uint32_t *out_entry) {
    if (!g_idxEntries || g_idxTexCount == 0) return false;
    uint32_t lo = 0, hi = g_idxTexCount;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (g_idxEntries[mid].hash < target) lo = mid + 1;
        else hi = mid;
    }
    if (lo < g_idxTexCount && g_idxEntries[lo].hash == target) {
        uint16_t fid = g_idxEntries[lo].file_id;
        if (out_container && cap > 0 && fid < g_idxFileCount && g_idxFiles[fid]) {
            snprintf(out_container, cap, "data/ttdb/%s", g_idxFiles[fid]);
        }
        if (out_entry) *out_entry = g_idxEntries[lo].tex_idx;
        return true;
    }
    return false;
}

bool texmap_find(const char *name_or_hash, char *out_path, size_t cap, uint32_t *out_entry) {
    uint32_t h = parse_query_hash(name_or_hash);
    for (uint32_t i = 0; i < g_overrideCount; i++) {
        if (g_overrides[i].hash == h || _stricmp(g_overrides[i].key, name_or_hash) == 0) {
            if (out_path && cap > 0) snprintf(out_path, cap, "%s", g_overrides[i].path);
            if (out_entry) *out_entry = 0;
            return true;
        }
    }
    return idx_find_hash(h, out_path, cap, out_entry);
}

bool texmap_override(const char *name_or_hash, const char *replacement_path) {
    if (!name_or_hash || !replacement_path || g_overrideCount >= MAX_TEX_OVERRIDES) return false;
    uint32_t h = parse_query_hash(name_or_hash);

    for (uint32_t i = 0; i < g_overrideCount; i++) {
        if (g_overrides[i].hash == h) {
            snprintf(g_overrides[i].path, sizeof(g_overrides[i].path), "%s", replacement_path);
            return true;
        }
    }

    TexOverride *ov = &g_overrides[g_overrideCount++];
    ov->hash = h;
    snprintf(ov->key, sizeof(ov->key), "%s", name_or_hash);
    snprintf(ov->path, sizeof(ov->path), "%s", replacement_path);

    char container[MAX_PATH] = {0};
    uint32_t entry = 0;
    if (idx_find_hash(h, container, sizeof(container), &entry)) {
        const char *base = strrchr(container, '/');
        base = base ? base + 1 : container;
        char rule[MAX_PATH * 2];
        snprintf(rule, sizeof(rule), "%s=%s", base, replacement_path);
        hook_register_asset(rule);
    } else {
        hook_register_asset(replacement_path);
    }
    return true;
}

bool texmap_resolve_gtavi_asset(const char *extracted_path, const char *filename) {
    if (!extracted_path || !filename) return false;
    if (_strnicmp(filename, "gtavi_", 6) != 0) return false;

    char key[64];
    snprintf(key, sizeof(key), "%s", filename + 6);
    char *dot = strrchr(key, '.');
    if (dot) *dot = '\0';
    if (key[0] == '\0') return false;

    const char *target = NULL;
    for (uint32_t i = 0; i < g_nameCount; i++) {
        if (_stricmp(g_names[i].key, key) == 0) {
            target = g_names[i].path;
            break;
        }
    }

    char resolved[MAX_PATH] = {0};
    uint32_t entry = 0;
    if (target) {
        if (target[0] == '0' && (target[1] == 'x' || target[1] == 'X')) {
            if (!idx_find_hash(parse_query_hash(target), resolved, sizeof(resolved), &entry)) return false;
            target = resolved;
        }
    } else if (idx_find_hash(texmap_joaat(key), resolved, sizeof(resolved), &entry)) {
        target = resolved;
    } else {
        return false;
    }

    const char *base = strrchr(target, '/');
    const char *bslash = strrchr(target, '\\');
    if (bslash && (!base || bslash > base)) base = bslash;
    base = base ? base + 1 : target;

    char rule[MAX_PATH * 2];
    snprintf(rule, sizeof(rule), "%s=%s", base, extracted_path);
    hook_register_asset(rule);

    char msg[MAX_PATH * 2];
    snprintf(msg, sizeof(msg), "[TexMap] Routed %s -> %s", filename, base);
    log_line_utf8(msg);
    return true;
}

static void load_idx_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint32_t hdr[3] = {0};
    if (fread(hdr, sizeof(uint32_t), 3, f) != 3 || hdr[0] != MAGIC_MDKT || hdr[1] == 0 || hdr[2] == 0) {
        fclose(f);
        return;
    }
    uint32_t fcnt = hdr[1], tcnt = hdr[2];
    char **files = (char **)calloc(fcnt, sizeof(char *));
    TexIdxEntry *entries = (TexIdxEntry *)malloc((size_t)tcnt * sizeof(TexIdxEntry));
    if (!files || !entries) {
        free(files);
        free(entries);
        fclose(f);
        return;
    }
    char buf[512];
    for (uint32_t i = 0; i < fcnt; i++) {
        size_t pos = 0;
        int c;
        while ((c = fgetc(f)) != EOF && c != 0) {
            if (pos + 1 < sizeof(buf)) buf[pos++] = (char)c;
        }
        buf[pos] = '\0';
        files[i] = (char *)malloc(pos + 1);
        if (files[i]) memcpy(files[i], buf, pos + 1);
    }
    if (fread(entries, sizeof(TexIdxEntry), tcnt, f) != tcnt) {
        for (uint32_t i = 0; i < fcnt; i++) free(files[i]);
        free(files);
        free(entries);
        fclose(f);
        return;
    }
    fclose(f);
    g_idxFiles = files;
    g_idxFileCount = fcnt;
    g_idxEntries = entries;
    g_idxTexCount = tcnt;

    char msg[128];
    snprintf(msg, sizeof(msg), "[TexMap] Indexed %u textures across %u .ttpf containers.", tcnt, fcnt);
    log_line_utf8(msg);
}

void texmap_init(void) {
    char idx_path[MAX_PATH];
    mod_make_rel_path_a(idx_path, sizeof(idx_path), "mods\\texture_map.idx");
    load_idx_file(idx_path);

    char names_path[MAX_PATH];
    mod_make_rel_path_a(names_path, sizeof(names_path), "mods\\textures\\names.txt");
    FILE *nf = fopen(names_path, "r");
    if (nf) {
        char line[MAX_PATH * 2];
        while (fgets(line, sizeof(line), nf) && g_nameCount < MAX_TEX_OVERRIDES) {
            size_t n = strlen(line);
            while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = '\0';
            if (line[0] == '\0' || line[0] == '#') continue;
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            char *sp = strchr(eq + 1, ' ');
            if (sp) *sp = '\0';
            TexOverride *nm = &g_names[g_nameCount++];
            nm->hash = texmap_joaat(line);
            snprintf(nm->key, sizeof(nm->key), "%s", line);
            snprintf(nm->path, sizeof(nm->path), "%s", eq + 1);
        }
        fclose(nf);
    }

    char map_path[MAX_PATH];
    mod_make_rel_path_a(map_path, sizeof(map_path), "mods\\textures\\map.txt");
    FILE *fp = fopen(map_path, "r");
    if (!fp) return;
    char line[MAX_PATH * 2];
    while (fgets(line, sizeof(line), fp)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = '\0';
        if (line[0] == '\0' || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        texmap_override(line, eq + 1);
    }
    fclose(fp);
}

void texmap_stats(uint32_t *out_indexed, uint32_t *out_overrides) {
    if (out_indexed) *out_indexed = g_idxTexCount;
    if (out_overrides) *out_overrides = g_overrideCount;
}
