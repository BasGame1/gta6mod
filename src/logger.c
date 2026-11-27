#include "modloader.h"
#include <wchar.h>

static HANDLE g_log = INVALID_HANDLE_VALUE;

void log_init(void) {
    if (g_log != INVALID_HANDLE_VALUE) return;
    wchar_t path[MAX_PATH];
    mod_make_rel_path_w(path, MAX_PATH, L"modloader.log");
    g_log = CreateFileW(
        path,
        FILE_APPEND_DATA,
        FILE_SHARE_READ,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
}

void log_line(const wchar_t *msg) {
    if (g_log == INVALID_HANDLE_VALUE) log_init();
    if (g_log != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(g_log, msg, (DWORD)(wcslen(msg) * sizeof(wchar_t)), &written, NULL);
        WriteFile(g_log, L"\r\n", 4, &written, NULL);
    }
}

void log_line_utf8(const char *msg) {
    if (!msg) return;
    wchar_t wbuf[1024];
    int n = MultiByteToWideChar(CP_UTF8, 0, msg, -1, wbuf, (int)(sizeof(wbuf) / sizeof(wbuf[0])));
    if (n > 0) {
        log_line(wbuf);
    }
}

void log_close(void) {
    if (g_log != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log);
        g_log = INVALID_HANDLE_VALUE;
    }
}
