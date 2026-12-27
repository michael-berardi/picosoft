#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#ifdef GUI
#include <commctrl.h>
static int created;
static LRESULT CALLBACK sub(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
    if (m == WM_USER && id == 42) return ref;
    return DefSubclassProc(h, m, w, l);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_CREATE && ((CREATESTRUCTW *)l)->lpCreateParams == (void *)0x1234) created++;
    return DefWindowProcW(h, m, w, l);
}
int WINAPI WinMain(HINSTANCE h, HINSTANCE prev, LPSTR args, int show) {
    WNDCLASSEXW cls = {.cbSize = sizeof cls, .lpfnWndProc = proc, .hInstance = h, .lpszClassName = L"TestWindow32"};
    WNDCLASSEXW info = {.cbSize = sizeof info};
    ATOM atom = RegisterClassExW(&cls);
    if (!atom || !GetClassInfoExW(h, cls.lpszClassName, &info) || info.lpfnWndProc != proc) return 2;
    HWND window = CreateWindowExW(0, (LPCWSTR)(ULONG_PTR)atom, L"test", WS_OVERLAPPEDWINDOW,
                                  0, 0, 100, 100, NULL, NULL, h, (void *)0x1234);
    if (!window || created != 1) return 3;
    DWORD_PTR data = 0;
    if (!SetWindowSubclass(window, sub, 42, 123) || !GetWindowSubclass(window, sub, 42, &data) || data != 123) return 4;
    if (SendMessageW(window, WM_USER, 0, 0) != 123 || !RemoveWindowSubclass(window, sub, 42)) return 5;
    if (!DestroyWindow(window)) return 6;
    HMENU menu = CreatePopupMenu();
    MENUITEMINFOW mi = {.cbSize = sizeof mi, .fMask = MIIM_ID | MIIM_STRING, .wID = 11, .dwTypeData = L"test"};
    if (!menu || !InsertMenuItemW(menu, 0, TRUE, &mi)) return 7;
    WCHAR label[16];
    mi.dwTypeData = label; mi.cch = 16; mi.wID = 0;
    if (!GetMenuItemInfoW(menu, 0, TRUE, &mi) || mi.wID != 11 || mi.cch != 4 || wcscmp(label, L"test")) return 8;
    if (!RemoveMenu(menu, 0, MF_BYPOSITION) || !DestroyMenu(menu)) return 9;
    return MessageBoxW(NULL, L"PE32", L"test", MB_OK) != IDOK;
}
#else
static volatile int hits;
static LONG CALLBACK handler(EXCEPTION_POINTERS *p) {
    if (p->ExceptionRecord->ExceptionCode == 0xe0102030) {
        hits++;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (p->ExceptionRecord->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION) {
        hits++;
        p->ContextRecord->Eip += 2;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
int main(int argc, char **argv) {
    DWORD teb, peb;
    __asm__("movl %%fs:0x18,%0; movl %%fs:0x30,%1" : "=r"(teb), "=r"(peb));
    BOOL wow = FALSE;
    if (!IsWow64Process(GetCurrentProcess(), &wow) || !wow || *(DWORD *)(teb + 24) != teb ||
        *(HMODULE *)(peb + 8) != GetModuleHandleA(NULL))
        return 1;
    char *p = calloc(1, 256);
    if (!p || argc < 1 || !argv[0][0])
        return 2;
    if (!GetSystemWow64DirectoryA(p, 256) || strcmp(p, "C:\\windows\\SysWOW64"))
        return 3;
    HANDLE h = CreateFileA("x86.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD n = 0;
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, "wine-free", 10, &n, NULL) || n != 10 ||
        SetFilePointer(h, 0, NULL, FILE_BEGIN))
        return 4;
    if (!ReadFile(h, p, 10, &n, NULL) || strcmp(p, "wine-free") || !CloseHandle(h) || !DeleteFileA("x86.tmp"))
        return 5;
    HKEY k;
    DWORD v = 123;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, "Software\\WowCheck", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL))
        return 6;
    if (RegSetValueExA(k, "v", 0, REG_DWORD, (BYTE *)&v, 4))
        return 7;
    v = 0;
    n = 4;
    if (RegQueryValueExA(k, "v", 0, NULL, (BYTE *)&v, &n) || v != 123 || RegCloseKey(k))
        return 8;
    if (!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Software\\WowCheck", 0, KEY_READ | KEY_WOW64_64KEY, &k))
        return 9;
    void *token = AddVectoredExceptionHandler(1, handler);
    RaiseException(0xe0102030, 0, 0, NULL);
    __asm__ volatile("ud2");
    if (hits != 2 || !RemoveVectoredExceptionHandler(token))
        return 10;
    printf("%s %d\n", p, (int)v);
    free(p);
    return 0;
}
#endif
