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
    if (ps_bias) {
        u32 *pbegin = P(u32, 1), *pend = P(u32, 2);
        if (!pbegin || !pend) return 0;
        u32 *beg = *pbegin ? (u32 *)ptr32(*pbegin) : NULL;
        u32 *end = *pend ? (u32 *)ptr32(*pend) : NULL;
        size_t n = (beg && end && end >= beg) ? (size_t)(end - beg) : 0;
        u32 *nb = ps_realloc32(beg, (u64)(n + 1) * sizeof(u32));
        if (!nb) return 0;
        nb[n] = (u32)fn;
        *pbegin = (u32)(u64)nb;
        *pend = (u32)(u64)(nb + n + 1);
        return fn;
    }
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

/* OLEAUT32 VariantCopy / SysStringByteLen / SysAllocStringByteLen live in picosoft_arch_apis.inc */

/* Per-thread APC queue & alertable waits live in picosoft_win32.c */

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
    if (cb) apc_push_obj(c->thread, cb, 3, err, done, ov_addr);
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
    if (apc_fn && !st_code) apc_push_obj(c->thread, apc_fn, 3, apc_ctx, (u64)io, 0);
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
            struct stat st;
            bool known = !fstat(o->fd, &st);
            if (known && S_ISCHR(st.st_mode) && !o->tty) {
                strcpy(buf, "\\Device\\Null");
            } else if (o->pipe) {
                snprintf(buf, sizeof buf, "\\Device\\NamedPipe\\%s", o->pipe->file);
            } else if (o->anon_pipe || (known && S_ISFIFO(st.st_mode))) {
                strcpy(buf, "\\Device\\NamedPipe\\anon");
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
ALIAS(__p__timezone, __timezone)
API(__daylight) { (void)c; crt_tz_init(); return (u64)&g_crt_daylight; }
API(__tzname) { (void)c; crt_tz_init(); return (u64)g_crt_tzname; }
API(__p__pgmptr) { (void)c; return (u64)&g_pgmptr; }
API(__p__wpgmptr) { (void)c; return (u64)&g_wpgmptr; }
API(_get_wpgmptr) { if (!A(0)) return 22; *P(u64, 0) = (u64)(g_wpgmptr ? g_wpgmptr : g_wargv[0]); return 0; }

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
/* _umask lives in picosoft_runtimes.inc */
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
    char *cf_env = crt_fds_env_build();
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
    o->waiters++;
    while (!o->signaled) ps_cond_wait(&o->cv, &g_lock);
    o->waiters--;
    u32 code = o->exit;
    pthread_mutex_unlock(&g_lock);
    obj_drop(o);
    if (mode == 2) ps_exit(code);
    return (i64)(i32)code;
}
static char **guest_strv(u64 p) {
    if (!p) return NULL;
    int n = 0;
    if (ps_bias) { while (n < 4096 && ((const u32 *)p)[n]) n++; }
    else { while (n < 4096 && ((char *const *)p)[n]) n++; }
    char **v = need(calloc((size_t)n + 1, sizeof *v));
    for (int i = 0; i < n; i++) v[i] = ps_bias ? (char *)ptr32(((const u32 *)p)[i]) : ((char *const *)p)[i];
    return v;
}
static u64 crt_spawn_guest(Cpu *c, int mode, const char *cmdname, u64 argv_p, u64 envp_p, bool search_path) {
    if (!ps_bias) return (u64)crt_spawn(c, mode, cmdname, (char *const *)argv_p, (char *const *)envp_p, search_path);
    char **av = guest_strv(argv_p), **ev = guest_strv(envp_p);
    i64 r = crt_spawn(c, mode, cmdname, av, ev, search_path);
    free(av); free(ev);
    return (u64)r;
}
API(_spawnve) { return crt_spawn_guest(c, I(0), P(char, 1), A(2), A(3), false); }
API(_spawnv) { return crt_spawn_guest(c, I(0), P(char, 1), A(2), 0, false); }
API(_spawnvp) { return crt_spawn_guest(c, I(0), P(char, 1), A(2), 0, true); }
API(_spawnvpe) { return crt_spawn_guest(c, I(0), P(char, 1), A(2), A(3), true); }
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
    u32 min_sz = ps_bias ? 296u : 304u;
    if (sz < min_sz) return 0;
    memset(p + 4, 0, sz - 4);
    u32 n = 1;
    memcpy(p + 8, &pid, 4);
    if (ps_bias) {
        memcpy(p + 20, &n, 4);
        memcpy(p + 24, &ppid, 4);
        str_cut(false, (u64)(p + 36), 260, name);
    } else {
        memcpy(p + 28, &n, 4);
        memcpy(p + 32, &ppid, 4);
        str_cut(false, (u64)(p + 44), 260, name);
    }
    return 1;
}
API(Process32First) {
    HOBJ sn = h_get(c, A(0), T_SNAP);
    u8 *p = P(u8, 1);
    if (!sn) return 0;
    if (!p || *(u32 *)p < (ps_bias ? 296u : 304u)) return fail(c, E_PARAM);
    sn->count = 1;
    return proc32_fill_a(p, (u32)getpid(), (u32)getppid(), ps_exe ? ps_exe->name : "program.exe");
}
API(Process32Next) {
    HOBJ sn = h_get(c, A(0), T_SNAP);
    u8 *p = P(u8, 1);
    if (!sn) return 0;
    if (!p || *(u32 *)p < (ps_bias ? 296u : 304u)) return fail(c, E_PARAM);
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

/* ---- normaliz.dll: RFC 3492 IDN Punycode ---- */
static u32 puny_adapt(u32 delta, u32 npoints, bool first) {
    delta = first ? delta / 700 : delta / 2;
    delta += delta / npoints;
    u32 k = 0;
    while (delta > 455) { delta /= 35; k += 36; }
    return k + (36 * delta) / (delta + 38);
}
static char puny_digit(u32 v) { return v < 26 ? (char)('a' + v) : (char)('0' + (v - 26)); }
static int puny_val(u32 ch) {
    if (ch >= 'a' && ch <= 'z') return (int)(ch - 'a');
    if (ch >= 'A' && ch <= 'Z') return (int)(ch - 'A');
    if (ch >= '0' && ch <= '9') return (int)(ch - '0' + 26);
    return -1;
}
static bool puny_encode_label(const u32 *in, size_t n, char *out, size_t cap, size_t *out_n) {
    bool all_ascii = true;
    for (size_t i = 0; i < n; i++) if (in[i] >= 0x80) { all_ascii = false; break; }
    if (all_ascii) {
        if (n > cap) return false;
        for (size_t i = 0; i < n; i++) out[i] = (char)in[i];
        *out_n = n;
        return true;
    }
    size_t pos = 0;
    if (pos + 4 > cap) return false;
    memcpy(out, "xn--", 4); pos = 4;
    size_t b = 0;
    for (size_t i = 0; i < n; i++) {
        if (in[i] < 0x80) {
            if (pos >= cap) return false;
            out[pos++] = (char)in[i];
            b++;
        }
    }
    if (b > 0) { if (pos >= cap) return false; out[pos++] = '-'; }
    size_t h = b;
    u32 m_n = 128, delta = 0, bias = 72;
    while (h < n) {
        u32 m = 0x10FFFFu;
        for (size_t i = 0; i < n; i++) if (in[i] >= m_n && in[i] < m) m = in[i];
        if (m - m_n > (0xFFFFFFFFu - delta) / (u32)(h + 1)) return false;
        delta += (m - m_n) * (u32)(h + 1);
        m_n = m;
        for (size_t i = 0; i < n; i++) {
            if (in[i] < m_n) { if (++delta == 0) return false; }
            else if (in[i] == m_n) {
                u32 q = delta;
                for (u32 k = 36;; k += 36) {
                    u32 t = k <= bias ? 1 : k >= bias + 26 ? 26 : k - bias;
                    if (q < t) break;
                    if (pos >= cap) return false;
                    out[pos++] = puny_digit(t + (q - t) % (36 - t));
                    q = (q - t) / (36 - t);
                }
                if (pos >= cap) return false;
                out[pos++] = puny_digit(q);
                bias = puny_adapt(delta, (u32)(h + 1), h == b);
                delta = 0;
                h++;
            }
        }
        delta++; m_n++;
    }
    *out_n = pos;
    return true;
}
static bool puny_decode_label(const u32 *in, size_t n, u32 *out, size_t cap, size_t *out_n) {
    if (n < 4 || low(in[0]) != 'x' || low(in[1]) != 'n' || in[2] != '-' || in[3] != '-') {
        if (n > cap) return false;
        memcpy(out, in, n * sizeof(u32));
        *out_n = n;
        return true;
    }
    const u32 *s = in + 4;
    size_t slen = n - 4, delim = 0, pos = 0;
    for (size_t i = 0; i < slen; i++) if (s[i] == '-') delim = i;
    if (delim > 0) {
        if (delim > cap) return false;
        for (size_t i = 0; i < delim; i++) { if (s[i] >= 0x80) return false; out[pos++] = s[i]; }
    }
    size_t idx = delim ? delim + 1 : 0;
    u32 cp = 128, i_acc = 0, bias = 72;
    while (idx < slen) {
        u32 oldi = i_acc, w = 1;
        for (u32 k = 36;; k += 36) {
            if (idx >= slen) return false;
            int d = puny_val(s[idx++]);
            if (d < 0) return false;
            if ((u32)d > (0xFFFFFFFFu - i_acc) / w) return false;
            i_acc += (u32)d * w;
            u32 t = k <= bias ? 1 : k >= bias + 26 ? 26 : k - bias;
            if ((u32)d < t) break;
            if (w > 0xFFFFFFFFu / (36 - t)) return false;
            w *= (36 - t);
        }
        bias = puny_adapt(i_acc - oldi, (u32)(pos + 1), oldi == 0);
        cp += i_acc / (u32)(pos + 1);
        i_acc %= (u32)(pos + 1);
        if (pos >= cap || cp > 0x10FFFFu) return false;
        memmove(out + i_acc + 1, out + i_acc, (pos - i_acc) * sizeof(u32));
        out[i_acc++] = cp;
        pos++;
    }
    *out_n = pos;
    return true;
}
static size_t u16_to_cps(const u16 *s, i32 len, u32 *cps, size_t cap, bool *has_nul) {
    size_t n = 0;
    *has_nul = false;
    for (i32 i = 0; len < 0 || i < len; i++) {
        u16 ch = s[i];
        if (len < 0 && !ch) { *has_nul = true; break; }
        u32 cp = ch;
        if (ch >= 0xD800 && ch < 0xDC00 && (len < 0 || i + 1 < len) && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
            cp = 0x10000u + (((u32)ch - 0xD800u) << 10) + ((u32)s[++i] - 0xDC00u);
        }
        if (n < cap) cps[n] = cp;
        n++;
    }
    return n;
}
API(IdnToAscii) {
    const u16 *src = P(u16, 1);
    i32 srclen = I(2), cap = I(4);
    u16 *dst = P(u16, 3);
    if (!src || (srclen < -1) || cap < 0) return fail(c, E_PARAM);
    u32 cps[512];
    bool has_nul = false;
    size_t n = u16_to_cps(src, srclen, cps, 512, &has_nul);
    if (n > 512) return fail(c, E_PARAM);
    char out[1024];
    size_t opos = 0, start = 0;
    for (size_t i = 0; i <= n; i++) {
        bool sep = (i == n) || cps[i] == '.' || cps[i] == 0x3002 || cps[i] == 0xFF0E || cps[i] == 0xFF61;
        if (!sep) continue;
        size_t llen = 0;
        if (i > start) {
            u32 lower_lbl[256];
            size_t cnt = i - start;
            if (cnt > 256) return fail(c, E_PARAM);
            for (size_t j = 0; j < cnt; j++) lower_lbl[j] = low(cps[start + j]);
            if (!puny_encode_label(lower_lbl, cnt, out + opos, sizeof out - opos - 2, &llen)) return fail(c, E_NAME);
            opos += llen;
        }
        if (i < n) out[opos++] = '.';
        start = i + 1;
    }
    size_t total = opos + (has_nul ? 1 : 0);
    if (cap == 0) return total;
    if (!dst || (size_t)cap < total) return fail(c, E_BUF);
    for (size_t i = 0; i < opos; i++) dst[i] = (u16)(u8)out[i];
    if (has_nul) dst[opos] = 0;
    return total;
}
API(IdnToUnicode) {
    const u16 *src = P(u16, 1);
    i32 srclen = I(2), cap = I(4);
    u16 *dst = P(u16, 3);
    if (!src || (srclen < -1) || cap < 0) return fail(c, E_PARAM);
    u32 cps[512];
    bool has_nul = false;
    size_t n = u16_to_cps(src, srclen, cps, 512, &has_nul);
    if (n > 512) return fail(c, E_PARAM);
    u32 out[1024];
    size_t opos = 0, start = 0;
    for (size_t i = 0; i <= n; i++) {
        bool sep = (i == n) || cps[i] == '.';
        if (!sep) continue;
        size_t llen = 0;
        if (i > start) {
            if (!puny_decode_label(cps + start, i - start, out + opos, 1024 - opos - 2, &llen)) return fail(c, E_NAME);
            opos += llen;
        }
        if (i < n) out[opos++] = '.';
        start = i + 1;
    }
    u16 u16out[2048];
    size_t ulen = 0;
    for (size_t i = 0; i < opos; i++) {
        if (out[i] < 0x10000u) u16out[ulen++] = (u16)out[i];
        else { u32 v = out[i] - 0x10000u; u16out[ulen++] = (u16)(0xD800u + (v >> 10)); u16out[ulen++] = (u16)(0xDC00u + (v & 0x3FFu)); }
    }
    if (has_nul) u16out[ulen++] = 0;
    if (cap == 0) return ulen;
    if (!dst || (size_t)cap < ulen) return fail(c, E_BUF);
    memcpy(dst, u16out, ulen * 2);
    return ulen;
}

/* ---- secur32.dll InitSecurityInterfaceA / W ---- */
static u64 g_sec_tbl_a[28], g_sec_tbl_w[28];
static pthread_once_t g_sec_tbl_once = PTHREAD_ONCE_INIT;
static void sec_tbl_init(void) {
    g_sec_tbl_a[0] = 1; /* SECURITY_SUPPORT_PROVIDER_INTERFACE_VERSION */
    g_sec_tbl_a[1] = ps_thunk("EnumerateSecurityPackagesA");
    g_sec_tbl_a[3] = ps_thunk("AcquireCredentialsHandleA");
    g_sec_tbl_a[4] = ps_thunk("FreeCredentialsHandle");
    g_sec_tbl_a[6] = ps_thunk("InitializeSecurityContextA");
    g_sec_tbl_a[7] = ps_thunk("AcceptSecurityContext");
    g_sec_tbl_a[9] = ps_thunk("DeleteSecurityContext");
    g_sec_tbl_a[10] = ps_thunk("ApplyControlToken");
    g_sec_tbl_a[11] = ps_thunk("QueryContextAttributesA");
    g_sec_tbl_a[16] = ps_thunk("FreeContextBuffer");
    g_sec_tbl_a[17] = ps_thunk("QuerySecurityPackageInfoA");
    g_sec_tbl_a[25] = ps_thunk("EncryptMessage");
    g_sec_tbl_a[26] = ps_thunk("DecryptMessage");
    memcpy(g_sec_tbl_w, g_sec_tbl_a, sizeof g_sec_tbl_w);
    g_sec_tbl_w[1] = ps_thunk("EnumerateSecurityPackagesW");
    g_sec_tbl_w[3] = ps_thunk("AcquireCredentialsHandleW");
    g_sec_tbl_w[6] = ps_thunk("InitializeSecurityContextW");
    g_sec_tbl_w[11] = ps_thunk("QueryContextAttributesW");
    g_sec_tbl_w[17] = ps_thunk("QuerySecurityPackageInfoW");
}
API(InitSecurityInterfaceA) { (void)c; pthread_once(&g_sec_tbl_once, sec_tbl_init); return (u64)g_sec_tbl_a; }
API(InitSecurityInterfaceW) { (void)c; pthread_once(&g_sec_tbl_once, sec_tbl_init); return (u64)g_sec_tbl_w; }

/* ---- crypt32.dll CertGetEnhancedKeyUsage / CertGetIntendedKeyUsage ---- */
/* CertGetEnhancedKeyUsage lives in picosoft_runtimes.inc */
API(CertGetIntendedKeyUsage) {
    WinCertContext *ctx = P(WinCertContext, 1);
    u8 *out = P(u8, 2);
    u32 cb = U(3);
    if (!ctx || !out || !cb) return fail(c, E_PARAM);
    memset(out, 0, cb);
    set_err(c, 0);
    return 0; /* no key usage extension => valid for all uses (GetLastError == 0) */
}

/* ---- WS2_32 WSAEventSelect / WSAEnumNetworkEvents / WSAAddressToString / gethostbyaddr / GetHostNameW ---- */
typedef struct EvSel { int fd; Obj *ev; u32 mask; } EvSel;
static pthread_mutex_t g_evsel_mu = PTHREAD_MUTEX_INITIALIZER;
static EvSel g_evsel[128];
static int g_evsel_wake[2] = {-1, -1};
static bool g_evsel_started;

static short evsel_poll_events(u32 mask) {
    short ev = 0;
    if (mask & (1u | 8u | 32u)) ev |= POLLIN;   /* FD_READ | FD_ACCEPT | FD_CLOSE */
    if (mask & (2u | 16u)) ev |= POLLOUT;       /* FD_WRITE | FD_CONNECT */
    if (mask & 4u) ev |= POLLPRI;               /* FD_OOB */
    return ev;
}
static void *evsel_thread(void *arg) {
    (void)arg;
    for (;;) {
        struct pollfd pf[129];
        Obj *evs[129];
        int n = 1;
        pf[0] = (struct pollfd){g_evsel_wake[0], POLLIN, 0};
        evs[0] = NULL;
        pthread_mutex_lock(&g_evsel_mu);
        for (int i = 0; i < 128; i++) {
            if (g_evsel[i].fd >= 0 && g_evsel[i].ev && !g_evsel[i].ev->signaled) {
                pf[n] = (struct pollfd){g_evsel[i].fd, evsel_poll_events(g_evsel[i].mask), 0};
                evs[n] = g_evsel[i].ev;
                evs[n]->refs++;
                n++;
            }
        }
        pthread_mutex_unlock(&g_evsel_mu);
        int r = poll(pf, (nfds_t)n, 50);
        if (r > 0) {
            if (pf[0].revents & POLLIN) { char b[64]; (void)!read(g_evsel_wake[0], b, sizeof b); }
            for (int i = 1; i < n; i++) {
                if (pf[i].revents & (POLLIN | POLLOUT | POLLPRI | POLLHUP | POLLERR))
                    signal_obj(evs[i], true);
                if (pf[i].revents & POLLNVAL) {
                    pthread_mutex_lock(&g_evsel_mu);
                    for (int k = 0; k < 128; k++) if (g_evsel[k].fd == pf[i].fd) { Obj *old = g_evsel[k].ev; g_evsel[k].fd = -1; g_evsel[k].ev = NULL; g_evsel[k].mask = 0; if (old) obj_drop(old); }
                    pthread_mutex_unlock(&g_evsel_mu);
                }
            }
        }
        for (int i = 1; i < n; i++) obj_drop(evs[i]);
    }
    return NULL;
}
API(WSAEventSelect) {
    int fd = sock_fd(A(0));
    if (fd < 0) { set_err(c, 10038); return (u64)(i64)-1; }
    u64 ev_h = A(1);
    u32 mask = U(2);
    Obj *ev = NULL;
    if (ev_h && mask) {
        ev = h_get(c, ev_h, T_EVENT);
        if (!ev) { set_err(c, 10022); return (u64)(i64)-1; }
        int fl = fcntl(fd, F_GETFL);
        if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    }
    pthread_mutex_lock(&g_evsel_mu);
    if (!g_evsel_started) {
        for (int i = 0; i < 128; i++) g_evsel[i].fd = -1;
        if (!pipe(g_evsel_wake)) {
            fcntl(g_evsel_wake[0], F_SETFD, FD_CLOEXEC); fcntl(g_evsel_wake[1], F_SETFD, FD_CLOEXEC);
            fcntl(g_evsel_wake[0], F_SETFL, O_NONBLOCK); fcntl(g_evsel_wake[1], F_SETFL, O_NONBLOCK);
            pthread_t th;
            if (!pthread_create(&th, NULL, evsel_thread, NULL)) { pthread_detach(th); g_evsel_started = true; }
        }
    }
    int slot = -1;
    for (int i = 0; i < 128; i++) {
        if (g_evsel[i].fd == fd) { slot = i; break; }
        if (slot < 0 && g_evsel[i].fd < 0) slot = i;
    }
    if (slot >= 0) {
        Obj *old = g_evsel[slot].ev;
        if (ev && mask) {
            ev->refs++;
            g_evsel[slot] = (EvSel){fd, ev, mask};
        } else {
            g_evsel[slot] = (EvSel){-1, NULL, 0};
        }
        if (old) obj_drop(old);
    }
    pthread_mutex_unlock(&g_evsel_mu);
    if (ev && mask) {
        struct pollfd pf = {fd, evsel_poll_events(mask), 0};
        if (poll(&pf, 1, 0) > 0 && (pf.revents & (POLLIN | POLLOUT | POLLPRI | POLLHUP | POLLERR)))
            signal_obj(ev, true);
        if (g_evsel_wake[1] >= 0) (void)!write(g_evsel_wake[1], "x", 1);
    }
    if (ev) obj_drop(ev);
    return 0;
}
API(WSAEnumNetworkEvents) {
    int fd = sock_fd(A(0));
    u64 ev_h = A(1);
    u8 *out = P(u8, 2);
    if (fd < 0) { set_err(c, 10038); return (u64)(i64)-1; }
    if (!out) { set_err(c, 10014); return (u64)(i64)-1; }
    if (ev_h) { HOBJ ev = h_get(c, ev_h, T_EVENT); if (ev) signal_obj(ev, false); }
    u32 mask = 0x3Fu;
    pthread_mutex_lock(&g_evsel_mu);
    for (int i = 0; i < 128; i++) if (g_evsel[i].fd == fd) { mask = g_evsel[i].mask; break; }
    pthread_mutex_unlock(&g_evsel_mu);
    memset(out, 0, 44);
    struct pollfd pf = {fd, (short)(POLLIN | POLLOUT | POLLPRI), 0};
    i32 evs = 0;
    i32 errs[10] = {0};
    int soerr = 0;
    socklen_t sl = sizeof soerr;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl);
    i32 werr = soerr ? (i32)wsa_of(soerr) : 0;
    if (poll(&pf, 1, 0) > 0) {
        if (pf.revents & POLLIN) {
            u8 b;
            ssize_t pk = recv(fd, &b, 1, MSG_PEEK | MSG_DONTWAIT);
            if (pk == 0) {
                if (mask & 32u) { evs |= 32; errs[5] = werr; }
            } else {
                if (mask & 1u) { evs |= 1; errs[0] = werr; }
                if (mask & 8u) { evs |= 8; errs[3] = werr; }
            }
        }
        if (pf.revents & POLLOUT) {
            if (mask & 2u) { evs |= 2; errs[1] = werr; }
            if (mask & 16u) { evs |= 16; errs[4] = werr; }
        }
        if (pf.revents & POLLPRI) {
            if (mask & 4u) { evs |= 4; errs[2] = werr; }
        }
        if (pf.revents & (POLLHUP | POLLERR)) {
            if (mask & 32u) { evs |= 32; errs[5] = werr; }
            if (werr && (mask & 16u)) { evs |= 16; errs[4] = werr; }
        }
    }
    memcpy(out, &evs, 4);
    memcpy(out + 4, errs, 40);
    if (g_evsel_wake[1] >= 0) (void)!write(g_evsel_wake[1], "x", 1);
    return 0;
}
/* WSAAddressToString lives in picosoft_runtimes.inc */
API(gethostbyaddr) {
    struct hostent *h = gethostbyaddr(P(void, 0), I(1), af_host(U(2)));
    if (!h) { set_err(c, 11001); return 0; }
    return (u64)h;
}
/* GetHostNameW and if_nametoindex live in picosoft_runtimes.inc */

/* ---- CRT _findfirst / _findnext / _findclose / _byteswap / freopen_s / _getch ---- */
static void crt_find_fill(const char *dir, const char *name, u8 *out, bool w, bool sz64) {
    char full[PATH_MAX];
    snprintf(full, sizeof full, "%s/%s", dir, name);
    struct stat st = {0};
    lstat(full, &st);
    u32 attr = 0;
    if (S_ISDIR(st.st_mode)) attr |= 0x10;
    if (!(st.st_mode & 0222)) attr |= 0x01;
    i64 cr = BTIM(&st).tv_sec, ac = ATIM(&st).tv_sec, wr = MTIM(&st).tv_sec;
    memset(out, 0, sz64 ? (w ? 560 : 304) : (w ? 560 : 296));
    memcpy(out, &attr, 4);
    memcpy(out + 8, &cr, 8);
    memcpy(out + 16, &ac, 8);
    memcpy(out + 24, &wr, 8);
    if (sz64) {
        i64 sz = S_ISDIR(st.st_mode) ? 0 : (i64)st.st_size;
        memcpy(out + 32, &sz, 8);
        str_cut(w, (u64)(out + 40), 260, name);
    } else {
        u32 sz = S_ISDIR(st.st_mode) ? 0 : (u32)st.st_size;
        memcpy(out + 32, &sz, 4);
        str_cut(w, (u64)(out + 36), 260, name);
    }
}
static bool crt_find_step(Obj *o, u8 *out, bool w, bool sz64) {
    for (struct dirent *e; (e = readdir(o->d));) {
        if (!glob(o->mask, e->d_name)) continue;
        crt_find_fill(o->path, e->d_name, out, w, sz64);
        return true;
    }
    return false;
}
static u64 crt_find_first(Cpu *c, bool w, bool sz64) {
    char *pat = str_in(c, w, A(0));
    u8 *out = P(u8, 1);
    if (!pat || !out) { set_errno(c, EINVAL); return (u64)(i64)-1; }
    char *h = host_path(c, pat);
    char *s = strrchr(h, '/');
    char *dir = s ? (s == h ? strdup("/") : strndup(h, (size_t)(s - h))) : strdup(".");
    char *mask = strdup(s ? s + 1 : h);
    Obj *o = obj_new(T_FIND);
    o->mask = mask;
    o->path = dir;
    o->d = opendir(dir);
    if (!o->d || !crt_find_step(o, out, w, sz64)) {
        obj_free(o);
        set_errno(c, ENOENT);
        return (u64)(i64)-1;
    }
    return h_add(o);
}
static u64 crt_find_next(Cpu *c, bool w, bool sz64) {
    HOBJ o = h_get(c, A(0), T_FIND);
    if (!o || !A(1)) { set_errno(c, EINVAL); return (u64)(i64)-1; }
    if (!crt_find_step(o, P(u8, 1), w, sz64)) { set_errno(c, ENOENT); return (u64)(i64)-1; }
    return 0;
}
API(_findfirst64i32) { return crt_find_first(c, false, false); }
API(_findnext64i32) { return crt_find_next(c, false, false); }
API(_findfirst64) { return crt_find_first(c, false, true); }
API(_findnext64) { return crt_find_next(c, false, true); }
API(_wfindfirst64i32) { return crt_find_first(c, true, false); }
API(_wfindnext64i32) { return crt_find_next(c, true, false); }
API(_wfindfirst64) { return crt_find_first(c, true, true); }
API(_wfindnext64) { return crt_find_next(c, true, true); }
ALIAS(_findfirst, _findfirst64i32) ALIAS(_findnext, _findnext64i32)
ALIAS(_wfindfirst, _wfindfirst64i32) ALIAS(_wfindnext, _wfindnext64i32)
API(_findclose) { return h_close(A(0)) ? 0 : (set_errno(c, ENOENT), (u64)(i64)-1); }

API(_byteswap_ushort) { u16 x = (u16)U(0); return (u16)((x >> 8) | (x << 8)); }

API(freopen_s) {
    u64 *out = P(u64, 0);
    if (!out || !A(1) || !A(2) || !A(3)) { set_errno(c, EINVAL); return 22; }
    u64 r = f_reopen(c, str_in(c, false, A(1)), str_in(c, false, A(2)), gf(A(3)));
    *out = r;
    return r ? 0 : (u32)(*c_errno(c) ? *c_errno(c) : 22);
}
API(_wfreopen_s) {
    u64 *out = P(u64, 0);
    if (!out || !A(1) || !A(2) || !A(3)) { set_errno(c, EINVAL); return 22; }
    u64 r = f_reopen(c, str_in(c, true, A(1)), str_in(c, true, A(2)), gf(A(3)));
    *out = r;
    return r ? 0 : (u32)(*c_errno(c) ? *c_errno(c) : 22);
}
API(_getch) { u8 ch = 0; ssize_t k = read(host_fd(0) >= 0 ? host_fd(0) : 0, &ch, 1); return k == 1 ? (u64)ch : (u64)(i64)-1; }
API(_getche) { u8 ch = 0; ssize_t k = read(host_fd(0) >= 0 ? host_fd(0) : 0, &ch, 1); if (k == 1) { (void)!write(1, &ch, 1); return (u64)ch; } return (u64)(i64)-1; }

/* ---- ADVAPI32 GetNamedSecurityInfo / IsWellKnownSid + KERNEL32 MapViewOfFileEx ---- */
AW(GetNamedSecurityInfo) {
    char *p = PATHARG(0);
    u32 obj_type = U(1), what = U(2);
    if (!p || !A(7)) return E_PARAM;
    if (obj_type != 1) return E_UNSUP; /* SE_FILE_OBJECT */
    struct stat st;
    if (lstat(p, &st)) return err_of(errno);
    u8 own[SID_MAX], grp[SID_MAX], dacl[256];
    Sd d = {0};
    if (what & 1) { sid_make(own, 22, 2, (u32[]){1, (u32)st.st_uid}); d.part[0] = own; }
    if (what & 2) { sid_make(grp, 22, 2, (u32[]){2, (u32)st.st_gid}); d.part[1] = grp; }
    if (what & 4) { build_posix_dacl(&st, dacl, sizeof dacl); d.part[3] = dacl; d.ctl |= SD_DACL; }
    u8 *r = sd_pack(&d);
    sd_open(r, &d);
    if (what & 1) PUT(u64, 3, (u64)d.part[0]);
    if (what & 2) PUT(u64, 4, (u64)d.part[1]);
    if (what & 4) PUT(u64, 5, (u64)d.part[3]);
    if (what & 8) PUT(u64, 6, 0);
    *P(u64, 7) = (u64)r;
    return 0;
}
API(IsWellKnownSid) {
    const u8 *sid = P(u8, 0);
    u32 type = U(1);
    if (!sid || !sid_ok(sid)) return 0;
    u8 ref[SID_MAX];
    const char *tag = NULL;
    switch (type) {
    case 1: tag = "WD"; break;  /* WinWorldSid */
    case 17: tag = "AU"; break; /* WinAuthenticatedUserSid */
    case 22: tag = "SY"; break; /* WinLocalSystemSid */
    case 26: tag = "BA"; break; /* WinBuiltinAdministratorsSid */
    default: return 0;
    }
    if (!sid_known(tag, ref)) return 0;
    u32 l = sid_len(ref);
    return sid_len(sid) == l && !memcmp(sid, ref, l);
}
/* MapViewOfFileEx lives in picosoft_runtimes.inc */

/* ---- GetLogicalProcessorInformationEx ---- */
API(GetLogicalProcessorInformationEx) {
    u32 rel = U(0);
    u8 *buf = P(u8, 1);
    u32 *plen = P(u32, 2);
    if (!plen) return fail(c, E_PARAM);
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) n = 1;
    if (n > 64) n = 64;
    u32 ncpu = (u32)n;
    u64 mask = cpu_mask();
    u32 need_sz = 0;
    if (rel == 0) need_sz = ncpu * 48u;            /* RelationProcessorCore */
    else if (rel == 3) need_sz = 48u;              /* RelationProcessorPackage */
    else if (rel == 4) need_sz = 80u;              /* RelationGroup */
    else if (rel == 0xFFFFu) need_sz = ncpu * 48u + 80u;
    else { *plen = 0; return 1; }
    if (!buf || *plen < need_sz) { *plen = need_sz; return fail(c, E_BUF); }
    memset(buf, 0, need_sz);
    u32 pos = 0;
    if (rel == 0 || rel == 0xFFFFu) {
        for (u32 i = 0; i < ncpu; i++) {
            u8 *p = buf + pos;
            u32 r = 0, sz = 48; u16 gc = 1; u64 m = 1ull << i;
            memcpy(p, &r, 4); memcpy(p + 4, &sz, 4);
            memcpy(p + 30, &gc, 2); memcpy(p + 32, &m, 8);
            pos += 48;
        }
    } else if (rel == 3) {
        u32 r = 3, sz = 48; u16 gc = 1;
        memcpy(buf, &r, 4); memcpy(buf + 4, &sz, 4);
        memcpy(buf + 30, &gc, 2); memcpy(buf + 32, &mask, 8);
        pos += 48;
    }
    if (rel == 4 || rel == 0xFFFFu) {
        u8 *p = buf + pos;
        u32 r = 4, sz = 80; u16 one = 1;
        memcpy(p, &r, 4); memcpy(p + 4, &sz, 4);
        memcpy(p + 8, &one, 2); memcpy(p + 10, &one, 2);
        p[32] = (u8)ncpu; p[33] = (u8)ncpu;
        memcpy(p + 72, &mask, 8);
        pos += 80;
    }
    *plen = pos;
    return 1;
}

/* ---- NT native object/sync/process/system/memory/Rtl calls ---- */
static char *nt_oa_name(Cpu *c, const u64 *oa) {
    if (!oa || !oa[2]) return NULL;
    const u16 *us = (const u16 *)oa[2];
    if (!us[0]) return NULL;
    u64 text;
    memcpy(&text, us + 4, 8);
    if (!text) return NULL;
    return str_n(c, true, text, us[0] / 2);
}

API(NtClose) {
    u64 h = A(0);
    if (h >= ~1ull) return 0;
    if (is_sock(h)) return api_closesocket(c) == 0 ? 0 : 0xC0000008u;
    return h_close(h) ? 0 : 0xC0000008u;
}
ALIAS(ZwClose, NtClose)
static u64 nt_open_key(Cpu *c, bool create) {
    const u64 *oa = P(u64, 2);
    const char *name = nt_oa_name(c, oa);
    if (!A(0) || !oa || (u32)oa[0] != 48 || !name) return 0xc000000du;
    u64 root = oa[1];
    if (!root) {
        const char *machine = "\\Registry\\Machine", *users = "\\Registry\\User";
        if (!strncasecmp(name, machine, strlen(machine))) {
            root = 0x80000002; name += strlen(machine);
        } else if (!strncasecmp(name, users, strlen(users))) {
            root = 0x80000003; name += strlen(users);
        } else return 0xc000003au;
        if (*name && *name != '\\') return 0xc000003au;
    }
    char *path = reg_path(c, root, name);
    if (!path) return 0xc0000008u;
    reg_begin(create);
    bool found = is_root(path) || reg_key_view(path);
    if (!found && create) reg_add(path);
    u32 err = reg_end(0, create && !found);
    if (err) return status_of(err);
    if (!found && !create) return 0xc0000034u;
    if (create) PUT(u32, 6, found ? 2 : 1);
    *P(u64, 0) = key_handle(path);
    return 0;
}
API(NtOpenKey) { return nt_open_key(c, false); }
API(NtCreateKey) { return nt_open_key(c, true); }
API(NtQueryValueKey) {
    /* KeyValuePartialInformation */
    if (U(2) != 2) return 0xc0000003u;
    HOBJ key = h_get(c, A(0), T_KEY);
    if (!key) return 0xc0000008u;
    const u16 *us = P(u16, 1);
    if (!us || !A(5)) return 0xc000000du;
    u64 text;
    memcpy(&text, us + 4, 8);
    const char *name = us[0] ? str_n(c, true, text, us[0] / 2) : "";
    if (!name) return 0xc000000du;
    reg_begin(false);
    RVal *v = reg_val_view(key->path, name);
    if (!v) return reg_end(0xc0000034u, false);
    if (v->n > UINT32_MAX - 12) return reg_end(0xc000000du, false);
    u32 len = 12 + v->n;
    PUT(u32, 5, len);
    if (U(4) < 12 || !A(3)) return reg_end(0xc0000023u, false);
    u32 header[] = {0, v->type, v->n};
    memcpy(P(u8, 3), header, 12);
    u32 n = U(4) < len ? U(4) - 12 : v->n;
    if (n) memcpy(P(u8, 3) + 12, v->data, n);
    return reg_end(n < len - 12 ? 0x80000005u : 0, false);
}

API(NtCreateEvent) {
    u64 *out = P(u64, 0);
    const u64 *oa = P(u64, 2);
    u32 etype = U(3); /* 0 = NotificationEvent (manual), 1 = SynchronizationEvent (auto) */
    bool init = !!U(4);
    if (!out) return 0xC000000Du;
    char *name = nt_oa_name(c, oa);
    Obj *o = obj_new(T_EVENT);
    o->manual = (etype == 0);
    o->signaled = init;
    if (oa && (oa[3] & 2)) o->inherit = true; /* OBJ_INHERIT */
    if (name && *name) {
        const char *bn = strrchr(name, '\\');
        u32 e = shared_open(c, o, bn ? bn + 1 : name, true);
        if (e && e != E_AEXISTS) { obj_free(o); return status_of(e); }
        *out = h_add(o);
        return e == E_AEXISTS ? 0x40000000u : 0; /* STATUS_OBJECT_NAME_EXISTS */
    }
    *out = h_add(o);
    return 0;
}
API(NtOpenEvent) {
    u64 *out = P(u64, 0);
    const u64 *oa = P(u64, 2);
    char *name = nt_oa_name(c, oa);
    if (!out || !name || !*name) return 0xC0000034u;
    const char *bn = strrchr(name, '\\');
    Obj *o = obj_new(T_EVENT);
    u32 e = shared_open(c, o, bn ? bn + 1 : name, false);
    if (e) { obj_free(o); return status_of(e); }
    *out = h_add(o);
    return 0;
}
API(NtSetEvent) {
    HOBJ o = h_get(c, A(0), T_EVENT);
    if (!o) return 0xC0000008u;
    PUT(i32, 1, o->signaled ? 1 : 0);
    signal_obj(o, true);
    return 0;
}
API(NtResetEvent) {
    HOBJ o = h_get(c, A(0), T_EVENT);
    if (!o) return 0xC0000008u;
    PUT(i32, 1, o->signaled ? 1 : 0);
    signal_obj(o, false);
    return 0;
}
API(NtClearEvent) {
    HOBJ o = h_get(c, A(0), T_EVENT);
    if (!o) return 0xC0000008u;
    signal_obj(o, false);
    return 0;
}
API(NtQueryEvent) {
    HOBJ o = h_get(c, A(0), T_EVENT);
    u8 *out = P(u8, 2);
    u32 len = U(3);
    if (!o) return 0xC0000008u;
    if (U(1) != 0) return 0xC0000003u;
    PUT(u32, 4, 8);
    if (!out || len < 8) return 0xC0000004u;
    u32 et = o->manual ? 0 : 1, st = o->signaled ? 1 : 0;
    memcpy(out, &et, 4); memcpy(out + 4, &st, 4);
    return 0;
}
API(NtWaitForSingleObject) {
    u64 h = A(0);
    bool alert = !!U(1);
    const i64 *to = P(i64, 2);
    u32 ms = 0xFFFFFFFFu;
    if (to) {
        i64 v = *to;
        if (v == 0) ms = 0;
        else if (v < 0) ms = (u32)((-v) / 10000);
        else { i64 d = v - (i64)now_ft(); ms = d > 0 ? (u32)(d / 10000) : 0; }
    }
    HOBJ o = h_get(c, h, 0);
    if (!o) return 0xC0000008u;
    u32 r = wait_objs_ex(c, &o, 1, false, ms, alert);
    if (r == 192) return 0x000000C0u; /* STATUS_USER_APC */
    if (r == 0) return 0;
    if (r == 0x80) return 0x80; /* STATUS_ABANDONED_WAIT_0 */
    if (r == 258) return 258;   /* STATUS_TIMEOUT */
    return 0xC0000008u;
}

API(NtCreateMutant) {
    u64 *out = P(u64, 0);
    const u64 *oa = P(u64, 2);
    bool own = !!U(3);
    if (!out) return 0xC000000Du;
    char *name = nt_oa_name(c, oa);
    Obj *o = obj_new(T_MUTEX);
    if (own) { o->owner = g_self_thread(c) ? g_self_thread(c)->id : 1; o->depth = 1; }
    if (oa && (oa[3] & 2)) o->inherit = true;
    if (name && *name) {
        const char *bn = strrchr(name, '\\');
        u32 e = shared_open(c, o, bn ? bn + 1 : name, true);
        if (e && e != E_AEXISTS) { obj_free(o); return status_of(e); }
        *out = h_add(o);
        return e == E_AEXISTS ? 0x40000000u : 0;
    }
    *out = h_add(o);
    return 0;
}
API(NtOpenMutant) {
    u64 *out = P(u64, 0);
    char *name = nt_oa_name(c, P(u64, 2));
    if (!out || !name || !*name) return 0xC0000034u;
    const char *bn = strrchr(name, '\\');
    Obj *o = obj_new(T_MUTEX);
    u32 e = shared_open(c, o, bn ? bn + 1 : name, false);
    if (e) { obj_free(o); return status_of(e); }
    *out = h_add(o);
    return 0;
}
API(NtCreateSemaphore) {
    u64 *out = P(u64, 0);
    const u64 *oa = P(u64, 2);
    i32 init = I(3), mx = I(4);
    if (!out || mx <= 0 || init < 0 || init > mx) return 0xC000000Du;
    char *name = nt_oa_name(c, oa);
    Obj *o = obj_new(T_SEM);
    o->count = init; o->max = mx;
    if (oa && (oa[3] & 2)) o->inherit = true;
    if (name && *name) {
        const char *bn = strrchr(name, '\\');
        u32 e = shared_open(c, o, bn ? bn + 1 : name, true);
        if (e && e != E_AEXISTS) { obj_free(o); return status_of(e); }
        *out = h_add(o);
        return e == E_AEXISTS ? 0x40000000u : 0;
    }
    *out = h_add(o);
    return 0;
}
API(NtOpenSemaphore) {
    u64 *out = P(u64, 0);
    char *name = nt_oa_name(c, P(u64, 2));
    if (!out || !name || !*name) return 0xC0000034u;
    const char *bn = strrchr(name, '\\');
    Obj *o = obj_new(T_SEM);
    u32 e = shared_open(c, o, bn ? bn + 1 : name, false);
    if (e) { obj_free(o); return status_of(e); }
    *out = h_add(o);
    return 0;
}
API(NtQuerySemaphore) {
    HOBJ o = h_get(c, A(0), T_SEM);
    u8 *out = P(u8, 2);
    if (!o) return 0xC0000008u;
    if (U(1) != 0) return 0xC0000003u;
    PUT(u32, 4, 8);
    if (!out || U(3) < 8) return 0xC0000004u;
    i32 cur = o->count, mx = o->max;
    memcpy(out, &cur, 4); memcpy(out + 4, &mx, 4);
    return 0;
}

API(NtCreateSection) {
    u64 *out = P(u64, 0);
    const u64 *oa = P(u64, 2);
    const u64 *pmax = P(u64, 3);
    u32 prot = U(4), file_h = U(6);
    if (!out) return 0xC000000Du;
    HOBJ f = A(6) ? h_get(c, A(6), T_FILE) : NULL;
    if (A(6) && !f) return 0xC0000008u;
    u64 sz = pmax ? *pmax : 0;
    struct stat st = {0};
    if (f && fstat(f->fd, &st)) return status_of(err_of(errno));
    if (!sz) sz = (u64)st.st_size;
    char *name = nt_oa_name(c, oa);
    if (name && *name) {
        const char *bn = strrchr(name, '\\');
        u64 h = mapping_named(c, bn ? bn + 1 : name, sz, prot, true, f);
        if (!h) return status_of(get_err(c));
        *out = h;
        return get_err(c) == E_AEXISTS ? 0x40000000u : 0;
    }
    if (!sz) return 0xC000000Du;
    Obj *o = obj_new(T_MAP);
    o->size = sz; o->max = (i32)(prot & 0xff);
    o->inherit = oa && (oa[3] & 2);
    if (f) {
        if ((u64)st.st_size < sz && ftruncate(f->fd, (off_t)sz)) { obj_free(o); return status_of(err_of(errno)); }
        o->fd = fcntl(f->fd, F_DUPFD_CLOEXEC, 3);
        if (o->fd < 0) { obj_free(o); return status_of(err_of(errno)); }
    } else {
        char t[] = "/tmp/picosoft-map-XXXXXX";
        o->fd = mkstemp(t);
        if (o->fd < 0) { obj_free(o); return status_of(err_of(errno)); }
        unlink(t);
        fcntl(o->fd, F_SETFD, FD_CLOEXEC);
        if (ftruncate(o->fd, (off_t)sz)) { obj_free(o); return status_of(err_of(errno)); }
    }
    (void)file_h;
    *out = h_add(o);
    return 0;
}
API(NtOpenSection) {
    u64 *out = P(u64, 0);
    char *name = nt_oa_name(c, P(u64, 2));
    if (!out || !name || !*name) return 0xC0000034u;
    const char *bn = strrchr(name, '\\');
    u64 h = mapping_named(c, bn ? bn + 1 : name, 0, U(1), false, NULL);
    if (!h) return status_of(get_err(c));
    *out = h;
    return 0;
}
API(NtMapViewOfSection) {
    HOBJ o = h_get(c, A(0), T_MAP);
    u64 *pbase = P(u64, 2);
    u64 *poff = P(u64, 5);
    u64 *pview = P(u64, 6);
    u32 prot = U(9);
    if (!o) return 0xC0000008u;
    if (!pbase || !pview) return 0xC000000Du;
    u64 off = poff ? *poff : 0;
    u64 want = *pbase;
    u64 n = *pview ? *pview : (off < o->size ? o->size - off : 0);
    if (off >= o->size || n > o->size - off) return 0xC000000Du;
    u64 pre = off & (g_pg - 1);
    bool wr = (prot & 0xCCu) != 0; /* PAGE_READWRITE / WRITECOPY / EXECUTE_READWRITE */
    bool cow = (prot == 8 || prot == 0x80);
    void *p = mmap((void *)want, n + pre, PROT_READ | (wr ? PROT_WRITE : 0), cow ? MAP_PRIVATE : MAP_SHARED, o->fd, (off_t)(off - pre));
    if (p == MAP_FAILED) return status_of(err_of(errno));
    if (want && (u64)p != want) { munmap(p, n + pre); return 0xC0000018u; /* STATUS_CONFLICTING_ADDRESSES */ }
    u64 rlen = (n + pre + g_pg - 1) & ~(g_pg - 1);
    region_add((u64)p, rlen, wr ? 4 : 2, 0x40000, true, o);
    o = NULL;
    *pbase = (u64)p + pre;
    *pview = rlen;
    return 0;
}
API(NtUnmapViewOfSection) {
    return region_free(A(1), false) ? 0 : 0xC0000019u;
}

API(NtQuerySystemTime) { if (!A(0)) return 0xC000000Du; *P(u64, 0) = now_ft(); return 0; }
API(NtQueryTimerResolution) { PUT(u32, 0, 156250); PUT(u32, 1, 5000); PUT(u32, 2, 10000); return 0; }
API(NtAllocateLocallyUniqueId) {
    static _Atomic u64 luid_seq = 0x1000;
    if (!A(0)) return 0xC000000Du;
    u64 v = atomic_fetch_add(&luid_seq, 1);
    memcpy(P(void, 0), &v, 8);
    return 0;
}
API(NtFlushBuffersFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1);
    if (!o) return 0xC0000008u;
    int r = fsync(o->fd);
    return nt_done(io, (r && errno != EINVAL && errno != EROFS) ? status_of(err_of(errno)) : 0, 0);
}
API(NtQueryAttributesFile) {
    char *n = nt_oa_name(c, P(u64, 0));
    u64 *q = P(u64, 1);
    if (!n || !q) return 0xC000000Du;
    if (!strncmp(n, "\\??\\", 4)) n += 4;
    char *h = host_path(c, n);
    struct stat st;
    if (!h || lstat(h, &st)) return status_of(err_of(errno));
    q[0] = ft_of(BTIM(&st)); q[1] = ft_of(ATIM(&st)); q[2] = ft_of(MTIM(&st)); q[3] = ft_of(CTIM(&st));
    q[4] = attrs_of(&st, h);
    return 0;
}
API(NtQueryVirtualMemory) {
    u32 cls = U(2);
    if (cls == 0) { /* MemoryBasicInformation */
        if (A(4) < 48) return 0xC0000004u;
        u64 sr0 = c->r[RCX], sr1 = c->r[RDX], sr2 = c->r[R8];
        c->r[RCX] = A(1); c->r[RDX] = A(3); c->r[R8] = A(4);
        u64 r = api_VirtualQuery(c);
        c->r[RCX] = sr0; c->r[RDX] = sr1; c->r[R8] = sr2;
        PUT(u64, 5, r);
        return r ? 0 : 0xC000000Du;
    }
    return 0xC0000003u;
}
API(NtQuerySystemInformation) {
    u32 cls = U(0), len = U(2);
    u8 *out = P(u8, 1);
    switch (cls) {
    case 0: { /* SystemBasicInformation (64 bytes on x64) */
        PUT(u32, 3, 64);
        if (!out || len < 64) return 0xC0000004u;
        memset(out, 0, 64);
        u32 pg = 4096, gran = 65536, ncpu = (u32)sysconf(_SC_NPROCESSORS_ONLN);
        u32 pages = 1024 * 1024;
        u64 lo = 65536, hi = 0x7FFFFFFEFFFFull, mask = cpu_mask();
        memcpy(out + 8, &pg, 4);
        memcpy(out + 12, &pages, 4);
        memcpy(out + 24, &gran, 4);
        memcpy(out + 32, &lo, 8);
        memcpy(out + 40, &hi, 8);
        memcpy(out + 48, &mask, 8);
        out[56] = (u8)(ncpu > 64 ? 64 : ncpu);
        return 0;
    }
    case 3: { /* SystemTimeOfDayInformation (48 bytes) */
        PUT(u32, 3, 48);
        if (!out || len < 48) return 0xC0000004u;
        memset(out, 0, 48);
        u64 cur = now_ft(), boot = cur - now_ns() / 100;
        memcpy(out, &boot, 8); memcpy(out + 8, &cur, 8);
        return 0;
    }
    case 1: { /* SystemProcessorInformation (12 bytes) */
        PUT(u32, 3, 12);
        if (!out || len < 12) return 0xC0000004u;
        memset(out, 0, 12);
        u16 arch = ps_exe && ps_exe->machine == 0xAA64 ? 12 : 9;
        memcpy(out, &arch, 2);
        return 0;
    }
    case 8: { /* SystemProcessorPerformanceInformation (48 bytes per CPU) */
        int ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
        if (ncpu < 1) ncpu = 1;
        u32 need_sz = (u32)ncpu * 48u;
        PUT(u32, 3, need_sz);
        if (!out || len < need_sz) return 0xC0000004u;
        memset(out, 0, need_sz);
        u64 up = now_ns() / 100;
        for (int i = 0; i < ncpu; i++) memcpy(out + (size_t)i * 48, &up, 8);
        return 0;
    }
    }
    return 0xC0000003u;
}
API(NtQueryInformationProcess) {
    HOBJ o = h_get(c, A(0), T_PROC);
    u32 cls = U(1), len = U(3);
    u8 *out = P(u8, 2);
    if (!o) return 0xC0000008u;
    switch (cls) {
    case 0: { /* ProcessBasicInformation (48 bytes on x64) */
        PUT(u32, 4, 48);
        if (!out || len < 48) return 0xC0000004u;
        memset(out, 0, 48);
        u64 peb = 0; memcpy(&peb, c->teb + 0x60, 8);
        u64 aff = cpu_mask(), pid = (u64)(o == &g_self_proc ? getpid() : o->pid), ppid = (u64)getppid();
        memcpy(out + 8, &peb, 8);
        memcpy(out + 16, &aff, 8);
        memcpy(out + 32, &pid, 8);
        memcpy(out + 40, &ppid, 8);
        return 0;
    }
    case 7: case 26: { /* ProcessDebugPort / ProcessWow64Information */
        PUT(u32, 4, 8);
        if (!out || len < 8) return 0xC0000004u;
        memset(out, 0, 8);
        return 0;
    }
    case 27: { /* ProcessImageFileName (UNICODE_STRING + UTF-16) */
        const char *p = g_pgmptr ? g_pgmptr : "";
        char buf[PATH_MAX + 64];
        if (p[0] && p[1] == ':') snprintf(buf, sizeof buf, "\\Device\\HarddiskVolume%d%s", (p[0] == 'Z' || p[0] == 'z') ? 2 : 1, p + 2);
        else snprintf(buf, sizeof buf, "%s", p);
        u32 chars = str_units(true, buf) - 1, bytes = chars * 2, need_sz = 16 + bytes + 2;
        PUT(u32, 4, need_sz);
        if (!out || len < need_sz) return 0xC0000004u;
        u16 l16 = (u16)bytes, ml16 = (u16)(bytes + 2);
        u64 ptr = (u64)(out + 16);
        memset(out, 0, 16);
        memcpy(out, &l16, 2); memcpy(out + 2, &ml16, 2); memcpy(out + 8, &ptr, 8);
        str_out(true, ptr, chars + 1, buf);
        return 0;
    }
    case 31: { /* ProcessDebugFlags */
        PUT(u32, 4, 4);
        if (!out || len < 4) return 0xC0000004u;
        u32 v = 1; memcpy(out, &v, 4);
        return 0;
    }
    case 36: { /* ProcessCookie */
        PUT(u32, 4, 4);
        if (!out || len < 4) return 0xC0000004u;
        u32 v = (u32)getpid() ^ 0xA5A55A5Au; memcpy(out, &v, 4);
        return 0;
    }
    case 43: { /* ProcessImageFileNameWin32 */
        char *w = win_path(c, ps_opt.exe);
        u32 nunits = str_units(true, w), nbytes = (nunits - 1) * 2, need_sz = 16 + nunits * 2;
        PUT(u32, 4, need_sz);
        if (!out || len < need_sz) return 0xC0000004u;
        u16 ulen = (u16)nbytes, umax = (u16)(nunits * 2);
        u64 ptr = (u64)(out + 16);
        memset(out, 0, 16);
        memcpy(out, &ulen, 2); memcpy(out + 2, &umax, 2); memcpy(out + 8, &ptr, 8);
        str_out(true, ptr, nunits, w);
        return 0;
    }
    }
    return 0xC0000003u;
}
API(NtQueryInformationThread) {
    HOBJ o = h_get(c, A(0), T_THREAD);
    u32 cls = U(1), len = U(3);
    u8 *out = P(u8, 2);
    if (!o) return 0xC0000008u;
    if (cls == 0) { /* ThreadBasicInformation (48 bytes) */
        PUT(u32, 4, 48);
        if (!out || len < 48) return 0xC0000004u;
        memset(out, 0, 48);
        u64 teb = (u64)c->teb, pid = (u64)getpid(), tid = o->id, aff = cpu_mask();
        memcpy(out + 8, &teb, 8);
        memcpy(out + 16, &pid, 8);
        memcpy(out + 24, &tid, 8);
        memcpy(out + 32, &aff, 8);
        return 0;
    }
    return 0xC0000003u;
}
API(NtSetInformationThread) {
    HOBJ o = h_get(c, A(0), T_THREAD);
    if (!o) return 0xC0000008u;
    if (U(1) == 4 || U(1) == 17) return 0; /* ThreadAffinityMask / ThreadHideFromDebugger */
    return 0;
}
API(NtOpenProcessToken) {
    u64 sr0 = c->r[RCX], sr1 = c->r[RDX], sr2 = c->r[R8];
    c->r[RCX] = A(0); c->r[RDX] = A(1); c->r[R8] = A(2);
    u64 ok = api_OpenProcessToken(c);
    c->r[RCX] = sr0; c->r[RDX] = sr1; c->r[R8] = sr2;
    return ok ? 0 : status_of(get_err(c));
}
API(NtOpenThreadToken) { return 0xC000007Cu; /* STATUS_NO_TOKEN */ }
API(NtQueryInformationToken) {
    u64 sr0 = c->r[RCX], sr1 = c->r[RDX], sr2 = c->r[R8], sr3 = c->r[R9];
    u64 ok = api_GetTokenInformation(c);
    c->r[RCX] = sr0; c->r[RDX] = sr1; c->r[R8] = sr2; c->r[R9] = sr3;
    return ok ? 0 : status_of(get_err(c));
}
API(NtDuplicateToken) {
    HOBJ o = h_get(c, A(0), T_TOKEN);
    u64 *out = P(u64, 5);
    if (!o) return 0xC0000008u;
    if (!out) return 0xC000000Du;
    *out = token_open(U(1) ? U(1) : (u32)o->max);
    return 0;
}
API(NtAdjustPrivilegesToken) { return 0; }
API(NtSetInformationToken) { return 0xC0000003u; }
/* Guest descriptors cannot be applied to host objects. */
API(NtSetSecurityObject) { (void)c; return 0xc0000022u; }
API(NtAccessCheck) {
    u64 sr0 = c->r[RCX];
    u64 ok = api_AccessCheck(c);
    c->r[RCX] = sr0;
    return ok ? 0 : status_of(get_err(c));
}
API(NtPrivilegeCheck) {
    if (!token_ok(c, A(0), 8)) return 0xC0000008u;
    PUT(u8, 2, 0);
    return 0;
}
API(NtCreateDirectoryObject) {
    u64 *out = P(u64, 0);
    if (!out) return 0xC000000Du;
    Obj *o = obj_new(T_SNAP);
    char *n = nt_oa_name(c, P(u64, 2));
    if (n) o->name = strdup(n);
    *out = h_add(o);
    return 0;
}
API(NtOpenDirectoryObject) {
    u64 *out = P(u64, 0);
    if (!out) return 0xC000000Du;
    Obj *o = obj_new(T_SNAP);
    char *n = nt_oa_name(c, P(u64, 2));
    if (n) o->name = strdup(n);
    *out = h_add(o);
    return 0;
}
API(NtQueryDirectoryObject) { return 0x8000001Au; /* STATUS_NO_MORE_ENTRIES */ }
API(NtOpenSymbolicLinkObject) { return 0xC0000034u; }
API(NtQuerySymbolicLinkObject) { return 0xC0000008u; }
API(NtCreateSymbolicLinkObject) { return 0xC0000022u; }
API(NtCreateJobObject) { u64 *out = P(u64, 0); if (!out) return 0xC000000Du; *out = h_add(obj_new(T_JOB)); return 0; }
API(NtAssignProcessToJobObject) {
    u64 ok = api_AssignProcessToJobObject(c);
    return ok ? 0 : status_of(get_err(c));
}
API(NtQueryInformationJobObject) {
    u64 ok = api_QueryInformationJobObject(c);
    return ok ? 0 : status_of(get_err(c));
}
API(NtSetInformationJobObject) {
    u64 ok = api_SetInformationJobObject(c);
    return ok ? 0 : status_of(get_err(c));
}
API(NtLockFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 4);
    if (!o) return 0xC0000008u;
    int r = flock(o->fd, (U(9) ? LOCK_EX : LOCK_SH) | (U(8) ? LOCK_NB : 0));
    return nt_done(io, r ? 0xC0000054u : 0, 0);
}
API(NtUnlockFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1);
    if (!o) return 0xC0000008u;
    flock(o->fd, LOCK_UN);
    return nt_done(io, 0, 0);
}
API(NtQueryEaFile) { HOBJ o = h_get(c, A(0), T_FILE); if (!o) return 0xC0000008u; return nt_done(P(u64, 1), 0xC000004Fu, 0); }
API(NtFsControlFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 4);
    if (!o) return 0xC0000008u;
    return nt_done(io, 0xC0000010u, 0); /* STATUS_INVALID_DEVICE_REQUEST */
}

/* ---- Rtl* string / heap / wait / SID / SD helpers ---- */
ALIAS(RtlAllocateHeap, HeapAlloc)
ALIAS(RtlFreeHeap, HeapFree)
ALIAS(RtlWaitOnAddress, WaitOnAddress)
ALIAS(RtlWakeAddressSingle, WakeByAddressAll)
ALIAS(RtlLengthSid, GetLengthSid)
API(RtlCopySid) { return api_CopySid(c) ? 0 : get_err(c) == E_BUF ? 0xc0000023u : 0xc0000078u; }
ALIAS(RtlEqualSid, EqualSid)
ALIAS(RtlInitializeSid, InitializeSid)
ALIAS(RtlSubAuthoritySid, GetSidSubAuthority)
ALIAS(RtlSubAuthorityCountSid, GetSidSubAuthorityCount)
ALIAS(RtlIdentifierAuthoritySid, GetSidIdentifierAuthority)
API(RtlEqualPrefixSid) {
    const u8 *a = P(u8, 0), *b = P(u8, 1);
    if (!sid_ok(a) || !sid_ok(b) || a[1] != b[1] || a[1] < 1) return 0;
    return memcmp(a, b, (size_t)(8 + 4 * (a[1] - 1))) == 0;
}
API(RtlInitUnicodeString) {
    u8 *dst = P(u8, 0);
    const u16 *src = P(u16, 1);
    if (!dst) return 0;
    u16 len = 0, maxl = 0;
    if (src) { size_t n = len16(src); len = (u16)(n * 2); maxl = (u16)(len + 2); }
    memcpy(dst, &len, 2); memcpy(dst + 2, &maxl, 2);
    u64 ptr = (u64)src;
    memcpy(dst + 8, &ptr, 8);
    return 0;
}
API(RtlInitAnsiString) {
    u8 *dst = P(u8, 0);
    const char *src = P(char, 1);
    if (!dst) return 0;
    u16 len = 0, maxl = 0;
    if (src) { size_t n = strlen(src); len = (u16)n; maxl = (u16)(n + 1); }
    memcpy(dst, &len, 2); memcpy(dst + 2, &maxl, 2);
    u64 ptr = (u64)src;
    memcpy(dst + 8, &ptr, 8);
    return 0;
}
API(RtlConvertSidToUnicodeString) {
    u16 *out = P(u16, 0);
    if (!out) return 0xc000000du;
    if (!sid_ok(P(u8, 1))) return 0xc0000078u;
    char text[256];
    sid_text(P(u8, 1), text, sizeof text);
    u16 n = (u16)(2 * strlen(text));
    u16 *buf;
    if ((u8)U(2)) {
        buf = wide_dup(text);
        memcpy(out + 4, &buf, sizeof buf);
        out[1] = n + 2;
    } else {
        if (out[1] < n) return 0xc0000023u;
        memcpy(&buf, out + 4, sizeof buf);
        if (!buf) return 0xc000000du;
        for (u16 i = 0; i < n / 2; i++) buf[i] = text[i];
        if (out[1] >= n + 2) buf[n / 2] = 0;
    }
    out[0] = n;
    return 0;
}
API(RtlFreeUnicodeString) {
    u8 *u = P(u8, 0);
    if (!u) return 0;
    u64 ptr = 0; memcpy(&ptr, u + 8, 8);
    free((void *)ptr);
    memset(u, 0, 16);
    return 0;
}
API(RtlUpcaseUnicodeChar) { return up(U(0)); }
static i32 rtl_cmp_ustr(const u8 *a, const u8 *b, bool ci) {
    u16 la = 0, lb = 0; u64 pa = 0, pb = 0;
    memcpy(&la, a, 2); memcpy(&pa, a + 8, 8);
    memcpy(&lb, b, 2); memcpy(&pb, b + 8, 8);
    u32 na = la / 2, nb = lb / 2, n = na < nb ? na : nb;
    const u16 *sa = (const u16 *)pa, *sb = (const u16 *)pb;
    for (u32 i = 0; i < n; i++) {
        u32 ca = ci ? up(sa[i]) : sa[i], cb = ci ? up(sb[i]) : sb[i];
        if (ca != cb) return ca < cb ? -1 : 1;
    }
    return na < nb ? -1 : na > nb ? 1 : 0;
}
API(RtlCompareUnicodeString) { return (u64)(i64)rtl_cmp_ustr(P(u8, 0), P(u8, 1), !!U(2)); }
API(RtlEqualUnicodeString) { return rtl_cmp_ustr(P(u8, 0), P(u8, 1), !!U(2)) == 0; }
API(RtlPrefixUnicodeString) {
    const u8 *pre = P(u8, 0), *str = P(u8, 1);
    bool ci = !!U(2);
    u16 lp = 0, ls = 0; u64 pp = 0, ps = 0;
    memcpy(&lp, pre, 2); memcpy(&pp, pre + 8, 8);
    memcpy(&ls, str, 2); memcpy(&ps, str + 8, 8);
    if (lp > ls) return 0;
    const u16 *sp = (const u16 *)pp, *ss = (const u16 *)ps;
    for (u32 i = 0; i < (u32)(lp / 2); i++) {
        u32 ca = ci ? up(sp[i]) : sp[i], cb = ci ? up(ss[i]) : ss[i];
        if (ca != cb) return 0;
    }
    return 1;
}
API(RtlCopyUnicodeString) {
    u8 *dst = P(u8, 0); const u8 *src = P(u8, 1);
    if (!dst) return 0;
    if (!src) { u16 z = 0; memcpy(dst, &z, 2); return 0; }
    u16 ls = 0, md = 0; u64 ps = 0, pd = 0;
    memcpy(&ls, src, 2); memcpy(&ps, src + 8, 8);
    memcpy(&md, dst + 2, 2); memcpy(&pd, dst + 8, 8);
    u16 cp = ls < md ? ls : md;
    if (cp && pd && ps) memcpy((void *)pd, (void *)ps, cp);
    memcpy(dst, &cp, 2);
    if (cp + 2 <= md && pd) { u16 z = 0; memcpy((u8 *)pd + cp, &z, 2); }
    return 0;
}
API(RtlAppendUnicodeToString) {
    u8 *dst = P(u8, 0); const u16 *src = P(u16, 1);
    if (!src) return 0;
    u16 ld = 0, md = 0; u64 pd = 0;
    memcpy(&ld, dst, 2); memcpy(&md, dst + 2, 2); memcpy(&pd, dst + 8, 8);
    u32 add = (u32)(len16(src) * 2);
    if ((u32)ld + add > md) return 0xC0000023u;
    memcpy((u8 *)pd + ld, src, add);
    ld = (u16)(ld + add);
    memcpy(dst, &ld, 2);
    if (ld + 2 <= md) { u16 z = 0; memcpy((u8 *)pd + ld, &z, 2); }
    return 0;
}
API(RtlAppendUnicodeStringToString) {
    u8 *dst = P(u8, 0); const u8 *src = P(u8, 1);
    if (!src) return 0;
    u16 ld = 0, md = 0, ls = 0; u64 pd = 0, ps = 0;
    memcpy(&ld, dst, 2); memcpy(&md, dst + 2, 2); memcpy(&pd, dst + 8, 8);
    memcpy(&ls, src, 2); memcpy(&ps, src + 8, 8);
    if ((u32)ld + ls > md) return 0xC0000023u;
    if (ls) memcpy((u8 *)pd + ld, (void *)ps, ls);
    ld = (u16)(ld + ls);
    memcpy(dst, &ld, 2);
    if (ld + 2 <= md) { u16 z = 0; memcpy((u8 *)pd + ld, &z, 2); }
    return 0;
}
static u64 rtl_case_ustr(u8 *dst, const u8 *src, bool alloc, bool to_up) {
    u16 ls = 0; u64 ps = 0;
    memcpy(&ls, src, 2); memcpy(&ps, src + 8, 8);
    u16 md = 0; u64 pd = 0;
    if (alloc) {
        md = (u16)(ls + 2);
        pd = (u64)need(malloc(md));
        memcpy(dst + 2, &md, 2); memcpy(dst + 8, &pd, 8);
    } else {
        memcpy(&md, dst + 2, 2); memcpy(&pd, dst + 8, 8);
        if (ls > md) return 0xC0000023u;
    }
    const u16 *in = (const u16 *)ps;
    u16 *out = (u16 *)pd;
    for (u32 i = 0; i < (u32)(ls / 2); i++) out[i] = (u16)(to_up ? up(in[i]) : low(in[i]));
    if (ls + 2 <= md) out[ls / 2] = 0;
    memcpy(dst, &ls, 2);
    return 0;
}
API(RtlUpcaseUnicodeString) { return rtl_case_ustr(P(u8, 0), P(u8, 1), !!U(2), true); }
API(RtlDowncaseUnicodeString) { return rtl_case_ustr(P(u8, 0), P(u8, 1), !!U(2), false); }
API(RtlUnicodeStringToAnsiString) {
    u8 *dst = P(u8, 0); const u8 *src = P(u8, 1); bool alloc = !!U(2);
    u16 ls = 0; u64 ps = 0;
    memcpy(&ls, src, 2); memcpy(&ps, src + 8, 8);
    u32 bytes = ps_utf16_to_8((const u16 *)ps, ls / 2, NULL, 0);
    u16 md = 0; u64 pd = 0;
    if (alloc) {
        md = (u16)(bytes + 1);
        pd = (u64)need(malloc(md));
        memcpy(dst + 2, &md, 2); memcpy(dst + 8, &pd, 8);
    } else {
        memcpy(&md, dst + 2, 2); memcpy(&pd, dst + 8, 8);
        if (bytes + 1 > md) return 0xC0000023u;
    }
    ps_utf16_to_8((const u16 *)ps, ls / 2, (char *)pd, bytes);
    ((char *)pd)[bytes] = 0;
    u16 l16 = (u16)bytes;
    memcpy(dst, &l16, 2);
    return 0;
}
API(RtlSetCurrentDirectory_U) {
    const u8 *u = P(u8, 0);
    u16 ls = 0; u64 ps = 0;
    memcpy(&ls, u, 2); memcpy(&ps, u + 8, 8);
    char *s = str_n(c, true, ps, ls / 2);
    char *h = host_path(c, s);
    return (h && !chdir(h)) ? 0 : status_of(err_of(errno));
}
API(RtlCreateSecurityDescriptor) { return api_InitializeSecurityDescriptor(c) ? 0 : 0xC0000058u; }
API(RtlCreateAcl) {
    u8 *acl = P(u8, 0); u32 sz = U(1), rev = U(2);
    if (!acl || sz < 8 || sz > UINT16_MAX || (rev != 2 && rev != 4)) return 0xC000000Du;
    memset(acl, 0, 8);
    acl[0] = (u8)rev;
    u16 sz16 = (u16)sz;
    memcpy(acl + 2, &sz16, 2);
    return 0;
}
/* Walk only ACEs wholly contained in the caller's ACL. The first free
 * byte may be at the end, but never beyond the declared length. */
static u8 *acl_entry(u8 *acl, u32 index) {
    if (!acl || (acl[0] != 2 && acl[0] != 4)) return NULL;
    u32 n = acl_len(acl), pos = 8;
    if (n < pos) return NULL;
    for (u32 i = 0; i < index; i++) {
        if (n - pos < 4) return NULL;
        u32 size = acl_len(acl + pos);
        if (size < 4 || (size & 3) || size > n - pos) return NULL;
        pos += size;
    }
    return acl + pos;
}
API(RtlFirstFreeAce) {
    u8 *acl = P(u8, 0);
    if (!acl || !A(1)) return 0;
    u8 *end = acl_entry(acl, ((u16 *)acl)[2]);
    *P(u8 *, 1) = end == acl + acl_len(acl) ? NULL : end;
    return end != NULL;
}
API(RtlGetAce) {
    u8 *acl = P(u8, 0);
    if (!acl || !A(2) || U(1) >= ((u16 *)acl)[2]) return 0xc000000du;
    u8 *ace = acl_entry(acl, U(1));
    if (!ace || !acl_entry(acl, U(1) + 1)) return 0xc0000077u;
    *P(u8 *, 2) = ace;
    return 0;
}
static u64 rtl_add_ace(Cpu *c, u8 type, bool ex) {
    u8 *acl = P(u8, 0), *sid = P(u8, 3 + ex);
    u32 rev = U(1), mask = U(2 + ex), flags = ex ? U(2) : 0;
    if (!acl || (rev != 2 && rev != 4) || (flags & ~31u)) return 0xc000000du;
    if (!sid_ok(sid)) return 0xc0000078u;
    u16 *count = (u16 *)acl + 2;
    u8 *ace = acl_entry(acl, *count);
    if (!ace) return 0xc0000077u;
    u16 size = (u16)(8 + sid_len(sid));
    if (size > acl + acl_len(acl) - ace) return 0xc0000099u;
    memmove(ace + 8, sid, size - 8);
    ace[0] = type; ace[1] = (u8)flags;
    memcpy(ace + 2, &size, 2); memcpy(ace + 4, &mask, 4);
    if (rev > acl[0]) acl[0] = (u8)rev;
    (*count)++;
    return 0;
}
API(RtlAddAccessAllowedAce) { return rtl_add_ace(c, 0, false); }
API(RtlAddAccessAllowedAceEx) { return rtl_add_ace(c, 0, true); }
API(RtlAddAccessDeniedAceEx) { return rtl_add_ace(c, 1, true); }
API(RtlGetControlSecurityDescriptor) { return api_GetSecurityDescriptorControl(c) ? 0 : 0xC0000079u; }
API(RtlGetOwnerSecurityDescriptor) { return api_GetSecurityDescriptorOwner(c) ? 0 : 0xC0000079u; }
API(RtlGetGroupSecurityDescriptor) { return api_GetSecurityDescriptorGroup(c) ? 0 : 0xC0000079u; }
API(RtlGetDaclSecurityDescriptor) { return api_GetSecurityDescriptorDacl(c) ? 0 : 0xC0000079u; }
API(RtlSetOwnerSecurityDescriptor) { return api_SetSecurityDescriptorOwner(c) ? 0 : 0xC0000079u; }
API(RtlSetGroupSecurityDescriptor) { return api_SetSecurityDescriptorGroup(c) ? 0 : 0xC0000079u; }
API(RtlSetDaclSecurityDescriptor) { return api_SetSecurityDescriptorDacl(c) ? 0 : 0xC0000079u; }

/* ---- Wide CRT _wspawn* / _wexec* ---- */
static char **wstrv_to_utf8(Cpu *c, const u16 *const *wv) {
    if (!wv) return NULL;
    int n = 0;
    while (wv[n]) n++;
    char **v = need(calloc((size_t)n + 1, sizeof *v));
    for (int i = 0; i < n; i++) v[i] = strdup(str_in(c, true, (u64)wv[i]));
    return v;
}
static void free_strv(char **v) {
    if (!v) return;
    for (int i = 0; v[i]; i++) free(v[i]);
    free(v);
}
static u64 crt_wspawn(Cpu *c, int mode, bool search_path, bool has_env) {
    char *cmd = str_in(c, true, A(1));
    char **av = wstrv_to_utf8(c, P(const u16 *, 2));
    char **ev = has_env ? wstrv_to_utf8(c, P(const u16 *, 3)) : NULL;
    i64 r = crt_spawn(c, mode, cmd, av, ev, search_path);
    free_strv(av); free_strv(ev);
    return (u64)r;
}
API(_wspawnv) { return crt_wspawn(c, I(0), false, false); }
API(_wspawnve) { return crt_wspawn(c, I(0), false, true); }
API(_wspawnvp) { return crt_wspawn(c, I(0), true, false); }
API(_wspawnvpe) { return crt_wspawn(c, I(0), true, true); }
API(_wexecv) { char *cmd = str_in(c, true, A(0)); char **av = wstrv_to_utf8(c, P(const u16 *, 1)); i64 r = crt_spawn(c, 2, cmd, av, NULL, false); free_strv(av); return (u64)r; }
API(_wexecvp) { char *cmd = str_in(c, true, A(0)); char **av = wstrv_to_utf8(c, P(const u16 *, 1)); i64 r = crt_spawn(c, 2, cmd, av, NULL, true); free_strv(av); return (u64)r; }
API(_wexecve) { char *cmd = str_in(c, true, A(0)); char **av = wstrv_to_utf8(c, P(const u16 *, 1)); char **ev = wstrv_to_utf8(c, P(const u16 *, 2)); i64 r = crt_spawn(c, 2, cmd, av, ev, false); free_strv(av); free_strv(ev); return (u64)r; }
API(_wexecvpe) { char *cmd = str_in(c, true, A(0)); char **av = wstrv_to_utf8(c, P(const u16 *, 1)); char **ev = wstrv_to_utf8(c, P(const u16 *, 2)); i64 r = crt_spawn(c, 2, cmd, av, ev, true); free_strv(av); free_strv(ev); return (u64)r; }
