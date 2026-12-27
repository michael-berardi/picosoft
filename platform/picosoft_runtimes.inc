/* Additional Win32, NTDLL, and CRT functions required by modern runtimes (Python, Node.js, Go). */

API(_set_fmode) {
    u32 m = U(0);
    if (m != 0x4000 && m != 0x8000) { *c_errno(c) = 22; return 22; }
    g_fmode = m;
    return 0;
}
API(_get_fmode) {
    if (!A(0)) { *c_errno(c) = 22; return 22; }
    PUT(u32, 0, g_fmode ? g_fmode : 0x4000);
    return 0;
}
API(__fpe_flt_rounds) {
    static const int map[4] = {1, 3, 2, 0}; /* MXCSR RC: 0=nearest(1), 1=-inf(3), 2=+inf(2), 3=zero(0) */
    return (u64)map[(c->mxcsr >> 13) & 3];
}
API(__timezone) {
    static i32 tz_sec;
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
#if defined(__APPLE__) || defined(__linux__)
    tz_sec = (i32)(-lt.tm_gmtoff + (lt.tm_isdst > 0 ? 3600 : 0));
#endif
    return (u64)&tz_sec;
}
API(__daylight) {
    static i32 dl;
    time_t jan = 1704067200, jul = 1719792000;
    struct tm t1, t2;
    localtime_r(&jan, &t1);
    localtime_r(&jul, &t2);
    dl = (t1.tm_isdst > 0 || t2.tm_isdst > 0) ? 1 : 0;
    return (u64)&dl;
}
API(_umask) {
    u32 p = U(0), pm = 0;
    if (p & 0x0100) pm |= 0444; /* _S_IREAD */
    if (p & 0x0080) pm |= 0222; /* _S_IWRITE */
    mode_t old = umask((mode_t)pm);
    u32 res = 0;
    if (old & 0400) res |= 0x0100;
    if (old & 0200) res |= 0x0080;
    return res;
}
ALIAS(LsaNtStatusToWinError, RtlNtStatusToDosError)
API(GetLargePageMinimum) { return 0; }
API(GetNumaHighestNodeNumber) { if (!A(0)) return fail(c, E_PARAM); PUT(u32, 0, 0); return 1; }
API(GetNumaNodeProcessorMask) {
    if (!A(1)) return fail(c, E_PARAM);
    if (U(0) != 0) return fail(c, E_PARAM);
    int n = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) n = 1;
    if (n > 64) n = 64;
    u64 mask = n == 64 ? ~0ull : ((1ull << n) - 1);
    PUT(u64, 1, mask);
    return 1;
}
API(GetNumaProcessorNode) {
    if (!A(1)) return fail(c, E_PARAM);
    PUT(u8, 1, 0);
    return 1;
}
AW(NeedCurrentDirectoryForExePath) {
    char *s = str_in(c, W, A(0));
    if (!s) return 0;
    if (strchr(s, '\\') || strchr(s, '/')) return 1;
    return env_get("NoDefaultCurrentDirectoryInExePath") ? 0 : 1;
}
AW(GetLogicalDriveStrings) {
    static const char drives[] = "C:\\\0Z:\\\0";
    u32 need_len = 8; /* "C:\\\0Z:\\\0" excluding final extra NUL? Windows returns count excluding terminating NUL: 4+4=8 */
    u32 cap = U(0);
    if (!A(1) || cap < need_len + 1) return need_len + 1;
    if (W) {
        u16 *out = P(u16, 1);
        for (u32 i = 0; i <= need_len; i++) out[i] = (u8)drives[i];
    } else {
        memcpy(P(char, 1), drives, need_len + 1);
    }
    return need_len;
}
AW(GetVolumePathName) {
    char *p = str_in(c, W, A(0));
    if (!p || !A(1) || !U(2)) return fail(c, E_PARAM);
    char root[4] = "C:\\";
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') {
        root[0] = (char)toupper((u8)p[0]);
    } else {
        char *h = host_path(c, p);
        if (h) {
            char *w = win_path(c, h);
            if (w && w[0] && w[1] == ':') root[0] = (char)toupper((u8)w[0]);
        }
    }
    if (U(2) < 4) return fail(c, E_BUF);
    str_out(W, A(1), U(2), root);
    return 1;
}

static bool is_sep16(u16 ch) { return ch == '\\' || ch == '/'; }
static bool is_alpha16(u16 ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'); }

API(PathCchSkipRoot) {
    const u16 *p = P(const u16, 0);
    if (!p || !A(1)) return 0x80070057u; /* E_INVALIDARG */
    const u16 *q = p;
    /* \\?\UNC\server\share\ or \\?\X:\ */
    if (q[0] == '\\' && q[1] == '\\' && (q[2] == '?' || q[2] == '.') && q[3] == '\\') {
        q += 4;
        if ((q[0]=='U'||q[0]=='u') && (q[1]=='N'||q[1]=='n') && (q[2]=='C'||q[2]=='c') && q[3]=='\\') {
            q += 4;
            while (*q && *q != '\\') q++;
            if (*q == '\\') { q++; while (*q && *q != '\\') q++; }
            if (*q == '\\') q++;
            PUT(u64, 1, (u64)q);
            return 0;
        }
        if (is_alpha16(q[0]) && q[1] == ':') {
            q += 2;
            if (*q == '\\') q++;
            PUT(u64, 1, (u64)q);
            return 0;
        }
        while (*q && *q != '\\') q++;
        if (*q == '\\') q++;
        PUT(u64, 1, (u64)q);
        return 0;
    }
    /* UNC: \\server\share\ */
    if (is_sep16(q[0]) && is_sep16(q[1])) {
        q += 2;
        while (*q && !is_sep16(*q)) q++;
        if (*q) { q++; while (*q && !is_sep16(*q)) q++; }
        if (*q) q++;
        PUT(u64, 1, (u64)q);
        return 0;
    }
    /* Drive: X:\ or X: */
    if (is_alpha16(q[0]) && q[1] == ':') {
        q += 2;
        if (is_sep16(*q)) q++;
        PUT(u64, 1, (u64)q);
        return 0;
    }
    /* Rooted: \ */
    if (is_sep16(q[0])) {
        q++;
        PUT(u64, 1, (u64)q);
        return 0;
    }
    PUT(u64, 1, 0);
    return 0x80070057u; /* E_INVALIDARG: no root */
}

API(PathCchCombineEx) {
    u16 *out = P(u16, 0);
    size_t cap = (size_t)A(1);
    const u16 *p1 = P(const u16, 2);
    const u16 *p2 = P(const u16, 3);
    if (!out || !cap) return 0x80070057u;
    char *s1 = p1 ? str_in(c, true, A(2)) : NULL;
    char *s2 = p2 ? str_in(c, true, A(3)) : NULL;
    out[0] = 0;
    if (!s1 && !s2) return 0x80070057u;
    char *comb;
    bool s2_abs = s2 && (((isalpha((u8)s2[0]) && s2[1] == ':') || ((s2[0] == '\\' || s2[0] == '/') && (s2[1] == '\\' || s2[1] == '/'))));
    if (!s1 || !*s1 || s2_abs) {
        comb = s2 ? s2 : "";
    } else if (!s2 || !*s2) {
        comb = s1;
    } else if (s2[0] == '\\' || s2[0] == '/') {
        /* Root-relative on same drive as s1 */
        if (isalpha((u8)s1[0]) && s1[1] == ':') {
            comb = tmp(c, 3 + strlen(s2) + 1);
            comb[0] = s1[0]; comb[1] = ':'; strcpy(comb + 2, s2);
        } else {
            comb = s2;
        }
    } else {
        size_t n1 = strlen(s1), n2 = strlen(s2);
        bool has_sep = n1 > 0 && (s1[n1 - 1] == '\\' || s1[n1 - 1] == '/');
        comb = tmp(c, n1 + n2 + 2);
        memcpy(comb, s1, n1);
        if (!has_sep) comb[n1++] = '\\';
        memcpy(comb + n1, s2, n2 + 1);
    }
    /* Normalize slashes and . / .. components */
    size_t len = strlen(comb);
    char *norm = tmp(c, len + 8);
    size_t pref = 0;
    if (len >= 4 && comb[0]=='\\' && comb[1]=='\\' && (comb[2]=='?' || comb[2]=='.') && comb[3]=='\\') {
        if (len >= 6 && isalpha((u8)comb[4]) && comb[5] == ':') {
            pref = (len >= 7 && (comb[6]=='\\'||comb[6]=='/')) ? 7 : 6;
        } else pref = 4;
    } else if (len >= 2 && isalpha((u8)comb[0]) && comb[1] == ':') {
        pref = (len >= 3 && (comb[2]=='\\'||comb[2]=='/')) ? 3 : 2;
    } else if (len >= 1 && (comb[0]=='\\'||comb[0]=='/')) {
        pref = (len >= 2 && (comb[1]=='\\'||comb[1]=='/')) ? 2 : 1;
    }
    memcpy(norm, comb, pref);
    for (size_t i = 0; i < pref; i++) if (norm[i] == '/') norm[i] = '\\';
    /* Tokenize remainder */
    const char *segs[512]; size_t seglens[512]; int nseg = 0;
    const char *cur = comb + pref;
    while (*cur) {
        while (*cur == '\\' || *cur == '/') cur++;
        if (!*cur) break;
        const char *st = cur;
        while (*cur && *cur != '\\' && *cur != '/') cur++;
        size_t sl = (size_t)(cur - st);
        if (sl == 1 && st[0] == '.') continue;
        if (sl == 2 && st[0] == '.' && st[1] == '.') {
            if (nseg > 0 && !(seglens[nseg-1] == 2 && segs[nseg-1][0] == '.' && segs[nseg-1][1] == '.')) { nseg--; continue; }
            if (pref > 0 && norm[pref - 1] == '\\') continue;
        }
        if (nseg < 512) { segs[nseg] = st; seglens[nseg] = sl; nseg++; }
    }
    size_t pos = pref;
    for (int i = 0; i < nseg; i++) {
        if (i > 0) norm[pos++] = '\\';
        memcpy(norm + pos, segs[i], seglens[i]);
        pos += seglens[i];
    }
    norm[pos] = 0;
    u32 need_u = str_units(true, norm);
    if (need_u > cap) return 0x8007007Au; /* HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) */
    str_out(true, A(0), (u32)cap, norm);
    return 0;
}

API(__sys_nerr) {
    static i32 n = 43;
    return (u64)&n;
}
API(__sys_errlist) {
    static const char *list[44];
    static bool init;
    if (!init) {
        for (int i = 0; i < 43; i++) list[i] = err_text(i);
        list[43] = NULL;
        init = true;
    }
    return (u64)list;
}

static pthread_mutex_t g_slist_lock = PTHREAD_MUTEX_INITIALIZER;
API(InterlockedPushEntrySList) {
    u64 *h = P(u64, 0), *e = P(u64, 1);
    pthread_mutex_lock(&g_slist_lock);
    u64 prev = h[0];
    e[0] = prev;
    h[0] = (u64)e;
    h[1]++;
    pthread_mutex_unlock(&g_slist_lock);
    return prev;
}
API(InterlockedPopEntrySList) {
    u64 *h = P(u64, 0);
    pthread_mutex_lock(&g_slist_lock);
    u64 top = h[0];
    if (top) { h[0] = *(u64 *)top; if (h[1]) h[1]--; }
    pthread_mutex_unlock(&g_slist_lock);
    return top;
}
API(InterlockedFlushSList) {
    u64 *h = P(u64, 0);
    pthread_mutex_lock(&g_slist_lock);
    u64 top = h[0];
    h[0] = 0; h[1] = 0;
    pthread_mutex_unlock(&g_slist_lock);
    return top;
}
API(QueryDepthSList) {
    u64 *h = P(u64, 0);
    pthread_mutex_lock(&g_slist_lock);
    u16 d = (u16)h[1];
    pthread_mutex_unlock(&g_slist_lock);
    return d;
}

AW(WSAStringToAddress) {
    char *s = str_in(c, W, A(0));
    int af = I(1);
    u64 dst = A(3);
    i32 *lenp = P(i32, 4);
    if (!s || !dst || !lenp) { set_err(c, 10014); return 0xffffffffu; }
    struct sockaddr_storage ss;
    memset(&ss, 0, sizeof ss);
    if (af == 2) {
        char host[64]; u16 port = 0;
        const char *col = strchr(s, ':');
        size_t hl = col ? (size_t)(col - s) : strlen(s);
        if (hl >= sizeof host) { set_err(c, 10022); return 0xffffffffu; }
        memcpy(host, s, hl); host[hl] = 0;
        if (col) { char *e = NULL; unsigned long pv = strtoul(col + 1, &e, 10); if (!e || *e || pv > 65535) { set_err(c, 10022); return 0xffffffffu; } port = (u16)pv; }
        struct sockaddr_in *sin = (struct sockaddr_in *)&ss;
        sin->sin_family = AF_INET;
        sin->sin_port = htons(port);
        if (inet_pton(AF_INET, host, &sin->sin_addr) != 1) { set_err(c, 10022); return 0xffffffffu; }
        if (*lenp < 16) { *lenp = 16; set_err(c, 10014); return 0xffffffffu; }
        sa_out(&ss, 16, dst, lenp);
        return 0;
    } else if (af == 23) {
        char host[128]; u16 port = 0; u32 scope = 0;
        const char *p = s, *end = s + strlen(s);
        if (*p == '[') {
            p++;
            const char *rb = strchr(p, ']');
            if (!rb) { set_err(c, 10022); return 0xffffffffu; }
            end = rb;
            if (rb[1] == ':') { char *e = NULL; unsigned long pv = strtoul(rb + 2, &e, 10); if (!e || *e || pv > 65535) { set_err(c, 10022); return 0xffffffffu; } port = (u16)pv; }
            else if (rb[1] != 0) { set_err(c, 10022); return 0xffffffffu; }
        }
        const char *pct = memchr(p, '%', (size_t)(end - p));
        size_t hl = pct ? (size_t)(pct - p) : (size_t)(end - p);
        if (hl >= sizeof host) { set_err(c, 10022); return 0xffffffffu; }
        memcpy(host, p, hl); host[hl] = 0;
        if (pct) {
            char sb[32]; size_t sl = (size_t)(end - (pct + 1));
            if (sl < sizeof sb) { memcpy(sb, pct + 1, sl); sb[sl] = 0; scope = (u32)strtoul(sb, NULL, 10); }
        }
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&ss;
        sin6->sin6_family = AF_INET6;
        sin6->sin6_port = htons(port);
        sin6->sin6_scope_id = scope;
        if (inet_pton(AF_INET6, host, &sin6->sin6_addr) != 1) { set_err(c, 10022); return 0xffffffffu; }
        if (*lenp < 28) { *lenp = 28; set_err(c, 10014); return 0xffffffffu; }
        sa_out(&ss, 28, dst, lenp);
        return 0;
    }
    set_err(c, 10022);
    return 0xffffffffu;
}
AW(WSAAddressToString) {
    struct sockaddr_storage ss;
    socklen_t l = sa_in(A(0), I(1), &ss);
    u64 out = A(3);
    u32 *lenp = P(u32, 4);
    if (!l || !lenp) { set_err(c, 10014); return 0xffffffffu; }
    char buf[128] = "";
    if (ss.ss_family == AF_INET) {
        struct sockaddr_in *sin = (struct sockaddr_in *)&ss;
        char ip[INET_ADDRSTRLEN];
        if (!inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof ip)) { set_err(c, 10022); return 0xffffffffu; }
        if (sin->sin_port) snprintf(buf, sizeof buf, "%s:%u", ip, (unsigned)ntohs(sin->sin_port));
        else snprintf(buf, sizeof buf, "%s", ip);
    } else if (ss.ss_family == AF_INET6) {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&ss;
        char ip[INET6_ADDRSTRLEN];
        if (!inet_ntop(AF_INET6, &sin6->sin6_addr, ip, sizeof ip)) { set_err(c, 10022); return 0xffffffffu; }
        if (sin6->sin6_port) snprintf(buf, sizeof buf, "[%s]:%u", ip, (unsigned)ntohs(sin6->sin6_port));
        else snprintf(buf, sizeof buf, "%s", ip);
    } else { set_err(c, 10047); return 0xffffffffu; }
    u32 need_u = str_units(W, buf);
    if (!out || *lenp < need_u) { *lenp = need_u; set_err(c, 10014); return 0xffffffffu; }
    str_out(W, out, *lenp, buf);
    *lenp = need_u;
    return 0;
}

API(CertAddStoreToCollection) {
    WinCertStore *col = P(WinCertStore, 0);
    WinCertStore *sib = P(WinCertStore, 1);
    if (!col || !sib) return fail(c, E_PARAM);
    pthread_mutex_lock(&sib->mu);
    for (size_t i = 0; i < sib->n; i++) {
        WinCertContext *added = cert_store_add_der(col, sib->certs[i]->encoded, sib->certs[i]->len, 2);
        if (added) cert_ctx_free(added);
    }
    pthread_mutex_unlock(&sib->mu);
    return 1;
}
API(CertGetEnhancedKeyUsage) {
    WinCertContext *ctx = P(WinCertContext, 0);
    u32 *len = P(u32, 3);
    if (!ctx || !len) return fail(c, E_PARAM);
    *len = 0;
    return fail(c, 0x80092004u); /* CRYPT_E_NOT_FOUND => no EKU restriction, valid for all uses */
}
API(CertEnumCRLsInStore) {
    if (!A(0)) return fail(c, E_HANDLE);
    set_err(c, 0x80092004u); /* CRYPT_E_NOT_FOUND */
    return 0;
}
API(CertFreeCRLContext) { (void)c; return 1; }

/* ---- NTDLL functions used by libuv / Node.js ---- */

API(GetHostNameW) {
    u16 *out = P(u16, 0);
    int cap = I(1);
    if (!out || cap <= 0) { set_err(c, 10014); return 0xffffffffu; }
    char buf[256] = "localhost";
    if (gethostname(buf, sizeof buf) != 0) { set_err(c, wsa_of(errno)); return 0xffffffffu; }
    buf[sizeof buf - 1] = 0;
    u32 need_u = str_units(true, buf);
    if ((int)need_u > cap) { set_err(c, 10014); return 0xffffffffu; }
    str_out(true, A(0), (u32)cap, buf);
    return 0;
}

API(NtDeviceIoControlFile) {
    u64 *iosb = P(u64, 4);
    u32 code = U(5);
    (void)code;
    return nt_done(iosb, 0xC0000010u, 0); /* STATUS_INVALID_DEVICE_REQUEST */
}

API(NtQueryVolumeInformationFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1);
    u8 *buf = P(u8, 2);
    u32 len = U(3);
    u32 cls = U(4);
    if (!o) return 0xC0000008u; /* STATUS_INVALID_HANDLE */
    if (!buf) return 0xC000000Du;
    struct stat st;
    if (fstat(o->fd, &st)) return status_of(err_of(errno));
    if (cls == 4) { /* FileFsDeviceInformation */
        if (len < 8) return nt_done(io, 0xC0000004u, 0);
        u32 dev = S_ISFIFO(st.st_mode) ? 0x11u : S_ISCHR(st.st_mode) ? 0x15u : 0x07u; /* NAMED_PIPE / CONSOLE / DISK */
        u32 ch = 0x20u; /* FILE_DEVICE_IS_MOUNTED */
        memcpy(buf, &dev, 4);
        memcpy(buf + 4, &ch, 4);
        return nt_done(io, 0, 8);
    }
    if (cls == 1) { /* FileFsVolumeInformation */
        if (len < 18) return nt_done(io, 0xC0000004u, 0);
        memset(buf, 0, len < 24 ? len : 24);
        u32 ser = (u32)st.st_dev ^ 0x50534F46u;
        u32 nlen = 2; /* L"C" */
        memcpy(buf + 8, &ser, 4);
        memcpy(buf + 12, &nlen, 4);
        if (len >= 20) { u16 ch = 'C'; memcpy(buf + 18, &ch, 2); }
        return nt_done(io, 0, len >= 20 ? 20 : 18);
    }
    if (cls == 3 || cls == 7) { /* FileFsSizeInformation / FileFsFullSizeInformation */
        u32 need_sz = cls == 3 ? 24 : 32;
        if (len < need_sz) return nt_done(io, 0xC0000004u, 0);
        struct statvfs sv;
        if (fstatvfs(o->fd, &sv)) return status_of(err_of(errno));
        u64 bsz = sv.f_frsize ? sv.f_frsize : 4096;
        u64 tot = sv.f_blocks, avail = sv.f_bavail, free_u = sv.f_bfree;
        u32 spu = (u32)(bsz / 512 ? bsz / 512 : 1), bps = 512;
        if (cls == 3) {
            memcpy(buf, &tot, 8); memcpy(buf + 8, &avail, 8);
            memcpy(buf + 16, &spu, 4); memcpy(buf + 20, &bps, 4);
        } else {
            memcpy(buf, &tot, 8); memcpy(buf + 8, &avail, 8); memcpy(buf + 16, &free_u, 8);
            memcpy(buf + 24, &spu, 4); memcpy(buf + 28, &bps, 4);
        }
        return nt_done(io, 0, need_sz);
    }
    if (cls == 5) { /* FileFsAttributeInformation */
        if (len < 12) return nt_done(io, 0xC0000004u, 0);
        static const u16 ntfs[4] = {'N', 'T', 'F', 'S'};
        u32 attr = 0x00000006u; /* FILE_CASE_PRESERVED_NAMES | FILE_UNICODE_ON_DISK */
        u32 maxc = 255, nlen = 8;
        memcpy(buf, &attr, 4); memcpy(buf + 4, &maxc, 4); memcpy(buf + 8, &nlen, 4);
        u32 copy = len > 12 ? (len - 12 < 8 ? len - 12 : 8) : 0;
        if (copy) memcpy(buf + 12, ntfs, copy);
        return nt_done(io, copy < 8 ? 0x80000005u : 0, 12 + copy);
    }
    return nt_done(io, 0xC0000003u, 0);
}

/* Per-handle directory scan state for NtQueryDirectoryFile. */
typedef struct NtDirScan {
    Obj *owner;
    DIR *dir;
    char *pat;
    struct NtDirScan *next;
} NtDirScan;
static NtDirScan *g_ntdirs;
static pthread_mutex_t g_ntdirs_mu = PTHREAD_MUTEX_INITIALIZER;
static void ntdir_drop(Obj *o) {
    pthread_mutex_lock(&g_ntdirs_mu);
    for (NtDirScan **p = &g_ntdirs; *p;) {
        if ((*p)->owner == o) { NtDirScan *d = *p; *p = d->next; if (d->dir) closedir(d->dir); free(d->pat); free(d); }
        else p = &(*p)->next;
    }
    pthread_mutex_unlock(&g_ntdirs_mu);
}

static bool nt_wildcard_match(const char *pat, const char *s) {
    if (!pat || !*pat || !strcmp(pat, "*") || !strcmp(pat, "*.*")) return true;
    const char *p = pat, *t = s, *sp = NULL, *st = NULL;
    while (*t) {
        if (*p == '*') { sp = p++; st = t; }
        else if (*p == '?' || tolower((u8)*p) == tolower((u8)*t)) { p++; t++; }
        else if (sp) { p = sp + 1; t = ++st; }
        else return false;
    }
    while (*p == '*') p++;
    return !*p;
}

API(NtQueryDirectoryFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 4);
    u8 *buf = P(u8, 5);
    u32 len = U(6);
    u32 cls = U(7);
    bool single = (U(8) & 0xff) != 0;
    u64 uname = A(9);
    bool restart = (U(10) & 0xff) != 0;
    if (!o) return 0xC0000008u;
    if (!buf || len < 16) return nt_done(io, 0xC000000Du, 0);
    /* Header size before WCHAR FileName[] for each supported FILE_INFORMATION_CLASS */
    u32 hdr = 0;
    if (cls == 1) hdr = 64;       /* FileDirectoryInformation */
    else if (cls == 2) hdr = 68;  /* FileFullDirectoryInformation */
    else if (cls == 3) hdr = 94;  /* FileBothDirectoryInformation */
    else if (cls == 12) hdr = 12; /* FileNamesInformation */
    else if (cls == 37) hdr = 104;/* FileIdBothDirectoryInformation */
    else if (cls == 38) hdr = 80; /* FileIdFullDirectoryInformation */
    else return nt_done(io, 0xC0000003u, 0);

    char *pat = NULL;
    if (uname) {
        u16 ulen = *(u16 *)uname;
        u64 ubuf = *(u64 *)(uname + 8);
        if (ulen && ubuf) pat = str_n(c, true, ubuf, ulen / 2);
    }

    pthread_mutex_lock(&g_ntdirs_mu);
    NtDirScan *sc = NULL;
    for (NtDirScan *p = g_ntdirs; p; p = p->next) if (p->owner == o) { sc = p; break; }
    if (!sc) {
        sc = need(calloc(1, sizeof *sc));
        sc->owner = o;
        sc->next = g_ntdirs;
        g_ntdirs = sc;
    }
    if (restart || !sc->dir) {
        if (sc->dir) { closedir(sc->dir); sc->dir = NULL; }
        int dfd = openat(o->fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd < 0) { pthread_mutex_unlock(&g_ntdirs_mu); return status_of(err_of(errno)); }
        sc->dir = fdopendir(dfd);
        if (!sc->dir) { close(dfd); pthread_mutex_unlock(&g_ntdirs_mu); return status_of(err_of(errno)); }
        free(sc->pat);
        sc->pat = pat ? strdup(pat) : NULL;
    } else if (pat && !sc->pat) {
        sc->pat = strdup(pat);
    }
    u32 pos = 0, last_off = 0;
    bool any = false;
    for (;;) {
        long save_pos = telldir(sc->dir);
        struct dirent *de = readdir(sc->dir);
        if (!de) break;
        if (!nt_wildcard_match(sc->pat, de->d_name)) continue;
        u16 wname[512];
        u32 wn = ps_utf8_to_16(de->d_name, -1, wname, 512);
        if (wn > 0) wn--; /* exclude NUL */
        u32 nbytes = wn * 2;
        u32 ent_sz = hdr + nbytes;
        u32 aligned = (ent_sz + 7u) & ~7u;
        if (pos + ent_sz > len) {
            if (!any) {
                seekdir(sc->dir, save_pos);
                pthread_mutex_unlock(&g_ntdirs_mu);
                return nt_done(io, 0x80000005u, 0); /* STATUS_BUFFER_OVERFLOW */
            }
            seekdir(sc->dir, save_pos);
            break;
        }
        struct stat st;
        memset(&st, 0, sizeof st);
        fstatat(o->fd, de->d_name, &st, AT_SYMLINK_NOFOLLOW);
        if (any) {
            u32 delta = pos - last_off;
            memcpy(buf + last_off, &delta, 4);
        }
        last_off = pos;
        u8 *e = buf + pos;
        memset(e, 0, ent_sz);
        if (cls == 12) {
            memcpy(e + 8, &nbytes, 4);
            memcpy(e + 12, wname, nbytes);
        } else {
            u64 ct = ft_of(BTIM(&st)), at = ft_of(ATIM(&st)), mt = ft_of(MTIM(&st)), ch = ft_of(CTIM(&st));
            u64 eof = (u64)st.st_size, alloc = (u64)st.st_blocks * 512;
            u32 attr = attrs_of(&st, de->d_name);
            memcpy(e + 8, &ct, 8);
            memcpy(e + 16, &at, 8);
            memcpy(e + 24, &mt, 8);
            memcpy(e + 32, &ch, 8);
            memcpy(e + 40, &eof, 8);
            memcpy(e + 48, &alloc, 8);
            memcpy(e + 56, &attr, 4);
            memcpy(e + 60, &nbytes, 4);
            if (cls == 37) { u64 ino = (u64)st.st_ino; memcpy(e + 96, &ino, 8); }
            else if (cls == 38) { u64 ino = (u64)st.st_ino; memcpy(e + 72, &ino, 8); }
            memcpy(e + hdr, wname, nbytes);
        }
        any = true;
        pos += aligned;
        if (single) break;
    }
    if (!any && sc->dir) { closedir(sc->dir); sc->dir = NULL; }
    pthread_mutex_unlock(&g_ntdirs_mu);
    if (!any) return nt_done(io, 0x80000006u, 0); /* STATUS_NO_MORE_FILES */
    return nt_done(io, 0, pos);
}

API(NtQuerySystemInformation) {
    u32 cls = U(0);
    u8 *buf = P(u8, 1);
    u32 len = U(2);
    u32 *ret = P(u32, 3);
    int ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN);
    if (ncpu < 1) ncpu = 1;
    if (cls == 0) { /* SystemBasicInformation (64 bytes on x64) */
        if (ret) *ret = 64;
        if (!buf || len < 64) return 0xC0000004u;
        memset(buf, 0, 64);
        u32 pg = 4096, gran = 65536, pages = 1048576;
        memcpy(buf + 8, &pg, 4);
        memcpy(buf + 12, &pages, 4);
        memcpy(buf + 32, &gran, 4);
        buf[56] = (u8)(ncpu > 64 ? 64 : ncpu);
        return 0;
    }
    if (cls == 3) { /* SystemTimeOfDayInformation (48 bytes) */
        if (ret) *ret = 48;
        if (!buf || len < 48) return 0xC0000004u;
        memset(buf, 0, 48);
        u64 now = now_ft();
        u64 boot = now - now_ns() / 100;
        memcpy(buf, &boot, 8);
        memcpy(buf + 8, &now, 8);
        return 0;
    }
    if (cls == 8) { /* SystemProcessorPerformanceInformation (48 bytes per CPU) */
        u32 need_sz = (u32)ncpu * 48u;
        if (ret) *ret = need_sz;
        if (!buf || len < need_sz) return 0xC0000004u;
        memset(buf, 0, need_sz);
        u64 up = now_ns() / 100;
        for (int i = 0; i < ncpu; i++) {
            u8 *p = buf + (size_t)i * 48;
            memcpy(p, &up, 8); /* IdleTime */
        }
        return 0;
    }
    if (ret) *ret = 0;
    return 0xC0000003u; /* STATUS_INVALID_INFO_CLASS */
}

API(NtQueryInformationProcess) {
    u64 ph = A(0);
    u32 cls = U(1);
    u8 *buf = P(u8, 2);
    u32 len = U(3);
    u32 *ret = P(u32, 4);
    if (ph != ~0ull && ph != (u64)-1) {
        HOBJ po = h_get(c, ph, T_PROC);
        if (!po) return 0xC0000008u;
    }
    if (cls == 0) { /* ProcessBasicInformation (48 bytes on x64) */
        if (ret) *ret = 48;
        if (!buf || len < 48) return 0xC0000004u;
        memset(buf, 0, 48);
        u64 peb = 0;
        memcpy(&peb, c->teb + 0x60, 8);
        u64 aff = 1, pid = (u64)getpid(), ppid = (u64)getppid();
        memcpy(buf + 8, &peb, 8);
        memcpy(buf + 16, &aff, 8);
        memcpy(buf + 32, &pid, 8);
        memcpy(buf + 40, &ppid, 8);
        return 0;
    }
    if (cls == 7 || cls == 26) { /* ProcessDebugPort / ProcessWow64Information */
        if (ret) *ret = 8;
        if (!buf || len < 8) return 0xC0000004u;
        memset(buf, 0, 8);
        return 0;
    }
    if (cls == 31) { /* ProcessDebugFlags */
        if (ret) *ret = 4;
        if (!buf || len < 4) return 0xC0000004u;
        u32 v = 1;
        memcpy(buf, &v, 4);
        return 0;
    }
    if (cls == 36) { /* ProcessCookie */
        if (ret) *ret = 4;
        if (!buf || len < 4) return 0xC0000004u;
        u32 v = (u32)getpid() ^ 0xA5A55A5Au;
        memcpy(buf, &v, 4);
        return 0;
    }
    if (cls == 27 || cls == 43) { /* ProcessImageFileName / ProcessImageFileNameWin32 */
        char *w = win_path(c, ps_opt.exe);
        u32 nunits = str_units(true, w);
        u32 nbytes = (nunits - 1) * 2;
        u32 need_sz = 16 + nunits * 2;
        if (ret) *ret = need_sz;
        if (!buf || len < need_sz) return 0xC0000004u;
        u16 ulen = (u16)nbytes, umax = (u16)(nunits * 2);
        u64 ptr = (u64)(buf + 16);
        memcpy(buf, &ulen, 2); memcpy(buf + 2, &umax, 2); memset(buf + 4, 0, 4); memcpy(buf + 8, &ptr, 8);
        str_out(true, ptr, nunits, w);
        return 0;
    }
    if (ret) *ret = 0;
    return 0xC0000003u;
}

/* ---- Threadpool, Wait Registration, Memory Mapping & Runtime Helpers ---- */

API(QueueUserWorkItem) {
    u64 fn = A(0), ctx = A(1);
    if (!fn) return fail(c, E_PARAM);
    u64 h = thread_start(c, 0, fn, ctx, 0, NULL);
    if (!h) return 0;
    h_close(h);
    return 1;
}

typedef struct RegWait {
    Obj *target;
    Obj *cancel_ev;
    Obj *done_ev;
    Cpu *cpu;
    pthread_t pt;
    u64 cb, ctx;
    u32 timeout, flags;
    atomic_int cancelled;
    atomic_int freed;
    struct RegWait *next;
} RegWait;

static pthread_mutex_t g_rw_mu = PTHREAD_MUTEX_INITIALIZER;
static RegWait *g_rw_list;

static void *regwait_main(void *arg) {
    RegWait *rw = arg;
    Cpu *c = rw->cpu;
    c->multi = true;
    ps_native_enter(c);
    ps_tls_thread(c);
    ps_attach(c, 2);
    for (;;) {
        if (atomic_load(&rw->cancelled)) break;
        Obj *pair[2] = {rw->cancel_ev, rw->target};
        u32 r = wait_objs(c, pair, 2, false, rw->timeout);
        if (r == 0 || atomic_load(&rw->cancelled)) break;
        if (r == 1 || r == 0x81 || r == 258) {
            u64 args[2] = {rw->ctx, r == 258 ? 1ull : 0ull};
            ps_call(c, rw->cb, 2, args);
            if (rw->flags & 8) break; /* WT_EXECUTEONLYONCE */
        } else {
            break;
        }
    }
    pthread_mutex_lock(&g_lock);
    event_set(rw->done_ev, true);
    pthread_mutex_unlock(&g_lock);
    thread_done(c, 0);
    thread_free(c);
    if (atomic_fetch_add(&rw->freed, 1) == 1) {
        h_put(rw->target);
        h_put(rw->cancel_ev);
        h_put(rw->done_ev);
        free(rw);
    }
    return NULL;
}

API(RegisterWaitForSingleObject) {
    if (!A(0) || !A(2)) return fail(c, E_PARAM);
    HOBJ target = h_get(c, A(1), 0);
    if (!target) return 0;
    Cpu *n = ps_cpu_new(ps_exe->stack_reserve);
    if (!n) return fail(c, E_MEM);
    c->multi = true;
    Obj *to = thread_new(n, atomic_fetch_add(&g_tid, 4));
    to->fn = A(2);
    Obj *cev = obj_new(T_EVENT); cev->manual = true; cev->refs = 1;
    Obj *dev = obj_new(T_EVENT); dev->manual = true; dev->refs = 1;
    RegWait *rw = need(calloc(1, sizeof *rw));
    pthread_mutex_lock(&g_lock);
    if (target != &g_self_proc) target->refs++;
    pthread_mutex_unlock(&g_lock);
    rw->target = target;
    rw->cancel_ev = cev;
    rw->done_ev = dev;
    rw->cpu = n;
    rw->cb = A(2);
    rw->ctx = A(3);
    rw->timeout = U(4);
    rw->flags = U(5);
    pthread_mutex_lock(&g_rw_mu);
    rw->next = g_rw_list;
    g_rw_list = rw;
    pthread_mutex_unlock(&g_rw_mu);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 8u << 20);
    atomic_fetch_add(&g_threads, 1);
    int e = pthread_create(&rw->pt, &at, regwait_main, rw);
    pthread_attr_destroy(&at);
    if (e) {
        atomic_fetch_sub(&g_threads, 1);
        pthread_mutex_lock(&g_lock); thread_gone(to); pthread_mutex_unlock(&g_lock);
        obj_free(to); h_put(target); h_put(cev); h_put(dev);
        free(rw); ps_cpu_free(n);
        return fail(c, E_MEM);
    }
    PUT(u64, 0, (u64)rw);
    return 1;
}

static u64 unregister_wait(Cpu *c, u64 wh, u64 comp_ev) {
    RegWait *rw = NULL;
    pthread_mutex_lock(&g_rw_mu);
    for (RegWait **p = &g_rw_list; *p; p = &(*p)->next) {
        if ((u64)*p == wh) { rw = *p; *p = rw->next; break; }
    }
    pthread_mutex_unlock(&g_rw_mu);
    if (!rw) return fail(c, E_HANDLE);
    atomic_store(&rw->cancelled, 1);
    pthread_mutex_lock(&g_lock);
    event_set(rw->cancel_ev, true);
    pthread_mutex_unlock(&g_lock);
    bool self = pthread_equal(pthread_self(), rw->pt);
    if (!self && comp_ev != 0) {
        Obj *ev = rw->done_ev;
        wait_objs(c, &ev, 1, false, 0xffffffffu);
        if (comp_ev != ~0ull) {
            HOBJ ce = h_get(c, comp_ev, T_EVENT);
            if (ce) { pthread_mutex_lock(&g_lock); event_set(ce, true); pthread_mutex_unlock(&g_lock); }
        }
    }
    if (atomic_fetch_add(&rw->freed, 1) == 1) {
        h_put(rw->target);
        h_put(rw->cancel_ev);
        h_put(rw->done_ev);
        free(rw);
    }
    return 1;
}
API(UnregisterWait) { return unregister_wait(c, A(0), 0); }
API(UnregisterWaitEx) { return unregister_wait(c, A(0), A(1)); }

API(QueryThreadCycleTime) {
    if (!A(1)) return fail(c, E_PARAM);
    struct timespec ts;
#ifdef CLOCK_THREAD_CPUTIME_ID
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0) {
        PUT(u64, 1, (u64)ts.tv_sec * 1000000000ull + (u64)ts.tv_nsec);
        return 1;
    }
#endif
    PUT(u64, 1, now_ns());
    return 1;
}

API(MapViewOfFileEx) {
    HOBJ o = h_get(c, A(0), T_MAP);
    u64 off = (u64)U(2) << 32 | U(3), n = A(4), want = A(5);
    if (!o) return 0;
    if (off >= o->size) return fail(c, E_PARAM);
    if (!n) n = o->size - off;
    if (n > o->size - off) return fail(c, E_PARAM);
    u64 pre = off & (g_pg - 1);
    bool wr = U(1) & 2, cow = (U(1) & 1) && !(U(1) & 2);
    int prot = PROT_READ | (wr || cow ? PROT_WRITE : 0) | ((U(1) & 0x20) ? PROT_EXEC : 0);
    void *hint = want ? (void *)(want - pre) : NULL;
    void *p = mmap(hint, n + pre, prot, cow ? MAP_PRIVATE : MAP_SHARED, o->fd, (off_t)(off - pre));
    if (p == MAP_FAILED) return fail_errno(c);
    if (want && (u64)p + pre != want) {
        munmap(p, n + pre);
        return fail(c, 487); /* ERROR_INVALID_ADDRESS */
    }
    u64 rlen = (n + pre + g_pg - 1) & ~(g_pg - 1);
    region_add((u64)p, rlen, wr ? 4 : 2, 0x40000, true, o);
    o = NULL;
    return (u64)p + pre;
}

API(GetNameInfoW) {
    struct sockaddr_storage ss;
    socklen_t l = sa_in(A(0), I(1), &ss);
    u64 hostp = A(2); u32 hostn = U(3);
    u64 servp = A(4); u32 servn = U(5);
    int flags = I(6);
    if (!l) { set_err(c, 10014); return 10014; }
    char hbuf[1025] = "", sbuf[64] = "";
    int hf = 0;
    if (flags & 1) hf |= NI_NOFQDN;
    if (flags & 2) hf |= NI_NUMERICHOST;
    if (flags & 4) hf |= NI_NAMEREQD;
    if (flags & 8) hf |= NI_NUMERICSERV;
    if (flags & 16) hf |= NI_DGRAM;
    int r = getnameinfo((struct sockaddr *)&ss, l, hostp ? hbuf : NULL, hostp ? sizeof hbuf : 0, servp ? sbuf : NULL, servp ? sizeof sbuf : 0, hf);
    if (r) { u32 we = r == EAI_NONAME ? 11001 : 11004; set_err(c, we); return we; }
    if (hostp && hostn) str_out(true, hostp, hostn, hbuf);
    if (servp && servn) str_out(true, servp, servn, sbuf);
    return 0;
}

AW(GetDiskFreeSpace) {
    char *p = str_in(c, W, A(0));
    char *hp = host_path(c, p && *p ? p : ".");
    struct statvfs sv;
    if (!hp || statvfs(hp, &sv)) return fail_errno(c);
    u32 bps = 512;
    u32 spc = (u32)((sv.f_frsize ? sv.f_frsize : 4096) / bps);
    if (!spc) spc = 1;
    PUT(u32, 1, spc);
    PUT(u32, 2, bps);
    PUT(u32, 3, (u32)(sv.f_bavail > 0xffffffffu ? 0xffffffffu : sv.f_bavail));
    PUT(u32, 4, (u32)(sv.f_blocks > 0xffffffffu ? 0xffffffffu : sv.f_blocks));
    return 1;
}

API(GetProcessIoCounters) {
    if (!A(1)) return fail(c, E_PARAM);
    memset(P(void, 1), 0, 48);
    return 1;
}
API(GetConsoleTitleW) { if (!A(0) || !U(1)) return 0; str_out(true, A(0), U(1), "picosoft"); return 8; }
API(GetConsoleCursorInfo) { if (!A(1)) return fail(c, E_PARAM); PUT(u32, 1, 25); *(u32 *)(A(1) + 4) = 1; return 1; }
API(SetConsoleCursorInfo) { (void)c; return 1; }
API(EventRegister) { if (A(3)) PUT(u64, 3, 1); return 0; }
API(EventUnregister) { (void)c; return 0; }
API(EventWriteTransfer) { (void)c; return 0; }
API(EventSetInformation) { (void)c; return 0; }
API(GetProcessWindowStation) { return 1; }
API(GetUserObjectInformationW) {
    if (U(1) == 1 && A(2) && U(3) >= 12) { /* UOI_FLAGS: USEROBJECTFLAGS */
        memset(P(void, 2), 0, 12);
        *(u32 *)(A(2) + 8) = 1; /* WSF_VISIBLE */
        PUT(u32, 4, 12);
        return 1;
    }
    PUT(u32, 4, 0);
    return fail(c, E_UNSUP);
}
API(CharUpperA) {
    u64 a = A(0);
    if (a < 0x10000) return (u64)(u8)toupper((u8)a);
    char *s = (char *)a;
    for (char *p = s; *p; p++) *p = (char)toupper((u8)*p);
    return a;
}
API(K32GetModuleBaseNameW) {
    Module *m = mod_of(A(1));
    if (!m) return fail(c, E_MOD);
    return str_out(true, A(2), U(3), m->name);
}
API(GetModuleFileNameExW) {
    Module *m = mod_of(A(1));
    if (!m) return fail(c, E_MOD);
    char *p = mod_path(c, m);
    return str_out(true, A(2), U(3), p);
}
API(EnumProcessModules) {
    u64 *out = P(u64, 1);
    u32 cb = U(2), n = 0;
    for (Module *m = ps_modules; m; m = m->next) {
        if (out && (n + 1) * 8 <= cb) out[n] = (u64)m->base;
        n++;
    }
    PUT(u32, 3, n * 8);
    return 1;
}
API(if_nametoindex) { const char *n = P(const char, 0); return n ? if_nametoindex(n) : 0; }
API(if_indextoname) { return (u64)if_indextoname(U(0), P(char, 1)); }

API(RtlAddGrowableFunctionTable) {
    if (!A(0) || !A(1)) return 0xC000000Du; /* STATUS_INVALID_PARAMETER */
    u64 h = ps_add_growable_func_table(A(1), U(2), U(3), A(4), A(5));
    if (!h) return 0xC0000017u; /* STATUS_NO_MEMORY */
    PUT(u64, 0, h);
    return 0;
}
API(RtlGrowFunctionTable) { ps_grow_func_table(A(0), U(1)); return 0; }
API(RtlDeleteGrowableFunctionTable) { ps_del_growable_func_table(A(0)); return 0; }

API(VirtualAlloc2) {
    u64 a = A(1), n = A(2);
    u32 t = U(3), prot = U(4);
    u64 ext = A(5);
    u32 extn = U(6);
    u64 align = 65536;
    if (ext && extn) {
        for (u32 i = 0; i < extn; i++) {
            u8 *ep = (u8 *)(ext + (u64)i * 16);
            u64 type = *(u64 *)ep & 0xff;
            if (type == 1) { /* MemExtendedParameterAddressRequirements */
                u64 req = *(u64 *)(ep + 8);
                if (req) {
                    u64 al = *(u64 *)(req + 16);
                    if (al > align && (al & (al - 1)) == 0) align = al;
                }
            }
        }
    }
    if (t & 0x40000) t = (t & ~0x40000u) | 0x2000u; /* MEM_RESERVE_PLACEHOLDER -> MEM_RESERVE */
    if (!a && align > 65536 && (t & 0x2000)) {
        if (!n || n > 1ull << 46) return fail(c, E_PARAM);
        n = (n + 65535) & ~65535ull;
        int pr = (t & 0x1000) ? prot_of(prot) : PROT_NONE;
        if (!c->native) pr &= ~PROT_EXEC;
        u8 *p = mmap(NULL, n + align, pr, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
        if (p == MAP_FAILED) return fail(c, E_MEM);
        u64 at = ((u64)p + align - 1) & ~(align - 1);
        u64 pre = at - (u64)p;
        if (pre) munmap(p, pre);
        if (pre < align) munmap((void *)(at + n), align - pre);
        region_add(at, n, prot, 0x20000, (t & 0x1000) != 0, NULL);
        return at;
    }
    c->r[RCX] = a; c->r[RDX] = n; c->r[R8] = t; c->r[R9] = prot;
    return api_VirtualAlloc(c);
}
