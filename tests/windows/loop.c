#include <stdio.h>
#include <string.h>
#include <windows.h>
int main(void) {
    unsigned x = 1, i = 0, n = 30000000;
    __asm__ volatile("1: imull %2,%0; addl $3,%0; addl $1,%1; cmpl %3,%1; jne 1b" : "+&r"(x), "+&r"(i) : "r"(7), "r"(n) : "cc");
    if (i != n || x != 4264144385u)
        return 1;
    unsigned char body[] = {0x31, 0xc0, 0x83, 0xc0, 1, 0x3d, 0, 1, 0, 0, 0x75, 0xf6, 0xc3};
    int (*f)(void) = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!f)
        return 2;
    memcpy((void *)f, body, sizeof body);
    if (f() != 256)
        return 3;
    ((unsigned char *)f)[7] = 2;
    FlushInstructionCache(GetCurrentProcess(), (void *)f, sizeof body);
    if (f() != 512)
        return 4;
    puts("loop ok");
    return 0;
}
