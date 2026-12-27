/* Console & core Win32/NT/CRT extensions. Included by platform/picosoft_win32.c. */

/* ---- File API ANSI/OEM mode ---- */
static _Atomic int g_file_apis_ansi = 1;
API(SetFileApisToOEM) { (void)c; atomic_store(&g_file_apis_ansi, 0); return 0; }
API(SetFileApisToANSI) { (void)c; atomic_store(&g_file_apis_ansi, 1); return 0; }
API(AreFileApisANSI) { (void)c; return (u64)atomic_load(&g_file_apis_ansi); }

/* ---- File time & DOS date/time ---- */
API(CompareFileTime) {
    u64 a = *P(u64, 0), b = *P(u64, 1);
    return a < b ? (u64)(i64)-1 : a > b ? 1 : 0;
}
API(FileTimeToDosDateTime) {
    if (!A(0) || !A(1) || !A(2)) return fail(c, E_PARAM);
    struct timespec ts = ts_of(*P(u64, 0));
    /* Windows FileTimeToDosDateTime rounds up to 2-second DOS resolution. */
    time_t sec = ts.tv_sec + (ts.tv_nsec > 0 ? 1 : 0);
    if (sec & 1) sec++;
    struct tm g;
    gmtime_r(&sec, &g);
    int yr = g.tm_year + 1900;
    if (yr < 1980 || yr > 2107) return fail(c, E_PARAM);
    u16 date = (u16)(((yr - 1980) << 9) | ((g.tm_mon + 1) << 5) | g.tm_mday);
    u16 time_w = (u16)((g.tm_hour << 11) | (g.tm_min << 5) | (g.tm_sec >> 1));
    *P(u16, 1) = date;
    *P(u16, 2) = time_w;
    return 1;
}
API(DosDateTimeToFileTime) {
    u16 date = (u16)U(0), time_w = (u16)U(1);
    if (!A(2)) return fail(c, E_PARAM);
    int yr = ((date >> 9) & 0x7f) + 1980;
    int mon = (date >> 5) & 0x0f;
    int day = date & 0x1f;
    int hr = (time_w >> 11) & 0x1f;
    int min = (time_w >> 5) & 0x3f;
    int sec = (time_w & 0x1f) * 2;
    if (mon < 1 || mon > 12 || day < 1 || day > 31 || hr > 23 || min > 59 || sec > 59)
        return fail(c, E_PARAM);
    struct tm g = {0};
    g.tm_year = yr - 1900; g.tm_mon = mon - 1; g.tm_mday = day;
    g.tm_hour = hr; g.tm_min = min; g.tm_sec = sec;
    time_t s = timegm(&g);
    if (s == (time_t)-1) return fail(c, E_PARAM);
    *P(u64, 2) = ft_of((struct timespec){s, 0});
    return 1;
}

/* ---- Disk, drives, moves, streams ---- */
CONST(GetLargePageMinimum, 0)
AW(GetDiskFreeSpace) {
    char *p = A(0) ? PATHARG(0) : g_c;
    struct statvfs v;
    if (!p || statvfs(p, &v)) return fail_errno(c);
    u32 bps = 512;
    u32 spc = v.f_frsize >= bps ? (u32)(v.f_frsize / bps) : 1;
    u64 free_cl = v.f_bavail, tot_cl = v.f_blocks;
    if (free_cl > 0xffffffffu) free_cl = 0xffffffffu;
    if (tot_cl > 0xffffffffu) tot_cl = 0xffffffffu;
    PUT(u32, 1, spc);
    PUT(u32, 2, bps);
    PUT(u32, 3, (u32)free_cl);
    PUT(u32, 4, (u32)tot_cl);
    return 1;
}
AW(GetLogicalDriveStrings) {
    static const char drives[] = "C:\\\0Z:\\\0";
    u32 cap = U(0), len = 8; /* "C:\\\0Z:\\\0" without trailing NUL = 8 chars; need 9 with final NUL */
    if (!A(1) || cap < len + 1) return len + 1;
    if (W) {
        u16 *out = P(u16, 1);
        for (u32 i = 0; i <= len; i++) out[i] = (u16)(u8)drives[i];
    } else {
        memcpy(P(void, 1), drives, len + 1);
    }
    return len;
}
AW(MoveFileWithProgress) { return move(c, PATHARG(0), PATHARG(1), U(4)); }
API(FindFirstStreamW) {
    char *p = host_path(c, str_in(c, true, A(0)));
    u32 level = U(1);
    u8 *out = P(u8, 2);
    if (!p || !out || level != 0) { fail(c, E_PARAM); return ~0ull; }
    struct stat st;
    if (lstat(p, &st)) { fail_errno(c); return ~0ull; }
    if (!S_ISREG(st.st_mode)) { fail(c, E_EOF); return ~0ull; }
    memset(out, 0, 8 + 296 * 2);
    i64 sz = (i64)st.st_size;
    memcpy(out, &sz, 8);
    str_cut(true, (u64)(out + 8), 296, "::$DATA");
    Obj *o = obj_new(T_FIND);
    return h_add(o);
}
API(FindNextStreamW) {
    HOBJ o = h_get(c, A(0), T_FIND);
    if (!o) return 0;
    return fail(c, E_EOF);
}

/* ---- USER32 character case / multibyte navigation ---- */
AW(CharUpper) {
    u64 p = A(0);
    if (!p) return 0;
    if ((p >> 16) == 0) return up((u32)p);
    if (W) {
        for (u16 *s = (u16 *)p; *s; s++) *s = (u16)up(*s);
    } else {
        for (u8 *s = (u8 *)p; *s; s++) if (*s < 128) *s = (u8)up(*s);
    }
    return p;
}
AW(CharLower) {
    u64 p = A(0);
    if (!p) return 0;
    if ((p >> 16) == 0) return low((u32)p);
    if (W) {
        for (u16 *s = (u16 *)p; *s; s++) *s = (u16)low(*s);
    } else {
        for (u8 *s = (u8 *)p; *s; s++) if (*s < 128) *s = (u8)low(*s);
    }
    return p;
}
API(CharPrevExA) {
    u32 cp = U(0);
    const u8 *start = P(u8, 1), *cur = P(u8, 2);
    if (!start || !cur || cur <= start) return (u64)start;
    cur--;
    if (cp == 65001 || cp == 0) {
        while (cur > start && (*cur & 0xC0) == 0x80) cur--;
    }
    return (u64)cur;
}
API(CharNextExA) {
    u32 cp = U(0);
    const u8 *cur = P(u8, 1);
    if (!cur || !*cur) return (u64)cur;
    if (cp == 65001 || cp == 0) {
        u32 ch;
        cur += utf8_next(cur, 4, &ch);
    } else cur++;
    return (u64)cur;
}

/* ---- ADVAPI32 file security ---- */
AW(GetFileSecurity) {
    char *p = PATHARG(0);
    u32 what = U(1), cap = U(3);
    u8 *buf = P(u8, 2);
    if (!p || !A(4)) return fail(c, E_PARAM);
    struct stat st;
    if (lstat(p, &st)) return fail_errno(c);
    u8 own[SID_MAX], grp[SID_MAX];
    Sd d = {0};
    if (what & 1) { sid_make(own, 22, 2, (u32[]){1, (u32)st.st_uid}); d.part[0] = own; }
    if (what & 2) { sid_make(grp, 22, 2, (u32[]){2, (u32)st.st_gid}); d.part[1] = grp; }
    u32 need_sz = sd_size(&d);
    *P(u32, 4) = need_sz;
    if (!buf || cap < need_sz) return fail(c, E_BUF);
    u8 *packed = sd_pack(&d);
    memcpy(buf, packed, need_sz);
    free(packed);
    return 1;
}
AW(SetFileSecurity) {
    char *p = PATHARG(0);
    Sd d;
    if (!p || !sd_open(P(u8, 2), &d)) return fail(c, p ? E_BADSD : E_PARAM);
    struct stat st;
    if (lstat(p, &st)) return fail_errno(c);
    return fail(c, E_UNSUP);
}

/* ---- MSVCRT onexit / C++ support ---- */
API(__dllonexit) {
    u64 fn = A(0);
    u64 **pbegin = P(u64 *, 1), **pend = P(u64 *, 2);
    if (!pbegin || !pend) return 0;
    u64 *beg = *pbegin, *end = *pend;
    size_t n = (beg && end && end >= beg) ? (size_t)(end - beg) : 0;
    u64 *nb = realloc(beg, (n + 1) * sizeof(u64));
    if (!nb) return 0;
    nb[n] = fn;
    *pbegin = nb;
    *pend = nb + n + 1;
    return fn;
}
static u64 api_cxx_dtor_type_info(Cpu *c) { (void)c; return 0; }
SECT const ApiDef def_cxx_terminate = {"?terminate@@YAXXZ", api_terminate};
SECT const ApiDef def_cxx_dtor_ti = {"??1type_info@@UEAA@XZ", api_cxx_dtor_type_info};

/* ---- OLEAUT32 VariantCopy / SysStringByteLen ---- */
API(VariantCopy) {
    u8 *dst = P(u8, 0), *src = P(u8, 1);
    if (!dst || !src) return 0x80070057u; /* E_INVALIDARG */
    if (dst == src) return 0;
    u16 dvt = *(u16 *)dst, svt = *(u16 *)src;
    if (dvt == 8 && ((u64 *)(void *)dst)[1]) free((u8 *)((u64 *)(void *)dst)[1] - 8);
    memcpy(dst, src, 24);
    if (svt == 8 && ((u64 *)(void *)src)[1]) {
        u64 sb = ((u64 *)(void *)src)[1];
        u32 bytes = ((u32 *)sb)[-1];
        u8 *nb = malloc((size_t)bytes + 10);
        if (!nb) { memset(dst, 0, 24); return 0x8007000Eu; }
        memset(nb, 0, 8);
        memcpy(nb + 4, &bytes, 4);
        memcpy(nb + 8, (void *)sb, bytes);
        nb[8 + bytes] = 0; nb[9 + bytes] = 0;
        ((u64 *)(void *)dst)[1] = (u64)(nb + 8);
    }
    return 0;
}
API(SysStringByteLen) { return A(0) ? P(u32, 0)[-1] : 0; }
API(SysAllocStringByteLen) {
    u32 n = U(1);
    u8 *p = malloc((size_t)n + 10);
    if (!p) return 0;
    memset(p, 0, 8);
    memcpy(p + 4, &n, 4);
    if (A(0) && n) memcpy(p + 8, P(void, 0), n);
    else if (n) memset(p + 8, 0, n);
    p[8 + n] = 0; p[9 + n] = 0;
    return (u64)(p + 8);
}
