#include "modloader.h"
#include "native.h"
#include <psapi.h>
#include <stdio.h>

static void *resolve_rva(uintptr_t rva) {
    if (rva == 0) return NULL;
    HMODULE hMain = GetModuleHandleW(NULL);
    MODULEINFO mi;
    if (!hMain || !GetModuleInformation(GetCurrentProcess(), hMain, &mi, sizeof(mi))) return NULL;
    if (rva >= mi.SizeOfImage) return NULL;
    return (void *)((uintptr_t)hMain + rva);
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

static bool api_money(int64_t delta) {
    void *fn_addr = resolve_rva(RVA_FN_ADD_PLAYER_MONEY);
    if (!fn_addr) {
        log_line_utf8("[Native] money unavailable: RVA_FN_ADD_PLAYER_MONEY unconfirmed.");
        return false;
    }
    typedef void (__fastcall *AddMoneyFn)(int64_t);
    ((AddMoneyFn)fn_addr)(delta);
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
    if (fn_addr) {
        typedef void (__fastcall *TeleportFn)(float, float, float);
        ((TeleportFn)fn_addr)(x, y, z);
        return true;
    }
    float *coords = (float *)resolve_rva(RVA_PTR_PLAYER_COORDS);
    if (coords) {
        coords[0] = x;
        coords[1] = y;
        coords[2] = z;
        return true;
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
    .log           = api_log
};

__declspec(dllexport) void ModLoader_InitStub(void) {
}

__declspec(dllexport) const GameAPI * __cdecl ModSDK_GetAPI(void) {
    return &g_exposed_api;
}

static DWORD WINAPI boot_mods_worker(LPVOID param) {
    (void)param;
    Sleep(150);
    code_notify_boot_dir();
    events_fire(EVT_START_GAME, 0, "boot");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        log_init();
        log_line(L"[Init] ModLoader attached.");
        hook_install();
        HANDLE hBoot = CreateThread(NULL, 0, boot_mods_worker, NULL, 0, NULL);
        if (hBoot) CloseHandle(hBoot);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        debug_set_enabled(false);
        hook_remove();
        log_close();
    }
    return TRUE;
}
