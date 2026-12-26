/* An ARM64 Windows program without a C runtime of its own: callbacks, threads, variadic calls and thread data. */
typedef unsigned long DWORD;
typedef void *HANDLE;
#define IMP __declspec(dllimport)
IMP HANDLE GetStdHandle(DWORD);
IMP int WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
IMP void ExitProcess(unsigned);
IMP HANDLE CreateThread(void *, unsigned long long, DWORD (*)(void *), void *, DWORD, DWORD *);
IMP DWORD WaitForSingleObject(HANDLE, DWORD);
IMP int GetExitCodeThread(HANDLE, DWORD *);
IMP DWORD TlsAlloc(void);
IMP int TlsSetValue(DWORD, void *);
IMP void *TlsGetValue(DWORD);
IMP void SetLastError(DWORD);
IMP DWORD GetLastError(void);
IMP void qsort(void *, unsigned long long, unsigned long long, int (*)(const void *, const void *));
IMP int sprintf(char *, const char *, ...);
IMP double sqrt(double);
IMP int strcmp(const char *, const char *);
int _fltused;
static DWORD slot;
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static DWORD work(void *p) { TlsSetValue(slot, p); return (DWORD)(unsigned long long)TlsGetValue(slot) + 1; }
static void say(const char *s) { DWORD n = 0; while (s[n]) n++; WriteFile(GetStdHandle((DWORD)-11), s, n, &n, 0); }
void start(void) {
    int a[] = {5, 2, 9, 1}, bad = 0;
    char b[128];
    DWORD code = 0;
    qsort(a, 4, 4, cmp);
    bad |= (a[0] != 1 || a[3] != 9);
    sprintf(b, "%d %s %.3f %lld %c %d %d %d %.1f", 7, "x", sqrt(2.0), 1ll << 40, 'c', 1, 2, 3, 2.5);
    bad |= (strcmp(b, "7 x 1.414 1099511627776 c 1 2 3 2.5") != 0) << 1;
    slot = TlsAlloc();
    TlsSetValue(slot, (void *)3);
    HANDLE t = CreateThread(0, 0, work, (void *)41, 0, 0);
    WaitForSingleObject(t, 0xffffffff);
    GetExitCodeThread(t, &code);
    bad |= (code != 42 || TlsGetValue(slot) != (void *)3) << 2;
    SetLastError(77);
    bad |= (GetLastError() != 77) << 3;
    say(bad ? "checks failed\n" : "all checks passed\n");
    if (bad) { sprintf(b, "%d\n", bad); say(b); }
    ExitProcess((unsigned)bad);
}
