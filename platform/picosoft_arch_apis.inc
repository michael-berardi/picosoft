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
    pthread_mutex_lock(&g_slist_mu);
    u64 old = ps_bias ? ptr32(*(u32 *)head) : head[1];
    if (ps_bias) {
        *(u32 *)item = *(u32 *)head;
        *(u32 *)head = (u32)(u64)item;
        ((u16 *)head)[2]++;
        ((u16 *)head)[3]++;
    } else {
        *item = old;
        head[1] = (u64)item;
        head[0]++;
    }
    pthread_mutex_unlock(&g_slist_mu);
    return old;
}
API(InterlockedPopEntrySList) {
    u64 *head = P(u64, 0);
    pthread_mutex_lock(&g_slist_mu);
    u64 item = 0;
    if (ps_bias) {
        u32 p = *(u32 *)head;
        if (p) { item = ptr32(p); *(u32 *)head = *(u32 *)item; ((u16 *)head)[2]--; ((u16 *)head)[3]++; }
    } else {
        item = head[1];
        if (item) { head[1] = *(u64 *)item; head[0]--; }
    }
    pthread_mutex_unlock(&g_slist_mu);
    return item;
}
API(InterlockedFlushSList) {
    u64 *head = P(u64, 0);
    pthread_mutex_lock(&g_slist_mu);
    u64 old;
    if (ps_bias) {
        old = ptr32(*(u32 *)head);
        *(u32 *)head = 0;
        ((u16 *)head)[2] = 0;
    } else {
        old = head[1];
        head[1] = 0;
        head[0] = 0;
    }
    pthread_mutex_unlock(&g_slist_mu);
    return old;
}
API(QueryDepthSList) {
    u64 *head = P(u64, 0);
    return ps_bias ? ((u16 *)head)[2] : (u16)head[0];
}

API(_get_environ) { (void)c; env_blocks(); *P(u64, 0) = (u64)g_cenv; return 0; }
API(_get_wenviron) { (void)c; env_blocks(); *P(u64, 0) = (u64)g_wenv; return 0; }
API(__p___initenv) { (void)c; env_blocks(); return (u64)&g_cenv; }
API(__p__iob) { (void)c; return (u64)g_iob; }
static int g_mb_cur_max = 1;
static long g_timezone_val = 0;
API(__p___mb_cur_max) { (void)c; return (u64)&g_mb_cur_max; }
API(__p__timezone) { (void)c; struct timespec t; struct tm l; clock_gettime(CLOCK_REALTIME, &t); localtime_r(&t.tv_sec, &l); g_timezone_val = -(l.tm_gmtoff - (l.tm_isdst > 0 ? 3600 : 0)); return (u64)&g_timezone_val; }

AW(GetDateFormat) {
    u16 *st = P(u16, 2);
    struct tm t;
    if (st) { memset(&t, 0, sizeof t); t.tm_year = st[0] - 1900; t.tm_mon = st[1] - 1; t.tm_mday = st[3]; }
    else { time_t now = time(NULL); localtime_r(&now, &t); }
    char buf[64];
    snprintf(buf, sizeof buf, "%02d/%02d/%04d", t.tm_mon + 1, t.tm_mday, t.tm_year + 1900);
    if (!A(4) || !U(5)) return str_units(W, buf) + 1;
    return str_out(W, A(4), U(5), buf) + 1;
}
AW(GetTimeFormat) {
    u16 *st = P(u16, 2);
    struct tm t;
    if (st) { memset(&t, 0, sizeof t); t.tm_hour = st[4]; t.tm_min = st[5]; t.tm_sec = st[6]; }
    else { time_t now = time(NULL); localtime_r(&now, &t); }
    char buf[64];
    snprintf(buf, sizeof buf, "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
    if (!A(4) || !U(5)) return str_units(W, buf) + 1;
    return str_out(W, A(4), U(5), buf) + 1;
}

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
API(_CxxThrowException) { (void)c; ps_fatal(0xE06D7363u, "unhandled C++ exception"); }
API(__CxxFrameHandler) { (void)c; return 1; }
API(__CxxFrameHandler3) { (void)c; return 1; }
API(_ftol) { (void)c; return 0; }
API(_ftol2) { (void)c; return 0; }
API(_ftol2_sse) { (void)c; return 0; }
API(_setjmp3) { (void)c; return 0; }
static u64 api_type_info_dtor(__attribute__((unused)) Cpu *c) { return 0; }
SECT const ApiDef def_type_info_dtor = {"??1type_info@@UAE@XZ", api_type_info_dtor};

AW(SHGetFileInfo) {
    const char *path = str_in(c, W, A(0));
    u32 fa = U(1), cb = U(3), flags = U(4);
    u8 *psfi = P(u8, 2);
    if (!path) return 0;
    struct stat st;
    char *hp = host_path(c, path);
    bool exists = hp && !stat(hp, &st);
    if (!exists && !(flags & 0x10u)) return 0; /* SHGFI_USEFILEATTRIBUTES */
    if (flags & 0x2000u) { /* SHGFI_EXETYPE */
        if (!exists) return 0;
        u8 hdr[64] = {0};
        int fd = open(hp, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return 0;
        ssize_t n = read(fd, hdr, sizeof hdr);
        u32 pe = n >= 64 ? *(u32 *)(hdr + 0x3C) : 0;
        u16 sub = 0;
        if (n >= 64 && hdr[0] == 'M' && hdr[1] == 'Z' && pe && pread(fd, hdr, 4, pe) == 4 && !memcmp(hdr, "PE\0\0", 4)) {
            if (pread(fd, &sub, 2, pe + 24 + 68) != 2) sub = 3;
            close(fd);
            return sub == 2 ? 0x00044550u : 0x00004550u; /* PE GUI vs console */
        }
        close(fd);
        return 0;
    }
    if (psfi && cb) {
        memset(psfi, 0, cb);
        u32 attr = exists ? attrs_of(&st, hp) : fa;
        size_t attr_off = ps_bias ? 8 : 12;
        size_t name_off = ps_bias ? 12 : 16;
        if (cb >= attr_off + 4) memcpy(psfi + attr_off, &attr, 4);
        if ((flags & 0x200u) && cb >= name_off + (W ? 520 : 260)) {
            const char *base = path;
            for (const char *q = path; *q; q++) if (*q == '\\' || *q == '/') base = q + 1;
            str_cut(W, (u64)(psfi + name_off), 260, base);
        }
    }
    return 1;
}
AW(FindWindowEx) { (void)c; (void)W; return 0; }
AW(SetClassLong) { (void)c; (void)W; return 0; }
AW(GetPrivateProfileString) {
    char *sec = str_in(c, W, A(0)), *key = str_in(c, W, A(1)), *def = str_in(c, W, A(2)), *file = A(5) ? PATHARG(5) : NULL;
    u32 cap = U(4);
    if (!A(3) || !cap) return 0;
    if (file && sec && key) {
        FILE *fp = fopen(file, "r");
        if (fp) {
            char line[1024];
            bool in_sec = false;
            size_t klen = strlen(key);
            while (fgets(line, sizeof line, fp)) {
                char *s = line;
                while (*s == ' ' || *s == '\t') s++;
                char *e = s + strlen(s);
                while (e > s && (e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
                if (*s == '[') {
                    char *rb = strchr(s, ']');
                    if (rb) { *rb = 0; in_sec = !strcasecmp(s + 1, sec); }
                } else if (in_sec && !strncasecmp(s, key, klen) && s[klen] == '=') {
                    fclose(fp);
                    return str_out(W, A(3), cap, s + klen + 1);
                }
            }
            fclose(fp);
        }
    }
    return str_out(W, A(3), cap, def ? def : "");
}
AW(WritePrivateProfileString) {
    char *sec = str_in(c, W, A(0)), *key = str_in(c, W, A(1)), *val = str_in(c, W, A(2)), *file = A(3) ? PATHARG(3) : NULL;
    if (!file || !sec) return 1;
    FILE *fp = fopen(file, "a");
    if (!fp) return fail_errno(c);
    if (key && val) fprintf(fp, "[%s]\r\n%s=%s\r\n", sec, key, val);
    fclose(fp);
    return 1;
}

static const char *extra_folder(u32 id) {
    switch (id & 0xff) {
    case 0x02: return "C:\\users\\user\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu\\Programs";
    case 0x0b: return "C:\\users\\user\\AppData\\Roaming\\Microsoft\\Windows\\Start Menu";
    case 0x16: return "C:\\ProgramData\\Microsoft\\Windows\\Start Menu";
    case 0x17: return "C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs";
    case 0x19: return "C:\\users\\Public\\Desktop";
    case 0x29: return "C:\\windows\\SysWOW64";
    case 0x2b: return "C:\\Program Files\\Common Files";
    case 0x2c: return "C:\\Program Files (x86)\\Common Files";
    case 0x00: case 0x10: return "C:\\users\\user\\Desktop";
    case 0x05: return "C:\\users\\user\\Documents";
    case 0x1a: return "C:\\users\\user\\AppData\\Roaming";
    case 0x1c: return "C:\\users\\user\\AppData\\Local";
    case 0x23: return "C:\\ProgramData";
    case 0x24: return "C:\\windows";
    case 0x25: return "C:\\windows\\system32";
    case 0x26: return "C:\\Program Files";
    case 0x2a: return "C:\\Program Files (x86)";
    case 0x28: return "C:\\users\\user";
    }
    return NULL;
}
API(SHCloneSpecialIDList) {
    const char *f = extra_folder(U(1));
    if (!f) return 0;
    char *h = host_path(c, f);
    if (h) {
        for (char *p = h + strlen(g_c) + 1; (p = strchr(p, '/')); p++) { *p = 0; mkdir(h, 0755); *p = '/'; }
        mkdir(h, 0755);
    }
    size_t n = strlen(f) + 1;
    u8 *pidl = ps_bias ? need(ps_alloc32(n + 8)) : need(calloc(1, n + 8));
    u16 cb = (u16)(n + 4);
    memcpy(pidl, &cb, 2);
    pidl[2] = 0x50; pidl[3] = 0x53; /* PicoSoft PIDL marker */
    memcpy(pidl + 4, f, n);
    return (u64)pidl;
}
AW(SHGetPathFromIDList) {
    u8 *pidl = P(u8, 0);
    if (!pidl || !A(1) || pidl[2] != 0x50 || pidl[3] != 0x53) return 0;
    str_cut(W, A(1), 260, (const char *)(pidl + 4));
    return 1;
}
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
