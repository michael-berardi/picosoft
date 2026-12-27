/* Additional Win32/NT/CRT functions needed by ARM64 and i686 Windows programs. */

API(CharNextW) { u16 *s = P(u16, 0); return (u64)(*s ? s + 1 : s); }
API(CharNextA) { u8 *s = P(u8, 0); return (u64)(*s ? s + 1 : s); }
API(CharPrevW) { u64 st = A(0), cur = A(1); return cur > st ? cur - 2 : st; }
API(CharPrevA) { u64 st = A(0), cur = A(1); return cur > st ? cur - 1 : st; }

API(GlobalMemoryStatus) {
    u64 t = (u64)sysconf(_SC_PHYS_PAGES) * (u64)sysconf(_SC_PAGESIZE);
    if (ps_bias) {
        u32 *q = P(u32, 0), cap = t > 0x7FFFFFFFu ? 0x7FFFFFFFu : (u32)t;
        q[0] = 32; q[1] = 50; q[2] = cap; q[3] = cap / 2; q[4] = cap; q[5] = cap / 2; q[6] = 0x7FFE0000u; q[7] = 0x70000000u;
    } else {
        u64 *q = P(u64, 0);
        ((u32 *)q)[0] = 56; ((u32 *)q)[1] = 50;
        q[1] = t; q[2] = t / 2; q[3] = t * 2; q[4] = t; q[5] = 1ull << 47; q[6] = 1ull << 46;
    }
    return 0;
}

API(InterlockedIncrement) { return (u32)__atomic_add_fetch(P(i32, 0), 1, __ATOMIC_SEQ_CST); }
API(InterlockedDecrement) { return (u32)__atomic_sub_fetch(P(i32, 0), 1, __ATOMIC_SEQ_CST); }
API(InterlockedExchange) { return (u32)__atomic_exchange_n(P(i32, 0), I(1), __ATOMIC_SEQ_CST); }
API(InterlockedExchangeAdd) { return (u32)__atomic_fetch_add(P(i32, 0), I(1), __ATOMIC_SEQ_CST); }
API(InterlockedCompareExchange) {
    i32 exp = I(2);
    __atomic_compare_exchange_n(P(i32, 0), &exp, I(1), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return (u32)exp;
}

static pthread_mutex_t g_slist_mu = PTHREAD_MUTEX_INITIALIZER;
API(InterlockedPushEntrySList) {
    u64 *head = P(u64, 0), *item = P(u64, 1);
    if (!head || !item) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u64 old = ps_bias ? ptr32(*(u32 *)head) : head[0];
    if (ps_bias) {
        *(u32 *)item = *(u32 *)head;
        *(u32 *)head = (u32)(u64)item;
        ((u16 *)head)[2]++;
        ((u16 *)head)[3]++;
    } else {
        *item = old;
        head[0] = (u64)item;
        head[1]++;
    }
    pthread_mutex_unlock(&g_slist_mu);
    return old;
}
API(InterlockedPopEntrySList) {
    u64 *head = P(u64, 0);
    if (!head) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u64 item = 0;
    if (ps_bias) {
        u32 p = *(u32 *)head;
        if (p) { item = ptr32(p); *(u32 *)head = *(u32 *)item; if (((u16 *)head)[2]) ((u16 *)head)[2]--; ((u16 *)head)[3]++; }
    } else {
        item = head[0];
        if (item) { head[0] = *(u64 *)item; if (head[1]) head[1]--; }
    }
    pthread_mutex_unlock(&g_slist_mu);
    return item;
}
API(InterlockedFlushSList) {
    u64 *head = P(u64, 0);
    if (!head) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u64 old;
    if (ps_bias) {
        old = ptr32(*(u32 *)head);
        *(u32 *)head = 0;
        ((u16 *)head)[2] = 0;
    } else {
        old = head[0];
        head[0] = 0;
        head[1] = 0;
    }
    pthread_mutex_unlock(&g_slist_mu);
    return old;
}
API(QueryDepthSList) {
    u64 *head = P(u64, 0);
    if (!head) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u16 d = ps_bias ? ((u16 *)head)[2] : (u16)head[1];
    pthread_mutex_unlock(&g_slist_mu);
    return d;
}

API(_get_environ) { (void)c; env_blocks(); *P(u64, 0) = (u64)g_cenv; return 0; }
API(_get_wenviron) { (void)c; env_blocks(); *P(u64, 0) = (u64)g_wenv; return 0; }
API(__p___initenv) { (void)c; env_blocks(); return (u64)&g_cenv; }
API(__p__iob) { (void)c; return (u64)g_iob; }
static int g_mb_cur_max = 1;
static long g_timezone_val = 0;
API(__p___mb_cur_max) { (void)c; return (u64)&g_mb_cur_max; }
API(__p__timezone) { (void)c; struct timespec t; struct tm l; clock_gettime(CLOCK_REALTIME, &t); localtime_r(&t.tv_sec, &l); g_timezone_val = -(l.tm_gmtoff - (l.tm_isdst > 0 ? 3600 : 0)); return (u64)&g_timezone_val; }

static u64 bstr_alloc(const void *src, u32 bytes) {
    u8 *p = ps_bias ? need(ps_alloc32((u64)bytes + 16)) : need(malloc((size_t)bytes + 16));
    memset(p, 0, 8);
    memcpy(p + 4, &bytes, 4);
    if (src && bytes) memcpy(p + 8, src, bytes);
    else if (bytes) memset(p + 8, 0, bytes);
    memset(p + 8 + bytes, 0, 2);
    return (u64)(p + 8);
}
API(SysAllocStringByteLen) { return bstr_alloc(A(0) ? P(void, 0) : NULL, U(1)); }
API(SysStringByteLen) { return A(0) ? P(u32, 0)[-1] : 0; }
API(VariantCopy) {
    u8 *dst = P(u8, 0), *src = P(u8, 1);
    if (!dst || !src) return 0x80070057u;
    if (dst == src) return 0;
    size_t vsz = ps_bias ? 16 : 24;
    u16 dvt = 0, svt = 0;
    memcpy(&dvt, dst, 2);
    memcpy(&svt, src, 2);
    if (dvt == 8) {
        u64 old = ps_bias ? ptr32(*(u32 *)(dst + 8)) : *(u64 *)(dst + 8);
        if (old) { if (ps_bias) ps_free32((u8 *)old - 8); else free((u8 *)old - 8); }
    }
    memcpy(dst, src, vsz);
    if (svt == 8) {
        u64 s = ps_bias ? ptr32(*(u32 *)(src + 8)) : *(u64 *)(src + 8);
        u64 dup = 0;
        if (s) { u32 bytes = ((u32 *)s)[-1]; dup = bstr_alloc((void *)s, bytes); }
        if (ps_bias) { u32 d32 = (u32)dup; memcpy(dst + 8, &d32, 4); }
        else memcpy(dst + 8, &dup, 8);
    }
    return 0;
}

/* PE32 SEH & MSVC x86 CRT entry points (dispatched in ps_api32 when ps_bias != 0). */
API(_except_handler3) { (void)c; return 1; }
API(_except_handler4) { (void)c; return 1; }
API(_except_handler4_common) { (void)c; return 1; }
API(_local_unwind2) { (void)c; return 0; }
API(_local_unwind4) { (void)c; return 0; }
API(_global_unwind2) { (void)c; return 0; }
API(_seh_longjmp_unwind) { (void)c; return 0; }
API(_seh_longjmp_unwind4) { (void)c; return 0; }
API(_ftol) { (void)c; return 0; }
API(_ftol2) { (void)c; return 0; }
API(_ftol2_sse) { (void)c; return 0; }
API(_setjmp3) { (void)c; return 0; }
static u64 api_type_info_dtor32(__attribute__((unused)) Cpu *c) { return 0; }
SECT const ApiDef def_type_info_dtor32 = {"??1type_info@@UAE@XZ", api_type_info_dtor32};

AW(SetClassLong) { (void)c; (void)W; return 0; }

API(IIDFromString) {
    char *s = str_in(c, true, A(0));
    u8 *g = P(u8, 1);
    if (!s || !g) return 0x80070057u;
    unsigned d1, d2, d3, b[8];
    if (sscanf(s, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}",
               &d1, &d2, &d3, &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &b[6], &b[7]) != 11)
        return 0x800401F3u;
    u32 a1 = d1; u16 a2 = (u16)d2, a3 = (u16)d3;
    memcpy(g, &a1, 4); memcpy(g + 4, &a2, 2); memcpy(g + 6, &a3, 2);
    for (int i = 0; i < 8; i++) g[8 + i] = (u8)b[i];
    return 0;
}
API(ExitWindowsEx) { return fail(c, E_ACCESS); }
