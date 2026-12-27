/* Additional Win32/NT/CRT functions needed by ARM64 and i686 Windows programs. */

API(NtQueryVolumeInformationFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1);
    u8 *buf = P(u8, 2);
    u32 len = U(3), cls = U(4);
    if (!o) return 0xC0000008u;
    struct stat st;
    if (fstat(o->fd, &st)) return status_of(err_of(errno));
    switch (cls) {
    case 1: { /* FileFsVolumeInformation */
        static const u16 lbl[8] = {'P','i','c','o','S','o','f','t'};
        if (len < 18) return 0xC0000023u;
        memset(buf, 0, len < 34 ? len : 34);
        u32 ser = 0x5049434Fu, llen = 16;
        memcpy(buf + 8, &ser, 4);
        memcpy(buf + 12, &llen, 4);
        u32 avail = len - 18, cp = avail < 16 ? avail : 16;
        memcpy(buf + 18, lbl, cp);
        return nt_done(io, avail < 16 ? 0x80000005u : 0u, 18 + cp);
    }
    case 3: /* FileFsSizeInformation */
    case 7: { /* FileFsFullSizeInformation */
        u32 need_len = cls == 3 ? 24 : 32;
        if (len < need_len) return 0xC0000023u;
        struct statvfs v;
        if (fstatvfs(o->fd, &v)) return status_of(err_of(errno));
        u64 bsz = v.f_frsize ? v.f_frsize : 4096;
        u64 tot = v.f_blocks, avail = v.f_bavail, free_b = v.f_bfree;
        u32 spc = (u32)(bsz / 512 ? bsz / 512 : 1), bps = 512;
        if (cls == 3) {
            memcpy(buf, &tot, 8); memcpy(buf + 8, &avail, 8);
            memcpy(buf + 16, &spc, 4); memcpy(buf + 20, &bps, 4);
        } else {
            memcpy(buf, &tot, 8); memcpy(buf + 8, &avail, 8); memcpy(buf + 16, &free_b, 8);
            memcpy(buf + 24, &spc, 4); memcpy(buf + 28, &bps, 4);
        }
        return nt_done(io, 0, need_len);
    }
    case 4: { /* FileFsDeviceInformation */
        if (len < 8) return 0xC0000023u;
        u32 dev = 7; /* FILE_DEVICE_DISK */
        if (o->pipe || o->anon_pipe || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) dev = 0x11; /* FILE_DEVICE_NAMED_PIPE */
        else if (o->tty || isatty(o->fd)) dev = 0x50; /* FILE_DEVICE_CONSOLE */
        u32 ch = 0x20; /* FILE_DEVICE_IS_MOUNTED */
        memcpy(buf, &dev, 4); memcpy(buf + 4, &ch, 4);
        return nt_done(io, 0, 8);
    }
    case 5: { /* FileFsAttributeInformation */
        static const u16 ntfs[4] = {'N','T','F','S'};
        if (len < 12) return 0xC0000023u;
        u32 attr = 0x80007u, maxc = 255, nlen = 8;
        memcpy(buf, &attr, 4); memcpy(buf + 4, &maxc, 4); memcpy(buf + 8, &nlen, 4);
        u32 avail = len - 12, cp = avail < 8 ? avail : 8;
        memcpy(buf + 12, ntfs, cp);
        return nt_done(io, avail < 8 ? 0x80000005u : 0u, 12 + cp);
    }
    }
    return 0xC0000003u;
}
ALIAS(ZwQueryVolumeInformationFile, NtQueryVolumeInformationFile)

API(NtReadFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0xC0000008u;
    u64 *io = P(u64, 4);
    void *buf = P(void, 5);
    u32 len = U(6);
    i64 *poff = P(i64, 7);
    ssize_t k;
    do {
        if (poff && *poff >= 0 && !o->tty && !o->pipe && !o->anon_pipe)
            k = pread(o->fd, buf, len, (off_t)*poff);
        else
            k = read(o->fd, buf, len);
    } while (k < 0 && errno == EINTR);
    if (k < 0 && errno == ESPIPE) do k = read(o->fd, buf, len); while (k < 0 && errno == EINTR);
    if (k < 0) return nt_done(io, status_of(err_of(errno)), 0);
    if (k == 0 && len > 0) {
        struct stat st;
        u32 stc = (!fstat(o->fd, &st) && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))) ? 0xC000014Bu : 0xC0000011u;
        return nt_done(io, stc, 0);
    }
    if (A(1)) { HOBJ ev = h_get(c, A(1), T_EVENT); if (ev) signal_obj(ev, true); }
    return nt_done(io, 0, (u64)k);
}
ALIAS(ZwReadFile, NtReadFile)

API(NtWriteFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0xC0000008u;
    u64 *io = P(u64, 4);
    const void *buf = P(void, 5);
    u32 len = U(6);
    i64 *poff = P(i64, 7);
    ssize_t k;
    do {
        if (poff && *poff >= 0 && !o->tty && !o->pipe && !o->anon_pipe)
            k = pwrite(o->fd, buf, len, (off_t)*poff);
        else
            k = write(o->fd, buf, len);
    } while (k < 0 && errno == EINTR);
    if (k < 0 && errno == ESPIPE) do k = write(o->fd, buf, len); while (k < 0 && errno == EINTR);
    if (k < 0) return nt_done(io, status_of(err_of(errno)), 0);
    if (A(1)) { HOBJ ev = h_get(c, A(1), T_EVENT); if (ev) signal_obj(ev, true); }
    return nt_done(io, 0, (u64)k);
}
ALIAS(ZwWriteFile, NtWriteFile)

AW(QueryDosDevice) {
    char *dev = A(0) ? str_in(c, W, A(0)) : NULL;
    u32 cap = U(2);
    if (!dev) {
        static const char all[] = "C:\0Z:\0";
        if (cap < 7) return fail(c, E_BUF);
        if (W) { u16 *o = P(u16, 1); for (int i = 0; i < 7; i++) o[i] = (u8)all[i]; }
        else memcpy(P(void, 1), all, 7);
        return 7;
    }
    const char *tgt = NULL;
    if (!strcasecmp(dev, "C:")) tgt = "\\Device\\HarddiskVolume1";
    else if (!strcasecmp(dev, "Z:")) tgt = "\\Device\\HarddiskVolume2";
    else return fail(c, E_NOFILE);
    u32 n = (u32)strlen(tgt) + 2;
    if (cap < n) return fail(c, E_BUF);
    if (W) { u16 *o = P(u16, 1); for (u32 i = 0; i < n - 1; i++) o[i] = (u8)tgt[i]; o[n - 1] = 0; }
    else { memcpy(P(char, 1), tgt, n - 1); P(char, 1)[n - 1] = 0; }
    return n;
}

CONST(IsThreadAFiber, 0)
CONST(GetLargePageMinimum, 0)
static atomic_bool g_file_apis_oem;
API(SetFileApisToOEM) { (void)c; atomic_store(&g_file_apis_oem, true); return 0; }
API(SetFileApisToANSI) { (void)c; atomic_store(&g_file_apis_oem, false); return 0; }

API(CompareFileTime) {
    u64 a = *P(u64, 0), b = *P(u64, 1);
    return a < b ? (u64)-1 : a > b ? 1 : 0;
}

API(FileTimeToDosDateTime) {
    struct timespec ts = ts_of(*P(u64, 0));
    time_t s = ts.tv_sec;
    struct tm g;
    gmtime_r(&s, &g);
    int yr = g.tm_year + 1900;
    if (yr < 1980 || yr > 2107) return fail(c, E_PARAM);
    u16 dt = (u16)(((yr - 1980) << 9) | ((g.tm_mon + 1) << 5) | g.tm_mday);
    u16 tm_v = (u16)((g.tm_hour << 11) | (g.tm_min << 5) | (g.tm_sec / 2));
    PUT(u16, 1, dt);
    PUT(u16, 2, tm_v);
    return 1;
}

API(DosDateTimeToFileTime) {
    u16 dt = (u16)U(0), tm_v = (u16)U(1);
    int yr = ((dt >> 9) & 0x7f) + 1980, mo = (dt >> 5) & 0x0f, dy = dt & 0x1f;
    int hr = (tm_v >> 11) & 0x1f, mn = (tm_v >> 5) & 0x3f, sc = (tm_v & 0x1f) * 2;
    if (mo < 1 || mo > 12 || dy < 1 || dy > 31 || hr > 23 || mn > 59 || sc > 59) return fail(c, E_PARAM);
    struct tm t = {.tm_year = yr - 1900, .tm_mon = mo - 1, .tm_mday = dy, .tm_hour = hr, .tm_min = mn, .tm_sec = sc};
    *P(u64, 2) = ft_of((struct timespec){timegm(&t), 0});
    return 1;
}

AW(GetDiskFreeSpace) {
    const char *p = A(0) ? PATHARG(0) : ".";
    struct statvfs v;
    if (statvfs(p, &v)) return fail_errno(c);
    u64 bsz = v.f_frsize ? v.f_frsize : 4096;
    u32 bps = 512, spc = (u32)(bsz / bps ? bsz / bps : 1);
    u32 free_c = v.f_bavail > 0x7fffffffu ? 0x7fffffffu : (u32)v.f_bavail;
    u32 tot_c = v.f_blocks > 0x7fffffffu ? 0x7fffffffu : (u32)v.f_blocks;
    PUT(u32, 1, spc); PUT(u32, 2, bps); PUT(u32, 3, free_c); PUT(u32, 4, tot_c);
    return 1;
}

AW(GetLogicalDriveStrings) {
    static const char drives[] = "C:\\\0Z:\\\0";
    u32 cap = U(0);
    if (!A(1) || cap < 9) return 9;
    if (W) { u16 *o = P(u16, 1); for (int i = 0; i < 9; i++) o[i] = (u8)drives[i]; }
    else memcpy(P(void, 1), drives, 9);
    return 8;
}

AW(MoveFileWithProgress) { return move(c, PATHARG(0), PATHARG(1), U(4)); }

API(CharUpperW) {
    u64 p = A(0);
    if (p < 0x10000) return (u64)towupper((wint_t)p);
    for (u16 *s = (u16 *)p; *s; s++) *s = (u16)towupper(*s);
    return p;
}
API(CharUpperA) {
    u64 p = A(0);
    if (p < 0x10000) return (u64)toupper((int)(u8)p);
    for (u8 *s = (u8 *)p; *s; s++) *s = (u8)toupper(*s);
    return p;
}
API(CharLowerW) {
    u64 p = A(0);
    if (p < 0x10000) return (u64)towlower((wint_t)p);
    for (u16 *s = (u16 *)p; *s; s++) *s = (u16)towlower(*s);
    return p;
}
API(CharLowerA) {
    u64 p = A(0);
    if (p < 0x10000) return (u64)tolower((int)(u8)p);
    for (u8 *s = (u8 *)p; *s; s++) *s = (u8)tolower(*s);
    return p;
}
API(CharNextW) { u16 *s = P(u16, 0); return (u64)(*s ? s + 1 : s); }
API(CharNextA) { u8 *s = P(u8, 0); return (u64)(*s ? s + 1 : s); }
API(CharPrevW) { u64 st = A(0), cur = A(1); return cur > st ? cur - 2 : st; }
API(CharPrevA) { u64 st = A(0), cur = A(1); return cur > st ? cur - 1 : st; }
API(CharPrevExA) { u64 st = A(1), cur = A(2); return cur > st ? cur - 1 : st; }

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

API(FindFirstStreamW) {
    const char *p = host_path(c, str_in(c, true, A(0)));
    struct stat st;
    if (stat(p, &st)) { fail_errno(c); return ~0ull; }
    fail(c, 38); /* ERROR_HANDLE_EOF: no alternate data streams on POSIX */
    return ~0ull;
}
API(FindNextStreamW) { return fail(c, 38); }
API(GetFileSecurityW) {
    const char *p = host_path(c, str_in(c, true, A(0)));
    struct stat st;
    if (stat(p, &st)) return fail_errno(c);
    return fail(c, E_UNSUP);
}
API(SetFileSecurityW) {
    const char *p = host_path(c, str_in(c, true, A(0)));
    struct stat st;
    if (stat(p, &st)) return fail_errno(c);
    return fail(c, E_UNSUP);
}

static u64 bstr_alloc(const void *src, u32 bytes) {
    u8 *p = ps_bias ? need(ps_alloc32((u64)bytes + 16)) : need(malloc((size_t)bytes + 16));
    memcpy(p + 4, &bytes, 4);
    if (src && bytes) memcpy(p + 8, src, bytes);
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

ALIAS(_filbuf, fgetc)
API(Process32First) {
    u8 *p = P(u8, 1);
    u32 id = (u32)getpid(), n = 1;
    HOBJ sn = h_get(c, A(0), T_SNAP);
    if (!sn) return 0;
    u32 sz = 0; memcpy(&sz, p, 4);
    if (sz < 296) return fail(c, E_PARAM);
    memset(p + 4, 0, sz - 4);
    if (ps_bias) {
        memcpy(p + 8, &id, 4); memcpy(p + 20, &n, 4);
        str_cut(false, (u64)(p + 36), 260, ps_exe->name);
    } else {
        memcpy(p + 8, &id, 4); memcpy(p + 28, &n, 4);
        str_cut(false, (u64)(p + 36), 260, ps_exe->name);
    }
    return 1;
}
API(Process32Next) { return fail(c, E_NOMORE); }
API(_umask) { (void)c; return (u32)umask((mode_t)(U(0) & 0777)); }
