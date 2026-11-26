#include "modloader.h"
#include <wchar.h>

static HANDLE g_log = INVALID_HANDLE_VALUE;

void log_init(void) {
    if (g_log != INVALID_HANDLE_VALUE) return;
    g_log = CreateFileW(
        L"modloader.log",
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

void log_close(void) {
    if (g_log != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log);
        g_log = INVALID_HANDLE_VALUE;
    }
}
