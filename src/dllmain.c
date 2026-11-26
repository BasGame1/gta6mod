#include "modloader.h"

__declspec(dllexport) void ModLoader_InitStub(void) {
    /* Placeholder export */
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        log_init();
        log_line(L"[Init] ModLoader attached.");
        hook_install();
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        hook_remove();
        log_close();
    }
    return TRUE;
}
