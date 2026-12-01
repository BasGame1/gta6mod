#include "modloader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_WATCHDOGS    256
#define MAX_PENDING_CODE 128

typedef struct {
    uint64_t handle;
    bool active;
    GameEventType event_type;
    ModCallbackFn simple_cb;
    ActionCallbackFn action_cb;
    void *user_data;
} WatchdogEntry;

typedef struct {
    bool active;
    ExecTrigger trigger;
    char path[MAX_PATH];
    char filter[MAX_PATH];
} PendingCodeEntry;

static WatchdogEntry g_watchdogs[MAX_WATCHDOGS];
static PendingCodeEntry g_pending_code[MAX_PENDING_CODE];
static uint64_t g_nextHandle = 1;

static const char *event_name_str(GameEventType type) {
    switch (type) {
        case EVT_START_GAME:     return "EVT_START_GAME";
        case EVT_DEATH:          return "EVT_DEATH";
        case EVT_PICKUP:         return "EVT_PICKUP";
        case EVT_DROP:           return "EVT_DROP";
        case EVT_BUY:            return "EVT_BUY";
        case EVT_MONEY_DECREASE: return "EVT_MONEY_DECREASE";
        case EVT_MONEY_INCREASE: return "EVT_MONEY_INCREASE";
        case EVT_DAY_START:      return "EVT_DAY_START";
        case EVT_NIGHT_START:    return "EVT_NIGHT_START";
        case EVT_NPC_SPAWNED:    return "EVT_NPC_SPAWNED";
        case EVT_CUSTOM:         return "EVT_CUSTOM";
        default:                 return "EVT_UNKNOWN";
    }
}

static bool ci_contains(const char *haystack, const char *needle) {
    if (!needle || needle[0] == '\0') return true;
    if (!haystack) return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

static void code_notify_loaded(const char *code_path) {
    for (size_t i = 0; i < MAX_PENDING_CODE; ++i) {
        if (!g_pending_code[i].active || g_pending_code[i].trigger != X_LOADCODE) continue;
        if (ci_contains(code_path, g_pending_code[i].filter)) {
            char next_path[MAX_PATH];
            strncpy(next_path, g_pending_code[i].path, MAX_PATH - 1);
            next_path[MAX_PATH - 1] = '\0';
            g_pending_code[i].active = false;
            code_load(next_path, X_BOOT, NULL);
        }
    }
}

static bool launch_external_mod(const char *cmd_line, const char *label) {
    char root_a[MAX_PATH] = {0};
    mod_make_rel_path_a(root_a, sizeof(root_a), "");
    SetEnvironmentVariableA("MDK_GAME_ROOT", root_a);
    SetEnvironmentVariableA("MDK_API_VERSION", "1");

    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    char mutable_cmd[MAX_PATH * 2];
    snprintf(mutable_cmd, sizeof(mutable_cmd), "%s", cmd_line);
    if (!CreateProcessA(NULL, mutable_cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        log_line_utf8("[Code] Failed to launch external mod process.");
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    log_line_utf8(label);
    return true;
}

bool code_is_supported_ext(const char *path) {
    if (!path) return false;
    const char *dot = strrchr(path, '.');
    if (!dot) return false;
    static const char *const exts[] = {".asi", ".dll", ".jar", ".exe"};
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); ++i) {
        if (_stricmp(dot, exts[i]) == 0) return true;
    }
    return false;
}

static bool exec_code_now(const char *code_path) {
    if (!code_path || code_path[0] == '\0') return false;
    if (vm_is_script_ext(code_path)) {
        bool ok = vm_run_script_file(code_path, true);
        if (ok) code_notify_loaded(code_path);
        return ok;
    }

    const char *dot = strrchr(code_path, '.');
    if (dot && _stricmp(dot, ".jar") == 0) {
        char cmd[MAX_PATH * 2];
        snprintf(cmd, sizeof(cmd), "java -jar \"%s\"", code_path);
        bool ok = launch_external_mod(cmd, "[Code] Launched JVM (.jar) mod.");
        if (ok) code_notify_loaded(code_path);
        return ok;
    }
    if (dot && _stricmp(dot, ".exe") == 0) {
        char cmd[MAX_PATH * 2];
        snprintf(cmd, sizeof(cmd), "\"%s\"", code_path);
        bool ok = launch_external_mod(cmd, "[Code] Launched external (.exe) mod.");
        if (ok) code_notify_loaded(code_path);
        return ok;
    }

    HMODULE hMod = LoadLibraryA(code_path);
    if (!hMod) {
        log_line_utf8("[Code] Failed to LoadLibrary mod.");
        return false;
    }

    typedef void (__cdecl *ModEntryFn)(const GameAPI *);
    ModEntryFn entry = (ModEntryFn)(void *)GetProcAddress(hMod, "Mod_Entry");
    if (entry) {
        entry(&g_exposed_api);
    }
    log_line_utf8("[Code] Loaded native mod.");
    code_notify_loaded(code_path);
    return true;
}

bool code_load(const char *code_path, ExecTrigger trigger, const char *filter_arg) {
    if (!code_path || code_path[0] == '\0') return false;
    if (trigger == X_BOOT) {
        return exec_code_now(code_path);
    }
    for (size_t i = 0; i < MAX_PENDING_CODE; ++i) {
        if (!g_pending_code[i].active) {
            g_pending_code[i].active = true;
            g_pending_code[i].trigger = trigger;
            strncpy(g_pending_code[i].path, code_path, MAX_PATH - 1);
            g_pending_code[i].path[MAX_PATH - 1] = '\0';
            if (filter_arg) {
                strncpy(g_pending_code[i].filter, filter_arg, MAX_PATH - 1);
                g_pending_code[i].filter[MAX_PATH - 1] = '\0';
            } else {
                g_pending_code[i].filter[0] = '\0';
            }
            return true;
        }
    }
    return false;
}

void code_notify_asset(const wchar_t *resolved_path) {
    if (!resolved_path) return;
    char utf8[MAX_PATH * 2];
    if (WideCharToMultiByte(CP_UTF8, 0, resolved_path, -1, utf8, sizeof(utf8), NULL, NULL) <= 0) {
        return;
    }
    for (size_t i = 0; i < MAX_PENDING_CODE; ++i) {
        if (!g_pending_code[i].active || g_pending_code[i].trigger != X_LOADASSET) continue;
        if (ci_contains(utf8, g_pending_code[i].filter)) {
            char next_path[MAX_PATH];
            strncpy(next_path, g_pending_code[i].path, MAX_PATH - 1);
            next_path[MAX_PATH - 1] = '\0';
            g_pending_code[i].active = false;
            exec_code_now(next_path);
        }
    }
}

void code_notify_event(GameEventType type, const char *detail) {
    const char *ename = event_name_str(type);
    const char *short_name = ename + 4; /* skip "EVT_" */
    char numbuf[16];
    snprintf(numbuf, sizeof(numbuf), "%d", (int)type);

    for (size_t i = 0; i < MAX_PENDING_CODE; ++i) {
        if (!g_pending_code[i].active || g_pending_code[i].trigger != X_EVENT) continue;
        const char *f = g_pending_code[i].filter;
        if (f[0] == '\0' ||
            _stricmp(f, ename) == 0 ||
            _stricmp(f, short_name) == 0 ||
            strcmp(f, numbuf) == 0 ||
            (detail && ci_contains(detail, f))) {
            char next_path[MAX_PATH];
            strncpy(next_path, g_pending_code[i].path, MAX_PATH - 1);
            next_path[MAX_PATH - 1] = '\0';
            g_pending_code[i].active = false;
            exec_code_now(next_path);
        }
    }
}

void code_notify_boot_dir(void) {
    static const char *const globs[] = {"mods\\*.asi", "mods\\*.dll", "mods\\*.jar"};
    for (size_t g = 0; g < sizeof(globs) / sizeof(globs[0]); ++g) {
        char pattern[MAX_PATH + 32];
        mod_make_rel_path_a(pattern, sizeof(pattern), globs[g]);
        WIN32_FIND_DATAA fd;
        HANDLE hFind = FindFirstFileA(pattern, &fd);
        if (hFind == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                char rel[MAX_PATH + 16];
                char full[MAX_PATH + 32];
                snprintf(rel, sizeof(rel), "mods\\%s", fd.cFileName);
                mod_make_rel_path_a(full, sizeof(full), rel);
                code_load(full, X_BOOT, NULL);
            }
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
}

uint64_t events_register_simple(GameEventType type, ModCallbackFn cb, void *user_data) {
    for (size_t i = 0; i < MAX_WATCHDOGS; ++i) {
        if (!g_watchdogs[i].active) {
            g_watchdogs[i].handle = g_nextHandle++;
            g_watchdogs[i].active = true;
            g_watchdogs[i].event_type = type;
            g_watchdogs[i].simple_cb = cb;
            g_watchdogs[i].action_cb = NULL;
            g_watchdogs[i].user_data = user_data;
            return g_watchdogs[i].handle;
        }
    }
    return 0;
}

uint64_t events_register_action(GameEventType type, ActionCallbackFn cb, void *user_data) {
    for (size_t i = 0; i < MAX_WATCHDOGS; ++i) {
        if (!g_watchdogs[i].active) {
            g_watchdogs[i].handle = g_nextHandle++;
            g_watchdogs[i].active = true;
            g_watchdogs[i].event_type = type;
            g_watchdogs[i].simple_cb = NULL;
            g_watchdogs[i].action_cb = cb;
            g_watchdogs[i].user_data = user_data;
            return g_watchdogs[i].handle;
        }
    }
    return 0;
}

bool events_destroy_handle(uint64_t handle) {
    if (handle == 0) return false;
    for (size_t i = 0; i < MAX_WATCHDOGS; ++i) {
        if (g_watchdogs[i].active && g_watchdogs[i].handle == handle) {
            g_watchdogs[i].active = false;
            return true;
        }
    }
    return false;
}

void events_fire(GameEventType type, int64_t value, const char *detail) {
    for (size_t i = 0; i < MAX_WATCHDOGS; ++i) {
        if (!g_watchdogs[i].active || g_watchdogs[i].event_type != type) continue;
        if (g_watchdogs[i].simple_cb) {
            g_watchdogs[i].simple_cb(g_watchdogs[i].user_data);
        } else if (g_watchdogs[i].action_cb) {
            g_watchdogs[i].action_cb(type, value, detail, g_watchdogs[i].user_data);
        }
    }
    code_notify_event(type, detail);
}
