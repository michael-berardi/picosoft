/* PE32 (i686) ABI signature-table regression test:
 * stdcall, cdecl, 64-bit arguments and returns, layout-differing structs,
 * callbacks, x87 double returns, VirtualAlloc/VirtualQuery, and CRT streams. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <wintrust.h>
#include <softpub.h>

static int __cdecl cmp_int(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static volatile DWORD g_thread_val;
static DWORD WINAPI worker(LPVOID arg) {
    g_thread_val = (DWORD)(ULONG_PTR)arg + 100;
    return g_thread_val;
}

int main(void) {
    /* 1. stdcall: GetSystemTimeAsFileTime, SetErrorMode */
    FILETIME ft = {0, 0};
    GetSystemTimeAsFileTime(&ft);
    if (!ft.dwLowDateTime && !ft.dwHighDateTime) return 1;
    SetErrorMode(SEM_FAILCRITICALERRORS);

    /* 2. Layout-differing structs: SYSTEM_INFO (36B), STARTUPINFOA (68B) */
    SYSTEM_INFO si;
    memset(&si, 0xCC, sizeof si);
    GetSystemInfo(&si);
    if (si.dwPageSize != 4096 || si.dwNumberOfProcessors < 1) return 2;

    STARTUPINFOA sui;
    memset(&sui, 0xCC, sizeof sui);
    GetStartupInfoA(&sui);
    if (sui.cb != sizeof(STARTUPINFOA)) return 3;

    /* 3. 64-bit return (EDX:EAX): GetTickCount64 and _strtoi64 */
    ULONGLONG t64 = GetTickCount64();
    if (!t64) return 4;
    char *endp = NULL;
    long long big = _strtoi64("0x123456789abcZ", &endp, 16);
    if (big != 0x123456789abcLL || !endp || *endp != 'Z') return 5;

    /* 4. 64-bit argument: SetFilePointerEx + OVERLAPPED ReadFile/WriteFile */
    HANDLE hf = CreateFileA("wow_abi.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (hf == INVALID_HANDLE_VALUE) return 6;
    DWORD nw = 0;
    if (!WriteFile(hf, "0123456789abcdef", 16, &nw, NULL) || nw != 16) return 7;
    LARGE_INTEGER dist, pos;
    dist.QuadPart = 6;
    pos.QuadPart = -1;
    if (!SetFilePointerEx(hf, dist, &pos, FILE_BEGIN) || pos.QuadPart != 6) return 8;
    OVERLAPPED ov;
    memset(&ov, 0, sizeof ov);
    ov.Offset = 10;
    char buf[16] = {0};
    DWORD nr = 0;
    if (!ReadFile(hf, buf, 6, &nr, &ov) || nr != 6 || strcmp(buf, "abcdef")) return 9;
    CloseHandle(hf);
    DeleteFileA("wow_abi.tmp");

    /* 5. VirtualAlloc / VirtualQuery (28B MBI32) / VirtualFree */
    void *vm = VirtualAlloc(NULL, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!vm) return 10;
    memset(vm, 0x5A, 4096);
    MEMORY_BASIC_INFORMATION mbi;
    memset(&mbi, 0, sizeof mbi);
    if (VirtualQuery(vm, &mbi, sizeof mbi) != sizeof mbi || mbi.State != MEM_COMMIT || mbi.RegionSize < 4096) return 11;
    if (!VirtualFree(vm, 0, MEM_RELEASE)) return 12;

    /* 6. cdecl callback (qsort) + getenv/_putenv + x87 double return (strtod/sqrt) */
    int nums[5] = {42, 7, 99, 1, 13};
    qsort(nums, 5, sizeof(int), cmp_int);
    if (nums[0] != 1 || nums[1] != 7 || nums[2] != 13 || nums[3] != 42 || nums[4] != 99) return 13;

    if (_putenv("WOW_ABI_VAR=picosoft32") != 0) return 14;
    const char *ev = getenv("WOW_ABI_VAR");
    if (!ev || strcmp(ev, "picosoft32")) return 15;

    char *dend = NULL;
    double dv = strtod("16.0x", &dend);
    if (fabs(dv - 16.0) > 1e-9 || !dend || *dend != 'x') return 16;
    double sv = sqrt(dv);
    if (fabs(sv - 4.0) > 1e-9) return 17;

    /* 7. Non-stdio FILE* streams via iob32 */
    FILE *fp = fopen("wow_stream.tmp", "wb");
    if (!fp) return 18;
    fprintf(fp, "line=%d:%s\n", 77, "ok");
    fclose(fp);
    fp = fopen("wow_stream.tmp", "rb");
    if (!fp) return 19;
    char line[64] = {0};
    if (!fgets(line, sizeof line, fp) || strncmp(line, "line=77:ok", 10)) return 20;
    fclose(fp);
    DeleteFileA("wow_stream.tmp");

    /* 8. Thread callback + WaitForMultipleObjects (HANDLE[] array) + DuplicateHandle */
    HANDLE evh = CreateEventA(NULL, TRUE, TRUE, NULL);
    HANDLE dup = NULL;
    if (!evh || !DuplicateHandle(GetCurrentProcess(), evh, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS) || !dup) return 21;
    HANDLE th = CreateThread(NULL, 0, worker, (LPVOID)23, 0, NULL);
    if (!th) return 22;
    HANDLE arr[2] = {th, dup};
    if (WaitForMultipleObjects(2, arr, TRUE, 5000) != WAIT_OBJECT_0) return 23;
    DWORD ec = 0;
    if (!GetExitCodeThread(th, &ec) || ec != 123 || g_thread_val != 123) return 24;
    CloseHandle(th);
    CloseHandle(dup);
    CloseHandle(evh);

    WCHAR root[8];
    if (!GetVolumePathNameW(L"C:\\windows", root, 8) || wcscmp(root, L"C:\\")) return 25;
    typedef LONG (WINAPI *CreateJob)(HANDLE *, DWORD, void *);
    CreateJob make_job = (CreateJob)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtCreateJobObject");
    struct { HANDLE job; DWORD sentinel; } state = {NULL, 0x12345678};
    if (!make_job || make_job(&state.job, JOB_OBJECT_ALL_ACCESS, NULL) ||
        state.sentinel != 0x12345678 || !CloseHandle(state.job)) return 26;

    /* The file/union pointers and the state handle are four bytes each. */
    WCHAR exe[MAX_PATH];
    if (!GetModuleFileNameW(NULL, exe, MAX_PATH)) return 27;
    WINTRUST_FILE_INFO fi = {.cbStruct = sizeof fi, .pcwszFilePath = exe};
    WINTRUST_DATA wd = {.cbStruct = sizeof wd, .dwUIChoice = WTD_UI_NONE,
        .dwUnionChoice = WTD_CHOICE_FILE, .dwStateAction = WTD_STATEACTION_VERIFY};
    wd.pFile = &fi;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    if (WinVerifyTrust(NULL, &action, &wd) != TRUST_E_NOSIGNATURE) return 28;
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    if (WinVerifyTrust(NULL, &action, &wd) || wd.hWVTStateData) return 29;
    return 0;
}
