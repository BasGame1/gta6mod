#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC_RDS5 0x35534452u
#define MAGIC_RPF9 0x52504639u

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

static void print_usage(const char *argv0) {
    fprintf(stderr,
            "Usage:\n"
            "  %s inspect <archive.rpf|container.ttpf>\n"
            "  %s list <container.ttpf> [limit]\n"
            "  %s dump-header <archive> <out.bin>\n",
            argv0, argv0, argv0);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        print_usage(argv[0]);
        return 1;
    }

    const char *cmd = argv[1];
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
