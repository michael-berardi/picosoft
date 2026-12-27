#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static volatile LONG g_attach_count = 0;

__declspec(dllexport) LONG runtimes_dll_attach_count(void) {
    return g_attach_count;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)inst; (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        if (reserved) return FALSE; /* LoadLibrary, not a static import */
        InterlockedIncrement(&g_attach_count);
        /* Re-entrant LoadLibrary during DllMain must not re-attach this or outer DLLs. */
        HMODULE k = LoadLibraryW(L"kernel32.dll");
        if (!k) return FALSE;
        FreeLibrary(k);
    }
    return TRUE;
}
