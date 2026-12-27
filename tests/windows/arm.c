/* Standalone ARM64 PE; intentionally shares a host page between sections. */
typedef unsigned long long U;
#define API __declspec(dllimport)
API int _setjmp(U *, void *) __attribute__((returns_twice));
API void longjmp(U *, int) __attribute__((noreturn));
API void ExitThread(unsigned);
API void ExitProcess(unsigned);
API U CreateThread(void *, U, unsigned (*)(void *), void *, unsigned, unsigned *);
API unsigned WaitForSingleObject(U, unsigned);
API unsigned GetExitCodeThread(U, unsigned *);
API void SetLastError(unsigned);
API unsigned GetLastError(void);
API int IsProcessorFeaturePresent(unsigned);
API void *RtlLookupFunctionEntry(U, U *, void *);
API U RtlVirtualUnwind(unsigned, U, U, void *, void *, U *, U *, void *);
API void *AddVectoredExceptionHandler(unsigned, int (*)(unsigned **));
API void RaiseException(unsigned, unsigned, unsigned, U *);
static int handler(unsigned **p) {
    if (**p == 0xe1234567) return -1;
    if (**p == 0xc0000096) { ((U *)p[1])[33] += 4; ((U *)p[1])[1] = 0x55aa; return -1; }
    if (**p != 0xc0000005) return 0;
    U *ctx = (U *)p[1];
    if (ctx[34] != 123 || ctx[35] != 123) return 0;
    ctx[34] = 321;
    ctx[33] += 4;
    p[1][1] |= 1u << 30; /* Z */
    return -1;
}
static volatile U reloc = (U)&ExitProcess;
static U env[24];
static volatile unsigned marker;
static unsigned worker(void *arg) {
    marker = 3;
    ExitThread(17);
    return 1;
}
static __attribute__((noinline)) int jumping(void) {
    int n = _setjmp(env, 0);
    if (!n)
        longjmp(env, 19);
    return n;
}
void entry(void) {
    unsigned code = 0, value;
    (void)reloc;
    U base = 0;
    if (!RtlLookupFunctionEntry((U)entry, &base, 0) || !base)
        ExitProcess(1);
    U ctx[0x390 / 8] = {0}, stack[8] = {0}, data, frame;
    void *func = RtlLookupFunctionEntry((U)jumping, &base, 0);
    ctx[32] = (U)stack;
    stack[0] = 0x1234;
    if (!func)
        ExitProcess(6);
    RtlVirtualUnwind(0, base, (U)jumping + 16, func, ctx, &data, &frame, 0);
    if (ctx[33] != 0x1234 || ctx[32] != (U)stack + 16)
        ExitProcess(7);
    AddVectoredExceptionHandler(1, handler);
    RaiseException(0xe1234567, 0, 0, 0);
    U result;
    __asm__ volatile("mov x9,#123; dup v0.2d,x9; cmp x9,#0; mov x10,#0; ldr x9,[x10]; "
                     "fmov x9,d0; csel %0,x9,xzr,eq" : "=r"(result) :: "x9","x10","v0","cc");
    if (result != 321) ExitProcess(8);
    SetLastError(42);
    __asm__ volatile("ldr %w0, [x18, #0x68]" : "=r"(value));
    if (value != 42 || GetLastError() != 42)
        ExitProcess(2);
    __asm__ volatile("adr x9,1f\n ldr %w0,[x9]\n b 2f\n 1: .word 0xb9406a40\n 2:" : "=r"(value)::"x9");
    if (value != 0xb9406a40)
        ExitProcess(3);
    if (jumping() != 19)
        ExitProcess(4);
    U thread = CreateThread(0, 0, worker, 0, 0, 0);
    if (!thread || WaitForSingleObject(thread, 3000) || !GetExitCodeThread(thread, &code) || code != 17 || marker != 3)
        ExitProcess(5);
    U el = 123, isar0 = 0;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el != 0) ExitProcess(9);
    __asm__ volatile("mrs %0, ID_AA64ISAR0_EL1" : "=r"(isar0));
    (void)isar0;
    register U priv __asm__("x0") = 0;
    __asm__ volatile("mrs x0, SCTLR_EL1" : "+r"(priv));
    if (priv != 0x55aa) ExitProcess(10);
    unsigned pf34 = *(volatile unsigned char *)0x7FFE0296;
    if (!!pf34 != !!IsProcessorFeaturePresent(34)) ExitProcess(11);
    U midr = 0;
    __asm__ volatile("mrs %0, MIDR_EL1" : "=r"(midr));
    if (!midr) ExitProcess(12);
    ExitProcess(0);
}
