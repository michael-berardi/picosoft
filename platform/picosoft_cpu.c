/* PicoSoft guest CPU: x86-64 decoder and threaded interpreter, PE loader, exception
 * unwinding, and direct execution of ARM64 images on ARM64 hosts.
 *
 * PE32 uses biased addresses. Decoded blocks are shared. Guest x86 code is read as data;
 * only the optional translator emits host instructions into a dedicated code cache. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include "picosoft_platform.h"
#if defined(__linux__) && defined(__aarch64__)
#include <sys/auxv.h>
#include <asm/hwcap.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <fenv.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#if defined(__aarch64__)
#include <sys/ucontext.h>
#endif
#ifdef __APPLE__
#include <libkern/OSCacheControl.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/sysctl.h>
#endif

typedef __int128 i128;
typedef unsigned __int128 u128;

_Thread_local Cpu *ps_cpu;
u64 ps_bias;
static inline u64 guest(u64 a) { return PS_UNLIKELY(ps_bias) ? (u32)a : a; }
static inline u64 host(u64 a) { return ps_bias + guest(a); }
#define WORD (PS_UNLIKELY(ps_bias) ? 4 : 8)
static atomic_uint g_gen = 1;
static u64 g_thunk_n;
static const ApiDef *g_api, *g_api_end;

typedef void (*LoopFn)(Cpu *, const atomic_uint *, u32);
typedef struct Block {
    u64 rip; struct Block *next; struct Op *ops;
#if defined(__aarch64__)
    struct Op *last;
    _Atomic(LoopFn) loop;
    atomic_uint hits;
#endif
} Block;
typedef struct Op {
    const void *h;
    /* Direct branches (including fused register comparisons) never use an EA.
     * Cached links are signed byte distances within this pool, zero if cold. */
    union { i64 disp; u64 tgt; };
    u64 imm, rip;
    union { u64 nxt; void *fn; };
    i32 l0, l1;
    u16 id;
    u8 reg, rm, base, idx, scale, seg, sz, cc, rep, mem, lock, a32;
} Op;
typedef void (*OpFn)(Cpu *, const Op *);
typedef void (*SseFn)(Xmm *, const Xmm *, u32, Cpu *);

#if defined(__aarch64__)
#define FENCE_LD() __asm__ volatile("dmb ishld" ::: "memory")
#define FENCE_ST() __asm__ volatile("dmb ish" ::: "memory")
#else
#define FENCE_LD() __asm__ volatile("" ::: "memory")
#define FENCE_ST() __asm__ volatile("" ::: "memory")
#endif

/* ---- flags ---- */
enum { K_FL, K_ADD, K_SUB, K_LOGIC, K_INC, K_DEC, K_RCO };
enum { F_CF = 1, F_PF = 4, F_AF = 16, F_ZF = 64, F_SF = 128, F_DF = 1024, F_OF = 2048 };
#define KIND(k, lg) ((u32)(k) | (u32)(lg) << 4)

static inline u32 top_bit(const Cpu *c) { return (8u << (c->cck >> 4)) - 1; }
static inline bool get_cf(const Cpu *c) {
    switch (c->cck & 15) {
    case K_FL: return c->fl & F_CF;
    case K_ADD: return c->ccr < c->cca;
    case K_SUB: return c->cca < c->ccb;
    case K_LOGIC: return false;
    case K_RCO: return c->cca;
    default: return c->ccb;
    }
}
static inline bool get_of(const Cpu *c) {
    switch (c->cck & 15) {
    case K_FL: return c->fl & F_OF;
    case K_ADD: return ((c->cca ^ c->ccr) & (c->ccb ^ c->ccr)) >> top_bit(c) & 1;
    case K_SUB: return ((c->cca ^ c->ccb) & (c->cca ^ c->ccr)) >> top_bit(c) & 1;
    case K_LOGIC: return false;
    case K_INC: return c->ccr == 1ull << top_bit(c);
    case K_DEC: return c->ccr == (1ull << top_bit(c)) - 1;
    default: return c->ccb;
    }
}
static inline bool get_zf(const Cpu *c) { return (c->cck & 15) ? c->ccr == 0 : (c->fl & F_ZF) != 0; }
static inline bool get_sf(const Cpu *c) { return (c->cck & 15) ? c->ccr >> top_bit(c) & 1 : (c->fl & F_SF) != 0; }
static inline bool get_pf(const Cpu *c) { return (c->cck & 15) ? !__builtin_parity((u32)c->ccr & 255) : (c->fl & F_PF) != 0; }
u32 ps_flags(Cpu *c) {
    if (c->cck & 15) {
        u32 k = c->cck & 15, f = c->fl & F_DF;
        f |= get_cf(c) ? F_CF : 0;
        f |= get_pf(c) ? F_PF : 0;
        if (k == K_ADD || k == K_SUB) f |= (u32)(c->cca ^ c->ccb ^ c->ccr) & F_AF;
        f |= get_zf(c) ? F_ZF : 0;
        f |= get_sf(c) ? F_SF : 0;
        f |= get_of(c) ? F_OF : 0;
        c->fl = f;
        c->cck = K_FL;
    }
    return c->fl | 0x202;
}
static inline bool cond(const Cpu *c, u32 cc) {
    bool v;
    switch (cc >> 1) {
    case 0: v = get_of(c); break;
    case 1: v = get_cf(c); break;
    case 2: v = get_zf(c); break;
    case 3: v = get_cf(c) || get_zf(c); break;
    case 4: v = get_sf(c); break;
    case 5: v = get_pf(c); break;
    case 6: v = get_sf(c) != get_of(c); break;
    default: v = get_zf(c) || get_sf(c) != get_of(c); break;
    }
    return v != (cc & 1);
}
static inline void set_fl(Cpu *c, u32 f) { c->fl = (c->fl & F_DF) | f; c->cck = K_FL; }
static inline void set_rco(Cpu *c, u64 r, bool cf, bool of, u32 lg) { c->ccr = r; c->cca = cf; c->ccb = of; c->cck = KIND(K_RCO, lg); }

/* ---- operands ---- */
static inline u32 lg2(u32 sz) { return (u32)__builtin_ctz(sz); }
static inline u64 maskof(u32 sz) { return sz == 8 ? ~0ull : (1ull << (sz * 8)) - 1; }
static inline u64 ea(const Cpu *c, const Op *o) { return host(c->r[o->base] + (c->r[o->idx] << o->scale) + c->r[o->seg] + (u64)o->disp); }
#define SHARED 0x7FFE0000ull
static u64 shared_scalar(u64 at, u32 n);
static inline u64 rdmem(Cpu *c, const Op *o, u64 a, u32 sz) {
    u64 v = 0;
    a = host(a);
    c->cur = o;
    /* Windows KUSER_SHARED_DATA lives below the Mac's 4 GiB page zero.
     * Supply scalar reads directly, without a host signal per clock read. */
    if (PS_UNLIKELY(a - SHARED < 4096) && sz <= 8 && a - SHARED + sz <= 4096) return shared_scalar(a, sz);
#if defined(__aarch64__)
    /* Aligned scalar accesses use acquire/release directly.
     * Unaligned accesses still need fences for multithreaded guests. */
    if (c->multi && !(a & (sz - 1))) {
        switch (sz) {
        case 1: return __atomic_load_n((u8 *)a, __ATOMIC_ACQUIRE);
        case 2: return __atomic_load_n((u16 *)a, __ATOMIC_ACQUIRE);
        case 4: return __atomic_load_n((u32 *)a, __ATOMIC_ACQUIRE);
        case 8: return __atomic_load_n((u64 *)a, __ATOMIC_ACQUIRE);
        }
    }
#endif
    switch (sz) {
    case 1: v = *(volatile u8 *)a; break;
    case 2: { u16 t; memcpy(&t, (void *)a, 2); v = t; break; }
    case 4: { u32 t; memcpy(&t, (void *)a, 4); v = t; break; }
    default: memcpy(&v, (void *)a, 8);
    }
    if (PS_UNLIKELY(c->multi)) FENCE_LD();
    return v;
}
static inline void wrmem(Cpu *c, const Op *o, u64 a, u32 sz, u64 v) {
    c->cur = o;
    a = host(a);
#if defined(__aarch64__)
    if (c->multi && !(a & (sz - 1))) {
        switch (sz) {
        case 1: __atomic_store_n((u8 *)a, (u8)v, __ATOMIC_RELEASE); return;
        case 2: __atomic_store_n((u16 *)a, (u16)v, __ATOMIC_RELEASE); return;
        case 4: __atomic_store_n((u32 *)a, (u32)v, __ATOMIC_RELEASE); return;
        case 8: __atomic_store_n((u64 *)a, v, __ATOMIC_RELEASE); return;
        }
    }
#endif
    if (PS_UNLIKELY(c->multi)) FENCE_ST();
    memcpy((void *)a, &v, sz);
}
static inline u64 getr(const Cpu *c, u32 n, u32 sz) {
    switch (sz) {
    case 1: return ((const u8 *)c->r)[n];
    case 2: return (u16)c->r[n];
    case 4: return (u32)c->r[n];
    default: return c->r[n];
    }
}
static inline void setr(Cpu *c, u32 n, u32 sz, u64 v) {
    switch (sz) {
    case 1: ((u8 *)c->r)[n] = (u8)v; break;
    case 2: c->r[n] = (c->r[n] & ~0xffffull) | (u16)v; break;
    case 4: c->r[n] = (u32)v; break;
    default: c->r[n] = v;
    }
}
static u64 rrm(Cpu *c, const Op *o, u32 sz) { return o->mem ? rdmem(c, o, ea(c, o), sz) : getr(c, o->rm, sz); }
static void wrm(Cpu *c, const Op *o, u32 sz, u64 v) { if (o->mem) wrmem(c, o, ea(c, o), sz, v); else setr(c, o->rm, sz, v); }
static inline i64 sext(u64 v, u32 sz) { u32 s = 64 - sz * 8; return (i64)(v << s) >> s; }
static void fault(Cpu *c, const Op *o, u32 code) { c->cur = o; ps_throw(c, code, 0, 0); }

/* ---- general operations kept out of the main loop ---- */
static u64 alu(Cpu *c, u32 k, u64 a, u64 b, u32 sz) {
    u64 m = maskof(sz), r;
    u32 lg = lg2(sz), tb = sz * 8 - 1;
    switch (k) {
    case 0: r = (a + b) & m; c->cca = a; c->ccb = b; c->cck = KIND(K_ADD, lg); break;
    case 2: { u64 cf = get_cf(c); r = (a + b + cf) & m; set_rco(c, r, cf ? r <= a : r < a, ((a ^ r) & (b ^ r)) >> tb & 1, lg); return r; }
    case 3: { u64 cf = get_cf(c); r = (a - b - cf) & m; set_rco(c, r, cf ? a <= b : a < b, ((a ^ b) & (a ^ r)) >> tb & 1, lg); return r; }
    case 5: case 7: r = (a - b) & m; c->cca = a; c->ccb = b; c->cck = KIND(K_SUB, lg); break;
    case 1: r = a | b; c->cck = KIND(K_LOGIC, lg); break;
    case 4: r = a & b; c->cck = KIND(K_LOGIC, lg); break;
    default: r = a ^ b; c->cck = KIND(K_LOGIC, lg);
    }
    c->ccr = r;
    return r;
}
static pthread_mutex_t g_split = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local bool g_tls_split_locked;
static _Thread_local bool g_tls_cache_locked;
static pthread_mutex_t g_cache_mu = PTHREAD_MUTEX_INITIALIZER;
static bool cas(u64 a, u32 sz, u64 *old, u64 nw) {
    if (PS_UNLIKELY((a & 15) + sz > 16)) { /* crosses what the host can swap at once */
        /* Probe readable endpoints before taking g_split; write faults release g_split in land(). */
        (void)*(const volatile u8 *)a;
        (void)*(const volatile u8 *)(a + sz - 1);
        pthread_mutex_lock(&g_split);
        g_tls_split_locked = true;
        u64 v = 0;
        memcpy(&v, (void *)a, sz);
        bool ok = v == *old;
        if (ok) memcpy((void *)a, &nw, sz); else *old = v;
        g_tls_split_locked = false;
        pthread_mutex_unlock(&g_split);
        return ok;
    }
#define CASN(T) { T e = (T)*old; bool ok = __atomic_compare_exchange_n((T *)a, &e, (T)nw, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); *old = e; return ok; }
    switch (sz) { case 1: CASN(u8) case 2: CASN(u16) case 4: CASN(u32) default: CASN(u64) }
#undef CASN
}
static void f_lock_alu(Cpu *c, const Op *o) { /* cc: operation; rep: immediate form */
    u64 a = ea(c, o), b = o->rep ? o->imm & maskof(o->sz) : getr(c, o->reg, o->sz), old = rdmem(c, o, a, o->sz), r;
    bool cf = get_cf(c);
    do { set_fl(c, cf ? F_CF : 0); r = alu(c, o->cc, old, b, o->sz); } while (!cas(a, o->sz, &old, r));
}
static void f_incdec(Cpu *c, const Op *o) {
    u64 cf = get_cf(c), m = maskof(o->sz), v, r;
    if (o->mem && o->lock) {
        u64 a = ea(c, o);
        v = rdmem(c, o, a, o->sz);
        do r = (o->cc ? v - 1 : v + 1) & m; while (!cas(a, o->sz, &v, r));
    } else {
        v = rrm(c, o, o->sz);
        r = (o->cc ? v - 1 : v + 1) & m;
        wrm(c, o, o->sz, r);
    }
    c->ccr = r; c->ccb = cf; c->cck = KIND(o->cc ? K_DEC : K_INC, lg2(o->sz));
}
static void f_unary(Cpu *c, const Op *o) { /* cc: 2 not, 3 neg, 4 mul, 5 imul, 6 div, 7 idiv */
    u32 sz = o->sz, lg = lg2(sz);
    u64 m = maskof(sz), v;
    if (o->cc < 4) {
        u64 r;
        if (o->mem && o->lock) {
            u64 a = ea(c, o);
            v = rdmem(c, o, a, sz);
            do r = (o->cc == 2 ? ~v : 0 - v) & m; while (!cas(a, sz, &v, r));
        } else {
            v = rrm(c, o, sz);
            r = (o->cc == 2 ? ~v : 0 - v) & m;
            wrm(c, o, sz, r);
        }
        if (o->cc == 3) { c->cca = 0; c->ccb = v; c->ccr = r; c->cck = KIND(K_SUB, lg); }
        return;
    }
    v = rrm(c, o, sz);
    u64 *r = c->r;
    if (o->cc == 4) {
        if (sz == 1) { u32 p = (u32)(u8)r[RAX] * (u32)v; setr(c, RAX, 2, p); set_rco(c, p & 255, p >> 8, p >> 8, 0); return; }
        if (sz == 8) { u128 p = (u128)r[RAX] * v; r[RAX] = (u64)p; r[RDX] = (u64)(p >> 64); set_rco(c, r[RAX], r[RDX] != 0, r[RDX] != 0, 3); return; }
        u64 p = getr(c, RAX, sz) * v, hi = p >> (sz * 8);
        setr(c, RAX, sz, p); setr(c, RDX, sz, hi);
        set_rco(c, p & m, hi != 0, hi != 0, lg);
        return;
    }
    if (o->cc == 5) {
        i128 p = (i128)sext(getr(c, RAX, sz), sz) * sext(v, sz);
        bool big = p != (i128)sext((u64)p, sz);
        if (sz == 1) setr(c, RAX, 2, (u64)p);
        else { setr(c, RAX, sz, (u64)p); setr(c, RDX, sz, (u64)(p >> (sz * 8))); }
        set_rco(c, (u64)p & m, big, big, lg);
        return;
    }
    if (!v) fault(c, o, 0xC0000094);
    if (o->cc == 6) {
        u128 n = sz == 1 ? (u128)(u16)r[RAX] : (u128)getr(c, RDX, sz) << (sz * 8) | getr(c, RAX, sz);
        u128 q = (n >> 64) ? n / v : (u128)((u64)n / v), rem = n - q * v;
        if (q > m) fault(c, o, 0xC0000095);
        if (sz == 1) setr(c, RAX, 2, (u64)q | (u64)rem << 8);
        else { setr(c, RAX, sz, (u64)q); setr(c, RDX, sz, (u64)rem); }
        return;
    }
    i128 n = sz == 1 ? (i128)(i16)r[RAX] : sz == 8 ? (i128)((u128)r[RDX] << 64 | r[RAX])
           : (i128)sext(getr(c, RDX, sz) << (sz * 8) | getr(c, RAX, sz), sz * 2);
    i64 d = sext(v, sz);
    if (d == -1 && (u128)n == ((u128)1 << 127)) fault(c, o, 0xC0000095);
    i128 q = n / d, rem = n % d;
    if (q != (i128)sext((u64)q, sz)) fault(c, o, 0xC0000095);
    if (sz == 1) setr(c, RAX, 2, ((u64)q & 255) | ((u64)rem & 255) << 8);
    else { setr(c, RAX, sz, (u64)q); setr(c, RDX, sz, (u64)rem); }
}
static void f_shift(Cpu *c, const Op *o) { /* cc: rol ror rcl rcr shl shr sal sar; rep: count in CL */
    u32 sz = o->sz, bits = sz * 8, lg = lg2(sz);
    u32 n = (u32)(o->rep ? c->r[RCX] : o->imm) & (sz == 8 ? 63 : 31);
    if (!n) { if (o->mem) (void)rrm(c, o, sz); else if (sz == 4) setr(c, o->rm, 4, getr(c, o->rm, 4)); return; }
    u64 m = maskof(sz), v = rrm(c, o, sz), r;
    bool cf, of, hi;
    if (o->cc < 4) {
        u32 f = ps_flags(c) & ~(u32)(F_CF | F_OF);
        if (o->cc < 2) {
            u32 k = n % bits;
            if (o->cc == 0) { r = k ? (v << k | v >> (bits - k)) & m : v; cf = r & 1; of = (r >> (bits - 1) & 1) ^ cf; }
            else { r = k ? (v >> k | v << (bits - k)) & m : v; cf = r >> (bits - 1) & 1; of = cf ^ (r >> (bits - 2) & 1); }
        } else {
            u32 k = n % (bits + 1);
            cf = c->fl & F_CF;
            r = v;
            of = false;
            for (u32 i = 0; i < k; i++) {
                if (o->cc == 2) { hi = r >> (bits - 1) & 1; r = (r << 1 | cf) & m; cf = hi; of = (r >> (bits - 1) & 1) ^ cf; }
                else { of = (r >> (bits - 1) & 1) ^ cf; hi = r & 1; r = r >> 1 | (u64)cf << (bits - 1); cf = hi; }
            }
        }
        wrm(c, o, sz, r);
        c->fl = f | (cf ? F_CF : 0) | (of ? F_OF : 0);
        return;
    }
    if (o->cc == 5) { r = n < bits ? v >> n : 0; cf = n <= bits && (v >> (n - 1) & 1); of = v >> (bits - 1) & 1; }
    else if (o->cc == 7) { i64 s = sext(v, sz); r = (u64)(s >> (n < bits ? n : bits - 1)) & m; cf = s >> (n <= bits ? n - 1 : bits - 1) & 1; of = false; }
    else { r = n < bits ? v << n & m : 0; cf = n <= bits && (v >> (bits - n) & 1); of = (r >> (bits - 1) & 1) ^ cf; }
    wrm(c, o, sz, r);
    set_rco(c, r, cf, of, lg);
}
static void f_shd(Cpu *c, const Op *o) { /* cc: 0 shld, 1 shrd */
    u32 sz = o->sz, bits = sz * 8, n = (u32)(o->rep ? c->r[RCX] : o->imm) & (sz == 8 ? 63 : 31);
    if (!n) return;
    u64 m = maskof(sz), a = rrm(c, o, sz), b = getr(c, o->reg, sz), r;
    bool cf;
    if (n > bits) n %= bits;
    if (o->cc == 0) { r = (n == bits ? b : a << n | b >> (bits - n)) & m; cf = a >> (bits - n) & 1; }
    else { r = (n == bits ? b : a >> n | b << (bits - n)) & m; cf = a >> (n - 1) & 1; }
    wrm(c, o, sz, r);
    set_rco(c, r, cf, (a ^ r) >> (bits - 1) & 1, lg2(sz));
}
static void f_xchg(Cpu *c, const Op *o) {
    u64 b = getr(c, o->reg, o->sz), v = rrm(c, o, o->sz);
    if (o->mem) { u64 a = ea(c, o); while (!cas(a, o->sz, &v, b)) {} }
    else setr(c, o->rm, o->sz, b);
    setr(c, o->reg, o->sz, v);
}
static void f_cmpxchg(Cpu *c, const Op *o) {
    u32 sz = o->sz;
    u64 want = getr(c, RAX, sz), nw = getr(c, o->reg, sz), v = want;
    if (o->mem) {
        u64 a = ea(c, o);
        c->cur = o;
        if (!cas(a, sz, &v, nw)) setr(c, RAX, sz, v);
    } else {
        v = getr(c, o->rm, sz);
        if (v == want) setr(c, o->rm, sz, nw); else setr(c, RAX, sz, v);
    }
    alu(c, 7, want, v, sz);
}
static void f_xadd(Cpu *c, const Op *o) {
    u64 b = getr(c, o->reg, o->sz), v = rrm(c, o, o->sz), m = maskof(o->sz);
    if (o->mem) { u64 a = ea(c, o); while (!cas(a, o->sz, &v, (v + b) & m)) {} }
    setr(c, o->reg, o->sz, v);
    if (!o->mem) setr(c, o->rm, o->sz, v + b);
    alu(c, 0, v, b, o->sz);
}
/* GCC hands the 16-byte builtin to libatomic, a library that a plain Linux toolchain does not link. */
static bool cas16(u64 a, u128 *old, u128 nw) {
#if defined(__APPLE__)
    return __atomic_compare_exchange_n((u128 *)a, old, nw, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
#elif defined(__aarch64__)
    u64 wl = (u64)*old, wh = (u64)(*old >> 64), nl = (u64)nw, nh = (u64)(nw >> 64), lo, hi, sl, sh;
    u32 busy;
    __asm__ volatile("1: ldaxp %0, %1, [%5]\n\tcmp %0, %6\n\tccmp %1, %7, #0, eq\n\tcsel %2, %8, %0, eq\n\tcsel %3, %9, %1, eq\n\tstlxp %w4, %2, %3, [%5]\n\tcbnz %w4, 1b"
                     : "=&r"(lo), "=&r"(hi), "=&r"(sl), "=&r"(sh), "=&r"(busy) : "r"(a), "r"(wl), "r"(wh), "r"(nl), "r"(nh) : "cc", "memory");
    *old = (u128)hi << 64 | lo;
    return lo == wl && hi == wh;
#else
    u64 lo = (u64)*old, hi = (u64)(*old >> 64);
    bool ok;
    __asm__ volatile("lock cmpxchg16b %1" : "=@ccz"(ok), "+m"(*(u128 *)a), "+a"(lo), "+d"(hi) : "b"((u64)nw), "c"((u64)(nw >> 64)) : "memory");
    *old = (u128)hi << 64 | lo;
    return ok;
#endif
}
static void f_cx16(Cpu *c, const Op *o) {
    u64 a = ea(c, o), *r = c->r;
    u32 f = ps_flags(c) & ~(u32)F_ZF;
    c->cur = o;
    if (o->sz == 8) {
        if (a & 15) fault(c, o, 0xC0000005);
        u128 want = (u128)r[RDX] << 64 | r[RAX], nw = (u128)r[RCX] << 64 | r[RBX];
        if (cas16(a, &want, nw)) f |= F_ZF;
        else { r[RAX] = (u64)want; r[RDX] = (u64)(want >> 64); }
    } else {
        u64 want = (u64)(u32)r[RDX] << 32 | (u32)r[RAX];
        if (cas(a, 8, &want, (u64)(u32)r[RCX] << 32 | (u32)r[RBX])) f |= F_ZF;
        else { r[RAX] = (u32)want; r[RDX] = want >> 32; }
    }
    c->fl = f;
}
static void f_bt(Cpu *c, const Op *o) { /* cc: 0 bt, 1 bts, 2 btr, 3 btc; rep: immediate bit */
    u32 sz = o->sz, bits = sz * 8, f = ps_flags(c) & ~(u32)F_CF;
    i64 n = o->rep ? (i64)(o->imm & (bits - 1)) : sext(getr(c, o->reg, sz), sz);
    u64 v, r, bit = 1ull << ((u64)n & (bits - 1));
    if (o->mem) {
        u64 a = ea(c, o) + (o->rep ? 0 : (u64)((n >> (3 + lg2(sz))) * (i64)sz));
        v = rdmem(c, o, a, sz);
        do {
            r = o->cc == 1 ? v | bit : o->cc == 2 ? v & ~bit : v ^ bit;
            if (!o->cc) break;
            if (!o->lock) { wrmem(c, o, a, sz, r); break; }
        } while (!cas(a, sz, &v, r));
    } else {
        v = getr(c, o->rm, sz);
        r = o->cc == 1 ? v | bit : o->cc == 2 ? v & ~bit : v ^ bit;
        if (o->cc) setr(c, o->rm, sz, r);
    }
    c->fl = f | (v & bit ? F_CF : 0);
}
static void f_bitscan(Cpu *c, const Op *o) { /* cc: 0 bsf, 1 bsr, 2 tzcnt, 3 lzcnt, 4 popcnt */
    u32 sz = o->sz, bits = sz * 8;
    u64 v = rrm(c, o, sz), r;
    if (o->cc == 4) { r = (u64)__builtin_popcountll(v); setr(c, o->reg, sz, r); set_fl(c, v ? 0 : F_ZF); return; }
    if (o->cc >= 2) {
        r = !v ? bits : o->cc == 2 ? (u64)__builtin_ctzll(v) : (u64)__builtin_clzll(v) - (64 - bits);
        setr(c, o->reg, sz, r);
        set_fl(c, (v ? 0 : F_CF) | (r ? 0 : F_ZF));
        return;
    }
    if (!v) { set_fl(c, F_ZF); return; }
    setr(c, o->reg, sz, o->cc ? 63u - (u32)__builtin_clzll(v) : (u32)__builtin_ctzll(v));
    set_fl(c, 0);
}
static void f_bswap(Cpu *c, const Op *o) { c->r[o->rm] = o->sz == 8 ? __builtin_bswap64(c->r[o->rm]) : __builtin_bswap32((u32)c->r[o->rm]); }
static void f_movbe(Cpu *c, const Op *o) {
    u64 v = o->cc ? getr(c, o->reg, o->sz) : rrm(c, o, o->sz);
    v = __builtin_bswap64(v) >> (64 - o->sz * 8);
    if (o->cc) wrm(c, o, o->sz, v); else setr(c, o->reg, o->sz, v);
}
static void f_crc32(Cpu *c, const Op *o) {
    u64 v = rrm(c, o, o->sz);
    u32 crc = (u32)c->r[o->reg];
    for (u32 i = 0; i < o->sz; i++) {
        crc ^= (u8)(v >> (8 * i));
        for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0x82F63B78u : 0);
    }
    c->r[o->reg] = crc;
}
static void f_cbw(Cpu *c, const Op *o) { setr(c, RAX, o->sz, (u64)sext(getr(c, RAX, o->sz / 2), o->sz / 2)); }
static void f_cwd(Cpu *c, const Op *o) { setr(c, RDX, o->sz, sext(getr(c, RAX, o->sz), o->sz) < 0 ? ~0ull : 0); }
static void f_flagop(Cpu *c, const Op *o) {
    u32 f = ps_flags(c);
    switch (o->cc) {
    case 0: f &= ~(u32)F_CF; break;
    case 1: f |= F_CF; break;
    case 2: f &= ~(u32)F_DF; break;
    case 3: f |= F_DF; break;
    case 4: f ^= F_CF; break;
    case 5: ((u8 *)c->r)[1] = (u8)((f & 0xD5) | 2); return;
    case 6: f = (f & (F_OF | F_DF)) | (((u8 *)c->r)[1] & 0xD5); break;
    }
    c->fl = f & (F_CF | F_PF | F_AF | F_ZF | F_SF | F_DF | F_OF);
}
static void push(Cpu *c, const Op *o, u64 v) { wrmem(c, o, c->r[RSP] - WORD, WORD, v); c->r[RSP] -= WORD; }
static u64 pop(Cpu *c, const Op *o) { u64 v = rdmem(c, o, c->r[RSP], WORD); c->r[RSP] += WORD; return v; }
static void f_pushf(Cpu *c, const Op *o) { push(c, o, ps_flags(c)); }
static void f_popf(Cpu *c, const Op *o) { u64 v = pop(c, o); c->fl = (u32)v & (F_CF | F_PF | F_AF | F_ZF | F_SF | F_DF | F_OF); c->cck = K_FL; }
static void f_pushm(Cpu *c, const Op *o) {
    if (o->sz == 2) { u64 v = o->rep ? o->imm : rrm(c, o, 2); wrmem(c, o, c->r[RSP] - 2, 2, v); c->r[RSP] -= 2; }
    else push(c, o, rrm(c, o, WORD));
}
static void f_popm(Cpu *c, const Op *o) {
    u64 v = rdmem(c, o, c->r[RSP], o->sz);
    c->r[RSP] += o->sz;
    wrm(c, o, o->sz, v);
}
static void f_leave(Cpu *c, const Op *o) {
    u64 bp = guest(c->r[RBP]), v = rdmem(c, o, bp, o->sz);
    c->r[RSP] = guest(bp + o->sz);
    setr(c, RBP, o->sz, v);
}
static void f_enter(Cpu *c, const Op *o) {
    u32 size = o->sz;
    u64 bp = c->r[RBP], sp = guest(c->r[RSP] - size), frame = sp;
    wrmem(c, o, sp, size, bp);
    for (u32 i = 1; i < o->cc; i++) {
        bp -= size;
        wrmem(c, o, sp -= size, size, rdmem(c, o, bp, size));
    }
    if (o->cc) wrmem(c, o, sp -= size, size, frame);
    setr(c, RBP, size, frame);
    c->r[RSP] = guest(sp - o->imm);
}
static void f_movx(Cpu *c, const Op *o) { u64 v = rrm(c, o, o->cc & 15); setr(c, o->reg, o->sz, o->cc & 16 ? (u64)sext(v, o->cc & 15) : v); }
static void f_cmov16(Cpu *c, const Op *o) { u64 v = rrm(c, o, 2); if (cond(c, o->cc)) setr(c, o->reg, 2, v); }
static void f_imul3(Cpu *c, const Op *o) { /* rep: has an immediate */
    i64 a = sext(rrm(c, o, o->sz), o->sz), b = o->rep ? (i64)o->imm : sext(getr(c, o->reg, o->sz), o->sz);
    i128 p = (i128)a * b;
    bool big = p != (i128)sext((u64)p, o->sz);
    setr(c, o->reg, o->sz, (u64)p);
    set_rco(c, (u64)p & maskof(o->sz), big, big, lg2(o->sz));
}
static void f_xlat(Cpu *c, const Op *o) { ((u8 *)c->r)[0] = (u8)rdmem(c, o, c->r[RBX] + (u8)c->r[RAX] + c->r[o->seg], 1); }
static void f_string(Cpu *c, const Op *o) { /* cc: opcode & 0xFE; rep: 0, 2 (F2) or 3 (F3) */
    u64 *r = c->r, n = o->rep ? r[RCX] : 1;
    u32 sz = o->sz;
    i64 d = c->fl & F_DF ? -(i64)sz : (i64)sz;
    u64 a = getr(c, RAX, sz);
    if (o->a32) {
        /* 67h selects ECX/ESI/EDI (CX/SI/DI in PE32), independent of
         * element width. Commit the indices after each successful access. */
        u32 w = ps_bias ? 2 : 4;
        n = o->rep ? getr(c, RCX, w) : 1;
        bool src = o->cc == 0xa4 || o->cc == 0xa6 || o->cc == 0xac;
        bool cmp = o->cc == 0xa6 || o->cc == 0xae;
        while (n) {
            u64 si = getr(c, RSI, w), di = getr(c, RDI, w);
            u64 x = src ? rdmem(c, o, si + r[o->seg], sz) : a;
            u64 y = 0;
            if (cmp) y = rdmem(c, o, di, sz);
            else if (o->cc == 0xac) setr(c, RAX, sz, x);
            else wrmem(c, o, di, sz, x);
            if (src) setr(c, RSI, w, si+d);
            if (o->cc != 0xac) setr(c, RDI, w, di+d);
            n--;
            if (o->rep) setr(c, RCX, w, n);
            if (cmp) {
                alu(c, 7, x, y, sz);
                if ((o->rep == 3) != (x == y)) break;
            }
        }
        return;
    }
    if (!n) return;
    c->cur = o;
    switch (o->cc) {
    case 0xA4: {
        u64 s = r[RSI] + r[o->seg], t = r[RDI], len = n * sz;
        if (d > 0 && (t <= s || t - s >= len)) {
            if (c->multi) FENCE_ST();
            memmove((void *)host(t), (void *)host(s), len);
            if (c->multi) FENCE_LD();
            r[RSI] += len; r[RDI] += len; if (o->rep) r[RCX] = 0;
            return;
        }
        for (; n; n--) { wrmem(c, o, r[RDI], sz, rdmem(c, o, r[RSI] + r[o->seg], sz)); r[RSI] += (u64)d; r[RDI] += (u64)d; if (o->rep) r[RCX]--; }
        return;
    }
    case 0xAA:
        if (d > 0 && sz == 1) { if (c->multi) FENCE_ST(); memset((void *)host(r[RDI]), (int)a, n); r[RDI] += n; if (o->rep) r[RCX] = 0; return; }
        for (; n; n--) { wrmem(c, o, r[RDI], sz, a); r[RDI] += (u64)d; if (o->rep) r[RCX]--; }
        return;
    case 0xAC:
        for (; n; n--) { setr(c, RAX, sz, rdmem(c, o, r[RSI] + r[o->seg], sz)); r[RSI] += (u64)d; if (o->rep) r[RCX]--; }
        return;
    case 0xA6: {
        u64 x = 0, y = 0;
        while (n--) {
            x = rdmem(c, o, r[RSI] + r[o->seg], sz); y = rdmem(c, o, r[RDI], sz);
            r[RSI] += (u64)d; r[RDI] += (u64)d; if (o->rep) r[RCX]--;
            if ((o->rep == 3 && x != y) || (o->rep == 2 && x == y)) break;
        }
        alu(c, 7, x, y, sz);
        return;
    }
    default: {
        u64 y = 0;
        while (n--) {
            y = rdmem(c, o, r[RDI], sz); r[RDI] += (u64)d; if (o->rep) r[RCX]--;
            if ((o->rep == 3 && a != y) || (o->rep == 2 && a == y)) break;
        }
        alu(c, 7, a, y, sz);
    }
    }
}
static bool host_aes(void) {
#if defined(__linux__) && defined(__aarch64__)
    return getauxval(AT_HWCAP) & HWCAP_AES;
#elif defined(__aarch64__)
    return true;
#else
    return __builtin_cpu_supports("aes");
#endif
}
static void f_cpuid(Cpu *c, const Op *o) {
    (void)o;
    u32 a = 0, b = 0, cx = 0, d = 0, leaf = (u32)c->r[RAX];
    static const char brand[48] = "PicoSoft x86-64 Compatible Processor";
    switch (leaf) {
    case 0: a = 7; b = 0x756e6547; d = 0x49656e69; cx = 0x6c65746e; break;
    case 1: {
        long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
        if (ncpu < 1) ncpu = 1;
        if (ncpu > 255) ncpu = 255;
        a = 0x000306A9; b = ((u32)ncpu << 16) | 0x0800u; cx = 1u | 1u << 1 | (host_aes() ? 1u << 25 : 0) | 1u << 30 | 1u << 9 | 1u << 13 | 1u << 19 | 1u << 20 | 1u << 22 | 1u << 23;
        d = 1u | 1u << 4 | 1u << 8 | 1u << 15 | 1u << 24 | 1u << 25 | 1u << 26 | (ncpu > 1 ? 1u << 28 : 0);
        break;
    }
    case 7: if ((u32)c->r[RCX] == 0) b = 1u << 3 | 1u << 8 | 1u << 9; break;
    case 0x80000000: a = 0x80000008; break;
    case 0x80000001: cx = 1u | 1u << 5; d = 1u << 11 | 1u << 20 | 1u << 27 | 1u << 29; break;
    case 0x80000002: case 0x80000003: case 0x80000004: {
        const char *p = brand + (leaf - 0x80000002) * 16;
        memcpy(&a, p, 4); memcpy(&b, p + 4, 4); memcpy(&cx, p + 8, 4); memcpy(&d, p + 12, 4); break;
    }
    case 0x80000008: a = 0x3030; break;
    }
    c->r[RAX] = a; c->r[RBX] = b; c->r[RCX] = cx; c->r[RDX] = d;
}
static void f_rdtsc(Cpu *c, const Op *o) { /* a steady 1 GHz clock */
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    u64 v = (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec;
    c->r[RAX] = (u32)v; c->r[RDX] = v >> 32;
    if (o->cc) c->r[RCX] = 0;
}
static void f_fence(Cpu *c, const Op *o) { (void)c; (void)o; atomic_thread_fence(memory_order_seq_cst); }

/* ---- SSE ---- */
static const u64 NAN64 = 0xFFF8000000000000ull;
static const u32 NAN32 = 0xFFC00000u;
static double fix64(double a, double b) { double r; if (a != a) return a; if (b != b) return b; memcpy(&r, &NAN64, 8); return r; }
static float fix32(float a, float b) { float r; if (a != a) return a; if (b != b) return b; memcpy(&r, &NAN32, 4); return r; }
#define FARITH(NAME, OP) \
    static inline double NAME##d(double a, double b) { double r = a OP b; return PS_UNLIKELY(r != r) ? fix64(a, b) : r; } \
    static inline float NAME##f(float a, float b) { float r = a OP b; return PS_UNLIKELY(r != r) ? fix32(a, b) : r; }
FARITH(x_add, +) FARITH(x_sub, -) FARITH(x_mul, *) FARITH(x_div, /)
static inline double x_mind(double a, double b) { return a < b ? a : b; }
static inline double x_maxd(double a, double b) { return a > b ? a : b; }
static inline float x_minf(float a, float b) { return a < b ? a : b; }
static inline float x_maxf(float a, float b) { return a > b ? a : b; }
static inline double x_sqrtd(double a, double b) { (void)a; double r = sqrt(b); return r != r ? fix64(b, b) : r; }
static inline float x_sqrtf(float a, float b) { (void)a; float r = sqrtf(b); return r != r ? fix32(b, b) : r; }
#define S(NAME) static void NAME(Xmm *d, const Xmm *s, u32 imm, Cpu *c)
#define NOUSE (void)imm; (void)c
static inline double fp_d(double v, u32 flush) { return flush && fpclassify(v)==FP_SUBNORMAL ? copysign(0.,v) : v; }
static inline float fp_f(float v, u32 flush) { return flush && fpclassify(v)==FP_SUBNORMAL ? copysignf(0.f,v) : v; }
#define FP4(N) \
    S(s_##N##pd) { NOUSE; for (int i = 0; i < 2; i++) d->f[i] = fp_d(x_##N##d(fp_d(d->f[i],c->mxcsr&64), fp_d(s->f[i],c->mxcsr&64)),c->mxcsr&0x8000); } \
    S(s_##N##ps) { NOUSE; for (int i = 0; i < 4; i++) d->s[i] = fp_f(x_##N##f(fp_f(d->s[i],c->mxcsr&64), fp_f(s->s[i],c->mxcsr&64)),c->mxcsr&0x8000); } \
    S(s_##N##sd) { NOUSE; d->f[0] = fp_d(x_##N##d(fp_d(d->f[0],c->mxcsr&64), fp_d(s->f[0],c->mxcsr&64)),c->mxcsr&0x8000); } \
    S(s_##N##ss) { NOUSE; d->s[0] = fp_f(x_##N##f(fp_f(d->s[0],c->mxcsr&64), fp_f(s->s[0],c->mxcsr&64)),c->mxcsr&0x8000); }
FP4(add) FP4(sub) FP4(mul) FP4(div) FP4(min) FP4(max) FP4(sqrt)
S(s_rcpps) { NOUSE; for (int i = 0; i < 4; i++) d->s[i] = 1.0f / s->s[i]; }
S(s_rcpss) { NOUSE; d->s[0] = 1.0f / s->s[0]; }
S(s_rsqrtps) { NOUSE; for (int i = 0; i < 4; i++) d->s[i] = 1.0f / sqrtf(s->s[i]); }
S(s_rsqrtss) { NOUSE; d->s[0] = 1.0f / sqrtf(s->s[0]); }
S(s_and) { NOUSE; d->q[0] &= s->q[0]; d->q[1] &= s->q[1]; }
S(s_andn) { NOUSE; d->q[0] = ~d->q[0] & s->q[0]; d->q[1] = ~d->q[1] & s->q[1]; }
S(s_or) { NOUSE; d->q[0] |= s->q[0]; d->q[1] |= s->q[1]; }
S(s_xor) { NOUSE; d->q[0] ^= s->q[0]; d->q[1] ^= s->q[1]; }
S(s_mov) { NOUSE; *d = *s; }
#define LANES(NAME, F, T, N, EXPR) S(NAME) { NOUSE; for (int i = 0; i < N; i++) { T a = d->F[i], b = s->F[i]; d->F[i] = EXPR; } }
LANES(s_paddb, b, u8, 16, (u8)(a + b)) LANES(s_paddw, w, u16, 8, (u16)(a + b)) LANES(s_paddd, d, u32, 4, a + b) LANES(s_paddq, q, u64, 2, a + b)
LANES(s_psubb, b, u8, 16, (u8)(a - b)) LANES(s_psubw, w, u16, 8, (u16)(a - b)) LANES(s_psubd, d, u32, 4, a - b) LANES(s_psubq, q, u64, 2, a - b)
static inline i32 clampi(i32 v, i32 lo, i32 hi) { return v < lo ? lo : v > hi ? hi : v; }
LANES(s_paddsb, sb, i8, 16, (i8)clampi(a + b, -128, 127)) LANES(s_paddsw, sw, i16, 8, (i16)clampi(a + b, -32768, 32767))
LANES(s_psubsb, sb, i8, 16, (i8)clampi(a - b, -128, 127)) LANES(s_psubsw, sw, i16, 8, (i16)clampi(a - b, -32768, 32767))
LANES(s_paddusb, b, u8, 16, (u8)clampi(a + b, 0, 255)) LANES(s_paddusw, w, u16, 8, (u16)clampi(a + b, 0, 65535))
LANES(s_psubusb, b, u8, 16, (u8)clampi(a - b, 0, 255)) LANES(s_psubusw, w, u16, 8, (u16)clampi(a - b, 0, 65535))
LANES(s_pcmpeqb, b, u8, 16, a == b ? 0xff : 0) LANES(s_pcmpeqw, w, u16, 8, a == b ? 0xffff : 0) LANES(s_pcmpeqd, d, u32, 4, a == b ? ~0u : 0) LANES(s_pcmpeqq, q, u64, 2, a == b ? ~0ull : 0)
LANES(s_pcmpgtb, sb, i8, 16, a > b ? -1 : 0) LANES(s_pcmpgtw, sw, i16, 8, a > b ? -1 : 0) LANES(s_pcmpgtd, sd, i32, 4, a > b ? -1 : 0) LANES(s_pcmpgtq, sq, i64, 2, a > b ? -1 : 0)
LANES(s_pmullw, w, u16, 8, (u16)((u32)a * b)) LANES(s_pmulld, d, u32, 4, a * b)
LANES(s_pmulhw, sw, i16, 8, (i16)((i32)a * b >> 16)) LANES(s_pmulhuw, w, u16, 8, (u16)((u32)a * b >> 16))
LANES(s_pmulhrsw, sw, i16, 8, (i16)((((i32)a * b >> 14) + 1) >> 1))
LANES(s_pminub, b, u8, 16, a < b ? a : b) LANES(s_pmaxub, b, u8, 16, a > b ? a : b) LANES(s_pminsw, sw, i16, 8, a < b ? a : b) LANES(s_pmaxsw, sw, i16, 8, a > b ? a : b)
LANES(s_pminsb, sb, i8, 16, a < b ? a : b) LANES(s_pmaxsb, sb, i8, 16, a > b ? a : b) LANES(s_pminuw, w, u16, 8, a < b ? a : b) LANES(s_pmaxuw, w, u16, 8, a > b ? a : b)
LANES(s_pminsd, sd, i32, 4, a < b ? a : b) LANES(s_pmaxsd, sd, i32, 4, a > b ? a : b) LANES(s_pminud, d, u32, 4, a < b ? a : b) LANES(s_pmaxud, d, u32, 4, a > b ? a : b)
LANES(s_pavgb, b, u8, 16, (u8)((a + b + 1) >> 1)) LANES(s_pavgw, w, u16, 8, (u16)((a + b + 1) >> 1))
LANES(s_psignb, sb, i8, 16, (i8)(b < 0 ? -a : b ? a : 0)) LANES(s_psignw, sw, i16, 8, (i16)(b < 0 ? -a : b ? a : 0)) LANES(s_psignd, sd, i32, 4, b < 0 ? (i32)(0u - (u32)a) : b ? a : 0)
S(s_pabsb) { NOUSE; for (int i = 0; i < 16; i++) d->b[i] = (u8)(s->sb[i] < 0 ? -s->sb[i] : s->sb[i]); }
S(s_pabsw) { NOUSE; for (int i = 0; i < 8; i++) d->w[i] = (u16)(s->sw[i] < 0 ? -s->sw[i] : s->sw[i]); }
S(s_pabsd) { NOUSE; for (int i = 0; i < 4; i++) d->d[i] = s->sd[i] < 0 ? 0u - s->d[i] : s->d[i]; }
S(s_pmaddwd) { NOUSE; for (int i = 0; i < 4; i++) d->d[i] = (u32)((i32)d->sw[2 * i] * s->sw[2 * i]) + (u32)((i32)d->sw[2 * i + 1] * s->sw[2 * i + 1]); }
S(s_pmaddubsw) { NOUSE; for (int i = 0; i < 8; i++) d->sw[i] = (i16)clampi(d->b[2 * i] * s->sb[2 * i] + d->b[2 * i + 1] * s->sb[2 * i + 1], -32768, 32767); }
S(s_pmuludq) { NOUSE; for (int i = 0; i < 2; i++) d->q[i] = (u64)d->d[2 * i] * s->d[2 * i]; }
S(s_pmuldq) { NOUSE; for (int i = 0; i < 2; i++) d->sq[i] = (i64)d->sd[2 * i] * s->sd[2 * i]; }
S(s_psadbw) { NOUSE; for (int k = 0; k < 2; k++) { u32 t = 0; for (int i = 0; i < 8; i++) t += (u32)abs(d->b[8 * k + i] - s->b[8 * k + i]); d->q[k] = t; } }
#define SHIFTS(NAME, F, N, BITS, OP, OVER) S(NAME) { NOUSE; u64 n = s->q[0]; for (int i = 0; i < N; i++) d->F[i] = n < BITS ? d->F[i] OP n : OVER; }
SHIFTS(s_psllw, w, 8, 16, <<, 0) SHIFTS(s_pslld, d, 4, 32, <<, 0) SHIFTS(s_psllq, q, 2, 64, <<, 0)
SHIFTS(s_psrlw, w, 8, 16, >>, 0) SHIFTS(s_psrld, d, 4, 32, >>, 0) SHIFTS(s_psrlq, q, 2, 64, >>, 0)
SHIFTS(s_psraw, sw, 8, 16, >>, (d->sw[i] >> 15)) SHIFTS(s_psrad, sd, 4, 32, >>, (d->sd[i] >> 31))
S(s_pslldq) { (void)c; (void)s; Xmm t = {0}; for (u32 i = imm; i < 16; i++) t.b[i] = d->b[i - imm]; *d = t; }
S(s_psrldq) { (void)c; (void)s; Xmm t = {0}; for (u32 i = imm; i < 16; i++) t.b[i - imm] = d->b[i]; *d = t; }
#define UNPCK(NAME, F, N, HI) S(NAME) { NOUSE; Xmm t; for (int i = 0; i < N / 2; i++) { t.F[2 * i] = d->F[i + HI]; t.F[2 * i + 1] = s->F[i + HI]; } *d = t; }
UNPCK(s_punpcklbw, b, 16, 0) UNPCK(s_punpcklwd, w, 8, 0) UNPCK(s_punpckldq, d, 4, 0) UNPCK(s_punpcklqdq, q, 2, 0)
UNPCK(s_punpckhbw, b, 16, 8) UNPCK(s_punpckhwd, w, 8, 4) UNPCK(s_punpckhdq, d, 4, 2) UNPCK(s_punpckhqdq, q, 2, 1)
S(s_packsswb) { NOUSE; Xmm t; for (int i = 0; i < 8; i++) { t.sb[i] = (i8)clampi(d->sw[i], -128, 127); t.sb[i + 8] = (i8)clampi(s->sw[i], -128, 127); } *d = t; }
S(s_packuswb) { NOUSE; Xmm t; for (int i = 0; i < 8; i++) { t.b[i] = (u8)clampi(d->sw[i], 0, 255); t.b[i + 8] = (u8)clampi(s->sw[i], 0, 255); } *d = t; }
S(s_packssdw) { NOUSE; Xmm t; for (int i = 0; i < 4; i++) { t.sw[i] = (i16)clampi(d->sd[i], -32768, 32767); t.sw[i + 4] = (i16)clampi(s->sd[i], -32768, 32767); } *d = t; }
S(s_packusdw) { NOUSE; Xmm t; for (int i = 0; i < 4; i++) { t.w[i] = (u16)clampi(d->sd[i], 0, 65535); t.w[i + 4] = (u16)clampi(s->sd[i], 0, 65535); } *d = t; }
S(s_pshufd) { (void)c; Xmm t; for (int i = 0; i < 4; i++) t.d[i] = s->d[imm >> (2 * i) & 3]; *d = t; }
S(s_pshuflw) { (void)c; Xmm t = *s; for (int i = 0; i < 4; i++) t.w[i] = s->w[imm >> (2 * i) & 3]; *d = t; }
S(s_pshufhw) { (void)c; Xmm t = *s; for (int i = 0; i < 4; i++) t.w[4 + i] = s->w[4 + (imm >> (2 * i) & 3)]; *d = t; }
S(s_pshufb) { NOUSE; Xmm t; for (int i = 0; i < 16; i++) t.b[i] = s->b[i] & 128 ? 0 : d->b[s->b[i] & 15]; *d = t; }
S(s_shufps) { (void)c; Xmm t; t.d[0] = d->d[imm & 3]; t.d[1] = d->d[imm >> 2 & 3]; t.d[2] = s->d[imm >> 4 & 3]; t.d[3] = s->d[imm >> 6 & 3]; *d = t; }
S(s_shufpd) { (void)c; Xmm t; t.q[0] = d->q[imm & 1]; t.q[1] = s->q[imm >> 1 & 1]; *d = t; }
S(s_palignr) { (void)c; u8 t[48] = {0}; memcpy(t, s, 16); memcpy(t + 16, d, 16); if (imm < 32) memcpy(d, t + imm, 16); else memset(d, 0, 16); }
S(s_movsd) { NOUSE; d->q[0] = s->q[0]; }
S(s_movss) { NOUSE; d->d[0] = s->d[0]; }
S(s_movq) { NOUSE; d->q[0] = s->q[0]; d->q[1] = 0; }
S(s_movhlps) { NOUSE; d->q[0] = s->q[1]; }
S(s_movlhps) { NOUSE; d->q[1] = s->q[0]; }
S(s_movddup) { NOUSE; d->q[1] = d->q[0] = s->q[0]; }
S(s_movsldup) { NOUSE; Xmm t = *s; d->d[0] = d->d[1] = t.d[0]; d->d[2] = d->d[3] = t.d[2]; }
S(s_movshdup) { NOUSE; Xmm t = *s; d->d[0] = d->d[1] = t.d[1]; d->d[2] = d->d[3] = t.d[3]; }
S(s_haddps) { NOUSE; Xmm t; t.s[0] = d->s[0] + d->s[1]; t.s[1] = d->s[2] + d->s[3]; t.s[2] = s->s[0] + s->s[1]; t.s[3] = s->s[2] + s->s[3]; *d = t; }
S(s_haddpd) { NOUSE; Xmm t; t.f[0] = d->f[0] + d->f[1]; t.f[1] = s->f[0] + s->f[1]; *d = t; }
S(s_hsubps) { NOUSE; Xmm t; t.s[0] = d->s[0] - d->s[1]; t.s[1] = d->s[2] - d->s[3]; t.s[2] = s->s[0] - s->s[1]; t.s[3] = s->s[2] - s->s[3]; *d = t; }
S(s_hsubpd) { NOUSE; Xmm t; t.f[0] = d->f[0] - d->f[1]; t.f[1] = s->f[0] - s->f[1]; *d = t; }
S(s_addsubps) { NOUSE; for (int i = 0; i < 4; i++) d->s[i] = i & 1 ? d->s[i] + s->s[i] : d->s[i] - s->s[i]; }
S(s_addsubpd) { NOUSE; d->f[0] -= s->f[0]; d->f[1] += s->f[1]; }
S(s_phadd) { (void)c; Xmm t; /* imm: 1 w, 2 d, 3 sw; +4 subtract */
    if ((imm & 3) == 2) for (int i = 0; i < 2; i++) { t.d[i] = imm & 4 ? d->d[2 * i] - d->d[2 * i + 1] : d->d[2 * i] + d->d[2 * i + 1]; t.d[i + 2] = imm & 4 ? s->d[2 * i] - s->d[2 * i + 1] : s->d[2 * i] + s->d[2 * i + 1]; }
    else for (int i = 0; i < 4; i++) {
        i32 a = imm & 4 ? d->sw[2 * i] - d->sw[2 * i + 1] : d->sw[2 * i] + d->sw[2 * i + 1], b = imm & 4 ? s->sw[2 * i] - s->sw[2 * i + 1] : s->sw[2 * i] + s->sw[2 * i + 1];
        if ((imm & 3) == 3) { a = clampi(a, -32768, 32767); b = clampi(b, -32768, 32767); }
        t.w[i] = (u16)a; t.w[i + 4] = (u16)b;
    }
    *d = t; }
#define PMOV(NAME, DF, SF, N) S(NAME) { NOUSE; Xmm t; for (int i = 0; i < N; i++) t.DF[i] = s->SF[i]; *d = t; }
PMOV(s_sxbw, sw, sb, 8) PMOV(s_sxbd, sd, sb, 4) PMOV(s_sxbq, sq, sb, 2) PMOV(s_sxwd, sd, sw, 4) PMOV(s_sxwq, sq, sw, 2) PMOV(s_sxdq, sq, sd, 2)
PMOV(s_zxbw, w, b, 8) PMOV(s_zxbd, d, b, 4) PMOV(s_zxbq, q, b, 2) PMOV(s_zxwd, d, w, 4) PMOV(s_zxwq, q, w, 2) PMOV(s_zxdq, q, d, 2)
S(s_pblendvb) { (void)imm; for (int i = 0; i < 16; i++) if (c->x[0].b[i] & 128) d->b[i] = s->b[i]; }
S(s_blendvps) { (void)imm; Xmm m = c->x[0]; for (int i = 0; i < 4; i++) if (m.sd[i] < 0) d->d[i] = s->d[i]; }
S(s_blendvpd) { (void)imm; Xmm m = c->x[0]; for (int i = 0; i < 2; i++) if (m.sq[i] < 0) d->q[i] = s->q[i]; }
S(s_pblendw) { (void)c; for (int i = 0; i < 8; i++) if (imm >> i & 1) d->w[i] = s->w[i]; }
S(s_blendps) { (void)c; for (int i = 0; i < 4; i++) if (imm >> i & 1) d->d[i] = s->d[i]; }
S(s_blendpd) { (void)c; for (int i = 0; i < 2; i++) if (imm >> i & 1) d->q[i] = s->q[i]; }
S(s_insertps) { (void)c; u32 v = s->d[imm >> 6 & 3]; d->d[imm >> 4 & 3] = v; for (int i = 0; i < 4; i++) if (imm >> i & 1) d->d[i] = 0; }
S(s_dpps) { (void)c; float t = 0; for (int i = 0; i < 4; i++) if (imm >> (4 + i) & 1) t += d->s[i] * s->s[i]; for (int i = 0; i < 4; i++) d->s[i] = imm >> i & 1 ? t : 0; }
S(s_dppd) { (void)c; double t = 0; for (int i = 0; i < 2; i++) if (imm >> (4 + i) & 1) t += d->f[i] * s->f[i]; for (int i = 0; i < 2; i++) d->f[i] = imm >> i & 1 ? t : 0; }
S(s_phminposuw) { NOUSE; u32 k = 0; for (u32 i = 1; i < 8; i++) if (s->w[i] < s->w[k]) k = i; u16 v = s->w[k]; memset(d, 0, 16); d->w[0] = v; d->w[1] = (u16)k; }
S(s_ptest) { NOUSE; set_fl(c, ((d->q[0] & s->q[0]) | (d->q[1] & s->q[1]) ? 0 : F_ZF) | ((~d->q[0] & s->q[0]) | (~d->q[1] & s->q[1]) ? 0 : F_CF)); }
#define FCMP(a, b, k) ((((k) & 3) == 0 ? a == b : ((k) & 3) == 1 ? a < b : ((k) & 3) == 2 ? a <= b : (a != a || b != b)) != (((k) >> 2) & 1))
S(s_cmpps) { (void)c; for (int i = 0; i < 4; i++) d->d[i] = FCMP(d->s[i], s->s[i], imm) ? ~0u : 0; }
S(s_cmppd) { (void)c; for (int i = 0; i < 2; i++) d->q[i] = FCMP(d->f[i], s->f[i], imm) ? ~0ull : 0; }
S(s_cmpss) { (void)c; d->d[0] = FCMP(d->s[0], s->s[0], imm) ? ~0u : 0; }
S(s_cmpsd) { (void)c; d->q[0] = FCMP(d->f[0], s->f[0], imm) ? ~0ull : 0; }
S(s_ucomisd) { (void)imm; double a = d->f[0], b = s->f[0]; set_fl(c, a != a || b != b ? F_ZF | F_PF | F_CF : a == b ? F_ZF : a < b ? F_CF : 0); }
S(s_ucomiss) { (void)imm; float a = d->s[0], b = s->s[0]; set_fl(c, a != a || b != b ? F_ZF | F_PF | F_CF : a == b ? F_ZF : a < b ? F_CF : 0); }
static double rnd(double v, u32 mode) {
    switch (mode & 3) { case 0: return __builtin_roundeven(v); case 1: return floor(v); case 2: return ceil(v); default: return trunc(v); }
}
static inline i16 to16(double v) { return v > -32769.0 && v < 32768.0 ? (i16)v : INT16_MIN; }
static inline i32 to32(double v) { return v > -2147483649.0 && v < 2147483648.0 ? (i32)v : INT32_MIN; }
static inline i64 to64(double v) { return v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (i64)v : INT64_MIN; }
#define RC(c) ((c)->mxcsr >> 13)
S(s_roundps) { u32 m = imm & 4 ? RC(c) : imm; for (int i = 0; i < 4; i++) d->s[i] = (float)rnd(s->s[i], m); }
S(s_roundpd) { u32 m = imm & 4 ? RC(c) : imm; for (int i = 0; i < 2; i++) d->f[i] = rnd(s->f[i], m); }
S(s_roundss) { d->s[0] = (float)rnd(s->s[0], imm & 4 ? RC(c) : imm); }
S(s_roundsd) { d->f[0] = rnd(s->f[0], imm & 4 ? RC(c) : imm); }
S(s_ps2pd) { NOUSE; double a = s->s[0], b = s->s[1]; d->f[0] = a; d->f[1] = b; }
S(s_pd2ps) { NOUSE; float a = (float)s->f[0], b = (float)s->f[1]; d->s[0] = a; d->s[1] = b; d->q[1] = 0; }
S(s_ss2sd) { NOUSE; d->f[0] = s->s[0]; }
S(s_sd2ss) { NOUSE; d->s[0] = (float)s->f[0]; }
S(s_dq2ps) { NOUSE; for (int i = 0; i < 4; i++) d->s[i] = (float)s->sd[i]; }
S(s_ps2dq) { (void)imm; for (int i = 0; i < 4; i++) d->sd[i] = to32(rnd(s->s[i], RC(c))); }
S(s_tps2dq) { NOUSE; for (int i = 0; i < 4; i++) d->sd[i] = to32(s->s[i]); }
S(s_dq2pd) { NOUSE; double a = s->sd[0], b = s->sd[1]; d->f[0] = a; d->f[1] = b; }
S(s_pd2dq) { (void)imm; i32 a = to32(rnd(s->f[0], RC(c))), b = to32(rnd(s->f[1], RC(c))); d->sd[0] = a; d->sd[1] = b; d->q[1] = 0; }
S(s_tpd2dq) { NOUSE; i32 a = to32(s->f[0]), b = to32(s->f[1]); d->sd[0] = a; d->sd[1] = b; d->q[1] = 0; }
/* PCMPESTRM/I and PCMPISTRM/I; the form is in bits 8 (index) and 9 (implicit length). */
S(s_pcmpstr) {
    bool index = imm >> 8 & 1, implicit = imm >> 9 & 1, rexw = imm >> 10 & 1, wide = imm & 1, sgn = imm & 2;
    int n = wide ? 8 : 16, la = n, lb = n;
#define EL(x, i) (wide ? (sgn ? (i32)(x)->sw[i] : (i32)(x)->w[i]) : (sgn ? (i32)(x)->sb[i] : (i32)(x)->b[i]))
    if (implicit) { for (la = 0; la < n && EL(d, la); la++) {} for (lb = 0; lb < n && EL(s, lb); lb++) {} }
    else {
        i64 a = rexw ? (i64)c->r[RAX] : (i64)(i32)c->r[RAX];
        i64 b = rexw ? (i64)c->r[RDX] : (i64)(i32)c->r[RDX];
        u64 ua = a < 0 ? 0 - (u64)a : (u64)a, ub = b < 0 ? 0 - (u64)b : (u64)b;
        la = ua > (u64)n ? n : (int)ua; lb = ub > (u64)n ? n : (int)ub;
    }
    u32 res = 0;
    for (int j = 0; j < n; j++) {
        bool hit = false;
        switch (imm >> 2 & 3) {
        case 0: for (int i = 0; i < la && !hit; i++) hit = j < lb && EL(d, i) == EL(s, j); break;
        case 1: for (int i = 0; i + 1 < la && !hit; i += 2) hit = j < lb && EL(s, j) >= EL(d, i) && EL(s, j) <= EL(d, i + 1); break;
        case 2: hit = (j < la && j < lb) ? EL(d, j) == EL(s, j) : (j >= la && j >= lb); break;
        default: hit = true; for (int i = 0; i + j < n && i < la && hit; i++) hit = i + j < lb && EL(d, i) == EL(s, i + j);
        }
        res |= (u32)hit << j;
    }
    if (imm & 16) res ^= imm & 32 ? (1u << lb) - 1 : (1u << n) - 1;
    if (index) c->r[RCX] = !res ? (u32)n : imm & 64 ? 31u - (u32)__builtin_clz(res) : (u32)__builtin_ctz(res);
    else if (imm & 64) for (int i = 0; i < 16; i++) c->x[0].b[i] = res >> (wide ? i / 2 : i) & 1 ? 255 : 0;
    else { c->x[0].q[0] = res; c->x[0].q[1] = 0; }
    set_fl(c, (res ? F_CF : 0) | (lb < n ? F_ZF : 0) | (la < n ? F_SF : 0) | (res & 1 ? F_OF : 0));
#undef EL
}
static const Xmm *sse_src(Cpu *c, const Op *o, Xmm *t, u32 sz) {
    if (!o->mem) return &c->x[o->rm];
    u64 a = ea(c, o);
    c->cur = o;
    t->q[0] = t->q[1] = 0;
    memcpy(t, (void *)a, sz);
    if (c->multi) FENCE_LD();
    return t;
}
static void f_sse_store(Cpu *c, const Op *o) { /* cc: source byte offset */
    u64 a = ea(c, o);
    c->cur = o;
    if (c->multi) FENCE_ST();
    memcpy((void *)a, c->x[o->reg].b + o->cc, o->rep);
}
static void f_movd_to(Cpu *c, const Op *o) { u64 v = rrm(c, o, o->sz); c->x[o->reg].q[0] = v; c->x[o->reg].q[1] = 0; }
static void f_movd_from(Cpu *c, const Op *o) { wrm(c, o, o->sz, c->x[o->reg].q[0]); }
static void f_movhp(Cpu *c, const Op *o) { c->x[o->reg].q[1] = rdmem(c, o, ea(c, o), 8); }
static void f_movlp(Cpu *c, const Op *o) { c->x[o->reg].q[0] = rdmem(c, o, ea(c, o), 8); }
static void f_si2f(Cpu *c, const Op *o) { i64 v = sext(rrm(c, o, o->sz), o->sz); if (o->cc) c->x[o->reg].s[0] = (float)v; else c->x[o->reg].f[0] = (double)v; }
static void f_f2si(Cpu *c, const Op *o) { /* cc: 1 single, 2 round by mode */
    Xmm t;
    const Xmm *s = sse_src(c, o, &t, o->cc & 1 ? 4 : 8);
    double v = o->cc & 1 ? s->s[0] : s->f[0];
    if (o->cc & 2) v = rnd(v, RC(c));
    if (o->sz == 8) c->r[o->reg] = (u64)to64(v); else c->r[o->reg] = (u32)to32(v);
}
static void f_movmsk(Cpu *c, const Op *o) { /* cc: 0 pd, 1 ps, 2 bytes */
    const Xmm *s = &c->x[o->rm];
    u32 v = 0;
    if (o->cc == 0) v = (u32)(s->q[0] >> 63 | (s->q[1] >> 63) << 1);
    else if (o->cc == 1) for (int i = 0; i < 4; i++) v |= (s->d[i] >> 31) << i;
    else for (int k = 0; k < 2; k++) v |= (u32)(((s->q[k] & 0x8080808080808080ull) >> 7) * 0x0102040810204080ull >> 56) << (8 * k);
    c->r[o->reg] = v;
}
static void f_pinsr(Cpu *c, const Op *o) {
    u32 e = o->cc;
    u64 v = o->mem ? rdmem(c, o, ea(c, o), e) : c->r[o->rm];
    memcpy(c->x[o->reg].b + (o->imm & (16 / e - 1)) * e, &v, e);
}
static void f_pextr(Cpu *c, const Op *o) {
    u32 e = o->cc;
    u64 v = 0;
    memcpy(&v, c->x[o->reg].b + (o->imm & (16 / e - 1)) * e, e);
    if (o->mem) wrmem(c, o, ea(c, o), e, v); else c->r[o->rm] = v;
}
static void f_pextrw(Cpu *c, const Op *o) { c->r[o->reg] = c->x[o->rm].w[o->imm & 7]; }
static void set_mxcsr(Cpu *c, u32 v) {
    static const int modes[4] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    if (((v ^ c->mxcsr) >> 13 & 3) || (v & 0x6000)) fesetround(modes[v >> 13 & 3]);
    c->mxcsr = v;
}
/* ---- x87 ---- */
static X87 *st(Cpu *c, u32 i) { return &c->st[(c->top + i) & 7]; }
static double f80_get(u64 m, u16 e) {
    int x = e & 0x7fff;
    double v = x == 0x7fff ? (m << 1 ? NAN : INFINITY) : m ? ldexp((double)m, (x ? x : 1) - 16383 - 63) : 0.0;
    return e & 0x8000 ? -v : v;
}
static void f80_put(double v, u64 *m, u16 *e) {
    u16 s = signbit(v) ? 0x8000 : 0;
    if (v != v) { *m = 0xC000000000000000ull; *e = s | 0x7fff; return; }
    if (isinf(v)) { *m = 1ull << 63; *e = s | 0x7fff; return; }
    if (v == 0) { *m = 0; *e = s; return; }
    int x;
    double f = frexp(fabs(v), &x);
    *m = (u64)ldexp(f, 64);
    *e = s | (u16)(x - 1 + 16383);
}
static void fpush(Cpu *c, double v) { c->top = (c->top - 1) & 7; c->ftag |= (u8)(1u << c->top); *st(c, 0) = (X87){.v = v}; }
static void fpop(Cpu *c) { c->ftag &= (u8)~(1u << c->top); c->top = (c->top + 1) & 7; }
static void fset(Cpu *c, u32 i, double v) { *st(c, i) = (X87){.v = v}; }
static double farith(u32 k, double a, double b) {
    switch (k) { case 0: return x_addd(a, b); case 1: return x_muld(a, b); case 4: return x_subd(a, b); case 5: return x_subd(b, a); case 6: return x_divd(a, b); default: return x_divd(b, a); }
}
static void fcom(Cpu *c, double a, double b) {
    u16 f = a != a || b != b ? 0x4500 : a == b ? 0x4000 : a < b ? 0x0100 : 0;
    c->fsw = (u16)((c->fsw & ~0x4700) | f);
}
static void fcomi(Cpu *c, double a, double b) { set_fl(c, a != a || b != b ? F_ZF | F_PF | F_CF : a == b ? F_ZF : a < b ? F_CF : 0); }
static double fround87(Cpu *c, double v) { return rnd(v, c->fcw >> 10); }
static u16 fstatus(Cpu *c) { return (u16)((c->fsw & ~0x3800) | c->top << 11); }
#include "picosoft_x87.inc"
static void f_x87(Cpu *c, const Op *o) { /* cc: opcode & 7; reg: modrm.reg; rm: i; imm: whole modrm */
    u32 op = o->cc, k = o->reg;
    if (o->mem) {
        u64 a = ea(c, o);
        c->cur = o;
        if (op == 0 || op == 2 || op == 4 || op == 6) {
            double b;
            if (op == 0) { float t; memcpy(&t, (void *)a, 4); b = t; }
            else if (op == 4) memcpy(&b, (void *)a, 8);
            else b = op == 2 ? (double)(i32)rdmem(c, o, a, 4) : (double)(i16)rdmem(c, o, a, 2);
            if (k == 2 || k == 3) { fcom(c, st(c, 0)->v, b); if (k == 3) fpop(c); }
            else *st(c,0) = ext_arith(c,k,*st(c,0),(X87){.v=b});
            return;
        }
        switch (op << 4 | k) {
        case 0x10: { float t; memcpy(&t, (void *)a, 4); fpush(c, t); return; }
        case 0x12: case 0x13: { float t = (float)st(c, 0)->v; memcpy((void *)a, &t, 4); if (k == 3) fpop(c); return; }
        case 0x14: case 0x16: case 0x54: case 0x56:
            ext_env(c, (u8 *)a, k == 6, op == 5, o->sz); return;
        case 0x15: c->fcw = (u16)rdmem(c, o, a, 2); return;
        case 0x17: wrmem(c, o, a, 2, c->fcw); return;
        case 0x30: fpush(c, (double)(i32)rdmem(c, o, a, 4)); return;
        case 0x31: wrmem(c, o, a, 4, (u32)to32(st(c, 0)->v)); fpop(c); return;
        case 0x32: case 0x33: wrmem(c, o, a, 4, (u32)to32(fround87(c, st(c, 0)->v))); if (k == 3) fpop(c); return;
        case 0x35: {
            u8 t[10]; memcpy(t, (void *)a, 10); u64 m; u16 e; memcpy(&m, t, 8); memcpy(&e, t + 8, 2);
            fpush(c, f80_get(m, e)); X87 *s = st(c, 0); s->m = m; s->e = e; s->raw = 1; return;
        }
        case 0x37: { X87 *s = st(c, 0); u64 m = s->m; u16 e = s->e; if (!s->raw) f80_put(s->v, &m, &e); memcpy((void *)a, &m, 8); memcpy((void *)(a + 8), &e, 2); fpop(c); return; }
        case 0x50: { double t; memcpy(&t, (void *)a, 8); fpush(c, t); return; }
        case 0x51: wrmem(c, o, a, 8, (u64)to64(st(c, 0)->v)); fpop(c); return;
        case 0x52: case 0x53: memcpy((void *)a, &st(c, 0)->v, 8); if (k == 3) fpop(c); return;
        case 0x57: wrmem(c, o, a, 2, fstatus(c)); return;
        case 0x70: fpush(c, (double)(i16)rdmem(c, o, a, 2)); return;
        case 0x71: wrmem(c, o, a, 2, (u16)to16(st(c, 0)->v)); fpop(c); return;
        case 0x72: case 0x73: wrmem(c, o, a, 2, (u16)to16(fround87(c, st(c, 0)->v))); if (k == 3) fpop(c); return;
        case 0x74: {
            u8 digits[10]; memcpy(digits,(void *)a,10);
            u64 n = 0;
            for (int i = 8; i >= 0; i--) n = n*100 + (digits[i]>>4)*10 + (digits[i]&15);
            fpush(c,0); *st(c,0) = ext_int(n,digits[9]&128); return;
        }
        case 0x75: {
            i64 v = (i64)rdmem(c, o, a, 8);
            fpush(c,0); *st(c,0) = ext_int(v < 0 ? 0-(u64)v : (u64)v, v < 0); return;
        }
        case 0x76: {
            X87 v = ext_image(*st(c,0));
            u64 n = ext_magnitude(c,v);
            u8 digits[10] = {0};
            if (n >= 1000000000000000000ull) {
                c->fsw |= 1; digits[9] = digits[8] = 0xff; digits[7] = 0xc0;
            } else {
                for (int i = 0; i < 9; i++, n /= 100) digits[i] = ((n/10%10)<<4) | (n%10);
                digits[9] = (v.e>>8)&128;
            }
            memcpy((void *)a,digits,10); fpop(c); return;
        }
        case 0x77: {
            X87 *s = st(c, 0);
            i64 v = INT64_MIN;
            int x = (s->e & 0x7fff) - 16383;
            if (s->raw && x >= 0 && x < 63 && !(s->m << (x + 1))) { u64 m = s->m >> (63 - x); v = s->e & 0x8000 ? (i64)(0 - m) : (i64)m; }
            else v = to64(fround87(c, s->v));
            wrmem(c, o, a, 8, (u64)v); fpop(c); return;
        }
        }
        fault(c, o, 0xC000001D);
    }
    u32 i = o->rm & 7, all = op << 8 | (u32)o->imm;
    double a = st(c, 0)->v, b = st(c, i)->v;
    if (op == 0) { if (k == 2 || k == 3) { fcom(c, a, b); if (k == 3) fpop(c); } else *st(c,0) = ext_arith(c,k,*st(c,0),*st(c,i)); return; }
    if ((op == 4 || op == 6) && k != 2 && k != 3) {
        *st(c,i) = ext_arith(c,k,*st(c,0),*st(c,i)); if (op == 6) fpop(c); return;
    }
    switch (all) {
    case 0x1E0: { X87 *s = st(c, 0); s->v = -s->v; s->e ^= 0x8000; return; }
    case 0x1E1: { X87 *s = st(c, 0); s->v = fabs(s->v); s->e &= 0x7fff; return; }
    case 0x1E4: fcom(c, a, 0); return;
    case 0x1E5: { u16 f = isnan(a) ? 0x0100 : isinf(a) ? 0x0500 : a == 0 ? 0x4000 : 0x0400; if (!(c->ftag >> c->top & 1)) f = 0x4100; c->fsw = (u16)((c->fsw & ~0x4700) | f | (signbit(a) ? 0x200 : 0)); return; }
    case 0x1E8: fpush(c, 1.0); return;
    case 0x1E9: fpush(c, 3.3219280948873623479); return;
    case 0x1EA: fpush(c, 1.4426950408889634074); return;
    case 0x1EB: fpush(c, 3.1415926535897932385); return;
    case 0x1EC: fpush(c, 0.30102999566398119521); return;
    case 0x1ED: fpush(c, 0.69314718055994530942); return;
    case 0x1EE: fpush(c, 0.0); return;
    case 0x1F0: fset(c, 0, expm1(a * 0.69314718055994530942)); return;
    case 0x1F1: { double y = st(c, 1)->v; fset(c, 1, y * log2(a)); fpop(c); return; }
    case 0x1F2: fset(c, 0, tan(a)); fpush(c, 1.0); c->fsw &= (u16)~0x400; return;
    case 0x1F3: { double y = st(c, 1)->v; fset(c, 1, atan2(y, a)); fpop(c); return; }
    case 0x1F4: if (a == 0) { fset(c, 0, -INFINITY); fpush(c, a); } else { int x; double m = frexp(a, &x); fset(c, 0, x - 1); fpush(c, m * 2); } return;
    case 0x1F5: case 0x1F8: {
        double d = st(c, 1)->v; int q = 0;
        double r = all == 0x1F5 ? remquo(a, d, &q) : fmod(a, d);
        if (all == 0x1F8) q = (int)fmod(trunc(a / d), 8);
        u32 uq = (u32)(q < 0 ? -q : q);
        fset(c, 0, r);
        c->fsw = (u16)((c->fsw & ~0x4700) | (uq & 1 ? 0x200 : 0) | (uq & 2 ? 0x4000 : 0) | (uq & 4 ? 0x100 : 0));
        return;
    }
    case 0x1F6: c->top = (c->top - 1) & 7; return;
    case 0x1F7: c->top = (c->top + 1) & 7; return;
    case 0x1F9: { double y = st(c, 1)->v; fset(c, 1, y * log1p(a) * 1.4426950408889634074); fpop(c); return; }
    case 0x1FA: fset(c, 0, x_sqrtd(a, a)); return;
    case 0x1FB: fset(c, 0, sin(a)); fpush(c, cos(a)); c->fsw &= (u16)~0x400; return;
    case 0x1FC: fset(c, 0, fround87(c, a)); return;
    case 0x1FD: { double n = trunc(st(c, 1)->v); fset(c, 0, n > 40000 ? a * INFINITY : n < -40000 ? a * 0.0 : ldexp(a, (int)n)); return; }
    case 0x1FE: fset(c, 0, sin(a)); c->fsw &= (u16)~0x400; return;
    case 0x1FF: fset(c, 0, cos(a)); c->fsw &= (u16)~0x400; return;
    case 0x1D0: return;
    case 0x2E9: fcom(c, a, st(c, 1)->v); fpop(c); fpop(c); return;
    case 0x3E2: c->fsw &= 0x7f00; return;
    case 0x3E3: c->fcw = 0x37f; c->fsw = 0; c->top = 0; c->ftag = 0; return;
    case 0x6D9: fcom(c, a, st(c, 1)->v); fpop(c); fpop(c); return;
    case 0x7E0: setr(c, RAX, 2, fstatus(c)); return;
    }
    if (op == 1 && k == 0) { X87 t = *st(c, i); fpush(c, 0); *st(c, 0) = t; return; }
    if (op == 1 && k == 1) { X87 t = *st(c, i); *st(c, i) = *st(c, 0); *st(c, 0) = t; return; }
    if (op == 2 || (op == 3 && k < 4)) {
        bool v = k == 0 ? get_cf(c) : k == 1 ? get_zf(c) : k == 2 ? get_cf(c) || get_zf(c) : get_pf(c);
        if (v != (op == 3)) *st(c, 0) = *st(c, i);
        return;
    }
    if (op == 3 && (k == 5 || k == 6)) { fcomi(c, a, b); return; }
    if (op == 7 && (k == 5 || k == 6)) { fcomi(c, a, b); fpop(c); return; }
    if (op == 5 && k == 0) { c->ftag &= (u8)~(1u << ((c->top + i) & 7)); return; }
    if (op == 5 && (k == 2 || k == 3)) { *st(c, i) = *st(c, 0); if (k == 3) fpop(c); return; }
    if (op == 5 && (k == 4 || k == 5)) { fcom(c, a, b); if (k == 5) fpop(c); return; }
    fault(c, o, 0xC000001D);
}
static void f_grp15(Cpu *c, const Op *o) { /* cc: 0 fxsave, 1 fxrstor, 2 ldmxcsr, 3 stmxcsr */
    u64 a = ea(c, o);
    c->cur = o;
    if (o->cc == 2) { set_mxcsr(c, (u32)rdmem(c, o, a, 4)); return; }
    if (o->cc == 3) { wrmem(c, o, a, 4, c->mxcsr); return; }
    u8 *p = (u8 *)a;
    if (o->cc == 0) {
        memset(p, 0, 416);
        u16 sw = fstatus(c);
        memcpy(p, &c->fcw, 2); memcpy(p + 2, &sw, 2); p[4] = c->ftag; memcpy(p + 24, &c->mxcsr, 4);
        for (u32 i = 0; i < 8; i++) { X87 *s = st(c, i); u64 m = s->m; u16 e = s->e; if (!s->raw) f80_put(s->v, &m, &e); memcpy(p + 32 + 16 * i, &m, 8); memcpy(p + 40 + 16 * i, &e, 2); }
        memcpy(p + 160, c->x, 256);
    } else {
        u16 sw; u32 mx;
        memcpy(&c->fcw, p, 2); memcpy(&sw, p + 2, 2); c->fsw = sw; c->top = sw >> 11 & 7; c->ftag = p[4]; memcpy(&mx, p + 24, 4); set_mxcsr(c, mx);
        for (u32 i = 0; i < 8; i++) { X87 *s = st(c, i); memcpy(&s->m, p + 32 + 16 * i, 8); memcpy(&s->e, p + 40 + 16 * i, 2); s->v = f80_get(s->m, s->e); s->raw = 1; }
        memcpy(c->x, p + 160, 256);
    }
}
static void f_trap(Cpu *c, const Op *o) { fault(c, o, (u32)o->imm); }

/* ---- operation list: the enum and the label table come from the same names ---- */
#define SZ(X, n) X(n##1) X(n##2) X(n##4) X(n##8)
#define FORMS(X, n) SZ(X, n##_RR) SZ(X, n##_RM) SZ(X, n##_MR) SZ(X, n##_RI) SZ(X, n##_MI)
#define CCS(X, n) X(n##0) X(n##1) X(n##2) X(n##3) X(n##4) X(n##5) X(n##6) X(n##7) X(n##8) X(n##9) X(n##10) X(n##11) X(n##12) X(n##13) X(n##14) X(n##15)
#define FPS(X, n) X(n##SD_RR) X(n##SD_RM) X(n##SS_RR) X(n##SS_RM)
#define OPLIST(X) \
    FORMS(X, ADD) FORMS(X, OR) FORMS(X, ADC) FORMS(X, SBB) FORMS(X, AND) FORMS(X, SUB) FORMS(X, XOR) FORMS(X, CMP) FORMS(X, TEST) FORMS(X, MOV) \
    X(LEA2) X(LEA4) X(LEA8) X(ZX1_R) X(ZX1_M) X(ZX2_R) X(ZX2_M) X(SX14_R) X(SX14_M) X(SX18_R) X(SX18_M) X(SX24_R) X(SX24_M) X(SX28_R) X(SX28_M) X(SX48_R) X(SX48_M) \
    SZ(X, INC) SZ(X, DEC) X(SHL4) X(SHL8) X(SHR4) X(SHR8) X(SAR4) X(SAR8) \
    X(IMUL_RR4) X(IMUL_RR8) X(IMUL_RM4) X(IMUL_RM8) X(IMUL_RI4) X(IMUL_RI8) \
    X(PUSH_R) X(PUSH_I) X(POP_R) X(CMOV_RR4) X(CMOV_RR8) X(CMOV_RM4) X(CMOV_RM8) X(SETCC_R) X(SETCC_M) \
    X(JMP) X(CALL) X(CALL_R) X(CALL_M) X(JMP_R) X(JMP_M) X(RET) X(RETI) X(JLOOP) \
    CCS(X, JCC_) CCS(X, CJRR4_) CCS(X, CJRR8_) CCS(X, CJRI4_) CCS(X, CJRI8_) CCS(X, TJRR4_) CCS(X, TJRR8_) CCS(X, TJRI4_) CCS(X, TJRI8_) \
    X(MOVX_RR) X(MOVX_RM) X(MOVX_MR) X(MOVQX_RM) X(MOVQX_MR) X(MOVDX_RM) X(MOVDX_MR) \
    FPS(X, FADD) FPS(X, FMUL) FPS(X, FSUB) FPS(X, FDIV) X(PXOR_RR) \
    X(SSE_RR) X(SSE_RM16) X(SSE_RM8) X(SSE_RM4) X(SSE_RM2) X(SSE_IMM) \
    X(HOT) X(EA32) X(FN) X(NOP) X(THUNK) X(HOSTRET)
#define ENUM(n) OP_##n,
enum { OPLIST(ENUM) OP_COUNT };
#undef ENUM
static const void *const *g_labels;
static Block *find(Cpu *c, u64 rip);
static ApiFn ps_thunk_target(u64 addr);
#define TABN 32768
#define HASH(rip) (((rip) ^ (rip) >> 15) & (TABN - 1))
#define L1N 2048
#define L1HASH(rip) (((rip) ^ (rip) >> 11) & (L1N - 1))

#include "picosoft_jit.inc"

/* Runs guest code from c->rip until it returns to the host. */
static __attribute__((noinline)) void interp(Cpu *c) {
#define LABEL(n) &&L_##n,
    static const void *const labels[] = {OPLIST(LABEL)};
#undef LABEL
    if (!c) { g_labels = labels; return; }
    /* The address model is fixed for the entire process. Keep the bias
     * live across handler calls rather than fetching it on each branch. */
    const u64 bias = ps_bias;
    u64 *const r = c->r;
    Xmm *const x = c->x;
    const Op *o;
#define L(n) L_##n
#define DISPATCH goto *o->h
#define NEXT do { o++; DISPATCH; } while (0)
#define GO(link, addr) do { \
        if (PS_UNLIKELY(c->gen != atomic_load_explicit(&g_gen, memory_order_relaxed))) { c->rip = o->addr; goto lookup; } \
        i32 delta_ = __atomic_load_n(&o->link, __ATOMIC_ACQUIRE); \
        if (PS_LIKELY(delta_)) { o = (const Op *)((const u8 *)o + delta_); } \
        else { \
            u32 pid_ = c->pool_id; c->cur = o; const Op *dest_ = find(c, o->addr)->ops; \
            if (pid_ == c->pool_id) __atomic_store_n((i32 *)&o->link, (i32)((const u8 *)dest_ - (const u8 *)o), __ATOMIC_RELEASE); \
            o = dest_; \
        } \
        DISPATCH; } while (0)
#define GR1(n) (((u8 *)r)[n])
#define GR2(n) ((u16)r[n])
#define GR4(n) ((u32)r[n])
#define GR8(n) (r[n])
#define PR1(n, v) (((u8 *)r)[n] = (u8)(v))
#define PR2(n, v) (r[n] = (r[n] & ~0xffffull) | (u16)(v))
#define PR4(n, v) (r[n] = (u32)(v))
#define PR8(n, v) (r[n] = (u64)(v))
#define FLAGS(K, lg) c->cca = a; c->ccb = b; c->ccr = v; c->cck = KIND(K, lg)
#define DO_ADD(T, lg) v = (T)(a + b); FLAGS(K_ADD, lg)
#define DO_SUB(T, lg) v = (T)(a - b); FLAGS(K_SUB, lg)
#define DO_CMP(T, lg) DO_SUB(T, lg)
#define DO_AND(T, lg) v = (T)(a & b); c->ccr = v; c->cck = KIND(K_LOGIC, lg)
#define DO_TEST(T, lg) DO_AND(T, lg)
#define DO_OR(T, lg) v = (T)(a | b); c->ccr = v; c->cck = KIND(K_LOGIC, lg)
#define DO_XOR(T, lg) v = (T)(a ^ b); c->ccr = v; c->cck = KIND(K_LOGIC, lg)
#define DO_ADC(T, lg) { bool cf = get_cf(c); v = (T)(a + b + cf); set_rco(c, v, cf ? v <= a : v < a, (T)((a ^ v) & (b ^ v)) >> (sizeof(T) * 8 - 1), lg); }
#define DO_SBB(T, lg) { bool cf = get_cf(c); v = (T)(a - b - cf); set_rco(c, v, cf ? a <= b : a < b, (T)((a ^ b) & (a ^ v)) >> (sizeof(T) * 8 - 1), lg); }
#define KEEP(x) x
#define DROP(x) (void)v
#define ALU1(N, S, T, lg, W) \
    L(N##_RR##S): { T a = GR##S(o->reg), b = GR##S(o->rm), v; DO_##N(T, lg); W(PR##S(o->reg, v)); NEXT; } \
    L(N##_RM##S): { T b = (T)rdmem(c, o, ea(c, o), S), a = GR##S(o->reg), v; DO_##N(T, lg); W(PR##S(o->reg, v)); NEXT; } \
    L(N##_MR##S): { u64 at = ea(c, o); T a = (T)rdmem(c, o, at, S), b = GR##S(o->reg), v; DO_##N(T, lg); W(wrmem(c, o, at, S, v)); (void)at; NEXT; } \
    L(N##_RI##S): { T a = GR##S(o->reg), b = (T)o->imm, v; DO_##N(T, lg); W(PR##S(o->reg, v)); NEXT; } \
    L(N##_MI##S): { u64 at = ea(c, o); T a = (T)rdmem(c, o, at, S), b = (T)o->imm, v; DO_##N(T, lg); W(wrmem(c, o, at, S, v)); (void)at; NEXT; }
#define ALU(N, W) ALU1(N, 1, u8, 0, W) ALU1(N, 2, u16, 1, W) ALU1(N, 4, u32, 2, W) ALU1(N, 8, u64, 3, W)
#define MOVS(S) \
    L(MOV_RR##S): PR##S(o->reg, GR##S(o->rm)); NEXT; \
    L(MOV_RM##S): { u64 v = rdmem(c, o, ea(c, o), S); PR##S(o->reg, v); NEXT; } \
    L(MOV_MR##S): wrmem(c, o, ea(c, o), S, GR##S(o->reg)); NEXT; \
    L(MOV_RI##S): PR##S(o->reg, o->imm); NEXT; \
    L(MOV_MI##S): wrmem(c, o, ea(c, o), S, o->imm); NEXT; \
    L(INC##S): { u64 cf = get_cf(c); PR##S(o->reg, GR##S(o->reg) + 1); c->ccr = GR##S(o->reg); c->ccb = cf; c->cck = KIND(K_INC, __builtin_ctz(S)); NEXT; } \
    L(DEC##S): { u64 cf = get_cf(c); PR##S(o->reg, GR##S(o->reg) - 1); c->ccr = GR##S(o->reg); c->ccb = cf; c->cck = KIND(K_DEC, __builtin_ctz(S)); NEXT; }
/* Condition cc after comparing a with b (v = a - b). */
#define C_0(T, S) get_of(c)
#define C_1(T, S) !get_of(c)
#define C_2(T, S) a < b
#define C_3(T, S) a >= b
#define C_4(T, S) a == b
#define C_5(T, S) a != b
#define C_6(T, S) a <= b
#define C_7(T, S) a > b
#define C_8(T, S) (S)(T)(a - b) < 0
#define C_9(T, S) (S)(T)(a - b) >= 0
#define C_10(T, S) get_pf(c)
#define C_11(T, S) !get_pf(c)
#define C_12(T, S) (S)a < (S)b
#define C_13(T, S) (S)a >= (S)b
#define C_14(T, S) (S)a <= (S)b
#define C_15(T, S) (S)a > (S)b
#define TAKE(t) do { if (t) GO(l0, tgt); else GO(l1, nxt); } while (0)
#define CJ1(n) \
    L(JCC_##n): TAKE(cond(c, n)); \
    L(CJRR4_##n): { u32 a = GR4(o->reg), b = GR4(o->rm), v = a - b; FLAGS(K_SUB, 2); TAKE(C_##n(u32, i32)); } \
    L(CJRR8_##n): { u64 a = GR8(o->reg), b = GR8(o->rm), v = a - b; FLAGS(K_SUB, 3); TAKE(C_##n(u64, i64)); } \
    L(CJRI4_##n): { u32 a = GR4(o->reg), b = (u32)o->imm, v = a - b; FLAGS(K_SUB, 2); TAKE(C_##n(u32, i32)); } \
    L(CJRI8_##n): { u64 a = GR8(o->reg), b = o->imm, v = a - b; FLAGS(K_SUB, 3); TAKE(C_##n(u64, i64)); } \
    L(TJRR4_##n): { u32 a = GR4(o->reg) & GR4(o->rm), b = 0; c->ccr = a; c->cck = KIND(K_LOGIC, 2); (void)b; TAKE(C_##n(u32, i32)); } \
    L(TJRR8_##n): { u64 a = GR8(o->reg) & GR8(o->rm), b = 0; c->ccr = a; c->cck = KIND(K_LOGIC, 3); (void)b; TAKE(C_##n(u64, i64)); } \
    L(TJRI4_##n): { u32 a = GR4(o->reg) & (u32)o->imm, b = 0; c->ccr = a; c->cck = KIND(K_LOGIC, 2); (void)b; TAKE(C_##n(u32, i32)); } \
    L(TJRI8_##n): { u64 a = GR8(o->reg) & o->imm, b = 0; c->ccr = a; c->cck = KIND(K_LOGIC, 3); (void)b; TAKE(C_##n(u64, i64)); }
#define SHIFT1(S, T, ST, lg) \
    L(SHL##S): { u32 n = (u32)o->imm; T a = GR##S(o->reg), v = a << n; bool cf = a >> (S * 8 - n) & 1; set_rco(c, v, cf, (bool)(v >> (S * 8 - 1)) ^ cf, lg); PR##S(o->reg, v); NEXT; } \
    L(SHR##S): { u32 n = (u32)o->imm; T a = GR##S(o->reg), v = a >> n; set_rco(c, v, a >> (n - 1) & 1, a >> (S * 8 - 1), lg); PR##S(o->reg, v); NEXT; } \
    L(SAR##S): { u32 n = (u32)o->imm; ST a = (ST)GR##S(o->reg), v = a >> n; set_rco(c, (T)v, a >> (n - 1) & 1, false, lg); PR##S(o->reg, v); NEXT; }
#define FPOP(N, F) \
    L(N##SD_RR): x[o->reg].f[0] = fp_d(F##d(fp_d(x[o->reg].f[0],c->mxcsr&64), fp_d(x[o->rm].f[0],c->mxcsr&64)),c->mxcsr&0x8000); NEXT; \
    L(N##SD_RM): { u64 t = rdmem(c, o, ea(c, o), 8); double d; memcpy(&d, &t, 8); x[o->reg].f[0] = fp_d(F##d(fp_d(x[o->reg].f[0],c->mxcsr&64), fp_d(d,c->mxcsr&64)),c->mxcsr&0x8000); NEXT; } \
    L(N##SS_RR): x[o->reg].s[0] = fp_f(F##f(fp_f(x[o->reg].s[0],c->mxcsr&64), fp_f(x[o->rm].s[0],c->mxcsr&64)),c->mxcsr&0x8000); NEXT; \
    L(N##SS_RM): { u32 t = (u32)rdmem(c, o, ea(c, o), 4); float d; memcpy(&d, &t, 4); x[o->reg].s[0] = fp_f(F##f(fp_f(x[o->reg].s[0],c->mxcsr&64), fp_f(d,c->mxcsr&64)),c->mxcsr&0x8000); NEXT; }
#define SSEM(S) L(SSE_RM##S): { Xmm t; const Xmm *s = sse_src(c, o, &t, S); ((SseFn)o->fn)(&x[o->reg], s, (u32)o->imm, c); NEXT; }

lookup: {
        u64 rip = c->rip = bias ? bias + (u32)c->rip : c->rip;
        Block *b = PS_LIKELY(c->gen == atomic_load_explicit(&g_gen, memory_order_relaxed)) ? c->tab[L1HASH(rip)] : NULL;
        if (PS_UNLIKELY(!b || b->rip != rip)) b = find(c, rip);
        o = b->ops;
        DISPATCH;
    }
    ALU(ADD, KEEP) ALU(OR, KEEP) ALU(ADC, KEEP) ALU(SBB, KEEP) ALU(AND, KEEP) ALU(SUB, KEEP) ALU(XOR, KEEP) ALU(CMP, DROP) ALU(TEST, DROP)
    MOVS(1) MOVS(2) MOVS(4) MOVS(8)
    L(LEA2): PR2(o->reg, ea(c, o)); NEXT;
    L(LEA4): PR4(o->reg, ea(c, o)); NEXT;
    L(LEA8): PR8(o->reg, ea(c, o)); NEXT;
    L(ZX1_R): r[o->reg] = GR1(o->rm); NEXT;
    L(ZX1_M): { u64 v = rdmem(c, o, ea(c, o), 1); r[o->reg] = v; NEXT; }
    L(ZX2_R): r[o->reg] = GR2(o->rm); NEXT;
    L(ZX2_M): { u64 v = rdmem(c, o, ea(c, o), 2); r[o->reg] = v; NEXT; }
    L(SX14_R): r[o->reg] = (u32)(i32)(i8)GR1(o->rm); NEXT;
    L(SX14_M): { u64 v = rdmem(c, o, ea(c, o), 1); r[o->reg] = (u32)(i32)(i8)v; NEXT; }
    L(SX18_R): r[o->reg] = (u64)(i64)(i8)GR1(o->rm); NEXT;
    L(SX18_M): { u64 v = rdmem(c, o, ea(c, o), 1); r[o->reg] = (u64)(i64)(i8)v; NEXT; }
    L(SX24_R): r[o->reg] = (u32)(i32)(i16)r[o->rm]; NEXT;
    L(SX24_M): { u64 v = rdmem(c, o, ea(c, o), 2); r[o->reg] = (u32)(i32)(i16)v; NEXT; }
    L(SX28_R): r[o->reg] = (u64)(i64)(i16)r[o->rm]; NEXT;
    L(SX28_M): { u64 v = rdmem(c, o, ea(c, o), 2); r[o->reg] = (u64)(i64)(i16)v; NEXT; }
    L(SX48_R): r[o->reg] = (u64)(i64)(i32)r[o->rm]; NEXT;
    L(SX48_M): { u64 v = rdmem(c, o, ea(c, o), 4); r[o->reg] = (u64)(i64)(i32)v; NEXT; }
    SHIFT1(4, u32, i32, 2) SHIFT1(8, u64, i64, 3)
#define IMUL4(DST, A, B) { i64 p = (i64)(i32)(A) * (i32)(B); bool big = p != (i32)p; r[DST] = (u32)p; set_rco(c, (u32)p, big, big, 2); }
#define IMUL8(DST, A, B) { i64 p; bool big = __builtin_mul_overflow((i64)(A), (i64)(B), &p); r[DST] = (u64)p; set_rco(c, (u64)p, big, big, 3); }
    L(IMUL_RR4): IMUL4(o->reg, r[o->reg], r[o->rm]) NEXT;
    L(IMUL_RR8): IMUL8(o->reg, r[o->reg], r[o->rm]) NEXT;
    L(IMUL_RM4): { u64 m = rdmem(c, o, ea(c, o), 4); IMUL4(o->reg, r[o->reg], m) NEXT; }
    L(IMUL_RM8): { u64 m = rdmem(c, o, ea(c, o), 8); IMUL8(o->reg, r[o->reg], m) NEXT; }
    L(IMUL_RI4): IMUL4(o->reg, r[o->rm], o->imm) NEXT;
    L(IMUL_RI8): IMUL8(o->reg, r[o->rm], o->imm) NEXT;
    L(PUSH_R): wrmem(c, o, r[RSP] - WORD, WORD, r[o->reg]); r[RSP] -= WORD; NEXT;
    L(PUSH_I): wrmem(c, o, r[RSP] - WORD, WORD, o->imm); r[RSP] -= WORD; NEXT;
    L(POP_R): { u64 v = rdmem(c, o, r[RSP], WORD); r[RSP] += WORD; r[o->reg] = v; NEXT; }
    L(CMOV_RR4): r[o->reg] = (u32)r[cond(c, o->cc) ? o->rm : o->reg]; NEXT;
    L(CMOV_RR8): if (cond(c, o->cc)) r[o->reg] = r[o->rm]; NEXT;
    L(CMOV_RM4): { u64 v = rdmem(c, o, ea(c, o), 4); r[o->reg] = cond(c, o->cc) ? v : (u32)r[o->reg]; NEXT; }
    L(CMOV_RM8): { u64 v = rdmem(c, o, ea(c, o), 8); if (cond(c, o->cc)) r[o->reg] = v; NEXT; }
    L(SETCC_R): PR1(o->rm, cond(c, o->cc)); NEXT;
    L(SETCC_M): wrmem(c, o, ea(c, o), 1, cond(c, o->cc)); NEXT;
    CJ1(0) CJ1(1) CJ1(2) CJ1(3) CJ1(4) CJ1(5) CJ1(6) CJ1(7) CJ1(8) CJ1(9) CJ1(10) CJ1(11) CJ1(12) CJ1(13) CJ1(14) CJ1(15)
    L(JMP): GO(l0, tgt);
    L(CALL): wrmem(c, o, r[RSP] - WORD, WORD, o->nxt); r[RSP] -= WORD; GO(l0, tgt);
    L(CALL_R): { u64 t = r[o->rm]; wrmem(c, o, r[RSP] - WORD, WORD, o->nxt); r[RSP] -= WORD; c->rip = t; goto lookup; }
    L(CALL_M): { u64 t = rdmem(c, o, ea(c, o), WORD); wrmem(c, o, r[RSP] - WORD, WORD, o->nxt); r[RSP] -= WORD; c->rip = t; goto lookup; }
    L(JMP_R): c->rip = r[o->rm]; c->cur = o; goto lookup;
    L(JMP_M): c->rip = rdmem(c, o, ea(c, o), WORD); goto lookup;
    L(RET): c->rip = rdmem(c, o, r[RSP], WORD); r[RSP] += WORD; goto lookup;
    L(RETI): c->rip = rdmem(c, o, r[RSP], WORD); r[RSP] += WORD + o->imm; goto lookup;
    L(JLOOP): { /* cc: 0 loopne, 1 loope, 2 loop, 3 jrcxz/jecxz */
        bool t;
        if (o->a32) {
            u32 cx = (u32)r[RCX];
            if (o->cc == 3) t = cx == 0;
            else { cx--; r[RCX] = cx; t = cx != 0 && (o->cc == 2 || get_zf(c) == (o->cc == 1)); }
        } else {
            if (o->cc == 3) t = r[RCX] == 0;
            else { r[RCX]--; t = r[RCX] != 0 && (o->cc == 2 || get_zf(c) == (o->cc == 1)); }
        }
        TAKE(t);
    }
    L(MOVX_RR): x[o->reg] = x[o->rm]; NEXT;
    L(MOVX_RM): { Xmm t; u64 a = ea(c, o); c->cur = o; memcpy(&t, (void *)a, 16); if (PS_UNLIKELY(c->multi)) FENCE_LD(); x[o->reg] = t; NEXT; }
    L(MOVX_MR): { u64 a = ea(c, o); c->cur = o; if (PS_UNLIKELY(c->multi)) FENCE_ST(); memcpy((void *)a, &x[o->reg], 16); NEXT; }
    L(MOVQX_RM): { u64 v = rdmem(c, o, ea(c, o), 8); x[o->reg].q[0] = v; x[o->reg].q[1] = 0; NEXT; }
    L(MOVQX_MR): wrmem(c, o, ea(c, o), 8, x[o->reg].q[0]); NEXT;
    L(MOVDX_RM): { u64 v = rdmem(c, o, ea(c, o), 4); x[o->reg].q[0] = v; x[o->reg].q[1] = 0; NEXT; }
    L(MOVDX_MR): wrmem(c, o, ea(c, o), 4, x[o->reg].d[0]); NEXT;
    FPOP(FADD, x_add) FPOP(FMUL, x_mul) FPOP(FSUB, x_sub) FPOP(FDIV, x_div)
    L(PXOR_RR): x[o->reg].q[0] ^= x[o->rm].q[0]; x[o->reg].q[1] ^= x[o->rm].q[1]; NEXT;
    L(SSE_RR): ((SseFn)o->fn)(&x[o->reg], &x[o->rm], (u32)o->imm, c); NEXT;
    SSEM(16) SSEM(8) SSEM(4) SSEM(2)
    L(SSE_IMM): { Xmm t; t.q[0] = o->imm; t.q[1] = 0; ((SseFn)o->fn)(&x[o->rm], &t, (u32)o->imm, c); NEXT; }
    L(HOT):
#if defined(__aarch64__)
        o = hot_loop(c, (Block *)(void *)(o-1));
        goto *g_labels[o->id];
#else
        __builtin_unreachable();
#endif
    L(EA32): r[REA] = (u32)(r[o->base] + (r[o->idx] << o->scale) + (u64)o->disp); NEXT;
    L(FN): ((OpFn)o->fn)(c, o); NEXT;
    L(NOP): NEXT;
    L(THUNK): {
        c->cur = o;
        if (c->mxcsr & 0x6000) fesetround(FE_TONEAREST);
        if (ps_bias) {
            u32 cleanup = 0;
            const char *name = ps_thunk_name(o->imm);
            u64 result;
            if (name) result = ps_api32(c, name, (ApiFn)o->fn, &cleanup);
            else {
                c->pop32 = 0;
                result = ((ApiFn)o->fn)(c);
                cleanup = c->pop32;
                c->pop32 = 0;
            }
            if (c->mxcsr & 0x6000) set_mxcsr(c,c->mxcsr);
            ps_drop_temps(c,c->frame->temp_floor);
            r[RAX] = (u32)result;
            c->rip = pop(c, o);
            r[RSP] += cleanup;
            goto lookup;
        }
        u64 v = ((ApiFn)o->fn)(c);
        if (c->mxcsr & 0x6000) set_mxcsr(c,c->mxcsr);
        ps_drop_temps(c,c->frame->temp_floor);
        r[RAX] = v;
        c->rip = *(u64 *)r[RSP];
        r[RSP] += 8;
        goto lookup;
    }
    L(HOSTRET): return;
}

/* ---- decoder ---- */
typedef struct Dec { const u8 *p; u64 bias; u8 rex, osz, f2, f3, lock, seg, a32, mod, riprel, m; } Dec;
static i64 imms(Dec *d, u32 sz) {
    switch (sz) {
    case 1: return *(const i8 *)d->p++;
    case 2: { i16 v; memcpy(&v, d->p, 2); d->p += 2; return v; }
    case 4: { i32 v; memcpy(&v, d->p, 4); d->p += 4; return v; }
    default: { i64 v; memcpy(&v, d->p, 8); d->p += 8; return v; }
    }
}
static void modrm(Dec *d, Op *o) {
    u8 m = *d->p++, rm = m & 7;
    d->m = m;
    d->mod = m >> 6;
    o->reg = (m >> 3 & 7) | (d->rex & 4) << 1;
    if (d->mod == 3) { o->mem = 0; o->rm = rm | (d->rex & 1) << 3; return; }
    o->mem = 1;
    o->seg = d->seg;
    if (rm == 4) {
        u8 s = *d->p++;
        u8 i = (s >> 3 & 7) | (d->rex & 2) << 2;
        o->idx = i == 4 ? RZERO : i;
        o->scale = s >> 6;
        if ((s & 7) == 5 && d->mod == 0) { o->base = RZERO; o->disp = imms(d, 4); }
        else o->base = (s & 7) | (d->rex & 1) << 3;
    } else if (rm == 5 && d->mod == 0) { d->riprel = !ps_bias; o->base = RZERO; o->disp = imms(d, 4); }
    else o->base = rm | (d->rex & 1) << 3;
    if (d->mod == 1) o->disp = imms(d, 1);
    else if (d->mod == 2) o->disp = imms(d, 4);
}
static u8 breg(const Dec *d, u8 n) { return d->rex || n < 4 ? n * 8 : (u8)((n - 4) * 8 + 1); }
static void bregs(const Dec *d, Op *o) { o->reg = breg(d, o->reg); if (!o->mem) o->rm = breg(d, o->rm); }
static void swap(Op *o) { u8 t = o->reg; o->reg = o->rm; o->rm = t; }
static void fn(Op *o, OpFn f) { o->id = OP_FN; o->fn = (void *)f; }
static void sse(Op *o, SseFn f, u32 sz) { o->id = !o->mem ? OP_SSE_RR : sz == 16 ? OP_SSE_RM16 : sz == 8 ? OP_SSE_RM8 : sz == 4 ? OP_SSE_RM4 : OP_SSE_RM2; o->fn = (void *)f; }
static void trap(Op *o, u32 code) { o->mem = 0; o->imm = code; fn(o, f_trap); }

static const SseFn sse66[256] = { /* 66 0F xx, 16-byte source */
    [0x60] = s_punpcklbw, [0x61] = s_punpcklwd, [0x62] = s_punpckldq, [0x63] = s_packsswb, [0x64] = s_pcmpgtb, [0x65] = s_pcmpgtw, [0x66] = s_pcmpgtd, [0x67] = s_packuswb,
    [0x68] = s_punpckhbw, [0x69] = s_punpckhwd, [0x6A] = s_punpckhdq, [0x6B] = s_packssdw, [0x6C] = s_punpcklqdq, [0x6D] = s_punpckhqdq,
    [0x74] = s_pcmpeqb, [0x75] = s_pcmpeqw, [0x76] = s_pcmpeqd, [0xD1] = s_psrlw, [0xD2] = s_psrld, [0xD3] = s_psrlq, [0xD4] = s_paddq, [0xD5] = s_pmullw,
    [0xD8] = s_psubusb, [0xD9] = s_psubusw, [0xDA] = s_pminub, [0xDB] = s_and, [0xDC] = s_paddusb, [0xDD] = s_paddusw, [0xDE] = s_pmaxub, [0xDF] = s_andn,
    [0xE0] = s_pavgb, [0xE1] = s_psraw, [0xE2] = s_psrad, [0xE3] = s_pavgw, [0xE4] = s_pmulhuw, [0xE5] = s_pmulhw, [0xE8] = s_psubsb, [0xE9] = s_psubsw,
    [0xEA] = s_pminsw, [0xEB] = s_or, [0xEC] = s_paddsb, [0xED] = s_paddsw, [0xEE] = s_pmaxsw, [0xEF] = s_xor, [0xF1] = s_psllw, [0xF2] = s_pslld, [0xF3] = s_psllq,
    [0xF4] = s_pmuludq, [0xF5] = s_pmaddwd, [0xF6] = s_psadbw, [0xF8] = s_psubb, [0xF9] = s_psubw, [0xFA] = s_psubd, [0xFB] = s_psubq, [0xFC] = s_paddb, [0xFD] = s_paddw, [0xFE] = s_paddd,
};
static const SseFn sse38[0x42] = {
    [0x00] = s_pshufb, [0x01] = s_phadd, [0x02] = s_phadd, [0x03] = s_phadd, [0x04] = s_pmaddubsw, [0x05] = s_phadd, [0x06] = s_phadd, [0x07] = s_phadd,
    [0x08] = s_psignb, [0x09] = s_psignw, [0x0A] = s_psignd, [0x0B] = s_pmulhrsw, [0x10] = s_pblendvb, [0x14] = s_blendvps, [0x15] = s_blendvpd, [0x17] = s_ptest,
    [0x1C] = s_pabsb, [0x1D] = s_pabsw, [0x1E] = s_pabsd, [0x20] = s_sxbw, [0x21] = s_sxbd, [0x22] = s_sxbq, [0x23] = s_sxwd, [0x24] = s_sxwq, [0x25] = s_sxdq,
    [0x28] = s_pmuldq, [0x29] = s_pcmpeqq, [0x2A] = s_mov, [0x2B] = s_packusdw, [0x30] = s_zxbw, [0x31] = s_zxbd, [0x32] = s_zxbq, [0x33] = s_zxwd, [0x34] = s_zxwq, [0x35] = s_zxdq,
    [0x37] = s_pcmpgtq, [0x38] = s_pminsb, [0x39] = s_pminsd, [0x3A] = s_pminuw, [0x3B] = s_pminud, [0x3C] = s_pmaxsb, [0x3D] = s_pmaxsd, [0x3E] = s_pmaxuw, [0x3F] = s_pmaxud,
    [0x40] = s_pmulld, [0x41] = s_phminposuw,
};
#define P4(a, b, cc, dd) {a, b, cc, dd}
static const SseFn sse5x[16][4] = { /* 0F 5x by prefix: none, 66, F3, F2 */
    [0x1] = P4(s_sqrtps, s_sqrtpd, s_sqrtss, s_sqrtsd), [0x2] = P4(s_rsqrtps, 0, s_rsqrtss, 0), [0x3] = P4(s_rcpps, 0, s_rcpss, 0),
    [0x4] = P4(s_and, s_and, 0, 0), [0x5] = P4(s_andn, s_andn, 0, 0), [0x6] = P4(s_or, s_or, 0, 0), [0x7] = P4(s_xor, s_xor, 0, 0),
    [0x8] = P4(s_addps, s_addpd, s_addss, s_addsd), [0x9] = P4(s_mulps, s_mulpd, s_mulss, s_mulsd), [0xA] = P4(s_ps2pd, s_pd2ps, s_ss2sd, s_sd2ss), [0xB] = P4(s_dq2ps, s_ps2dq, s_tps2dq, 0),
    [0xC] = P4(s_subps, s_subpd, s_subss, s_subsd), [0xD] = P4(s_minps, s_minpd, s_minss, s_minsd), [0xE] = P4(s_divps, s_divpd, s_divss, s_divsd), [0xF] = P4(s_maxps, s_maxpd, s_maxss, s_maxsd),
};

static void bad_op(Op *o) { trap(o, 0xC000001D); }

#include "picosoft_vex.inc"

/* 0F-prefixed instructions; returns true when the block ends. */
static bool decode_0f(Dec *d, Op *o, u32 sz) {
    u8 op = *d->p++;
    u32 pfx = d->f3 ? 2 : d->f2 ? 3 : d->osz ? 1 : 0;
    static const u8 srcsz[4] = {16, 16, 4, 8};
    if (op == 0x38) {
        op = *d->p++;
        modrm(d, o);
        if (op == 0xF0 || op == 0xF1) {
            if (d->f2) { o->sz = op == 0xF0 ? 1 : sz; if (op == 0xF0 && !o->mem) o->rm = breg(d, o->rm); fn(o, f_crc32); }
            else { o->sz = sz; o->cc = op & 1; fn(o, f_movbe); }
            return false;
        }
        if (pfx==1 && op>=0xdb && op<=0xdf) {o->cc=op; o->rep=2; o->imm=o->reg<<8; fn(o,crypto_op); return false;}
        if (op >= 0x42 || !sse38[op] || pfx != 1) { bad_op(o); return true; }
        static const u8 hadd[8] = {0, 1, 2, 3, 0, 5, 6, 7};
        if (op < 8) o->imm = hadd[op];
        static const u8 pm[6] = {8, 4, 2, 8, 4, 8};
        sse(o, sse38[op], (op & 0xEF) >= 0x20 && (op & 0xEF) <= 0x25 ? pm[op & 7] : 16);
        return false;
    }
    if (op == 0x3A) {
        op = *d->p++;
        modrm(d, o);
        o->imm = (u8)imms(d, 1);
        if (pfx != 1) { bad_op(o); return true; }
        switch (op) {
        case 0xdf: case 0x44: o->cc=op; o->rep=3; o->imm|=o->reg<<8; fn(o,crypto_op); return false;
        case 0x08: sse(o, s_roundps, 16); return false;
        case 0x09: sse(o, s_roundpd, 16); return false;
        case 0x0A: sse(o, s_roundss, 4); return false;
        case 0x0B: sse(o, s_roundsd, 8); return false;
        case 0x0C: sse(o, s_blendps, 16); return false;
        case 0x0D: sse(o, s_blendpd, 16); return false;
        case 0x0E: sse(o, s_pblendw, 16); return false;
        case 0x0F: sse(o, s_palignr, 16); return false;
        case 0x14: o->cc = 1; fn(o, f_pextr); return false;
        case 0x15: o->cc = 2; fn(o, f_pextr); return false;
        case 0x16: o->cc = d->rex & 8 ? 8 : 4; fn(o, f_pextr); return false;
        case 0x17: o->cc = 4; fn(o, f_pextr); return false;
        case 0x20: o->cc = 1; fn(o, f_pinsr); return false;
        case 0x21: if (o->mem) o->imm &= 0x3F; sse(o, s_insertps, 4); return false;
        case 0x22: o->cc = d->rex & 8 ? 8 : 4; fn(o, f_pinsr); return false;
        case 0x40: sse(o, s_dpps, 16); return false;
        case 0x41: sse(o, s_dppd, 16); return false;
        case 0x60: case 0x61: case 0x62: case 0x63: o->imm |= (u64)(op & 1) << 8 | (u64)(op & 2) << 8 | (u64)(d->rex & 8 ? 1 : 0) << 10; sse(o, s_pcmpstr, 16); return false;
        }
        bad_op(o);
        return true;
    }
    if (op >= 0x80 && op <= 0x8F) { i64 rel = imms(d, 4); o->tgt = ((u64)d->p + d->bias) + (u64)rel; o->nxt = ((u64)d->p + d->bias); o->id = OP_JCC_0 + (op & 15); return true; }
    if (op >= 0xC8 && op <= 0xCF) { o->rm = (op & 7) | (d->rex & 1) << 3; o->sz = sz; fn(o, f_bswap); return false; }
    switch (op) {
    case 0x05: case 0x0B: case 0x34: trap(o, 0xC000001D); return true;
    case 0x31: fn(o, f_rdtsc); return false;
    case 0xA2: fn(o, f_cpuid); return false;
    case 0x77: o->id = OP_NOP; return false;
    }
    modrm(d, o);
    o->sz = sz;
    if (op >= 0x40 && op <= 0x4F) {
        o->cc = op & 15;
        if (sz == 2) fn(o, f_cmov16); else o->id = (o->mem ? OP_CMOV_RM4 : OP_CMOV_RR4) + (sz == 8);
        return false;
    }
    if (op >= 0x90 && op <= 0x9F) { o->cc = op & 15; if (!o->mem) o->rm = breg(d, o->rm); o->id = o->mem ? OP_SETCC_M : OP_SETCC_R; return false; }
    if (op >= 0x51 && op <= 0x5F) {
        SseFn f = sse5x[op & 15][pfx];
        if (!f) { bad_op(o); return true; }
        u32 s = op == 0x5A ? (pfx == 0 ? 8 : srcsz[pfx]) : op == 0x5B ? 16 : srcsz[pfx];
        sse(o, f, s);
        int k = op == 0x58 ? 0 : op == 0x59 ? 1 : op == 0x5C ? 2 : op == 0x5E ? 3 : -1;
        if (k >= 0 && pfx >= 2) o->id = (u16)(OP_FADDSD_RR + 4 * k + (pfx == 2 ? 2 : 0) + o->mem);
        if (op == 0x57 && !o->mem) o->id = OP_PXOR_RR;
        return false;
    }
    if (sse66[op] && pfx == 1) { sse(o, sse66[op], 16); if (op == 0xEF && !o->mem) o->id = OP_PXOR_RR; return false; }
    switch (op) {
    case 0x01: if (d->m == 0xF9) { o->cc = 1; o->mem = 0; fn(o, f_rdtsc); return false; } break;
    case 0x0D: case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: o->id = OP_NOP; o->mem = 0; return false;
    case 0x10: case 0x11: case 0x28: case 0x29: case 0x6F: case 0x7F: {
        bool store = op == 0x11 || op == 0x29 || op == 0x7F;
        if (op >= 0x6F && pfx != 1 && pfx != 2) break;
        if (op < 0x12 && pfx >= 2) {
            if (!o->mem) { if (store) swap(o); sse(o, pfx == 2 ? s_movss : s_movsd, 16); }
            else o->id = pfx == 2 ? (store ? OP_MOVDX_MR : OP_MOVDX_RM) : (store ? OP_MOVQX_MR : OP_MOVQX_RM);
            return false;
        }
        if (!o->mem) { if (store) swap(o); o->id = OP_MOVX_RR; } else o->id = store ? OP_MOVX_MR : OP_MOVX_RM;
        return false;
    }
    case 0x12:
        if (pfx == 3) sse(o, s_movddup, 8); else if (pfx == 2) sse(o, s_movsldup, 16);
        else if (!o->mem) sse(o, s_movhlps, 16); else fn(o, f_movlp);
        return false;
    case 0x16: if (pfx == 2) sse(o, s_movshdup, 16); else if (!o->mem) sse(o, s_movlhps, 16); else fn(o, f_movhp); return false;
    case 0x13: case 0x17: o->cc = op == 0x17 ? 8 : 0; o->rep = 8; fn(o, f_sse_store); return false;
    case 0x14: sse(o, pfx ? s_punpcklqdq : s_punpckldq, 16); return false;
    case 0x15: sse(o, pfx ? s_punpckhqdq : s_punpckhdq, 16); return false;
    case 0x2A: if (pfx < 2) break; o->sz = d->rex & 8 ? 8 : 4; o->cc = pfx == 2; fn(o, f_si2f); return false;
    case 0x2B: case 0xE7: o->id = OP_MOVX_MR; return false;
    case 0x2C: case 0x2D: if (pfx < 2) break; o->sz = d->rex & 8 ? 8 : 4; o->cc = (pfx == 2) | (op & 1) << 1; fn(o, f_f2si); return false;
    case 0x2E: case 0x2F: sse(o, pfx ? s_ucomisd : s_ucomiss, pfx ? 8 : 4); return false;
    case 0x50: o->cc = pfx == 0; fn(o, f_movmsk); return false;
    case 0xD7: if (pfx != 1) break; o->cc = 2; fn(o, f_movmsk); return false;
    case 0x6E: if (pfx != 1) break; o->sz = d->rex & 8 ? 8 : 4; fn(o, f_movd_to); return false;
    case 0x7E:
        if (pfx == 2) { if (o->mem) o->id = OP_MOVQX_RM; else sse(o, s_movq, 8); return false; }
        if (pfx != 1) break;
        o->sz = d->rex & 8 ? 8 : 4; fn(o, f_movd_from); return false;
    case 0xD6: if (pfx != 1) break; if (o->mem) o->id = OP_MOVQX_MR; else { swap(o); sse(o, s_movq, 8); } return false;
    case 0x70: o->imm = (u8)imms(d, 1); if (!pfx) break; sse(o, pfx == 1 ? s_pshufd : pfx == 2 ? s_pshufhw : s_pshuflw, 16); return false;
    case 0x71: case 0x72: case 0x73: {
        static const SseFn sh[3][8] = {{0, 0, s_psrlw, 0, s_psraw, 0, s_psllw, 0}, {0, 0, s_psrld, 0, s_psrad, 0, s_pslld, 0}, {0, 0, s_psrlq, s_psrldq, 0, 0, s_psllq, s_pslldq}};
        SseFn f = sh[op - 0x71][o->reg & 7];
        o->imm = (u8)imms(d, 1);
        if (!f || pfx != 1 || o->mem) break;
        o->id = OP_SSE_IMM; o->fn = (void *)f;
        return false;
    }
    case 0x7C: if (pfx != 1 && pfx != 3) break; sse(o, pfx == 1 ? s_haddpd : s_haddps, 16); return false;
    case 0x7D: if (pfx != 1 && pfx != 3) break; sse(o, pfx == 1 ? s_hsubpd : s_hsubps, 16); return false;
    case 0xD0: if (pfx != 1 && pfx != 3) break; sse(o, pfx == 1 ? s_addsubpd : s_addsubps, 16); return false;
    case 0xE6: if (!pfx) break; sse(o, pfx == 1 ? s_tpd2dq : pfx == 2 ? s_dq2pd : s_pd2dq, pfx == 2 ? 8 : 16); return false;
    case 0xF0: if (pfx != 3) break; o->id = OP_MOVX_RM; return false;
    case 0xC2: { static const SseFn f[4] = {s_cmpps, s_cmppd, s_cmpss, s_cmpsd}; o->imm = (u8)imms(d, 1); sse(o, f[pfx], srcsz[pfx]); return false; }
    case 0xC3: o->id = (u16)(OP_MOV_MR1 + lg2(sz)); return false;
    case 0xC4: o->imm = (u8)imms(d, 1); if (pfx != 1) break; o->cc = 2; fn(o, f_pinsr); return false;
    case 0xC5: o->imm = (u8)imms(d, 1); if (pfx != 1) break; fn(o, f_pextrw); return false;
    case 0xC6: o->imm = (u8)imms(d, 1); sse(o, pfx ? s_shufpd : s_shufps, 16); return false;
    case 0xAF: if (sz == 2) fn(o, f_imul3); else o->id = (o->mem ? OP_IMUL_RM4 : OP_IMUL_RR4) + (sz == 8); return false;
    case 0xB6: case 0xBE: case 0xB7: case 0xBF: {
        bool sx = op & 8, w = op & 1;
        if (!w && !o->mem) o->rm = breg(d, o->rm);
        if (sz == 2) { o->cc = (sx ? 16 : 0) | (w ? 2 : 1); fn(o, f_movx); }
        else if (!sx) o->id = (w ? OP_ZX2_R : OP_ZX1_R) + o->mem;
        else o->id = (u16)((w ? OP_SX24_R : OP_SX14_R) + (sz == 8 ? 2 : 0) + o->mem);
        return false;
    }
    case 0xB8: if (!d->f3) break; o->cc = 4; fn(o, f_bitscan); return false;
    case 0xBC: case 0xBD: o->cc = (op & 1) + (d->f3 ? 2 : 0); fn(o, f_bitscan); return false;
    case 0xA3: case 0xAB: case 0xB3: case 0xBB: o->cc = op >> 3 & 3; o->lock = d->lock; fn(o, f_bt); return false;
    case 0xBA: o->imm = (u8)imms(d, 1); if ((o->reg & 7) < 4) break; o->cc = o->reg & 3; o->rep = 1; o->lock = d->lock; fn(o, f_bt); return false;
    case 0xA4: case 0xAC: o->imm = (u8)imms(d, 1); o->cc = op >> 3 & 1; fn(o, f_shd); return false;
    case 0xA5: case 0xAD: o->rep = 1; o->cc = op >> 3 & 1; fn(o, f_shd); return false;
    case 0xAE:
        if (!o->mem) { fn(o, f_fence); return false; }
        if ((o->reg & 7) < 4) { o->cc = o->reg & 7; fn(o, f_grp15); return false; }
        if ((o->reg & 7) == 7) { o->id = OP_NOP; return false; }
        break;
    case 0xB0: case 0xC0: o->sz = 1; bregs(d, o); fn(o, op == 0xB0 ? f_cmpxchg : f_xadd); return false;
    case 0xB1: case 0xC1: fn(o, op == 0xB1 ? f_cmpxchg : f_xadd); return false;
    case 0xC7: if (!o->mem && (o->reg & 7)==6 && !d->lock && !d->f3 && !d->f2) {fn(o,random_word); return false;} if ((o->reg & 7) != 1 || !o->mem) break; o->sz = d->rex & 8 ? 8 : 4; fn(o, f_cx16); return false;
    }
    bad_op(o);
    return true;
}

/* Decodes one instruction into *o; returns true when the block ends. */
static bool decode_one(Dec *d, Op *o) {
    const u8 *start = d->p;
    for (; d->p - start < 15; d->p++) {
        u8 b = *d->p;
        if (b == 0x66) d->osz = 1;
        else if (b == 0x67) d->a32 = 1;
        else if (b == 0xF0) d->lock = 1;
        else if (b == 0xF2) { d->f2 = 1; d->f3 = 0; }
        else if (b == 0xF3) { d->f3 = 1; d->f2 = 0; }
        else if (b == 0x65) d->seg = RGS;
        else if (b == 0x64) d->seg = RFS;
        else if (b != 0x2E && b != 0x36 && b != 0x3E && b != 0x26) break;
    }
    if (d->p - start >= 15) { bad_op(o); return true; }
    if (!ps_bias && (*d->p & 0xF0) == 0x40) d->rex = *d->p++;
    if (d->p - start >= 15) { bad_op(o); return true; }
    u8 op = *d->p++;
    u32 sz = d->rex & 8 ? 8 : d->osz ? 2 : 4, bsz = op & 1 ? sz : 1, izs = sz == 8 ? 4 : sz;
    if (op==0xc4 || op==0xc5) return decode_vex(d,o,op);
    if (op == 0x0F) return decode_0f(d, o, sz);
    if (op < 0x40 && (op & 7) < 6) {
        u32 k = op >> 3, base = OP_ADD_RR1 + k * 20;
        o->sz = bsz;
        if ((op & 7) >= 4) { o->reg = RAX; o->imm = (u64)imms(d, bsz == 1 ? 1 : izs); o->id = (u16)(base + 12 + lg2(bsz)); return false; }
        modrm(d, o);
        if (bsz == 1) bregs(d, o);
        if (d->lock) { if (!o->mem || (op & 2) || k == 7) { bad_op(o); return true; } o->cc = k; fn(o, f_lock_alu); return false; }
        if (!o->mem) { if (!(op & 2)) swap(o); o->id = (u16)(base + lg2(bsz)); }
        else o->id = (u16)(base + (op & 2 ? 4 : 8) + lg2(bsz));
        return false;
    }
    u8 lowr = (op & 7) | (d->rex & 1) << 3;
    switch (op) {
    case 0x40 ... 0x4f: o->reg = lowr; o->id = ((op & 8) ? OP_DEC1 : OP_INC1) + lg2(sz); return false;
    case 0x50 ... 0x57: if (d->osz) { o->sz = 2; o->rm = lowr; fn(o, f_pushm); } else { o->reg = lowr; o->id = OP_PUSH_R; } return false;
    case 0x58 ... 0x5F: if (d->osz) { o->sz = 2; o->rm = lowr; fn(o, f_popm); } else { o->reg = lowr; o->id = OP_POP_R; } return false;
    case 0x63: modrm(d, o); if (sz == 8) o->id = o->mem ? OP_SX48_M : OP_SX48_R; else if (sz == 2) o->id = o->mem ? OP_MOV_RM2 : OP_MOV_RR2; else o->id = o->mem ? OP_MOV_RM4 : OP_MOV_RR4; return false;
    case 0x68: case 0x6A: o->imm = (u64)imms(d, op == 0x6A ? 1 : d->osz ? 2 : 4); if (d->osz) { o->sz = 2; o->rep = 1; fn(o, f_pushm); } else o->id = OP_PUSH_I; return false;
    case 0x69: case 0x6B: modrm(d, o); o->sz = sz; o->imm = (u64)imms(d, op == 0x6B ? 1 : izs);
        if (o->mem || sz == 2) { o->rep = 1; fn(o, f_imul3); } else o->id = OP_IMUL_RI4 + (sz == 8);
        return false;
    case 0x70 ... 0x7F: { i64 rel = imms(d, 1); o->tgt = ((u64)d->p + d->bias) + (u64)rel; o->nxt = ((u64)d->p + d->bias); o->id = OP_JCC_0 + (op & 15); return true; }
    case 0x80: case 0x81: case 0x83: {
        modrm(d, o);
        u32 k = o->reg & 7;
        o->sz = bsz;
        if (bsz == 1 && !o->mem) o->rm = breg(d, o->rm);
        o->imm = (u64)imms(d, op == 0x81 ? izs : 1);
        if (d->lock) { if (!o->mem || k == 7) { bad_op(o); return true; } o->cc = k; o->rep = 1; fn(o, f_lock_alu); return false; }
        if (!o->mem) o->reg = o->rm;
        o->id = (u16)(OP_ADD_RR1 + k * 20 + (o->mem ? 16 : 12) + lg2(bsz));
        return false;
    }
    case 0x84: case 0x85: modrm(d, o); if (bsz == 1) bregs(d, o); o->id = (u16)((o->mem ? OP_TEST_RM1 : OP_TEST_RR1) + lg2(bsz)); return false;
    case 0x86: case 0x87: modrm(d, o); o->sz = bsz; if (bsz == 1) bregs(d, o); fn(o, f_xchg); return false;
    case 0x88: case 0x89: modrm(d, o); if (bsz == 1) bregs(d, o); if (!o->mem) { swap(o); o->id = (u16)(OP_MOV_RR1 + lg2(bsz)); } else o->id = (u16)(OP_MOV_MR1 + lg2(bsz)); return false;
    case 0x8A: case 0x8B: modrm(d, o); if (bsz == 1) bregs(d, o); o->id = (u16)((o->mem ? OP_MOV_RM1 : OP_MOV_RR1) + lg2(bsz)); return false;
    case 0x8D: modrm(d, o); if (!o->mem) break; o->seg = RZERO; o->id = sz == 2 ? OP_LEA2 : sz == 4 || d->a32 ? OP_LEA4 : OP_LEA8; if (d->a32) { d->a32 = 0; } return false;
    case 0x8F: modrm(d, o); o->sz = d->osz ? 2 : WORD; fn(o, f_popm); return false;
    case 0x90: if (!(d->rex & 1)) { o->id = OP_NOP; return false; } /* fall through */
    case 0x91 ... 0x97: o->reg = RAX; o->rm = lowr; o->sz = sz; fn(o, f_xchg); return false;
    case 0x98: o->sz = sz; fn(o, f_cbw); return false;
    case 0x99: o->sz = sz; fn(o, f_cwd); return false;
    case 0x9B: o->id = OP_NOP; return false;
    case 0x9C: fn(o, f_pushf); return false;
    case 0x9D: fn(o, f_popf); return false;
    case 0x9E: o->cc = 6; fn(o, f_flagop); return false;
    case 0x9F: o->cc = 5; fn(o, f_flagop); return false;
    case 0xA0: case 0xA1: case 0xA2: case 0xA3:
        o->mem = 1; o->base = RZERO; o->seg = d->seg; o->reg = RAX; o->disp = ps_bias || d->a32 ? (i64)(u32)imms(d, 4) : imms(d, 8); d->a32 = 0;
        o->id = (u16)((op & 2 ? OP_MOV_MR1 : OP_MOV_RM1) + lg2(bsz)); return false;
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        o->a32 = d->a32; d->a32 = 0;
        o->cc = op & 0xFE; o->sz = bsz; o->rep = d->f3 ? 3 : d->f2 ? 2 : 0; o->seg = d->seg; fn(o, f_string); return false;
    case 0xA8: case 0xA9: o->reg = RAX; o->imm = (u64)imms(d, bsz == 1 ? 1 : izs); o->id = (u16)(OP_TEST_RI1 + lg2(bsz)); return false;
    case 0xB0 ... 0xB7: o->reg = breg(d, lowr); o->imm = (u64)imms(d, 1); o->id = OP_MOV_RI1; return false;
    case 0xB8 ... 0xBF: o->reg = lowr; o->imm = (u64)imms(d, sz); o->id = (u16)(OP_MOV_RI1 + lg2(sz)); return false;
    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        modrm(d, o);
        o->sz = bsz;
        o->cc = o->reg & 7;
        if (o->cc == 6) o->cc = 4;
        if (bsz == 1 && !o->mem) o->rm = breg(d, o->rm);
        o->rep = op >= 0xD2;
        o->imm = op < 0xD0 ? (u8)imms(d, 1) : 1;
        u32 n = (u32)o->imm & (sz == 8 ? 63 : 31);
        if (!o->rep && !o->mem && bsz >= 4 && o->cc >= 4 && n) {
            o->reg = o->rm; o->imm = n;
            o->id = (o->cc == 4 ? OP_SHL4 : o->cc == 5 ? OP_SHR4 : OP_SAR4) + (bsz == 8);
        } else fn(o, f_shift);
        return false;
    }
    case 0xC2: o->imm = (u16)imms(d, 2); o->id = OP_RETI; return true;
    case 0xC3: o->id = OP_RET; return true;
    case 0xC6: case 0xC7: modrm(d, o); if (o->reg & 7) break; if (bsz == 1 && !o->mem) o->rm = breg(d, o->rm); o->imm = (u64)imms(d, bsz == 1 ? 1 : izs); if (!o->mem) o->reg = o->rm;
        o->id = (u16)((o->mem ? OP_MOV_MI1 : OP_MOV_RI1) + lg2(bsz)); return false;
    case 0xC8: o->imm = (u16)imms(d, 2); o->cc = *d->p++ & 31; o->sz = d->osz ? 2 : WORD; fn(o, f_enter); return false;
    case 0xC9: o->sz = d->osz ? 2 : WORD; fn(o, f_leave); return false;
    case 0xCC: trap(o, 0x80000003); return true;
    case 0xCD: trap(o, (u8)imms(d, 1) == 0x29 ? 0xC0000409 : 0xC0000005); return true;
    case 0xD7: o->seg = d->seg; fn(o, f_xlat); return false;
    case 0xD8 ... 0xDF: modrm(d, o); o->cc = op & 7; o->reg &= 7; if (!o->mem) o->rm &= 7; o->imm = d->m; o->sz = d->osz; fn(o, f_x87); return false;
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: { i64 rel = imms(d, 1); o->tgt = ((u64)d->p + d->bias) + (u64)rel; o->nxt = ((u64)d->p + d->bias); o->cc = op & 3; o->a32 = ps_bias || d->a32; d->a32 = 0; o->id = OP_JLOOP; return true; }
    case 0xE8: { i64 rel = imms(d, 4); o->tgt = ((u64)d->p + d->bias) + (u64)rel; o->nxt = ((u64)d->p + d->bias); o->id = OP_CALL; return true; }
    case 0xE9: case 0xEB: { i64 rel = imms(d, op == 0xEB ? 1 : 4); o->tgt = ((u64)d->p + d->bias) + (u64)rel; o->id = OP_JMP; return true; }
    case 0xF4: trap(o, 0xC0000096); return true;
    case 0xF5: o->cc = 4; fn(o, f_flagop); return false;
    case 0xF8: case 0xF9: o->cc = op & 1; fn(o, f_flagop); return false;
    case 0xFC: case 0xFD: o->cc = 2 + (op & 1); fn(o, f_flagop); return false;
    case 0xF6: case 0xF7:
        modrm(d, o);
        o->sz = bsz;
        o->cc = o->reg & 7;
        if (bsz == 1 && !o->mem) o->rm = breg(d, o->rm);
        if (o->cc < 2) { o->imm = (u64)imms(d, bsz == 1 ? 1 : izs); if (!o->mem) o->reg = o->rm; o->id = (u16)((o->mem ? OP_TEST_MI1 : OP_TEST_RI1) + lg2(bsz)); }
        else { o->lock = d->lock; fn(o, f_unary); }
        return false;
    case 0xFE: case 0xFF:
        modrm(d, o);
        o->cc = o->reg & 7;
        o->sz = bsz;
        if (o->cc < 2) {
            if (bsz == 1 && !o->mem) o->rm = breg(d, o->rm);
            if (o->mem) { o->lock = d->lock; fn(o, f_incdec); } else { o->reg = o->rm; o->id = (u16)((o->cc ? OP_DEC1 : OP_INC1) + lg2(bsz)); }
            return false;
        }
        if (op == 0xFE) break;
        o->nxt = ((u64)d->p + d->bias);
        if (o->cc == 2) { o->id = o->mem ? OP_CALL_M : OP_CALL_R; return true; }
        if (o->cc == 4) { o->id = o->mem ? OP_JMP_M : OP_JMP_R; return true; }
        if (o->cc == 6) { if (o->mem || d->osz) { o->sz = d->osz ? 2 : WORD; fn(o, f_pushm); } else { o->reg = o->rm; o->id = OP_PUSH_R; } return false; }
        break;
    }
    bad_op(o);
    return true;
}

#define ARENA_OPS (512u * 1024)
_Static_assert(sizeof(Op) == 64 && ARENA_OPS * sizeof(Op) < INT32_MAX, "pool links fit in 32 bits");
typedef struct CodePool {
    Block **tab;
    Op *arena, *at, *end;
    u32 gen, id;
    int refs;
} CodePool;
static CodePool *g_pool;
static u32 g_pool_id;
static void f_fetch_fault(Cpu *c, const Op *o) {
    c->cur = o;
    ps_throw(c, 0xc0000005, o->imm, 8);
}

static CodePool *pool_new(u32 gen) {
    CodePool *p = calloc(1, sizeof *p);
    if (!p) ps_fatal(1, "out of memory");
    p->tab = calloc(TABN, sizeof *p->tab);
    p->arena = mmap(NULL, ARENA_OPS * sizeof(Op), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (!p->tab || p->arena == MAP_FAILED) ps_fatal(1, "out of memory");
    p->at = p->arena;
    p->end = p->arena + ARENA_OPS;
    p->gen = gen;
    p->id = ++g_pool_id;
    p->refs = 1;
    return p;
}
static void pool_destroy(CodePool *p) {
    if (!p) return;
    munmap(p->arena, ARENA_OPS * sizeof(Op));
    free(p->tab);
    free(p);
}
static void *pool_retain(void *vp) {
    if (!vp) return NULL;
    CodePool *p = vp;
    pthread_mutex_lock(&g_cache_mu);
    p->refs++;
    pthread_mutex_unlock(&g_cache_mu);
    return p;
}
static void pool_release(void *vp) {
    if (!vp) return;
    CodePool *p = vp;
    pthread_mutex_lock(&g_cache_mu);
    bool dead = --p->refs == 0;
    pthread_mutex_unlock(&g_cache_mu);
    if (dead) pool_destroy(p);
}
void ps_code_changed(void) { atomic_fetch_add(&g_gen, 1); }

static Block *find(Cpu *c, u64 rip) {
    /* A new direct edge often targets code already visited through a
     * different branch. Avoid taking the decoder lock for an L1 hit. */
    Block *hit = c->tab[L1HASH(rip)];
    if (hit && hit->rip == rip && c->gen == atomic_load_explicit(&g_gen, memory_order_acquire)) return hit;
    pthread_mutex_lock(&g_cache_mu);
    g_tls_cache_locked = true;
    u32 gen = atomic_load_explicit(&g_gen, memory_order_acquire);
    if (!g_pool || g_pool->gen != gen || g_pool->at + 300 > g_pool->end) {
        CodePool *old = g_pool;
        g_pool = pool_new(gen);
        if (old && --old->refs == 0) pool_destroy(old);
    }
    if (c->pool != g_pool) {
        CodePool *old = c->pool;
        c->pool = g_pool;
        g_pool->refs++;
        c->gen = g_pool->gen;
        c->pool_id = g_pool->id;
        memset(c->tab, 0, L1N * sizeof *c->tab);
        if (old && --old->refs == 0) pool_destroy(old);
    }
    CodePool *pool = g_pool;
    Block **head = &pool->tab[HASH(rip)];
    for (Block *b = *head; b; b = b->next) {
        if (b->rip == rip) {
            g_tls_cache_locked = false;
            pthread_mutex_unlock(&g_cache_mu);
            c->tab[L1HASH(rip)] = b;
            return b;
        }
    }
    _Static_assert(sizeof(Block) <= sizeof(Op), "a block header takes one slot");
    Block *b = (Block *)(void *)pool->at;
    Op *o = pool->at + 1, *first = o;
    memset(b, 0, sizeof *b);
    b->rip = rip;
    b->ops = o;
    if (rip - PS_THUNK_BASE < g_thunk_n * 16) {
        memset(o, 0, sizeof *o);
        o->rip = o->imm = rip;
        o->id = rip == PS_THUNK_BASE ? OP_HOSTRET : OP_THUNK;
        o->fn = (void *)ps_thunk_target(rip);
        o->h = g_labels[o->id];
        o++;
    } else {
        const u8 *p = (const u8 *)rip;
        u64 limit = ps_code_end(rip);
        for (int n = 0;; n++) {
            Dec d = {.p = p, .seg = RZERO};
            memset(o, 0, sizeof *o);
            o->rip = (u64)p;
            o->base = o->idx = o->seg = RZERO;
            if (n == 120) { o->tgt = (u64)p; o->id = OP_JMP; o->h = g_labels[OP_JMP]; o++; break; }
            c->cur = o;
            /* Near a boundary, pad the decoder's lookahead (including
             * overlength instructions). Only fault on bytes consumed by
             * the instruction. Earlier ops in the block must run first. */
            u8 window[32];
            const u8 *start = p;
            if (limit - (u64)p < sizeof window) {
                u64 avail = limit - (u64)p;
                while (avail < 15) {
                    u64 next = ps_code_end(limit);
                    if (next == limit) break;
                    limit = next;
                    avail = limit - (u64)p;
                }
                if (avail < sizeof window) {
                    memset(window, 0, sizeof window);
                    if (avail) memcpy(window, p, avail);
                    start = d.p = window;
                    d.bias = (u64)p - (u64)window;
                }
            }
            bool end = decode_one(&d, o);
            u64 used = d.p - start;
            if (used > limit - (u64)p && limit - (u64)p < 15) {
                o->imm = limit;
                fn(o, f_fetch_fault);
                o->h = g_labels[OP_FN];
                o++;
                break;
            }
            d.p = p + (used <= 15 ? used : 15);
            if ((ps_bias && d.a32) || used > 15) { bad_op(o); end = true; }
            if (d.riprel) o->disp += (i64)d.p;
            if (d.a32 && o->mem) {
                Op e = *o;
                e.id = OP_EA32;
                e.h = g_labels[OP_EA32];
                o[1] = *o;
                o[0] = e;
                o++;
                o->base = REA; o->idx = RZERO; o->scale = 0; o->disp = 0;
            }
            if (o->id == OP_NOP && !end && n) { p = d.p; continue; }
            if (end && o > first && o->id >= OP_JCC_0 && o->id <= OP_JCC_15) { /* compare and branch as one operation */
                Op *q = o - 1;
                static const struct { u16 from, to; } fuse[] = {
                    {OP_CMP_RR4, OP_CJRR4_0}, {OP_CMP_RR8, OP_CJRR8_0}, {OP_CMP_RI4, OP_CJRI4_0}, {OP_CMP_RI8, OP_CJRI8_0},
                    {OP_TEST_RR4, OP_TJRR4_0}, {OP_TEST_RR8, OP_TJRR8_0}, {OP_TEST_RI4, OP_TJRI4_0}, {OP_TEST_RI8, OP_TJRI8_0}};
                for (u32 i = 0; i < sizeof fuse / sizeof *fuse; i++)
                    if (q->id == fuse[i].from) { q->id = (u16)(fuse[i].to + (o->id - OP_JCC_0)); q->tgt = o->tgt; q->nxt = o->nxt; o = q; break; }
            }
            o->h = g_labels[o->id];
            o++;
            p = d.p;
            if (end) break;
        }
    }
#if defined(__aarch64__)
    if (jit_enabled && !ps_bias && o-first>1 && o[-1].id>=OP_CJRR4_0 && o[-1].id<=OP_CJRI8_15 && o[-1].tgt==rip) {
        b->last=o-1;
        first->h=g_labels[OP_HOT];
    }
#endif
    pool->at = o;
    b->next = *head;
    *head = b;
    g_tls_cache_locked = false;
    pthread_mutex_unlock(&g_cache_mu);
    c->tab[L1HASH(rip)] = b;
    return b;
}

/* ---- thunks: addresses that stand for host functions ---- */
#define MISSING_MAX 4096
static char *g_missing[MISSING_MAX];
static atomic_uint g_missing_n;
static pthread_mutex_t g_missing_lock = PTHREAD_MUTEX_INITIALIZER;
static ApiFn g_extra[64];
static u32 g_extra_n;
static u16 *g_api_ht;
static u32 g_api_mask;
static u8 *g_stubs;                 /* callable code for ARM64 guests */

static inline u32 api_hash(const char *s) {
    u32 h = 2166136261u;
    for (; *s; s++) { h ^= (u8)*s; h *= 16777619u; }
    return h;
}
/* Ids: 0 return-to-host, then 64 internal, the API table, and names that are not implemented. */
#define API_AT 65u
static u64 thunk_at(u32 id) { return g_stubs ? (u64)g_stubs + id * 16ull : PS_THUNK_BASE + id * 16ull; }
static u32 api_count(void) { return (u32)(g_api_end - g_api); }
static u64 api_missing(Cpu *c) {
    const char *n = (const char *)ps_missing_name(c);
    ps_fatal(0xC0000139, "the program called %s, which PicoSoft does not implement", n);
}
static u32 thunk_id(u64 addr) { return (u32)((addr - thunk_at(0)) / 16); }
static ApiFn thunk_fn(u32 id) {
    if (id < API_AT) return g_extra[id - 1];
    id -= API_AT;
    return id < api_count() ? g_api[id].fn : api_missing;
}
static ApiFn ps_thunk_target(u64 addr) { u32 id = (u32)((addr - PS_THUNK_BASE) / 16); return id ? thunk_fn(id) : NULL; }
static _Thread_local u32 t_native_id;
u64 ps_missing_name(const Cpu *c) {
    u32 id = c->native ? t_native_id : (u32)((c->cur->imm - PS_THUNK_BASE) / 16);
    return (u64)g_missing[id - API_AT - api_count()];
}
static const ApiDef *api_find(const char *name) {
    u32 slot = api_hash(name) & g_api_mask;
    for (;;) {
        u16 idx = g_api_ht[slot];
        if (!idx) return NULL;
        const ApiDef *d = &g_api[idx - 1];
        if (!strcmp(d->name, name)) return d;
        slot = (slot + 1) & g_api_mask;
    }
}
#if defined(__aarch64__)
extern void ps_arm_save(void), ps_arm_jump(void);
#endif
u64 ps_thunk(const char *name) {
#if defined(__aarch64__)
    if (g_stubs) {
        if (!strcmp(name,"setjmp") || !strcmp(name,"_setjmp") || !strcmp(name,"_setjmpex") || !strcmp(name,"__intrinsic_setjmp") || !strcmp(name,"__intrinsic_setjmpex")) return (u64)ps_arm_save;
        if (!strcmp(name,"longjmp")) return (u64)ps_arm_jump;
    }
#endif
    const ApiDef *d = api_find(name); return d ? thunk_at(API_AT + (u32)(d - g_api)) : 0; }
u64 ps_thunk_fn(ApiFn f) {
    pthread_mutex_lock(&g_missing_lock);
    u32 i = 0;
    while (i < g_extra_n && g_extra[i] != f) i++;
    if (i == g_extra_n) {
        if (i == sizeof g_extra / sizeof *g_extra) ps_fatal(1, "internal callback table full");
        g_extra[g_extra_n++] = f;
    }
    pthread_mutex_unlock(&g_missing_lock);
    return thunk_at(i + 1);
}
const char *ps_thunk_name(u64 addr) {
    u32 id = thunk_id(addr);
    if (addr < thunk_at(0) || id < API_AT || id - API_AT >= api_count()) return NULL;
    return g_api[id - API_AT].name;
}
static u64 missing_thunk(const char *dll, const char *name) {
    char t[400];
    snprintf(t, sizeof t, "%s!%s", dll, name);
    pthread_mutex_lock(&g_missing_lock);
    u32 i = 0, n = atomic_load(&g_missing_n);
    while (i < n && strcmp(g_missing[i], t)) i++;
    if (i == n) {
        if (n == MISSING_MAX) ps_fatal(0xC0000139, "too many functions that PicoSoft does not implement");
        g_missing[n] = strdup(t);
        atomic_store(&g_missing_n, n + 1);
    }
    pthread_mutex_unlock(&g_missing_lock);
    return thunk_at(API_AT + api_count() + i);
}
static void thunks_init(void) {
    if (g_api_ht) return;
    ps_api_table(&g_api, &g_api_end);
    u32 n = api_count(), cap = 256;
    if (n > UINT16_MAX) ps_fatal(1, "too many builtin APIs");
    while (cap < n * 2) cap <<= 1;
    g_api_ht = calloc(cap, sizeof *g_api_ht);
    if (!g_api_ht) ps_fatal(1, "out of memory");
    g_api_mask = cap - 1;
    for (u32 i = 0; i < n; i++) {
        u32 slot = api_hash(g_api[i].name) & g_api_mask;
        while (g_api_ht[slot]) slot = (slot + 1) & g_api_mask;
        g_api_ht[slot] = (u16)(i + 1);
    }
    g_thunk_n = API_AT + n + MISSING_MAX;
#if defined(__aarch64__)
    const char *jit=getenv("PICOSOFT_JIT");
    jit_enabled=!jit || strcmp(jit,"0");
#endif
    interp(NULL);
}

/* ---- threads and calls ---- */
#if defined(__linux__) && defined(__aarch64__)
/* Windows programs may keep marks in the top 17 bits of a pointer, because Windows gives out addresses below 1 << 47 only.
 * Linux on ARM64 begins at 1 << 48 and goes down. So the free addresses above are taken at the start, without memory,
 * and with them those that stand for Windows functions. */
__attribute__((constructor)) static void low_addresses(void) {
    const u64 top = PS_THUNK_BASE, pg = (u64)sysconf(_SC_PAGESIZE);
    struct rlimit l;
    if (getrlimit(RLIMIT_AS, &l) || l.rlim_cur != RLIM_INFINITY) return; /* they would count against the limit */
    for (u64 n = 1ull << 46; n >= pg; n /= 2)
        for (;;) {
            void *p = mmap(NULL, n, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
            if (p == MAP_FAILED) break;
            if ((u64)p < top) { munmap(p, n); break; }
        }
    for (size_t n = 65536; n >= 16; n /= 2) /* and what malloc already has there */
        for (int i = 0; i < 4096; i++) {
            void *volatile p = malloc(n);
            if ((u64)p < top) { free(p); break; }
        }
}
#endif
#define PAGE 65536ull
/* Never map over host memory or request a smaller Mach-O PAGEZERO. Reserve
 * once and commit on demand. The top MiB is reserved for API addresses. */
static pthread_mutex_t arena_lock = PTHREAD_MUTEX_INITIALIZER;
static u32 arena_next = 0x10000000;
#if defined(__APPLE__) && defined(__aarch64__)
/* Recent Darwin kernels cover even the empty tail of the shared-cache
 * submap with an inaccessible placeholder. Before starting any guest
 * threads, relinquish only the unused part of the MSYS/Cygwin heap
 * window in this task. Never replace a live mapping or a host guard. */
static void free_shared_cache_gaps(u64 lo, u64 hi, u64 budget) {
    while (lo < hi && budget) {
        mach_vm_address_t a = lo;
        mach_vm_size_t n;
        vm_region_submap_info_data_64_t info;
        mach_msg_type_number_t count = VM_REGION_SUBMAP_INFO_COUNT_64;
        unsigned depth = 1;
        if (mach_vm_region_recurse(mach_task_self(), &a, &n, &depth,
                (vm_region_recurse_info_t)&info, &count) != KERN_SUCCESS ||
            a >= hi || a + n <= lo) break;
        if (depth == 1 && !info.is_submap && !info.user_tag && !info.protection &&
            !info.max_protection && !info.pages_resident) {
            u64 start = a > lo ? ((a + PAGE - 1) & ~(PAGE - 1)) : lo;
            u64 end = a + n < hi ? (a + n) & ~(PAGE - 1) : hi;
            if (end > start && end - start > budget) end = start + budget;
            if (end > start && mach_vm_deallocate(mach_task_self(), start, end - start) == KERN_SUCCESS)
                budget -= end - start;
        }
        lo = a + n;
    }
}
#endif
static bool arena_init(void) {
    const u64 span = 1ull << 32;
    u64 a = (u64)mmap(NULL, span * 2, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (a == (u64)MAP_FAILED) return false;
    ps_bias = (a + span - 1) & ~(span - 1);
    if (a < ps_bias) munmap((void *)a, ps_bias - a);
    munmap((void *)(ps_bias + span), a + span - ps_bias);
    return true;
}
static void *arena_map(u64 hint, u64 n) {
    pthread_mutex_lock(&arena_lock);
    u64 v = hint >= PAGE && hint + n <= 0x10000000 ? hint : arena_next;
    void *p = NULL;
    if (v + n <= 0xfff00000 && !mprotect((void *)host(v), n, PROT_READ | PROT_WRITE)) {
        p = (void *)host(v);
        if (v == arena_next) arena_next = (u32)((v + n + PAGE - 1) & ~(PAGE - 1));
    }
    pthread_mutex_unlock(&arena_lock);
    return p;
}
typedef struct Chunk32 { struct Chunk32 *next; size_t size; } Chunk32;
static Chunk32 *free32;
static pthread_mutex_t heap32_lock = PTHREAD_MUTEX_INITIALIZER;
void *ps_alloc32(u64 n) {
    if (n > 0x7fffffff) return NULL;
    size_t len = (n + 31) & ~15ull;
    if (len < 32) len = 32;
    pthread_mutex_lock(&heap32_lock);
    Chunk32 **f = &free32;
    while (*f && (*f)->size < len) f = &(*f)->next;
    if (!*f) {
        size_t size = (len + PAGE - 1) & ~(PAGE - 1);
        *f = arena_map(0, size);
        if (!*f) { pthread_mutex_unlock(&heap32_lock); return NULL; }
        (*f)->size = size;
    }
    Chunk32 *h = *f;
    if (h->size >= len + 32) {
        Chunk32 *tail = (void *)((u8 *)h + len);
        tail->size = h->size - len; tail->next = h->next; *f = tail; h->size = len;
    } else *f = h->next;
    pthread_mutex_unlock(&heap32_lock);
    return memset(h + 1, 0, h->size - sizeof *h);
}
void *ps_arena_map32(u64 hint, u64 n, int prot) {
    n = (n + PAGE - 1) & ~(PAGE - 1);
    pthread_mutex_lock(&arena_lock);
    u64 v = hint >= PAGE && hint + n <= 0xfff00000 ? (hint & ~(PAGE - 1)) : arena_next;
    void *p = NULL;
    if (v + n <= 0xfff00000 && !mprotect((void *)host(v), n, prot)) {
        p = (void *)host(v);
        if (v == arena_next) arena_next = (u32)(v + n);
    }
    pthread_mutex_unlock(&arena_lock);
    return p;
}
u64 ps_size32(void *p) {
    if (!p) return 0;
    Chunk32 *h = (Chunk32 *)p - 1;
    return h->size > sizeof *h ? h->size - sizeof *h : 0;
}
void *ps_realloc32(void *p, u64 n) {
    if (!p) return ps_alloc32(n);
    if (!n) { ps_free32(p); return NULL; }
    u64 old = ps_size32(p);
    if (n <= old) return p;
    void *q = ps_alloc32(n);
    if (!q) return NULL;
    memcpy(q, p, (size_t)old);
    ps_free32(p);
    return q;
}
void ps_free32(void *p) {
    if (!p) return;
    Chunk32 *h = (Chunk32 *)p - 1;
    pthread_mutex_lock(&heap32_lock);
    h->next = free32; free32 = h;
    pthread_mutex_unlock(&heap32_lock);
}
static void *map_guest(u64 hint, u64 size) { /* 64 KB aligned, as Windows allocates */
    u64 hpg = (u64)sysconf(_SC_PAGESIZE);
    if (!hpg) hpg = 4096;
    size = (size + hpg - 1) & ~(hpg - 1);
    if (ps_bias) return arena_map(hint, size);
    void *p;
    if (hint) {
        p = mmap((void *)hint, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (p != MAP_FAILED) {
            if (((u64)p & (PAGE - 1)) == 0) return p;
            munmap(p, size);
        }
    }
#ifdef __APPLE__
    /* Let the kernel align anonymous stacks and images, instead of mapping
     * an extra 64 KiB and tearing off both ends for every thread. */
    mach_vm_address_t base = 0;
    if (mach_vm_map(mach_task_self(), &base, size, PAGE - 1, VM_FLAGS_ANYWHERE,
                    MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_READ | VM_PROT_WRITE,
                    VM_PROT_ALL, VM_INHERIT_DEFAULT) == KERN_SUCCESS) return (void *)base;
#endif
    p = mmap(NULL, size + PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) return NULL;
    u64 a = ((u64)p + PAGE - 1) & ~(PAGE - 1), pre = a - (u64)p, post = PAGE - pre;
    if (pre) munmap(p, pre);
    if (post) munmap((void *)(a + size), post);
    return (void *)a;
}
#define GUARD 65536ull
#define ALT 65536ull
static u8 *g_peb;
static Cpu *g_cpus;
static pthread_mutex_t g_cpus_mu = PTHREAD_MUTEX_INITIALIZER;

void ps_tls_zero_slot(u32 slot) {
    pthread_mutex_lock(&g_cpus_mu);
    for (Cpu *c = g_cpus; c; c = c->next_cpu) {
        if (!c->teb) continue;
        if (slot < 64) ((u64 *)(void *)(c->teb + 0x1480))[slot] = 0;
        else if (slot < 1088) {
            u64 *ext = NULL;
            memcpy(&ext, c->teb + 0x1780, 8);
            if (ext) ext[slot - 64] = 0;
        }
    }
    pthread_mutex_unlock(&g_cpus_mu);
}

Cpu *ps_cpu_new(u64 stack_size) {
    Cpu *c = NULL;
    if (posix_memalign((void **)&c, 64, sizeof *c)) return NULL;
    memset(c, 0, sizeof *c);
    stack_size = (stack_size + 0xffff) & ~0xffffull;
    if (stack_size < 0x40000) stack_size = 0x40000;
    c->stack_len = stack_size + GUARD;
    void *s = map_guest(0, c->stack_len);
    c->tab = calloc(L1N, sizeof *c->tab);
    c->altstack = malloc(ALT);
    c->teb = NULL;
    if (posix_memalign((void **)&c->teb, 16384, 0x2000)) c->teb = NULL;
    u64 *tls_vec = calloc(512, 8);
    if (!s || !c->tab || !c->altstack || !c->teb || !tls_vec) {
        if (s) munmap(s, c->stack_len);
        free(c->tab);
        free(c->altstack);
        free(c->teb);
        free(tls_vec);
        free(c);
        return NULL;
    }
    c->stack_map = (u64)s;
    mprotect(s, GUARD, PROT_NONE);
    c->stack_lo = c->stack_map + GUARD;
    c->stack_hi = c->stack_map + c->stack_len;
    c->gen = 0;
    c->mxcsr = 0x1f80;
    c->fcw = 0x37f;
    c->r[RSP] = guest(c->stack_hi - 0x100);
    memset(c->teb, 0, 0x2000);
    u64 *t = (u64 *)(void *)c->teb;
    t[0] = ~0ull;                    /* no exception list */
    t[1] = c->stack_hi;
    t[2] = c->stack_lo;
    t[6] = (u64)t;                   /* 0x30 Self */
    t[8] = (u64)getpid();            /* 0x40 */
    t[11] = (u64)tls_vec;            /* 0x58 ThreadLocalStoragePointer */
    t[12] = (u64)g_peb;              /* 0x60 */
    memcpy(c->teb + 0x1478, &c->stack_map, 8);
    c->r[RGS] = (u64)t;
    if (ps_bias) {
        u32 *fs = ps_alloc32(8192);
        if (!fs) ps_fatal(1, "out of memory for TEB32");
        fs[0] = 0xffffffff; fs[1] = (u32)c->stack_hi; fs[2] = (u32)c->stack_lo;
        fs[6] = (u32)(u64)fs; fs[8] = (u32)getpid(); fs[11] = fs[6] + 0x1000; fs[12] = (u32)(u64)g_peb;
        c->r[RFS] = fs[6];
    }
    pthread_mutex_lock(&g_cpus_mu);
    c->next_cpu = g_cpus;
    if (g_cpus) g_cpus->prev_cpu = c;
    g_cpus = c;
    pthread_mutex_unlock(&g_cpus_mu);
    return c;
}
void ps_cpu_free(Cpu *c) {
    if (!c) return;
    pthread_mutex_lock(&g_cpus_mu);
    if (c->prev_cpu) c->prev_cpu->next_cpu = c->next_cpu; else if (g_cpus == c) g_cpus = c->next_cpu;
    if (c->next_cpu) c->next_cpu->prev_cpu = c->prev_cpu;
    c->prev_cpu = c->next_cpu = NULL;
    pthread_mutex_unlock(&g_cpus_mu);
    pool_release(c->pool);
    c->pool = NULL;
    if (c->teb) {
        u64 *ext = NULL;
        memcpy(&ext, c->teb + 0x1780, 8);
        free(ext);
        u64 *tls_vec = NULL;
        memcpy(&tls_vec, c->teb + 0x58, 8);
        if (tls_vec) { for (int i = 0; i < 512; i++) (ps_bias ? ps_free32 : free)((void *)tls_vec[i]); free(tls_vec); }
    }
    if (ps_bias) { ps_free32((void *)host(c->r[RFS])); mprotect((void *)c->stack_map, c->stack_len, PROT_NONE); }
    else munmap((void *)c->stack_map, c->stack_len);
    free(c->tab);
    free(c->altstack);
    free(c->teb);
    free(c);
}

static void on_fault(Cpu *c);
static __attribute__((noinline)) void run(Cpu *c) {
    Frame f;
    fenv_t env;
    fegetenv(&env);
    f.lock_floor = ps_lock_depth();
    f.temp_floor = c->temps;
    f.top = c->r[RSP];
    f.prev = c->frame;
    f.link = c->link;
    f.pool = pool_retain(c->pool);
    c->link = NULL;
    int k = _setjmp(f.jb);
    c = ps_cpu;
    c->frame = &f;
    if (k) { ps_drop_locks(f.lock_floor); ps_drop_temps(c, f.temp_floor); }
    if (k == 2) on_fault(c);
    c->live = 1;
    if (c->mxcsr & 0x6000) set_mxcsr(c,c->mxcsr);
    interp(c);
    fesetenv(&env);
    c->frame = f.prev;
    pool_release(f.pool);
}
#if defined(__aarch64__)
static u64 native_call(Cpu *c, u64 fn, int n, const u64 *a);
#endif
u64 ps_call(Cpu *c, u64 fn, int n, const u64 *args) {
#if defined(__aarch64__)
    if (c->native) return native_call(c, fn, n, args);
#endif
    static const u8 regs[4] = {RCX, RDX, R8, R9};
    u64 keep = c->r[RSP], rip = c->rip;
    const struct Op *cur = c->cur;
    Link link;
    link.ctx = c->walk;
    c->walk = NULL;
    if (!link.ctx) { memcpy(link.r, c->r, sizeof link.r); memcpy(link.x, c->x + 6, sizeof link.x); }
    c->link = &link;
    u64 sp = ((keep - 128) & ~15ull) - 8ull * (u64)((n > 4 ? n + 1 : 4) & ~1) - 16;
    sp &= ~15ull;
    if (ps_bias) {
        u32 *stack = (void *)host(sp);
        for (int i = 0; i < n; i++) stack[i] = (u32)args[i];
        stack[-1] = (u32)PS_THUNK_BASE;
        sp -= 4;
    } else {
    for (int i = 0; i < n; i++) {
        if (i < 4) c->r[regs[i]] = args[i];
        else ((u64 *)sp)[i] = args[i];
    }
    sp -= 8;
    *(u64 *)sp = PS_THUNK_BASE;
    }
    c->r[RSP] = sp;
    c->rip = fn;
    run(c);
    c->r[RSP] = keep;
    c->rip = rip;
    c->cur = cur;
    return c->r[RAX];
}

/* ---- faults ---- */
_Noreturn void ps_throw(Cpu *c, u32 code, u64 addr, int write) {
    c->fcode = code;
    c->faddr = addr;
    c->fwrite = write;
    _longjmp(c->frame->jb, 2);
}
static void land(void) {
    if (g_tls_split_locked) { g_tls_split_locked = false; pthread_mutex_unlock(&g_split); }
    if (g_tls_cache_locked) { g_tls_cache_locked = false; pthread_mutex_unlock(&g_cache_mu); }
    _longjmp(ps_cpu->frame->jb, 2);
}
static const char *where(u64 pc, char *buf, size_t n) {
    Module *m = ps_module_at(pc);
    if (m) snprintf(buf, n, "%s+0x%llx", m->name, (unsigned long long)(pc - (u64)m->base));
    else snprintf(buf, n, "0x%llx", (unsigned long long)pc);
    return buf;
}
#if defined(__aarch64__)
typedef struct Patch { u64 pc; u32 insn; } Patch;
typedef struct PatchTab { u32 n; Patch e[]; } PatchTab;
static _Atomic(PatchTab *) g_patch_tab;
static pthread_mutex_t g_patch_mu = PTHREAD_MUTEX_INITIALIZER;
static bool teb_exec(u32 i, u64 *x, u64 *fp, u64 *lr, u64 teb, bool mem_only) {
    u32 d = i & 31, imm = i >> 10 & 4095;
    u64 v = 0;
    if (!mem_only && (i & 0xFFFFFFE0u) == 0xAA1203E0u) v = teb;                       /* mov xd, x18 */
    else if (!mem_only && (i & 0xFFC003E0u) == (0x91000000u | (18u << 5))) v = teb + imm; /* add xd, x18, #n */
    else if ((i & 0xFFC003E0u) == (0xF9400000u | (18u << 5))) v = *(u64 *)(teb + imm * 8); /* ldr x */
    else if ((i & 0xFFC003E0u) == (0xB9400000u | (18u << 5))) v = *(u32 *)(teb + imm * 4); /* ldr w */
    else if ((i & 0xFFC003E0u) == (0x79400000u | (18u << 5))) v = *(u16 *)(teb + imm * 2); /* ldrh w */
    else if ((i & 0xFFC003E0u) == (0x39400000u | (18u << 5))) v = *(u8 *)(teb + imm);      /* ldrb w */
    else if ((i & 0xFFC003E0u) == (0xF9000000u | (18u << 5))) { *(u64 *)(teb + imm * 8) = d == 31 ? 0 : d == 29 ? *fp : d == 30 ? *lr : x[d]; return true; }
    else if ((i & 0xFFC003E0u) == (0xB9000000u | (18u << 5))) { *(u32 *)(teb + imm * 4) = d == 31 ? 0 : (u32)(d == 29 ? *fp : d == 30 ? *lr : x[d]); return true; }
    else if ((i & 0xFFC003E0u) == (0x79000000u | (18u << 5))) { *(u16 *)(teb + imm * 2) = d == 31 ? 0 : (u16)(d == 29 ? *fp : d == 30 ? *lr : x[d]); return true; }
    else if ((i & 0xFFC003E0u) == (0x39000000u | (18u << 5))) { *(u8 *)(teb + imm) = d == 31 ? 0 : (u8)(d == 29 ? *fp : d == 30 ? *lr : x[d]); return true; }
    else return false;
    if (d < 29) x[d] = v; else if (d == 29) *fp = v; else if (d == 30) *lr = v;
    return true;
}
static bool teb_step(u64 pc, u64 *x, u64 *fp, u64 *lr, u64 teb) { /* carries out an instruction that named the TEB register */
    PatchTab *pt = atomic_load_explicit(&g_patch_tab, memory_order_acquire);
    if (!pt) return false;
    for (u32 lo = 0, hi = pt->n; lo < hi;) {
        u32 mid = (lo + hi) / 2;
        if (pt->e[mid].pc < pc) { lo = mid + 1; continue; }
        if (pt->e[mid].pc > pc) { hi = mid; continue; }
        return teb_exec(pt->e[mid].insn, x, fp, lr, teb, false);
    }
    return false;
}
#endif
#if defined(__aarch64__)
/* Offers a fault in native ARM64 code to the program's vectored handlers, with the registers as an ARM64 CONTEXT. */
static u64 *veh_snapshot(u64 *small, int small_cap, int *out_n);
static bool native_fault(Cpu *c, u64 *x, u64 *fp, u64 *lr, u64 *sp, u64 *pc, u32 *psr, void *vectors, u32 *fpcr, u32 *fpsr) {
    static _Thread_local int depth;
    u8 ctx[0x390] __attribute__((aligned(16))) = {0};
    u64 *g = (u64 *)(void *)(ctx + 8), rec[19] = {0}, small[256];
    u32 flags = vectors ? 0x400007 : 0x400003, v[2] = {c->fcode, 0};
    int vn = 0;
    u64 *snap = depth <= 4 ? veh_snapshot(small, 256, &vn) : small;
    if (!vn) { if (snap != small) free(snap); return false; }
    memcpy(ctx, &flags, 4);
    memcpy(ctx + 4, psr, 4);
    if (vectors) {
        memcpy(ctx+0x110, vectors, 512);
        memcpy(ctx+0x310, fpcr, 4);
        memcpy(ctx+0x314, fpsr, 4);
    }
    memcpy(g, x, 29 * 8);
    g[29] = *fp; g[30] = *lr; g[31] = *sp; g[32] = *pc;
    memcpy(rec, v, 8);
    rec[2] = *pc;
    if (c->fcode == 0xC0000005 || c->fcode == 0x80000001) { rec[3] = 2; rec[4] = (u64)c->fwrite; rec[5] = c->faddr; }
    u64 ptrs[2] = {(u64)rec, (u64)ctx};
    for (int i = 0; i < vn; i++) {
        depth++;
        i32 r = (i32)PS_CALL(c, snap[i], (u64)ptrs);
        depth--;
        if (r != -1) continue;
        memcpy(x, g, 29 * 8);
        *fp = g[29]; *lr = g[30]; *sp = g[31]; *pc = g[32];
        memcpy(psr, ctx + 4, 4);
        if (vectors) {
            memcpy(vectors, ctx+0x110, 512);
            memcpy(fpcr, ctx+0x310, 4);
            memcpy(fpsr, ctx+0x314, 4);
        }
        if (snap != small) free(snap);
        return true;
    }
    if (snap != small) free(snap);
    return false;
}
#endif
/* Windows keeps a page of system facts and clocks at 0x7FFE0000. The page is filled when it is read:
 * some hosts keep that address for themselves, so reads of it are carried out here. */
#if defined(__aarch64__)
#include "picosoft_arm_sysreg.inc"
#else
u64 ps_arm_pf_mask(void) { return 0; }
#endif
static u8 g_shared[0x1000];
static atomic_flag g_shared_spin = ATOMIC_FLAG_INIT;
static void shared_fill(u8 *o) {
    static const char root[] = "C:\\windows";
    struct timespec m, r;
    clock_gettime(CLOCK_MONOTONIC, &m);
    clock_gettime(CLOCK_REALTIME, &r);
    u64 up = (u64)m.tv_sec * 10000000 + (u64)m.tv_nsec / 100, now = (u64)r.tv_sec * 10000000 + (u64)r.tv_nsec / 100 + 116444736000000000ull, ticks = up / 156250;
    u32 mult = 0x0FA00000, v[3] = {19045, 1, 1}, major = 10, hi;
    u16 cpu[2] = {0x8664, 0x8664};
    memcpy(o + 4, &mult, 4);
    /* Readers compare the two copies of the high half, so it is written around the low one. */
    hi = (u32)(up >> 32); memcpy(o + 0x10, &hi, 4); memcpy(o + 8, &up, 8);
    hi = (u32)(now >> 32); memcpy(o + 0x1C, &hi, 4); memcpy(o + 0x14, &now, 8);
    hi = (u32)(ticks >> 32); memcpy(o + 0x328, &hi, 4); memcpy(o + 0x320, &ticks, 8);
    if (o[0x30]) return;
    memcpy(o + 0x2C, cpu, 4);
    for (size_t i = 0; root[i]; i++) o[0x30 + 2 * i] = (u8)root[i];
    memcpy(o + 0x260, v, 9);
    memcpy(o + 0x26C, &major, 4);
#if defined(__aarch64__)
    if (ps_exe && ps_exe->machine == 0xAA64) {
        u16 acpu[2] = {0xAA64, 0xAA64};
        memcpy(o + 0x2C, acpu, 4);
        u64 pf = g_arm_feat.pf_mask;
        for (int i = 0; i < 64; i++) o[0x274 + i] = (u8)((pf >> i) & 1);
        return;
    }
#endif
    for (int i = 0; i < 64; i++) o[0x274 + i] = i == 6 || i == 8 || i == 10 || i == 12 || i == 13 || i == 14 || i == 23 || i == 36 || i == 37 || i == 38;
}
static u64 shared_scalar(u64 at, u32 n) {
    /* The two frequently read 64-bit clocks need no shared scratch space. */
    if (n == 8 && (at == SHARED + 8 || at == SHARED + 0x14)) {
        struct timespec t;
        bool wall = at == SHARED + 0x14;
        clock_gettime(wall ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t);
        return (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100 + (wall ? 116444736000000000ull : 0);
    }
    u64 v = 0;
    while (atomic_flag_test_and_set_explicit(&g_shared_spin, memory_order_acquire)) {}
    shared_fill(g_shared);
    memcpy(&v, g_shared + (at - SHARED), n);
    atomic_flag_clear_explicit(&g_shared_spin, memory_order_release);
    return v;
}
#if defined(__aarch64__)
static bool shared_read(u32 i, u64 at, u64 *x) { /* the host instruction that faulted, if it is a plain load */
    u32 sz = i >> 30, opc = i >> 22 & 3, d = i & 31;
    bool imm = (i & 0x3F000000) == 0x39000000, near = (i & 0x3F200C00) == 0x38000000, idx = (i & 0x3F200C00) == 0x38200800, acq = (i & 0x3FFFFC00) == 0x08DFFC00, rcpc = (i & 0x3FFFFC00) == 0x38BFC000;
    if (!(imm || near || idx || acq || rcpc) || (!acq && !rcpc && !opc)) return false;
    u32 n = 1u << sz;
    if (at - SHARED + n > sizeof g_shared) return false;
    u64 v = shared_scalar(at, n);
    if (!acq && !rcpc && opc >= 2 && sz < 3) { int k = 64 - 8 * (int)n; v = (u64)((i64)(v << k) >> k); if (opc == 3) v = (u32)v; }
    if (d != 31) x[d] = v;
    return true;
}
#else
static void *shared_keep(void *u) { for (;;) { usleep(500); shared_fill(u); } return NULL; }
static bool shared_map(void) { /* here the page can be mapped; a thread keeps its clocks going */
    static atomic_int state;
    int none = 0;
    if (!atomic_compare_exchange_strong(&state, &none, 1)) { while (atomic_load(&state) == 1) usleep(50); return atomic_load(&state) == 2; }
    void *p = mmap((void *)SHARED, sizeof g_shared, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    pthread_t t;
    bool ok = p == (void *)SHARED;
    if (ok) { shared_fill(p); ok = !pthread_create(&t, NULL, shared_keep, p); if (ok) pthread_detach(t); }
    atomic_store(&state, ok ? 2 : 3);
    return ok;
}
#endif
static void on_signal(int sig, siginfo_t *si, void *ucv) {
    Cpu *c = ps_cpu;
    ucontext_t *uc = ucv;
    (void)uc;
    if (!c || !c->live) { signal(sig, SIG_DFL); return; }
    int w = 0;
    u32 fcode = sig == SIGFPE ? 0xC0000094 : sig == SIGILL ? 0xC000001D : sig == SIGTRAP ? 0x80000003 : 0xC0000005;
#if defined(__APPLE__) && defined(__aarch64__)
    u64 pc = uc->uc_mcontext->__ss.__pc;
    w = uc->uc_mcontext->__es.__esr >> 6 & 1;
    if (sig == SIGTRAP && c->native && teb_step(pc, uc->uc_mcontext->__ss.__x, &uc->uc_mcontext->__ss.__fp, &uc->uc_mcontext->__ss.__lr, (u64)c->teb)) { uc->uc_mcontext->__ss.__pc += 4; return; }
    if ((sig == SIGSEGV || sig == SIGBUS) && c->native && !(pc & 3) && (u64)si->si_addr < 0x4000 && teb_exec(*(const u32 *)pc, uc->uc_mcontext->__ss.__x, &uc->uc_mcontext->__ss.__fp, &uc->uc_mcontext->__ss.__lr, (u64)c->teb, true)) { uc->uc_mcontext->__ss.__pc += 4; return; }
    if (sig == SIGILL && c->native && !(pc & 3) && arm_sysreg_step(*(const u32 *)pc, uc->uc_mcontext->__ss.__x, &uc->uc_mcontext->__ss.__fp, &uc->uc_mcontext->__ss.__lr, (u64)c->teb, &fcode)) { uc->uc_mcontext->__ss.__pc += 4; return; }
    if (sig != SIGTRAP && !w && (u64)si->si_addr - SHARED < sizeof g_shared && shared_read(*(u32 *)pc, (u64)si->si_addr, uc->uc_mcontext->__ss.__x)) { uc->uc_mcontext->__ss.__pc += 4; return; }
#elif defined(__linux__) && defined(__aarch64__)
    u64 pc = uc->uc_mcontext.pc;
    struct fpsimd_context *fpstate = NULL;
    for (const u8 *p = (const void *)uc->uc_mcontext.__reserved, *end = p + sizeof uc->uc_mcontext.__reserved; p + sizeof(struct esr_context) <= end;) {
        const struct esr_context *e = (const void *)p; /* the kernel's records; this one says what kind of access failed */
        if (!e->head.magic || e->head.size < sizeof e->head || e->head.size > (size_t)(end-p)) break;
        if (e->head.magic == ESR_MAGIC && e->head.size >= sizeof *e) w = e->esr >> 6 & 1;
        if (e->head.magic == FPSIMD_MAGIC && e->head.size >= sizeof *fpstate) fpstate = (void *)p;
        p += e->head.size;
    }
    if (sig == SIGTRAP && c->native && teb_step(pc, (u64 *)uc->uc_mcontext.regs, (u64 *)uc->uc_mcontext.regs + 29, (u64 *)uc->uc_mcontext.regs + 30, (u64)c->teb)) { uc->uc_mcontext.pc += 4; return; }
    if ((sig == SIGSEGV || sig == SIGBUS) && c->native && !(pc & 3) && (u64)si->si_addr < 0x4000 && teb_exec(*(const u32 *)pc, (u64 *)uc->uc_mcontext.regs, (u64 *)uc->uc_mcontext.regs + 29, (u64 *)uc->uc_mcontext.regs + 30, (u64)c->teb, true)) { uc->uc_mcontext.pc += 4; return; }
    if (sig == SIGILL && c->native && !(pc & 3) && arm_sysreg_step(*(const u32 *)pc, (u64 *)uc->uc_mcontext.regs, (u64 *)uc->uc_mcontext.regs + 29, (u64 *)uc->uc_mcontext.regs + 30, (u64)c->teb, &fcode)) { uc->uc_mcontext.pc += 4; return; }
    if (sig == SIGSEGV && !w && (u64)si->si_addr - SHARED < sizeof g_shared && shared_read(*(u32 *)pc, (u64)si->si_addr, (u64 *)uc->uc_mcontext.regs)) { uc->uc_mcontext.pc += 4; return; }
#else
    u64 pc = 0;
#ifdef __linux__
    w = uc->uc_mcontext.gregs[19] >> 1 & 1;                                            /* the error code of the page fault */
#endif
    if (sig != SIGTRAP && (u64)si->si_addr - SHARED < sizeof g_shared && shared_map()) return;
#endif
    c->fcode = fcode;
    c->faddr = (u64)si->si_addr;
    c->fwrite = w;
    if (c->native) {
#if defined(__APPLE__) && defined(__aarch64__)
        struct __darwin_arm_thread_state64 *r = &uc->uc_mcontext->__ss;
        struct __darwin_arm_neon_state64 *ns = &uc->uc_mcontext->__ns;
        if (native_fault(c, r->__x, &r->__fp, &r->__lr, &r->__sp, &r->__pc, &r->__cpsr, ns->__v, &ns->__fpcr, &ns->__fpsr)) return;
#elif defined(__linux__) && defined(__aarch64__)
        u32 psr = (u32)uc->uc_mcontext.pstate;
        u64 *r = (u64 *)uc->uc_mcontext.regs;
        if (native_fault(c, r, r + 29, r + 30, (u64 *)&uc->uc_mcontext.sp, (u64 *)&uc->uc_mcontext.pc, &psr,
                         fpstate ? fpstate->vregs : NULL, fpstate ? &fpstate->fpcr : NULL, fpstate ? &fpstate->fpsr : NULL)) {
            uc->uc_mcontext.pstate = (uc->uc_mcontext.pstate & ~0xf0000000ull) | (psr & 0xf0000000u);
            return;
        }
#endif
        char b[128];
        ps_fatal(c->fcode, "unhandled exception 0x%08X at %s (address 0x%llx)", c->fcode, where(pc, b, sizeof b), (unsigned long long)c->faddr);
    }
#if defined(__APPLE__) && defined(__aarch64__)
    uc->uc_mcontext->__ss.__pc = (u64)land;
#elif defined(__APPLE__)
    uc->uc_mcontext->__ss.__rip = (u64)land;
    uc->uc_mcontext->__ss.__rsp = (uc->uc_mcontext->__ss.__rsp & ~15ull) - 136;
#elif defined(__aarch64__)
    uc->uc_mcontext.pc = (u64)land;
#else
    uc->uc_mcontext.gregs[16] = (long long)land;                                       /* RIP */
    uc->uc_mcontext.gregs[15] = (uc->uc_mcontext.gregs[15] & ~15ll) - 136;             /* RSP */
#endif
}
void ps_signals(void) {
#if defined(__aarch64__)
    if (ps_cpu && ps_cpu->native) arm_features_init();
#endif
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    static const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE};
    for (size_t i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
}
static void alt_stack(Cpu *c) {
    stack_t ss = {.ss_sp = c->altstack, .ss_size = ALT};
    sigaltstack(&ss, NULL);
}

/* CONTEXT for x64, by offset */
enum { CTX_SIZE = 1232, CTX_FLAGS = 0x30, CTX_MXCSR = 0x34, CTX_EFLAGS = 0x44, CTX_REGS = 0x78, CTX_RIP = 0xF8, CTX_FP = 0x100, CTX_XMM = 0x1A0 };
#define CTXR(ctx) ((u64 *)(void *)((ctx) + CTX_REGS))
#define CTXPC(ctx) (*(u64 *)(void *)((ctx) + CTX_RIP))
void ps_capture(Cpu *c, u8 *ctx) {
    memset(ctx, 0, CTX_SIZE);
    u32 f = 0x10000F, fl = ps_flags(c);
    memcpy(ctx + CTX_FLAGS, &f, 4);
    memcpy(ctx + CTX_MXCSR, &c->mxcsr, 4);
    memcpy(ctx + CTX_EFLAGS, &fl, 4);
    memcpy(ctx + CTX_REGS, c->r, 128);
    memcpy(ctx + CTX_RIP, &c->rip, 8);
    memcpy(ctx + CTX_FP, &c->fcw, 2);
    memcpy(ctx + CTX_FP + 24, &c->mxcsr, 4);
    memcpy(ctx + CTX_XMM, c->x, 256);
}
_Noreturn void ps_restore(Cpu *c, const u8 *ctx) {
    u32 mx, fl;
    memcpy(c->r, ctx + CTX_REGS, 128);
    memcpy(&c->rip, ctx + CTX_RIP, 8);
    memcpy(c->x, ctx + CTX_XMM, 256);
    memcpy(&mx, ctx + CTX_MXCSR, 4);
    memcpy(&fl, ctx + CTX_EFLAGS, 4);
    set_mxcsr(c, mx);
    set_fl(c, fl & 0x8D5);
    if (c->guard_off && c->r[RSP] >= c->stack_lo) {
        mprotect((void *)c->stack_map, GUARD, PROT_NONE);
        c->guard_off = 0;
    }
    Frame *f = c->frame;
    while (f->prev && c->r[RSP] > f->top) { pool_release(f->pool); f = f->prev; } /* leave callbacks that the target is not part of */
    c->frame = f;
    _longjmp(f->jb, 1);
}
static void on_fault(Cpu *c) {
    u8 ctx[CTX_SIZE] __attribute__((aligned(16)));
    u64 rec[19] = {0};
    const Op *o = c->cur;
    if (ps_bias) {
        if (o) c->rip = o->id == OP_THUNK ? pop(c,o) : o->rip;
        u32 args[] = {c->fwrite, (u32)c->faddr};
        ps_except32(c, c->fcode, 0, c->fcode == 0xc0000005 ? 2 : 0, args);
    }
    if (o && o->id == OP_THUNK) { c->rip = *(u64 *)c->r[RSP]; c->r[RSP] += 8; } /* bad pointer given to an API: reported at the call */
    else if (o) c->rip = o->rip;
    if (c->fcode == 0xC0000005 && o && o->id != OP_THUNK && ps_grow_stack(c, c->faddr)) return;
    if (c->fcode == 0xC0000005 && ps_check_guard(c->faddr)) {
        c->fcode = 0x80000001;
    } else if (c->fcode == 0xC0000005 && c->faddr >= c->stack_map && c->faddr < c->stack_lo) {
        c->fcode = 0xC00000FD;
        mprotect((void *)c->stack_map, GUARD, PROT_READ | PROT_WRITE); /* room to report it */
        c->guard_off = 1;
    }
    ps_capture(c, ctx);
    rec[0] = c->fcode;
    rec[2] = c->rip;
    if (c->fcode == 0xC0000005 || c->fcode == 0x80000001) { rec[3] = 2; rec[4] = (u64)c->fwrite; rec[5] = c->faddr; }
    if (c->fcode == 0xC0000409) { char b[128]; ps_fatal(c->fcode, "the program stopped itself (fast fail) at %s", where(c->rip, b, sizeof b)); }
    ps_dispatch(c, (u8 *)rec, ctx);
}

/* ---- unwinding ---- */
typedef struct DynTable { u64 handle, table, base; u32 count, max_count; } DynTable;
static u64 g_dyn_next = 0x10000;
static DynTable *g_dyn;
static u32 g_dyn_n, g_dyn_cap;
static pthread_rwlock_t g_dyn_lock = PTHREAD_RWLOCK_INITIALIZER;

bool ps_add_func_table(u64 table, u32 count, u64 base) {
    if (!table || !count) return false;
    pthread_rwlock_wrlock(&g_dyn_lock);
    if (g_dyn_n == g_dyn_cap) {
        u32 nc = g_dyn_cap ? g_dyn_cap * 2 : 32;
        DynTable *nt = realloc(g_dyn, (size_t)nc * sizeof *nt);
        if (!nt) { pthread_rwlock_unlock(&g_dyn_lock); return false; }
        g_dyn = nt; g_dyn_cap = nc;
    }
    g_dyn[g_dyn_n++] = (DynTable){0, table, base, count, count};
    pthread_rwlock_unlock(&g_dyn_lock);
    return true;
}
bool ps_del_func_table(u64 table) {
    pthread_rwlock_wrlock(&g_dyn_lock);
    for (u32 i = 0; i < g_dyn_n; i++) {
        if (g_dyn[i].table == table) {
            g_dyn[i] = g_dyn[--g_dyn_n];
            pthread_rwlock_unlock(&g_dyn_lock);
            return true;
        }
    }
    pthread_rwlock_unlock(&g_dyn_lock);
    return false;
}
u64 ps_add_growable_func_table(u64 table, u32 count, u32 max_count, u64 base, u64 end) {
    (void)end;
    if (!table || count > max_count) return 0;
    pthread_rwlock_wrlock(&g_dyn_lock);
    if (g_dyn_n == g_dyn_cap) {
        u32 nc = g_dyn_cap ? g_dyn_cap * 2 : 32;
        DynTable *nt = realloc(g_dyn, (size_t)nc * sizeof *nt);
        if (!nt) { pthread_rwlock_unlock(&g_dyn_lock); return 0; }
        g_dyn = nt; g_dyn_cap = nc;
    }
    u64 handle = g_dyn_next++;
    g_dyn[g_dyn_n++] = (DynTable){handle, table, base, count, max_count};
    pthread_rwlock_unlock(&g_dyn_lock);
    return handle;
}
void ps_grow_func_table(u64 handle, u32 new_count) {
    pthread_rwlock_wrlock(&g_dyn_lock);
    for (u32 i = 0; i < g_dyn_n; i++) {
        if (g_dyn[i].handle == handle) {
            g_dyn[i].count = new_count <= g_dyn[i].max_count ? new_count : g_dyn[i].max_count;
            break;
        }
    }
    pthread_rwlock_unlock(&g_dyn_lock);
}
void ps_del_growable_func_table(u64 handle) {
    pthread_rwlock_wrlock(&g_dyn_lock);
    for (u32 i = 0; i < g_dyn_n; i++) {
        if (g_dyn[i].handle == handle) {
            g_dyn[i] = g_dyn[--g_dyn_n];
            break;
        }
    }
    pthread_rwlock_unlock(&g_dyn_lock);
}
u64 ps_lookup_entry(u64 pc, u64 *base) {
    Module *m = ps_module_at(pc);
    if (m && m->pdata_n && !m->builtin) {
        u32 rva = (u32)(pc - (u64)m->base), lo = 0, hi = m->pdata_n;
        const u32 *t = (const u32 *)(void *)(m->base + m->pdata_rva);
        *base = (u64)m->base;
        while (lo < hi) {
            u32 mid = (lo + hi) / 2;
            if (m->machine == 0xaa64) {
                const u32 *e = t+2*mid;
                if (rva<e[0]) { hi=mid; continue; }
                u32 len=0;
                if (e[1]&3) len=(e[1]>>2)&0x7ff;
                else if ((u64)e[1]+4<=m->size) len=*(u32 *)(m->base+e[1])&0x3ffff;
                if (rva-e[0]<4*len) return (u64)e;
                lo=mid+1; continue;
            }
            const u32 *e = t + 3 * mid;
            if (rva < e[0]) hi = mid;
            else if (rva >= e[1]) lo = mid + 1;
            else return (u64)e;
        }
    }
    if (ps_exe && ps_exe->machine==0xaa64) return 0;
    pthread_rwlock_rdlock(&g_dyn_lock);
    for (u32 i = 0; i < g_dyn_n; i++) {
        u64 b = g_dyn[i].base;
        if (pc < b || pc - b >= 0x100000000ull) continue;
        u32 rva = (u32)(pc - b);
        const u32 *t = (const u32 *)g_dyn[i].table;
        for (u32 j = 0; j < g_dyn[i].count; j++) {
            const u32 *e = t + 3 * j;
            if (rva >= e[0] && rva < e[1]) { *base = b; pthread_rwlock_unlock(&g_dyn_lock); return (u64)e; }
        }
    }
    pthread_rwlock_unlock(&g_dyn_lock);
    return 0;
}
#include "picosoft_arm_unwind.inc"

/* x64 epilogues (PE exception handling): recognize the whole suffix before
 * touching the saved stack. A tail call unwinds to our caller, not its target. */
static bool unwind_epilogue(u64 pc, u64 begin, u64 end, u32 fr, u8 *ctx) {
    if (pc < begin || pc >= end) return false;
    const u8 *p = (void *)pc;
    u64 *r = CTXR(ctx), sp = r[RSP];
    u8 pops[16];
    unsigned n = 0;
#define LEFT (end - (u64)p)
    if (LEFT >= 4 && p[0] == 0x48 && p[2] == 0xc4 && (p[1] == 0x83 || p[1] == 0x81)) {
        Dec d = {.p = p+3};
        unsigned len = p[1] == 0x83 ? 1 : 4;
        if (LEFT < len+3) return false;
        sp += imms(&d, len);
        p = d.p;
    } else if (fr && LEFT >= 4 && (p[0] & 0xfe) == 0x48 && p[1] == 0x8d && (p[2] & 0x38) == 0x20) {
        u32 base = (p[2]&7) + 8*(p[0]&1), mod = p[2]>>6;
        if (base != fr || !mod || mod == 3) return false;
        p += 3;
        if ((base & 7) == 4 && *p++ != 0x24) return false;
        unsigned len = mod == 1 ? 1 : 4;
        if (LEFT < len) return false;
        Dec d = {.p = p};
        sp = r[fr] + imms(&d, len);
        p = d.p;
    }
    unsigned skip = 0;
    for (;;) {
        if (!LEFT) return false;
        unsigned rex = (*p & 0xf0) == 0x40 ? *p++ : 0;
        if (!LEFT) return false;
        if ((*p & 0xf8) == 0x58) {
            unsigned reg = (*p++ & 7) + 8*(rex & 1);
            if (reg == RSP || n == sizeof pops) return false;
            pops[n++] = reg;
            continue;
        }
        if (*p == 0xc3 || (LEFT >= 2 && p[0] == 0xf3 && p[1] == 0xc3)) break;
        if (*p == 0xc2 && LEFT >= 3) { skip = p[1] | (p[2]<<8); break; }
        if (*p == 0xe9 || *p == 0xeb) {
            unsigned len = *p == 0xe9 ? 4 : 1;
            if (LEFT <= len) return false;
            Dec d = {.p = p+1};
            u64 target = (u64)p+1+len+imms(&d,len);
            if (target >= begin && target < end) return false;
            break;
        }
        if (*p == 0xff && LEFT >= 2 && (p[1]&0xf8) == 0x20) {
            unsigned rm = p[1]&7;
            if (rm == 4 && LEFT < 3) return false;
            unsigned disp = (rm == 5 || (rm == 4 && (p[2]&7) == 5)) ? 4 : 0;
            if (LEFT < 2+(rm == 4)+disp) return false;
            break;
        }
        return false;
    }
#undef LEFT
    for (unsigned i = 0; i < n; i++, sp += 8) memcpy(&r[pops[i]], (void *)sp, 8);
    memcpy(ctx + CTX_RIP, (void *)sp, 8);
    r[RSP] = sp + 8 + skip;
    return true;
}

/* Undoes one function's frame in ctx. Returns its handler for `type` (1 exception, 2 termination). */
u64 ps_virtual_unwind(u32 type, u64 base, u64 pc, u64 fe, u8 *ctx, u64 *data, u64 *frame) {
    if (ps_exe && ps_exe->machine==0xaa64) {
        Module *m=ps_module_at(pc);
        return m && m->base==(u8 *)base ? arm_unwind(m,pc,fe,ctx,data,frame) : 0;
    }
    u64 *r = CTXR(ctx), handler = 0;
    Xmm *x = (Xmm *)(void *)(ctx + CTX_XMM);
    bool first = true, machine = false;
    const u32 *e = (const u32 *)fe;
    *frame = r[RSP];
    for (int depth = 0; depth < 32; depth++) {
        const u8 *u = (const u8 *)(base + (e[2] & ~1u));
        u32 flags = u[0] >> 3, n = u[2], fr = u[3] & 15, off = (u32)(u[3] >> 4) * 16;
        u64 at = first ? pc - (base + e[0]) : ~0ull;
        const u16 *code = (const u16 *)(const void *)(u + 4);
        if (first) {
            bool set = fr != 0 && at >= u[1];
            if (fr && !set) for (u32 i = 0; i < n; i++) if ((code[i] >> 8 & 15) == 3 && at >= (code[i] & 255u)) set = true;
            *frame = set ? r[fr] - off : r[RSP];
            if (at >= u[1] && unwind_epilogue(pc, base+e[0], base+e[1], fr, ctx)) return 0;
        }
        u64 fbase = *frame;
        for (u32 i = 0; i < n;) {
            u32 co = code[i] & 255, op = code[i] >> 8 & 15, info = code[i] >> 12;
            u32 len = op == 1 ? (info ? 3 : 2) : op == 4 || op == 8 ? 2 : op == 5 || op == 9 ? 3 : 1;
            if (at >= co) switch (op) {
            case 0: r[info] = *(u64 *)r[RSP]; r[RSP] += 8; break;
            case 1: r[RSP] += info ? (u32)code[i + 1] | (u32)code[i + 2] << 16 : code[i + 1] * 8u; break;
            case 2: r[RSP] += info * 8 + 8; break;
            case 3: r[RSP] = r[fr] - off; break;
            case 4: r[info] = *(u64 *)(fbase + code[i + 1] * 8u); break;
            case 5: r[info] = *(u64 *)(fbase + ((u32)code[i + 1] | (u32)code[i + 2] << 16)); break;
            case 8: memcpy(&x[info], (void *)(fbase + code[i + 1] * 16u), 16); break;
            case 9: memcpy(&x[info], (void *)(fbase + ((u32)code[i + 1] | (u32)code[i + 2] << 16)), 16); break;
            case 10: { u64 *f = (u64 *)(r[RSP] + (info ? 8 : 0)); CTXPC(ctx) = f[0]; r[RSP] = f[3]; machine = true; break; }
            }
            i += len;
        }
        const u32 *tail = (const u32 *)(const void *)(u + 4 + ((n + 1) & ~1u) * 2);
        if (flags & 4) { e = tail; first = false; continue; }
        if ((flags & type) && at >= u[1]) { handler = base + tail[0]; if (data) *data = (u64)(tail + 1); }
        break;
    }
    if (!machine) { CTXPC(ctx) = *(u64 *)r[RSP]; r[RSP] += 8; }
    return handler;
}
u64 ps_unhandled_filter;
static u64 *g_veh;
static int g_veh_n, g_veh_cap;
static pthread_mutex_t g_veh_mu = PTHREAD_MUTEX_INITIALIZER;
u64 ps_veh_add(u32 first, u64 fn) {
    if (!fn) return 0;
    pthread_mutex_lock(&g_veh_mu);
    if (g_veh_n == g_veh_cap) {
        int nc = g_veh_cap ? g_veh_cap * 2 : 64;
        u64 *nv = realloc(g_veh, (size_t)nc * 8);
        if (!nv) { pthread_mutex_unlock(&g_veh_mu); return 0; }
        g_veh = nv; g_veh_cap = nc;
    }
    if (first) { memmove(g_veh + 1, g_veh, (size_t)g_veh_n * 8); g_veh[0] = fn; }
    else g_veh[g_veh_n] = fn;
    g_veh_n++;
    pthread_mutex_unlock(&g_veh_mu);
    return fn;
}
u32 ps_veh_remove(u64 fn) {
    pthread_mutex_lock(&g_veh_mu);
    for (int i = 0; i < g_veh_n; i++) {
        if (g_veh[i] == fn) {
            memmove(g_veh + i, g_veh + i + 1, (size_t)(g_veh_n - i - 1) * 8);
            g_veh_n--;
            pthread_mutex_unlock(&g_veh_mu);
            return 1;
        }
    }
    pthread_mutex_unlock(&g_veh_mu);
    return 0;
}
static u64 *veh_snapshot(u64 *small, int small_cap, int *out_n) {
    pthread_mutex_lock(&g_veh_mu);
    int n = g_veh_n;
    u64 *buf = small;
    if (n > small_cap) {
        buf = malloc((size_t)n * 8);
        if (!buf) { buf = small; n = small_cap; }
    }
    if (n > 0) memcpy(buf, g_veh, (size_t)n * 8);
    pthread_mutex_unlock(&g_veh_mu);
    *out_n = n;
    return buf;
}
u32 ps_call32_ebp(Cpu *c, u32 fn, u32 ebp, int n, const u32 *args) {
    u64 keep_rbx = c->r[RBX], keep_rsi = c->r[RSI], keep_rdi = c->r[RDI], keep_rbp = c->r[RBP];
    u64 a64[16] = {0};
    for (int i = 0; i < n && i < 16; i++) a64[i] = args[i];
    c->r[RBP] = ebp;
    u32 r = (u32)ps_call(c, fn, n, a64);
    c->r[RBX] = keep_rbx; c->r[RSI] = keep_rsi; c->r[RDI] = keep_rdi; c->r[RBP] = keep_rbp;
    return r;
}
_Noreturn void ps_jump32(Cpu *c, u32 eip, u32 esp, u32 ebp, u32 eax) {
    c->rip = host(eip);
    c->r[RSP] = esp;
    c->r[RBP] = ebp;
    c->r[RAX] = eax;
    Frame *f = c->frame;
    while (f->prev && esp > (u32)f->top) { pool_release(f->pool); f = f->prev; }
    c->frame = f;
    ps_drop_locks(f->lock_floor);
    ps_drop_temps(c, f->temp_floor);
    _longjmp(f->jb, 1);
}
void ps_unwind32(Cpu *c, u32 target_frame, u32 target_ip, u32 rec_addr, u32 ret_val) {
    u32 *mem = ps_alloc32(716 + 104);
    if (!mem) ps_fatal(1, "out of memory for unwind");
    u32 *ctx = mem, *syn = ctx + 179, *disp = syn + 20;
    static const int regs[] = {RDI, RSI, RBX, RDX, RCX, RAX, RBP};
    ctx[0] = 0x10007;
    for (int i = 0; i < 7; i++) ctx[39 + i] = (u32)c->r[regs[i]];
    ctx[44] = ret_val; ctx[46] = target_ip ? target_ip : (u32)c->rip; ctx[47] = 0x23; ctx[48] = ps_flags(c); ctx[49] = (u32)c->r[RSP]; ctx[50] = 0x2B;
    u32 *rec;
    if (rec_addr) {
        rec = (u32 *)host(rec_addr);
    } else {
        rec = syn;
        rec[0] = 0xC0000027u; /* STATUS_UNWIND */
        rec[1] = 0; rec[2] = 0; rec[3] = ctx[46]; rec[4] = 0;
        rec_addr = (u32)(u64)rec;
    }
    rec[1] |= target_frame ? 2u : 6u; /* EXCEPTION_UNWINDING [| EXIT_UNWIND] */
    u32 *fs0 = (u32 *)host(c->r[RFS]);
    for (int depth = 0; depth < 4096; depth++) {
        u32 chain = *fs0;
        if (chain == 0xFFFFFFFFu || (target_frame && chain == target_frame)) break;
        if (host(chain) < c->stack_map || host(chain) > c->stack_hi - 8) break;
        if (target_frame && chain > target_frame) break;
        u32 *node = (u32 *)host(chain);
        u32 next = node[0], handler = node[1];
        *disp = 0;
        u32 res = (u32)PS_CALL(c, handler, rec_addr, chain, (u64)ctx, (u64)disp);
        if (res == 3u) { /* ExceptionCollidedUnwind */
            u32 nf = *disp;
            if (nf == chain || nf == 0) *fs0 = next;
            else *fs0 = nf;
            continue;
        }
        *fs0 = next;
        if (next != 0xFFFFFFFFu && next <= chain) break;
    }
    ps_free32(mem);
}
_Noreturn void ps_except32(Cpu *c, u32 code, u32 flags, u32 n, const u32 *args) {
    u32 *ctx = ps_alloc32(716 + 104);
    if (!ctx) ps_fatal(1, "out of memory for exception");
    u32 *rec = ctx + 179, *ep = rec + 20, *disp = ep + 2;
    ep[0] = (u32)(u64)rec; ep[1] = (u32)(u64)ctx; *disp = 0;
    rec[0] = code; rec[1] = flags; rec[2] = 0; rec[3] = (u32)c->rip; rec[4] = n > 15 ? 15 : n;
    if (args) memcpy(rec + 5, args, 4 * rec[4]);
    static const int regs[] = {RDI, RSI, RBX, RDX, RCX, RAX, RBP};
    ctx[0] = 0x10007;
    for (int i = 0; i < 7; i++) ctx[39 + i] = (u32)c->r[regs[i]];
    ctx[46] = rec[3]; ctx[47] = 0x23; ctx[48] = ps_flags(c); ctx[49] = (u32)c->r[RSP]; ctx[50] = 0x2B;
    u64 small[256]; int count = 0; u64 *snap = veh_snapshot(small, 256, &count);
    for (int i = 0; i < count; i++) if ((i32)PS_CALL(c, snap[i], (u64)ep) == -1) { if (snap != small) free(snap); goto resume; }
    if (snap != small) free(snap);
    u32 chain = *(u32 *)host(c->r[RFS]);
    u32 nested_frame = 0;
    for (int depth = 0; depth < 4096 && chain != 0xFFFFFFFFu; depth++) {
        if (host(chain) < c->stack_map || host(chain) > c->stack_hi - 8) break;
        u32 *node = (u32 *)host(chain);
        u32 next = node[0], handler = node[1];
        *disp = 0;
        u32 res = (u32)PS_CALL(c, handler, (u64)rec, chain, (u64)ctx, (u64)disp);
        if (res == 0u) {
            if (rec[1] & 1u) ps_fatal(0xC0000025u, "noncontinuable x86 exception 0x%08x", code);
            goto resume;
        }
        if (res == 2u) { /* ExceptionNestedException */
            nested_frame = *disp;
            rec[1] |= 0x10u;
        } else if (res == 1u) {
            if (nested_frame && chain == nested_frame) { rec[1] &= ~0x10u; nested_frame = 0; }
        } else break;
        if (next == 0xFFFFFFFFu || next <= chain) break;
        chain = next;
    }
    if (!ps_unhandled_filter || (i32)PS_CALL(c, ps_unhandled_filter, (u64)ep) != -1) {
        if (!rec[3] && ps_not_found[0]) ps_fatal(code, "the program called a function that does not exist; the last one it looked for in vain was %s", ps_not_found);
        ps_fatal(code, "unhandled x86 exception 0x%08x at 0x%08x (address 0x%08x)", code, rec[3], rec[6]);
    }
resume:
    for (int i = 0; i < 7; i++) c->r[regs[i]] = ctx[39 + i];
    c->rip = ctx[46]; set_fl(c, ctx[48]); c->r[RSP] = ctx[49];
    ps_free32(ctx);
    _longjmp(c->frame->jb, 1);
}
/* DISPATCHER_CONTEXT, by index: pc, base, entry, frame, target, context, handler, data, history, scope */
static u64 call_handler(Cpu *c, u64 h, u8 *rec, u64 frame, u8 *ctx, u64 *dc, const u8 *walk) { c->walk = walk; return (u32)PS_CALL(c, h, (u64)rec, frame, (u64)ctx, (u64)dc); }
/* Moves a walk from the start of a callback to the code that caused it. */
static bool walk_out(Frame **f, u8 *ctx) {
    const Link *l = *f && (*f)->prev ? (*f)->link : NULL;
    if (!l) return false;
    *f = (*f)->prev;
    if (l->ctx) { memmove(ctx, l->ctx, CTX_SIZE); return true; }
    memcpy(CTXR(ctx), l->r, sizeof l->r);
    memcpy(ctx + CTX_XMM + 96, l->x, sizeof l->x);
    CTXPC(ctx) = *(u64 *)l->r[RSP];
    CTXR(ctx)[RSP] += 8;
    return true;
}
static bool in_stack(const Cpu *c, u64 sp) { return !(sp & 7) && sp >= c->stack_map && sp < c->stack_hi; }

_Noreturn void ps_dispatch(Cpu *c, u8 *rec, u8 *ctx) {
    u64 ptrs[2] = {(u64)rec, (u64)ctx};
    u32 code, *flags = (u32 *)(void *)(rec + 4);
    memcpy(&code, rec, 4);
    u64 vsmall[256]; int vn = 0;
    u64 *vsnap = veh_snapshot(vsmall, 256, &vn);
    for (int i = 0; i < vn; i++)
        if (vsnap[i] && (c->walk = ctx, (i32)PS_CALL(c, vsnap[i], (u64)ptrs)) == -1) { if (vsnap != vsmall) free(vsnap); ps_restore(c, ctx); }
    if (vsnap != vsmall) free(vsnap);
    Frame *cb = c->frame;
    u8 walk[CTX_SIZE] __attribute__((aligned(16)));
    memcpy(walk, ctx, CTX_SIZE);
    for (int depth = 0; depth < 4096 && in_stack(c, CTXR(walk)[RSP]); depth++) {
        u64 pc = CTXPC(walk), base = 0, data = 0, frame = 0, fe = ps_lookup_entry(pc - (depth ? 1 : 0), &base);
        if (!fe) {
            if (pc - PS_THUNK_BASE < 16) { if (!walk_out(&cb, walk)) break; continue; }
            CTXPC(walk) = *(u64 *)CTXR(walk)[RSP];
            CTXR(walk)[RSP] += 8;
            continue;
        }
        u8 at[CTX_SIZE] __attribute__((aligned(16)));
        memcpy(at, walk, CTX_SIZE);
        u64 h = ps_virtual_unwind(1, base, pc, fe, walk, &data, &frame);
        if (!h) continue;
        u64 dc[11] = {pc, base, fe, frame, 0, (u64)at, h, data, 0, 0, 0};
        u64 d = call_handler(c, h, rec, frame, ctx, dc, ctx);
        if (d == 0 && !(*flags & 1)) ps_restore(c, ctx);
    }
    if (ps_unhandled_filter) {
        i32 v = (i32)PS_CALL(c, ps_unhandled_filter, (u64)ptrs);
        if (v == -1) ps_restore(c, ctx);
        if (v == 1) ps_exit(code);
    }
    char b[128];
    u64 info[5];
    memcpy(info, rec + 24, sizeof info);
    if (!CTXPC(ctx) && ps_not_found[0]) ps_fatal(code, "the program called a function that does not exist; the last one it looked for in vain was %s", ps_not_found);
    if (code == 0xC0000005 && info[2] < 0x10000 && c->failed_reserve) {
        Module *fm = ps_module_at(CTXPC(ctx));
        if (fm && fm == c->reserve_caller)
            ps_fatal(code, "unhandled exception 0x%08X at %s (address 0x%llx); last fixed-address VirtualAlloc(0x%llx, %llu bytes) in %s failed: host range unavailable",
                     code, where(CTXPC(ctx), b, sizeof b), (unsigned long long)info[2],
                     (unsigned long long)c->failed_reserve, (unsigned long long)c->reserve_size, fm->name);
    }
    if (code == 0xC0000005 && info[1] <= 1)
        ps_fatal(code, "unhandled exception 0x%08X at %s: cannot %s address 0x%llx", code, where(CTXPC(ctx), b, sizeof b), info[1] ? "write" : "read", (unsigned long long)info[2]);
    ps_fatal(code, "unhandled exception 0x%08X at %s", code, where(CTXPC(ctx), b, sizeof b));
}
_Noreturn void ps_unwind_ex(Cpu *c, u64 target, u64 ip, u8 *rec, u64 val) {
    u8 ctx[CTX_SIZE] __attribute__((aligned(16)));
    Frame *cb = c->frame;
    u64 own[19] = {0};
    if (!rec) { own[0] = 0xC0000027; rec = (u8 *)own; }
    u32 code, *flags = (u32 *)(void *)(rec + 4);
    memcpy(&code, rec, 4);
    *flags |= 2 | (target ? 0 : 4);
    ps_capture(c, ctx);
    CTXPC(ctx) = *(u64 *)c->r[RSP];
    CTXR(ctx)[RSP] += 8;
    u8 next[CTX_SIZE] __attribute__((aligned(16)));
    for (int depth = 0; depth < 4096; depth++) {
        u64 pc = CTXPC(ctx), base = 0, data = 0, frame = 0, fe = ps_lookup_entry(pc - 1, &base);
        if (!in_stack(c, CTXR(ctx)[RSP])) ps_fatal(0xC0000028, "the program unwound past the end of its stack");
        if (!fe && pc - PS_THUNK_BASE < 16) { if (!walk_out(&cb, ctx)) ps_fatal(0xC0000028, "the program unwound past the end of its stack"); continue; }
        if (!fe) { CTXPC(ctx) = *(u64 *)CTXR(ctx)[RSP]; CTXR(ctx)[RSP] += 8; continue; }
        memcpy(next, ctx, CTX_SIZE);
        u64 h = ps_virtual_unwind(2, base, pc, fe, next, &data, &frame);
        bool last = target && frame == target;
        if (last) *flags |= 0x20;
        if (h) {
            u64 dc[11] = {pc, base, fe, frame, ip, (u64)ctx, h, data, 0, 0, 0};
            call_handler(c, h, rec, frame, ctx, dc, ctx);
        }
        if (last) break;
        if (target && frame > target) ps_fatal(0xC0000029, "the program unwound to a frame that is not on its stack");
        memcpy(ctx, next, CTX_SIZE);
    }
    CTXR(ctx)[RAX] = val;
    CTXPC(ctx) = ip;
    if (code == 0x80000029) { /* STATUS_UNWIND_CONSOLIDATE: the record names the function that picks the address */
        u64 f;
        memcpy(&f, rec + 32, 8);
        CTXPC(ctx) = PS_CALL(c, f, (u64)rec);
    }
    ps_restore(c, ctx);
}

/* ---- PE loader ---- */
Module *ps_modules, *ps_exe;
static pthread_mutex_t g_load;
static pthread_once_t g_load_once = PTHREAD_ONCE_INIT;
static void load_init(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_load, &a);
}
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u16 rd16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static u64 rd64(const u8 *p) { u64 v; memcpy(&v, p, 8); return v; }
Module *ps_module_at(u64 a) {
    for (Module *m = ps_modules; m; m = m->next) if (a - (u64)m->base < m->size) return m;
    return NULL;
}
static void lower(char *d, const char *s, size_t n) { size_t i = 0; for (; s[i] && i + 1 < n; i++) d[i] = s[i] >= 'A' && s[i] <= 'Z' ? (char)(s[i] + 32) : s[i]; d[i] = 0; }
static void dll_name(char *out, const char *name, size_t n) {
    const char *b = name;
    for (const char *p = name; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    lower(out, b, n);
    size_t l = strlen(out);
    if (l && out[l - 1] == '.') out[l - 1] = 0;
    else if (!strchr(out, '.') && l + 5 < n) memcpy(out + l, ".dll", 5);
}
Module *ps_module_named(const char *name) {
    char key[64];
    dll_name(key, name, sizeof key);
    for (Module *m = ps_modules; m; m = m->next) if (!strcmp(m->name, key)) return m;
    return NULL;
}
static bool in_image(const Module *m, u64 rva, u64 n) { return rva <= m->size && n <= m->size - rva; }
static const char *str_at(const Module *m, u64 rva) { /* a text that ends inside the image, or NULL */
    if (rva >= m->size || !memchr(m->base + rva, 0, (size_t)(m->size - rva))) return NULL;
    return (const char *)m->base + rva;
}
static void ldr_add(Module *m);
static void module_link(Module *m) { /* programs expect the executable first */
    Module **p = &ps_modules;
    while (*p) p = &(*p)->next;
    *p = m;
    if (g_peb && !ps_bias) ldr_add(m);
}
static Module *load_builtin(const char *key) {
    Module *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    snprintf(m->name, sizeof m->name, "%s", key);
    m->builtin = m->attached = true;
    m->refs = 1;
    m->size = 0x1000;
    m->base = map_guest(0, 0x4000);
    if (!m->base) { free(m); return NULL; }
    memcpy(m->base, "MZ", 2);        /* enough of a header for programs that look */
    m->base[0x3C] = 0x80;
    u16 mach = ps_exe ? ps_exe->machine : 0x8664;
    memcpy(m->base + 0x80, "PE\0\0", 4);
    memcpy(m->base + 0x84, &mach, 2);
    m->base[0x98] = 0x0b; m->base[0x99] = ps_bias ? 1 : 2;
    module_link(m);
    return m;
}
static const struct { u16 n; const char *s; } ws_ord[] = {
    {1, "accept"}, {2, "bind"}, {3, "closesocket"}, {4, "connect"}, {5, "getpeername"}, {6, "getsockname"}, {7, "getsockopt"}, {8, "htonl"}, {9, "htons"}, {10, "ioctlsocket"}, {11, "inet_addr"}, {12, "inet_ntoa"},
    {13, "listen"}, {14, "ntohl"}, {15, "ntohs"}, {16, "recv"}, {17, "recvfrom"}, {18, "select"}, {19, "send"}, {20, "sendto"}, {21, "setsockopt"}, {22, "shutdown"}, {23, "socket"}, {52, "gethostbyname"},
    {57, "gethostname"}, {111, "WSAGetLastError"}, {112, "WSASetLastError"}, {115, "WSAStartup"}, {116, "WSACleanup"}, {151, "__WSAFDIsSet"}};
static const struct { u16 n; const char *s; } ole_ord[] = {{2, "SysAllocString"}, {4, "SysAllocStringLen"}, {6, "SysFreeString"}, {7, "SysStringLen"}, {8, "VariantInit"}, {9, "VariantClear"}, {10, "VariantCopy"}, {149, "SysStringByteLen"}, {150, "SysAllocStringByteLen"}};
static const char *ordinal_name(const char *dll, u32 n) {
    if (!strcmp(dll, "ws2_32.dll") || !strcmp(dll, "wsock32.dll")) { for (size_t i = 0; i < sizeof ws_ord / sizeof *ws_ord; i++) if (ws_ord[i].n == n) return ws_ord[i].s; }
    if (!strcmp(dll, "oleaut32.dll")) { for (size_t i = 0; i < sizeof ole_ord / sizeof *ole_ord; i++) if (ole_ord[i].n == n) return ole_ord[i].s; }
    static const struct { u16 n; const char *s; } cc_ord[] = {{8, "CreateMappedBitmap"}, {17, "InitCommonControls"}, {345, "TaskDialogIndirect"}, {380, "LoadIconMetric"}, {381, "LoadIconWithScaleDown"}, {410, "SetWindowSubclass"}, {411, "GetWindowSubclass"}, {412, "RemoveWindowSubclass"}, {413, "DefSubclassProc"}};
    if (!strcmp(dll, "comctl32.dll")) { for (size_t i = 0; i < sizeof cc_ord / sizeof *cc_ord; i++) if (cc_ord[i].n == n) return cc_ord[i].s; }
    if (!strcmp(dll, "shell32.dll") && n == 89) return "SHCloneSpecialIDList";
    return NULL;
}
static u64 ps_proc_depth(Module *m, const char *name, u32 ordinal, int depth) {
    if (depth > 16) return 0;
    if (m->builtin) {
        if (!name) name = ordinal_name(m->name, ordinal);
        if (!name) return 0;
        u64 v = ps_data_export(name);
        return v ? v : ps_thunk(name);
    }
    if (!m->exp_rva || !in_image(m, m->exp_rva, 40)) return 0;
    const u8 *e = m->base + m->exp_rva;
    u32 base = rd32(e + 16), nf = rd32(e + 20), nn = rd32(e + 24), f = rd32(e + 28), nm = rd32(e + 32), od = rd32(e + 36), i = ~0u;
    if (!in_image(m, f, (u64)nf * 4) || !in_image(m, nm, (u64)nn * 4) || !in_image(m, od, (u64)nn * 2)) return 0;
    if (name) {
        u32 lo = 0, hi = nn;
        while (lo < hi) {
            u32 mid = (lo + hi) / 2;
            const char *s = str_at(m, rd32(m->base + nm + 4 * mid));
            int d = s ? strcmp(name, s) : -1;
            if (!d) { i = rd16(m->base + od + 2 * mid); break; }
            if (d < 0) hi = mid; else lo = mid + 1;
        }
    } else i = ordinal - base;
    if (i >= nf) return 0;
    u32 rva = rd32(m->base + f + 4 * i);
    if (!rva) return 0;
    if (rva >= m->exp_rva && rva - m->exp_rva < m->exp_size) { /* forwarded: "OTHER.Name" */
        const char *s = str_at(m, rva), *dot = s ? strrchr(s, '.') : NULL;
        char dll[80], err[256];
        if (!dot || (size_t)(dot - s) > 70) return 0;
        snprintf(dll, sizeof dll, "%.*s.dll", (int)(dot - s), s);
        Module *t = ps_load_name(dll, err, sizeof err);
        if (!t) return 0;
        return dot[1] == '#' ? ps_proc_depth(t, NULL, (u32)atoi(dot + 2), depth + 1) : ps_proc_depth(t, dot + 1, 0, depth + 1);
    }
    return in_image(m, rva, 1) ? (u64)m->base + rva : 0;
}
u64 ps_proc(Module *m, const char *name, u32 ordinal) { return ps_proc_depth(m, name, ordinal, 0); }
static bool bind_imports(Module *m, u32 dir, char *err, size_t errn) {
    for (u32 d = dir; in_image(m, d, 20); d += 20) {
        const u8 *e = m->base + d;
        u32 names = rd32(e), dll = rd32(e + 12), iat = rd32(e + 16);
        if (!dll || !iat) return true;
        const char *dn = str_at(m, dll);
        if (!dn) break;
        Module *t = ps_load_name(dn, err, errn);
        if (!t) return false;
        if (!names) names = iat;
        for (u64 i = 0; in_image(m, names + i, WORD) && in_image(m, iat + i, WORD); i += WORD) {
            u64 v = 0, to;
            memcpy(&v, m->base + names + i, WORD);
            char ord[24];
            const char *n;
            if (!v) break;
            if (v >> (WORD * 8 - 1)) {
                u32 k = (u32)v & 0xffff;
                snprintf(ord, sizeof ord, "#%u", k);
                n = t->builtin ? ordinal_name(t->name, k) : NULL;
                to = n || !t->builtin ? ps_proc(t, n, k) : 0;
                n = ord;
            } else {
                n = str_at(m, (v & 0x7fffffff) + 2);
                if (!n) { snprintf(err, errn, "%s has a damaged import table", m->name); return false; }
                to = ps_proc(t, n, 0);
            }
            if (!to) {
                if (!t->builtin) { snprintf(err, errn, "%s needs %s from %s, which does not have it", m->name, n, t->name); return false; }
                to = missing_thunk(t->name, n);
            }
            memcpy(m->base + iat + i, &to, WORD);
        }
    }
    return true;
}
static bool relocate(Module *m, u32 dir, u32 size, u64 delta) {
    u32 at = dir, end = dir + size;
    if (!in_image(m, dir, size)) return false;
    while (at + 8 <= end) {
        u32 page = rd32(m->base + at), n = rd32(m->base + at + 4);
        if (n < 8 || n > end - at) return n == 0;
        for (u32 i = 8; i + 2 <= n; i += 2) {
            u16 r = rd16(m->base + at + i);
            u64 rva = (u64)page + (r & 4095);
            switch (r >> 12) {
            case 0: break;
            case 3: { if (!in_image(m, rva, 4)) return false; u32 v = rd32(m->base + rva) + (u32)delta; memcpy(m->base + rva, &v, 4); break; }
            case 10: { if (!in_image(m, rva, 8)) return false; u64 v = rd64(m->base + rva) + delta; memcpy(m->base + rva, &v, 8); break; }
            default: return false;
            }
        }
        at += n;
    }
    return true;
}
#if defined(__aarch64__)
static bool native_prepare(Module *m, const u8 *sec, u32 nsec, const u8 *file, size_t len, char *err, size_t errn);
static void native_stubs(void);
#endif
#define BAD(...) do { snprintf(err, errn, __VA_ARGS__); goto fail; } while (0)
/* MinGW and Go keep DWARF in read-only discardable sections named via
 * the COFF string table. Reserve their RVAs but do not copy in debug data. */
static bool discard_debug(const u8 *co, const u8 *file, size_t len, const u8 *s) {
    if ((rd32(s + 36) & 0xe2000000u) != 0x42000000u || s[0] != '/') return false;
    u64 strings = rd32(co + 8) + 18ull * rd32(co + 12);
    if (!strings || strings + 4 > len) return false;
    u32 off = 0;
    for (int i = 1; i < 8 && s[i]; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        off = off * 10 + s[i] - '0';
    }
    u32 size = rd32(file + strings);
    if (off < 4 || off + 8 > size || strings + size > len) return false;
    const u8 *name = file + strings + off;
    return !memcmp(name, ".debug_", 7) || !memcmp(name, ".zdebug_", 8);
}
Module *ps_load(const char *path, bool exe, char *err, size_t errn) {
    pthread_once(&g_load_once, load_init);
    thunks_init();
    Module *m = NULL;
    u8 *f = MAP_FAILED;
    struct stat sb;
    size_t flen = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &sb)) { snprintf(err, errn, "cannot open %s: %s", path, strerror(errno)); if (fd >= 0) close(fd); return NULL; }
    flen = (size_t)sb.st_size;
    pthread_mutex_lock(&g_load);
    if (!S_ISREG(sb.st_mode) || flen < 0x100) BAD("%s is not a Windows program", path);
    f = mmap(NULL, flen, PROT_READ, MAP_PRIVATE, fd, 0);
    if (f == MAP_FAILED) BAD("cannot read %s: %s", path, strerror(errno));
    u32 pe = rd32(f + 0x3C);
    if (memcmp(f, "MZ", 2) || pe > flen - 0x100 || memcmp(f + pe, "PE\0\0", 4)) BAD("%s is not a Windows program", path);
    const u8 *co = f + pe + 4, *op = co + 20;
    u16 machine = rd16(co), nsec = rd16(co + 2), opsz = rd16(co + 16);
    const u8 *sec = op + opsz;
    bool pe32 = machine == 0x14c;
    u32 dirs = pe32 ? 96 : 112;
    if (rd16(op) != (pe32 ? 0x10b : 0x20b)) BAD("%s has invalid optional header", path);
    if (exe && pe32 && !arena_init()) BAD("cannot reserve 32-bit address space");
#if defined(__aarch64__)
    if (!pe32 && machine != 0x8664 && machine != 0xAA64) BAD("%s is for an unknown processor (0x%04x)", path, machine);
#else
    if (!pe32 && machine != 0x8664) BAD("%s is for another processor (0x%04x)", path, machine);
#endif
    if (opsz < dirs || (u64)(sec - f) + nsec * 40ull > flen || nsec > 96) BAD("%s has damaged headers", path);
    if (!exe && ps_exe && ps_exe->machine != machine) BAD("%s is for another processor than %s", path, ps_exe->name);
    m = calloc(1, sizeof *m);
    if (!m) BAD("out of memory");
    m->refs = 1;
    m->is_exe = exe;
    m->machine = machine;
    m->path = strdup(path);
    dll_name(m->name, path, sizeof m->name);
    m->pref = pe32 ? rd32(op + 28) : rd64(op + 24);
    m->size = ((u64)rd32(op + 56) + 0x3fff) & ~0x3fffull;
    m->subsystem = rd16(op + 68);
    m->stack_reserve = pe32 ? rd32(op + 72) : rd64(op + 72);
    u32 hdr = rd32(op + 60), ndir = rd32(op + dirs - 4);
    if (m->size < 0x1000 || m->size > 1ull << 31 || hdr > flen || hdr > m->size) BAD("%s has damaged headers", path);
    if (ndir > 16) ndir = 16;
    if (dirs + ndir * 8 > opsz) BAD("%s has damaged headers", path);
#define DIR(i, k) ((i) < ndir ? rd32(op + dirs + 8 * (i) + 4 * (k)) : 0)
    /* Preserve all RVAs. Select the 4K phase of a relocatable image such
     * that no host page contains both executable and writable sections. */
    if (machine == 0xaa64 && DIR(5,1)) {
        u64 pg = sysconf(_SC_PAGESIZE);
        for (u32 off = 0; off < pg; off += 4096) {
            bool ok = true;
            for (u32 i = 0; i < nsec; i++) {
                const u8 *t = sec + 40*i;
                if (!(rd32(t+36)&0x20000000)) continue;
                u64 a = (u64)rd32(t+12)+off, lo = a&~(pg-1), hi = (a+rd32(t+8)+pg-1)&~(pg-1);
                for (u32 j = 0; j < nsec; j++) {
                    const u8 *u = sec + 40*j; u64 b = (u64)rd32(u+12)+off;
                    if ((rd32(u+36)&0x80000000) && b<hi && b+rd32(u+8)>lo) ok=false;
                }
            }
            if (ok) { m->map_shift=off; break; }
        }
    }
    m->base = map_guest(pe32 && !exe ? 0 : m->pref, m->size+m->map_shift);
    if (m->base) m->base+=m->map_shift;
    if (!m->base) BAD("cannot find %llu MB of memory for %s", (unsigned long long)(m->size >> 20), path);
    memcpy(m->base, f, hdr);
    for (u32 i = 0; i < nsec; i++) {
        const u8 *s = sec + 40 * i;
        u32 vs = rd32(s + 8), va = rd32(s + 12), rs = rd32(s + 16), rp = rd32(s + 20);
        /* Validate the raw range even for discardable debug data. */
        u32 n = vs && vs < rs ? vs : rs;
        if (n && (rp > flen || n > flen - rp || !in_image(m, va, n))) BAD("%s is cut short or damaged", path);
        if (discard_debug(co, f, flen, s)) {
            bool keep = false;
            for (u32 j = 0; j < ndir; j++)
                if (DIR(j,1) && DIR(j,0) >= va && DIR(j,0) - va < (vs > rs ? vs : rs)) keep = true;
            if (!keep) continue;
        }
        if ((rd32(s+36) & 0x20000000) && (vs || rs)) {
            u32 len = vs ? vs : rs;
            if (!in_image(m, va, len)) BAD("executable section outside image");
            m->exec[m->exec_n].lo = va;
            m->exec[m->exec_n++].hi = va + len;
        }
        if (n) memcpy(m->base + va, f + rp, n);
    }
    u32 entry = rd32(op + 16);
    if (entry) { if (!in_image(m, entry, 1)) BAD("%s has damaged headers", path); m->entry = (u64)m->base + entry; }
    if (guest((u64)m->base) != m->pref) {
        u32 n = DIR(5, 1);
        bool stripped = (rd16(co + 18) & 1) != 0;
        bool dyn_base = (rd16(op + 70) & 0x40) != 0;
        if (stripped || (!n && !dyn_base && m->entry)) BAD("%s must be loaded at address 0x%llx, which is not free", path, (unsigned long long)m->pref);
        if (n && !relocate(m, DIR(5, 0), n, (u64)m->base - m->pref)) BAD("%s has damaged relocations", path);
        u64 b = (u64)m->base;
        memcpy(m->base + pe + 24 + (pe32 ? 28 : 24), &b, WORD);
    }
    m->exp_rva = DIR(0, 0); m->exp_size = DIR(0, 1);
    m->rsrc_rva = DIR(2, 0); m->rsrc_size = DIR(2, 1);
    if (!in_image(m, m->rsrc_rva, m->rsrc_size)) m->rsrc_rva = m->rsrc_size = 0;
    if (machine == 0xaa64 && in_image(m, DIR(3, 0), DIR(3, 1))) { m->pdata_rva = DIR(3, 0); m->pdata_n = DIR(3, 1) / 8; }
    if (machine == 0x8664 && in_image(m, DIR(3, 0), DIR(3, 1))) { m->pdata_rva = DIR(3, 0); m->pdata_n = DIR(3, 1) / 12; }
    if (DIR(9, 1) && in_image(m, DIR(9, 0), pe32 ? 24 : 40)) m->tls_dir = (u64)m->base + DIR(9, 0);
#if defined(__aarch64__)
    if (machine == 0xAA64) native_stubs();
#endif
    if (exe) ps_exe = m;
    module_link(m);
    if (DIR(1, 1) && !bind_imports(m, DIR(1, 0), err, errn)) goto unlink;
#if defined(__aarch64__)
    if (machine == 0xAA64 && !native_prepare(m, sec, nsec, f, flen, err, errn)) goto unlink;
#endif
    if (m->tls_dir) {
        static u32 next;
        m->tls_index = next++;
        u64 at = pe32 ? ptr32(rd32((u8 *)m->tls_dir + 8)) : rd64((u8 *)m->tls_dir + 16);
        if (!in_image(m, at - (u64)m->base, 4) || m->tls_index >= 512) { snprintf(err, errn, "%s has a damaged thread-local table", path); goto unlink; }
        memcpy((void *)at, &m->tls_index, 4);
        pthread_mutex_lock(&g_cpus_mu);
        for (Cpu *tc = g_cpus; tc; tc = tc->next_cpu) ps_tls_thread(tc);
        pthread_mutex_unlock(&g_cpus_mu);
    }
    ps_code_changed();
    munmap(f, flen);
    close(fd);
    pthread_mutex_unlock(&g_load);
    return m;
unlink:
    for (Module **p = &ps_modules; *p; p = &(*p)->next) if (*p == m) { *p = m->next; break; }
    if (exe) ps_exe = NULL;
fail:
    if (m) { if (m->base) munmap(m->base-m->map_shift, m->size+m->map_shift); free(m->path); free(m); }
    if (f != MAP_FAILED) munmap(f, flen);
    close(fd);
    pthread_mutex_unlock(&g_load);
    return NULL;
}
Module *ps_load_name(const char *name, char *err, size_t errn) {
    pthread_once(&g_load_once, load_init);
    thunks_init();
    char key[64], path[4096];
    dll_name(key, name, sizeof key);
    pthread_mutex_lock(&g_load);
    Module *m = ps_module_named(key);
    if (m) m->refs++;
    else if (ps_dll_path(name, path, sizeof path)) m = ps_load(path, false, err, errn);
    else if (ps_system_dll(key)) m = load_builtin(key);
    else snprintf(err, errn, "cannot find %s", key);
    pthread_mutex_unlock(&g_load);
    return m;
}
void ps_unload(Module *m) {
    pthread_mutex_lock(&g_load);
    if (m->refs > 1) m->refs--; /* code stays mapped: other threads may still hold pointers into it */
    pthread_mutex_unlock(&g_load);
}

/* Thread-local storage of images: a table of blocks at TEB + 0x58. */
void ps_tls_thread(Cpu *c) {
    u64 *t;
    memcpy(&t, c->teb + 0x58, 8);
    if (!t) { t = calloc(512, 8); if (!t) ps_fatal(1, "out of memory"); memcpy(c->teb + 0x58, &t, 8); }
    for (Module *m = ps_modules; m; m = m->next) {
        if (!m->tls_dir || __atomic_load_n(&t[m->tls_index], __ATOMIC_ACQUIRE)) continue;
        const u8 *d = (const u8 *)m->tls_dir;
        u64 lo = rd64(d), hi = rd64(d + 8), zero = rd32(d + 32);
        if (ps_bias) {
            lo = rd32(d); hi = rd32(d + 4); zero = rd32(d + 16);
            if (hi < lo || (hi != lo && !in_image(m, host(lo) - (u64)m->base, hi - lo))) ps_fatal(1, "invalid PE32 TLS");
            u8 *buf = ps_alloc32(hi - lo + zero + 64);
            if (!buf) ps_fatal(1, "out of memory for TLS32");
            memcpy(buf, (void *)host(lo), hi - lo);
            u64 exp = 0;
            if (__atomic_compare_exchange_n(&t[m->tls_index], &exp, (u64)buf, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
                ((u32 *)host(c->r[RFS]+0x1000))[m->tls_index] = (u32)(u64)buf;
            else ps_free32(buf);
            continue;
        }
        u8 *b = NULL;
        if (hi < lo || posix_memalign((void **)&b, 64, hi - lo + zero + 64)) ps_fatal(1, "out of memory for thread-local data");
        memcpy(b, (void *)lo, hi - lo);
        memset(b + (hi - lo), 0, zero + 64);
        u64 exp = 0;
        if (!__atomic_compare_exchange_n(&t[m->tls_index], &exp, (u64)b, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) free(b);
    }
}
void ps_tls_free(Cpu *c) {
    u64 *t = NULL;
    memcpy(&t, c->teb + 0x58, 8);
    if (!t) return;
    u64 zero = 0;
    memcpy(c->teb + 0x58, &zero, 8);
    for (int i = 0; i < 512; i++) (ps_bias ? ps_free32 : free)((void *)t[i]);
    free(t);
}
static void tls_callbacks(Cpu *c, Module *m, u32 reason) {
    if (!m->tls_dir) return;
    if (ps_bias) {
        u32 *p = (void *)ptr32(rd32((u8 *)m->tls_dir + 12));
        for (; p && in_image(m, (u64)p - (u64)m->base, 4) && *p; p++) PS_CALL(c, *p, (u64)m->base, reason, 0);
        return;
    }
    u64 at = rd64((u8 *)m->tls_dir + 24);
    if (!at) return;
    for (u64 *p = (u64 *)at; *p; p++) PS_CALL(c, *p, (u64)m->base, reason, 0);
}
static bool attach_one(Cpu *c, Module *m, u32 reason, u64 reserved) {
    tls_callbacks(c, m, reason);
    if (m->is_exe || !m->entry) return true;
    return (PS_CALL(c, m->entry, (u64)m->base, reason, reserved) & 0xffffffff) != 0;
}
/* 1 process start (new modules only), 2 thread start, 3 thread end, 0 process end */
static void attach_from(Cpu *c, u32 reason, Module *after) {
    pthread_mutex_lock(&g_load);
    Module *list[512];
    int n = 0;
    for (Module *m = after ? after->next : ps_modules; m && n < 512; m = m->next)
        if (!m->builtin && (reason == 1 ? !m->attached : m->attached)) list[n++] = m;
    /* Imports were linked after the module that needs them, so the last goes first. */
    for (int i = 0; i < n; i++) {
        Module *m = reason == 1 || reason == 2 ? list[n - 1 - i] : list[i];
        if (reason == 1) {
            if (m->attached) continue;
            m->attached = true;
        }
        /* Non-NULL for static process attach and process termination, not
         * LoadLibrary or thread notifications. */
        u64 reserved = !after && reason <= 1 ? (u64)g_peb : 0;
        if (!attach_one(c, m, reason, reserved) && reason == 1) ps_fatal(0xC0000142, "%s did not start", m->name);
    }
    pthread_mutex_unlock(&g_load);
}
void ps_attach(Cpu *c, u32 reason) { attach_from(c, reason, NULL); }
Module *ps_load_and_attach(Cpu *c, const char *name, char *err, size_t errn) {
    pthread_once(&g_load_once, load_init);
    thunks_init();
    pthread_mutex_lock(&g_load);
    Module *tail = NULL;
    for (Module *p = ps_modules; p; p = p->next) tail = p;
    Module *m = ps_load_name(name, err, errn);
    if (m) attach_from(c, 1, tail);
    pthread_mutex_unlock(&g_load);
    return m;
}

/* ---- PEB and its module list ---- */
static u8 *g_ldr;
static u16 *wide(const char *s, u16 *bytes) {
    size_t n = strlen(s) + 1;
    u16 *w = calloc(n, 2);
    if (!w) ps_fatal(1, "out of memory");
    *bytes = (u16)(ps_utf8_to_16(s, -1, w, (u32)n) * 2 - 2);
    return w;
}
static void ustr(u8 *at, const char *s) { u16 n; u64 p = (u64)wide(s, &n); u16 cap = n + 2; memcpy(at, &n, 2); memcpy(at + 2, &cap, 2); memcpy(at + 8, &p, 8); }
static void list_add(u64 *head, u64 *e) { u64 *last = (u64 *)head[1]; e[0] = (u64)head; e[1] = (u64)last; last[0] = (u64)e; head[1] = (u64)e; }
static void ldr_add(Module *m) {
    u8 *e = calloc(1, 0x120);
    if (!e) return;
    char full[1024];
    if (!m->builtin && m->path && ps_host_to_win(m->path, full, sizeof full)) {}
    else snprintf(full, sizeof full, "C:\\windows\\system32\\%s", m->name);
    memcpy(e + 0x30, &m->base, 8);
    memcpy(e + 0x38, &m->entry, 8);
    u32 sz = (u32)m->size;
    memcpy(e + 0x40, &sz, 4);
    ustr(e + 0x48, full);
    ustr(e + 0x58, m->name);
    for (int i = 0; i < 3; i++) list_add((u64 *)(void *)(g_ldr + 0x10 + 16 * i), (u64 *)(void *)(e + 16 * i));
}
static void peb_init(void) {
    if (posix_memalign((void **)&g_peb, 16384, 0x2000)) ps_fatal(1, "out of memory");
    memset(g_peb, 0, 0x2000);
    g_ldr = calloc(1, 0x60);
    u8 *pp = calloc(1, 0x440);
    if (!g_ldr || !pp) ps_fatal(1, "out of memory");
    g_ldr[0] = 0x58; g_ldr[4] = 1;
    for (int i = 0; i < 3; i++) { u64 *h = (u64 *)(void *)(g_ldr + 0x10 + 16 * i); h[0] = h[1] = (u64)h; }
    u64 heap = 0x10000, v;
    memcpy(g_peb + 0x10, &ps_exe->base, 8);
    memcpy(g_peb + 0x18, &g_ldr, 8);
    memcpy(g_peb + 0x20, &pp, 8);
    memcpy(g_peb + 0x30, &heap, 8);
    u32 cpus = (u32)sysconf(_SC_NPROCESSORS_ONLN), major = 10, build = 19045, plat = 2;
    memcpy(g_peb + 0xB8, &cpus, 4);
    memcpy(g_peb + 0x118, &major, 4);
    memcpy(g_peb + 0x120, &build, 2);
    memcpy(g_peb + 0x124, &plat, 4);
    v = 0x440; memcpy(pp, &v, 4); memcpy(pp + 4, &v, 4); pp[8] = 1;
    ps_std_handles(pp + 0x20);
    char host_dir[4096], dir[4100];
    if (getcwd(host_dir, sizeof host_dir) && ps_host_to_win(host_dir, dir, sizeof dir - 1)) {
        size_t len = strlen(dir);
        if (len && dir[len - 1] != '\\') strcpy(dir + len, "\\");
        ustr(pp + 0x38, dir); /* CURDIR.DosPath includes a trailing separator */
    }
    char exepath[1024];
    if (!ps_exe->path || !ps_host_to_win(ps_exe->path, exepath, sizeof exepath)) snprintf(exepath, sizeof exepath, "%s", ps_exe->name);
    ustr(pp + 0x60, exepath);
    ustr(pp + 0x70, ps_opt.cmdline && ps_opt.cmdline[0] ? ps_opt.cmdline : exepath);
    for (Module *m = ps_modules; m; m = m->next) ldr_add(m);
}

void ps_native_enter(Cpu *c) {
    c->native = ps_exe && ps_exe->machine == 0xAA64;
    if (c->native) { /* it runs on the host thread's own stack */
#ifdef __APPLE__
        u64 hi = (u64)pthread_get_stackaddr_np(pthread_self()), lo = hi - pthread_get_stacksize_np(pthread_self());
#else
        pthread_attr_t a;
        void *low = NULL;
        size_t n = 0;
        if (!pthread_getattr_np(pthread_self(), &a)) { pthread_attr_getstack(&a, &low, &n); pthread_attr_destroy(&a); }
        u64 lo = (u64)low, hi = lo + n;
#endif
        memcpy(c->teb + 8, &hi, 8);
        memcpy(c->teb + 16, &lo, 8);
    }
    alt_stack(c);
    ps_cpu = c;
    c->live = 1;
}

/* Starts the loaded program on the calling thread; ends through ps_exit. */
void ps_run_exe(Cpu *c) {
    if (ps_bias) {
        u32 *peb = ps_alloc32(0x1000);
        if (!peb) ps_fatal(1, "out of memory for PEB32");
        g_peb = (u8 *)peb;
        u32 *pp = ps_alloc32(0x400);
        if (!pp) ps_fatal(1, "out of memory for PEB32");
        pp[0] = 0x400; pp[1] = 0x400; pp[2] = 1;
        peb[2] = (u32)(u64)ps_exe->base; peb[4] = (u32)(u64)pp; peb[6] = 0x10000; peb[0x64/4] = (u32)sysconf(_SC_NPROCESSORS_ONLN);
        peb[0xa4/4] = 10; peb[0xac/4] = 19045; peb[0xb0/4] = 2;
        ((u32 *)host(c->r[RFS]))[12] = (u32)(u64)peb;
    } else peb_init();
    memcpy(c->teb + 0x60, &g_peb, 8);
    ps_native_enter(c);
    ps_signals();
    ps_tls_thread(c);
#if defined(__APPLE__) && defined(__aarch64__)
    if (ps_exe->machine == 0x8664 && (ps_module_named("msys-2.0.dll") || ps_module_named("cygwin1.dll"))) {
        free_shared_cache_gaps(0x800000000ull, 0xa20000000ull, 0x220000000ull);
        /* The shared sections probe upward in 64 KiB steps. */
        free_shared_cache_gaps(0x1a0000000ull, 0x200000000ull, 16 * PAGE);
    }
#endif
    ps_attach(c, 1);
    ps_drain_apcs(c);
    u32 code = (u32)PS_CALL(c, ps_exe->entry, (u64)g_peb);
    ps_exit(code);
}

/* ---- ARM64 images on ARM64 hosts: the processor runs them, only calls to Windows are caught ---- */
#if defined(__aarch64__)
__asm__(
    ".text\n.p2align 4\n"
#ifdef __APPLE__
#define SYM(n) "_" #n
#else
#define SYM(n) #n
#endif
    /* Direct Windows jump-buffer entry points. Save the guest's SP/LR,
     * not those of a host thunk that has already returned. */
    ".globl " SYM(ps_arm_save) "\n" SYM(ps_arm_save) ":\n"
    "stp x1,xzr,[x0]\n stp x19,x20,[x0,#16]\n stp x21,x22,[x0,#32]\n stp x23,x24,[x0,#48]\n"
    "stp x25,x26,[x0,#64]\n stp x27,x28,[x0,#80]\n stp x29,x30,[x0,#96]\n"
    "mov x9,sp\n str x9,[x0,#112]\n mrs x9,fpcr\n mrs x10,fpsr\n stp w9,w10,[x0,#120]\n"
    "stp d8,d9,[x0,#128]\n stp d10,d11,[x0,#144]\n stp d12,d13,[x0,#160]\n stp d14,d15,[x0,#176]\n mov w0,#0\n ret\n"
    ".globl " SYM(ps_arm_jump) "\n" SYM(ps_arm_jump) ":\n"
    "ldp x19,x20,[x0,#16]\n ldp x21,x22,[x0,#32]\n ldp x23,x24,[x0,#48]\n"
    "ldp x25,x26,[x0,#64]\n ldp x27,x28,[x0,#80]\n ldp x29,x30,[x0,#96]\n"
    "ldr x9,[x0,#112]\n mov sp,x9\n ldp w9,w10,[x0,#120]\n msr fpcr,x9\n msr fpsr,x10\n"
    "ldp d8,d9,[x0,#128]\n ldp d10,d11,[x0,#144]\n ldp d12,d13,[x0,#160]\n ldp d14,d15,[x0,#176]\n"
    "cmp w1,#0\n csinc w0,w1,wzr,ne\n ret\n"
    ".globl " SYM(ps_native_trap) "\n" SYM(ps_native_trap) ":\n"
    "stp x29, x30, [sp, #-16]!\n mov x29, sp\n sub sp, sp, #128\n"
    "stp x0, x1, [sp]\n stp x2, x3, [sp, #16]\n stp x4, x5, [sp, #32]\n stp x6, x7, [sp, #48]\n"
    "stp d0, d1, [sp, #64]\n stp d2, d3, [sp, #80]\n stp d4, d5, [sp, #96]\n stp d6, d7, [sp, #112]\n"
    "mov x0, sp\n mov w1, w16\n add x2, x29, #16\n mov x3, x30\n"
    "bl " SYM(ps_native_api) "\n"
    "ldr d0, [sp, #64]\n mov sp, x29\n ldp x29, x30, [sp], #16\n ret\n");
void ps_native_trap(void);
u64 ps_native_api(u64 *regs, u32 id, const u64 *stack, u64 ret);
__attribute__((used)) u64 ps_native_api(u64 *regs, u32 id, const u64 *stack, u64 ret) {
    Cpu *c = ps_cpu;
    /* The call as an x64 one: return address, room for four, then the rest in order. */
    u64 f[40] __attribute__((aligned(16))) = {ret}, keep[5] = {c->r[RCX], c->r[RDX], c->r[R8], c->r[R9], c->r[RSP]};
    for (int i = 0; i < 4; i++) f[5 + i] = regs[4 + i];
    u64 hi = rd64(c->teb + 8);
    for (int i = 0; i < 24 && (u64)(stack + i + 1) <= hi; i++) f[9 + i] = stack[i];
    c->r[RCX] = regs[0]; c->r[RDX] = regs[1]; c->r[R8] = regs[2]; c->r[R9] = regs[3];
    c->r[RSP] = (u64)f;
    for (int i = 0; i < 8; i++) c->x[i].q[0] = regs[8 + i];
    c->x[8].q[0] = 0;
    if (id>=API_AT && id-API_AT<api_count() && !strcmp(g_api[id-API_AT].name,"RaiseException")) {
        u64 rec[19]={regs[0] | ((regs[1]&1)<<32),0,ret,regs[2]>15?15:regs[2]}, small[256];
        if (regs[3]) memcpy(rec+4,(void *)regs[3],rec[3]*8);
        u64 ctx[0x390/8] __attribute__((aligned(16))) = {0x400003};
        memcpy(ctx+1,regs,64);
        ctx[19]=(u64)c->teb;ctx[30]=stack[-2];ctx[31]=ret;ctx[32]=(u64)stack;ctx[33]=ret;
        u64 ep[2]={(u64)rec,(u64)ctx};
        int n=0; u64 *snap=veh_snapshot(small,256,&n);
        for(int i=0;i<n;i++) if((i32)PS_CALL(c,snap[i],(u64)ep)==-1 && !(regs[1]&1)) {
            if (snap != small) free(snap);
            c->r[RCX]=keep[0]; c->r[RDX]=keep[1]; c->r[R8]=keep[2]; c->r[R9]=keep[3]; c->r[RSP]=keep[4];
            return 0;
        }
        if (snap != small) free(snap);
    }
    t_native_id = id;
    void *floor = c->temps;
    u64 v = thunk_fn(id)(c);
    ps_drop_temps(c,floor);
    regs[8] = c->x[0].q[0];
    c->r[RCX] = keep[0]; c->r[RDX] = keep[1]; c->r[R8] = keep[2]; c->r[R9] = keep[3]; c->r[RSP] = keep[4];
    return v;
}
static u64 native_call(Cpu *c, u64 fn, int n, const u64 *a) {
    u64 v[16] = {0};
    if (n > 16) ps_fatal(1,"too many ARM64 callback arguments");
    for (int i = 0; i < n; i++) v[i] = a[i];
    u64 sp = c->r[RSP];
    u64 r = ((u64(*)(u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64, u64))fn)(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15]);
    c->r[RSP] = sp;
    return r;
}
static void native_stubs(void) {
    if (g_stubs) return;
    size_t len = (g_thunk_n * 16 + 32 + 16383) & ~16383ull;
    u32 *p = map_guest(0, len);
    if (!p) ps_fatal(1, "out of memory");
    u32 tail = (u32)g_thunk_n * 4;
    for (u32 i = 0; i < g_thunk_n; i++) {
        p[4 * i] = 0x52800010u | (i & 0xffff) << 5;            /* movz w16, #id */
        p[4 * i + 1] = 0x72A00010u | (i >> 16) << 5;           /* movk w16, #id >> 16, lsl 16 */
        p[4 * i + 2] = 0x14000000u | ((tail - (4 * i + 2)) & 0x3ffffff);
        p[4 * i + 3] = 0xD4200000u;
    }
    p[tail] = 0x58000051u;                                     /* ldr x17, #8 */
    p[tail + 1] = 0xD61F0220u;                                 /* br x17 */
    u64 to = (u64)ps_native_trap;
    memcpy(p + tail + 2, &to, 8);
#ifdef __APPLE__
    sys_icache_invalidate(p, len);
#else
    __builtin___clear_cache((char *)p, (char *)p + len);
#endif
    if (mprotect(p, len, PROT_READ | PROT_EXEC)) ps_fatal(1, "this system does not allow ARM64 programs to be loaded: %s", strerror(errno));
    g_stubs = (u8 *)p;
}
static int by_pc(const void *a, const void *b) { u64 x = ((const Patch *)a)->pc, y = ((const Patch *)b)->pc; return x < y ? -1 : x > y; }
/* Discover executable words by following direct control flow from known
 * entry points. In particular, do not decode the skipped bytes after a B,
 * BR or RET as instructions. Unknown indirect destinations stay unpatched. */
static u8 *arm_reachable(Module *m, const u8 *file, size_t len, u32 section, u32 va, u32 size) {
    u32 words=size/4, top=0;
    u8 *seen=calloc(words,1); u32 *todo=malloc((size_t)words*4);
    if(!seen||!todo){free(seen);free(todo);return NULL;}
#define SEED(offset) do {u32 at_=(u32)(offset); if(!(at_&3)&&at_/4<words&&!seen[at_/4]){seen[at_/4]=1;todo[top++]=at_/4;}}while(0)
    SEED(m->entry-(u64)m->base-va);
    for(u32 i=0;i<m->pdata_n;i++)SEED(rd32(m->base+m->pdata_rva+8*i)-va);
    const u8 *co=file+rd32(file+60)+4;
    u32 sym=rd32(co+8),count=rd32(co+12);
    if(sym && sym+18ull*count<=len) for(u64 i=0;i<count;) {
        const u8 *s=file+sym+18*i;
        if(rd16(s+12)==section && (rd16(s+14)&0x30)==0x20) SEED(rd32(s+8));
        i+=1+s[17];
    }
    if(m->exp_rva && in_image(m,m->exp_rva,40)) {
        const u8 *e=m->base+m->exp_rva;u32 f=rd32(e+28),n=rd32(e+20);
        if(in_image(m,f,n*4ull))for(u32 i=0;i<n;i++)SEED(rd32(m->base+f+4*i)-va);
    }
    const u8 *op=co+20; u32 ndir=rd32(op+108);
    if(ndir>5) {
        u32 rr=rd32(op+112+40), rs=rd32(op+112+44);
        if(rs && in_image(m,rr,rs)) {
            for(u32 off=0; off+8<=rs; ) {
                u32 page=rd32(m->base+rr+off), blk=rd32(m->base+rr+off+4);
                if(blk<8 || off+blk>rs) break;
                for(u32 j=8; j+2<=blk; j+=2) {
                    u16 ent=rd16(m->base+rr+off+j);
                    if((ent>>12)==10) {
                        u32 loc=page+(ent&0xfff);
                        if(in_image(m,loc,8)) {
                            u64 val=rd64(m->base+loc);
                            if(val>=(u64)m->base+va && val<(u64)m->base+va+size) SEED(val-((u64)m->base+va));
                        }
                    }
                }
                off+=blk;
            }
        }
    }
    while(top) {
        /* Fall through straight-line code in place instead of pushing and
         * immediately popping every single instruction. */
        u32 k = todo[--top], ins;
    visit:
        ins = rd32(m->base + va + k*4);
        if((ins&0x9f000000u)==0x90000000u && k+2<words) {
            u32 rd=ins&31u, ins2=rd32(m->base+va+(k+1)*4), ins3=rd32(m->base+va+(k+2)*4);
            if((ins2&0xffc003ffu)==(0x91000000u|(rd<<5)|rd) && (ins3&0xffdfffffu)==(0xd61f0000u|(rd<<5))) {
                u32 imm21=(((ins>>5)&0x7ffffu)<<2)|((ins>>29)&3u);
                i64 target=(i64)((va+k*4)&~4095u)+((i64)((i32)(imm21<<11)>>11)*4096)+((ins2>>10)&0xfffu);
                if(target>=(i64)va && target<(i64)(va+size)) SEED((u32)(target-va));
            }
        }
        if((ins&0x7c000000)==0x14000000) {
            SEED(k*4+((i32)(ins<<6)>>4));
            if(!(ins>>31))continue;
        } else if((ins&0xff000010)==0x54000000 || (ins&0x7e000000)==0x34000000) SEED(k*4+((i32)(ins<<8)>>11));
        else if((ins&0x7e000000)==0x36000000) SEED(k*4+((i32)(ins<<13)>>16));
        else if((ins&0xfffffc1f)==0xd61f0000 || (ins&0xfffffc1f)==0xd65f0000 || !ins)continue;
        if (++k < words && !seen[k]) { seen[k] = 1; goto visit; }
    }
#undef SEED
    free(todo);return seen;
}
/* The host keeps x18 for itself, so instructions that read the TEB through it are replaced by traps. */
static bool native_prepare(Module *m, const u8 *sec, u32 nsec, const u8 *file, size_t len, char *err, size_t errn) {
    u64 pg = (u64)sysconf(_SC_PAGESIZE);
    Patch *add = NULL;
    u32 add_n = 0, add_cap = 0;
    for (u32 i = 0; i < nsec; i++) {
        const u8 *s = sec + 40 * i;
        u32 fl = rd32(s + 36), va = rd32(s + 12), n = rd32(s + 8);
        if (!(fl & 0x20000000)) continue;
        if (!in_image(m,va,n) || (va&3)) {free(add);snprintf(err,errn,"bad ARM64 code section");return false;}
        u8 *seen=arm_reachable(m,file,len,i+1,va,n);
        if (!seen) {free(add);snprintf(err,errn,"out of memory");return false;}
        u32 *w = (u32 *)(void *)(m->base + va);
        for (u32 k = 0; k < n / 4; k++) {
            u32 in = w[k];
            if (((in >> 5) & 31u) != 18 && (in & 0xffffffe0u) != 0xaa1203e0u) continue;
            if (!seen[k]) continue;
            bool hit = (in & 0xFFFFFFE0) == 0xAA1203E0 || (in & 0xFFC003E0) == (0x91000000u | 18 << 5) || (in & 0xFFC003E0) == (0xF9400000u | 18 << 5)
                || (in & 0xFFC003E0) == (0xB9400000u | 18 << 5) || (in & 0xFFC003E0) == (0xF9000000u | 18 << 5) || (in & 0xFFC003E0) == (0xB9000000u | 18 << 5);
            if (!hit) continue;
            if (add_n == add_cap) {
                u32 nc = add_cap ? add_cap * 2 : 64;
                Patch *np = realloc(add, (size_t)nc * sizeof *np);
                if (!np) { free(seen); free(add); snprintf(err, errn, "out of memory"); return false; }
                add = np; add_cap = nc;
            }
            add[add_n++] = (Patch){(u64)(w + k), in};
            w[k] = 0xD4200000u | 0x1800u << 5;                 /* brk */
        }
        free(seen);
        u64 lo = ((u64)m->base + va) & ~(pg - 1), hi = ((u64)m->base + va + n + pg - 1) & ~(pg - 1);
        for (u32 j = 0; j < nsec; j++) { /* one host page cannot hold both code and writable data */
            const u8 *t = sec + 40 * j;
            u64 a = (u64)m->base + rd32(t + 12), b = a + rd32(t + 8);
            if ((rd32(t + 36) & 0x80000000) && a < hi && b > lo) { free(add); snprintf(err, errn, "%s keeps code and data too close together for this system's %llu KB pages", m->name, (unsigned long long)(pg >> 10)); return false; }
        }
#ifdef __APPLE__
        sys_icache_invalidate((void *)lo, hi - lo);
#else
        __builtin___clear_cache((char *)lo, (char *)hi);
#endif
        if (mprotect((void *)lo, hi - lo, PROT_READ | PROT_EXEC)) { free(add); snprintf(err, errn, "this system does not allow ARM64 programs to be loaded: %s", strerror(errno)); return false; }
    }
    if (add_n) {
        pthread_mutex_lock(&g_patch_mu);
        PatchTab *old = atomic_load_explicit(&g_patch_tab, memory_order_relaxed);
        u32 old_n = old ? old->n : 0, tot = old_n + add_n;
        PatchTab *nt = malloc(sizeof *nt + (size_t)tot * sizeof(Patch));
        if (!nt) { pthread_mutex_unlock(&g_patch_mu); free(add); snprintf(err, errn, "out of memory"); return false; }
        nt->n = tot;
        if (old_n) memcpy(nt->e, old->e, (size_t)old_n * sizeof(Patch));
        memcpy(nt->e + old_n, add, (size_t)add_n * sizeof(Patch));
        qsort(nt->e, nt->n, sizeof(Patch), by_pc);
        atomic_store_explicit(&g_patch_tab, nt, memory_order_release);
        pthread_mutex_unlock(&g_patch_mu);
    }
    free(add);
    return true;
}
#endif
