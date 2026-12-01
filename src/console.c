#include "modloader.h"
#include <stdio.h>
#include <string.h>

static volatile bool g_debugActive = false;
static HANDLE g_consoleThread = NULL;

static DWORD WINAPI debug_console_worker(LPVOID param) {
    (void)param;
    char input[512];

    printf("> ");
    fflush(stdout);

    while (g_debugActive) {
        if (fgets(input, sizeof(input), stdin) != NULL) {
            size_t len = strlen(input);
            while (len > 0 && (input[len - 1] == '\r' || input[len - 1] == '\n')) {
                input[--len] = '\0';
            }
            if (len > 0) {
                vm_exec_command(input);
            }
            if (g_debugActive) {
                printf("> ");
                fflush(stdout);
            }
        } else {
            if (feof(stdin)) break;
            Sleep(50);
        }
    }
    return 0;
}

void debug_update_telemetry_title(void) {
    if (!g_debugActive) return;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    g_exposed_api.get_player_pos(&x, &y, &z);
    char title[256];
    snprintf(title, sizeof(title),
             "MDK Debug HUD | FPS: %.1f | Pos: (%.2f, %.2f, %.2f)",
             g_exposed_api.get_fps(), x, y, z);
    SetConsoleTitleA(title);
}

void debug_set_enabled(bool enable) {
    if (enable && !g_debugActive) {
        g_debugActive = true;
        if (GetConsoleWindow() == NULL && AllocConsole()) {
            freopen("CONIN$", "r", stdin);
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
        logo();
        printf("=== MDK (Mods Development Kit) Console v%d ===\n", VERSION);
        printf("Type 'help' for commands (menu, day, night, money, tp, spawn_npc, spawn, script, echo, pos, fps, logo, info)\n");
        fflush(stdout);
        g_consoleThread = CreateThread(NULL, 0, debug_console_worker, NULL, 0, NULL);
    } else if (!enable && g_debugActive) {
        g_debugActive = false;
        FreeConsole();
        if (g_consoleThread) {
            CloseHandle(g_consoleThread);
            g_consoleThread = NULL;
        }
    }
}
