#include <cpuid.h>
#include <stdint.h>
#include <string.h>
#include <windows.h>
/* Explicit instruction inputs: don't let the optimizer fold the vectors. */
int main(void) {
    unsigned a, b, c, d;
    __cpuid(1, a, b, c, d);
    if (!(c & bit_AES) || !(c & bit_RDRND) || !(c & bit_PCLMUL) || (c & bit_AVX))
        return 1;
    __cpuid_count(7, 0, a, b, c, d);
    if (!(b & bit_BMI) || !(b & bit_BMI2) || (b & bit_AVX2))
        return 2;
    if (!IsProcessorFeaturePresent(28) || IsProcessorFeaturePresent(39) || IsProcessorFeaturePresent(40))
        return 3;
    unsigned long long x = 0x35, y = 0x55, z;
    __asm__ volatile("pext %2,%1,%0" : "=r"(z) : "r"(x), "r"(y));
    if (z != 7)
        return 4;
    __asm__ volatile("pdep %2,%1,%0" : "=r"(z) : "r"(x), "r"(y));
    if (z != 17)
        return 5;
    __asm__ volatile("andn %2,%1,%0" : "=r"(z) : "r"(x), "r"(y));
    if (z != 0x40)
        return 6;
    unsigned char ok;
    __asm__ volatile("rdrand %0; setc %1" : "=r"(z), "=qm"(ok)::"cc");
    if (!ok)
        return 7;
    unsigned char enc[16], dec[16];
    __asm__ volatile(
        "pxor %%xmm0,%%xmm0; pxor %%xmm1,%%xmm1; aesenc %%xmm0,%%xmm1; movdqu %%xmm1,%0; aesdec %%xmm0,%%xmm1; movdqu %%xmm1,%1"
        : "=m"(enc), "=m"(dec)::"xmm0", "xmm1");
    for (int i = 0; i < 16; i++)
        if (enc[i] != 0x63 || dec[i])
            return 8;
    x = 11;
    y = 13;
    __asm__ volatile("movq %1,%%xmm0; movq %2,%%xmm1; pclmulqdq $0,%%xmm1,%%xmm0; movq %%xmm0,%0"
                     : "=r"(z)
                     : "r"(x), "r"(y)
                     : "xmm0", "xmm1");
    if (z != 127)
        return 9;
    float f[8] = {1, 2, 3, 4, 5, 6, 7, 8}, g[8];
    uint16_t h[8];
    unsigned v[8] = {0, 1, 2, 3, 4, 5, 6, 7}, w[8];
    __asm__ volatile("vmovups %2,%%ymm2; vaddps %%ymm2,%%ymm2,%%ymm3; vfmadd231ps %%ymm2,%%ymm2,%%ymm3; vcvtps2ph $0,%%ymm3,%1; "
                     "vcvtph2ps %1,%%ymm4; vmovups %%ymm4,%0; vzeroupper"
                     : "=m"(g), "=m"(h)
                     : "m"(f)
                     : "xmm2", "xmm3", "xmm4");
    for (int i = 0; i < 8; i++)
        if (g[i] != f[i] * (f[i] + 2))
            return 10;
    if (h[0] != 0x4200 || h[7] != 0x5500)
        return 11;
    __asm__ volatile("vmovdqu %1,%%ymm9; vpaddd %%ymm9,%%ymm9,%%ymm10; vpslld $3,%%ymm10,%%ymm11; vmovdqu %%ymm11,%0; vzeroupper"
                     : "=m"(w)
                     : "m"(v)
                     : "xmm9", "xmm10", "xmm11");
    for (int i = 0; i < 8; i++)
        if (w[i] != 16 * i)
            return 12;
    return 0;
}
