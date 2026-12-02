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

#include <stdio.h>
#include <string.h>

static void print_gtavi_gradient_str(const char *s) {
    if (!s || !s[0]) return;
    size_t len = strlen(s);
    /* GTA VI Vice City gradient: Neon Pink (255,95,162) -> Violet (168,85,247) -> Cyan (0,229,255) */
    for (size_t i = 0; i < len; i++) {
        double t = (len <= 1) ? 0.0 : (double)i / (double)(len - 1);
        int r, g, b;
        if (t < 0.5) {
            double u = t * 2.0;
            r = (int)(255.0 + u * (168.0 - 255.0));
            g = (int)(95.0  + u * (85.0  - 95.0));
            b = (int)(162.0 + u * (247.0 - 162.0));
        } else {
            double u = (t - 0.5) * 2.0;
            r = (int)(168.0 + u * (0.0   - 168.0));
            g = (int)(85.0  + u * (229.0 - 85.0));
            b = (int)(247.0 + u * (255.0 - 247.0));
        }
        printf("\033[38;2;%d;%d;%dm%c", r, g, b, s[i]);
    }
    printf("\033[0m");
}

void log_line_utf8(const char *msg) {
    if (!msg) return;
    const char *tag = "[INFO]";
    const char *body = msg;
    int kind = 0; /* 0=info/gradient, 1=success(green), 2=error(red) */

    if (strncmp(msg, "[SUCCESS]", 9) == 0) {
        tag = "[SUCCESS]"; body = msg + 9; kind = 1;
    } else if (strncmp(msg, "[ERROR]", 7) == 0) {
        tag = "[ERROR]"; body = msg + 7; kind = 2;
    } else if (strncmp(msg, "[INFO]", 6) == 0) {
        tag = "[INFO]"; body = msg + 6; kind = 0;
    } else if (strstr(msg, "FAIL") || strstr(msg, "Error") || strstr(msg, "error") ||
               strstr(msg, "Rejected") || strstr(msg, "Blocked") || strstr(msg, "Unknown")) {
        tag = "[ERROR]"; kind = 2;
    } else if (strstr(msg, "PASSED") || strstr(msg, "Success") || strstr(msg, "Loaded '") ||
               strstr(msg, "verified") || strstr(msg, "Routed")) {
        tag = "[SUCCESS]"; kind = 1;
    }
    while (*body == ' ') body++;

    char formatted[1024];
    snprintf(formatted, sizeof(formatted), "%s %s", tag, body);

    wchar_t wbuf[1024];
    int n = MultiByteToWideChar(CP_UTF8, 0, formatted, -1, wbuf, (int)(sizeof(wbuf) / sizeof(wbuf[0])));
    if (n > 0) {
        log_line(wbuf);
    }

    if (kind == 1) {
        printf("\033[32m%s\033[0m ", tag);
        print_gtavi_gradient_str(body);
        printf("\n");
    } else if (kind == 2) {
        printf("\033[31m%s\033[0m ", tag);
        print_gtavi_gradient_str(body);
        printf("\n");
    } else {
        print_gtavi_gradient_str(formatted);
        printf("\n");
    }
    fflush(stdout);
}

void log_close(void) {
    if (g_log != INVALID_HANDLE_VALUE) {
        CloseHandle(g_log);
        g_log = INVALID_HANDLE_VALUE;
    }
}
