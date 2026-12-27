/* PE32 (i686) SEH regression test:
 * Exercises msvcrt!_except_handler3, _except_handler4_common, _local_unwind2,
 * RtlUnwind, nested handlers, __finally unwinding, and setjmp/longjmp. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <windows.h>

typedef struct {
    uint32_t enclosing;
    uint32_t filter;
    uint32_t handler;
} ScopeEntry;

typedef struct {
    int32_t gs_off;
    uint32_t gs_xor;
    int32_t eh_off;
    uint32_t eh_xor;
    ScopeEntry entries[2];
} ScopeTable4;

typedef int (__cdecl *Eh3Fn)(EXCEPTION_RECORD *, void *, CONTEXT *, void *);
typedef int (__cdecl *Eh4CommonFn)(uint32_t *, void *, EXCEPTION_RECORD *, void *, CONTEXT *, void *);
typedef void (__cdecl *LocalUnwind2Fn)(void *, int);

static Eh3Fn p_eh3;
static Eh4CommonFn p_eh4_common;
static LocalUnwind2Fn p_local_unwind2;
static uint32_t g_cookie = 0x5A3C91E7u;

static volatile int g_trace[16];
static volatile int g_trace_n;
static void log_step(int v) { if (g_trace_n < 16) g_trace[g_trace_n++] = v; }

/* ---- Test 1 & 2: _except_handler3 with inner __finally + outer __except ---- */
static volatile DWORD g_caught_code;
static volatile uint32_t g_outer_reg_addr, g_keep_ebp, g_keep_fs0;
static volatile int g_never;

static void __attribute__((noinline)) inner_finally(void) {
    log_step(20);
}

static int __attribute__((noinline)) inner_filter_skip(void) {
    log_step(10);
    return 0; /* EXCEPTION_CONTINUE_SEARCH */
}

static int __attribute__((noinline)) outer_filter_catch(void) {
    EXCEPTION_POINTERS *ep = *(EXCEPTION_POINTERS **)(g_outer_reg_addr - 4);
    if (ep && ep->ExceptionRecord) g_caught_code = ep->ExceptionRecord->ExceptionCode;
    log_step(30);
    return 1; /* EXCEPTION_EXECUTE_HANDLER */
}

static ScopeEntry g_inner_st[2];
static ScopeEntry g_outer_st[1];

static void __attribute__((noinline)) inner_raise_frame(void) {
    uint32_t reg[6]; /* reg[0]=saved_esp, reg[1]=ep, reg[2]=Next, reg[3]=Handler, reg[4]=ScopeTable, reg[5]=TryLevel */
    uint32_t fs0;
    __asm__ volatile("movl %%fs:0, %0" : "=r"(fs0));
    g_inner_st[0] = (ScopeEntry){0xFFFFFFFFu, 0u, (uint32_t)(uintptr_t)inner_finally};
    g_inner_st[1] = (ScopeEntry){0u, (uint32_t)(uintptr_t)inner_filter_skip, 0u};
    reg[0] = 0; reg[1] = 0;
    reg[2] = fs0;
    reg[3] = (uint32_t)(uintptr_t)p_eh3;
    reg[4] = (uint32_t)(uintptr_t)g_inner_st;
    reg[5] = 1; /* inside try level 1, enclosed by finally level 0 */
    uint32_t node = (uint32_t)(uintptr_t)&reg[2];
    __asm__ volatile("movl %0, %%fs:0" :: "r"(node));
    RaiseException(0xE0CAFE01u, 0, 0, NULL);
    /* unreachable */
    __asm__ volatile("movl %0, %%fs:0" :: "r"(fs0));
}

static int __attribute__((noinline, optimize("O0"))) test_eh3_nested(void) {
    uint32_t frame_buf[8];
    uint32_t fs0, saved_esp;
    volatile int caught = 0;
    __asm__ volatile("movl %%fs:0, %0; movl %%esp, %1" : "=r"(fs0), "=r"(saved_esp));

    /* Compute handler label address via GNU label-as-value */
    g_outer_st[0] = (ScopeEntry){0xFFFFFFFFu, (uint32_t)(uintptr_t)outer_filter_catch, (uint32_t)(uintptr_t)&&eh3_handler};

    /* Place registration so &reg[2] + 16 == current EBP? Note: outer_filter_catch does not touch locals,
     * and eh3_handler restores EBP = node + 16; so use an explicit asm wrapper that saves/restores EBP! */
    (void)frame_buf;
    uint32_t cur_ebp;
    __asm__ volatile("movl %%ebp, %0" : "=r"(cur_ebp));
    /* Build frame in a small stack-allocated buffer; save EBP before jumping */
    g_keep_ebp = cur_ebp; g_keep_fs0 = fs0;
    uint32_t *reg = (uint32_t *)__builtin_alloca(64);
    reg[0] = saved_esp;
    reg[1] = 0;
    reg[2] = fs0;
    reg[3] = (uint32_t)(uintptr_t)p_eh3;
    reg[4] = (uint32_t)(uintptr_t)g_outer_st;
    reg[5] = 0;
    g_outer_reg_addr = (uint32_t)(uintptr_t)&reg[2];
    __asm__ volatile("movl %0, %%fs:0" :: "r"(g_outer_reg_addr));
    if (g_never) goto eh3_handler;
    inner_raise_frame();
    return 1;

eh3_handler:
    __asm__ volatile("movl %0, %%ebp" :: "m"(g_keep_ebp));
    __asm__ volatile("movl %0, %%fs:0" :: "r"(g_keep_fs0));
    log_step(40);
    caught = 1;
    if (!caught || g_caught_code != 0xE0CAFE01u) return 2;
    if (g_trace_n != 4 || g_trace[0] != 10 || g_trace[1] != 30 || g_trace[2] != 20 || g_trace[3] != 40) return 3;
    return 0;
}

/* ---- Test 3: _except_handler4_common with XOR-encoded ScopeTable ---- */
static ScopeTable4 g_st4;
static volatile int g_eh4_filtered;
static volatile uint32_t g_eh4_node;

static int __cdecl eh4_thunk(EXCEPTION_RECORD *rec, void *frame, CONTEXT *ctx, void *disp) {
    return p_eh4_common(&g_cookie, NULL, rec, frame, ctx, disp);
}

static int __attribute__((noinline)) eh4_filter(void) {
    EXCEPTION_POINTERS *ep = *(EXCEPTION_POINTERS **)(g_eh4_node - 4);
    if (ep && ep->ExceptionRecord && ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        g_eh4_filtered = 1;
        return 1;
    }
    return 0;
}

static void __attribute__((noinline)) eh4_finally(void) {
    log_step(55);
}

static int __attribute__((noinline, optimize("O0"))) test_eh4(void) {
    uint32_t fs0, saved_esp, cur_ebp;
    __asm__ volatile("movl %%fs:0, %0; movl %%esp, %1; movl %%ebp, %2" : "=r"(fs0), "=r"(saved_esp), "=r"(cur_ebp));
    g_keep_ebp = cur_ebp; g_keep_fs0 = fs0;

    g_st4.gs_off = -2; g_st4.gs_xor = 0; g_st4.eh_off = -2; g_st4.eh_xor = 0;
    g_st4.entries[0] = (ScopeEntry){0xFFFFFFFEu, (uint32_t)(uintptr_t)eh4_filter, (uint32_t)(uintptr_t)&&eh4_handler};
    g_st4.entries[1] = (ScopeEntry){0u, 0u, (uint32_t)(uintptr_t)eh4_finally};

    uint32_t *reg = (uint32_t *)__builtin_alloca(64);
    reg[0] = saved_esp;
    reg[1] = 0;
    reg[2] = fs0;
    reg[3] = (uint32_t)(uintptr_t)eh4_thunk;
    reg[4] = ((uint32_t)(uintptr_t)&g_st4) ^ g_cookie;
    reg[5] = 1; /* inside inner finally (1), enclosed by outer except (0) */
    g_eh4_node = (uint32_t)(uintptr_t)&reg[2];
    __asm__ volatile("movl %0, %%fs:0" :: "r"(g_eh4_node));

    if (g_never) goto eh4_handler;
    /* Trigger hardware AV */
    *(volatile int *)0 = 42;
    return 10;

eh4_handler:
    __asm__ volatile("movl %0, %%ebp" :: "m"(g_keep_ebp));
    __asm__ volatile("movl %0, %%fs:0" :: "r"(g_keep_fs0));
    if (!g_eh4_filtered) return 11;
    if (g_trace_n != 5 || g_trace[4] != 55) return 12;
    return 0;
}

/* ---- Test 4: _local_unwind2 direct + setjmp/longjmp ---- */
static volatile int g_lu2_hit;
static void __attribute__((noinline)) lu2_finally(void) { g_lu2_hit++; }
static int test_local_unwind2(void) {
    ScopeEntry st[1] = {{0xFFFFFFFFu, 0u, (uint32_t)(uintptr_t)lu2_finally}};
    uint32_t reg[4] = {0xFFFFFFFFu, (uint32_t)(uintptr_t)p_eh3, (uint32_t)(uintptr_t)st, 0u};
    p_local_unwind2(reg, -1);
    return g_lu2_hit == 1 && reg[3] == 0xFFFFFFFFu ? 0 : 20;
}

static jmp_buf g_jb;
static void __attribute__((noinline)) do_lj(void) { longjmp(g_jb, 77); }
static int test_setjmp(void) {
    int v = setjmp(g_jb);
    if (!v) do_lj();
    return v == 77 ? 0 : 30;
}

int main(void) {
    HMODULE crt = LoadLibraryA("msvcrt.dll");
    if (!crt) return 100;
    p_eh3 = (Eh3Fn)(uintptr_t)GetProcAddress(crt, "_except_handler3");
    p_eh4_common = (Eh4CommonFn)(uintptr_t)GetProcAddress(crt, "_except_handler4_common");
    p_local_unwind2 = (LocalUnwind2Fn)(uintptr_t)GetProcAddress(crt, "_local_unwind2");
    if (!p_eh3 || !p_eh4_common || !p_local_unwind2) return 101;

    int r;
    if ((r = test_eh3_nested())) return r;
    if ((r = test_eh4())) return r;
    if ((r = test_local_unwind2())) return r;
    if ((r = test_setjmp())) return r;
    return 0;
}
