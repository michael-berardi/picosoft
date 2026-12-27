#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#ifdef GUI
int WINAPI WinMain(HINSTANCE h, HINSTANCE prev, LPSTR args, int show) {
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
