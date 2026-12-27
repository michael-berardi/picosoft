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
/* __timezone and __daylight live in picosoft_console.inc */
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
/* GetLogicalDriveStrings lives in picosoft_console.inc */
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

/* SList APIs live in picosoft_arch_apis.inc */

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
    if (!l || !lenp || l > (u32)I(1)) { set_err(c, 10014); return 0xffffffffu; }
    char buf[128] = "";
    if (ss.ss_family == AF_INET) {
        struct sockaddr_in *sin = (struct sockaddr_in *)&ss;
        char ip[INET_ADDRSTRLEN];
        if (!inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof ip)) { set_err(c, 10022); return 0xffffffffu; }
        if (sin->sin_port) snprintf(buf, sizeof buf, "%s:%u", ip, (unsigned)ntohs(sin->sin_port));
        else snprintf(buf, sizeof buf, "%s", ip);
    } else if (ss.ss_family == AF_INET6) {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&ss;
        char ip[INET6_ADDRSTRLEN + 12];
        if (!inet_ntop(AF_INET6, &sin6->sin6_addr, ip, sizeof ip)) { set_err(c, 10022); return 0xffffffffu; }
        if (sin6->sin6_scope_id) {
            size_t n = strlen(ip);
            snprintf(ip + n, sizeof ip - n, "%%%u", (unsigned)sin6->sin6_scope_id);
        }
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
/* Access the EKU extension in the signed certificate. A missing extension
 * means unrestricted usage, not an empty allowlist. No property overrides
 * are stored. Reject malformed EKUs rather than reporting unrestricted use. */
static bool cert_eku(WinCertContext *ctx, Der *usage) {
    Der top = {ctx->encoded, ctx->len}, cert, tbs, seq, ext, field;
    u8 tag;
    if (!der_read(&top, &tag, &cert, NULL) || tag != 0x30 ||
        !der_read(&cert, &tag, &tbs, NULL) || tag != 0x30) return false;
    while (tbs.n) {
        if (!der_read(&tbs, &tag, &field, NULL)) return false;
        if (tag != 0xa3) continue;
        if (!der_read(&field, &tag, &seq, NULL) || tag != 0x30 || field.n) return false;
        while (seq.n) {
            if (!der_read(&seq, &tag, &ext, NULL) || tag != 0x30 ||
                !der_read(&ext, &tag, &field, NULL) || tag != 6) return false;
            if (field.n != 3 || memcmp(field.p, "\x55\x1d\x25", 3)) continue; /* 2.5.29.37 */
            if (ext.n && *ext.p == 1 && !der_read(&ext, &tag, &field, NULL)) return false;
            if (usage->p || !der_read(&ext, &tag, &field, NULL) || tag != 4 || ext.n ||
                !der_read(&field, &tag, usage, NULL) || tag != 0x30 || field.n || !usage->n) return false;
        }
    }
    return true;
}
API(CertGetEnhancedKeyUsage) {
    WinCertContext *ctx = P(WinCertContext, 0);
    u32 flags = U(1), *pcb = P(u32, 3);
    u8 *out = P(u8, 2);
    if (!ctx || !pcb || (flags & 6) == 6) return fail(c, E_PARAM);
    Der usage = {0};
    if (!(flags & 4) && !cert_eku(ctx, &usage)) return fail(c, 0x8009310bu);
    if (!usage.p && (flags & 6)) { *pcb = 0; return fail(c, 0x80092004u); }
    size_t stride = ps_bias ? 4 : 8, bytes = 2 * stride;
    Der list = usage, oid;
    u8 tag;
    u32 count = 0;
    char text[256];
    while (list.n) {
        if (!der_read(&list, &tag, &oid, NULL) || tag != 6 || !oid.n || oid.n > 64 ||
            oid.p[0] >= 128 || (oid.p[oid.n - 1] & 128)) return fail(c, 0x8009310bu);
        der_oid_to_str(oid.p, oid.n, text, sizeof text);
        bytes += stride + strlen(text) + 1;
        count++;
    }
    if (bytes > UINT32_MAX) return fail(c, E_MEM);
    if (out && *pcb < bytes) { *pcb = (u32)bytes; return fail(c, E_MORE); }
    *pcb = (u32)bytes;
    if (out) {
        u8 *array = out + 2 * stride;
        char *p = (char *)(array + count * stride);
        u64 ptr = count ? (u64)array : 0;
        memset(out, 0, 2 * stride);
        memcpy(out, &count, 4);
        memcpy(out + stride, &ptr, stride);
        while (usage.n) {
            if (!der_read(&usage, &tag, &oid, NULL)) return fail(c, 0x8009310bu);
            ptr = (u64)p;
            memcpy(array, &ptr, stride);
            array += stride;
            der_oid_to_str(oid.p, oid.n, text, sizeof text);
            size_t len = strlen(text) + 1;
            memcpy(p, text, len);
            p += len;
        }
    }
    set_err(c, count ? 0 : 0x80092004u); /* CRYPT_E_NOT_FOUND */
    return 1;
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

/* NtQueryVolumeInformationFile, NtQueryDirectoryFile, NtQuerySystemInformation, NtQueryInformationProcess live in picosoft_console.inc */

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

/* GetDiskFreeSpace lives in picosoft_console.inc */

API(GetProcessIoCounters) {
    if (!A(1)) return fail(c, E_PARAM);
    memset(P(void, 1), 0, 48);
    return 1;
}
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
