#include "modloader.h"
#include <psapi.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <wchar.h>
#include "MinHook.h"

typedef LPWSTR (__fastcall *ResolvePath_t)(LPWSTR outWidePath, const char *inUtf8Path);
static ResolvePath_t Original_ResolvePath = NULL;
static void *g_targetAddr = NULL;

/* First bytes of fucntion to hook */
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

static LPWSTR __fastcall Detour_ResolvePath(LPWSTR outWidePath, const char *inUtf8Path) {
    LPWSTR ret = Original_ResolvePath(outWidePath, inUtf8Path);
    if (!outWidePath || outWidePath[0] == L'\0') return ret;

    wchar_t buf[600];
    _snwprintf(buf, 600, L"[Resolve] %ls", outWidePath);
    log_line(buf);

    wchar_t relMod[MAX_PATH], absMod[MAX_PATH];
    _snwprintf(relMod, MAX_PATH, L"mods\\%ls", basename_w(outWidePath));

    if (file_exists_w(relMod)) {
        DWORD len = GetFullPathNameW(relMod, MAX_PATH, absMod, NULL);
        if (len > 0 && len < 255) {
            wcsncpy(outWidePath, absMod, 255);
            outWidePath[255] = L'\0';
            _snwprintf(buf, 600, L"  -> Redirected: %ls", outWidePath);
            log_line(buf);
        }
    }
    return ret;
}

static void *find_pattern(const uint8_t *pat, size_t len) {
    MODULEINFO mi;
    if (!GetModuleInformation(GetCurrentProcess(), GetModuleHandleW(NULL), &mi, sizeof(mi))) {
        return NULL;
    }
    uint8_t *base = (uint8_t *)mi.lpBaseOfDll;
    for (size_t i = 0; i + len <= (size_t)mi.SizeOfImage; ++i) {
        if (memcmp(base + i, pat, len) == 0) return base + i;
    }
    return NULL;
}

void hook_install(void) {
    g_targetAddr = find_pattern(TARGET_AOB, sizeof(TARGET_AOB));
    if (!g_targetAddr) {
        log_line(L"[Error] AOB pattern not found.");
        return;
    }
    if (MH_Initialize() != MH_OK ||
        MH_CreateHook(g_targetAddr, (LPVOID)&Detour_ResolvePath, (LPVOID *)&Original_ResolvePath) != MH_OK ||
        MH_EnableHook(g_targetAddr) != MH_OK) {
        log_line(L"[Error] MinHook attach failed.");
        return;
    }
    log_line(L"[OK] Hooked FUN_1411348f0.");
}

void hook_remove(void) {
    if (g_targetAddr) {
        MH_DisableHook(g_targetAddr);
        MH_Uninitialize();
    }
}
