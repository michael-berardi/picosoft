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
int main(void) {
    int rc = api_fault();
    if (rc) return rc;
    return 0;
}
