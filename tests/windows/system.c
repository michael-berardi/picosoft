/* Files, processes, threads, DLLs, registry, random numbers, hashes and sockets. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>

static int failed;
#define CHECK(e) do { if (!(e)) { printf("FAIL %s:%d %s (error %lu)\n", __FILE__, __LINE__, #e, GetLastError()); failed++; } } while (0)

static CRITICAL_SECTION cs;
static volatile LONG inter;
static int guarded;
static DWORD WINAPI work(void *p) {
    for (int i = 0; i < 20000; i++) { EnterCriticalSection(&cs); guarded++; LeaveCriticalSection(&cs); InterlockedIncrement(&inter); }
    return (DWORD)(ULONG_PTR)p;
}
static unsigned __stdcall work2(void *p) { SetEvent((HANDLE)p); return 9; }
static CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT;
static SRWLOCK srw = SRWLOCK_INIT;
static int ready;
static DWORD WINAPI waker(void *p) { (void)p; AcquireSRWLockExclusive(&srw); ready = 1; ReleaseSRWLockExclusive(&srw); WakeAllConditionVariable(&cv); return 0; }
static DWORD WINAPI server(void *p) {
    SOCKET s = accept((SOCKET)p, NULL, NULL);
    char b[64];
    int n = recv(s, b, sizeof b, 0);
    for (int i = 0; i < n; i++) b[i] = (char)toupper((unsigned char)b[i]);
    send(s, b, n, 0);
    closesocket(s);
    return 0;
}
static __thread int per_thread = 5;
static DWORD WINAPI tls_work(void *p) { (void)p; per_thread++; return (DWORD)per_thread; }

static void files(void) {
    CreateDirectoryW(L"ps_dir", NULL);
    HANDLE h = CreateFileW(L"ps_dir\\\u00e4 file.txt", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    CHECK(h != INVALID_HANDLE_VALUE);
    DWORD n = 0;
    CHECK(WriteFile(h, "hello world", 11, &n, NULL) && n == 11);
    LARGE_INTEGER at = {.QuadPart = 6}, size;
    CHECK(SetFilePointerEx(h, at, NULL, FILE_BEGIN));
    char b[32] = "";
    CHECK(ReadFile(h, b, sizeof b, &n, NULL) && n == 5 && !memcmp(b, "world", 5));
    CHECK(GetFileSizeEx(h, &size) && size.QuadPart == 11);
    CloseHandle(h);
    CHECK(CreateFileW(L"ps_dir\\none", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND);
    CHECK(CopyFileW(L"ps_dir\\\u00e4 file.txt", L"ps_dir\\b.TXT", FALSE));
    WIN32_FIND_DATAW d;
    int seen = 0;
    HANDLE f = FindFirstFileW(L"ps_dir\\*.txt", &d);
    CHECK(f != INVALID_HANDLE_VALUE);
    do { seen++; CHECK(d.nFileSizeLow == 11); } while (FindNextFileW(f, &d));
    CHECK(GetLastError() == ERROR_NO_MORE_FILES && seen == 2);
    FindClose(f);
    CHECK(GetFileAttributesW(L"ps_dir") == FILE_ATTRIBUTE_DIRECTORY);
    CHECK(MoveFileExW(L"ps_dir\\b.TXT", L"ps_dir\\c.txt", 0));
    CHECK(!RemoveDirectoryW(L"ps_dir") && GetLastError() == ERROR_DIR_NOT_EMPTY);
    CHECK(DeleteFileW(L"ps_dir\\c.txt") && DeleteFileW(L"ps_dir\\\u00e4 file.txt") && RemoveDirectoryW(L"ps_dir"));
    FILE *t = fopen("ps_text.txt", "w");
    fprintf(t, "one\ntwo %d\n", 2);
    fclose(t);
    t = fopen("ps_text.txt", "rb");
    CHECK(fread(b, 1, 32, t) == 12 && !memcmp(b, "one\r\ntwo 2\r\n", 12));
    fclose(t);
    t = fopen("ps_text.txt", "r");
    int v = 0;
    CHECK(fgets(b, 32, t) && !strcmp(b, "one\n") && fscanf(t, "two %d", &v) == 1 && v == 2);
    fclose(t);
    remove("ps_text.txt");
}

static void registry(void) {
    HKEY k;
    DWORD dw = 42, type, n = 4, got = 0;
    CHECK(!RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Trial\\Sub", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL));
    CHECK(!RegSetValueExW(k, L"Count", 0, REG_DWORD, (BYTE *)&dw, 4));
    CHECK(!RegSetValueExA(k, "Name", 0, REG_SZ, (BYTE *)"value", 6));
    CHECK(!RegQueryValueExW(k, L"count", NULL, &type, (BYTE *)&got, &n) && got == 42 && type == REG_DWORD);
    WCHAR w[16];
    n = sizeof w;
    CHECK(!RegQueryValueExW(k, L"Name", NULL, &type, (BYTE *)w, &n) && !wcscmp(w, L"value") && n == 12);
    CHECK(RegQueryValueExW(k, L"none", NULL, NULL, NULL, NULL) == ERROR_FILE_NOT_FOUND);
    RegCloseKey(k);
    CHECK(!RegOpenKeyExW(HKEY_CURRENT_USER, L"SOFTWARE\\trial", 0, KEY_READ, &k));
    n = 16;
    CHECK(!RegEnumKeyExW(k, 0, w, &n, NULL, NULL, NULL, NULL) && !wcscmp(w, L"Sub"));
    CHECK(!RegDeleteKeyW(k, L"Sub"));
    RegCloseKey(k);
    CHECK(!RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Trial"));
}

static void threads(void) {
    HANDLE t[4];
    DWORD code;
    InitializeCriticalSection(&cs);
    for (int i = 0; i < 4; i++) t[i] = CreateThread(NULL, 0, work, (void *)(ULONG_PTR)i, 0, NULL);
    CHECK(WaitForMultipleObjects(4, t, TRUE, 10000) == WAIT_OBJECT_0);
    CHECK(guarded == 80000 && inter == 80000);
    CHECK(GetExitCodeThread(t[3], &code) && code == 3);
    for (int i = 0; i < 4; i++) CloseHandle(t[i]);
    HANDLE e = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(WaitForSingleObject(e, 5) == WAIT_TIMEOUT);
    HANDLE b = (HANDLE)_beginthreadex(NULL, 0, work2, e, 0, NULL);
    CHECK(WaitForSingleObject(e, 5000) == WAIT_OBJECT_0 && WaitForSingleObject(b, 5000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(b, &code) && code == 9);
    b = CreateThread(NULL, 0, waker, NULL, 0, NULL);
    AcquireSRWLockExclusive(&srw);
    while (!ready) CHECK(SleepConditionVariableSRW(&cv, &srw, 5000, 0));
    ReleaseSRWLockExclusive(&srw);
    WaitForSingleObject(b, INFINITE);
    b = CreateThread(NULL, 0, tls_work, NULL, 0, NULL);
    WaitForSingleObject(b, INFINITE);
    CHECK(GetExitCodeThread(b, &code) && code == 6 && per_thread == 5);
}

static void sockets(void) {
    WSADATA w;
    CHECK(!WSAStartup(MAKEWORD(2, 2), &w));
    SOCKET l = socket(AF_INET, SOCK_STREAM, 0), s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int n = sizeof a;
    CHECK(!bind(l, (struct sockaddr *)&a, n) && !listen(l, 4) && !getsockname(l, (struct sockaddr *)&a, &n));
    HANDLE t = CreateThread(NULL, 0, server, (void *)l, 0, NULL);
    CHECK(!connect(s, (struct sockaddr *)&a, sizeof a));
    char b[16] = "";
    CHECK(send(s, "ping", 4, 0) == 4 && recv(s, b, 16, 0) == 4 && !memcmp(b, "PING", 4));
    CHECK(recv(s, b, 16, 0) == 0);
    WaitForSingleObject(t, INFINITE);
    closesocket(s);
    struct addrinfo *r, h = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    CHECK(!getaddrinfo("127.0.0.1", "80", &h, &r) && ((struct sockaddr_in *)r->ai_addr)->sin_port == htons(80));
    freeaddrinfo(r);
    s = socket(AF_INET, SOCK_STREAM, 0);
    closesocket(l);
    CHECK(connect(s, (struct sockaddr *)&a, sizeof a) == SOCKET_ERROR && WSAGetLastError() == WSAECONNREFUSED);
    WSACleanup();
}

static void crypto(void) {
    BYTE r[32] = {0}, zero[32] = {0}, out[32];
    CHECK(!BCryptGenRandom(NULL, r, 32, BCRYPT_USE_SYSTEM_PREFERRED_RNG) && memcmp(r, zero, 32));
    BCRYPT_ALG_HANDLE a;
    BCRYPT_HASH_HANDLE h;
    CHECK(!BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, NULL, 0) && !BCryptCreateHash(a, &h, NULL, 0, NULL, 0, 0));
    CHECK(!BCryptHashData(h, (BYTE *)"abc", 3, 0) && !BCryptFinishHash(h, out, 32, 0));
    CHECK(out[0] == 0xba && out[1] == 0x78 && out[31] == 0xad);
    BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(a, 0);
}

static void child(const char *self) {
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE r, w;
    CHECK(CreatePipe(&r, &w, &sa, 0) && SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0));
    STARTUPINFOA si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = w, .hStdError = GetStdHandle(STD_ERROR_HANDLE), .hStdInput = GetStdHandle(STD_INPUT_HANDLE)};
    PROCESS_INFORMATION pi;
    char cmd[600], b[64] = "";
    snprintf(cmd, sizeof cmd, "\"%s\" child \"a b\" \"q\\\"q\"", self);
    CHECK(CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi));
    CloseHandle(w);
    DWORD n, code = 0, all = 0;
    while (all < 60 && ReadFile(r, b + all, 60 - all, &n, NULL) && n) all += n;
    CHECK(GetLastError() == ERROR_BROKEN_PIPE && !strcmp(b, "a b|q\"q"));
    WaitForSingleObject(pi.hProcess, INFINITE);
    CHECK(GetExitCodeProcess(pi.hProcess, &code) && code == 17);
}

static void text(void) {
    WCHAR w[32];
    char b[64], *msg = NULL;
    CHECK(MultiByteToWideChar(CP_UTF8, 0, "z\xC3\xA9\xF0\x9F\x98\x80", -1, w, 32) == 5 && w[1] == 0xE9 && w[2] == 0xD83D);
    CHECK(WideCharToMultiByte(CP_UTF8, 0, w, -1, b, 64, NULL, NULL) == 8 && !strcmp(b, "z\xC3\xA9\xF0\x9F\x98\x80"));
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM, NULL, ERROR_ACCESS_DENIED, 0, (char *)&msg, 0, NULL);
    CHECK(msg && !strcmp(msg, "Access is denied.\r\n"));
    LocalFree(msg);
    CHECK(SetEnvironmentVariableA("PS_X", "y") && GetEnvironmentVariableA("ps_x", b, 64) == 1 && b[0] == 'y');
    CHECK(!strcmp(getenv("OS"), "Windows_NT"));
    snprintf(b, 64, "%5.2f|%-4d|%x|%lld|%s|%c|%e", 3.14159, 7, 255, -5000000000LL, "s", 'c', 12345.678);
    CHECK(!strcmp(b, " 3.14|7   |ff|-5000000000|s|c|1.234568e+04"));
    LARGE_INTEGER f, q1, q2;
    CHECK(QueryPerformanceFrequency(&f) && QueryPerformanceCounter(&q1));
    Sleep(5);
    QueryPerformanceCounter(&q2);
    double ms = (double)(q2.QuadPart - q1.QuadPart) * 1000 / (double)f.QuadPart;
    CHECK(ms >= 4.9 && ms < 2000);
    SYSTEMTIME st;
    GetLocalTime(&st);
    CHECK(st.wYear >= 2024 && st.wMonth >= 1 && st.wMonth <= 12);
}

static void library(void) {
    HMODULE m = LoadLibraryW(L"plugin.dll");
    CHECK(m);
    if (!m) return;
    int (*add)(int, int) = (void *)GetProcAddress(m, "plugin_add");
    int (*attached)(void) = (void *)GetProcAddress(m, "plugin_attached");
    CHECK(add && add(2, 3) == 5 && attached && attached() == 1);
    CHECK(!GetProcAddress(m, "none") && GetLastError() == ERROR_PROC_NOT_FOUND);
    CHECK(FreeLibrary(m));
    CHECK(!LoadLibraryW(L"absent.dll") && GetLastError() == ERROR_MOD_NOT_FOUND);
}

static ULONG_PTR fault_kind, fault_at;
static LONG WINAPI on_fault(EXCEPTION_POINTERS *p) {
    if (p->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    fault_kind = p->ExceptionRecord->ExceptionInformation[0];
    fault_at = p->ExceptionRecord->ExceptionInformation[1];
    p->ContextRecord->Rax = (DWORD64)(ULONG_PTR)&guarded;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void faults(void) {
    void *h = AddVectoredExceptionHandler(1, on_fault);
    long long got = 0;
    guarded = 77;
    __asm__ volatile("xor %%eax, %%eax\n\tmovl (%%rax), %%ecx\n\tmov %%rcx, %0" : "=r"(got) : : "rax", "rcx");
    CHECK((int)got == 77 && !fault_kind && !fault_at);
    __asm__ volatile("mov $16, %%eax\n\tmovl $78, (%%rax)" : : : "rax", "memory");
    CHECK(guarded == 78 && fault_kind == 1 && fault_at == 16);
    RemoveVectoredExceptionHandler(h);
    MEMORY_BASIC_INFORMATION mi;
    BYTE *p = VirtualAlloc(NULL, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(p && !p[100] && VirtualQuery(p + 10, &mi, sizeof mi) && mi.State == MEM_COMMIT && mi.Protect == PAGE_READWRITE);
    DWORD old;
    static const BYTE code[] = {0xB8, 0x2A, 0, 0, 0, 0xC3};
    memcpy(p, code, sizeof code);
    CHECK(VirtualProtect(p, 4096, PAGE_EXECUTE_READ, &old) && old == PAGE_READWRITE);
    CHECK(((int (*)(void))p)() == 42);
    CHECK(VirtualFree(p, 0, MEM_RELEASE));
}

/* Programs may mark the top 17 bits of a pointer, as Go's completion ports do. */
static DWORD WINAPI addresses(void *u) {
    int here;
    ULONG_PTR all = (ULONG_PTR)&here | (ULONG_PTR)addresses | (ULONG_PTR)NtCurrentTeb();
    for (int i = 0; i < 300; i++) all |= (ULONG_PTR)malloc((size_t)i * i + 1) | (ULONG_PTR)HeapAlloc(GetProcessHeap(), 0, 24);
    for (int i = 0; i < 50; i++) all |= (ULONG_PTR)VirtualAlloc(NULL, 1 << 20, MEM_RESERVE, PAGE_NOACCESS);
    HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 65536, NULL);
    all |= (ULONG_PTR)MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    CHECK(!(all >> 47));
    return u != NULL;
}

int main(int argc, char **argv) {
    if (argc == 4 && !strcmp(argv[1], "child")) { printf("%s|%s", argv[2], argv[3]); return 17; }
    files(); registry(); threads(); sockets(); crypto(); text(); library(); faults();
    addresses(NULL);
    HANDLE t = CreateThread(NULL, 0, addresses, NULL, 0, NULL);
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0);
    char self[MAX_PATH];
    GetModuleFileNameA(NULL, self, sizeof self);
    child(self);
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
