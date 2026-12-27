/* The C runtime's rounding to whole numbers, other math, error text and the walk over the heap. */
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <malloc.h>
#include <math.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

static int failed;
#define CHECK(e) do { if (!(e)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #e); failed++; } } while (0)
/* straight from the runtime's DLL, never the compiler's own version */
__declspec(dllimport) long lrintf(float);
__declspec(dllimport) long lrint(double);
__declspec(dllimport) long long llrintf(float);
__declspec(dllimport) long lroundf(float);
__declspec(dllimport) long long llroundf(float);

static void rounding(void) {
    static const struct { float v; long even, away; } k[] = {{0.5f, 0, 1}, {1.5f, 2, 2}, {2.5f, 2, 3}, {-0.5f, 0, -1}, {-1.5f, -2, -2}, {-2.5f, -2, -3},
        {0.49999997f, 0, 0}, {8388607.5f, 8388608, 8388608}, {16777216.f, 16777216, 16777216}, {-2147483648.f, LONG_MIN, LONG_MIN}, {2147483520.f, 2147483520, 2147483520}};
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) {
        volatile float v = k[i].v;
        CHECK(lrintf(v) == k[i].even && lrint(v) == k[i].even && llrintf(v) == k[i].even);
        CHECK(lroundf(v) == k[i].away && llroundf(v) == k[i].away);
    }
    volatile float big = 3e9f, bad = NAN;
    CHECK(lrintf(big) == LONG_MIN && lrintf(-big) == LONG_MIN && lrintf(bad) == LONG_MIN);
    CHECK(llrintf(big) == 3000000000ll && llroundf(-big) == -3000000000ll && llrintf(1e30f) == LLONG_MIN);
}
static void math(void) {
    volatile double x = 29, y = 3;
    int q = 0;
    CHECK(remquo(x, y, &q) == -1 && (q & 7) == (10 & 7));
    q = 0;
    CHECK(remquof(-7.f, 2.f, &q) == 1.f && q < 0 && (-q & 7) == 4);
    CHECK(_chgsign(x) == -29 && _copysign(x, -1.) == -29 && _nextafter(1., 2.) == 1 + DBL_EPSILON);
    CHECK(isnan(nan("")) && isnan(nanf("")) && ilogbf(1024.f) == 10 && scalblnf(1.5f, 4) == 24.f);
}
static void text(void) {
    mbstate_t st = {0};
    CHECK(mbrlen("a", 1, &st) == 1 && mbrlen("", 1, &st) == 0 && mbrlen("abc", 0, &st) == (size_t)-2);
    errno = ENOENT;
    perror("crt");
    fflush(stderr);
}
#ifdef HEAPWALK
/* How often the walk finds this block, and the size it gives. */
static int find(const void *p, size_t *size) {
    _HEAPINFO at = {0};
    int r, seen = 0;
    size_t blocks = 0;
    while ((r = _heapwalk(&at)) == _HEAPOK) {
        blocks++;
        if (at._useflag == _USEDENTRY && (void *)at._pentry == p) { seen++; *size = at._size; }
    }
    CHECK(r == _HEAPEND && blocks > 0);
    return seen;
}
static size_t used(void) {
    _HEAPINFO at = {0};
    size_t sum = 0;
    while (_heapwalk(&at) == _HEAPOK) if (at._useflag == _USEDENTRY) sum += at._size;
    return sum;
}
static unsigned __stdcall ends(void *how) { if (how) _endthreadex(7); return 7; }
/* A thread leaves nothing on the heap, whether it returns or ends itself. */
static void threads(int how) {
    size_t before = 0;
    for (int i = 0; i < 124; i++) {
        DWORD code = 0;
        if (i == 4) before = used();
        HANDLE h = (HANDLE)_beginthreadex(NULL, 0, ends, how ? &failed : NULL, 0, NULL);
        CHECK(h && WaitForSingleObject(h, 10000) == WAIT_OBJECT_0 && GetExitCodeThread(h, &code) && code == 7);
        CloseHandle(h);
    }
    CHECK(used() < before + 2000000); /* the last few may still be ending */
}
static void heap(void) {
    static const size_t k[] = {1, 24, 1000, 40000, 3 << 20};
    static void *many[2000];
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) {
        size_t size = 0;
        void *p = malloc(k[i]);
        CHECK(p && find(p, &size) == 1 && size >= k[i] && size == _msize(p));
        free(p);
        CHECK(find(p, &size) == 0);
    }
    used(); /* the first walk may set things up */
    size_t before = used();
    for (int i = 0; i < 2000; i++) many[i] = malloc(3000);
    size_t full = used();
    for (int i = 0; i < 2000; i++) free(many[i]);
    size_t after = used();
    CHECK(full >= before + 2000 * 3000);
    CHECK(after < before + 100000);
    _HEAPINFO bad = {._pentry = (int *)&failed};
    CHECK(_heapwalk(&bad) == _HEAPBADNODE);
}
#endif
int main(void) {
    char same[8] = "app";
    char *(*volatile copy)(char *, const char *, size_t) = strncpy;
    same[5] = 1;
    CHECK(copy(same, same, 7) == same && !strcmp(same,"app") && !same[5]);
    rounding();
    math();
    text();
#ifdef HEAPWALK
    heap();
    threads(0);
    threads(1);
#endif
    puts(failed ? "crt: failed" : "crt: ok");
    return failed != 0;
}
