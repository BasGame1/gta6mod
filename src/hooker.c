#include "modloader.h"
#include <psapi.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <wchar.h>
#include "MinHook.h"

#define MAX_LOAD_ORDER 64
#define MAX_ASSET_MAPS 128

typedef struct {
    wchar_t key[MAX_PATH];
    wchar_t target[MAX_PATH];
} AssetMapping;

typedef LPWSTR (__fastcall *ResolvePath_t)(LPWSTR outWidePath, const char *inUtf8Path);
static ResolvePath_t Original_ResolvePath = NULL;
static void *g_targetAddr = NULL;
static bool g_mhReady = false;

static wchar_t g_load_order[MAX_LOAD_ORDER][MAX_PATH];
static size_t g_load_order_count = 0;

static AssetMapping g_asset_maps[MAX_ASSET_MAPS];
static size_t g_asset_map_count = 0;

/* First 20 bytes of FUN_1411348f0 */
static const uint8_t TARGET_AOB[] = {
    0x56, 0x57, 0x48, 0x81, 0xEC, 0x38, 0x01, 0x00, 0x00,
    0x48, 0x8D, 0x7C, 0x24, 0x30, 0x48, 0x89, 0xCE, 0x48, 0x89, 0xF9
};

static bool file_exists_w(const wchar_t *path) {
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

static const wchar_t *basename_w(const wchar_t *path) {
    const wchar_t *a = wcsrchr(path, L'\\');
    const wchar_t *b = wcsrchr(path, L'/');
    const wchar_t *last = (a > b) ? a : b;
    return last ? (last + 1) : path;
}

static void normalize_slashes_w(wchar_t *s) {
    for (; *s; ++s) {
        if (*s == L'/') *s = L'\\';
    }
}

static bool try_redirect_w(LPWSTR outWidePath, const wchar_t *candidate) {
    if (!file_exists_w(candidate)) return false;
    wchar_t absMod[MAX_PATH];
    DWORD len = GetFullPathNameW(candidate, MAX_PATH, absMod, NULL);
    if (len > 0 && len < 255) {
        wcsncpy(outWidePath, absMod, 255);
        outWidePath[255] = L'\0';
        wchar_t buf[600];
        _snwprintf(buf, 600, L"  -> Redirected: %ls", outWidePath);
        log_line(buf);
        return true;
    }
    return false;
}

static void load_order_init(void) {
    char lpath[MAX_PATH * 2];
    mod_make_rel_path_a(lpath, sizeof(lpath), "mods\\load_order.txt");
    FILE *fp = fopen(lpath, "r");
    if (!fp) return;

    char line[MAX_PATH];
    while (fgets(line, sizeof(line), fp) && g_load_order_count < MAX_LOAD_ORDER) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n' ||
                           line[len - 1] == ' '  || line[len - 1] == '\t')) {
            line[--len] = '\0';
        }
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#' || *p == ';') continue;

        wchar_t wdir[MAX_PATH];
        if (MultiByteToWideChar(CP_UTF8, 0, p, -1, wdir, MAX_PATH) <= 0) continue;
        normalize_slashes_w(wdir);

        if (_wcsnicmp(wdir, L"mods\\", 5) == 0 || (wdir[0] && wdir[1] == L':')) {
            mod_make_rel_path_w(g_load_order[g_load_order_count], MAX_PATH, wdir);
        } else {
            wchar_t tmp[MAX_PATH];
            _snwprintf(tmp, MAX_PATH, L"mods\\%ls", wdir);
            mod_make_rel_path_w(g_load_order[g_load_order_count], MAX_PATH, tmp);
        }
        g_load_order[g_load_order_count][MAX_PATH - 1] = L'\0';
        g_load_order_count++;
    }
    fclose(fp);
}

bool hook_register_asset(const char *asset_path) {
    if (!asset_path || asset_path[0] == '\0') return false;

    wchar_t wpath[MAX_PATH * 2];
    if (MultiByteToWideChar(CP_UTF8, 0, asset_path, -1, wpath, MAX_PATH * 2) <= 0) {
        return false;
    }

    wchar_t *eq = wcschr(wpath, L'=');
    if (eq) {
        *eq = L'\0';
        const wchar_t *vkey = basename_w(wpath);
        wchar_t *target = eq + 1;
        normalize_slashes_w(target);
        if (g_asset_map_count >= MAX_ASSET_MAPS) return false;
        wcsncpy(g_asset_maps[g_asset_map_count].key, vkey, MAX_PATH - 1);
        wcsncpy(g_asset_maps[g_asset_map_count].target, target, MAX_PATH - 1);
        g_asset_map_count++;
        return true;
    }

    normalize_slashes_w(wpath);
    DWORD attr = GetFileAttributesW(wpath);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        if (g_load_order_count >= MAX_LOAD_ORDER) return false;
        wcsncpy(g_load_order[g_load_order_count], wpath, MAX_PATH - 1);
        g_load_order[g_load_order_count][MAX_PATH - 1] = L'\0';
        g_load_order_count++;
        return true;
    }

    if (g_asset_map_count >= MAX_ASSET_MAPS) return false;
    wcsncpy(g_asset_maps[g_asset_map_count].key, basename_w(wpath), MAX_PATH - 1);
    wcsncpy(g_asset_maps[g_asset_map_count].target, wpath, MAX_PATH - 1);
    g_asset_map_count++;
    return true;
}

static LPWSTR __fastcall Detour_ResolvePath(LPWSTR outWidePath, const char *inUtf8Path) {
    LPWSTR ret = Original_ResolvePath(outWidePath, inUtf8Path);
    if (!outWidePath || outWidePath[0] == L'\0') return ret;

    wchar_t buf[600];
    _snwprintf(buf, 600, L"[Resolve] %ls", outWidePath);
    log_line(buf);

    const wchar_t *bname = basename_w(outWidePath);
    bool redirected = false;

    for (size_t i = 0; i < g_asset_map_count; ++i) {
        if (_wcsicmp(bname, g_asset_maps[i].key) == 0) {
            if (try_redirect_w(outWidePath, g_asset_maps[i].target)) {
                redirected = true;
                break;
            }
        }
    }

    if (!redirected) {
        for (size_t i = 0; i < g_load_order_count; ++i) {
            wchar_t candidate[MAX_PATH];
            _snwprintf(candidate, MAX_PATH, L"%ls\\%ls", g_load_order[i], bname);
            if (try_redirect_w(outWidePath, candidate)) {
                redirected = true;
                break;
            }
        }
    }

    if (!redirected) {
        wchar_t tmp[MAX_PATH];
        wchar_t relMod[MAX_PATH];
        _snwprintf(tmp, MAX_PATH, L"mods\\%ls", bname);
        mod_make_rel_path_w(relMod, MAX_PATH, tmp);
        try_redirect_w(outWidePath, relMod);
    }

    code_notify_asset(outWidePath);
    return ret;
}

static void *scan_module_for_pattern(HMODULE mod, const uint8_t *pat, size_t len) {
    MODULEINFO mi;
    if (!mod || !GetModuleInformation(GetCurrentProcess(), mod, &mi, sizeof(mi))) return NULL;
    uint8_t *base = (uint8_t *)mi.lpBaseOfDll;
    uint8_t *end = base + mi.SizeOfImage;
    uint8_t *cur = base;
    MEMORY_BASIC_INFORMATION mbi;

    while (cur < end && VirtualQuery(cur, &mbi, sizeof(mbi)) == sizeof(mbi)) {
        uint8_t *seg_end = (uint8_t *)mbi.BaseAddress + mbi.RegionSize;
        if (seg_end > end) seg_end = end;
        bool executable = (mbi.State == MEM_COMMIT) &&
                          !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
                          (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ |
                                          PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
        if (executable) {
            uint8_t *p = (cur > (uint8_t *)mbi.BaseAddress) ? cur : (uint8_t *)mbi.BaseAddress;
            size_t avail = (size_t)(seg_end - p);
            for (size_t i = 0; i + len <= avail; ++i) {
                if (memcmp(p + i, pat, len) == 0) return p + i;
            }
        }
        if (seg_end <= cur) break;
        cur = seg_end;
    }
    return NULL;
}

static void *find_pattern(const uint8_t *pat, size_t len) {
    HMODULE mainMod = GetModuleHandleW(NULL);
    HMODULE selfMod = mod_get_self_module();
    void *hit = (mainMod != selfMod) ? scan_module_for_pattern(mainMod, pat, len) : NULL;
    if (hit) {
        mod_set_game_module(mainMod);
        return hit;
    }

    HMODULE mods[512];
    DWORD needed = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &needed)) return NULL;
    DWORD count = needed / sizeof(HMODULE);
    if (count > 512) count = 512;

    for (DWORD pass = 0; pass < 2; ++pass) {
        for (DWORD i = 0; i < count; ++i) {
            if (!mods[i] || mods[i] == mainMod || mods[i] == selfMod) continue;
            MODULEINFO mi;
            if (!GetModuleInformation(GetCurrentProcess(), mods[i], &mi, sizeof(mi))) continue;
            if (pass == 0 && mi.SizeOfImage < 0x1000000U) continue;
            if (pass == 1 && mi.SizeOfImage >= 0x1000000U) continue;
            hit = scan_module_for_pattern(mods[i], pat, len);
            if (hit) {
                mod_set_game_module(mods[i]);
                return hit;
            }
        }
    }
    return NULL;
}

static void *resolve_target_ptr(uintptr_t rva_or_addr) {
    if (rva_or_addr == 0) return NULL;
    HMODULE hGame = mod_get_game_module();
    MODULEINFO mi;
    if (hGame && GetModuleInformation(GetCurrentProcess(), hGame, &mi, sizeof(mi))) {
        if (rva_or_addr < (uintptr_t)mi.SizeOfImage) {
            return (void *)((uintptr_t)mi.lpBaseOfDll + rva_or_addr);
        }
    }
    return (void *)rva_or_addr;
}

static bool ensure_mh_init(void) {
    if (g_mhReady) return true;
    MH_STATUS st = MH_Initialize();
    if (st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED) {
        g_mhReady = true;
        return true;
    }
    return false;
}

bool hook_add_detour(uintptr_t rva_or_addr, void *detour_fn, void **original_fn) {
    void *target = resolve_target_ptr(rva_or_addr);
    if (!target || !detour_fn || !ensure_mh_init()) return false;
    if (MH_CreateHook(target, detour_fn, original_fn) != MH_OK) return false;
    return MH_EnableHook(target) == MH_OK;
}

bool hook_remove_detour(void *target_addr) {
    void *target = resolve_target_ptr((uintptr_t)target_addr);
    if (!target) return false;
    MH_DisableHook(target);
    return MH_RemoveHook(target) == MH_OK;
}

void hook_install(void) {
    load_order_init();
    if (!ensure_mh_init()) {
        log_line(L"[Error] MinHook init failed.");
        return;
    }
    g_targetAddr = find_pattern(TARGET_AOB, sizeof(TARGET_AOB));
    if (!g_targetAddr) {
        log_line(L"[Error] AOB pattern not found.");
        return;
    }
    if (MH_CreateHook(g_targetAddr, (LPVOID)&Detour_ResolvePath, (LPVOID *)&Original_ResolvePath) != MH_OK ||
        MH_EnableHook(g_targetAddr) != MH_OK) {
        log_line(L"[Error] MinHook attach failed.");
        return;
    }
    log_line(L"[OK] Hooked FUN_1411348f0.");
}

void hook_remove(void) {
    if (g_mhReady) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
        g_mhReady = false;
    }
    g_targetAddr = NULL;
}

typedef struct {
    void *m_pReturn;
    uint32_t m_nArgCount;
    uint32_t _pad0;
    void *m_pArgs;
    uint32_t m_nDataCount;
    uint32_t _pad1;
    uint64_t _space[16];
} ScrNativeCtx;

uint32_t hook_dump_natives(const char *out_path) {
    HMODULE hGame = mod_get_game_module();
    if (!hGame) return 0;
    const uint8_t *base = (const uint8_t *)hGame;
    if (*(const uint16_t *)base != 0x5A4D) return 0;
    uint32_t pe = *(const uint32_t *)(base + 0x3C);
    if (*(const uint32_t *)(base + pe) != 0x00004550u) return 0;
    uint16_t nsec = *(const uint16_t *)(base + pe + 6);
    uint16_t optsz = *(const uint16_t *)(base + pe + 20);
    const uint8_t *sec = base + pe + 24 + optsz;

    const uint8_t *text_ptr = NULL;
    uint32_t text_va = 0, text_sz = 0;
    for (uint16_t i = 0; i < nsec; i++) {
        const uint8_t *s = sec + i * 40;
        if (memcmp(s, ".text", 5) == 0) {
            text_va = *(const uint32_t *)(s + 12);
            text_sz = *(const uint32_t *)(s + 16);
            text_ptr = base + text_va;
            break;
        }
    }
    if (!text_ptr || text_sz < 256) return 0;

    char resolved[MAX_PATH * 2];
    if (!out_path || !out_path[0]) {
        mod_make_rel_path_a(resolved, sizeof(resolved), "mods\\natives_dump.txt");
        out_path = resolved;
    }
    FILE *fp = fopen(out_path, "w");
    if (!fp) return 0;

    uint32_t count = 0;
    for (uint32_t i = 7; i + 128 < text_sz; i++) {
        if (text_ptr[i] == 0x83 && text_ptr[i + 1] == 0x79 && text_ptr[i + 2] == 0x10 && text_ptr[i + 3] == 0x00) {
            uint32_t fn = i;
            while (fn > 0 && i - fn < 64 && text_ptr[fn - 1] != 0xCC) fn--;
            uint64_t nhash = 0;
            for (uint32_t j = i + 4; j < i + 256 && j + 10 < text_sz; j++) {
                if (text_ptr[j] == 0x48 && text_ptr[j + 1] == 0xB9) {
                    memcpy(&nhash, text_ptr + j + 2, 8);
                    break;
                }
            }
            if (nhash != 0) {
                fprintf(fp, "0x%08X=0x%016llX\n", text_va + fn, (unsigned long long)nhash);
                count++;
            }
            i += 4;
        }
    }
    fclose(fp);

    char msg[MAX_PATH * 2 + 64];
    snprintf(msg, sizeof(msg), "[SUCCESS] Dumped %u native wrappers -> %s", count, out_path);
    log_line_utf8(msg);
    return count;
}

bool hook_call_native(uintptr_t rva, uint64_t a0, uint64_t a1, uint64_t *out_ret) {
    void *fn = resolve_target_ptr(rva);
    if (!fn) return false;
    uint64_t ret[4] = {0};
    uint64_t args[4] = {a0, a1, 0, 0};
    ScrNativeCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.m_pReturn = ret;
    ctx.m_nArgCount = 2;
    ctx.m_pArgs = args;
    ((void (__fastcall *)(ScrNativeCtx *))fn)(&ctx);
    if (out_ret) *out_ret = ret[0];
    return true;
}
