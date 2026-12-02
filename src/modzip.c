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

static bool is_texture_ext(const char *filename) {
    const char *dot = strrchr(filename, '.');
    if (!dot) return false;
    return _stricmp(dot, ".ttpf") == 0 || _stricmp(dot, ".dds") == 0 ||
           _stricmp(dot, ".ytd") == 0  || _stricmp(dot, ".png") == 0 ||
           _stricmp(dot, ".tga") == 0  || _stricmp(dot, ".jpg") == 0;
}

static bool has_mod_prefix(const char *filename, const char *mod_id) {
    if (!mod_id || !mod_id[0]) return false;
    size_t n = strlen(mod_id);
    return _strnicmp(filename, mod_id, n) == 0 && filename[n] == '_';
}

static void register_dir_files_recursive(const char *dir, const char *mod_id) {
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
            register_dir_files_recursive(full, mod_id);
        } else if (is_texture_ext(fd.cFileName)) {
            if (_strnicmp(fd.cFileName, "gtavi_", 6) == 0) {
                if (!texmap_resolve_gtavi_asset(full, fd.cFileName)) {
                    char msg[MAX_PATH + 96];
                    snprintf(msg, sizeof(msg), "[TexMap] Unknown stock texture '%s' (skipped to prevent collision)", fd.cFileName);
                    log_line_utf8(msg);
                }
            } else if (has_mod_prefix(fd.cFileName, mod_id)) {
                hook_register_asset(full);
            } else {
                char msg[MAX_PATH * 2 + 128];
                snprintf(msg, sizeof(msg),
                         "[TexMap] Rejected texture '%s' (mod '%s'): must start with gtavi_ (stock) or %s_ (custom)",
                         fd.cFileName, mod_id ? mod_id : "", mod_id ? mod_id : "<modid>");
                log_line_utf8(msg);
            }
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
        } else if (vm_is_script_ext(fd.cFileName)) {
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
        } else if (code_is_supported_ext(fd.cFileName)) {
            char msg[MAX_PATH * 2 + 64];
            snprintf(msg, sizeof(msg), "[ModZip:%s] Loading mod code: %s", mod_id, fd.cFileName);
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

typedef struct {
    char rel[MAX_PATH];
    char norm[MAX_PATH];
    uint8_t *data;
    size_t len;
    char sha256[65];
} ZipMemEntry;

typedef struct {
    char name[MAX_PATH];
    uint64_t size;
    char hash[65];
    bool matched;
} SigEntry;

static void sha256_hex(const uint8_t *data, size_t len, char out_hex[65]) {
    static const uint32_t k[64] = {
        0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
        0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
        0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
        0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
        0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
        0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
        0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
        0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
    };
    uint32_t h[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    size_t rem = len % 64;
    size_t pad_len = (rem < 56) ? (56 - rem) : (120 - rem);
    size_t total = len + pad_len + 8;
    uint8_t block[64];
    uint64_t bitlen = (uint64_t)len * 8ULL;

    for (size_t off = 0; off < total; off += 64) {
        for (size_t i = 0; i < 64; ++i) {
            size_t pos = off + i;
            if (pos < len) block[i] = data[pos];
            else if (pos == len) block[i] = 0x80;
            else if (pos >= total - 8) block[i] = (uint8_t)((bitlen >> ((total - 1 - pos) * 8)) & 0xFFu);
            else block[i] = 0;
        }
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
                   ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = ((w[i - 15] >> 7) | (w[i - 15] << 25)) ^ ((w[i - 15] >> 18) | (w[i - 15] << 14)) ^ (w[i - 15] >> 3);
            uint32_t s1 = ((w[i - 2] >> 17) | (w[i - 2] << 15)) ^ ((w[i - 2] >> 19) | (w[i - 2] << 13)) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = ((e >> 6) | (e << 26)) ^ ((e >> 11) | (e << 21)) ^ ((e >> 25) | (e << 7));
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = ((a >> 2) | (a << 30)) ^ ((a >> 13) | (a << 19)) ^ ((a >> 22) | (a << 10));
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    for (int i = 0; i < 8; ++i) snprintf(out_hex + i * 8, 9, "%08x", h[i]);
    out_hex[64] = '\0';
}

static void norm_fwd_slashes(const char *in, char *out, size_t cap) {
    size_t i = 0;
    while (in[i] && i + 1 < cap) {
        out[i] = (in[i] == '\\') ? '/' : in[i];
        i++;
    }
    out[i] = '\0';
}

static bool json_get_u64(const char *json, const char *key, uint64_t *out_val) {
    const char *v = find_json_key(json, key);
    if (!v || !isdigit((unsigned char)*v)) return false;
    uint64_t val = 0;
    while (isdigit((unsigned char)*v)) {
        val = val * 10ULL + (uint64_t)(*v - '0');
        v++;
    }
    *out_val = val;
    return true;
}

static bool verify_zip_signatures(const char *json, size_t jsz, const char *manifest_norm,
                                  const ZipMemEntry *items, size_t item_count, const char *mod_id) {
    const char *sp = find_json_key(json, "signatures");
    if (!sp || *sp != '[') {
        char msg[256];
        snprintf(msg, sizeof(msg), "[Security] Rejected mod '%s': missing signatures array.", mod_id);
        log_line_utf8(msg);
        return false;
    }

    int depth = 0;
    const char *arr_end = NULL;
    for (const char *q = sp; *q; ++q) {
        if (*q == '[') depth++;
        else if (*q == ']' && --depth == 0) { arr_end = q; break; }
    }
    if (!arr_end) return false;

    size_t sig_cap = item_count + 8;
    SigEntry *sigs = (SigEntry *)calloc(sig_cap, sizeof(SigEntry));
    if (!sigs) return false;
    size_t sig_count = 0;

    const char *cur = sp + 1;
    while (cur < arr_end) {
        while (cur < arr_end && *cur != '{') cur++;
        if (cur >= arr_end) break;
        int od = 0;
        const char *oend = NULL;
        for (const char *q = cur; q < arr_end; ++q) {
            if (*q == '{') od++;
            else if (*q == '}' && --od == 0) { oend = q; break; }
        }
        if (!oend) { free(sigs); return false; }

        size_t olen = (size_t)(oend - cur + 1);
        char *obj = (char *)malloc(olen + 1);
        if (!obj) { free(sigs); return false; }
        memcpy(obj, cur, olen);
        obj[olen] = '\0';

        if (sig_count < sig_cap) {
            char raw_nm[MAX_PATH] = "";
            uint64_t sz = 0;
            char hs[65] = "";
            bool ok = json_get_string(obj, "name", raw_nm, sizeof(raw_nm)) &&
                      json_get_u64(obj, "size", &sz) &&
                      json_get_string(obj, "hash", hs, sizeof(hs)) &&
                      strlen(hs) == 64;
            if (!ok) {
                free(obj);
                free(sigs);
                return false;
            }
            norm_fwd_slashes(raw_nm, sigs[sig_count].name, sizeof(sigs[sig_count].name));
            sigs[sig_count].size = sz;
            memcpy(sigs[sig_count].hash, hs, 65);
            sigs[sig_count].matched = false;

            for (size_t k = 0; k < sig_count; ++k) {
                if (_stricmp(sigs[k].name, sigs[sig_count].name) == 0) {
                    free(obj);
                    free(sigs);
                    return false;
                }
            }
            sig_count++;
        }
        free(obj);
        cur = oend + 1;
    }

    if (sig_count != item_count) {
        char msg[256];
        snprintf(msg, sizeof(msg), "[Security] Rejected mod '%s': signature count (%zu) != zip entries (%zu).",
                 mod_id, sig_count, item_count);
        log_line_utf8(msg);
        free(sigs);
        return false;
    }

    for (size_t i = 0; i < item_count; ++i) {
        size_t match_idx = sig_count;
        for (size_t s = 0; s < sig_count; ++s) {
            if (_stricmp(items[i].norm, sigs[s].name) == 0) { match_idx = s; break; }
        }
        if (match_idx == sig_count || sigs[match_idx].matched) {
            char msg[320];
            snprintf(msg, sizeof(msg), "[Security] Rejected mod '%s': unsigned zip entry '%s'.",
                     mod_id, items[i].norm);
            log_line_utf8(msg);
            free(sigs);
            return false;
        }
        sigs[match_idx].matched = true;

        if ((uint64_t)items[i].len != sigs[match_idx].size) {
            char msg[320];
            snprintf(msg, sizeof(msg), "[Security] Rejected mod '%s': size mismatch for '%s'.",
                     mod_id, items[i].norm);
            log_line_utf8(msg);
            free(sigs);
            return false;
        }

        if (_stricmp(items[i].norm, manifest_norm) == 0) {
            char *tmp = (char *)malloc(jsz + 1);
            if (!tmp) { free(sigs); return false; }
            memcpy(tmp, json, jsz);
            tmp[jsz] = '\0';

            bool zeroed = false;
            const char *m_sp = find_json_key(tmp, "signatures");
            if (m_sp) {
                const char *mc = m_sp;
                while (*mc && *mc != ']') {
                    if (*mc == '{') {
                        const char *ne = strchr(mc, '}');
                        if (!ne) break;
                        size_t clen = (size_t)(ne - mc + 1);
                        char *cobj = (char *)malloc(clen + 1);
                        if (cobj) {
                            memcpy(cobj, mc, clen);
                            cobj[clen] = '\0';
                            char cnm[MAX_PATH] = "", nnorm[MAX_PATH] = "";
                            if (json_get_string(cobj, "name", cnm, sizeof(cnm))) {
                                norm_fwd_slashes(cnm, nnorm, sizeof(nnorm));
                                if (_stricmp(nnorm, manifest_norm) == 0) {
                                    const char *hv = find_json_key(cobj, "hash");
                                    if (hv && *hv == '"' && strlen(hv + 1) >= 64) {
                                        size_t rel_off = (size_t)((mc - tmp) + (hv + 1 - cobj));
                                        memset(tmp + rel_off, '0', 64);
                                        zeroed = true;
                                    }
                                }
                            }
                            free(cobj);
                        }
                        if (zeroed) break;
                        mc = ne + 1;
                    } else {
                        mc++;
                    }
                }
            }
            char calc[65];
            sha256_hex((const uint8_t *)tmp, jsz, calc);
            free(tmp);
            if (!zeroed || _stricmp(calc, sigs[match_idx].hash) != 0) {
                char msg[256];
                snprintf(msg, sizeof(msg), "[Security] Rejected mod '%s': invalid manifest self-signature.", mod_id);
                log_line_utf8(msg);
                free(sigs);
                return false;
            }
        } else if (_stricmp(items[i].sha256, sigs[match_idx].hash) != 0) {
            char msg[320];
            snprintf(msg, sizeof(msg), "[Security] Rejected mod '%s': SHA-256 mismatch for '%s'.",
                     mod_id, items[i].norm);
            log_line_utf8(msg);
            free(sigs);
            return false;
        }
    }

    free(sigs);
    return true;
}

static void free_zip_entries(ZipMemEntry *items, size_t count) {
    if (!items) return;
    for (size_t i = 0; i < count; ++i) free(items[i].data);
    free(items);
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
    if ((long)cd_off >= fsz || entries == 0) { free(zbuf); return; }

    ZipMemEntry *items = (ZipMemEntry *)calloc(entries, sizeof(ZipMemEntry));
    if (!items) { free(zbuf); return; }
    size_t item_count = 0;
    size_t json_idx = (size_t)-1;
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
        if (lfh_off + 30 > (uint32_t)fsz || rd32(zbuf + lfh_off) != 0x04034B50U) {
            free_zip_entries(items, item_count); free(zbuf); return;
        }
        uint16_t l_nlen = rd16(zbuf + lfh_off + 26);
        uint16_t l_xlen = rd16(zbuf + lfh_off + 28);
        uint32_t data_off = lfh_off + 30U + l_nlen + l_xlen;
        if ((uint64_t)data_off + csize > (uint64_t)fsz) {
            free_zip_entries(items, item_count); free(zbuf); return;
        }

        char rel[MAX_PATH];
        if (!sanitize_zip_rel(raw_name, rel, sizeof(rel))) {
            free_zip_entries(items, item_count); free(zbuf); return;
        }
        if (_strnicmp(rel, "ziproot\\", 8) == 0) {
            memmove(rel, rel + 8, strlen(rel + 8) + 1);
        }
        if (!rel[0]) continue;

        char norm[MAX_PATH];
        norm_fwd_slashes(rel, norm, sizeof(norm));
        for (size_t k = 0; k < item_count; ++k) {
            if (_stricmp(items[k].norm, norm) == 0) {
                free_zip_entries(items, item_count); free(zbuf); return;
            }
        }

        uint8_t *payload = NULL;
        size_t payload_len = 0;
        if (method == 0) {
            payload_len = csize;
            payload = (uint8_t *)malloc(payload_len ? payload_len : 1);
            if (!payload) { free_zip_entries(items, item_count); free(zbuf); return; }
            if (payload_len) memcpy(payload, zbuf + data_off, payload_len);
        } else if (method == 8) {
            if (!inflate_raw(zbuf + data_off, csize, usize, &payload, &payload_len)) {
                free_zip_entries(items, item_count); free(zbuf); return;
            }
        } else {
            free_zip_entries(items, item_count); free(zbuf); return;
        }

        snprintf(items[item_count].rel, sizeof(items[item_count].rel), "%s", rel);
        snprintf(items[item_count].norm, sizeof(items[item_count].norm), "%s", norm);
        items[item_count].data = payload;
        items[item_count].len = payload_len;
        sha256_hex(payload, payload_len, items[item_count].sha256);

        if (json_idx == (size_t)-1 && ends_with_ci(rel, ".json")) {
            if (!strchr(rel, '\\')) {
                json_idx = item_count;
            } else {
                char *first_sl = strchr(rel, '\\');
                if (first_sl && !strchr(first_sl + 1, '\\') && _stricmp(first_sl + 1, "mod.json") == 0) {
                    size_t plen = (size_t)(first_sl - rel);
                    if (plen < sizeof(detected_prefix)) {
                        memcpy(detected_prefix, rel, plen);
                        detected_prefix[plen] = '\0';
                    }
                    json_idx = item_count;
                }
            }
        }
        item_count++;
    }
    free(zbuf);

    if (json_idx == (size_t)-1 || items[json_idx].len == 0 || items[json_idx].len > 262144U) {
        log_line_utf8("[ModZip] Skipping archive without valid manifest JSON.");
        free_zip_entries(items, item_count);
        return;
    }

    char *json = (char *)malloc(items[json_idx].len + 1);
    if (!json) { free_zip_entries(items, item_count); return; }
    memcpy(json, items[json_idx].data, items[json_idx].len);
    json[items[json_idx].len] = '\0';

    char stem[MAX_PATH];
    snprintf(stem, sizeof(stem), "%s", zip_filename);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = '\0';

    char name[128] = "", id[MAX_PATH] = "", author[128] = "";
    json_get_string(json, "name", name, sizeof(name));
    json_get_string(json, "id", id, sizeof(id));
    json_get_string(json, "author", author, sizeof(author));
    if (!id[0]) snprintf(id, sizeof(id), "%s", stem);

    if (!verify_zip_signatures(json, items[json_idx].len, items[json_idx].norm, items, item_count, id)) {
        free(json);
        free_zip_entries(items, item_count);
        return;
    }

    char rel_cache[MAX_PATH * 2];
    char pkg_dir[MAX_PATH * 4];
    snprintf(rel_cache, sizeof(rel_cache), "mods\\_cache\\%s", stem);
    mod_make_rel_path_a(pkg_dir, sizeof(pkg_dir), rel_cache);
    mkdirs_a(pkg_dir);

    for (size_t i = 0; i < item_count; ++i) {
        char full[MAX_PATH * 5];
        snprintf(full, sizeof(full), "%s\\%s", pkg_dir, items[i].rel);
        char parent[MAX_PATH * 5];
        snprintf(parent, sizeof(parent), "%s", full);
        char *sl = strrchr(parent, '\\');
        if (sl) { *sl = '\0'; mkdirs_a(parent); }
        FILE *out = fopen(full, "wb");
        if (out) {
            if (items[i].len > 0) fwrite(items[i].data, 1, items[i].len, out);
            fclose(out);
        }
    }
    free_zip_entries(items, item_count);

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
             "[ModZip] Loaded '%s' (id=%s author=%s) perms[assets=%d scripts=%d code=%d] signatures=verified",
             name[0] ? name : stem, id, author[0] ? author : "unknown",
             p_assets ? 1 : 0, p_scripts ? 1 : 0, p_code ? 1 : 0);
    log_line_utf8(info);

    check_modassets_links(json, active_root, id);

    char sub[MAX_PATH * 6];
    snprintf(sub, sizeof(sub), "%s\\assets", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        if (p_assets) register_dir_files_recursive(sub, id);
        else log_line_utf8("[Security] Blocked ziproot/assets (load_assets permission denied).");
    }

    snprintf(sub, sizeof(sub), "%s\\3d", active_root);
    if (GetFileAttributesA(sub) != INVALID_FILE_ATTRIBUTES) {
        if (p_assets) register_dir_files_recursive(sub, id);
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
    if (hFind == INVALID_HANDLE_VALUE) {
        char msg[MAX_PATH + 128];
        snprintf(msg, sizeof(msg), "[ModZip] No zip packages found at %s (err=%lu)", pat, (unsigned long)GetLastError());
        log_line_utf8(msg);
        return;
    }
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
