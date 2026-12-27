#define __USE_MINGW_ANSI_STDIO 0
#include <stdio.h>
#include <windows.h>
#include <stdlib.h>

static volatile LONG hit;
static LONG WINAPI recover(EXCEPTION_POINTERS *p) {
    if (p->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    hit++;
    p->ContextRecord->Rax = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static int api_fault(void) {
    void *h = AddVectoredExceptionHandler(1, recover);
    if (!h || getenv((char *)(ULONG_PTR)1) || hit != 1) return 1;
    RemoveVectoredExceptionHandler(h);
    /* The abandoned getenv call must not leave the environment locked. */
    return SetEnvironmentVariableA("PS_TEST", "ok") && getenv("PS_TEST") ? 0 : 2;
}
static int epilogue(void) {
    /* push r12; push rbx; sub rsp,32 ... add rsp,32; pop rbx; pop r12; ret */
    struct { BYTE code[16], unwind[16]; } body = {
        {0x41,0x54,0x53,0x48,0x83,0xec,32,0x90,0x48,0x83,0xc4,32,0x5b,0x41,0x5c,0xc3},
        {9,7,3,0,7,0x32,3,0x30,2,0xc0,0,0,1}
    };
    RUNTIME_FUNCTION fn = {0,16,16};
    DWORD64 stack[20] = {0,0,0,0,11,22,33};
    DWORD64 base = (DWORD64)&body, frame;
    PVOID data;
    for (int i = 0; i < 4; i++) {
        int pc[] = {8,12,13,15};
        CONTEXT ctx = {0};
        ctx.Rsp = (DWORD64)&stack[i ? i+3 : 0];
        if (RtlVirtualUnwind(1,base,base+pc[i],&fn,&ctx,&data,&frame,NULL)) return 3;
        if (ctx.Rip != 33 || ctx.Rsp != (DWORD64)&stack[7] || ctx.Rbx != (i < 2 ? 11 : 0) || ctx.R12 != (i < 3 ? 22 : 0)) return 4;
    }
    return 0;
}

static BYTE *expected;
static LONG WINAPI fetch_fault(EXCEPTION_POINTERS *p) {
    EXCEPTION_RECORD *r = p->ExceptionRecord;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->ExceptionInformation[0] != 8 ||
        r->ExceptionInformation[1] != (ULONG_PTR)expected) return EXCEPTION_CONTINUE_SEARCH;
    p->ContextRecord->Rip = *(DWORD64 *)p->ContextRecord->Rsp;
    p->ContextRecord->Rsp += 8;
    p->ContextRecord->Rax = 17;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static int fetch(void) {
    static BYTE data[] = {0x31,0xc0,0xc3};
    void *h = AddVectoredExceptionHandler(1, fetch_fault);
    expected = data;
    if (((int (*)(void))data)() != 17) return 5;
    BYTE *p = VirtualAlloc(NULL,65536,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
    if (!p) return 6;
    expected = p+16384;
    memcpy(expected-2, "\xb8\x2a\0\0\0\xc3", 6);
    if (!VirtualFree(expected,16384,MEM_DECOMMIT)) return 7;
    if (((int (*)(void))(expected-2))() != 17) return 8;
    if (VirtualAlloc(expected,16384,MEM_COMMIT,PAGE_EXECUTE_READWRITE) != expected) return 9;
    memcpy(expected,"\0\0\0\xc3",4);
    if (((int (*)(void))(expected-2))() != 42) return 10;
    RemoveVectoredExceptionHandler(h);
    VirtualFree(p,0,MEM_RELEASE);
    return 0;
}

static int strings(void) {
    /* A zero ECX must suppress the access even when RCX is nonzero. */
    ULONG_PTR count = 1ull<<32, src = 1, dst = 2;
    __asm__ volatile("addr32 rep movsb" : "+c"(count), "+S"(src), "+D"(dst) :: "memory");
    if ((DWORD)count || (DWORD)src != 1 || (DWORD)dst != 2) return 11;
    DWORD64 outer, inner, copied;
    __asm__ volatile("enter $16,$0; movq $37,-8(%%rbp); enter $8,$34; "
                     "movq -8(%%rbp),%0; movq -16(%%rbp),%1; mov %%rbp,%2; leave; leave"
                     : "=r"(copied), "=r"(outer), "=r"(inner) :: "memory");
    return copied == 37 && outer == inner ? 0 : 12;
}

static int floating(void) {
    unsigned old, mx = 0x9fc0, a = 1, b = 0x00800000, half = 0x3f000000;
    __asm__ volatile("stmxcsr %0; ldmxcsr %3; movd %1,%%xmm1; addss %%xmm1,%%xmm1; movd %%xmm1,%1; "
                     "movd %2,%%xmm2; mulss %4,%%xmm2; movd %%xmm2,%2; ldmxcsr %0"
                     : "=&m"(old), "+r"(a), "+r"(b) : "m"(mx), "m"(half) : "xmm1","xmm2");
    if (a || b) return 13;
    unsigned short cw = 0x37f, saved;
    long long x = 1LL<<60, one = 1, result;
    __asm__ volatile("fnstcw %0; fldcw %2; fildq %3; fildq %4; faddp; fildq %3; fsubrp; fistpq %1; fldcw %0"
                     : "=&m"(saved), "=m"(result) : "m"(cw),"m"(x),"m"(one) : "st");
    if (result != 1) return 14;
    BYTE bcd[10]={0x23,0x01,0,0,0,0,0,0,0x99,0x80}, out[10], image[108];
    __asm__ volatile("fbld %2; fnsave %1; frstor %1; fbstp %0" : "=m"(out),"=m"(image) : "m"(bcd) : "st");
    return memcmp(out,bcd,sizeof bcd) ? 15 : 0;
}

static int heaps(void) {
    HANDLE a = HeapCreate(HEAP_NO_SERIALIZE | HEAP_GENERATE_EXCEPTIONS, 0x1000, 0x8000), b = HeapCreate(0, 0, 0);
    if (!a || !b || a == b) return 16;
    BYTE *v = HeapAlloc(a, HEAP_ZERO_MEMORY, 5);
    if (!v || v[4] || HeapFree(b,0,v) || HeapValidate(b,0,v) || HeapSize(b,0,v) != (SIZE_T)-1) return 17;
    v[4] = 77;
    v = HeapReAlloc(a,HEAP_ZERO_MEMORY,v,42);
    if (!v || v[4] != 77 || v[5] || v[41] || HeapSize(a,0,v) < 42) return 18;
    if (!HeapDestroy(a) || HeapDestroy(a) || HeapAlloc(a,0,1) || HeapDestroy(GetProcessHeap())) return 19;
    v = HeapAlloc(b,0,32);
    return v && HeapFree(b,0,v) && !HeapFree(b,0,v) && HeapDestroy(b) ? 0 : 20;
}

static volatile int locale_ok;
static BOOL CALLBACK check_locale(LPWSTR s) {
    for (int i=0; i<96; i++) {
        WCHAR value[64];
        GetEnvironmentVariableW(L"PS_TEST_LONG_ENVIRONMENT_KEY",value,64);
    }
    locale_ok = !wcscmp(s,L"00000409");
    return TRUE;
}
static int texts(void) {
    return EnumSystemLocalesW(check_locale,LCID_INSTALLED) && locale_ok ? 0 : 21;
}

static int regions(void) {
    BYTE *p = VirtualAlloc(NULL,65536,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    MEMORY_BASIC_INFORMATION mi;
    DWORD old;
    if (!p || !VirtualProtect(p+4095,2,PAGE_READONLY,&old) || old != PAGE_READWRITE) return 22;
    if (!VirtualQuery(p,&mi,sizeof mi) || mi.RegionSize != 8192 || mi.Protect != PAGE_READONLY || mi.AllocationProtect != PAGE_READWRITE) return 23;
    if (!VirtualQuery(p+8192,&mi,sizeof mi) || mi.Protect != PAGE_READWRITE) return 24;
    p[8192]=71; p[12288]=90;
    if (!VirtualFree(p+8200,1,MEM_DECOMMIT) || VirtualProtect(p+4096,8192,PAGE_READWRITE,&old)) return 25;
    if (!VirtualAlloc(p+8192,4096,MEM_COMMIT,PAGE_READWRITE) || p[8192] || p[12288]!=90) return 26;
    return VirtualFree(p,0,MEM_RELEASE) ? 0 : 27;
}

static DWORD WINAPI notify(void *id) {
    Sleep(10);
    return !PostThreadMessageW((DWORD)(ULONG_PTR)id,WM_APP,0,0);
}
static DWORD WINAPI abandon(void *m) { return WaitForSingleObject(m,1000); }
static int waits(void) {
    HANDLE event = CreateEventW(NULL,FALSE,TRUE,NULL);
    if (MsgWaitForMultipleObjects(1,&event,TRUE,0,QS_POSTMESSAGE) != WAIT_TIMEOUT) return 28;
    HANDLE t = CreateThread(NULL,0,notify,(void *)(ULONG_PTR)GetCurrentThreadId(),0,NULL);
    if (MsgWaitForMultipleObjectsEx(1,&event,2000,QS_POSTMESSAGE,MWMO_WAITALL) != WAIT_OBJECT_0) return 29;
    MSG msg;
    if (!PeekMessageW(&msg,NULL,0,0,PM_REMOVE) || msg.message!=WM_APP || WaitForSingleObject(event,0)!=WAIT_TIMEOUT) return 30;
    if (WaitForSingleObject(t,1000)) return 31;
    CloseHandle(t);
    HANDLE m = CreateMutexW(NULL,FALSE,NULL);
    t = CreateThread(NULL,0,abandon,m,0,NULL);
    if (WaitForSingleObject(t,1000) || WaitForSingleObject(m,1000)!=WAIT_ABANDONED || !ReleaseMutex(m)) return 32;
    CloseHandle(m); CloseHandle(t); CloseHandle(event);
    return 0;
}

static int scan_suffix(void) {
    char suffix[181];
    for (int i=0; i<180; i++) suffix[i]='a'+i%20;
    suffix[180] = 0;
    FILE *f = fopen("suffix.txt","wb+");
    if (!f) return 33;
    fprintf(f,"-1.25e+2%s",suffix);
    rewind(f);
    double x;
    char actual[181]={0};
    int ok = fscanf(f,"%lf",&x)==1 && x == -125 && fread(actual,1,180,f)==180 && !strcmp(actual,suffix);
    fclose(f); remove("suffix.txt");
    if (!ok) return 34;
    char tail[8];
    return sscanf("0x1.8p+2kg","%la%2s",&x,tail)==2 && x==6 && !strcmp(tail,"kg") ? 0 : 35;
}

int main(void) {
    int rc = api_fault();
    if (rc) return rc;
    rc = epilogue();
    if (rc) return rc;
    rc = fetch();
    if (rc) return rc;
    rc = strings();
    if (rc) return rc;
    rc = floating();
    if (rc) return rc;
    rc = heaps();
    if (rc) return rc;
    rc = texts();
    if (rc) return rc;
    rc = regions();
    if (rc) return rc;
    rc = waits();
    if (rc) return rc;
    rc = scan_suffix();
    if (rc) return rc;
    return 0;
}
