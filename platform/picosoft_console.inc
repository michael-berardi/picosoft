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
static u32 posix_bits_mask(mode_t m, int shift) {
    u32 r = 0x00120080u; /* SYNCHRONIZE | READ_CONTROL | FILE_READ_ATTRIBUTES */
    if ((m >> shift) & 4) r |= 0x00120089u; /* FILE_GENERIC_READ */
    if ((m >> shift) & 2) r |= 0x00120116u; /* FILE_GENERIC_WRITE */
    if ((m >> shift) & 1) r |= 0x001200A0u; /* FILE_GENERIC_EXECUTE */
    return r;
}
static u32 build_posix_dacl(const struct stat *st, u8 *buf, size_t cap) {
    u8 sids[3][SID_MAX];
    u32 masks[3] = {
        posix_bits_mask(st->st_mode, 6),
        posix_bits_mask(st->st_mode, 3),
        posix_bits_mask(st->st_mode, 0)
    };
    sid_make(sids[0], 22, 2, (u32[]){1, (u32)st->st_uid});
    sid_make(sids[1], 22, 2, (u32[]){2, (u32)st->st_gid});
    sid_known("WD", sids[2]);
    u32 pos = 8;
    u16 cnt = 0;
    for (int i = 0; i < 3; i++) {
        u32 sl = sid_len(sids[i]);
        u16 az = (u16)(8 + sl);
        if (pos + az > cap) break;
        u8 *e = buf + pos;
        e[0] = 0; e[1] = 0;
        memcpy(e + 2, &az, 2);
        memcpy(e + 4, &masks[i], 4);
        memcpy(e + 8, sids[i], sl);
        pos += az; cnt++;
    }
    memset(buf, 0, 8);
    buf[0] = 2; /* ACL_REVISION */
    u16 sz16 = (u16)pos;
    memcpy(buf + 2, &sz16, 2);
    memcpy(buf + 4, &cnt, 2);
    return pos;
}
AW(GetFileSecurity) {
    char *p = PATHARG(0);
    u32 what = U(1), cap = U(3);
    u8 *buf = P(u8, 2);
    if (!p || !A(4)) return fail(c, E_PARAM);
    struct stat st;
    if (lstat(p, &st)) return fail_errno(c);
    u8 own[SID_MAX], grp[SID_MAX], dacl[256];
    Sd d = {0};
    if (what & 1) { sid_make(own, 22, 2, (u32[]){1, (u32)st.st_uid}); d.part[0] = own; }
    if (what & 2) { sid_make(grp, 22, 2, (u32[]){2, (u32)st.st_gid}); d.part[1] = grp; }
    if (what & 4) { build_posix_dacl(&st, dacl, sizeof dacl); d.part[3] = dacl; d.ctl |= SD_DACL; }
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

/* ---- Per-thread APC queue & alertable waits ---- */
typedef struct ApcItem {
    u64 fn;
    u64 a0, a1, a2;
    int nargs; /* 1 = QueueUserAPC(param), 3 = FileIOCompletionRoutine(err, bytes, ov) */
    struct ApcItem *next;
} ApcItem;
typedef struct ApcSlot {
    u32 tid;
    ApcItem *head, *tail;
} ApcSlot;
static pthread_mutex_t g_apc_mu = PTHREAD_MUTEX_INITIALIZER;
static ApcSlot g_apc[128];

static ApcSlot *apc_slot(u32 tid, bool create) {
    for (int i = 0; i < 128; i++) if (g_apc[i].tid == tid) return &g_apc[i];
    if (!create) return NULL;
    for (int i = 0; i < 128; i++) if (!g_apc[i].tid) { g_apc[i].tid = tid; return &g_apc[i]; }
    return NULL;
}
static bool apc_push(u32 tid, u64 fn, int nargs, u64 a0, u64 a1, u64 a2) {
    if (!fn) return false;
    ApcItem *it = malloc(sizeof *it);
    if (!it) return false;
    *it = (ApcItem){fn, a0, a1, a2, nargs, NULL};
    pthread_mutex_lock(&g_apc_mu);
    ApcSlot *s = apc_slot(tid, true);
    if (!s) { pthread_mutex_unlock(&g_apc_mu); free(it); return false; }
    if (s->tail) s->tail->next = it; else s->head = it;
    s->tail = it;
    pthread_mutex_unlock(&g_apc_mu);
    pthread_mutex_lock(&g_lock);
    wake_waiters();
    pthread_mutex_unlock(&g_lock);
    return true;
}
static bool apc_drain(Cpu *c) {
    u32 tid = g_self_thread(c) ? g_self_thread(c)->id : 0;
    pthread_mutex_lock(&g_apc_mu);
    ApcSlot *s = apc_slot(tid, false);
    ApcItem *list = s ? s->head : NULL;
    if (s) s->head = s->tail = NULL;
    pthread_mutex_unlock(&g_apc_mu);
    if (!list) return false;
    while (list) {
        ApcItem *it = list;
        list = it->next;
        if (it->nargs == 1) PS_CALL(c, it->fn, 1, it->a0);
        else PS_CALL(c, it->fn, 3, it->a0, it->a1, it->a2);
        free(it);
    }
    return true;
}
API(QueueUserAPC) {
    u64 fn = A(0), param = A(2);
    HOBJ t = h_get(c, A(1), T_THREAD);
    if (!t || !fn) return fail(c, t ? E_PARAM : E_HANDLE);
    return apc_push(t->id, fn, 1, param, 0, 0) ? 1 : fail(c, E_MEM);
}
API(SleepEx) {
    u32 ms = U(0), alert = U(1);
    if (alert && apc_drain(c)) return 192; /* WAIT_IO_COMPLETION */
    if (ms) api_Sleep(c);
    if (alert && apc_drain(c)) return 192;
    return 0;
}
API(WaitForSingleObjectEx) {
    if (U(2) && apc_drain(c)) return 192;
    u64 r = api_WaitForSingleObject(c);
    if (U(2) && apc_drain(c)) return 192;
    return r;
}
API(WaitForMultipleObjectsEx) {
    if (U(4) && apc_drain(c)) return 192;
    u64 r = api_WaitForMultipleObjects(c);
    if (U(4) && apc_drain(c)) return 192;
    return r;
}

/* ---- ReadFileEx / WriteFileEx ---- */
static u64 file_rw_ex(Cpu *c, bool wr) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 buf = A(1), ov_addr = A(3), cb = A(4);
    u32 n = U(2);
    if (!o) return 0;
    if (!ov_addr) return fail(c, E_PARAM);
    u64 *ov = (u64 *)ov_addr;
    u32 err = 0;
    u64 done = 0;
    if (o->pipe) {
        u32 got = 0;
        u64 ok = pipe_io(c, A(0), wr, buf, n, (u64)&got, 0);
        if (!ok) err = get_err(c);
        else done = got;
    } else {
        u64 off = ov[2];
        ssize_t k;
        do {
            if (wr) k = (off == ~0ull || o->tty || o->anon_pipe) ? write(o->fd, (void *)buf, n) : pwrite(o->fd, (void *)buf, n, (off_t)off);
            else k = (o->tty || o->anon_pipe) ? read(o->fd, (void *)buf, n) : pread(o->fd, (void *)buf, n, (off_t)off);
        } while (k < 0 && errno == EINTR);
        if (k < 0 && errno == ESPIPE) {
            do k = wr ? write(o->fd, (void *)buf, n) : read(o->fd, (void *)buf, n);
            while (k < 0 && errno == EINTR);
        }
        if (k < 0) err = err_of(errno);
        else {
            done = (u64)k;
            if (!wr && k == 0 && n > 0) err = (o->anon_pipe ? E_PIPE : E_EOF);
        }
    }
    ov[0] = err ? nt_of(err) : 0;
    ov[1] = done;
    if (cb) apc_push(g_self_thread(c) ? g_self_thread(c)->id : 0, cb, 3, err, done, ov_addr);
    set_err(c, 0);
    return 1;
}
API(ReadFileEx) { return file_rw_ex(c, false); }
API(WriteFileEx) { return file_rw_ex(c, true); }

/* ---- NT native I/O & query calls ---- */
API(NtQueryVolumeInformationFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1);
    u8 *out = P(u8, 2);
    u32 len = U(3), cls = U(4);
    if (!o) return 0xC0000008u; /* STATUS_INVALID_HANDLE */
    if (!out) return 0xC000000Du;
    struct stat st;
    if (fstat(o->fd, &st)) return status_of(err_of(errno));
    switch (cls) {
    case 1: { /* FileFsVolumeInformation */
        if (len < 18) return nt_done(io, 0xC0000004u, 0);
        memset(out, 0, len < 34 ? len : 34);
        u64 cr = EPOCH_DIFF;
        u32 serial = 0x5049434Fu, lbl_bytes = 16; /* "PicoSoft" */
        memcpy(out, &cr, 8);
        memcpy(out + 8, &serial, 4);
        memcpy(out + 12, &lbl_bytes, 4);
        u32 avail = len - 18;
        u16 w[9];
        str_out(true, (u64)w, 9, "PicoSoft");
        u32 cp = avail < lbl_bytes ? (avail & ~1u) : lbl_bytes;
        memcpy(out + 18, w, cp);
        return nt_done(io, cp < lbl_bytes ? 0x80000005u : 0, 18 + cp);
    }
    case 3: { /* FileFsSizeInformation */
        if (len < 24) return nt_done(io, 0xC0000004u, 0);
        struct statvfs v;
        if (fstatvfs(o->fd, &v)) return status_of(err_of(errno));
        u64 tot = v.f_blocks, avail = v.f_bavail;
        u32 bps = 512, spc = v.f_frsize >= bps ? (u32)(v.f_frsize / bps) : 1;
        memcpy(out, &tot, 8); memcpy(out + 8, &avail, 8);
        memcpy(out + 16, &spc, 4); memcpy(out + 20, &bps, 4);
        return nt_done(io, 0, 24);
    }
    case 4: { /* FileFsDeviceInformation */
        if (len < 8) return nt_done(io, 0xC0000004u, 0);
        u32 dtype, chars = 0;
        if (o->pipe || o->anon_pipe || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) {
            dtype = 0x00000011u; /* FILE_DEVICE_NAMED_PIPE */
        } else if (o->tty || isatty(o->fd)) {
            dtype = 0x00000050u; /* FILE_DEVICE_CONSOLE */
        } else if (S_ISCHR(st.st_mode)) {
            dtype = 0x00000015u; /* FILE_DEVICE_NULL */
        } else {
            dtype = 0x00000007u; /* FILE_DEVICE_DISK */
            chars = 0x00020000u; /* FILE_DEVICE_IS_MOUNTED */
        }
        memcpy(out, &dtype, 4);
        memcpy(out + 4, &chars, 4);
        return nt_done(io, 0, 8);
    }
    case 5: { /* FileFsAttributeInformation */
        if (len < 12) return nt_done(io, 0xC0000004u, 0);
        u32 attrs = 0x80000u | 7u, maxcomp = 255, nbytes = 8; /* "NTFS" */
        memcpy(out, &attrs, 4);
        memcpy(out + 4, &maxcomp, 4);
        memcpy(out + 8, &nbytes, 4);
        u32 avail = len - 12;
        u16 w[5];
        str_out(true, (u64)w, 5, "NTFS");
        u32 cp = avail < nbytes ? (avail & ~1u) : nbytes;
        memcpy(out + 12, w, cp);
        return nt_done(io, cp < nbytes ? 0x80000005u : 0, 12 + cp);
    }
    case 7: { /* FileFsFullSizeInformation */
        if (len < 32) return nt_done(io, 0xC0000004u, 0);
        struct statvfs v;
        if (fstatvfs(o->fd, &v)) return status_of(err_of(errno));
        u64 tot = v.f_blocks, caller = v.f_bavail, actual = v.f_bfree;
        u32 bps = 512, spc = v.f_frsize >= bps ? (u32)(v.f_frsize / bps) : 1;
        memcpy(out, &tot, 8); memcpy(out + 8, &caller, 8); memcpy(out + 16, &actual, 8);
        memcpy(out + 24, &spc, 4); memcpy(out + 28, &bps, 4);
        return nt_done(io, 0, 32);
    }
    }
    return 0xC0000003u; /* STATUS_INVALID_INFO_CLASS */
}

static u64 nt_rw(Cpu *c, bool wr) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 ev_h = A(1), apc_fn = A(2), apc_ctx = A(3);
    u64 *io = P(u64, 4);
    u64 buf = A(5);
    u32 len = U(6);
    i64 *poff = P(i64, 7);
    if (!o) return 0xC0000008u;
    HOBJ ev = ev_h ? h_get(c, ev_h, T_EVENT) : NULL;
    if (ev_h && !ev) return 0xC0000008u;
    if (ev) signal_obj(ev, false);
    u32 st_code = 0;
    u64 done = 0;
    if (o->pipe) {
        u32 got = 0;
        if (!pipe_io(c, A(0), wr, buf, len, (u64)&got, 0)) {
            u32 e = get_err(c);
            st_code = (e == E_PIPE) ? 0xC000014Bu : status_of(e);
        } else {
            done = got;
        }
    } else {
        i64 off = poff ? *poff : -2;
        bool use_pos = !poff || off == -2 || o->tty || o->anon_pipe;
        if (wr && off == -1 && !o->tty && !o->anon_pipe) {
            lseek(o->fd, 0, SEEK_END);
            use_pos = true;
        }
        ssize_t k;
        if (wr && use_pos && o->tty) {
            if (console_out(o, (void *)buf, len)) k = -1;
            else k = (ssize_t)len;
        } else {
            do {
                if (wr) k = use_pos ? write(o->fd, (void *)buf, len) : pwrite(o->fd, (void *)buf, len, (off_t)off);
                else k = use_pos ? read(o->fd, (void *)buf, len) : pread(o->fd, (void *)buf, len, (off_t)off);
            } while (k < 0 && errno == EINTR);
            if (k < 0 && errno == ESPIPE) {
                do k = wr ? write(o->fd, (void *)buf, len) : read(o->fd, (void *)buf, len);
                while (k < 0 && errno == EINTR);
            }
        }
        if (k < 0) {
            st_code = (errno == EPIPE) ? 0xC000014Bu : status_of(err_of(errno));
        } else {
            done = (u64)k;
            if (!wr && k == 0 && len > 0) {
                struct stat st;
                bool is_pipe = o->anon_pipe || (!fstat(o->fd, &st) && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)));
                st_code = is_pipe ? 0xC000014Bu : 0xC0000011u; /* STATUS_PIPE_BROKEN or STATUS_END_OF_FILE */
            }
        }
    }
    nt_done(io, st_code, done);
    if (ev) signal_obj(ev, true);
    if (apc_fn && !st_code) apc_push(g_self_thread(c) ? g_self_thread(c)->id : 0, apc_fn, 3, apc_ctx, (u64)io, 0);
    return st_code;
}
API(NtReadFile) { return nt_rw(c, false); }
API(NtWriteFile) { return nt_rw(c, true); }
ALIAS(ZwReadFile, NtReadFile)
ALIAS(ZwWriteFile, NtWriteFile)
ALIAS(ZwQueryVolumeInformationFile, NtQueryVolumeInformationFile)

API(NtCreateNamedPipeFile) {
    u64 *out_h = P(u64, 0);
    u32 acc = U(1);
    const u64 *oa = P(u64, 2);
    u64 *io = P(u64, 3);
    u32 share = U(4), disp = U(5), opts = U(6);
    u32 pipe_type = U(7), read_mode = U(8), comp_mode = U(9);
    u32 max_inst = U(10), in_sz = U(11), out_sz = U(12);
    (void)share; (void)disp;
    if (!out_h || !oa || !oa[2]) return 0xC000000Du;
    const u16 *us = (const u16 *)oa[2];
    u64 text;
    memcpy(&text, us + 4, 8);
    char *n = str_n(c, true, text, us[0] / 2);
    const char *tail = n;
    if (!strncasecmp(tail, "\\Device\\NamedPipe\\", 18)) tail += 18;
    else if (!strncasecmp(tail, "\\??\\pipe\\", 9)) tail += 9;
    else if (!strncasecmp(tail, "\\\\.\\pipe\\", 9)) tail += 9;
    else if (tail[0] == '\\') tail++;
    char full[300];
    snprintf(full, sizeof full, "\\\\.\\pipe\\%s", tail);
    u32 mode = 0;
    if (acc & 0x80000001u) mode |= 1;
    if (acc & 0x40000006u) mode |= 2;
    if (acc & 0x10000000u) mode = 3;
    if (!mode) mode = 3;
    if (!(opts & 0x30u)) mode |= 0x40000000u; /* asynchronous when FILE_SYNCHRONOUS_IO_* not set */
    u32 ptype = (pipe_type ? 4u : 0u) | (read_mode ? 2u : 0u) | (comp_mode ? 1u : 0u);
    if (max_inst == 0 || max_inst > 255) max_inst = 255;
    u32 ms = 50;
    if (A(13)) { i64 t = *P(i64, 13); if (t < 0) ms = (u32)((-t) / 10000); }
    /* Reuse CreateNamedPipeW logic via temporary UTF-16 string and Cpu args? Safer: call internal setup directly. */
    u16 wname[300];
    str_cut(true, (u64)wname, 300, full);
    u64 saved_r[4] = {c->r[RCX], c->r[RDX], c->r[R8], c->r[R9]};
    u64 saved_sp = c->r[RSP];
    u64 stk[12] = {0};
    stk[5] = out_sz; stk[6] = in_sz; stk[7] = ms; stk[8] = 0;
    c->r[RCX] = (u64)wname; c->r[RDX] = mode; c->r[R8] = ptype; c->r[R9] = max_inst;
    c->r[RSP] = (u64)stk;
    u64 h = api_CreateNamedPipeW(c);
    c->r[RCX] = saved_r[0]; c->r[RDX] = saved_r[1]; c->r[R8] = saved_r[2]; c->r[R9] = saved_r[3];
    c->r[RSP] = saved_sp;
    if (h == ~0ull) return nt_done(io, status_of(get_err(c)), 0);
    *out_h = h;
    return nt_done(io, 0, 2); /* FILE_CREATED */
}

API(NtQueryDirectoryFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 ev_h = A(1);
    u64 *io = P(u64, 4);
    u8 *out = P(u8, 5);
    u32 room = U(6), cls = U(7);
    bool single = !!U(8);
    const u16 *us = P(u16, 9);
    bool restart = !!U(10);
    if (!o || !o->dir) return 0xC0000008u;
    if (!out || !room) return 0xC000000Du;
    HOBJ ev = ev_h ? h_get(c, ev_h, T_EVENT) : NULL;
    if (ev_h && !ev) return 0xC0000008u;
    if (ev) signal_obj(ev, false);
    u32 head = 0;
    switch (cls) {
    case 1: head = 64; break;  /* FileDirectoryInformation */
    case 2: head = 68; break;  /* FileFullDirectoryInformation */
    case 3: head = 94; break;  /* FileBothDirectoryInformation */
    case 12: head = 12; break; /* FileNamesInformation */
    case 37: head = 104; break;/* FileIdBothDirectoryInformation */
    case 38: head = 80; break; /* FileIdFullDirectoryInformation */
    default: return 0xC0000003u;
    }
    char *mask = NULL;
    if (us && us[0]) {
        u64 text;
        memcpy(&text, us + 4, 8);
        mask = str_n(c, true, text, us[0] / 2);
    }
    pthread_mutex_lock(&g_list_lock);
    if (restart || !o->names) {
        int fd = openat(o->fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *d = fd < 0 ? NULL : fdopendir(fd);
        if (!d) { u32 e = err_of(errno); if (fd >= 0) close(fd); pthread_mutex_unlock(&g_list_lock); return nt_done(io, status_of(e), 0); }
        size_t cap = 4096;
        free(o->names);
        o->names = need(malloc(cap));
        o->names_n = o->names_at = 0;
        for (struct dirent *x; (x = readdir(d));) {
            if (mask && !glob(mask, x->d_name)) continue;
            size_t k = strlen(x->d_name) + 1;
            while (o->names_n + k > cap) o->names = need(realloc(o->names, cap *= 2));
            memcpy(o->names + o->names_n, x->d_name, k);
            o->names_n += k;
        }
        closedir(d);
    }
    u8 *last = NULL;
    u32 used = 0;
    u32 status = 0;
    while (o->names_at < o->names_n) {
        const char *s = o->names + o->names_at;
        struct stat st, to;
        if (fstatat(o->fd, s, &st, AT_SYMLINK_NOFOLLOW)) { o->names_at += strlen(s) + 1; continue; }
        u32 at = (used + 7) & ~7u;
        u32 n = (str_units(true, s) - 1) * 2;
        if (at > room || head + n > room - at) {
            if (!last) status = 0x80000005u; /* STATUS_BUFFER_OVERFLOW */
            break;
        }
        u8 *p = out + at;
        memset(p, 0, head);
        u16 wname[1024];
        str_out(true, (u64)wname, 1024, s);
        if (cls == 12) {
            memcpy(p + 8, &n, 4);
            memcpy(p + 12, wname, n);
        } else {
            bool link = S_ISLNK(st.st_mode);
            u32 a = attrs_of(&st, s), tag = link ? 0xA000000Cu : 0;
            if (link && !fstatat(o->fd, s, &to, 0) && S_ISDIR(to.st_mode)) a |= FA_DIR;
            u64 v[6] = {ft_of(BTIM(&st)), ft_of(ATIM(&st)), ft_of(MTIM(&st)), ft_of(CTIM(&st)),
                        S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size,
                        S_ISDIR(st.st_mode) ? 0 : (u64)st.st_blocks * 512};
            u64 id = st.st_ino;
            memcpy(p + 8, v, 48);
            memcpy(p + 56, &a, 4);
            memcpy(p + 60, &n, 4);
            if (cls != 1) memcpy(p + 64, &tag, 4);
            if (cls == 37) memcpy(p + 96, &id, 8);
            if (cls == 38) memcpy(p + 72, &id, 8);
            memcpy(p + head, wname, n);
        }
        if (last) { u32 d = (u32)(p - last); memcpy(last, &d, 4); }
        last = p;
        used = at + head + n;
        o->names_at += strlen(s) + 1;
        if (single) break;
    }
    pthread_mutex_unlock(&g_list_lock);
    if (!status && !last) status = 0x80000006u; /* STATUS_NO_MORE_FILES */
    if (ev) signal_obj(ev, true);
    return nt_done(io, status, used);
}

API(NtQueryObject) {
    HOBJ o = h_get(c, A(0), 0);
    u32 cls = U(1), len = U(3);
    u8 *out = P(u8, 2);
    if (!o) return 0xC0000008u;
    switch (cls) {
    case 0: { /* ObjectBasicInformation (56 bytes) */
        PUT(u32, 4, 56);
        if (!out || len < 56) return 0xC0000004u;
        memset(out, 0, 56);
        u32 access = 0x001F01FFu, hcnt = (u32)o->refs, pcnt = (u32)o->refs;
        memcpy(out + 4, &access, 4);
        memcpy(out + 8, &hcnt, 4);
        memcpy(out + 12, &pcnt, 4);
        return 0;
    }
    case 1: { /* ObjectNameInformation: UNICODE_STRING + UTF-16 name */
        char buf[PATH_MAX + 64] = "";
        if (o->type == T_FILE) {
            if (o->pipe) {
                snprintf(buf, sizeof buf, "\\Device\\NamedPipe\\%s", o->pipe->file);
            } else {
                char at[PATH_MAX];
                const char *p = obj_path(o, at);
                if (p) {
                    char *w = win_path(c, p);
                    if (w && w[0] && w[1] == ':') {
                        int vol = (w[0] == 'Z' || w[0] == 'z') ? 2 : 1;
                        snprintf(buf, sizeof buf, "\\Device\\HarddiskVolume%d%s", vol, w + 2);
                    } else if (w) snprintf(buf, sizeof buf, "%s", w);
                }
            }
        } else if (o->name) {
            snprintf(buf, sizeof buf, "\\BaseNamedObjects\\%s", o->name);
        }
        u32 chars = str_units(true, buf) - 1;
        u32 bytes = chars * 2;
        u32 need_sz = 16 + bytes + 2;
        PUT(u32, 4, need_sz);
        if (!out || len < need_sz) return 0xC0000004u;
        memset(out, 0, 16);
        u16 l16 = (u16)bytes, ml16 = (u16)(bytes + 2);
        u64 ptr = (u64)(out + 16);
        memcpy(out, &l16, 2); memcpy(out + 2, &ml16, 2); memcpy(out + 8, &ptr, 8);
        str_out(true, ptr, chars + 1, buf);
        return 0;
    }
    case 2: { /* ObjectTypeInformation (104 byte header + UTF-16 type name) */
        const char *tn = "File";
        switch (o->type) {
        case T_EVENT: tn = "Event"; break;
        case T_MUTEX: tn = "Mutant"; break;
        case T_SEM: tn = "Semaphore"; break;
        case T_THREAD: tn = "Thread"; break;
        case T_PROC: tn = "Process"; break;
        case T_KEY: tn = "Key"; break;
        case T_MAP: tn = "Section"; break;
        case T_TOKEN: tn = "Token"; break;
        case T_JOB: tn = "Job"; break;
        case T_TIMER: tn = "Timer"; break;
        case T_PORT: tn = "IoCompletion"; break;
        default: tn = "File"; break;
        }
        u32 chars = str_units(true, tn) - 1;
        u32 bytes = chars * 2;
        u32 need_sz = 104 + bytes + 2;
        PUT(u32, 4, need_sz);
        if (!out || len < need_sz) return 0xC0000004u;
        memset(out, 0, 104);
        u16 l16 = (u16)bytes, ml16 = (u16)(bytes + 2);
        u64 ptr = (u64)(out + 104);
        memcpy(out, &l16, 2); memcpy(out + 2, &ml16, 2); memcpy(out + 8, &ptr, 8);
        str_out(true, ptr, chars + 1, tn);
        return 0;
    }
    }
    return 0xC0000003u;
}
API(NtSetEaFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1);
    if (!o) return 0xC0000008u;
    return nt_done(io, 0xC000004Fu, 0); /* STATUS_EAS_NOT_SUPPORTED */
}

/* ---- QueryDosDevice & Fibers ---- */
AW(QueryDosDevice) {
    const char *dev = A(0) ? str_in(c, W, A(0)) : NULL;
    u32 cap = U(2);
    if (!A(1)) return fail(c, E_PARAM);
    if (!dev) {
        static const char all[] = "C:\0Z:\0NUL\0CON\0";
        u32 total = 15; /* including double NUL */
        if (cap < total) return fail(c, E_BUF);
        if (W) { u16 *o = P(u16, 1); for (u32 i = 0; i < total; i++) o[i] = (u16)(u8)all[i]; }
        else memcpy(P(void, 1), all, total);
        return total;
    }
    const char *target = NULL;
    if (!strcasecmp(dev, "C:")) target = "\\Device\\HarddiskVolume1";
    else if (!strcasecmp(dev, "Z:")) target = "\\Device\\HarddiskVolume2";
    else if (!strcasecmp(dev, "NUL")) target = "\\Device\\Null";
    else if (!strcasecmp(dev, "CON")) target = "\\Device\\ConDrv";
    else return fail(c, E_NOFILE);
    u32 n = str_units(W, target); /* includes 1 NUL; QueryDosDevice wants double-NUL */
    if (cap < n + 1) return fail(c, E_BUF);
    str_out(W, A(1), cap, target);
    if (W) P(u16, 1)[n] = 0; else P(u8, 1)[n] = 0;
    return n + 1;
}
CONST(IsThreadAFiber, 0)

/* ---- CRT quick_exit, timezone, pgmptr ---- */
API(_crt_at_quick_exit) { return api__crt_atexit(c); }
static i32 g_crt_timezone;
static i32 g_crt_daylight;
static char g_crt_tzn0[64], g_crt_tzn1[64];
static char *g_crt_tzname[2] = {g_crt_tzn0, g_crt_tzn1};
static pthread_once_t g_tz_once = PTHREAD_ONCE_INIT;
static void crt_tz_refresh(void) {
    tzset();
    time_t now = time(NULL);
    struct tm l;
    localtime_r(&now, &l);
    long std_off = l.tm_gmtoff - (l.tm_isdst > 0 ? 3600 : 0);
    g_crt_timezone = (i32)(-std_off);
    /* Check Jan and Jul to see if DST ever applies in this timezone. */
    struct tm jan = {.tm_year = l.tm_year, .tm_mon = 0, .tm_mday = 15, .tm_isdst = -1};
    struct tm jul = {.tm_year = l.tm_year, .tm_mon = 6, .tm_mday = 15, .tm_isdst = -1};
    mktime(&jan); mktime(&jul);
    g_crt_daylight = (jan.tm_isdst > 0 || jul.tm_isdst > 0) ? 1 : 0;
    snprintf(g_crt_tzn0, sizeof g_crt_tzn0, "%s", tzname[0] ? tzname[0] : "UTC");
    snprintf(g_crt_tzn1, sizeof g_crt_tzn1, "%s", tzname[1] ? tzname[1] : "");
    g_crt_tzname[0] = g_crt_tzn0;
    g_crt_tzname[1] = g_crt_tzn1;
}
static void crt_tz_init(void) { pthread_once(&g_tz_once, crt_tz_refresh); }
API(__timezone) { (void)c; crt_tz_init(); return (u64)&g_crt_timezone; }
API(__daylight) { (void)c; crt_tz_init(); return (u64)&g_crt_daylight; }
API(__tzname) { (void)c; crt_tz_init(); return (u64)g_crt_tzname; }
API(__p__pgmptr) { (void)c; return (u64)&g_argv[0]; }
API(__p__wpgmptr) { (void)c; return (u64)&g_wargv[0]; }
API(_get_wpgmptr) { if (!A(0)) return 22; *P(u64, 0) = (u64)g_wargv[0]; return 0; }

/* ---- Toolhelp32 Module32First / Module32Next ---- */
static u64 mod32_step(Cpu *c, bool w, bool first) {
    HOBJ sn = h_get(c, A(0), T_SNAP);
    u8 *p = P(u8, 1);
    if (!sn) return 0;
    u32 need_sz = w ? 1080u : 568u;
    if (!p || *(u32 *)p < need_sz) return fail(c, E_PARAM);
    Module *m = first ? ps_modules : (Module *)sn->data;
    if (!m) return fail(c, E_NOMORE);
    sn->data = m->next;
    u32 dwSize = *(u32 *)p;
    memset(p + 4, 0, dwSize - 4);
    u32 one = 1, pid = (u32)getpid(), cnt = 0xFFFFu;
    u64 base = (u64)m->base;
    u32 msz = (u32)m->size;
    memcpy(p + 4, &one, 4);
    memcpy(p + 8, &pid, 4);
    memcpy(p + 12, &cnt, 4);
    memcpy(p + 16, &cnt, 4);
    memcpy(p + 24, &base, 8);
    memcpy(p + 32, &msz, 4);
    memcpy(p + 40, &base, 8);
    char *mp = mod_path(c, m);
    if (w) {
        str_cut(true, (u64)(p + 48), 256, m->name);
        str_cut(true, (u64)(p + 48 + 512), 260, mp);
    } else {
        str_cut(false, (u64)(p + 48), 256, m->name);
        str_cut(false, (u64)(p + 48 + 256), 260, mp);
    }
    return 1;
}
API(Module32FirstW) { return mod32_step(c, true, true); }
API(Module32NextW) { return mod32_step(c, true, false); }
API(Module32First) { return mod32_step(c, false, true); }
API(Module32Next) { return mod32_step(c, false, false); }

/* ---- MSVCRT _filbuf / _flsbuf / _umask / _creat / _mktemp / _spawn / _exec ---- */
static void sync_guest_file(u64 p, GFile *f) {
    if (!p) return;
    u8 *b = (u8 *)p;
    i32 zero = 0, flag = (f->eof ? 0x10 : 0) | (f->err ? 0x20 : 0), fd = f->fd;
    memcpy(b + 8, &zero, 4);
    memcpy(b + 24, &flag, 4);
    memcpy(b + 28, &fd, 4);
}
API(_filbuf) {
    u64 p = A(0);
    if (!p) return (u64)(i64)-1;
    LOCKF(0);
    int r = f_getc(f);
    sync_guest_file(p, f);
    UNLOCKF;
    return (u64)(i64)r;
}
API(_flsbuf) {
    u8 ch = (u8)U(0);
    u64 p = A(1);
    if (!p) return (u64)(i64)-1;
    GFile *f = gf(p);
    pthread_mutex_lock(&f->m);
    int r = f_write(f, &ch, 1) == 1 ? (int)ch : -1;
    sync_guest_file(p, f);
    pthread_mutex_unlock(&f->m);
    return (u64)(i64)r;
}
API(_umask) {
    u32 m = U(0);
    mode_t pm = (m & 0x80u) ? 0222 : 0;
    mode_t old = umask(pm);
    return (old & 0200) ? 0x80u : 0u;
}
API(_creat) {
    const char *w = P(char, 0);
    if (!w) { set_errno(c, EINVAL); return (u64)(i64)-1; }
    return (u64)(i64)crt_open(c, w, 1u | 0x100u | 0x200u, U(1)); /* O_WRONLY|O_CREAT|O_TRUNC */
}
static bool mktemp_fill(Cpu *c, char *tmpl) {
    static _Atomic u32 seq = 0;
    size_t n = strlen(tmpl);
    if (n < 6 || strcmp(tmpl + n - 6, "XXXXXX")) return false;
    u32 pid = (u32)getpid() % 100000u;
    for (u32 k = 0; k < 26; k++) {
        u32 s = atomic_fetch_add(&seq, 1);
        char letter = (char)('a' + (s % 26));
        snprintf(tmpl + n - 6, 7, "%c%05u", letter, pid);
        char *h = host_path(c, tmpl);
        struct stat st;
        if (!h || lstat(h, &st)) return true;
    }
    return false;
}
API(_mktemp) {
    char *t = P(char, 0);
    if (!t || !mktemp_fill(c, t)) { set_errno(c, EINVAL); return 0; }
    return (u64)t;
}
API(_mktemp_s) {
    char *t = P(char, 0);
    size_t sz = (size_t)A(1);
    if (!t || !sz || strnlen(t, sz) >= sz || !mktemp_fill(c, t)) { set_errno(c, EINVAL); return 22; }
    return 0;
}

static char *join_win_argv(char *const *argv) {
    size_t cap = 256, len = 0;
    char *out = need(malloc(cap));
    out[0] = 0;
    for (int i = 0; argv && argv[i]; i++) {
        const char *a = argv[i];
        bool q = !*a || strpbrk(a, " \t\"") != NULL;
        size_t need_len = len + strlen(a) * 2 + 6;
        if (need_len > cap) { while (cap < need_len) cap *= 2; out = need(realloc(out, cap)); }
        if (i) out[len++] = ' ';
        if (q) out[len++] = '"';
        for (const char *p = a; *p; p++) {
            if (*p == '\\') {
                size_t bs = 0;
                while (p[bs] == '\\') bs++;
                if (p[bs] == '"' || (q && !p[bs])) { for (size_t k = 0; k < bs * 2; k++) out[len++] = '\\'; }
                else { for (size_t k = 0; k < bs; k++) out[len++] = '\\'; }
                p += bs - 1;
            } else if (*p == '"') {
                out[len++] = '\\'; out[len++] = '"';
            } else {
                out[len++] = *p;
            }
        }
        if (q) out[len++] = '"';
        out[len] = 0;
    }
    return out;
}
static i64 crt_spawn(Cpu *c, int mode, const char *cmdname, char *const *argv, char *const *envp, bool search_path) {
    if (!cmdname || !*cmdname || !argv) { set_errno(c, EINVAL); return -1; }
    flush_all();
    char *exe = NULL;
    if (search_path) exe = exe_search(c, cmdname);
    else {
        struct stat st;
        char *h = host_path(c, cmdname);
        if (h && !stat(h, &st) && S_ISREG(st.st_mode)) exe = strdup(h);
        else {
            char *t = need(malloc(strlen(cmdname) + 8));
            sprintf(t, "%s.exe", cmdname);
            h = host_path(c, t);
            free(t);
            if (h && !stat(h, &st) && S_ISREG(st.st_mode)) exe = strdup(h);
        }
    }
    if (!exe) { set_errno(c, ENOENT); return -1; }
    char *cmdline = join_win_argv(argv);
    int fds[3] = {host_fd(0), host_fd(1), host_fd(2)};
    char **ev = NULL;
    if (envp) {
        int n = 0;
        while (envp[n]) n++;
        ev = need(calloc((size_t)n + 1, sizeof *ev));
        for (int i = 0; i < n; i++) ev[i] = envp[i];
    }
    size_t cf_cap = 4096, cf_pos = 0;
    char *cf_env = need(malloc(cf_cap));
    cf_pos = (size_t)snprintf(cf_env, cf_cap, "PICOSOFT_CRT_FDS=");
    pthread_mutex_lock(&g_lock);
    for (int i = 3; i < 2048; i++) {
        if (!g_fd[i].used) continue;
        Obj *fo = h_raw(g_fd[i].h);
        if (!fo || !fo->inherit) continue;
        u32 flb = 1u | (g_fd[i].text ? 0x80u : 0u) | (g_fd[i].append ? 0x20u : 0u);
        if (cf_pos + 40 > cf_cap) { cf_cap *= 2; cf_env = need(realloc(cf_env, cf_cap)); }
        cf_pos += (size_t)snprintf(cf_env + cf_pos, cf_cap - cf_pos, "%s%d:%llx:%x", cf_pos > 17 ? "," : "", i, (unsigned long long)g_fd[i].h, flb);
    }
    pthread_mutex_unlock(&g_lock);
    if (cf_pos == 17) { free(cf_env); cf_env = NULL; }
    tls_spawn_inherit = true;
    tls_crt_fds = cf_env;
    Obj *o = spawn(c, exe, cmdline, ev, NULL, fds, NULL);
    tls_spawn_inherit = false;
    tls_crt_fds = NULL;
    free(cf_env);
    free(exe); free(cmdline); free(ev);
    if (!o) { set_errno(c, ENOENT); return -1; }
    if (mode == 1 || mode == 3) { /* _P_NOWAIT / _P_NOWAITO */
        return (i64)h_add(o);
    }
    /* _P_WAIT (0) or _P_OVERLAY (2) */
    pthread_mutex_lock(&g_lock);
    while (!o->signaled) pthread_cond_wait(&g_cond, &g_lock);
    u32 code = o->exit;
    pthread_mutex_unlock(&g_lock);
    obj_drop(o);
    if (mode == 2) ps_exit(code);
    return (i64)(i32)code;
}
API(_spawnve) { return (u64)crt_spawn(c, I(0), P(char, 1), P(char *, 2), P(char *, 3), false); }
API(_spawnv) { return (u64)crt_spawn(c, I(0), P(char, 1), P(char *, 2), NULL, false); }
API(_spawnvp) { return (u64)crt_spawn(c, I(0), P(char, 1), P(char *, 2), NULL, true); }
API(_spawnvpe) { return (u64)crt_spawn(c, I(0), P(char, 1), P(char *, 2), P(char *, 3), true); }
static u64 crt_execl(Cpu *c, bool search_path) {
    const char *path = P(char, 0);
    char *argv[64];
    int n = 0;
    while (n < 63) {
        char *a = (char *)A(n + 1);
        argv[n] = a;
        if (!a) break;
        n++;
    }
    argv[63] = NULL;
    return (u64)crt_spawn(c, 2, path, argv, NULL, search_path);
}
API(_execl) { return crt_execl(c, false); }
API(_execlp) { return crt_execl(c, true); }
ALIAS(execl, _execl) ALIAS(execlp, _execlp)
API(_execv) { return (u64)crt_spawn(c, 2, P(char, 0), P(char *, 1), NULL, false); }
API(_execvp) { return (u64)crt_spawn(c, 2, P(char, 0), P(char *, 1), NULL, true); }
API(_execve) { return (u64)crt_spawn(c, 2, P(char, 0), P(char *, 1), P(char *, 2), false); }
API(_execvpe) { return (u64)crt_spawn(c, 2, P(char, 0), P(char *, 1), P(char *, 2), true); }

/* ---- Process32First / Process32Next (ANSI) ---- */
static u64 proc32_fill_a(u8 *p, u32 pid, u32 ppid, const char *name) {
    u32 sz = *(u32 *)p;
    if (sz < 304) return 0;
    memset(p + 4, 0, sz - 4);
    u32 n = 1;
    memcpy(p + 8, &pid, 4);
    memcpy(p + 28, &n, 4);
    memcpy(p + 32, &ppid, 4);
    str_cut(false, (u64)(p + 44), 260, name);
    return 1;
}
API(Process32First) {
    HOBJ sn = h_get(c, A(0), T_SNAP);
    u8 *p = P(u8, 1);
    if (!sn) return 0;
    if (!p || *(u32 *)p < 304) return fail(c, E_PARAM);
    sn->count = 1;
    return proc32_fill_a(p, (u32)getpid(), (u32)getppid(), ps_exe ? ps_exe->name : "program.exe");
}
API(Process32Next) {
    HOBJ sn = h_get(c, A(0), T_SNAP);
    u8 *p = P(u8, 1);
    if (!sn) return 0;
    if (!p || *(u32 *)p < 304) return fail(c, E_PARAM);
    pthread_mutex_lock(&g_lock);
    int idx = sn->count - 1, cur = 0;
    u32 pid = 0;
    for (Obj *k = g_children; k; k = k->next) {
        if (k->signaled) continue;
        if (cur == idx) { pid = (u32)k->pid; break; }
        cur++;
    }
    pthread_mutex_unlock(&g_lock);
    if (!pid) return fail(c, E_NOMORE);
    sn->count++;
    return proc32_fill_a(p, pid, (u32)getpid(), "child.exe");
}

/* ---- Misc file/console/volume APIs ---- */
AW(GetCompressedFileSize) {
    char *p = PATHARG(0);
    struct stat st;
    if (!p || stat(p, &st)) { fail_errno(c); return 0xFFFFFFFFu; }
    PUT(u32, 1, (u32)((u64)st.st_size >> 32));
    set_err(c, 0);
    return (u32)st.st_size;
}
static char g_console_title[256] = "PicoSoft";
AW(GetConsoleTitle) { return str_out(W, A(0), U(1), g_console_title); }
AW(SetConsoleTitle) { const char *s = str_in(c, W, A(0)); if (s) snprintf(g_console_title, sizeof g_console_title, "%s", s); return 1; }
AW(FillConsoleOutputCharacter) { PUT(u32, 4, U(2)); return 1; }
API(FillConsoleOutputAttribute) { PUT(u32, 4, U(2)); return 1; }
API(SetConsoleScreenBufferSize) { return 1; }
API(SetConsoleActiveScreenBuffer) { return 1; }
API(CreateConsoleScreenBuffer) { int fd = dup(1); return fd < 0 ? ~0ull : file_obj(fd, NULL); }
AW(PeekConsoleInput) { PUT(u32, 3, 0); return 1; }
API(ReadConsoleInputA) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u8 *out = P(u8, 1);
    u32 max_ev = U(2);
    if (!o || !out || !max_ev) return fail(c, o ? E_PARAM : E_HANDLE);
    u8 ch = 0;
    ssize_t k = read(o->fd, &ch, 1);
    if (k <= 0) { PUT(u32, 3, 0); return 1; }
    memset(out, 0, 20);
    u16 et = 1, rc = 1;
    u32 kd = 1;
    memcpy(out, &et, 2); memcpy(out + 4, &kd, 4); memcpy(out + 8, &rc, 2);
    out[14] = ch;
    PUT(u32, 3, 1);
    return 1;
}
API(GetCurrentConsoleFontEx) {
    u8 *p = P(u8, 2);
    if (!p || *(u32 *)p < 84) return fail(c, E_PARAM);
    u32 sz = *(u32 *)p;
    memset(p + 4, 0, sz - 4);
    u16 w = 8, h = 16;
    u32 fam = 0x36, wt = 400;
    memcpy(p + 8, &w, 2); memcpy(p + 10, &h, 2);
    memcpy(p + 12, &fam, 4); memcpy(p + 16, &wt, 4);
    str_cut(true, (u64)(p + 20), 32, "Consolas");
    return 1;
}
AW(FindFirstVolume) {
    Obj *o = obj_new(T_FIND);
    o->count = 1;
    str_cut(W, A(0), U(1), "\\\\?\\Volume{00000000-0000-0000-0000-000000000001}\\");
    return h_add(o);
}
AW(FindNextVolume) {
    HOBJ o = h_get(c, A(0), T_FIND);
    if (!o) return 0;
    if (o->count == 1) {
        o->count = 2;
        str_cut(W, A(1), U(2), "\\\\?\\Volume{00000000-0000-0000-0000-000000000002}\\");
        return 1;
    }
    return fail(c, E_NOMORE);
}
API(FindVolumeClose) { return h_close(A(0)) ? 1 : fail(c, E_HANDLE); }
AW(GetVolumeNameForVolumeMountPoint) {
    const char *mp = str_in(c, W, A(0));
    if (!mp || !A(1)) return fail(c, E_PARAM);
    const char *v = (mp[0] == 'Z' || mp[0] == 'z')
        ? "\\\\?\\Volume{00000000-0000-0000-0000-000000000002}\\"
        : "\\\\?\\Volume{00000000-0000-0000-0000-000000000001}\\";
    if (str_units(W, v) > U(2)) return fail(c, E_BUF);
    str_out(W, A(1), U(2), v);
    return 1;
}
AW(GetVolumePathNamesForVolumeName) {
    const char *vn = str_in(c, W, A(0));
    if (!vn || !A(3)) return fail(c, E_PARAM);
    const char *mp = strstr(vn, "000000000002") ? "Z:\\" : "C:\\";
    u32 n = str_units(W, mp) + 1; /* double-NUL */
    *P(u32, 3) = n;
    if (!A(1) || U(2) < n) return fail(c, E_MORE);
    str_out(W, A(1), U(2), mp);
    if (W) P(u16, 1)[n - 1] = 0; else P(u8, 1)[n - 1] = 0;
    return 1;
}

/* ---- ADVAPI32 DuplicateToken / AccessCheck / SetTokenInformation ---- */
API(DuplicateToken) {
    HOBJ o = h_get(c, A(0), T_TOKEN);
    if (!o) return 0;
    if (U(1) > 3 || !A(2)) return fail(c, E_PARAM);
    *P(u64, 2) = token_open((u32)o->max);
    return 1;
}
API(DuplicateTokenEx) {
    HOBJ o = h_get(c, A(0), T_TOKEN);
    if (!o) return 0;
    if (U(3) > 3 || !A(5)) return fail(c, E_PARAM);
    u32 acc = U(1) ? U(1) : (u32)o->max;
    *P(u64, 5) = token_open(acc);
    return 1;
}
API(SetTokenInformation) {
    HOBJ o = h_get(c, A(0), T_TOKEN);
    if (!o) return 0;
    return fail(c, E_UNSUP);
}
static bool sid_matches_token(const u8 *sid) {
    u8 user[SID_MAX], grps[4][SID_MAX];
    sid_user(user);
    u32 sl = sid_len(sid);
    if (sl == sid_len(user) && !memcmp(sid, user, sl)) return true;
    u32 n = token_groups(grps);
    for (u32 i = 0; i < n; i++) {
        if (sl == sid_len(grps[i]) && !memcmp(sid, grps[i], sl)) return true;
    }
    return false;
}
API(AccessCheck) {
    Sd d;
    if (!sd_open(P(u8, 0), &d)) return fail(c, E_BADSD);
    if (!token_ok(c, A(1), 8)) return 0;
    u32 desired = U(2);
    const u32 *gm = P(u32, 3);
    u32 *priv_len = P(u32, 5), *granted = P(u32, 6), *status = P(u32, 7);
    if (!gm || !priv_len || !granted || !status) return fail(c, E_PARAM);
    u32 req = desired & 0x0FFFFFFFu;
    if (desired & 0x80000000u) req |= gm[0];
    if (desired & 0x40000000u) req |= gm[1];
    if (desired & 0x20000000u) req |= gm[2];
    if (desired & 0x10000000u) req |= gm[3];
    u32 allow = 0, deny = 0;
    if (!(d.ctl & SD_DACL) || !d.part[3]) {
        allow = req;
    } else {
        const u8 *acl = d.part[3];
        u16 cnt = 0, acl_sz = 0;
        memcpy(&acl_sz, acl + 2, 2);
        memcpy(&cnt, acl + 4, 2);
        u32 off = 8;
        for (u16 i = 0; i < cnt && off + 8 <= acl_sz; i++) {
            u8 type = acl[off];
            u16 az = 0;
            u32 mask = 0;
            memcpy(&az, acl + off + 2, 2);
            memcpy(&mask, acl + off + 4, 4);
            if (az < 8 || off + az > acl_sz) break;
            if (sid_ok(acl + off + 8) && sid_matches_token(acl + off + 8)) {
                if (type == 0) allow |= (mask & ~deny);
                else if (type == 1) deny |= mask;
            }
            off += az;
        }
    }
    if (desired & 0x02000000u) { /* MAXIMUM_ALLOWED */
        *granted = allow;
        *status = allow ? 1 : 0;
    } else {
        bool ok = (req & allow) == req;
        *granted = ok ? req : 0;
        *status = ok ? 1 : 0;
    }
    *priv_len = 0;
    if (!*status) set_err(c, E_ACCESS);
    return 1;
}

static char *crt_fds_env_build(void) {
    size_t cap = 4096, pos = 0;
    char *env = need(malloc(cap));
    pos = (size_t)snprintf(env, cap, "PICOSOFT_CRT_FDS=");
    pthread_mutex_lock(&g_lock);
    for (int i = 3; i < 2048; i++) {
        if (!g_fd[i].used) continue;
        Obj *fo = h_raw(g_fd[i].h);
        if (!fo || !fo->inherit) continue;
        u32 flb = 1u | (g_fd[i].text ? 0x80u : 0u) | (g_fd[i].append ? 0x20u : 0u);
        if (pos + 40 > cap) { cap *= 2; env = need(realloc(env, cap)); }
        pos += (size_t)snprintf(env + pos, cap - pos, "%s%d:%llx:%x", pos > 17 ? "," : "", i, (unsigned long long)g_fd[i].h, flb);
    }
    pthread_mutex_unlock(&g_lock);
    if (pos == 17) { free(env); return NULL; }
    return env;
}
