#include "modloader.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const uint8_t *src;
    size_t len;
    size_t pos;
    uint32_t bitbuf;
    int bitcnt;
    uint8_t *out;
    size_t out_len;
    size_t out_cap;
} InflateState;

typedef struct {
    int16_t counts[16];
    int16_t symbols[320];
} HuffTable;

static int inf_bits(InflateState *s, int n) {
    while (s->bitcnt < n) {
        if (s->pos >= s->len) return -1;
        s->bitbuf |= (uint32_t)s->src[s->pos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    int val = (int)(s->bitbuf & ((1U << n) - 1U));
    s->bitbuf >>= n;
    s->bitcnt -= n;
    return val;
}

static int huff_build(HuffTable *h, const uint8_t *lengths, int num) {
    int offs[16];
    memset(h->counts, 0, sizeof(h->counts));
    for (int i = 0; i < num; ++i) {
        if (lengths[i] > 15) return -1;
        h->counts[lengths[i]]++;
    }
    if (h->counts[0] == num) return 0;
    int left = 1;
    for (int len = 1; len <= 15; ++len) {
        left <<= 1;
        left -= h->counts[len];
        if (left < 0) return -1;
    }
    offs[1] = 0;
    for (int len = 1; len < 15; ++len) {
        offs[len + 1] = offs[len] + h->counts[len];
    }
    for (int sym = 0; sym < num; ++sym) {
        if (lengths[sym] != 0) h->symbols[offs[lengths[sym]]++] = (int16_t)sym;
    }
    return 0;
}

static int huff_decode(InflateState *s, const HuffTable *h) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= 15; ++len) {
        int b = inf_bits(s, 1);
        if (b < 0) return -1;
        code |= b;
        int count = h->counts[len];
        if (code - count < first) return h->symbols[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inf_emit(InflateState *s, uint8_t byte) {
    if (s->out_len >= s->out_cap) {
        size_t next = s->out_cap ? s->out_cap * 2 : 4096;
        uint8_t *p = (uint8_t *)realloc(s->out, next);
        if (!p) return -1;
        s->out = p;
        s->out_cap = next;
    }
    s->out[s->out_len++] = byte;
    return 0;
}

static int inflate_codes(InflateState *s, const HuffTable *lit, const HuffTable *dist) {
    static const uint16_t lbase[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t lext[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dbase[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,
        1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dext[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };

    for (;;) {
        int sym = huff_decode(s, lit);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (inf_emit(s, (uint8_t)sym) != 0) return -1;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return -1;
            int ex = lext[sym] ? inf_bits(s, lext[sym]) : 0;
            if (ex < 0) return -1;
            size_t len = (size_t)lbase[sym] + (size_t)ex;
            int dsym = huff_decode(s, dist);
            if (dsym < 0 || dsym >= 30) return -1;
            int dex = dext[dsym] ? inf_bits(s, dext[dsym]) : 0;
            if (dex < 0) return -1;
            size_t distance = (size_t)dbase[dsym] + (size_t)dex;
            if (distance == 0 || distance > s->out_len) return -1;
            while (len--) {
                uint8_t b = s->out[s->out_len - distance];
                if (inf_emit(s, b) != 0) return -1;
            }
        }
    }
}

static bool inflate_raw(const uint8_t *src, size_t src_len, size_t expected_len, uint8_t **out_buf, size_t *out_len) {
    InflateState s;
    memset(&s, 0, sizeof(s));
    s.src = src;
    s.len = src_len;
    s.out_cap = expected_len ? expected_len : 1024;
    s.out = (uint8_t *)malloc(s.out_cap);
    if (!s.out) return false;

    int last = 0;
    do {
        last = inf_bits(&s, 1);
        int type = inf_bits(&s, 2);
        if (last < 0 || type < 0) { free(s.out); return false; }

        if (type == 0) {
            s.bitbuf = 0;
            s.bitcnt = 0;
            if (s.pos + 4 > s.len) { free(s.out); return false; }
            uint16_t blen = (uint16_t)s.src[s.pos] | ((uint16_t)s.src[s.pos + 1] << 8);
            uint16_t nlen = (uint16_t)s.src[s.pos + 2] | ((uint16_t)s.src[s.pos + 3] << 8);
            s.pos += 4;
            if ((uint16_t)(blen ^ 0xFFFFU) != nlen || s.pos + blen > s.len) {
                free(s.out);
                return false;
            }
            for (uint16_t i = 0; i < blen; ++i) {
                if (inf_emit(&s, s.src[s.pos++]) != 0) { free(s.out); return false; }
            }
        } else if (type == 1 || type == 2) {
            HuffTable lit, dist;
            if (type == 1) {
                uint8_t ll[288], dl[32];
                for (int i = 0; i <= 143; ++i) ll[i] = 8;
                for (int i = 144; i <= 255; ++i) ll[i] = 9;
                for (int i = 256; i <= 279; ++i) ll[i] = 7;
                for (int i = 280; i <= 287; ++i) ll[i] = 8;
                for (int i = 0; i < 32; ++i) dl[i] = 5;
                huff_build(&lit, ll, 288);
                huff_build(&dist, dl, 32);
            } else {
                static const uint8_t order[19] = {
                    16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
                };
                int hlit = inf_bits(&s, 5) + 257;
                int hdist = inf_bits(&s, 5) + 1;
                int hclen = inf_bits(&s, 4) + 4;
                if (hlit > 286 || hdist > 30 || hlit < 257 || hdist < 1) { free(s.out); return false; }
                uint8_t clen[19];
                memset(clen, 0, sizeof(clen));
                for (int i = 0; i < hclen; ++i) {
                    int v = inf_bits(&s, 3);
                    if (v < 0) { free(s.out); return false; }
                    clen[order[i]] = (uint8_t)v;
                }
                HuffTable clh;
                if (huff_build(&clh, clen, 19) != 0) { free(s.out); return false; }
                uint8_t lengths[320];
                int idx = 0;
                while (idx < hlit + hdist) {
                    int sym = huff_decode(&s, &clh);
                    if (sym < 0) { free(s.out); return false; }
                    if (sym < 16) {
                        lengths[idx++] = (uint8_t)sym;
                    } else {
                        int rep = 0;
                        uint8_t val = 0;
                        if (sym == 16) {
                            if (idx == 0) { free(s.out); return false; }
                            val = lengths[idx - 1];
                            int r = inf_bits(&s, 2);
                            if (r < 0) { free(s.out); return false; }
                            rep = 3 + r;
                        } else if (sym == 17) {
                            int r = inf_bits(&s, 3);
                            if (r < 0) { free(s.out); return false; }
                            rep = 3 + r;
                        } else {
                            int r = inf_bits(&s, 7);
                            if (r < 0) { free(s.out); return false; }
                            rep = 11 + r;
                        }
                        if (idx + rep > hlit + hdist) { free(s.out); return false; }
                        while (rep--) lengths[idx++] = val;
                    }
                }
                if (huff_build(&lit, lengths, hlit) != 0 ||
                    huff_build(&dist, lengths + hlit, hdist) != 0) {
                    free(s.out);
                    return false;
                }
            }
            if (inflate_codes(&s, &lit, &dist) != 0) { free(s.out); return false; }
        } else {
            free(s.out);
            return false;
        }
    } while (!last);

    *out_buf = s.out;
    *out_len = s.out_len;
    return true;
}

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void mkdirs_a(const char *path) {
    char tmp[MAX_PATH * 2];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp; *p; ++p) {
        if (*p == '/') *p = '\\';
    }
    for (char *p = tmp; *p; ++p) {
        if (*p == '\\') {
            if (p != tmp && *(p - 1) != ':') {
                *p = '\0';
                CreateDirectoryA(tmp, NULL);
                *p = '\\';
            }
        }
    }
    CreateDirectoryA(tmp, NULL);
}

static bool sanitize_zip_rel(const char *in, char *out, size_t cap) {
    if (!in || !in[0]) return false;
    while (*in == '/' || *in == '\\') in++;
    if (!in[0] || strstr(in, "..") != NULL) return false;
    size_t n = 0;
    for (const char *p = in; *p && n + 1 < cap; ++p) {
        char c = (*p == '/') ? '\\' : *p;
        if (c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') return false;
        out[n++] = c;
    }
    out[n] = '\0';
    return n > 0;
}

static bool ends_with_ci(const char *s, const char *suf) {
    size_t sl = strlen(s);
    size_t fl = strlen(suf);
    return sl >= fl && _stricmp(s + sl - fl, suf) == 0;
}

static const char *skip_ws(const char *p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static const char *find_json_key(const char *json, const char *key) {
    char pat[128];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *cur = json;
    while ((cur = strstr(cur, pat)) != NULL) {
        const char *after = skip_ws(cur + strlen(pat));
        if (*after == ':') return skip_ws(after + 1);
        cur += strlen(pat);
    }
    return NULL;
}

static bool json_get_string(const char *json, const char *key, char *out, size_t cap) {
    out[0] = '\0';
    const char *v = find_json_key(json, key);
    if (!v || *v != '"') return false;
    v++;
    size_t n = 0;
    while (*v && *v != '"' && n + 1 < cap) {
        if (*v == '\\' && v[1]) v++;
        out[n++] = *v++;
    }
    out[n] = '\0';
    return true;
}

static bool json_perm_flag(const char *json, const char *perm_name, const char *alias) {
    const char *p = find_json_key(json, "permissions");
    if (!p) return false;
    char block[1024];
    char open = *p;
    char close = (open == '{') ? '}' : (open == '[') ? ']' : '\0';
    if (!close) return false;
    size_t n = 0;
    int depth = 0;
    const char *q = p;
    while (*q && n + 1 < sizeof(block)) {
        if (*q == open) depth++;
        else if (*q == close && --depth == 0) {
            block[n++] = *q++;
            break;
        }
        block[n++] = *q++;
    }
    block[n] = '\0';

    if (open == '{') {
        const char *keys[2] = { perm_name, alias };
        for (int k = 0; k < 2; ++k) {
            if (!keys[k]) continue;
            const char *v = find_json_key(block, keys[k]);
            if (v) return strncmp(v, "true", 4) == 0;
        }
        return false;
    }
    char q1[64], q2[64];
    snprintf(q1, sizeof(q1), "\"%s\"", perm_name);
    if (strstr(block, q1)) return true;
    if (alias) {
        snprintf(q2, sizeof(q2), "\"%s\"", alias);
        if (strstr(block, q2)) return true;
    }
    return false;
}

static void register_dir_files_recursive(const char *dir) {
    char pat[MAX_PATH * 2];
    snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pat, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char full[MAX_PATH * 2];
        snprintf(full, sizeof(full), "%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            register_dir_files_recursive(full);
        } else {
            hook_register_asset(full);
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

static void run_scripts_in_dir(const char *dir, const char *mod_id) {
    char pat[MAX_PATH * 2];
    snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pat, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char full[MAX_PATH * 2];
        snprintf(full, sizeof(full), "%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            run_scripts_in_dir(full, mod_id);
        } else if (ends_with_ci(fd.cFileName, ".script")) {
            char msg[MAX_PATH * 2 + 64];
            snprintf(msg, sizeof(msg), "[ModZip:%s] Executing script in console: %s", mod_id, fd.cFileName);
            log_line_utf8(msg);
            debug_set_enabled(true);
            printf("[ModZip:%s] Running %s...\n", mod_id, fd.cFileName);
            fflush(stdout);
            vm_run_script_file(full, true);
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

static void load_code_in_dir(const char *dir, const char *mod_id) {
    char pat[MAX_PATH * 2];
    snprintf(pat, sizeof(pat), "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pat, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        char full[MAX_PATH * 2];
        snprintf(full, sizeof(full), "%s\\%s", dir, fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            load_code_in_dir(full, mod_id);
        } else if (ends_with_ci(fd.cFileName, ".asi") || ends_with_ci(fd.cFileName, ".dll")) {
            char msg[MAX_PATH * 2 + 64];
            snprintf(msg, sizeof(msg), "[ModZip:%s] Loading native code: %s", mod_id, fd.cFileName);
            log_line_utf8(msg);
            code_load(full, X_BOOT, NULL);
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

static void check_modassets_links(const char *json, const char *pkg_dir, const char *mod_id) {
    char seen[16][MAX_PATH];
    int seen_count = 0;
    const char *cur = json;
    while (cur && *cur) {
        const char *f1 = strstr(cur, "modassets/");
        const char *f2 = strstr(cur, "modassets\\");
        const char *hit = (f1 && f2) ? (f1 < f2 ? f1 : f2) : (f1 ? f1 : f2);
        if (!hit) break;

        char link[MAX_PATH];
        size_t n = 0;
        const char *q = hit;
        while (*q && *q != '"' && *q != '\'' && n + 1 < sizeof(link)) {
            if (*q == '\\' && q[1] == '\\') q++;
            link[n++] = (*q == '/') ? '\\' : *q;
            q++;
        }
        link[n] = '\0';
        bool dup = false;
        for (int i = 0; i < seen_count; ++i) {
            if (_stricmp(seen[i], link) == 0) { dup = true; break; }
        }
        if (!dup) {
            if (seen_count < 16) snprintf(seen[seen_count++], MAX_PATH, "%s", link);
            char full[MAX_PATH * 6];
            snprintf(full, sizeof(full), "%s\\%s", pkg_dir, link);
            DWORD a = GetFileAttributesA(full);
            char msg[MAX_PATH * 2 + 64];
            snprintf(msg, sizeof(msg), "[ModZip:%s] modassets link %s (%s)",
                     mod_id, link, (a != INVALID_FILE_ATTRIBUTES) ? "ok" : "missing");
            log_line_utf8(msg);
        }
        cur = q;
    }
}

static void process_zip_package(const char *zip_path, const char *zip_filename) {
    FILE *fp = fopen(zip_path, "rb");
    if (!fp) return;
    fseek(fp, 0, SEEK_END);
    long fsz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsz < 22 || fsz > 128L * 1024L * 1024L) { fclose(fp); return; }

    uint8_t *zbuf = (uint8_t *)malloc((size_t)fsz);
    if (!zbuf || fread(zbuf, 1, (size_t)fsz, fp) != (size_t)fsz) {
        fclose(fp); free(zbuf); return;
    }
    fclose(fp);

    long eocd = -1;
    long min_off = (fsz > 65557L) ? (fsz - 65557L) : 0;
    for (long i = fsz - 22; i >= min_off; --i) {
        if (rd32(zbuf + i) == 0x06054B50U) { eocd = i; break; }
    }
    if (eocd < 0) { free(zbuf); return; }

    uint16_t entries = rd16(zbuf + eocd + 10);
    uint32_t cd_off = rd32(zbuf + eocd + 16);
    if ((long)cd_off >= fsz) { free(zbuf); return; }

    char stem[MAX_PATH];
    snprintf(stem, sizeof(stem), "%s", zip_filename);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = '\0';

    char rel_cache[MAX_PATH * 2];
    char pkg_dir[MAX_PATH * 4];
    snprintf(rel_cache, sizeof(rel_cache), "mods\\_cache\\%s", stem);
    mod_make_rel_path_a(pkg_dir, sizeof(pkg_dir), rel_cache);
    mkdirs_a(pkg_dir);

    char json_file[MAX_PATH * 5] = "";
    char detected_prefix[128] = "";

    uint32_t ptr = cd_off;
    for (uint16_t e = 0; e < entries && ptr + 46 <= (uint32_t)eocd; ++e) {
        if (rd32(zbuf + ptr) != 0x02014B50U) break;
        uint16_t method = rd16(zbuf + ptr + 10);
        uint32_t csize = rd32(zbuf + ptr + 20);
        uint32_t usize = rd32(zbuf + ptr + 24);
        uint16_t nlen = rd16(zbuf + ptr + 28);
        uint16_t xlen = rd16(zbuf + ptr + 30);
        uint16_t clen = rd16(zbuf + ptr + 32);
        uint32_t lfh_off = rd32(zbuf + ptr + 42);
        if (ptr + 46 + nlen + xlen + clen > (uint32_t)fsz) break;

        char raw_name[MAX_PATH];
        uint16_t copy_n = (nlen < MAX_PATH - 1) ? nlen : (uint16_t)(MAX_PATH - 1);
        memcpy(raw_name, zbuf + ptr + 46, copy_n);
        raw_name[copy_n] = '\0';
        ptr += 46U + nlen + xlen + clen;

        if (raw_name[0] && (raw_name[strlen(raw_name) - 1] == '/' || raw_name[strlen(raw_name) - 1] == '\\')) {
            continue;
        }
        if (lfh_off + 30 > (uint32_t)fsz || rd32(zbuf + lfh_off) != 0x04034B50U) continue;
        uint16_t l_nlen = rd16(zbuf + lfh_off + 26);
        uint16_t l_xlen = rd16(zbuf + lfh_off + 28);
        uint32_t data_off = lfh_off + 30U + l_nlen + l_xlen;
        if ((uint64_t)data_off + csize > (uint64_t)fsz) continue;

        char rel[MAX_PATH];
        if (!sanitize_zip_rel(raw_name, rel, sizeof(rel))) continue;

        if (_strnicmp(rel, "ziproot\\", 8) == 0) {
            memmove(rel, rel + 8, strlen(rel + 8) + 1);
        }
        if (!rel[0]) continue;

        uint8_t *payload = NULL;
        size_t payload_len = 0;
        bool need_free = false;
        if (method == 0) {
            payload = zbuf + data_off;
            payload_len = csize;
        } else if (method == 8) {
            if (!inflate_raw(zbuf + data_off, csize, usize, &payload, &payload_len)) continue;
            need_free = true;
        } else {
            continue;
        }

        char full[MAX_PATH * 5];
        snprintf(full, sizeof(full), "%s\\%s", pkg_dir, rel);
        char parent[MAX_PATH * 5];
        snprintf(parent, sizeof(parent), "%s", full);
        char *sl = strrchr(parent, '\\');
        if (sl) { *sl = '\0'; mkdirs_a(parent); }

        FILE *out = fopen(full, "wb");
        if (out) {
            if (payload_len > 0) fwrite(payload, 1, payload_len, out);
            fclose(out);
            if (!strchr(rel, '\\') && ends_with_ci(rel, ".json") && !json_file[0]) {
                snprintf(json_file, sizeof(json_file), "%s", full);
            } else if (!json_file[0] && ends_with_ci(rel, ".json")) {
                char *first_sl = strchr(rel, '\\');
                if (first_sl && !strchr(first_sl + 1, '\\') && _stricmp(first_sl + 1, "mod.json") == 0) {
                    size_t plen = (size_t)(first_sl - rel);
                    if (plen < sizeof(detected_prefix)) {
                        memcpy(detected_prefix, rel, plen);
                        detected_prefix[plen] = '\0';
                    }
                    snprintf(json_file, sizeof(json_file), "%s", full);
                }
            }
        }
        if (need_free) free(payload);
    }
    free(zbuf);

    if (!json_file[0]) {
        log_line_utf8("[ModZip] Skipping archive without manifest JSON.");
        return;
    }

    FILE *jfp = fopen(json_file, "rb");
    if (!jfp) return;
    fseek(jfp, 0, SEEK_END);
    long jsz = ftell(jfp);
    fseek(jfp, 0, SEEK_SET);
    if (jsz <= 0 || jsz > 262144L) { fclose(jfp); return; }
    char *json = (char *)malloc((size_t)jsz + 1);
    if (!json) { fclose(jfp); return; }
    fread(json, 1, (size_t)jsz, jfp);
    json[jsz] = '\0';
    fclose(jfp);

    char name[128] = "", id[MAX_PATH] = "", author[128] = "";
    json_get_string(json, "name", name, sizeof(name));
    json_get_string(json, "id", id, sizeof(id));
    json_get_string(json, "author", author, sizeof(author));
    if (!id[0]) snprintf(id, sizeof(id), "%s", stem);

    bool p_assets  = json_perm_flag(json, "load_assets", "assets");
    bool p_scripts = json_perm_flag(json, "load_scripts", "scripts") ||
                     json_perm_flag(json, "load_script", "script");
    bool p_code    = json_perm_flag(json, "load_code", "code");

    char active_root[MAX_PATH * 5];
    if (detected_prefix[0]) {
        snprintf(active_root, sizeof(active_root), "%s\\%s", pkg_dir, detected_prefix);
    } else {
        snprintf(active_root, sizeof(active_root), "%s", pkg_dir);
    }

    char info[512];
    snprintf(info, sizeof(info),
             "[ModZip] Loaded '%s' (id=%s author=%s) perms[assets=%d scripts=%d code=%d]",
             name[0] ? name : stem, id, author[0] ? author : "unknown",
             p_assets ? 1 : 0, p_scripts ? 1 : 0, p_code ? 1 : 0);
    log_line_utf8(info);

    check_modassets_links(json, active_root, id);

    char sub[MAX_PATH * 6];
    snprintf(sub, sizeof(sub), "%s\\assets", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        if (p_assets) register_dir_files_recursive(sub);
        else log_line_utf8("[Security] Blocked ziproot/assets (load_assets permission denied).");
    }

    snprintf(sub, sizeof(sub), "%s\\3d", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        if (p_assets) register_dir_files_recursive(sub);
        else log_line_utf8("[Security] Blocked ziproot/3d (load_assets permission denied).");
    }

    snprintf(sub, sizeof(sub), "%s\\code", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        if (p_code) load_code_in_dir(sub, id);
        else log_line_utf8("[Security] Blocked ziproot/code (load_code permission denied).");
    }

    snprintf(sub, sizeof(sub), "%s\\script", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        if (p_scripts) run_scripts_in_dir(sub, id);
        else log_line_utf8("[Security] Blocked ziproot/script (load_scripts permission denied).");
    }

    snprintf(sub, sizeof(sub), "%s\\custom", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        char cmsg[MAX_PATH * 7 + 64];
        snprintf(cmsg, sizeof(cmsg), "[ModZip:%s] Registered custom folder: %s", id, sub);
        log_line_utf8(cmsg);
    }

    free(json);
}

void modzip_boot_packages(void) {
    char pat[MAX_PATH + 32];
    mod_make_rel_path_a(pat, sizeof(pat), "mods\\*.zip");
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(pat, &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            char rel[MAX_PATH + 16];
            char full[MAX_PATH + 32];
            snprintf(rel, sizeof(rel), "mods\\%s", fd.cFileName);
            mod_make_rel_path_a(full, sizeof(full), rel);
            process_zip_package(full, fd.cFileName);
        }
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}
