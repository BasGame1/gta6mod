#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "embedded_dll.h"

#ifdef _WIN32
  #include <direct.h>
  #define MKDIR(p) _mkdir(p)
  #define PATH_SEP '\\'
#else
  #include <sys/stat.h>
  #define MKDIR(p) mkdir(p, 0755)
  #define PATH_SEP '/'
#endif

typedef struct {
    uint32_t vaddr;
    uint32_t vsize;
    uint32_t rsize;
    uint32_t rptr;
} PeSection;

static uint32_t align_up(uint32_t val, uint32_t align) {
    return (val + align - 1) & ~(align - 1);
}

static uint32_t rva_to_offset(uint32_t rva, const PeSection *secs, uint16_t count) {
    for (uint16_t i = 0; i < count; ++i) {
        uint32_t span = (secs[i].rsize > 0) ? secs[i].rsize : secs[i].vsize;
        if (rva >= secs[i].vaddr && rva < secs[i].vaddr + span) {
            return secs[i].rptr + (rva - secs[i].vaddr);
        }
    }
    return 0;
}

static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) { fclose(f); return 1; }
    return 0;
}

static char *dup_str(const char *s) {
    size_t len = strlen(s) + 1;
    char *copy = (char *)malloc(len);
    if (copy) memcpy(copy, s, len);
    return copy;
}

static int read_pe_exports(const char *dll_path, char ***out_names, uint16_t **out_ords, uint32_t *out_base, uint32_t *out_count) {
    FILE *fp = fopen(dll_path, "rb");
    if (!fp) { perror("[ERROR]: fopen target dll"); return -1; }

    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    uint8_t *buf = (uint8_t *)malloc((size_t)fsize);
    if (!buf || fread(buf, 1, (size_t)fsize, fp) != (size_t)fsize) {
        fclose(fp); free(buf); return -1;
    }
    fclose(fp);

    uint32_t pe_off = *(uint32_t *)(buf + 0x3C);
    if (pe_off + 24 >= (uint32_t)fsize || memcmp(buf + pe_off, "PE\0\0", 4) != 0) {
        fprintf(stderr, "[ERROR]: Invalid PE signature.\n");
        free(buf); return -1;
    }

    uint16_t num_secs = *(uint16_t *)(buf + pe_off + 6);
    uint16_t opt_size = *(uint16_t *)(buf + pe_off + 20);
    uint16_t magic    = *(uint16_t *)(buf + pe_off + 24);
    uint32_t exp_dir_off = pe_off + 24 + ((magic == 0x20B) ? 112 : 96);
    uint32_t exp_rva  = *(uint32_t *)(buf + exp_dir_off);

    PeSection *secs = (PeSection *)calloc(num_secs, sizeof(PeSection));
    uint8_t *sec_ptr = buf + pe_off + 24 + opt_size;
    for (uint16_t i = 0; i < num_secs; ++i) {
        uint8_t *s = sec_ptr + i * 40;
        secs[i].vsize = *(uint32_t *)(s + 8);
        secs[i].vaddr = *(uint32_t *)(s + 12);
        secs[i].rsize = *(uint32_t *)(s + 16);
        secs[i].rptr  = *(uint32_t *)(s + 20);
    }

    uint32_t exp_off = rva_to_offset(exp_rva, secs, num_secs);
    if (exp_off == 0) {
        *out_names = NULL; *out_ords = NULL; *out_base = 1; *out_count = 0;
        free(secs); free(buf); return 0;
    }

    uint32_t base      = *(uint32_t *)(buf + exp_off + 16);
    uint32_t num_names = *(uint32_t *)(buf + exp_off + 24);
    uint32_t names_rva = *(uint32_t *)(buf + exp_off + 32);
    uint32_t ords_rva  = *(uint32_t *)(buf + exp_off + 36);

    uint32_t names_off = rva_to_offset(names_rva, secs, num_secs);
    uint32_t ords_off  = rva_to_offset(ords_rva, secs, num_secs);

    char **names = (char **)calloc(num_names, sizeof(char *));
    uint16_t *ords = (uint16_t *)calloc(num_names, sizeof(uint16_t));

    for (uint32_t i = 0; i < num_names; ++i) {
        uint32_t n_rva = *(uint32_t *)(buf + names_off + i * 4);
        uint16_t ord   = *(uint16_t *)(buf + ords_off + i * 2);
        uint32_t n_off = rva_to_offset(n_rva, secs, num_secs);
        names[i] = dup_str((const char *)(buf + n_off));
        ords[i]  = ord;
    }

    *out_names = names;
    *out_ords  = ords;
    *out_base  = base;
    *out_count = num_names;

    free(secs);
    free(buf);
    return 0;
}

static int write_patched_proxy_dll(const char *out_path, const char *dll_name, const char *fwd_mod,
                                   char **names, const uint16_t *ords, uint32_t base, uint32_t count) {
    uint32_t tpl_size = gen_template_proxy_dll_len;
    uint32_t pe_off   = *(uint32_t *)(gen_template_proxy_dll + 0x3C);
    uint16_t num_secs = *(uint16_t *)(gen_template_proxy_dll + pe_off + 6);
    uint16_t opt_size = *(uint16_t *)(gen_template_proxy_dll + pe_off + 20);

    uint8_t *opt_hdr  = (uint8_t *)(gen_template_proxy_dll + pe_off + 24);
    uint32_t sec_align  = *(uint32_t *)(opt_hdr + 32);
    uint32_t file_align = *(uint32_t *)(opt_hdr + 36);

    uint8_t *sec_table = opt_hdr + opt_size;
    uint8_t *last_sec  = sec_table + (num_secs - 1) * 40;

    uint32_t last_vsize = *(uint32_t *)(last_sec + 8);
    uint32_t last_vaddr = *(uint32_t *)(last_sec + 12);
    uint32_t last_rsize = *(uint32_t *)(last_sec + 16);
    uint32_t last_rptr  = *(uint32_t *)(last_sec + 20);

    uint32_t new_vaddr = align_up(last_vaddr + last_vsize, sec_align);
    uint32_t new_rptr  = align_up(last_rptr + last_rsize, file_align);
    if (new_rptr < tpl_size) new_rptr = align_up(tpl_size, file_align);

    uint32_t max_ord = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (ords[i] > max_ord) max_ord = ords[i];
    }
    uint32_t eat_count = (count > 0) ? (max_ord + 1) : 1;
    uint32_t dir_size   = 40;
    uint32_t eat_off    = dir_size;
    uint32_t npt_off    = eat_off + eat_count * 4;
    uint32_t ord_off    = npt_off + count * 4;
    uint32_t str_off    = ord_off + count * 2;

    uint32_t str_cursor = str_off + (uint32_t)strlen(dll_name) + 1;
    for (uint32_t i = 0; i < count; ++i) {
        str_cursor += (uint32_t)strlen(names[i]) + 1;
        str_cursor += (uint32_t)(strlen(fwd_mod) + 1 + strlen(names[i]) + 1);
    }

    uint32_t raw_edata_size = str_cursor;
    uint32_t aligned_raw    = align_up(raw_edata_size, file_align);
    uint32_t aligned_virt   = align_up(raw_edata_size, sec_align);
    uint32_t total_file_sz  = new_rptr + aligned_raw;

    uint8_t *out_buf = (uint8_t *)calloc(1, total_file_sz);
    if (!out_buf) return -1;
    memcpy(out_buf, gen_template_proxy_dll, tpl_size);

    uint8_t *edata = out_buf + new_rptr;
    *(uint32_t *)(edata + 12) = new_vaddr + str_off; /* Name RVA */
    *(uint32_t *)(edata + 16) = base;                /* Ordinal Base */
    *(uint32_t *)(edata + 20) = eat_count;           /* AddressOfFunctions count */
    *(uint32_t *)(edata + 24) = count;               /* AddressOfNames count */
    *(uint32_t *)(edata + 28) = new_vaddr + eat_off; /* AddressOfFunctions RVA */
    *(uint32_t *)(edata + 32) = new_vaddr + npt_off; /* AddressOfNames RVA */
    *(uint32_t *)(edata + 36) = new_vaddr + ord_off; /* AddressOfNameOrdinals RVA */

    uint32_t cur = str_off;
    strcpy((char *)(edata + cur), dll_name);
    cur += (uint32_t)strlen(dll_name) + 1;

    uint32_t *eat = (uint32_t *)(edata + eat_off);
    uint32_t *npt = (uint32_t *)(edata + npt_off);
    uint16_t *eot = (uint16_t *)(edata + ord_off);

    for (uint32_t i = 0; i < count; ++i) {
        npt[i] = new_vaddr + cur;
        strcpy((char *)(edata + cur), names[i]);
        cur += (uint32_t)strlen(names[i]) + 1;
        eot[i] = ords[i];
        eat[ords[i]] = new_vaddr + cur;
        cur += (uint32_t)sprintf((char *)(edata + cur), "%s.%s", fwd_mod, names[i]) + 1;
    }
    uint8_t *new_sec = sec_table + num_secs * 40;
    memcpy(new_sec, ".edata\0\0", 8);
    *(uint32_t *)(new_sec + 8)  = raw_edata_size;
    *(uint32_t *)(new_sec + 12) = new_vaddr;
    *(uint32_t *)(new_sec + 16) = aligned_raw;
    *(uint32_t *)(new_sec + 20) = new_rptr;
    *(uint32_t *)(new_sec + 36) = 0x40000040;
    uint8_t *out_opt = out_buf + pe_off + 24;
    *(uint16_t *)(out_buf + pe_off + 6) = num_secs + 1;
    *(uint32_t *)(out_opt + 56)         = new_vaddr + aligned_virt; /* SizeOfImage */
    *(uint32_t *)(out_opt + 112)        = new_vaddr;                /* Export Directory RVA */
    *(uint32_t *)(out_opt + 116)        = raw_edata_size;           /* Export Directory Size */

    FILE *fp = fopen(out_path, "wb");
    if (!fp) { perror("[ERROR] fopen output dll"); free(out_buf); return -1; }
    fwrite(out_buf, 1, total_file_sz, fp);
    fclose(fp);
    free(out_buf);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <path/to/target.dll>\n", argv[0]);
        return 1;
    }

    const char *target_path = argv[1];
    if (!file_exists(target_path)) {
        fprintf(stderr, "[ERROR]: Target DLL not found: %s\n", target_path);
        return 1;
    }

    char dir[512] = ".";
    char dll_filename[256] = {0};
    char base_name[256] = {0};

    const char *s1 = strrchr(target_path, '/');
    const char *s2 = strrchr(target_path, '\\');
    const char *slash = (s1 > s2) ? s1 : s2;

    if (slash) {
        size_t dlen = (size_t)(slash - target_path);
        if (dlen >= sizeof(dir)) dlen = sizeof(dir) - 1;
        memcpy(dir, target_path, dlen);
        dir[dlen] = '\0';
        strncpy(dll_filename, slash + 1, sizeof(dll_filename) - 1);
    } else {
        strncpy(dll_filename, target_path, sizeof(dll_filename) - 1);
    }

    snprintf(base_name, sizeof(base_name), "%s", dll_filename);
    char *dot = strrchr(base_name, '.');
    if (dot) *dot = '\0';

    char orig_dll[1024], fwd_name[300], mods_dir[1024];
    snprintf(orig_dll, sizeof(orig_dll), "%s%c%s_orig.dll", dir, PATH_SEP, base_name);
    snprintf(fwd_name, sizeof(fwd_name), "%s_orig", base_name);
    snprintf(mods_dir, sizeof(mods_dir), "%s%cmods", dir, PATH_SEP);

    if (!file_exists(orig_dll)) {
        if (rename(target_path, orig_dll) != 0) {
            perror("[ERROR] rename backup failed");
            return 1;
        }
        printf("[OK] Backed up original DLL -> %s\n", orig_dll);
    } else {
        printf("[OK] Backup already exists -> %s\n", orig_dll);
    }

    char **names = NULL;
    uint16_t *ords = NULL;
    uint32_t base = 1, count = 0;

    if (read_pe_exports(orig_dll, &names, &ords, &base, &count) != 0) {
        return 1;
    }
    printf("[OK] Read %u exports from %s\n", count, orig_dll);

    if (write_patched_proxy_dll(target_path, dll_filename, fwd_name, names, ords, base, count) != 0) {
        return 1;
    }

    for (uint32_t i = 0; i < count; ++i) free(names[i]);
    free(names);
    free(ords);

    MKDIR(mods_dir);
    printf("[OK] Installed self-contained proxy DLL -> %s (and created %s)\n", target_path, mods_dir);
    return 0;
}
