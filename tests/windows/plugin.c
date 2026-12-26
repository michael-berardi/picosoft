/* A DLL with an entry point and exports. */
#include <windows.h>
static int attached;
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r) { (void)h; (void)r; if (why == DLL_PROCESS_ATTACH) attached++; return TRUE; }
__declspec(dllexport) int plugin_add(int a, int b) { return a + b; }
__declspec(dllexport) int plugin_attached(void) { return attached; }
