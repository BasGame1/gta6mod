#include "modloader.h"
#include "native.h"
#include <psapi.h>
#include <stdio.h>

static HMODULE g_gameModule = NULL;
static HMODULE g_selfModule = NULL;
static HANDLE g_bootThread = NULL;
static volatile bool g_unloading = false;
static wchar_t g_gameRootW[MAX_PATH] = L"";
static char g_gameRootA[MAX_PATH] = "";

static bool dir_exists_w(const wchar_t *p) {
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static void set_game_root_w(const wchar_t *dir) {
    size_t len = wcslen(dir);
    if (len >= MAX_PATH - 2) return;
    wcsncpy(g_gameRootW, dir, MAX_PATH - 2);
    g_gameRootW[MAX_PATH - 2] = L'\0';
    if (len > 0 && g_gameRootW[len - 1] != L'\\' && g_gameRootW[len - 1] != L'/') {
        g_gameRootW[len++] = L'\\';
        g_gameRootW[len] = L'\0';
    }
    WideCharToMultiByte(CP_UTF8, 0, g_gameRootW, -1, g_gameRootA, sizeof(g_gameRootA), NULL, NULL);
}

static void mod_init_paths(HMODULE self) {
    if (dir_exists_w(L"mods")) {
        g_gameRootW[0] = L'\0';
        g_gameRootA[0] = L'\0';
        return;
    }
    wchar_t envBuf[MAX_PATH];
    if (self && GetModuleFileNameW(self, envBuf, MAX_PATH) > 0) {
        wchar_t *sl = wcsrchr(envBuf, L'\\');
        if (sl) {
            *sl = L'\0';
            wchar_t probe[MAX_PATH];
            _snwprintf(probe, MAX_PATH, L"%ls\\mods", envBuf);
            if (dir_exists_w(probe)) {
                set_game_root_w(envBuf);
                return;
            }
        }
    }
    DWORD n = GetEnvironmentVariableW(L"VICTORY_GAME_DIR", envBuf, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 16) {
        wchar_t probe[MAX_PATH];
        _snwprintf(probe, MAX_PATH, L"%ls\\mods", envBuf);
        if (dir_exists_w(probe)) {
            set_game_root_w(envBuf);
            return;
        }
    }
    if (dir_exists_w(L"G:\\mods")) {
        set_game_root_w(L"G:\\");
        return;
    }
}

HMODULE mod_get_game_module(void) {
    return g_gameModule ? g_gameModule : GetModuleHandleW(NULL);
}

HMODULE mod_get_self_module(void) {
    return g_selfModule;
}

void mod_set_game_module(HMODULE mod) {
    g_gameModule = mod;
}

const wchar_t *mod_get_game_root(void) {
    return g_gameRootW;
}

void mod_make_rel_path_w(wchar_t *out, size_t cap, const wchar_t *rel) {
    if (!out || cap == 0) return;
    if (g_gameRootW[0] && rel[0] && rel[1] != L':') {
        _snwprintf(out, cap, L"%ls%ls", g_gameRootW, rel);
    } else {
        _snwprintf(out, cap, L"%ls", rel);
    }
    out[cap - 1] = L'\0';
}

void mod_make_rel_path_a(char *out, size_t cap, const char *rel) {
    if (!out || cap == 0) return;
    if (g_gameRootA[0] && rel[0] && rel[1] != ':') {
        snprintf(out, cap, "%s%s", g_gameRootA, rel);
    } else {
        snprintf(out, cap, "%s", rel);
    }
    out[cap - 1] = '\0';
}

static void resolve_proxy_forwards(HINSTANCE hSelf) {
    const uint8_t *base = (const uint8_t *)hSelf;
    if (!base || *(const uint16_t *)base != 0x5A4D) return;
    uint32_t pe_off = *(const uint32_t *)(base + 0x3C);
    if (*(const uint32_t *)(base + pe_off) != 0x00004550u) return;
    uint16_t num_secs = *(const uint16_t *)(base + pe_off + 6);
    uint16_t opt_size = *(const uint16_t *)(base + pe_off + 20);
    const uint8_t *sec_ptr = base + pe_off + 24 + opt_size;
    const uint64_t magic = 0x0000313057465850ULL;
    const uint8_t *hdr = NULL;

    for (uint16_t i = 0; i < num_secs && !hdr; ++i) {
        const uint8_t *s = sec_ptr + i * 40;
        uint32_t va = *(const uint32_t *)(s + 12);
        uint32_t vsz = *(const uint32_t *)(s + 8);
        for (uint32_t off = 0; off + 24 <= vsz; off += 8) {
            if (*(const uint64_t *)(base + va + off) == magic) {
                hdr = base + va + off;
                break;
            }
        }
    }
    if (!hdr) return;

    uint32_t count = *(const uint32_t *)(hdr + 8);
    uint32_t dll_rva = *(const uint32_t *)(hdr + 12);
    uint32_t ptrs_rva = *(const uint32_t *)(hdr + 16);
    uint32_t names_rva = *(const uint32_t *)(hdr + 20);
    if (count == 0) return;

    const char *orig_name = (const char *)(base + dll_rva);
    HMODULE hOrig = GetModuleHandleA(orig_name);
    if (!hOrig) hOrig = LoadLibraryA(orig_name);
    if (!hOrig) {
        char alt[MAX_PATH * 2];
        mod_make_rel_path_a(alt, sizeof(alt), orig_name);
        hOrig = LoadLibraryA(alt);
    }
    if (!hOrig) {
        char gpath[MAX_PATH * 2];
        snprintf(gpath, sizeof(gpath), "G:\\%s", orig_name);
        hOrig = LoadLibraryA(gpath);
    }
    if (!hOrig) return;

    uint64_t *ptrs = (uint64_t *)(uintptr_t)(base + ptrs_rva);
    const uint32_t *name_rvas = (const uint32_t *)(base + names_rva);
    DWORD old_prot = 0;
    VirtualProtect(ptrs, (SIZE_T)count * sizeof(uint64_t), PAGE_READWRITE, &old_prot);
    for (uint32_t i = 0; i < count; ++i) {
        const char *fn_name = (const char *)(base + name_rvas[i]);
        ptrs[i] = (uint64_t)(uintptr_t)GetProcAddress(hOrig, fn_name);
    }
    VirtualProtect(ptrs, (SIZE_T)count * sizeof(uint64_t), old_prot, &old_prot);
}

static void *resolve_rva(uintptr_t rva) {
    if (rva == 0) return NULL;
    HMODULE hGame = mod_get_game_module();
    MODULEINFO mi;
    if (!hGame || !GetModuleInformation(GetCurrentProcess(), hGame, &mi, sizeof(mi))) return NULL;
    if (rva >= mi.SizeOfImage) return NULL;
    return (void *)((uintptr_t)hGame + rva);
}

static bool api_load_assets(const char *asset_path) {
    return hook_register_asset(asset_path);
}

static bool api_load_code(const char *code_path, ExecTrigger trigger, const char *filter_arg) {
    return code_load(code_path, trigger, filter_arg);
}

static bool api_script(const char *script_path, bool caller_allows_scripts) {
    return vm_run_script_file(script_path, caller_allows_scripts);
}

static uint64_t api_on_start_game(ModCallbackFn cb, void *user_data) {
    return events_register_simple(EVT_START_GAME, cb, user_data);
}

static uint64_t api_on_death(ModCallbackFn cb, void *user_data) {
    return events_register_simple(EVT_DEATH, cb, user_data);
}

static uint64_t api_on_action(GameEventType action_type, ActionCallbackFn cb, void *user_data) {
    return events_register_action(action_type, cb, user_data);
}

static uint64_t api_on_env_action(GameEventType env_type, ActionCallbackFn cb, void *user_data) {
    return events_register_action(env_type, cb, user_data);
}

static uint64_t api_spawn_npc(const char *npc_model, float x, float y, float z) {
    void *fn_addr = resolve_rva(RVA_FN_SPAWN_PED);
    if (!fn_addr || !npc_model) {
        log_line_utf8("[Native] spawn_npc unavailable: RVA_FN_SPAWN_PED unconfirmed.");
        return 0;
    }
    typedef uint64_t (__fastcall *SpawnPedFn)(const char *, float, float, float);
    uint64_t ent = ((SpawnPedFn)fn_addr)(npc_model, x, y, z);
    events_fire(EVT_NPC_SPAWNED, (int64_t)ent, npc_model);
    return ent;
}

static uint64_t api_spawn(const char *entity_name, float x, float y, float z) {
    void *fn_addr = resolve_rva(RVA_FN_SPAWN_ENTITY);
    if (!fn_addr || !entity_name) {
        log_line_utf8("[Native] spawn unavailable: RVA_FN_SPAWN_ENTITY unconfirmed.");
        return 0;
    }
    typedef uint64_t (__fastcall *SpawnEntFn)(const char *, float, float, float);
    return ((SpawnEntFn)fn_addr)(entity_name, x, y, z);
}

static bool stat_call(uintptr_t fn_rva, const char *stat_name, int32_t val) {
    void *fn_addr = resolve_rva(fn_rva);
    void **stats_mgr = (void **)resolve_rva(RVA_PTR_STATS_MGR);
    if (!fn_addr || !stats_mgr || !*stats_mgr || !stat_name || !stat_name[0]) {
        log_line_utf8("[Native] stat unavailable: CStatsMgr not ready.");
        return false;
    }
    uint32_t h = (stat_name[0] == '0' && (stat_name[1] == 'x' || stat_name[1] == 'X'))
        ? (uint32_t)strtoul(stat_name, NULL, 16)
        : texmap_joaat(stat_name);
    typedef void (__fastcall *StatFn)(const uint32_t *, int32_t);
    uint32_t key[3] = { h, 0, 0 };
    ((StatFn)fn_addr)(key, val);
    return true;
}

static bool api_stat_set(const char *stat_name, int32_t value) {
    return stat_call(RVA_FN_SET_STAT, stat_name, value);
}

static bool api_stat_add(const char *stat_name, int32_t delta) {
    return stat_call(RVA_FN_ADD_PLAYER_MONEY, stat_name, delta);
}

static bool api_money(int64_t delta) {
    if (!api_stat_add("SP0_TOTAL_CASH", (int32_t)delta)) return false;
    events_fire(delta >= 0 ? EVT_MONEY_INCREASE : EVT_MONEY_DECREASE, delta, "money");
    return true;
}

static bool api_day(void) {
    void *fn_addr = resolve_rva(RVA_FN_SET_TIME_OF_DAY);
    if (!fn_addr) {
        log_line_utf8("[Native] day unavailable: RVA_FN_SET_TIME_OF_DAY unconfirmed.");
        return false;
    }
    typedef void (__fastcall *SetTimeFn)(int, int, int);
    ((SetTimeFn)fn_addr)(12, 0, 0);
    events_fire(EVT_DAY_START, 12, "day");
    return true;
}

static bool api_night(void) {
    void *fn_addr = resolve_rva(RVA_FN_SET_TIME_OF_DAY);
    if (!fn_addr) {
        log_line_utf8("[Native] night unavailable: RVA_FN_SET_TIME_OF_DAY unconfirmed.");
        return false;
    }
    typedef void (__fastcall *SetTimeFn)(int, int, int);
    ((SetTimeFn)fn_addr)(0, 0, 0);
    events_fire(EVT_NIGHT_START, 0, "night");
    return true;
}

static bool api_tp(float x, float y, float z) {
    void *fn_addr = resolve_rva(RVA_FN_TELEPORT_PLAYER);
    void *ref_addr = resolve_rva(RVA_FN_PLAYER_PED_REF);
    if (fn_addr && ref_addr) {
        _Alignas(16) uint64_t ref[2] = {0, 0};
        typedef void (__fastcall *GetRefFn)(uint64_t *);
        ((GetRefFn)ref_addr)(ref);
        if (ref[0] != 0 || ref[1] != 0) {
            _Alignas(16) float pos[4] = {x, y, z, 0.0f};
            typedef void (__fastcall *SetEntityCoordsFn)(const uint64_t *, const float *, int, int, int, int, uint32_t);
            ((SetEntityCoordsFn)fn_addr)(ref, pos, 0, 0, 0, 1, 0);
            return true;
        }
        log_line_utf8("[Native] tp skipped: local player ref is null.");
        return false;
    }
    log_line_utf8("[Native] tp unavailable: RVA_FN_TELEPORT_PLAYER unconfirmed.");
    return false;
}

static bool api_hook(uintptr_t rva_or_addr, void *detour_fn, void **original_fn) {
    return hook_add_detour(rva_or_addr, detour_fn, original_fn);
}

static bool api_destroy(uint64_t handle) {
    return events_destroy_handle(handle);
}

static bool api_destroy_fun(void *target_addr) {
    return hook_remove_detour(target_addr);
}

static void api_debug(bool enable) {
    debug_set_enabled(enable);
}

static void api_get_player_pos(float *out_x, float *out_y, float *out_z) {
    if (out_x) *out_x = 0.0f;
    if (out_y) *out_y = 0.0f;
    if (out_z) *out_z = 0.0f;
    void *fn_addr = resolve_rva(RVA_FN_GET_PLAYER_POS);
    if (fn_addr) {
        _Alignas(16) float vec4[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        typedef void (__fastcall *GetPosFn)(float *);
        ((GetPosFn)fn_addr)(vec4);
        if (out_x) *out_x = vec4[0];
        if (out_y) *out_y = vec4[1];
        if (out_z) *out_z = vec4[2];
        return;
    }
    float *coords = (float *)resolve_rva(RVA_PTR_PLAYER_COORDS);
    if (coords) {
        if (out_x) *out_x = coords[0];
        if (out_y) *out_y = coords[1];
        if (out_z) *out_z = coords[2];
    }
}

static float api_get_fps(void) {
    static LARGE_INTEGER prev = {0};
    static LARGE_INTEGER freq = {0};
    static float last_fps = 0.0f;
    LARGE_INTEGER now;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    if (prev.QuadPart != 0 && freq.QuadPart > 0) {
        double dt = (double)(now.QuadPart - prev.QuadPart) / (double)freq.QuadPart;
        if (dt > 0.0001) {
            last_fps = (float)(1.0 / dt);
        }
    }
    prev = now;
    return last_fps;
}

static void api_log(const char *msg) {
    log_line_utf8(msg);
}

GameAPI g_exposed_api = {
    .api_version   = VERSION,
    .load_assets   = api_load_assets,
    .load_code     = api_load_code,
    .script        = api_script,
    .on_start_game = api_on_start_game,
    .on_death      = api_on_death,
    .on_action     = api_on_action,
    .on_env_action = api_on_env_action,
    .spawn_npc     = api_spawn_npc,
    .spawn         = api_spawn,
    .money         = api_money,
    .day           = api_day,
    .night         = api_night,
    .tp            = api_tp,
    .hook          = api_hook,
    .destroy       = api_destroy,
    .destroy_fun   = api_destroy_fun,
    .debug         = api_debug,
    .get_player_pos = api_get_player_pos,
    .get_fps       = api_get_fps,
    .log           = api_log,
    .stat_set      = api_stat_set,
    .stat_add      = api_stat_add
};

__declspec(dllexport) void ModLoader_InitStub(void) {
}

__declspec(dllexport) const GameAPI * __cdecl ModSDK_GetAPI(void) {
    return &g_exposed_api;
}

static DWORD WINAPI boot_mods_worker(LPVOID param) {
    (void)param;
    Sleep(10);
    if (g_unloading) return 0;
    texmap_init();
    if (g_unloading) return 0;
    modzip_boot_packages();
    if (g_unloading) return 0;
    code_notify_boot_dir();
    events_fire(EVT_START_GAME, 0, "boot");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        g_selfModule = hinstDLL;
        mod_init_paths(hinstDLL);
        resolve_proxy_forwards(hinstDLL);
        log_init();
        log_line(L"[Init] MDK (Mods Development Kit) attached.");
        hook_install();
        menu_init();
        g_bootThread = CreateThread(NULL, 0, boot_mods_worker, NULL, 0, NULL);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        g_unloading = true;
        if (!lpvReserved && g_bootThread) {
            WaitForSingleObject(g_bootThread, 1000);
            CloseHandle(g_bootThread);
            g_bootThread = NULL;
        }
        menu_shutdown();
        debug_set_enabled(false);
        hook_remove();
        log_close();
    }
    return TRUE;
}
