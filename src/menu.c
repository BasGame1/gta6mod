#include "modloader.h"
#include <stdio.h>
#include <string.h>

typedef enum {
    MENU_MAIN = 0,
    MENU_WORLD,
    MENU_PLAYER,
    MENU_SPAWNER,
    MENU_TOOLS,
    MENU_COUNT
} MenuPage;

typedef struct {
    const char *label;
    const char *tag;
    int target_page;
    int action_id;
} MenuItem;

enum {
    ACT_NONE = 0,
    ACT_CLOSE,
    ACT_DAY,
    ACT_NIGHT,
    ACT_POS,
    ACT_FPS,
    ACT_MONEY,
    ACT_DEATH,
    ACT_SPAWN_NPC,
    ACT_SPAWN_VEH,
    ACT_CONSOLE,
    ACT_RELOAD_ZIPS,
    ACT_TEX_STATS,
    ACT_INFO
};

static const MenuItem g_main_items[] = {
    {"World & Time",       ">", MENU_WORLD,   ACT_NONE},
    {"Player & Telemetry", ">", MENU_PLAYER,  ACT_NONE},
    {"Spawner",            ">", MENU_SPAWNER, ACT_NONE},
    {"Tools & Scripts",    ">", MENU_TOOLS,   ACT_NONE},
    {"Close Menu",         "",  -1,           ACT_CLOSE}
};

static const MenuItem g_world_items[] = {
    {"Set Time: Day (12:00)",   "12:00", -1, ACT_DAY},
    {"Set Time: Night (00:00)", "00:00", -1, ACT_NIGHT},
    {"Back",                    "<",     MENU_MAIN, ACT_NONE}
};

static const MenuItem g_player_items[] = {
    {"Read Player Pos",     "XYZ",   -1, ACT_POS},
    {"Read Current FPS",    "FPS",   -1, ACT_FPS},
    {"Add Cash (+$1000)",   "+$1K",  -1, ACT_MONEY},
    {"Fire Death Event",    "EVT",   -1, ACT_DEATH},
    {"Back",                "<",     MENU_MAIN, ACT_NONE}
};

static const MenuItem g_spawner_items[] = {
    {"Spawn Ped Nearby",     "PED", -1, ACT_SPAWN_NPC},
    {"Spawn Vehicle Nearby", "VEH", -1, ACT_SPAWN_VEH},
    {"Back",                 "<",   MENU_MAIN, ACT_NONE}
};

static const MenuItem g_tools_items[] = {
    {"Toggle Debug Console", "CON", -1, ACT_CONSOLE},
    {"Reload Zip Mods",      "ZIP", -1, ACT_RELOAD_ZIPS},
    {"Texture Map Stats",    "TEX", -1, ACT_TEX_STATS},
    {"Print MDK Info",       "INF", -1, ACT_INFO},
    {"Back",                 "<",   MENU_MAIN, ACT_NONE}
};

static const struct {
    const char *title;
    const MenuItem *items;
    int count;
} g_pages[MENU_COUNT] = {
    {"MAIN MENU",         g_main_items,    (int)(sizeof(g_main_items) / sizeof(g_main_items[0]))},
    {"WORLD & TIME",      g_world_items,   (int)(sizeof(g_world_items) / sizeof(g_world_items[0]))},
    {"PLAYER",            g_player_items,  (int)(sizeof(g_player_items) / sizeof(g_player_items[0]))},
    {"SPAWNER",           g_spawner_items, (int)(sizeof(g_spawner_items) / sizeof(g_spawner_items[0]))},
    {"TOOLS & SCRIPTS",   g_tools_items,   (int)(sizeof(g_tools_items) / sizeof(g_tools_items[0]))}
};

static volatile bool g_menuRunning = false;
static volatile bool g_menuOpen = false;
static HANDLE g_menuThread = NULL;
static HWND g_menuHwnd = NULL;
static int g_page = MENU_MAIN;
static int g_cursor = 0;
static char g_status[128] = "F4 Toggle | Arrows + Enter";

typedef ATOM (WINAPI *pRegisterClassW)(const WNDCLASSW *);
typedef BOOL (WINAPI *pUnregisterClassW)(LPCWSTR, HINSTANCE);
typedef HWND (WINAPI *pCreateWindowExW)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
typedef BOOL (WINAPI *pDestroyWindow)(HWND);
typedef BOOL (WINAPI *pShowWindow)(HWND, int);
typedef BOOL (WINAPI *pSetWindowPos)(HWND, HWND, int, int, int, int, UINT);
typedef BOOL (WINAPI *pInvalidateRect)(HWND, const RECT *, BOOL);
typedef BOOL (WINAPI *pPeekMessageW)(LPMSG, HWND, UINT, UINT, UINT);
typedef BOOL (WINAPI *pTranslateMessage)(const MSG *);
typedef LRESULT (WINAPI *pDispatchMessageW)(const MSG *);
typedef LRESULT (WINAPI *pDefWindowProcW)(HWND, UINT, WPARAM, LPARAM);
typedef HDC (WINAPI *pBeginPaint)(HWND, LPPAINTSTRUCT);
typedef BOOL (WINAPI *pEndPaint)(HWND, const PAINTSTRUCT *);
typedef int (WINAPI *pFillRect)(HDC, const RECT *, HBRUSH);
typedef int (WINAPI *pDrawTextA)(HDC, LPCSTR, int, LPRECT, UINT);
typedef SHORT (WINAPI *pGetAsyncKeyState)(int);

typedef HBRUSH (WINAPI *pCreateSolidBrush)(COLORREF);
typedef BOOL (WINAPI *pDeleteObject)(HGDIOBJ);
typedef int (WINAPI *pSetBkMode)(HDC, int);
typedef HFONT (WINAPI *pCreateFontA)(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCSTR);
typedef HGDIOBJ (WINAPI *pSelectObject)(HDC, HGDIOBJ);
typedef COLORREF (WINAPI *pSetTextColor)(HDC, COLORREF);

static struct {
    bool ready;
    pRegisterClassW RegisterClassW;
    pUnregisterClassW UnregisterClassW;
    pCreateWindowExW CreateWindowExW;
    pDestroyWindow DestroyWindow;
    pShowWindow ShowWindow;
    pSetWindowPos SetWindowPos;
    pInvalidateRect InvalidateRect;
    pPeekMessageW PeekMessageW;
    pTranslateMessage TranslateMessage;
    pDispatchMessageW DispatchMessageW;
    pDefWindowProcW DefWindowProcW;
    pBeginPaint BeginPaint;
    pEndPaint EndPaint;
    pFillRect FillRect;
    pDrawTextA DrawTextA;
    pGetAsyncKeyState GetAsyncKeyState;
    pCreateSolidBrush CreateSolidBrush;
    pDeleteObject DeleteObject;
    pSetBkMode SetBkMode;
    pCreateFontA CreateFontA;
    pSelectObject SelectObject;
    pSetTextColor SetTextColor;
} g_ui;

static bool init_ui_procs(void) {
    HMODULE u32 = LoadLibraryA("user32.dll");
    HMODULE g32 = LoadLibraryA("gdi32.dll");
    if (!u32 || !g32) return false;

    g_ui.RegisterClassW    = (pRegisterClassW)(void *)GetProcAddress(u32, "RegisterClassW");
    g_ui.UnregisterClassW  = (pUnregisterClassW)(void *)GetProcAddress(u32, "UnregisterClassW");
    g_ui.CreateWindowExW   = (pCreateWindowExW)(void *)GetProcAddress(u32, "CreateWindowExW");
    g_ui.DestroyWindow     = (pDestroyWindow)(void *)GetProcAddress(u32, "DestroyWindow");
    g_ui.ShowWindow        = (pShowWindow)(void *)GetProcAddress(u32, "ShowWindow");
    g_ui.SetWindowPos      = (pSetWindowPos)(void *)GetProcAddress(u32, "SetWindowPos");
    g_ui.InvalidateRect    = (pInvalidateRect)(void *)GetProcAddress(u32, "InvalidateRect");
    g_ui.PeekMessageW      = (pPeekMessageW)(void *)GetProcAddress(u32, "PeekMessageW");
    g_ui.TranslateMessage  = (pTranslateMessage)(void *)GetProcAddress(u32, "TranslateMessage");
    g_ui.DispatchMessageW  = (pDispatchMessageW)(void *)GetProcAddress(u32, "DispatchMessageW");
    g_ui.DefWindowProcW    = (pDefWindowProcW)(void *)GetProcAddress(u32, "DefWindowProcW");
    g_ui.BeginPaint        = (pBeginPaint)(void *)GetProcAddress(u32, "BeginPaint");
    g_ui.EndPaint          = (pEndPaint)(void *)GetProcAddress(u32, "EndPaint");
    g_ui.FillRect          = (pFillRect)(void *)GetProcAddress(u32, "FillRect");
    g_ui.DrawTextA         = (pDrawTextA)(void *)GetProcAddress(u32, "DrawTextA");
    g_ui.GetAsyncKeyState  = (pGetAsyncKeyState)(void *)GetProcAddress(u32, "GetAsyncKeyState");

    g_ui.CreateSolidBrush  = (pCreateSolidBrush)(void *)GetProcAddress(g32, "CreateSolidBrush");
    g_ui.DeleteObject      = (pDeleteObject)(void *)GetProcAddress(g32, "DeleteObject");
    g_ui.SetBkMode         = (pSetBkMode)(void *)GetProcAddress(g32, "SetBkMode");
    g_ui.CreateFontA       = (pCreateFontA)(void *)GetProcAddress(g32, "CreateFontA");
    g_ui.SelectObject      = (pSelectObject)(void *)GetProcAddress(g32, "SelectObject");
    g_ui.SetTextColor      = (pSetTextColor)(void *)GetProcAddress(g32, "SetTextColor");

    g_ui.ready = g_ui.RegisterClassW && g_ui.CreateWindowExW && g_ui.ShowWindow &&
                 g_ui.SetWindowPos && g_ui.InvalidateRect && g_ui.PeekMessageW &&
                 g_ui.DefWindowProcW && g_ui.BeginPaint && g_ui.EndPaint &&
                 g_ui.FillRect && g_ui.DrawTextA && g_ui.GetAsyncKeyState &&
                 g_ui.CreateSolidBrush && g_ui.DeleteObject && g_ui.SetBkMode &&
                 g_ui.CreateFontA && g_ui.SelectObject && g_ui.SetTextColor;
    return g_ui.ready;
}

static void set_status(const char *msg) {
    snprintf(g_status, sizeof(g_status), "%s", msg);
    g_exposed_api.log(msg);
}

static void exec_menu_action(int action_id) {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    switch (action_id) {
    case ACT_CLOSE:
        g_menuOpen = false;
        if (g_menuHwnd && g_ui.ShowWindow) g_ui.ShowWindow(g_menuHwnd, SW_HIDE);
        break;
    case ACT_DAY:
        set_status(g_exposed_api.day() ? "Time set: 12:00 Day" : "day() unavailable");
        break;
    case ACT_NIGHT:
        set_status(g_exposed_api.night() ? "Time set: 00:00 Night" : "night() unavailable");
        break;
    case ACT_POS:
        g_exposed_api.get_player_pos(&x, &y, &z);
        snprintf(g_status, sizeof(g_status), "Pos: %.1f, %.1f, %.1f", x, y, z);
        g_exposed_api.log(g_status);
        break;
    case ACT_FPS:
        snprintf(g_status, sizeof(g_status), "FPS: %.1f", g_exposed_api.get_fps());
        g_exposed_api.log(g_status);
        break;
    case ACT_MONEY:
        set_status(g_exposed_api.money(1000) ? "Added +$1000" : "money() RVA unconfirmed (0)");
        break;
    case ACT_DEATH:
        events_fire(EVT_DEATH, 0, "menu_trigger");
        set_status("Fired EVT_DEATH");
        break;
    case ACT_SPAWN_NPC:
        g_exposed_api.get_player_pos(&x, &y, &z);
        set_status(g_exposed_api.spawn_npc("a_m_y_hipster_01", x + 2.0f, y, z) ? "Spawned Ped" : "spawn_npc() RVA unconfirmed (0)");
        break;
    case ACT_SPAWN_VEH:
        g_exposed_api.get_player_pos(&x, &y, &z);
        set_status(g_exposed_api.spawn("adder", x + 4.0f, y, z) ? "Spawned Vehicle" : "spawn() RVA unconfirmed (0)");
        break;
    case ACT_CONSOLE:
        debug_set_enabled(true);
        set_status("Debug console enabled");
        break;
    case ACT_RELOAD_ZIPS:
        modzip_boot_packages();
        set_status("Reloaded mods/*.zip");
        break;
    case ACT_TEX_STATS: {
        uint32_t idx_cnt = 0, ov_cnt = 0;
        texmap_stats(&idx_cnt, &ov_cnt);
        snprintf(g_status, sizeof(g_status), "TexMap: %u idx, %u ovr", idx_cnt, ov_cnt);
        g_exposed_api.log(g_status);
        break;
    }
    case ACT_INFO:
        vm_exec_command("info");
        set_status("Printed MDK info");
        break;
    default:
        break;
    }
}

static void paint_menu(HDC hdc) {
    const int W = 310;
    const int rowH = 28;
    const int headerH = 54;
    const int subH = 24;
    const int count = g_pages[g_page].count;
    const int totalH = headerH + subH + count * rowH + 26;

    HBRUSH bgBrush = g_ui.CreateSolidBrush(RGB(18, 18, 22));
    RECT full = {0, 0, W, totalH};
    g_ui.FillRect(hdc, &full, bgBrush);
    g_ui.DeleteObject(bgBrush);

    HBRUSH hdrBrush = g_ui.CreateSolidBrush(RGB(22, 82, 168));
    RECT hdr = {0, 0, W, headerH};
    g_ui.FillRect(hdc, &hdr, hdrBrush);
    g_ui.DeleteObject(hdrBrush);

    HBRUSH subBrush = g_ui.CreateSolidBrush(RGB(10, 10, 14));
    RECT sub = {0, headerH, W, headerH + subH};
    g_ui.FillRect(hdc, &sub, subBrush);
    g_ui.DeleteObject(subBrush);

    g_ui.SetBkMode(hdc, TRANSPARENT);
    HFONT titleFont = g_ui.CreateFontA(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    HFONT itemFont = g_ui.CreateFontA(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");
    HFONT oldFont = (HFONT)g_ui.SelectObject(hdc, titleFont);

    g_ui.SetTextColor(hdc, RGB(255, 255, 255));
    RECT rTitle = {12, 6, W - 12, 34};
    g_ui.DrawTextA(hdc, "MDK MOD MENU", -1, &rTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    g_ui.SelectObject(hdc, itemFont);
    g_ui.SetTextColor(hdc, RGB(200, 225, 255));
    RECT rSubTitle = {12, 30, W - 12, headerH - 4};
    g_ui.DrawTextA(hdc, "Mods Development Kit", -1, &rSubTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    g_ui.SetTextColor(hdc, RGB(140, 190, 255));
    RECT rBarL = {10, headerH, W - 60, headerH + subH};
    g_ui.DrawTextA(hdc, g_pages[g_page].title, -1, &rBarL, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    char cntBuf[24];
    snprintf(cntBuf, sizeof(cntBuf), "%d / %d", g_cursor + 1, count);
    RECT rBarR = {W - 60, headerH, W - 10, headerH + subH};
    g_ui.DrawTextA(hdc, cntBuf, -1, &rBarR, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    for (int i = 0; i < count; i++) {
        int y0 = headerH + subH + i * rowH;
        RECT row = {0, y0, W, y0 + rowH};
        if (i == g_cursor) {
            HBRUSH sel = g_ui.CreateSolidBrush(RGB(238, 242, 248));
            g_ui.FillRect(hdc, &row, sel);
            g_ui.DeleteObject(sel);
            g_ui.SetTextColor(hdc, RGB(12, 14, 18));
        } else {
            g_ui.SetTextColor(hdc, RGB(235, 235, 240));
        }
        RECT rLbl = {12, y0, W - 65, y0 + rowH};
        RECT rTag = {W - 65, y0, W - 10, y0 + rowH};
        g_ui.DrawTextA(hdc, g_pages[g_page].items[i].label, -1, &rLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        g_ui.DrawTextA(hdc, g_pages[g_page].items[i].tag, -1, &rTag, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    int fy = headerH + subH + count * rowH;
    RECT ftr = {0, fy, W, fy + 26};
    HBRUSH ftrBrush = g_ui.CreateSolidBrush(RGB(12, 12, 16));
    g_ui.FillRect(hdc, &ftr, ftrBrush);
    g_ui.DeleteObject(ftrBrush);
    g_ui.SetTextColor(hdc, RGB(170, 175, 185));
    RECT rFtr = {10, fy, W - 10, fy + 26};
    g_ui.DrawTextA(hdc, g_status, -1, &rFtr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    g_ui.SelectObject(hdc, oldFont);
    g_ui.DeleteObject(titleFont);
    g_ui.DeleteObject(itemFont);
}

static LRESULT CALLBACK menu_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT && g_ui.ready) {
        PAINTSTRUCT ps;
        HDC hdc = g_ui.BeginPaint(hwnd, &ps);
        paint_menu(hdc);
        g_ui.EndPaint(hwnd, &ps);
        return 0;
    }
    return g_ui.DefWindowProcW ? g_ui.DefWindowProcW(hwnd, msg, wp, lp) : 0;
}

static void handle_key_press(void) {
    static const int vkeys[] = {VK_F4, VK_INSERT, VK_UP, VK_DOWN, VK_RETURN, VK_BACK, VK_NUMPAD8, VK_NUMPAD2, VK_NUMPAD5, VK_NUMPAD0};
    static SHORT prev[10] = {0};
    if (!g_ui.GetAsyncKeyState) return;

    for (int k = 0; k < 10; k++) {
        SHORT cur = g_ui.GetAsyncKeyState(vkeys[k]);
        bool pressed = ((cur & 0x8000) != 0) && ((prev[k] & 0x8000) == 0);
        prev[k] = cur;
        if (!pressed) continue;

        int vk = vkeys[k];
        if (vk == VK_F4 || vk == VK_INSERT) {
            menu_toggle();
            continue;
        }
        if (!g_menuOpen) continue;

        int count = g_pages[g_page].count;
        if (vk == VK_UP || vk == VK_NUMPAD8) {
            g_cursor = (g_cursor + count - 1) % count;
        } else if (vk == VK_DOWN || vk == VK_NUMPAD2) {
            g_cursor = (g_cursor + 1) % count;
        } else if (vk == VK_BACK || vk == VK_NUMPAD0) {
            if (g_page != MENU_MAIN) {
                g_page = MENU_MAIN;
                g_cursor = 0;
            } else {
                g_menuOpen = false;
                if (g_menuHwnd && g_ui.ShowWindow) g_ui.ShowWindow(g_menuHwnd, SW_HIDE);
            }
        } else if (vk == VK_RETURN || vk == VK_NUMPAD5) {
            const MenuItem *it = &g_pages[g_page].items[g_cursor];
            if (it->target_page >= 0) {
                g_page = it->target_page;
                g_cursor = 0;
            } else if (it->action_id != ACT_NONE) {
                exec_menu_action(it->action_id);
            }
        }
        if (g_menuHwnd && g_menuOpen && g_ui.SetWindowPos && g_ui.InvalidateRect) {
            int h = 54 + 24 + g_pages[g_page].count * 28 + 26;
            g_ui.SetWindowPos(g_menuHwnd, HWND_TOPMOST, 24, 24, 310, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            g_ui.InvalidateRect(g_menuHwnd, NULL, FALSE);
        }
    }
}

static DWORD WINAPI menu_worker(LPVOID param) {
    (void)param;
    if (!init_ui_procs()) {
        log_line(L"[Menu] Headless/HLE fallback (no user32/gdi32); use 'menu' in console.");
        return 0;
    }

    WNDCLASSW wc = {0};
    wc.lpfnWndProc = menu_wnd_proc;
    wc.hInstance = mod_get_self_module();
    wc.lpszClassName = L"MDKModMenuClass";
    g_ui.RegisterClassW(&wc);

    int initH = 54 + 24 + g_pages[MENU_MAIN].count * 28 + 26;
    g_menuHwnd = g_ui.CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName, L"MDK Mod Menu",
        WS_POPUP, 24, 24, 310, initH, NULL, NULL, wc.hInstance, NULL);

    if (!g_menuHwnd) {
        log_line(L"[Menu] No-GUI fallback; use 'menu' in console.");
    } else {
        log_line(L"[Menu] GTA-style MDK Mod Menu ready (press F4 or Insert).");
    }

    MSG msg;
    while (g_menuRunning) {
        while (g_ui.PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (g_ui.TranslateMessage) g_ui.TranslateMessage(&msg);
            if (g_ui.DispatchMessageW) g_ui.DispatchMessageW(&msg);
        }
        handle_key_press();
        Sleep(25);
    }

    if (g_menuHwnd && g_ui.DestroyWindow) {
        g_ui.DestroyWindow(g_menuHwnd);
        g_menuHwnd = NULL;
    }
    if (g_ui.UnregisterClassW) g_ui.UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}

void menu_toggle(void) {
    g_menuOpen = !g_menuOpen;
    if (g_menuHwnd && g_ui.ready) {
        int h = 54 + 24 + g_pages[g_page].count * 28 + 26;
        if (g_menuOpen) {
            g_ui.SetWindowPos(g_menuHwnd, HWND_TOPMOST, 24, 24, 310, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            g_ui.InvalidateRect(g_menuHwnd, NULL, FALSE);
        } else {
            g_ui.ShowWindow(g_menuHwnd, SW_HIDE);
        }
    }
    printf("+--- MDK MOD MENU (%s) [%s] ---+\n", g_menuOpen ? "OPEN" : "CLOSED", g_pages[g_page].title);
    for (int i = 0; g_menuOpen && i < g_pages[g_page].count; i++) {
        printf("| %c %-24s %6s |\n", (i == g_cursor) ? '>' : ' ', g_pages[g_page].items[i].label, g_pages[g_page].items[i].tag);
    }
    if (g_menuOpen) printf("+-----------------------------------+\n");
    fflush(stdout);
}

void menu_init(void) {
    if (g_menuRunning) return;
    g_menuRunning = true;
    g_menuThread = CreateThread(NULL, 0, menu_worker, NULL, 0, NULL);
}

void menu_shutdown(void) {
    if (!g_menuRunning) return;
    g_menuRunning = false;
    if (g_menuThread) {
        WaitForSingleObject(g_menuThread, 1000);
        CloseHandle(g_menuThread);
        g_menuThread = NULL;
    }
}
