/* PE32 (i686) ABI thunk generator, struct marshalling, memory/stream bridge, and SEH/C++ EH.
 * Keep signature strings inline in read-only storage. Offsets, rather than
 * two pointers per signature, avoid thousands of startup relocations. */
typedef struct {
    u16 offset;
    char ret;
    u8 cc; /* 0 = stdcall, 1 = cdecl */
} Import32;

typedef struct {
#define SIG(name, args, ret, cc) char sig_##name[sizeof(#name) + sizeof(args)];
#include "picosoft_wow_sigs.inc"
#undef SIG
} SigPool;
_Static_assert(sizeof(SigPool) <= UINT16_MAX, "PE32 signature offsets fit");
static const char sig_pool[] =
#define SIG(name, args, ret, cc) #name "\0" args "\0"
#include "picosoft_wow_sigs.inc"
#undef SIG
;
static const Import32 imports32[] = {
#define SIG(name, args, ret, cc) {offsetof(SigPool, sig_##name), ret, cc},
#include "picosoft_wow_sigs.inc"
#undef SIG
};

static const Import32 *find_import32(const char *name) {
    size_t lo = 0, hi = sizeof imports32 / sizeof *imports32;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int cmp = strcmp(sig_pool + imports32[mid].offset, name);
        if (cmp == 0) return imports32 + mid;
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

static u32 *crt32;
static u8 *iob32;
static const char *const crt_names32[] = {
    "__argc", "__argv", "__wargv", "_environ", "_wenviron",
    "_fmode", "_commode", "_acmdln", "_wcmdln"
};

static u32 dup32(const void *s, bool wide) {
    if (!s) return 0;
    size_t n = wide ? (len16(s) + 1) * 2 : strlen(s) + 1;
    return (u32)(u64)memcpy(need(ps_alloc32(n)), s, n);
}

/* Intern host strings returned by 64-bit CRT (getenv, strerror, etc.) into the 32-bit arena. */
static pthread_mutex_t g_str32_mu = PTHREAD_MUTEX_INITIALIZER;
static struct { const void *src; u32 dst; bool wide; } g_str32[512];
static u32 g_str32_next;
static u32 arena_str32(u64 p, bool wide) {
    if (!p) return 0;
    if (p >= ps_bias && p < ps_bias + 0xfff00000ull) return (u32)p;
    pthread_mutex_lock(&g_str32_mu);
    for (u32 i = 0; i < 512; i++) {
        if (g_str32[i].src == (const void *)p && g_str32[i].wide == wide) {
            bool same = wide ? !memcmp((void *)p, (void *)ptr32(g_str32[i].dst), (len16((const u16 *)p) + 1) * 2)
                             : !strcmp((const char *)p, (const char *)ptr32(g_str32[i].dst));
            if (same) { u32 r = g_str32[i].dst; pthread_mutex_unlock(&g_str32_mu); return r; }
            ps_free32((void *)ptr32(g_str32[i].dst));
            g_str32[i].dst = dup32((const void *)p, wide);
            u32 r = g_str32[i].dst;
            pthread_mutex_unlock(&g_str32_mu);
            return r;
        }
    }
    u32 idx = g_str32_next++ & 511;
    if (g_str32[idx].dst) ps_free32((void *)ptr32(g_str32[idx].dst));
    g_str32[idx].src = (const void *)p;
    g_str32[idx].wide = wide;
    g_str32[idx].dst = dup32((const void *)p, wide);
    u32 r = g_str32[idx].dst;
    pthread_mutex_unlock(&g_str32_mu);
    return r;
}

static u64 data32(const char *name) {
    if (!crt32) {
        crt32 = need(ps_alloc32(256));
        iob32 = need(ps_alloc32(512 * 32));
        crt32[9] = 1; /* __mb_cur_max */
        crt32[12] = 0; /* _adjust_fdiv */
    }
    for (size_t i = 0; i < sizeof crt_names32 / sizeof *crt_names32; i++)
        if (!strcmp(name, crt_names32[i])) return (u64)(crt32 + i);
    if (!strcmp(name, "__initenv")) return (u64)(crt32 + 3);
    if (!strcmp(name, "__winitenv")) return (u64)(crt32 + 4);
    if (!strcmp(name, "__mb_cur_max")) { crt32[9] = 1; return (u64)(crt32 + 9); }
    if (!strcmp(name, "_timezone")) {
        struct timespec t; struct tm l;
        clock_gettime(CLOCK_REALTIME, &t); localtime_r(&t.tv_sec, &l);
        crt32[11] = (u32)(i32)(-(l.tm_gmtoff - (l.tm_isdst > 0 ? 3600 : 0)));
        return (u64)(crt32 + 11);
    }
    if (!strcmp(name, "_adjust_fdiv")) return (u64)(crt32 + 12);
    if (!strcmp(name, "_iob")) return (u64)iob32;
    if (!strcmp(name, "_pctype")) {
        if (!crt32[14]) {
            u16 *tab = need(ps_alloc32(258 * 2));
            for (u32 i = 0; i < 128; i++) tab[i + 1] = (u16)ctype16(i);
            crt32[14] = (u32)(u64)(tab + 1);
        }
        return (u64)(crt32 + 14);
    }
    return 0;
}

static void init32(void) {
    env_blocks();
    data32("");
    crt32[0] = g_argc;
    for (int i = 1; i <= 4; i++) {
        int n = i <= 2 ? g_argc : g_envn;
        u32 *a = need(ps_alloc32(((u64)n + 1) * 4));
        for (int j = 0; j < n; j++) {
            const void *s = i == 1 ? (void *)g_argv[j]
                          : i == 2 ? (void *)g_wargv[j]
                          : i == 3 ? (void *)g_cenv[j]
                                   : (void *)g_wenv[j];
            a[j] = dup32(s, !(i & 1));
        }
        crt32[i] = (u32)(u64)a;
    }
    crt32[7] = dup32(g_cmd, false);
    crt32[8] = dup32(g_cmdw, true);
}
static void sync_env32(void) {
    env_blocks();
    for (int i = 3; i <= 4; i++) {
        u32 *a = need(ps_alloc32(((u64)g_envn + 1) * 4));
        for (int j = 0; j < g_envn; j++) a[j] = dup32(i == 3 ? (void *)g_cenv[j] : (void *)g_wenv[j], i == 4);
        crt32[i] = (u32)(u64)a;
    }
}

static GFile *file32(u32 v) {
    if (!v) return NULL;
    u32 off = v - (u32)(u64)iob32;
    if (off < 512u * 32u && !(off & 31u)) return g_files + off / 32;
    ps_fatal(1, "unsupported PE32 stream 0x%08x", v);
}
static u32 file32_of(u64 p64) {
    if (!p64) return 0;
    GFile *f = gf(p64);
    u64 idx = (u64)(f - g_files);
    if (idx < 512) return (u32)(u64)(iob32 + idx * 32);
    return 0;
}

/* ---- PE32 SEH (_except_handler3, _except_handler4, unwinding, C++ EH) ---- */
static u32 eh4_module_cookie(u32 addr) {
    Module *m = ps_module_at(ptr32(addr));
    if (!m) return 0;
    u32 pe = *(const u32 *)(m->base + 0x3C);
    const u8 *op = m->base + pe + 24;
    u32 ndir = *(const u32 *)(op + 92);
    if (ndir <= 10) return 0;
    u32 lcr = *(const u32 *)(op + 96 + 10 * 8), lcs = *(const u32 *)(op + 96 + 10 * 8 + 4);
    if (!lcr || lcs < 64 || (u64)lcr + 64 > m->size) return 0;
    u32 cookie_va = *(const u32 *)(m->base + lcr + 60);
    return cookie_va ? *(const u32 *)ptr32(cookie_va) : 0;
}

static void local_unwind32(Cpu *c, u32 frame, i32 stop, u32 cookie, bool eh4) {
    u32 *reg = (u32 *)ptr32(frame);
    u32 st_base = eh4 ? ((reg[2] ^ cookie) + 16u) : reg[2];
    i32 sentinel = eh4 ? -2 : -1;
    u32 ebp = frame + 16u;
    for (int guard = 0; guard < 256; guard++) {
        i32 lvl = (i32)reg[3];
        if (lvl == sentinel || lvl == stop || lvl < 0) break;
        u32 *ent = (u32 *)ptr32(st_base + (u32)lvl * 12u);
        u32 enclosing = ent[0], filter = ent[1], handler = ent[2];
        reg[3] = enclosing;
        if (!filter && handler) {
            ps_call32_ebp(c, handler, ebp, 0, NULL);
        }
    }
}

static u32 except_handler_common32(Cpu *c, u32 rec_a, u32 frame, u32 ctx_a, u32 cookie, bool eh4) {
    u32 *rec = (u32 *)ptr32(rec_a);
    u32 *reg = (u32 *)ptr32(frame);
    u32 ebp = frame + 16u;
    i32 sentinel = eh4 ? -2 : -1;
    if (rec[1] & 0x66u) { /* EXCEPTION_UNWIND */
        local_unwind32(c, frame, sentinel, cookie, eh4);
        return 1; /* ExceptionContinueSearch */
    }
    u32 *ep = ps_alloc32(8);
    if (!ep) ps_fatal(1, "out of memory for SEH pointers");
    ep[0] = rec_a; ep[1] = ctx_a;
    *(u32 *)ptr32(frame - 4u) = (u32)(u64)ep;
    u32 st_base = eh4 ? ((reg[2] ^ cookie) + 16u) : reg[2];
    i32 lvl = (i32)reg[3];
    for (int guard = 0; guard < 256 && lvl != sentinel && lvl >= 0; guard++) {
        u32 *ent = (u32 *)ptr32(st_base + (u32)lvl * 12u);
        u32 enclosing = ent[0], filter = ent[1], handler = ent[2];
        if (filter) {
            i32 res = (i32)ps_call32_ebp(c, filter, ebp, 0, NULL);
            if (res < 0) {
                ps_free32(ep);
                return 0; /* ExceptionContinueExecution */
            }
            if (res > 0) {
                ps_free32(ep);
                ps_unwind32(c, frame, 0, rec_a, 0);
                local_unwind32(c, frame, lvl, cookie, eh4);
                reg[3] = enclosing;
                u32 saved_esp = *(u32 *)ptr32(frame - 8u);
                ps_jump32(c, handler, saved_esp, ebp, 0);
            }
        }
        lvl = (i32)enclosing;
    }
    ps_free32(ep);
    return 1; /* ExceptionContinueSearch */
}

/* MSVC x86 C++ EH (__CxxFrameHandler / __CxxFrameHandler3). EAX holds FuncInfo*. */
static void cxx_unwind32(Cpu *c, u32 fi_a, u32 frame, i32 target) {
    const u32 *fi = (const u32 *)ptr32(fi_a);
    u32 max_state = fi[1], map_a = fi[2];
    if (!map_a) return;
    i32 *state_p = (i32 *)ptr32(frame + 8u);
    u32 ebp = frame + 12u;
    for (int guard = 0; guard < 512; guard++) {
        i32 cur = *state_p;
        if (cur <= target || cur < 0 || (u32)cur >= max_state) break;
        const u32 *ent = (const u32 *)ptr32(map_a + (u32)cur * 8u);
        i32 to_state = (i32)ent[0];
        u32 action = ent[1];
        *state_p = to_state;
        if (action) ps_call32_ebp(c, action, ebp, 0, NULL);
    }
}

static bool cxx_type_matches32(u32 catch_td, u32 throw_td) {
    if (!catch_td) return true; /* catch(...) */
    if (!throw_td) return false;
    if (catch_td == throw_td) return true;
    const char *a = (const char *)ptr32(catch_td + 8u);
    const char *b = (const char *)ptr32(throw_td + 8u);
    return a && b && !strcmp(a, b);
}

static u32 cxx_frame_handler32(Cpu *c, u32 fi_a, u32 rec_a, u32 frame, u32 ctx_a) {
    (void)ctx_a;
    u32 *rec = (u32 *)ptr32(rec_a);
    if (!fi_a) return 1;
    if (rec[1] & 0x66u) {
        cxx_unwind32(c, fi_a, frame, -1);
        return 1;
    }
    if (rec[0] != 0xE06D7363u) return 1;
    const u32 *fi = (const u32 *)ptr32(fi_a);
    u32 ntry = fi[3], try_a = fi[4];
    i32 cur_state = *(i32 *)ptr32(frame + 8u);
    u32 ebp = frame + 12u;
    u32 exc_obj = rec[4] >= 2 ? rec[6] : 0;
    u32 throw_info = rec[4] >= 3 ? rec[7] : 0;
    u32 cta_a = throw_info ? *(const u32 *)ptr32(throw_info + 12u) : 0;
    u32 nct = cta_a ? *(const u32 *)ptr32(cta_a) : 0;
    for (u32 i = 0; i < ntry; i++) {
        const u32 *tb = (const u32 *)ptr32(try_a + i * 20u);
        i32 tlo = (i32)tb[0], thi = (i32)tb[1];
        u32 ncatches = tb[3], handlers_a = tb[4];
        if (cur_state < tlo || cur_state > thi) continue;
        for (u32 j = 0; j < ncatches; j++) {
            const u32 *ht = (const u32 *)ptr32(handlers_a + j * 16u);
            u32 adjectives = ht[0], ptype = ht[1];
            i32 disp_obj = (i32)ht[2];
            u32 catch_addr = ht[3];
            u32 matched_ct = 0;
            bool match = !ptype;
            if (!match && cta_a) {
                for (u32 k = 0; k < nct; k++) {
                    u32 ct_a = *(const u32 *)ptr32(cta_a + 4u + k * 4u);
                    if (!ct_a) continue;
                    u32 td = *(const u32 *)ptr32(ct_a + 4u);
                    if (cxx_type_matches32(ptype, td)) { match = true; matched_ct = ct_a; break; }
                }
            }
            if (!match) continue;
            if (disp_obj && exc_obj) {
                u32 dst = ebp + (u32)disp_obj;
                if (adjectives & 8u) { /* HT_IsReference */
                    *(u32 *)ptr32(dst) = exc_obj;
                } else if (matched_ct) {
                    u32 props = *(const u32 *)ptr32(matched_ct);
                    u32 sz = *(const u32 *)ptr32(matched_ct + 20u);
                    u32 copy_fn = *(const u32 *)ptr32(matched_ct + 24u);
                    if ((props & 1u) || !copy_fn) {
                        if (sz) memcpy((void *)ptr32(dst), (void *)ptr32(exc_obj), sz);
                    } else {
                        u64 keep_ecx = c->r[RCX];
                        c->r[RCX] = dst;
                        u32 args1[1] = {exc_obj};
                        ps_call32_ebp(c, copy_fn, ebp, 1, args1);
                        c->r[RCX] = keep_ecx;
                    }
                }
            }
            ps_unwind32(c, frame, 0, rec_a, 0);
            cxx_unwind32(c, fi_a, frame, tlo - 1);
            *(i32 *)ptr32(frame + 8u) = thi + 1;
            u32 saved_esp = *(u32 *)ptr32(frame - 4u);
            u32 cont = ps_call32_ebp(c, catch_addr, ebp, 0, NULL);
            ps_jump32(c, cont, saved_esp, ebp, 0);
        }
    }
    return 1;
}

/* ---- Struct layout marshalling helpers (32-bit <-> 64-bit) ---- */
static void ov32_to_64(const u32 *s, u64 *d) {
    d[0] = s[0]; d[1] = s[1]; d[2] = (u64)s[2] | ((u64)s[3] << 32); d[3] = s[4];
}
static void ov64_to_32(const u64 *s, u32 *d) {
    d[0] = (u32)s[0]; d[1] = (u32)s[1]; d[2] = (u32)s[2]; d[3] = (u32)(s[2] >> 32); d[4] = (u32)s[3];
}
static void sysinfo64_to_32(const u8 *s, u8 *d) {
    memset(d, 0, 36);
    u16 arch = 0; /* PROCESSOR_ARCHITECTURE_INTEL */
    u32 pg = 4096, lo = 0x10000u, hi = 0x7FFEFFFFu, mask = (u32)*(const u64 *)(s + 24);
    u32 n = *(const u32 *)(s + 32), ty = 586, gr = 65536;
    memcpy(d + 0, &arch, 2); memcpy(d + 4, &pg, 4); memcpy(d + 8, &lo, 4); memcpy(d + 12, &hi, 4);
    memcpy(d + 16, &mask, 4); memcpy(d + 20, &n, 4); memcpy(d + 24, &ty, 4); memcpy(d + 28, &gr, 4);
}
static void si32_to_64(const u32 *s, u8 *d) {
    memset(d, 0, 104);
    u32 sz = 104; memcpy(d, &sz, 4);
    u64 p1 = ptr32(s[1]), p2 = ptr32(s[2]), p3 = ptr32(s[3]);
    memcpy(d + 8, &p1, 8); memcpy(d + 16, &p2, 8); memcpy(d + 24, &p3, 8);
    memcpy(d + 32, s + 4, 28);
    memcpy(d + 60, &s[11], 4);
    u16 sw = (u16)s[12]; memcpy(d + 64, &sw, 2);
    u64 h0 = s[14], h1 = s[15], h2 = s[16];
    memcpy(d + 80, &h0, 8); memcpy(d + 88, &h1, 8); memcpy(d + 96, &h2, 8);
}
static void si64_to_32(const u8 *s, u32 *d) {
    memset(d, 0, 68);
    d[0] = 68;
    d[11] = *(const u32 *)(s + 60);
    d[12] = *(const u16 *)(s + 64);
    d[14] = (u32)*(const u64 *)(s + 80);
    d[15] = (u32)*(const u64 *)(s + 88);
    d[16] = (u32)*(const u64 *)(s + 96);
}
static void msg32_to_64(const u32 *s, u64 *d) {
    d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = (u64)(i64)(i32)s[3];
    ((u32 *)(d + 4))[0] = s[4]; ((u32 *)(d + 4))[1] = s[5]; ((u32 *)(d + 5))[0] = s[6]; ((u32 *)(d + 5))[1] = 0;
}
static void msg64_to_32(const u64 *s, u32 *d) {
    d[0] = (u32)s[0]; d[1] = (u32)s[1]; d[2] = (u32)s[2]; d[3] = (u32)s[3];
    d[4] = ((const u32 *)(s + 4))[0]; d[5] = ((const u32 *)(s + 4))[1]; d[6] = ((const u32 *)(s + 5))[0];
}

u64 ps_api32(Cpu *c, const char *name, ApiFn fn, u32 *pop) {
    u32 *a = (void *)ptr32(c->r[RSP] + 4);
#define IS(n) (!strcmp(name, #n))
#define PTR(i) ((void *)ptr32(a[i]))

    /* ---- CRT data export getters ---- */
    if (!strncmp(name, "__p_", 4) && data32(name + 4)) return data32(name + 4);
    if (IS(__mb_cur_max_func) || IS(___mb_cur_max_func)) return 1;
    if (IS(_errno)) return (u64)(crt32 + 10);
    if (IS(__doserrno)) return (u64)(crt32 + 13);
    if (IS(__acrt_iob_func) || IS(__iob_func))
        return (u64)iob32 + (IS(__acrt_iob_func) ? 32u * a[0] : 0u);
    if (IS(GetCommandLineA) || IS(GetCommandLineW))
        return crt32[7 + IS(GetCommandLineW)];
    if (IS(_get_narrow_winmain_command_line)) {
        char *p = (char *)ptr32(crt32[7]); bool q = false;
        while (*p && (q || (*p != ' ' && *p != '\t'))) { if (*p == '"') q = !q; p++; }
        while (*p == ' ' || *p == '\t') p++;
        return (u64)p;
    }
    if (IS(_get_wide_winmain_command_line)) {
        u16 *p = (u16 *)ptr32(crt32[8]); bool q = false;
        while (*p && (q || (*p != ' ' && *p != '\t'))) { if (*p == '"') q = !q; p++; }
        while (*p == ' ' || *p == '\t') p++;
        return (u64)p;
    }
    if (IS(_get_initial_narrow_environment)) return crt32[3];
    if (IS(_get_initial_wide_environment)) return crt32[4];
    if (IS(_get_environ)) { if (a[0]) *(u32 *)PTR(0) = crt32[3]; return 0; }
    if (IS(_get_wenviron)) { if (a[0]) *(u32 *)PTR(0) = crt32[4]; return 0; }
    if (IS(_get_pgmptr)) { if (a[0]) *(u32 *)PTR(0) = *(u32 *)ptr32(crt32[1]); return 0; }
    if (IS(__getmainargs) || IS(__wgetmainargs)) {
        *(u32 *)PTR(0) = crt32[0];
        *(u32 *)PTR(1) = crt32[1 + IS(__wgetmainargs)];
        *(u32 *)PTR(2) = crt32[3 + IS(__wgetmainargs)];
        return 0;
    }
    if (IS(GetEnvironmentStrings) || IS(GetEnvironmentStringsA) || IS(GetEnvironmentStringsW)) {
        bool wide = IS(GetEnvironmentStringsW);
        env_blocks();
        u64 src = wide ? api_GetEnvironmentStringsW(c) : api_GetEnvironmentStringsA(c);
        if (!src) return 0;
        size_t len = 0;
        if (wide) { const u16 *p = (const u16 *)src; while (p[len] || p[len + 1]) len++; len = (len + 2) * 2; }
        else { const char *p = (const char *)src; while (p[len] || p[len + 1]) len++; len += 2; }
        void *dst = ps_alloc32(len);
        if (dst) memcpy(dst, (void *)src, len);
        free((void *)src);
        return (u64)dst;
    }
    if (IS(FreeEnvironmentStringsA) || IS(FreeEnvironmentStringsW)) {
        *pop = 4; ps_free32(PTR(0)); return 1;
    }

    /* ---- SEH, C++ EH, setjmp/longjmp, x86 CRT helpers ---- */
    if (IS(_except_handler3)) return except_handler_common32(c, a[0], a[1], a[2], 0, false);
    if (IS(_except_handler4)) return except_handler_common32(c, a[0], a[1], a[2], eh4_module_cookie(a[1]), true);
    if (IS(_except_handler4_common)) {
        u32 cookie = a[0] ? *(u32 *)PTR(0) : 0;
        return except_handler_common32(c, a[2], a[3], a[4], cookie, true);
    }
    if (IS(_local_unwind2)) { local_unwind32(c, a[0], (i32)a[1], 0, false); return 0; }
    if (IS(_local_unwind4)) { local_unwind32(c, a[1], (i32)a[2], a[0] ? *(u32 *)PTR(0) : 0, true); return 0; }
    if (IS(_global_unwind2)) { ps_unwind32(c, a[0], 0, 0, 0); return 0; }
    if (IS(RtlUnwind)) {
        *pop = 16;
        ps_unwind32(c, a[0], a[1], a[2], a[3]);
        return a[3];
    }
    if (IS(_seh_longjmp_unwind) || IS(_seh_longjmp_unwind4)) {
        *pop = 4;
        u32 *jb = PTR(0);
        if (jb && jb[6] && jb[6] != 0xFFFFFFFFu)
            local_unwind32(c, jb[6], (i32)jb[7], IS(_seh_longjmp_unwind4) ? jb[8] : 0, IS(_seh_longjmp_unwind4));
        return 0;
    }
    if (IS(RaiseException)) {
        c->rip = *(a - 1);
        c->r[RSP] += 20;
        ps_except32(c, a[0], a[1], a[2], PTR(3));
    }
    if (IS(_CxxThrowException)) {
        c->rip = *(a - 1);
        c->r[RSP] += 12;
        u32 args3[3] = {0x19930520u, a[0], a[1]};
        ps_except32(c, 0xE06D7363u, 1u, 3u, args3);
    }
    if (IS(__CxxFrameHandler) || IS(__CxxFrameHandler3))
        return cxx_frame_handler32(c, (u32)c->r[RAX], a[0], a[1], a[2]);
    if (IS(_ftol) || IS(_ftol2) || IS(_ftol2_sse)) {
        double v = c->st[c->top].v;
        c->ftag &= (u8)~(1u << c->top);
        c->top = (c->top + 1) & 7;
        i64 r = (v >= -9223372036854775808.0 && v < 9223372036854775808.0) ? (i64)v : (i64)0x8000000000000000ULL;
        c->r[RDX] = (u32)((u64)r >> 32);
        return (u32)(u64)r;
    }
    if (IS(_setjmp) || IS(setjmp) || IS(_setjmp3) || IS(__intrinsic_setjmp)) {
        u32 *jb = PTR(0);
        jb[0] = (u32)c->r[RBP]; jb[1] = (u32)c->r[RBX]; jb[2] = (u32)c->r[RDI]; jb[3] = (u32)c->r[RSI];
        jb[4] = (u32)(c->r[RSP] + 4); jb[5] = *(a - 1);
        jb[6] = *(u32 *)ptr32(c->r[RFS]);
        jb[7] = (jb[6] && jb[6] != 0xFFFFFFFFu) ? *(u32 *)ptr32(jb[6] + 12u) : 0xFFFFFFFFu;
        jb[8] = 0x56433230u; jb[9] = 0;
        if (IS(_setjmp3) && a[1] >= 1) {
            jb[9] = a[2];
            if (a[1] >= 2) jb[7] = a[3];
            for (u32 k = 2; k < a[1] && k < 8; k++) jb[8 + k] = a[2 + k];
        }
        return 0;
    }
    if (IS(longjmp)) {
        u32 *jb = PTR(0);
        u32 val = a[1] ? a[1] : 1;
        if (jb[6] && jb[6] != 0xFFFFFFFFu && *(u32 *)ptr32(c->r[RFS]) != jb[6])
            ps_unwind32(c, jb[6], 0, 0, val);
        c->r[RBX] = jb[1]; c->r[RDI] = jb[2]; c->r[RSI] = jb[3];
        ps_jump32(c, jb[5], jb[4], jb[0], val);
    }
    if (IS(__dllonexit)) {
        u32 fn_a = a[0];
        u32 *pbeg = PTR(1), *pend = PTR(2);
        if (!pbeg || !pend) return 0;
        u32 beg = *pbeg, end = *pend;
        u32 count = end >= beg ? (end - beg) / 4 : 0;
        u32 *arr = (u32 *)ptr32(beg);
        u32 *narr = ps_realloc32(arr, ((u64)count + 2) * 4);
        if (!narr) return 0;
        narr[count] = fn_a; narr[count + 1] = 0;
        *pbeg = (u32)(u64)narr;
        *pend = (u32)(u64)(narr + count + 1);
        return fn_a;
    }
    if (IS(_initterm) || IS(_initterm_e)) {
        for (u32 *p = PTR(0), *end = PTR(1); p < end; p++)
            if (*p) {
                u32 v = (u32)PS_CALL(c, *p, 0);
                if (v && IS(_initterm_e)) return v;
            }
        return 0;
    }
    if (!strcmp(name, "??1type_info@@UAE@XZ")) return 0;
    if (!strcmp(name, "?terminate@@YAXXZ")) ps_exit(3);
    if (IS(_chkstk) || IS(__chkstk) || IS(___chkstk_ms)) return c->r[RAX];

    /* ---- PE32 Memory, Heap, VirtualAlloc, BSTR ---- */
    if (IS(malloc)) return (u64)ps_alloc32(a[0]);
    if (IS(calloc)) return (u64)ps_alloc32((u64)a[0] * a[1]);
    if (IS(realloc)) return (u64)ps_realloc32(PTR(0), a[1]);
    if (IS(_recalloc)) return (u64)ps_realloc32(PTR(0), (u64)a[1] * a[2]);
    if (IS(_expand)) return ps_size32(PTR(0)) >= a[1] ? a[0] : 0;
    if (IS(free)) { ps_free32(PTR(0)); return 0; }
    if (IS(_msize)) return ps_size32(PTR(0));
    if (IS(_aligned_malloc)) {
        u32 sz = a[0], al = a[1] < 16 ? 16 : a[1];
        u8 *raw = ps_alloc32((u64)sz + al + 16);
        if (!raw) return 0;
        u64 p = ((u64)raw + 16 + al - 1) & ~((u64)al - 1);
        ((u32 *)p)[-1] = (u32)(u64)raw; ((u32 *)p)[-2] = sz;
        return p;
    }
    if (IS(_aligned_free)) { if (a[0]) ps_free32((void *)ptr32(((u32 *)PTR(0))[-1])); return 0; }
    if (IS(_aligned_realloc)) {
        u32 old = a[0], sz = a[1], al = a[2] < 16 ? 16 : a[2];
        u8 *raw = ps_alloc32((u64)sz + al + 16);
        if (!raw) return 0;
        u64 p = ((u64)raw + 16 + al - 1) & ~((u64)al - 1);
        ((u32 *)p)[-1] = (u32)(u64)raw; ((u32 *)p)[-2] = sz;
        if (old) { u32 osz = ((u32 *)ptr32(old))[-2]; memcpy((void *)p, (void *)ptr32(old), osz < sz ? osz : sz); ps_free32((void *)ptr32(((u32 *)ptr32(old))[-1])); }
        return p;
    }
    if (IS(_strdup) || IS(strdup)) return a[0] ? dup32(PTR(0), false) : 0;
    if (IS(_wcsdup) || IS(wcsdup)) return a[0] ? dup32(PTR(0), true) : 0;
    if (IS(HeapCreate)) { *pop = 12; return 0x10000; }
    if (IS(HeapDestroy)) { *pop = 4; return 1; }
    if (IS(HeapAlloc)) { *pop = 12; return (u64)ps_alloc32(a[2]); }
    if (IS(HeapReAlloc)) { *pop = 16; return (u64)ps_realloc32(PTR(2), a[3]); }
    if (IS(HeapFree)) { *pop = 12; ps_free32(PTR(2)); return 1; }
    if (IS(HeapSize)) { *pop = 12; return ps_size32(PTR(2)); }
    if (IS(HeapValidate) || IS(HeapLock) || IS(HeapUnlock)) { *pop = IS(HeapValidate) ? 12 : 4; return 1; }
    if (IS(HeapCompact)) { *pop = 8; return 4096; }
    if (IS(LocalAlloc) || IS(GlobalAlloc)) { *pop = 8; return (u64)ps_alloc32(a[1]); }
    if (IS(LocalReAlloc) || IS(GlobalReAlloc)) { *pop = 12; return (u64)ps_realloc32(PTR(0), a[1]); }
    if (IS(LocalFree) || IS(GlobalFree)) { *pop = 4; ps_free32(PTR(0)); return 0; }
    if (IS(LocalSize) || IS(GlobalSize)) { *pop = 4; return ps_size32(PTR(0)); }
    if (IS(CoTaskMemAlloc)) { *pop = 4; return (u64)ps_alloc32(a[0]); }
    if (IS(CoTaskMemRealloc)) { *pop = 8; return (u64)ps_realloc32(PTR(0), a[1]); }
    if (IS(CoTaskMemFree)) { *pop = 4; ps_free32(PTR(0)); return 0; }
    if (IS(SysAllocString)) { *pop = 4; return a[0] ? bstr_alloc(PTR(0), (u32)len16(PTR(0)) * 2) : 0; }
    if (IS(SysAllocStringLen)) { *pop = 8; return bstr_alloc(a[0] ? PTR(0) : NULL, a[1] * 2); }
    if (IS(SysFreeString)) { *pop = 4; if (a[0]) ps_free32((u8 *)PTR(0) - 8); return 0; }
    if (IS(SysStringLen)) { *pop = 4; return a[0] ? ((u32 *)PTR(0))[-1] / 2 : 0; }
    if (IS(VariantInit)) { *pop = 4; memset(PTR(0), 0, 16); return 0; }
    if (IS(VariantClear)) {
        *pop = 4;
        u8 *v = PTR(0);
        if (v) {
            u16 vt = 0; memcpy(&vt, v, 2);
            if (vt == 8) { u32 p = *(u32 *)(v + 8); if (p) ps_free32((u8 *)ptr32(p) - 8); }
            memset(v, 0, 16);
        }
        return 0;
    }
    if (IS(VirtualAlloc) || IS(VirtualAllocEx)) {
        bool ex = IS(VirtualAllocEx);
        *pop = ex ? 20 : 16;
        u32 addr = a[ex ? 1 : 0], sz = a[ex ? 2 : 1], fl = a[ex ? 3 : 2], prot = a[ex ? 4 : 3];
        if (!sz) return fail(c, E_PARAM);
        if (addr && !(fl & 0x2000u)) {
            u64 lo = ptr32(addr) & ~4095ull, hi = (ptr32(addr) + sz + 4095ull) & ~4095ull;
            pthread_rwlock_wrlock(&g_rl);
            Region *r = region_at(lo);
            if (r && hi <= r->base + r->size) {
                bool ok = region_protect(r, lo, hi, (u8)prot);
                pthread_rwlock_unlock(&g_rl);
                return ok ? (u32)lo : fail_errno(c);
            }
            pthread_rwlock_unlock(&g_rl);
            protect(lo, hi - lo, prot_of(prot) & ~PROT_EXEC);
            return (u32)lo;
        }
        u64 n = ((u64)sz + (addr & 0xffffu) + 65535ull) & ~65535ull;
        int pr = (fl & 0x1000u) ? (prot_of(prot) & ~PROT_EXEC) : PROT_NONE;
        void *p = ps_arena_map32(addr & ~0xffffu, n, pr);
        if (!p) return fail(c, E_MEM);
        region_add((u64)p, n, prot, 0x20000, (fl & 0x1000u) != 0, NULL);
        return (u64)p;
    }
    if (IS(VirtualFree) || IS(VirtualFreeEx)) {
        bool ex = IS(VirtualFreeEx);
        *pop = ex ? 16 : 12;
        u64 addr = ptr32(a[ex ? 1 : 0]);
        u32 sz = a[ex ? 2 : 1], fl = a[ex ? 3 : 2];
        ps_code_changed();
        pthread_rwlock_wrlock(&g_rl);
        Region *r = region_at(addr);
        if (r) {
            u64 lo = (fl & 0x8000u) || !sz ? r->base : (addr & ~4095ull);
            u64 hi = (fl & 0x8000u) || !sz ? r->base + r->size : ((addr + sz + 4095ull) & ~4095ull);
            if (hi <= r->base + r->size) {
                region_protect(r, lo, hi, 0);
                if (fl & 0x8000u) {
                    /* Remove region record without unmapping the 4 GiB arena */
                    for (Region **pp = &g_regions; *pp; pp = &(*pp)->next) if (*pp == r) { *pp = r->next; free(r->commit); free(r); break; }
                }
            }
            pthread_rwlock_unlock(&g_rl);
            return 1;
        }
        pthread_rwlock_unlock(&g_rl);
        return 1;
    }
    if (IS(VirtualProtectEx)) {
        *pop = 20;
        u64 args[4] = {ptr32(a[1]), a[2], a[3], ptr32(a[4])};
        u64 *save = c->args32; c->args32 = args;
        u64 r = api_VirtualProtect(c);
        c->args32 = save;
        return r;
    }
    if (IS(VirtualQuery) || IS(VirtualQueryEx)) {
        bool ex = IS(VirtualQueryEx);
        *pop = ex ? 16 : 12;
        u64 addr = ptr32(a[ex ? 1 : 0]) & ~4095ull;
        u32 *out = PTR(ex ? 2 : 1);
        u32 len = a[ex ? 3 : 2];
        if (len < 28 || !out) return fail(c, 24);
        memset(out, 0, 28);
        out[0] = (u32)addr;
        Module *m = ps_module_at(addr);
        pthread_rwlock_rdlock(&g_rl);
        Region *r = region_at(addr);
        if (r) {
            u32 p = r->commit[(addr - r->base) / 4096];
            u64 end = addr + 4096;
            while (end < r->base + r->size && r->commit[(end - r->base) / 4096] == p) end += 4096;
            out[1] = (u32)r->base; out[2] = r->prot; out[3] = (u32)(end - addr);
            out[4] = p ? 0x1000u : 0x2000u; out[5] = p; out[6] = r->type;
            pthread_rwlock_unlock(&g_rl);
            return 28;
        }
        pthread_rwlock_unlock(&g_rl);
        if (m) {
            out[1] = (u32)(u64)m->base; out[2] = 0x80u; out[3] = (u32)((u64)m->base + m->size - addr);
            out[4] = 0x1000u; out[5] = 0x40u; out[6] = 0x1000000u;
            return 28;
        }
        if (addr >= c->stack_map && addr < c->stack_hi) {
            out[1] = (u32)c->stack_map; out[2] = 4u; out[3] = (u32)(c->stack_hi - addr);
            out[4] = 0x1000u; out[5] = 4u; out[6] = 0x20000u;
            return 28;
        }
        out[3] = 4096; out[4] = 0x10000u; out[5] = 1u;
        return 28;
    }
    if (IS(MapViewOfFile) || IS(MapViewOfFileEx)) {
        bool ex = IS(MapViewOfFileEx);
        *pop = ex ? 24 : 20;
        HOBJ o = h_get(c, a[0], T_MAP);
        if (!o) return 0;
        u64 off = ((u64)a[2] << 32) | a[3];
        if (off >= o->size) return fail(c, E_PARAM);
        u64 len = a[4] ? a[4] : o->size - off;
        if (!len || len > o->size - off) return fail(c, E_PARAM);
        u64 pre = off & (g_pg - 1);
        bool wr = (a[1] & 2u) != 0, cow = (a[1] & 1u) && !wr;
        void *slot = ps_arena_map32(ex ? a[5] : 0, len + pre, PROT_NONE);
        if (!slot) return fail(c, E_MEM);
        void *p = mmap(slot, (size_t)(len + pre), PROT_READ | (wr || cow ? PROT_WRITE : 0), MAP_FIXED | (cow ? MAP_PRIVATE : MAP_SHARED), o->fd, (off_t)(off - pre));
        if (p == MAP_FAILED) return fail_errno(c);
        u64 rlen = (len + pre + g_pg - 1) & ~(g_pg - 1);
        region_add((u64)p, rlen, wr ? 4 : 2, 0x40000, true, o);
        o = NULL;
        return (u64)p + pre;
    }
    if (IS(UnmapViewOfFile)) {
        *pop = 4;
        u64 addr = ptr32(a[0]);
        pthread_rwlock_wrlock(&g_rl);
        for (Region **pp = &g_regions; *pp; pp = &(*pp)->next) {
            Region *r = *pp;
            if (addr - r->base < r->size) {
                mmap((void *)r->base, (size_t)r->size, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
                h_put(r->mapping);
                *pp = r->next; free(r->commit); free(r);
                pthread_rwlock_unlock(&g_rl);
                return 1;
            }
        }
        pthread_rwlock_unlock(&g_rl);
        return 1;
    }

    /* ---- Varargs & stdio formatting ---- */
    if (IS(printf)) return f_print(c, &g_files[1], ptr32(a[0]), false, (const void *)(a + 1), true);
    if (IS(wprintf)) return f_print(c, &g_files[1], ptr32(a[0]), true, (const void *)(a + 1), true);
    if (IS(vprintf)) return f_print(c, &g_files[1], ptr32(a[0]), false, PTR(1), true);
    if (IS(vwprintf)) return f_print(c, &g_files[1], ptr32(a[0]), true, PTR(1), true);
    if (IS(fprintf)) return f_print(c, file32(a[0]), ptr32(a[1]), false, (const void *)(a + 2), true);
    if (IS(fwprintf)) return f_print(c, file32(a[0]), ptr32(a[1]), true, (const void *)(a + 2), true);
    if (IS(vfprintf)) return f_print(c, file32(a[0]), ptr32(a[1]), false, PTR(2), true);
    if (IS(vfwprintf)) return f_print(c, file32(a[0]), ptr32(a[1]), true, PTR(2), true);
    if (IS(sprintf)) return s_print(c, ptr32(a[0]), ~0ull, ptr32(a[1]), false, (const void *)(a + 2), 2, ~0ull, true);
    if (IS(vsprintf)) return s_print(c, ptr32(a[0]), ~0ull, ptr32(a[1]), false, PTR(2), 2, ~0ull, true);
    if (IS(snprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), false, (const void *)(a + 3), 0, ~0ull, true);
    if (IS(vsnprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), false, PTR(3), 0, ~0ull, true);
    if (IS(_snprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), false, (const void *)(a + 3), 1, ~0ull, true);
    if (IS(_vsnprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), false, PTR(3), 1, ~0ull, true);
    if (IS(_snwprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), true, (const void *)(a + 3), 1, ~0ull, true);
    if (IS(_vsnwprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), true, PTR(3), 1, ~0ull, true);
    if (IS(swprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), true, (const void *)(a + 3), 0, ~0ull, true);
    if (IS(vswprintf)) return s_print(c, ptr32(a[0]), a[1], ptr32(a[2]), true, PTR(3), 0, ~0ull, true);
    if (IS(wsprintfA)) return s_print(c, ptr32(a[0]), 1025, ptr32(a[1]), false, (const void *)(a + 2), 1, ~0ull, false);
    if (IS(wsprintfW)) return s_print(c, ptr32(a[0]), 1025, ptr32(a[1]), true, (const void *)(a + 2), 1, ~0ull, true);
    if (IS(wvsprintfA)) { *pop = 12; return s_print(c, ptr32(a[0]), 1025, ptr32(a[1]), false, PTR(2), 1, ~0ull, false); }
    if (IS(wvsprintfW)) { *pop = 12; return s_print(c, ptr32(a[0]), 1025, ptr32(a[1]), true, PTR(2), 1, ~0ull, true); }
    if (IS(__stdio_common_vfprintf))
        return f_print(c, file32(a[2]), ptr32(a[3]), false, PTR(5), false);
    if (IS(__stdio_common_vfwprintf))
        return f_print(c, file32(a[2]), ptr32(a[3]), true, PTR(5), true);
    if (IS(__stdio_common_vsprintf))
        return s_print(c, ptr32(a[2]), a[3], ptr32(a[4]), false, PTR(6), (a[0] & 1) ? 1 : (a[0] & 2) ? 0 : 2, ~0ull, false);
    if (IS(__stdio_common_vswprintf))
        return s_print(c, ptr32(a[2]), a[3], ptr32(a[4]), true, PTR(6), (a[0] & 1) ? 1 : (a[0] & 2) ? 0 : 2, ~0ull, true);
    if (IS(__stdio_common_vsnprintf_s))
        return s_print(c, ptr32(a[2]), a[3], ptr32(a[5]), false, PTR(7), 0, a[4], false);
    if (IS(__stdio_common_vsnwprintf_s))
        return s_print(c, ptr32(a[2]), a[3], ptr32(a[5]), true, PTR(7), 0, a[4], true);
    if (IS(_scprintf)) { Out o = {0}; format(c, &o, ptr32(a[0]), false, (const void *)(a + 1), true); size_t n = o.n; free(o.p); return (u32)n; }
    if (IS(_vscprintf)) { Out o = {0}; format(c, &o, ptr32(a[0]), false, PTR(1), true); size_t n = o.n; free(o.p); return (u32)n; }
    if (IS(_scwprintf)) { Out o = {.w = true}; format(c, &o, ptr32(a[0]), true, (const void *)(a + 1), true); size_t n = o.n / 2; free(o.p); return (u32)n; }
    if (IS(_vscwprintf)) { Out o = {.w = true}; format(c, &o, ptr32(a[0]), true, PTR(1), true); size_t n = o.n / 2; free(o.p); return (u32)n; }
    if (IS(sscanf) || IS(swscanf)) {
        bool w = IS(swscanf);
        In in = w ? (In){.w = PTR(0), .left = ~0ull} : (In){.s = PTR(0), .left = ~0ull};
        u64 outp[32] = {0};
        for (int i = 0; i < 16; i++) outp[i] = ptr32(a[2 + i]);
        return scan(&in, ptr32(a[1]), w, outp, false);
    }
    if (IS(fscanf)) {
        In in = {.f = file32(a[0])};
        u64 outp[32] = {0};
        for (int i = 0; i < 16; i++) outp[i] = ptr32(a[2 + i]);
        return scan(&in, ptr32(a[1]), false, outp, false);
    }
    if (IS(__stdio_common_vsscanf)) {
        In in = {.s = PTR(2), .left = a[3] == ~0u ? ~0ull : a[3]};
        u32 *va = PTR(6);
        u64 outp[32] = {0};
        if (va) for (int i = 0; i < 16; i++) outp[i] = ptr32(va[i]);
        return scan(&in, ptr32(a[4]), false, outp, false);
    }

    /* ---- Special APIs with direct register / 32-bit-specific conventions ---- */
    if (IS(WSAStartup)) {
        *pop = 8;
        u8 *p = PTR(1);
        if (p) {
            memset(p, 0, 400);
            u16 v[2] = {(u16)a[0], 0x202};
            memcpy(p, v, 4);
            u16 m = 32767;
            memcpy(p + 390, &m, 2);
        }
        return 0;
    }
    if (IS(_getcwd) || IS(getcwd) || IS(_wgetcwd)) {
        bool w = IS(_wgetcwd);
        char t[PATH_MAX];
        if (!getcwd(t, sizeof t)) { set_errno(c, errno); return 0; }
        char *wp = win_path(c, t);
        u32 n = str_units(w, wp), cap = a[1];
        u64 d = ptr32(a[0]);
        if (!d) { d = (u64)ps_alloc32((u64)(n > cap ? n : cap) * (w ? 2 : 1)); if (!d) return 0; }
        else if (n > cap) { set_errno(c, ERANGE); return 0; }
        str_out(w, d, n, wp);
        return d;
    }
    if (IS(_fullpath) || IS(_wfullpath)) {
        bool w = IS(_wfullpath);
        char *fp = full_path(c, str_in(c, w, ptr32(a[1])));
        if (!fp) return 0;
        u32 n = str_units(w, fp), cap = a[2];
        u64 d = ptr32(a[0]);
        if (!d) { d = (u64)ps_alloc32((u64)n * (w ? 2 : 1)); if (!d) return 0; }
        else if (n > cap) return 0;
        str_out(w, d, n, fp);
        return d;
    }
    if (IS(CommandLineToArgvW)) {
        *pop = 8;
        int n = 0;
        char **v = split_args(str_in(c, true, ptr32(a[0])), &n);
        size_t total = (size_t)(n + 1) * 4;
        for (int i = 0; i < n; i++) total += (size_t)str_units(true, v[i]) * 2;
        u8 *mem = ps_alloc32(total);
        if (!mem) return 0;
        u32 *ptrs = (u32 *)mem;
        u8 *cur = mem + (size_t)(n + 1) * 4;
        for (int i = 0; i < n; i++) {
            u32 u = str_units(true, v[i]);
            str_out(true, (u64)cur, u, v[i]);
            ptrs[i] = (u32)(u64)cur;
            cur += (size_t)u * 2;
            free(v[i]);
        }
        free(v);
        if (a[1]) *(i32 *)PTR(1) = n;
        return (u64)mem;
    }
    if (IS(localeconv)) {
        static u32 lc32;
        if (!lc32) {
            u32 *m = need(ps_alloc32(128));
            u32 dot = dup32(".", false), none = dup32("", false);
            static const u16 wd[2] = {'.', 0}, wn[1] = {0};
            u32 wdot = dup32(wd, true), wnone = dup32(wn, true);
            m[0] = dot; for (int i = 1; i < 10; i++) m[i] = none;
            memset(m + 10, 127, 8);
            m[12] = wdot; for (int i = 13; i < 20; i++) m[i] = wnone;
            lc32 = (u32)(u64)m;
        }
        return lc32;
    }
    if (IS(SHGetKnownFolderPath)) {
        *pop = 16;
        u64 out64 = 0;
        u64 args4[4] = {ptr32(a[0]), a[1], a[2], (u64)&out64};
        u64 *save = c->args32; c->args32 = args4;
        u64 r = fn(c);
        c->args32 = save;
        if (r == 0 && out64) {
            u32 p32 = dup32((void *)out64, true);
            free((void *)out64);
            if (a[3]) *(u32 *)PTR(3) = p32;
        } else if (a[3]) *(u32 *)PTR(3) = 0;
        return r;
    }
    if (IS(AllocateAndInitializeSid)) {
        *pop = 44;
        u8 n = (u8)a[1];
        if (n > 8 || !a[10]) return fail(c, E_PARAM);
        u8 *sid = ps_alloc32(8u + 4u * n);
        if (!sid) return fail(c, E_MEM);
        sid[0] = 1; sid[1] = n;
        if (a[0]) memcpy(sid + 2, PTR(0), 6);
        for (u8 i = 0; i < n; i++) memcpy(sid + 8 + 4 * i, &a[2 + i], 4);
        *(u32 *)PTR(10) = (u32)(u64)sid;
        return 1;
    }
    if (IS(FreeSid)) {
        *pop = 4;
        if (a[0]) ps_free32(PTR(0));
        return 0;
    }
    if (IS(qsort) || IS(qsort_s)) {
        /* In-place heapsort keeps every compared element inside the 32-bit guest array. */
        bool has_ctx = IS(qsort_s);
        u8 *base = PTR(0);
        u32 n = a[1], sz = a[2], cmp = a[3], ctx = has_ctx ? a[4] : 0;
        if (base && n > 1 && sz) {
            u8 *tmp = need(malloc(sz));
            for (u32 start = n / 2; start-- > 0; ) {
                u32 root = start;
                while (root * 2 + 1 < n) {
                    u32 child = root * 2 + 1;
                    if (child + 1 < n) {
                        u32 pa = (u32)(u64)(base + (u64)child * sz), pb = (u32)(u64)(base + (u64)(child + 1) * sz);
                        i32 cr = has_ctx ? (i32)PS_CALL(c, cmp, ctx, pa, pb) : (i32)PS_CALL(c, cmp, pa, pb);
                        if (cr < 0) child++;
                    }
                    u32 pr = (u32)(u64)(base + (u64)root * sz), pc = (u32)(u64)(base + (u64)child * sz);
                    i32 cr = has_ctx ? (i32)PS_CALL(c, cmp, ctx, pr, pc) : (i32)PS_CALL(c, cmp, pr, pc);
                    if (cr < 0) { memcpy(tmp, base + (u64)root * sz, sz); memcpy(base + (u64)root * sz, base + (u64)child * sz, sz); memcpy(base + (u64)child * sz, tmp, sz); root = child; }
                    else break;
                }
            }
            for (u32 end = n - 1; end > 0; end--) {
                memcpy(tmp, base, sz); memcpy(base, base + (u64)end * sz, sz); memcpy(base + (u64)end * sz, tmp, sz);
                u32 root = 0;
                while (root * 2 + 1 < end) {
                    u32 child = root * 2 + 1;
                    if (child + 1 < end) {
                        u32 pa = (u32)(u64)(base + (u64)child * sz), pb = (u32)(u64)(base + (u64)(child + 1) * sz);
                        i32 cr = has_ctx ? (i32)PS_CALL(c, cmp, ctx, pa, pb) : (i32)PS_CALL(c, cmp, pa, pb);
                        if (cr < 0) child++;
                    }
                    u32 pr = (u32)(u64)(base + (u64)root * sz), pc = (u32)(u64)(base + (u64)child * sz);
                    i32 cr = has_ctx ? (i32)PS_CALL(c, cmp, ctx, pr, pc) : (i32)PS_CALL(c, cmp, pr, pc);
                    if (cr < 0) { memcpy(tmp, base + (u64)root * sz, sz); memcpy(base + (u64)root * sz, base + (u64)child * sz, sz); memcpy(base + (u64)child * sz, tmp, sz); root = child; }
                    else break;
                }
            }
            free(tmp);
        }
        return 0;
    }
    if (IS(GetProcAddress)) {
        *pop = 8;
        Module *m = mod_of(ptr32(a[0]));
        if (!m) return fail(c, E_MOD);
        u64 v = ps_proc(m, a[1] < 65536 ? NULL : PTR(1), a[1]);
        if (!v) { if (a[1] >= 65536) snprintf(ps_not_found, sizeof ps_not_found, "%s from %s", (const char *)PTR(1), m->name); else snprintf(ps_not_found, sizeof ps_not_found, "#%u from %s", a[1], m->name); }
        return v ? v : fail(c, E_PROC);
    }
    if (IS(InitializeCriticalSection) || IS(InitializeCriticalSectionAndSpinCount)
     || IS(InitializeCriticalSectionEx) || IS(DeleteCriticalSection)
     || IS(EnterCriticalSection) || IS(TryEnterCriticalSection) || IS(LeaveCriticalSection)
     || IS(RtlInitializeCriticalSection) || IS(RtlDeleteCriticalSection)
     || IS(RtlEnterCriticalSection) || IS(RtlLeaveCriticalSection)) {
        u32 *s = PTR(0);
        *pop = IS(InitializeCriticalSectionEx) ? 12 : IS(InitializeCriticalSectionAndSpinCount) ? 8 : 4;
        if (IS(EnterCriticalSection) || IS(RtlEnterCriticalSection)) {
            if (ALOAD(s + 3) != tid(c)) {
                lock32(s + 4);
                __atomic_store_n(s + 3, tid(c), __ATOMIC_SEQ_CST);
            }
            s[2]++;
            return 0;
        }
        if (IS(TryEnterCriticalSection)) {
            if (ALOAD(s + 3) == tid(c)) { s[2]++; return 1; }
            u32 zero = 0;
            if (!__atomic_compare_exchange_n(s + 4, &zero, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return 0;
            __atomic_store_n(s + 3, tid(c), __ATOMIC_SEQ_CST);
            s[2] = 1;
            return 1;
        }
        if (IS(LeaveCriticalSection) || IS(RtlLeaveCriticalSection)) {
            if (s[2] && !--s[2]) {
                __atomic_store_n(s + 3, 0, __ATOMIC_SEQ_CST);
                unlock32(s + 4);
            }
            return 0;
        }
        memset(s, 0, 24);
        return (IS(InitializeCriticalSectionAndSpinCount) || IS(InitializeCriticalSectionEx)) ? 1 : 0;
    }
    if (IS(_wtoi)) {
        u64 args[3] = {ptr32(a[0]), 0, 10};
        u64 *save = c->args32; c->args32 = args;
        u64 r = wcsto(c, 0);
        c->args32 = save;
        return r;
    }
    if (IS(_endthread)) {
        u64 args[1] = {0};
        u64 *save = c->args32; c->args32 = args;
        api_ExitThread(c);
        c->args32 = save;
        return 0;
    }
    if (IS(FormatMessageA) || IS(FormatMessageW)) {
        *pop = 28;
        bool wide = IS(FormatMessageW);
        u32 fl = a[0], cap = a[5];
        u64 dst_arg = a[4];
        const char *msg = err_text(a[2]);
        if (fl & 0x100u) { /* FORMAT_MESSAGE_ALLOCATE_BUFFER */
            u32 n = str_units(wide, msg) + 1;
            void *buf = ps_alloc32((u64)n * (wide ? 2 : 1));
            if (!buf) return fail(c, E_MEM);
            u32 r = str_out(wide, (u64)buf, n, msg);
            *(u32 *)ptr32(dst_arg) = (u32)(u64)buf;
            return r;
        }
        return str_out(wide, ptr32(dst_arg), cap, msg);
    }
    if (IS(time) || IS(_time32) || IS(_time64)) {
        time_t t = time(NULL);
        if (IS(_time64)) {
            if (a[0]) *(i64 *)PTR(0) = (i64)t;
            c->r[RDX] = (u32)((u64)(i64)t >> 32);
            return (u32)(u64)(i64)t;
        }
        if (a[0]) *(u32 *)PTR(0) = (u32)t;
        return (u32)t;
    }
    if (IS(localtime) || IS(_localtime32) || IS(_localtime64) || IS(gmtime) || IS(_gmtime32) || IS(_gmtime64)) {
        bool is64 = IS(_localtime64) || IS(_gmtime64);
        bool isgmt = IS(gmtime) || IS(_gmtime32) || IS(_gmtime64);
        time_t t = a[0] ? (is64 ? (time_t)*(const i64 *)PTR(0) : (time_t)*(const i32 *)PTR(0)) : 0;
        struct tm g;
        if (isgmt) gmtime_r(&t, &g); else localtime_r(&t, &g);
        if (!crt32[15]) crt32[15] = (u32)(u64)need(ps_alloc32(36));
        i32 *o = (i32 *)ptr32(crt32[15]);
        o[0] = g.tm_sec; o[1] = g.tm_min; o[2] = g.tm_hour; o[3] = g.tm_mday;
        o[4] = g.tm_mon; o[5] = g.tm_year; o[6] = g.tm_wday; o[7] = g.tm_yday; o[8] = g.tm_isdst;
        return crt32[15];
    }
    if (IS(fopen_s) || IS(_wfopen_s)) {
        u64 f = f_open(c, str_in(c, IS(_wfopen_s), ptr32(a[1])), str_in(c, IS(_wfopen_s), ptr32(a[2])));
        if (a[0]) *(u32 *)PTR(0) = file32_of(f);
        return f ? 0 : (u32)*c_errno(c);
    }
    if (IS(CreateThread) || IS(_beginthreadex) || IS(_beginthread)) {
        bool ct = IS(CreateThread), btx = IS(_beginthreadex);
        if (ct) *pop = 24;
        u32 id = 0;
        u64 h = ct || btx ? thread_start(c, a[1], ptr32(a[2]), a[3], a[4], &id)
                          : thread_start(c, a[1], ptr32(a[0]), a[2], 0, NULL);
        if (h && (ct || btx) && a[5]) *(u32 *)PTR(5) = id;
        return h;
    }

    /* MENUITEMINFO has five DWORDs followed by handles, item data,
     * text and its length. The host only uses the submenu and text. */
    if (IS(GetMenuItemInfoA) || IS(GetMenuItemInfoW) || IS(SetMenuItemInfoA) || IS(SetMenuItemInfoW) ||
        IS(InsertMenuItemA) || IS(InsertMenuItemW)) {
        *pop = 16;
        u32 *mi = PTR(3);
        if (!mi || mi[0] < 44) return fail(c, E_PARAM);
        u64 wide[10] = {0};
        memcpy(wide, mi, 20);
        wide[3] = mi[5]; wide[7] = ptr32(mi[9]); wide[8] = mi[10];
        u64 args[] = {a[0], a[1], a[2], (u64)wide};
        u64 *prev = c->args32;
        c->args32 = args;
        u64 result = fn(c);
        c->args32 = prev;
        if (result && (IS(GetMenuItemInfoA) || IS(GetMenuItemInfoW))) {
            memcpy(mi + 2, (u8 *)wide + 8, 12);
            mi[5] = (u32)wide[3]; mi[10] = (u32)wide[8];
        }
        return result;
    }

    /* ---- General Signature-Table Thunk Generator ---- */
    const Import32 *imp = find_import32(name);
    if (!imp) ps_fatal(0xc0000139, "no PE32 thunk for %s", name);

    u64 args[20] = {0};
    u64 ov_buf[2][4]; u32 ov_arg[2] = {0}; int ov_n = 0;
    u64 io_buf[2]; u32 io_arg = 0;
    u64 oa_buf[6], oa_us[2];
    u64 us_buf[2]; u32 us_arg = 0;
    u64 sa_buf[2][3]; int sa_n = 0;
    u8 si_buf[104]; u32 si_arg = 0;
    u8 pi_buf[24]; u32 pi_arg = 0;
    u8 sys_buf[48]; u32 sys_arg = 0;
    u64 msg_buf[6]; u32 msg_arg = 0;
    u64 h_tmp[8]; u32 h_arg[8]; bool h_is_ptr[8]; int h_n = 0;
    u64 *harr_tmp = NULL;
    double fp_save[4];
    int fp_n = 0;
    u32 sp_idx = 0;

    const char *signature = sig_pool + imp->offset + strlen(name) + 1;
    for (int j = 0; signature[j]; j++) {
        char k = signature[j];
        switch (k) {
        case 'i': args[j] = a[sp_idx++]; break;
        case 's': args[j] = (u64)(i64)(i32)a[sp_idx++]; break;
        case 'q': args[j] = (u64)a[sp_idx] | ((u64)a[sp_idx + 1] << 32); sp_idx += 2; break;
        case 'r': { /* resource name or MAKEINTRESOURCE */
            u32 v = a[sp_idx++];
            args[j] = v <= 65535 ? v : ptr32(v);
            break;
        }
        case 'p': case 'c': args[j] = ptr32(a[sp_idx++]); break;
        case 'h': {
            u32 v = a[sp_idx++];
            args[j] = v >= 0xfffffffeu ? (u64)(i64)(i32)v : (u64)v;
            break;
        }
        case 'f': {
            float fv = 0; memcpy(&fv, &a[sp_idx++], 4);
            if (fp_n < 4) { fp_save[fp_n] = c->x[fp_n].f[0]; c->x[fp_n].q[0] = 0; c->x[fp_n].s[0] = fv; fp_n++; }
            memcpy(&args[j], &fv, 4);
            break;
        }
        case 'd': {
            double dv = 0; u64 bits = (u64)a[sp_idx] | ((u64)a[sp_idx + 1] << 32); sp_idx += 2;
            memcpy(&dv, &bits, 8);
            if (fp_n < 4) { fp_save[fp_n] = c->x[fp_n].f[0]; c->x[fp_n].f[0] = dv; fp_n++; }
            args[j] = bits;
            break;
        }
        case 'F': {
            u32 v = a[sp_idx++];
            args[j] = v ? gf_ptr(file32(v)) : 0;
            break;
        }
        case 'o': {
            u32 v = a[sp_idx++];
            if (v && ov_n < 2) { ov32_to_64((u32 *)ptr32(v), ov_buf[ov_n]); ov_arg[ov_n] = v; args[j] = (u64)ov_buf[ov_n]; ov_n++; }
            else args[j] = 0;
            break;
        }
        case 'I': {
            u32 v = a[sp_idx++];
            if (v) { io_buf[0] = 0; io_buf[1] = 0; io_arg = v; args[j] = (u64)io_buf; }
            else args[j] = 0;
            break;
        }
        case 'O': {
            u32 v = a[sp_idx++];
            if (v) {
                u32 *o32 = (u32 *)ptr32(v);
                memset(oa_buf, 0, sizeof oa_buf);
                oa_buf[0] = 48; oa_buf[1] = o32[1];
                if (o32[2]) {
                    u32 *u32p = (u32 *)ptr32(o32[2]);
                    oa_us[0] = u32p[0]; oa_us[1] = ptr32(u32p[1]);
                    oa_buf[2] = (u64)oa_us;
                }
                oa_buf[3] = o32[3]; oa_buf[4] = ptr32(o32[4]); oa_buf[5] = ptr32(o32[5]);
                args[j] = (u64)oa_buf;
            } else args[j] = 0;
            break;
        }
        case 'U': {
            u32 v = a[sp_idx++];
            if (v) {
                u32 *u32p = (u32 *)ptr32(v);
                us_buf[0] = u32p[0]; us_buf[1] = ptr32(u32p[1]);
                us_arg = v; args[j] = (u64)us_buf;
            } else args[j] = 0;
            break;
        }
        case 'S': {
            u32 v = a[sp_idx++];
            if (v && sa_n < 2) {
                u32 *s32 = (u32 *)ptr32(v);
                sa_buf[sa_n][0] = 24; sa_buf[sa_n][1] = ptr32(s32[1]); sa_buf[sa_n][2] = s32[2];
                args[j] = (u64)sa_buf[sa_n]; sa_n++;
            } else args[j] = 0;
            break;
        }
        case 'V': {
            u32 v = a[sp_idx++];
            if (v) { memset(sys_buf, 0, sizeof sys_buf); sys_arg = v; args[j] = (u64)sys_buf; }
            else args[j] = 0;
            break;
        }
        case 'T': {
            u32 v = a[sp_idx++];
            if (v) { si32_to_64((u32 *)ptr32(v), si_buf); si_arg = v; args[j] = (u64)si_buf; }
            else args[j] = 0;
            break;
        }
        case 'K': {
            u32 v = a[sp_idx++];
            if (v) { memset(pi_buf, 0, sizeof pi_buf); pi_arg = v; args[j] = (u64)pi_buf; }
            else args[j] = 0;
            break;
        }
        case 'G': {
            u32 v = a[sp_idx++];
            if (v) { msg32_to_64((u32 *)ptr32(v), msg_buf); msg_arg = v; args[j] = (u64)msg_buf; }
            else args[j] = 0;
            break;
        }
        case 'H': case 'P': {
            u32 v = a[sp_idx++];
            if (v && h_n < 8) {
                u32 init = *(u32 *)ptr32(v);
                h_tmp[h_n] = (k == 'P') ? ptr32(init) : (u64)init;
                h_arg[h_n] = v; h_is_ptr[h_n] = (k == 'P');
                args[j] = (u64)&h_tmp[h_n];
                h_n++;
            } else args[j] = 0;
            break;
        }
        case 'A': {
            u32 v = a[sp_idx++];
            u32 cnt = j > 0 ? (u32)args[j - 1] : 0;
            if (v && cnt && cnt <= 256) {
                harr_tmp = need(malloc(cnt * sizeof(u64)));
                u32 *src = (u32 *)ptr32(v);
                for (u32 i = 0; i < cnt; i++) harr_tmp[i] = src[i] >= 0xfffffffeu ? (u64)(i64)(i32)src[i] : (u64)src[i];
                args[j] = (u64)harr_tmp;
            } else args[j] = 0;
            break;
        }
        default: args[j] = a[sp_idx++]; break;
        }
    }

    if (imp->cc == 0) *pop = sp_idx * 4u;
    u64 *save = c->args32;
    c->args32 = args;
    u64 result = fn(c);
    c->args32 = save;

    /* Copy back marshalled out-parameters */
    for (int i = 0; i < ov_n; i++) ov64_to_32(ov_buf[i], (u32 *)ptr32(ov_arg[i]));
    if (io_arg) { u32 *d = (u32 *)ptr32(io_arg); d[0] = (u32)io_buf[0]; d[1] = (u32)io_buf[1]; }
    if (us_arg) { u32 *d = (u32 *)ptr32(us_arg); d[0] = (u32)us_buf[0]; d[1] = (u32)us_buf[1]; }
    if (sys_arg) sysinfo64_to_32(sys_buf, (u8 *)ptr32(sys_arg));
    if (si_arg && (IS(GetStartupInfoA) || IS(GetStartupInfoW))) si64_to_32(si_buf, (u32 *)ptr32(si_arg));
    if (pi_arg) {
        u32 *d = (u32 *)ptr32(pi_arg);
        d[0] = (u32)*(u64 *)(pi_buf + 0); d[1] = (u32)*(u64 *)(pi_buf + 8);
        d[2] = *(u32 *)(pi_buf + 16); d[3] = *(u32 *)(pi_buf + 20);
    }
    if (msg_arg) msg64_to_32(msg_buf, (u32 *)ptr32(msg_arg));
    for (int i = 0; i < h_n; i++) {
        u64 val = h_tmp[i];
        if (h_is_ptr[i] && val && (val < ps_bias || val >= ps_bias + 0xfff00000ull))
            *(u32 *)ptr32(h_arg[i]) = arena_str32(val, false);
        else
            *(u32 *)ptr32(h_arg[i]) = (u32)val;
    }
    free(harr_tmp);

    /* Marshal return value */
    if (IS(_putenv) || IS(putenv) || IS(_wputenv) || IS(_putenv_s) || IS(_wputenv_s) || IS(SetEnvironmentVariableA) || IS(SetEnvironmentVariableW)) sync_env32();
    if (imp->ret == 'q') {
        c->r[RDX] = (u32)(result >> 32);
    } else if (imp->ret == 'd' || imp->ret == 'f') {
        double rv = imp->ret == 'f' ? (double)c->x[0].s[0] : c->x[0].f[0];
        c->top = (c->top - 1) & 7;
        c->ftag |= (u8)(1u << c->top);
        c->st[c->top] = (X87){.v = rv};
    } else if (imp->ret == 's') {
        result = arena_str32(result, false);
    } else if (imp->ret == 'w') {
        result = arena_str32(result, true);
    } else if (imp->ret == 'F') {
        result = file32_of(result);
    }
    for (int i = 0; i < fp_n; i++) c->x[i].f[0] = fp_save[i];
    return result;
#undef IS
#undef PTR
}
