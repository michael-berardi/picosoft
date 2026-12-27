/* VEX fields: cc = opcode, rep = map, sz = W, lock = pp, a32 = L,
 * imm = imm8 | vvvv << 8. Snapshot inputs before touching a destination. */
static void random_word(Cpu *c, const Op *o) {
    u64 x = 0;
    ps_random(&x, o->sz);
    setr(c, o->rm, o->sz, x);
    set_fl(c, F_CF);
}
static void bmi(Cpu *c, const Op *o) {
    u32 op = o->cc, p = o->lock, v = o->imm >> 8, d = o->reg, n = o->sz ? 8 : 4, bits = 8 * n;
    u64 x = rrm(c, o, n), y = getr(c, v, n), z = 0, m = maskof(n);
    u32 shift = y & (bits - 1);
    bool cf = false, flags = true;
    if (op == 0xf2 && !p)
        z = x & ~y;
    else if (op == 0xf3 && !p && d >= 1 && d <= 3) {
        z = d == 1 ? x & (x - 1) : d == 2 ? x ^ (x - 1) : x & -x;
        cf = d == 3 ? !!x : !x;
        d = v;
    } else if (op == 0xf5 && !p) {
        cf = (u8)y >= bits;
        z = cf ? x : x & ((1ull << shift) - 1);
    } else if (op == 0xf5 && p >= 2) {
        flags = false;
        for (u64 i = 1; x; i <<= 1, x &= x - 1) {
            u64 bit = x & -x;
            if (p == 2) {
                if (y & bit)
                    z |= i;
            } else if (y & i)
                z |= bit;
        }
    } else if (op == 0xf6 && p == 3) {
        u128 prod = (u128)x * getr(c, RDX, n);
        setr(c, v, n, (u64)prod);
        z = prod >> bits;
        flags = false;
    } else if (op == 0xf7 && !p) {
        u32 len = (y >> 8) & 255;
        z = (u8)y >= bits ? 0 : (x >> shift) & (len >= bits ? m : (1ull << len) - 1);
    } else if (op == 0xf7) {
        z = p == 1 ? x << shift : p == 2 ? (u64)(sext(x, n) >> shift) : x >> shift;
        flags = false;
    } else if (op == 0xf0 && p == 3) {
        shift = o->imm & (bits - 1);
        z = shift ? (x >> shift) | (x << (bits - shift)) : x;
        flags = false;
    } else
        fault(c, o, 0xc000001d);
    setr(c, d, n, z);
    if (flags)
        set_rco(c, z & m, cf, false, lg2(n));
}
/* Use host AES rounds. ARM AESE folds the key in before SubBytes, x86 after MixColumns. */
#if defined(__aarch64__)
#include <arm_neon.h>
__attribute__((target("+crypto"))) static Xmm aes_round(Xmm x, Xmm k, u32 op) {
    uint8x16_t a = vld1q_u8(x.b), b = vld1q_u8(k.b), zero = vdupq_n_u8(0);
    if (op == 0xdb)
        a = vaesimcq_u8(b);
    else {
        a = op >= 0xde ? vaesdq_u8(a, zero) : vaeseq_u8(a, zero);
        if (op == 0xdc)
            a = vaesmcq_u8(a);
        if (op == 0xde)
            a = vaesimcq_u8(a);
        a = veorq_u8(a, b);
    }
    vst1q_u8(x.b, a);
    return x;
}
#else
#include <wmmintrin.h>
__attribute__((target("aes"))) static Xmm aes_round(Xmm x, Xmm k, u32 op) {
    __m128i a, b;
    memcpy(&a, &x, 16);
    memcpy(&b, &k, 16);
    a = op == 0xdb   ? _mm_aesimc_si128(b)
        : op == 0xdc ? _mm_aesenc_si128(a, b)
        : op == 0xdd ? _mm_aesenclast_si128(a, b)
        : op == 0xde ? _mm_aesdec_si128(a, b)
                     : _mm_aesdeclast_si128(a, b);
    memcpy(&x, &a, 16);
    return x;
}
#endif
static void crypto_op(Cpu *c, const Op *o) {
    if (o->cc != 0x44 && !host_aes())
        fault(c, o, 0xc000001d);
    Xmm tmp, x = c->x[o->imm >> 8], k = *sse_src(c, o, &tmp, 16);
    u8 imm = o->imm;
    if (o->cc == 0x44) {
        u128 z = 0, a = x.q[imm & 1];
        u64 b = k.q[(imm >> 4) & 1];
        for (int i = 0; i < 64; i++)
            if ((b >> i) & 1)
                z ^= a << i;
        memcpy(&x, &z, 16);
    } else if (o->rep == 3) {
        for (int i = 0; i < 2; i++) {
            Xmm t;
            for (int j = 0; j < 4; j++)
                t.d[j] = k.d[i * 2 + 1];
            u32 w = aes_round(t, (Xmm){0}, 0xdd).d[0];
            x.d[2 * i] = w;
            x.d[2 * i + 1] = ((w >> 8) | (w << 24)) ^ imm;
        }
    } else
        x = aes_round(x, k, o->cc);
    c->x[o->reg] = x;
    if (o->lock)
        c->y[o->reg] = (Xmm){0};
}
static u16 half_bits(u32 v, u32 rc) {
    u32 sign = (v >> 16) & 0x8000, exp = (v >> 23) & 255, f = v & 0x7fffff;
    if (exp == 255)
        return sign | 0x7c00 | (f ? 0x200 | (f >> 13) : 0);
    bool up = rc == (sign ? 1 : 2);
    if (exp > 142)
        return sign | ((up || !rc) ? 0x7c00 : 0x7bff);
    if (exp < 102)
        return sign | (up && (exp || f));
    u32 shift = exp < 113 ? 126 - exp : 13;
    u32 value = exp < 113 ? f | 0x800000 : ((exp - 112) << 23) | f;
    u32 frac = value & ((1u << shift) - 1), half = 1u << (shift - 1), r = value >> shift;
    return sign | (r + (rc ? (up && frac) : frac > half || (frac == half && (r & 1))));
}
static u32 single_bits(u16 v) {
    u32 sign = (u32)(v & 0x8000) << 16, f = v & 1023;
    int e = (v >> 10) & 31;
    if (e == 31)
        return sign | 0x7f800000 | (f ? 0x400000 | (f << 13) : 0);
    if (!e) {
        if (!f)
            return sign;
        e = 1;
        while (!(f & 1024)) {
            e--;
            f <<= 1;
        }
        f &= 1023;
    }
    return sign | ((e + 112) << 23) | (f << 13);
}
static void vector_op(Cpu *c, const Op *o) {
    u32 op = o->cc, p = o->lock, map = o->rep, v = o->imm >> 8, d = o->reg, r = o->rm, lanes = 1 + o->a32, bytes = lanes * 16;
    u8 imm = o->imm;
    Xmm a[2] = {c->x[v], c->y[v]}, b[2] = {{0}}, out[2] = {{0}}, old[2] = {c->x[d], c->y[d]};
    u64 addr = ea(c, o);
    bool scalar = p >= 2 && map == 1 && (op == 0x10 || op == 0x11 || (op >= 0x51 && op <= 0x5f && op != 0x5b));
    u32 size = scalar ? (p == 2 ? 4 : 8) : bytes;
    c->cur = o;
    if (map == 1 && op == 0x77) {
        memset(c->y, 0, sizeof c->y);
        if (o->a32)
            memset(c->x, 0, sizeof c->x);
        return;
    }
    if (map == 1 && op == 0x6e && p == 1) {
        out[0].q[0] = rrm(c, o, o->sz ? 8 : 4);
        goto done;
    }
    if (map == 1 && op == 0x7e && p == 1) {
        wrm(c, o, o->sz ? 8 : 4, old[0].q[0]);
        return;
    }
    if (map == 3 && (op == 0x14 || op == 0x15 || op == 0x16 || op == 0x17)) {
        Op t = *o;
        t.cc = op == 0x14 ? 1 : op == 0x15 ? 2 : op == 0x16 && o->sz ? 8 : 4;
        f_pextr(c, &t);
        return;
    }
    if (map == 3 && (op == 0x20 || op == 0x22)) {
        u32 n = op == 0x20 ? 1 : o->sz ? 8 : 4;
        u64 x = o->mem ? rdmem(c, o, addr, n) : c->r[r];
        out[0] = a[0];
        memcpy(out[0].b + (imm & (16 / n - 1)) * n, &x, n);
        goto done;
    }
    if (map == 1 && (op == 0x11 || op == 0x29 || op == 0x7f || op == 0x2b || op == 0xe7 || op == 0xd6)) {
        if (op == 0xd6)
            size = 8;
        if (o->mem) {
            if (c->multi)
                FENCE_ST();
            memcpy((void *)addr, old, size);
            return;
        }
        d = r;
        if (scalar)
            out[0] = a[0];
        memcpy(out, old, size);
        goto done;
    }
    if (map == 3 && (op == 0x19 || op == 0x39 || op == 0x1d)) {
        if (op == 0x1d) {
            size = 8 * lanes;
            for (u32 i = 0; i < 4 * lanes; i++)
                out[0].w[i] = half_bits(old[i / 4].d[i % 4], (imm & 4 ? RC(c) : imm) & 3);
        } else {
            size = 16;
            out[0] = old[imm & 1];
        }
        if (o->mem) {
            if (c->multi)
                FENCE_ST();
            memcpy((void *)addr, out, size);
            return;
        }
        d = r;
        goto done;
    }
    bool fma3 = map == 2 && op >= 0x96 && op <= 0xbf && (op & 15) >= 6 && p == 1;
    if (fma3 && (op & 1) && (op & 15) >= 9)
        size = o->sz ? 8 : 4;
    if (map == 1 && op == 0x7e && p == 2)
        size = 8;
    if (map == 1 && op == 0x5a && p < 2)
        fault(c, o, 0xc000001d);
    if (map == 3 && (op == 10 || op == 11))
        size = op == 10 ? 4 : 8;
    if (map == 2 && op == 0x13)
        size = 8 * lanes;
    if (map == 3 && (op == 0x18 || op == 0x38))
        size = 16;
    u32 broadcast = map == 2 ? (op == 0x18 || op == 0x58   ? 4
                                : op == 0x19 || op == 0x59 ? 8
                                : op == 0x1a || op == 0x5a ? 16
                                : op == 0x78               ? 1
                                : op == 0x79               ? 2
                                                           : 0)
                             : 0;
    if (broadcast)
        size = broadcast;
    if (o->mem) {
        memcpy(b, (void *)addr, size);
        if (c->multi)
            FENCE_LD();
    } else {
        b[0] = c->x[r];
        b[1] = c->y[r];
    }
    if (broadcast) {
        for (u32 i = 0; i < bytes; i += size)
            memcpy((u8 *)out + i, b, size);
        goto done;
    }
    if (map == 2 && op == 0x13) {
        for (u32 i = 0; i < 4 * lanes; i++)
            out[i / 4].d[i % 4] = single_bits(b[0].w[i]);
        goto done;
    }
    if (map == 1 && (op == 0x10 || op == 0x28 || op == 0x6f || op == 0x7e)) {
        if (scalar && !o->mem)
            out[0] = a[0];
        memcpy(out, b, size);
        goto done;
    }
    if (map == 1 && (op == 0x50 || op == 0xd7)) {
        u32 e = op == 0xd7 ? 1 : p == 1 ? 8 : 4, mask = 0;
        for (u32 i = 0; i < bytes / e; i++)
            mask |= (u32)(((u8 *)b)[i * e + e - 1] >> 7) << i;
        c->r[d] = mask;
        return;
    }
    if (map == 3 && (op == 0x18 || op == 0x38)) {
        out[0] = a[0];
        out[1] = a[1];
        out[imm & 1] = b[0];
        goto done;
    }
    if (map == 3 && (op == 0x06 || op == 0x46)) {
        Xmm z[4] = {a[0], a[1], b[0], b[1]};
        for (int i = 0; i < 2; i++, imm >>= 4)
            if (!(imm & 8))
                out[i] = z[imm & 3];
        goto done;
    }
    if (map == 3 && (op == 0 || op == 1) && o->sz) {
        for (int i = 0; i < 4; i++, imm >>= 2)
            out[i / 2].q[i % 2] = b[(imm >> 1) & 1].q[imm & 1];
        goto done;
    }
    if (map == 2 && (op == 0x16 || op == 0x36)) {
        for (int i = 0; i < 8; i++) {
            int j = a[i / 4].d[i % 4] & 7;
            out[i / 4].d[i % 4] = b[j / 4].d[j % 4];
        }
        goto done;
    }
    if (fma3) {
        u32 form = op >> 4, kind = op & 15;
        for (u32 i = 0; i < lanes; i++) {
            Xmm l = form == 0xb ? a[i] : old[i], m = form == 0xa ? a[i] : b[i],
                n = form == 9     ? a[i]
                    : form == 0xa ? b[i]
                                  : old[i];
            out[i] = old[i];
            for (u32 j = 0; j < ((kind & 1) && kind >= 9 ? 1 : o->sz ? 2 : 4); j++) {
                bool neg = kind >= 12, sub = kind < 8 ? ((j ^ kind) & 1) == 0 : (kind & 2) != 0;
                if (o->sz)
                    out[i].f[j] = fma(neg ? -l.f[j] : l.f[j], m.f[j], sub ? -n.f[j] : n.f[j]);
                else
                    out[i].s[j] = fmaf(neg ? -l.s[j] : l.s[j], m.s[j], sub ? -n.s[j] : n.s[j]);
            }
        }
        goto done;
    }
    SseFn f = NULL;
    if (map == 1) {
        if (op >= 0x51 && op <= 0x5f)
            f = sse5x[op & 15][p];
        else if (op == 0x70)
            f = p == 1 ? s_pshufd : p == 2 ? s_pshufhw : s_pshuflw;
        else if (op == 0xc6)
            f = p ? s_shufpd : s_shufps;
        else if (op == 0x14 || op == 0x15)
            f = op == 0x14 ? (p ? s_punpcklqdq : s_punpckldq) : (p ? s_punpckhqdq : s_punpckhdq);
        else if (op >= 0x71 && op <= 0x73) {
            static const SseFn shift[3][8] = {{0, 0, s_psrlw, 0, s_psraw, 0, s_psllw, 0},
                                              {0, 0, s_psrld, 0, s_psrad, 0, s_pslld, 0},
                                              {0, 0, s_psrlq, s_psrldq, 0, 0, s_psllq, s_pslldq}};
            f = shift[op - 0x71][d & 7];
            d = v;
            for (u32 i = 0; i < lanes; i++) {
                a[i] = b[i];
                b[i] = (Xmm){.q = {imm, 0}};
            }
        } else if (p == 1)
            f = sse66[op];
    } else if (map == 2 && op < 0x42 && p == 1 && op != 0x10 && op != 0x14 && op != 0x15 && op != 0x17 &&
               (op < 0x20 || op > 0x35 || op >= 0x28 && op < 0x30)) {
        f = sse38[op];
        imm = op;
    } else if (map == 3 && op >= 8 && op <= 15) {
        static const SseFn tab[] = {s_roundps, s_roundpd, s_roundss, s_roundsd, s_blendps, s_blendpd, s_pblendw, s_palignr};
        f = tab[op - 8];
    }
    if (!f)
        fault(c, o, 0xc000001d);
    for (u32 i = 0; i < lanes; i++) {
        out[i] = a[i];
        f(out + i, b + i, imm, c);
        if (op == 0xc6 && p)
            imm >>= 2;
        if (map == 3 && op == 12)
            imm >>= 4;
        if (map == 3 && op == 13)
            imm >>= 2;
    }
done:
    c->x[d] = out[0];
    c->y[d] = out[1];
}
static bool decode_vex(Dec *d, Op *o, u8 prefix) {
    u8 a = *d->p++, b = prefix == 0xc5 ? a : *d->p++, map = prefix == 0xc5 ? 1 : a & 31, op = *d->p++;
    if (d->rex || d->lock || d->osz || d->f2 || d->f3 || map < 1 || map > 3) {
        bad_op(o);
        return true;
    }
    d->rex = 0x40 | ((~a >> 5) & 4) | (prefix == 0xc4 ? ((~a >> 5) & 3) | ((b >> 4) & 8) : 0);
    if (map != 1 || op != 0x77)
        modrm(d, o);
    o->sz = !!(d->rex & 8);
    o->cc = op;
    o->rep = map;
    o->a32 = (b >> 2) & 1;
    o->lock = b & 3;
    o->imm = (~b >> 3 & 15) << 8;
    if (map == 3 || (map == 1 && ((op >= 0x70 && op <= 0x73) || op == 0xc6)))
        o->imm |= *d->p++;
    if ((map == 2 && op >= 0xf2 && op <= 0xf7) || (map == 3 && op == 0xf0))
        fn(o, bmi);
    else if (o->lock == 1 && !o->a32 && ((map == 2 && op >= 0xdb && op <= 0xdf) || (map == 3 && (op == 0xdf || op == 0x44))))
        fn(o, crypto_op);
    else
        fn(o, vector_op);
    return false;
}
