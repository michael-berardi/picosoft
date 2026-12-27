/* ==== Extended Win32 runtime, INI, locale, threadpool, shlwapi, shell32, ole32, sensapi, wininet ==== */
#include <ifaddrs.h>
#include <net/if.h>

/* ---- Private Profile (INI) APIs ---- */
static pthread_mutex_t g_ini_mu = PTHREAD_MUTEX_INITIALIZER;

static char *ini_resolve_path(Cpu *c, const char *file) {
    if (!file || !*file) {
        char *p = tmp(c, strlen(g_c) + 32);
        snprintf(p, strlen(g_c) + 32, "%s/windows/win.ini", g_c);
        return p;
    }
    if (strchr(file, '\\') || strchr(file, '/') || strchr(file, ':'))
        return host_path(c, file);
    char *p = tmp(c, strlen(g_c) + strlen(file) + 32);
    snprintf(p, strlen(g_c) + strlen(file) + 32, "%s/windows/%s", g_c, file);
    return p;
}

/* Read an INI file (handles UTF-16LE BOM, UTF-8 BOM, and plain UTF-8/ANSI) into UTF-8 string. */
static char *ini_read_utf8(const char *hp) {
    FILE *f = hp ? fopen(hp, "rb") : NULL;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz > (16 << 20)) { fclose(f); return NULL; }
    u8 *raw = need(malloc((size_t)sz + 4));
    size_t n = sz ? fread(raw, 1, (size_t)sz, f) : 0;
    fclose(f);
    raw[n] = raw[n + 1] = 0;
    if (n >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
        size_t nu = (n - 2) / 2;
        u16 *w = (u16 *)(raw + 2);
        char *out = need(malloc(nu * 3 + 4));
        u32 olen = ps_utf16_to_8(w, (i64)nu, out, (u32)(nu * 3 + 4));
        out[olen] = 0;
        free(raw);
        return out;
    }
    char *start = (char *)raw;
    if (n >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
        memmove(raw, raw + 3, n - 2);
    }
    return start;
}

static char *ini_trim(char *s) {
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) s[--n] = 0;
    return s;
}

static u32 ini_put_multisz(bool wide, u64 dst, u32 cap, const char *buf, size_t len) {
    if (!dst || !cap) return 0;
    if (wide) {
        u16 *o = (u16 *)dst;
        u32 pos = 0;
        const char *p = buf, *end = buf + len;
        while (p < end && pos + 2 < cap) {
            size_t sl = strlen(p);
            u32 wlen = ps_utf8_to_16(p, (i64)sl, o + pos, cap - pos - 1);
            if (pos + wlen + 2 > cap) { pos = cap - 2; break; }
            pos += wlen;
            o[pos++] = 0;
            p += sl + 1;
        }
        o[pos] = 0;
        if (pos + 1 < cap) o[pos + 1] = 0;
        return pos ? pos - 1 : 0;
    } else {
        char *o = (char *)dst;
        u32 n = len < cap - 2 ? (u32)len : (cap > 2 ? cap - 2 : 0);
        if (n) memcpy(o, buf, n);
        o[n] = 0;
        if (n + 1 < cap) o[n + 1] = 0;
        return n ? n - 1 : 0;
    }
}

AW(GetPrivateProfileString) {
    char *sec = A(0) ? str_in(c, W, A(0)) : NULL;
    char *key = A(1) ? str_in(c, W, A(1)) : NULL;
    char *def = A(2) ? str_in(c, W, A(2)) : "";
    u64 out = A(3); u32 cap = U(4);
    char *file = A(5) ? str_in(c, W, A(5)) : NULL;
    if (!out || !cap) return 0;
    char *hp = ini_resolve_path(c, file);
    pthread_mutex_lock(&g_ini_mu);
    char *txt = ini_read_utf8(hp);
    pthread_mutex_unlock(&g_ini_mu);

    if (!sec) {
        /* Return all section names (double-NUL terminated) */
        size_t mcap = 1024, mlen = 0;
        char *mbuf = need(malloc(mcap));
        if (txt) {
            char *p = txt;
            while (*p) {
                char *nl = strchr(p, '\n');
                if (nl) *nl = 0;
                char *l = ini_trim(p);
                if (l[0] == '[') {
                    char *rb = strchr(l + 1, ']');
                    if (rb) {
                        *rb = 0;
                        char *sn = ini_trim(l + 1);
                        size_t sl = strlen(sn);
                        if (mlen + sl + 4 > mcap) { mcap = (mlen + sl + 4) * 2; mbuf = need(realloc(mbuf, mcap)); }
                        memcpy(mbuf + mlen, sn, sl + 1);
                        mlen += sl + 1;
                    }
                }
                if (!nl) break;
                p = nl + 1;
            }
        }
        free(txt);
        u32 r = ini_put_multisz(W, out, cap, mbuf, mlen);
        free(mbuf);
        return r;
    }
    if (!key) {
        /* Return all key names in sec (double-NUL terminated) */
        size_t mcap = 1024, mlen = 0;
        char *mbuf = need(malloc(mcap));
        bool in_sec = false;
        if (txt) {
            char *p = txt;
            while (*p) {
                char *nl = strchr(p, '\n');
                if (nl) *nl = 0;
                char *l = ini_trim(p);
                if (l[0] == '[') {
                    char *rb = strchr(l + 1, ']');
                    if (rb) { *rb = 0; in_sec = !strcasecmp(ini_trim(l + 1), sec); }
                } else if (in_sec && l[0] && l[0] != ';') {
                    char *eq = strchr(l, '=');
                    if (eq) {
                        *eq = 0;
                        char *kn = ini_trim(l);
                        size_t kl = strlen(kn);
                        if (mlen + kl + 4 > mcap) { mcap = (mlen + kl + 4) * 2; mbuf = need(realloc(mbuf, mcap)); }
                        memcpy(mbuf + mlen, kn, kl + 1);
                        mlen += kl + 1;
                    }
                }
                if (!nl) break;
                p = nl + 1;
            }
        }
        free(txt);
        u32 r = ini_put_multisz(W, out, cap, mbuf, mlen);
        free(mbuf);
        return r;
    }

    char *found = NULL;
    if (txt) {
        bool in_sec = false;
        char *p = txt;
        while (*p) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            char *l = ini_trim(p);
            if (l[0] == '[') {
                char *rb = strchr(l + 1, ']');
                if (rb) { *rb = 0; in_sec = !strcasecmp(ini_trim(l + 1), sec); }
            } else if (in_sec && l[0] && l[0] != ';') {
                char *eq = strchr(l, '=');
                if (eq) {
                    *eq = 0;
                    if (!strcasecmp(ini_trim(l), key)) {
                        char *val = ini_trim(eq + 1);
                        size_t vl = strlen(val);
                        if (vl >= 2 && ((val[0] == '"' && val[vl - 1] == '"') || (val[0] == '\'' && val[vl - 1] == '\''))) {
                            val[vl - 1] = 0; val++;
                        }
                        found = strdup(val);
                        break;
                    }
                }
            }
            if (!nl) break;
            p = nl + 1;
        }
        free(txt);
    }
    const char *res = found ? found : (def ? def : "");
    /* Trim trailing spaces from default per Win32 spec */
    char *res_copy = strdup(res);
    if (!found) {
        size_t rl = strlen(res_copy);
        while (rl && res_copy[rl - 1] == ' ') res_copy[--rl] = 0;
    }
    free(found);
    str_cut(W, out, cap, res_copy);
    u32 u = str_units(W, res_copy);
    free(res_copy);
    u32 n = u ? u - 1 : 0;
    return n < cap - 1 ? n : cap - 1;
}

AW(GetPrivateProfileInt) {
    char *sec = str_in(c, W, A(0)), *key = str_in(c, W, A(1));
    i32 def = I(2);
    char *file = A(3) ? str_in(c, W, A(3)) : NULL;
    if (!sec || !key) return (u32)def;
    char *hp = ini_resolve_path(c, file);
    pthread_mutex_lock(&g_ini_mu);
    char *txt = ini_read_utf8(hp);
    pthread_mutex_unlock(&g_ini_mu);
    if (!txt) return (u32)def;
    i32 ans = def;
    bool in_sec = false;
    char *p = txt;
    while (*p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        char *l = ini_trim(p);
        if (l[0] == '[') {
            char *rb = strchr(l + 1, ']');
            if (rb) { *rb = 0; in_sec = !strcasecmp(ini_trim(l + 1), sec); }
        } else if (in_sec && l[0] && l[0] != ';') {
            char *eq = strchr(l, '=');
            if (eq) {
                *eq = 0;
                if (!strcasecmp(ini_trim(l), key)) {
                    char *val = ini_trim(eq + 1);
                    if (*val) ans = (i32)strtol(val, NULL, 0);
                    break;
                }
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    free(txt);
    return (u32)ans;
}

AW(GetPrivateProfileSection) {
    char *sec = str_in(c, W, A(0));
    u64 out = A(1); u32 cap = U(2);
    char *file = A(3) ? str_in(c, W, A(3)) : NULL;
    if (!sec || !out || !cap) return 0;
    char *hp = ini_resolve_path(c, file);
    pthread_mutex_lock(&g_ini_mu);
    char *txt = ini_read_utf8(hp);
    pthread_mutex_unlock(&g_ini_mu);
    size_t mcap = 1024, mlen = 0;
    char *mbuf = need(malloc(mcap));
    bool in_sec = false;
    if (txt) {
        char *p = txt;
        while (*p) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            char *l = ini_trim(p);
            if (l[0] == '[') {
                char *rb = strchr(l + 1, ']');
                if (rb) { *rb = 0; in_sec = !strcasecmp(ini_trim(l + 1), sec); }
            } else if (in_sec && l[0] && l[0] != ';') {
                size_t ll = strlen(l);
                if (mlen + ll + 4 > mcap) { mcap = (mlen + ll + 4) * 2; mbuf = need(realloc(mbuf, mcap)); }
                memcpy(mbuf + mlen, l, ll + 1);
                mlen += ll + 1;
            }
            if (!nl) break;
            p = nl + 1;
        }
        free(txt);
    }
    u32 r = ini_put_multisz(W, out, cap, mbuf, mlen);
    free(mbuf);
    return r;
}

AW(GetPrivateProfileSectionNames) {
    u64 out = A(0); u32 cap = U(1);
    char *file = A(2) ? str_in(c, W, A(2)) : NULL;
    if (!out || !cap) return 0;
    char *hp = ini_resolve_path(c, file);
    pthread_mutex_lock(&g_ini_mu);
    char *txt = ini_read_utf8(hp);
    pthread_mutex_unlock(&g_ini_mu);
    size_t mcap = 1024, mlen = 0;
    char *mbuf = need(malloc(mcap));
    if (txt) {
        char *p = txt;
        while (*p) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            char *l = ini_trim(p);
            if (l[0] == '[') {
                char *rb = strchr(l + 1, ']');
                if (rb) {
                    *rb = 0;
                    char *sn = ini_trim(l + 1);
                    size_t sl = strlen(sn);
                    if (mlen + sl + 4 > mcap) { mcap = (mlen + sl + 4) * 2; mbuf = need(realloc(mbuf, mcap)); }
                    memcpy(mbuf + mlen, sn, sl + 1);
                    mlen += sl + 1;
                }
            }
            if (!nl) break;
            p = nl + 1;
        }
        free(txt);
    }
    u32 r = ini_put_multisz(W, out, cap, mbuf, mlen);
    free(mbuf);
    return r;
}

AW(WritePrivateProfileString) {
    char *sec = A(0) ? str_in(c, W, A(0)) : NULL;
    char *key = A(1) ? str_in(c, W, A(1)) : NULL;
    char *val = A(2) ? str_in(c, W, A(2)) : NULL;
    char *file = A(3) ? str_in(c, W, A(3)) : NULL;
    if (!sec) return 1; /* flush cache */
    char *hp = ini_resolve_path(c, file);
    if (!hp) return fail(c, E_PARAM);
    pthread_mutex_lock(&g_ini_mu);
    char *txt = ini_read_utf8(hp);
    size_t ocap = (txt ? strlen(txt) : 0) + 1024, olen = 0;
    char *out = need(malloc(ocap));
    #define INI_APP(s_, l_) do { size_t _l = (l_); if (olen + _l + 8 > ocap) { ocap = (olen + _l + 8) * 2; out = need(realloc(out, ocap)); } memcpy(out + olen, (s_), _l); olen += _l; out[olen] = 0; } while (0)
    bool in_sec = false, found_sec = false, wrote_key = false;
    if (txt) {
        char *p = txt;
        while (*p) {
            char *nl = strchr(p, '\n');
            size_t raw_len = nl ? (size_t)(nl - p) : strlen(p);
            if (raw_len && p[raw_len - 1] == '\r') raw_len--;
            char *line = need(malloc(raw_len + 1));
            memcpy(line, p, raw_len); line[raw_len] = 0;
            char *trim = ini_trim(line);
            bool is_hdr = trim[0] == '[' && strchr(trim + 1, ']') != NULL;
            if (is_hdr) {
                if (in_sec && key && val && !wrote_key) {
                    INI_APP(key, strlen(key)); INI_APP("=", 1); INI_APP(val, strlen(val)); INI_APP("\r\n", 2);
                    wrote_key = true;
                }
                char *rb = strchr(trim + 1, ']');
                char saved = *rb; *rb = 0;
                bool match = !strcasecmp(ini_trim(trim + 1), sec);
                *rb = saved;
                in_sec = match;
                if (match) {
                    found_sec = true;
                    if (!key) { free(line); if (!nl) break; p = nl + 1; continue; } /* delete section */
                }
                INI_APP(p, raw_len); INI_APP("\r\n", 2);
            } else if (in_sec) {
                if (!key) { /* deleting whole section */ }
                else {
                    char *eq = (trim[0] && trim[0] != ';') ? strchr(trim, '=') : NULL;
                    bool kmatch = false;
                    if (eq) {
                        *eq = 0;
                        kmatch = !strcasecmp(ini_trim(trim), key);
                        *eq = '=';
                    }
                    if (kmatch) {
                        if (val && !wrote_key) {
                            INI_APP(key, strlen(key)); INI_APP("=", 1); INI_APP(val, strlen(val)); INI_APP("\r\n", 2);
                            wrote_key = true;
                        }
                    } else {
                        INI_APP(p, raw_len); INI_APP("\r\n", 2);
                    }
                }
            } else {
                INI_APP(p, raw_len); INI_APP("\r\n", 2);
            }
            free(line);
            if (!nl) break;
            p = nl + 1;
        }
        free(txt);
    }
    if (key && val && !wrote_key) {
        if (!found_sec) {
            INI_APP("[", 1); INI_APP(sec, strlen(sec)); INI_APP("]\r\n", 3);
        }
        INI_APP(key, strlen(key)); INI_APP("=", 1); INI_APP(val, strlen(val)); INI_APP("\r\n", 2);
    }
    #undef INI_APP
    FILE *f = fopen(hp, "wb");
    bool ok = false;
    if (f) { ok = fwrite(out, 1, olen, f) == olen; fclose(f); }
    free(out);
    pthread_mutex_unlock(&g_ini_mu);
    return ok ? 1 : fail_errno(c);
}

AW(WritePrivateProfileSection) {
    char *sec = str_in(c, W, A(0));
    u64 data = A(1);
    char *file = A(2) ? str_in(c, W, A(2)) : NULL;
    if (!sec) return fail(c, E_PARAM);
    /* First remove old section via WritePrivateProfileString(sec, NULL, NULL, file) */
    char *hp = ini_resolve_path(c, file);
    if (!hp) return fail(c, E_PARAM);
    /* Rewrite section */
    u64 args[4] = {A(0), 0, 0, A(2)};
    Cpu tmp_c = *c;
    (void)tmp_c; (void)args;
    /* Directly strip old section and append new lines */
    pthread_mutex_lock(&g_ini_mu);
    char *txt = ini_read_utf8(hp);
    size_t ocap = (txt ? strlen(txt) : 0) + 1024, olen = 0;
    char *out = need(malloc(ocap));
    #define INI_APP2(s_, l_) do { size_t _l = (l_); if (olen + _l + 8 > ocap) { ocap = (olen + _l + 8) * 2; out = need(realloc(out, ocap)); } memcpy(out + olen, (s_), _l); olen += _l; out[olen] = 0; } while (0)
    bool in_sec = false;
    if (txt) {
        char *p = txt;
        while (*p) {
            char *nl = strchr(p, '\n');
            size_t rl = nl ? (size_t)(nl - p) : strlen(p);
            if (rl && p[rl - 1] == '\r') rl--;
            char *line = need(malloc(rl + 1));
            memcpy(line, p, rl); line[rl] = 0;
            char *trim = ini_trim(line);
            if (trim[0] == '[' && strchr(trim + 1, ']')) {
                char *rb = strchr(trim + 1, ']'); *rb = 0;
                in_sec = !strcasecmp(ini_trim(trim + 1), sec);
            }
            if (!in_sec) { INI_APP2(p, rl); INI_APP2("\r\n", 2); }
            free(line);
            if (!nl) break;
            p = nl + 1;
        }
        free(txt);
    }
    if (data) {
        INI_APP2("[", 1); INI_APP2(sec, strlen(sec)); INI_APP2("]\r\n", 3);
        if (W) {
            const u16 *w = (const u16 *)data;
            while (*w) {
                size_t wl = len16(w);
                char *u8s = str_n(c, true, (u64)w, (i64)wl);
                INI_APP2(u8s, strlen(u8s)); INI_APP2("\r\n", 2);
                w += wl + 1;
            }
        } else {
            const char *a = (const char *)data;
            while (*a) {
                size_t al = strlen(a);
                INI_APP2(a, al); INI_APP2("\r\n", 2);
                a += al + 1;
            }
        }
    }
    #undef INI_APP2
    FILE *f = fopen(hp, "wb");
    bool ok = false;
    if (f) { ok = fwrite(out, 1, olen, f) == olen; fclose(f); }
    free(out);
    pthread_mutex_unlock(&g_ini_mu);
    return ok ? 1 : fail_errno(c);
}

/* ---- Threadpool Work APIs (real worker threads) ---- */
typedef struct TpWork {
    u64 cb;
    u64 ctx;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int pending;
    bool closing;
} TpWork;

typedef struct TpRunArg {
    TpWork *w;
} TpRunArg;

static void *tp_work_thread(void *arg) {
    TpRunArg *ra = (TpRunArg *)arg;
    TpWork *w = ra->w;
    free(ra);
    Cpu *c = ps_cpu_new(2 << 20);
    ps_cpu = c;
    ps_tls_thread(c);
    PS_CALL(c, w->cb, (u64)w, w->ctx, (u64)w);
    ps_tls_free(c);
    ps_cpu_free(c);
    ps_cpu = NULL;
    pthread_mutex_lock(&w->mu);
    w->pending--;
    bool do_free = (w->closing && w->pending == 0);
    pthread_cond_broadcast(&w->cv);
    pthread_mutex_unlock(&w->mu);
    if (do_free) { pthread_mutex_destroy(&w->mu); pthread_cond_destroy(&w->cv); free(w); }
    return NULL;
}

API(CreateThreadpoolWork) {
    if (!A(0)) return fail(c, E_PARAM);
    TpWork *w = need(calloc(1, sizeof *w));
    w->cb = A(0); w->ctx = A(1);
    pthread_mutex_init(&w->mu, NULL);
    pthread_cond_init(&w->cv, NULL);
    return (u64)w;
}

API(SubmitThreadpoolWork) {
    TpWork *w = P(TpWork, 0);
    if (!w) return 0;
    pthread_mutex_lock(&w->mu);
    w->pending++;
    pthread_mutex_unlock(&w->mu);
    TpRunArg *ra = need(malloc(sizeof *ra));
    ra->w = w;
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, tp_work_thread, ra) != 0) {
        free(ra);
        pthread_mutex_lock(&w->mu); w->pending--; pthread_cond_broadcast(&w->cv); pthread_mutex_unlock(&w->mu);
    }
    pthread_attr_destroy(&attr);
    return 0;
}

API(WaitForThreadpoolWorkCallbacks) {
    TpWork *w = P(TpWork, 0);
    if (!w) return 0;
    pthread_mutex_lock(&w->mu);
    while (w->pending > 0) pthread_cond_wait(&w->cv, &w->mu);
    pthread_mutex_unlock(&w->mu);
    return 0;
}

API(CloseThreadpoolWork) {
    TpWork *w = P(TpWork, 0);
    if (!w) return 0;
    pthread_mutex_lock(&w->mu);
    w->closing = true;
    bool do_free = (w->pending == 0);
    pthread_mutex_unlock(&w->mu);
    if (do_free) { pthread_mutex_destroy(&w->mu); pthread_cond_destroy(&w->cv); free(w); }
    return 0;
}

API(FreeLibraryWhenCallbackReturns) { (void)c; return 0; }

/* ---- Locale, Date/Time Formatting, Unicode & FileTime ---- */
static void sys_time_now_or_in(const u16 *st, struct tm *out) {
    memset(out, 0, sizeof *out);
    if (st) {
        out->tm_year = st[0] - 1900;
        out->tm_mon  = st[1] ? st[1] - 1 : 0;
        out->tm_wday = st[2];
        out->tm_mday = st[3] ? st[3] : 1;
        out->tm_hour = st[4];
        out->tm_min  = st[5];
        out->tm_sec  = st[6];
    } else {
        time_t t = time(NULL);
        localtime_r(&t, out);
    }
}

static u32 fmt_date_common(Cpu *c, bool W, u32 flags, const u16 *st, u64 fmt_p, u64 out_p, i32 cap) {
    static const char *const days[] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
    static const char *const sdays[] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
    static const char *const mons[] = {"January","February","March","April","May","June","July","August","September","October","November","December"};
    static const char *const smons[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    struct tm tm;
    sys_time_now_or_in(st, &tm);
    char buf[256] = "";
    if (!fmt_p) {
        if (flags & 2) /* DATE_LONGDATE */
            snprintf(buf, sizeof buf, "%s, %s %d, %04d", days[tm.tm_wday % 7], mons[tm.tm_mon % 12], tm.tm_mday, tm.tm_year + 1900);
        else
            snprintf(buf, sizeof buf, "%d/%d/%04d", tm.tm_mon + 1, tm.tm_mday, tm.tm_year + 1900);
    } else {
        char *fmt = str_in(c, W, fmt_p);
        size_t pos = 0;
        for (const char *p = fmt; p && *p && pos + 32 < sizeof buf; ) {
            if (*p == '\'') {
                p++;
                while (*p && *p != '\'' && pos + 2 < sizeof buf) buf[pos++] = *p++;
                if (*p == '\'') p++;
            } else if (*p == 'y') {
                int k = 0; while (p[k] == 'y') k++;
                pos += (size_t)snprintf(buf + pos, sizeof buf - pos, k >= 4 ? "%04d" : "%02d", k >= 4 ? tm.tm_year + 1900 : (tm.tm_year + 1900) % 100);
                p += k;
            } else if (*p == 'M') {
                int k = 0; while (p[k] == 'M') k++;
                if (k >= 4) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s", mons[tm.tm_mon % 12]);
                else if (k == 3) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s", smons[tm.tm_mon % 12]);
                else if (k == 2) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%02d", tm.tm_mon + 1);
                else pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%d", tm.tm_mon + 1);
                p += k;
            } else if (*p == 'd') {
                int k = 0; while (p[k] == 'd') k++;
                if (k >= 4) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s", days[tm.tm_wday % 7]);
                else if (k == 3) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s", sdays[tm.tm_wday % 7]);
                else if (k == 2) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%02d", tm.tm_mday);
                else pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%d", tm.tm_mday);
                p += k;
            } else {
                buf[pos++] = *p++;
            }
        }
        buf[pos] = 0;
    }
    u32 need_u = str_units(W, buf);
    if (!cap) return need_u;
    if (!out_p || (u32)cap < need_u) return fail(c, 122);
    str_cut(W, out_p, (u32)cap, buf);
    return need_u;
}

static u32 fmt_time_common(Cpu *c, bool W, u32 flags, const u16 *st, u64 fmt_p, u64 out_p, i32 cap) {
    struct tm tm;
    sys_time_now_or_in(st, &tm);
    char buf[256] = "";
    int h12 = tm.tm_hour % 12; if (h12 == 0) h12 = 12;
    const char *ampm = tm.tm_hour >= 12 ? "PM" : "AM";
    if (!fmt_p) {
        if (flags & 8) /* TIME_FORCE24HOURFORMAT */
            snprintf(buf, sizeof buf, (flags & 2) ? "%02d:%02d" : "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
        else if (flags & 2) snprintf(buf, sizeof buf, "%d:%02d %s", h12, tm.tm_min, ampm);
        else snprintf(buf, sizeof buf, "%d:%02d:%02d %s", h12, tm.tm_min, tm.tm_sec, ampm);
    } else {
        char *fmt = str_in(c, W, fmt_p);
        size_t pos = 0;
        for (const char *p = fmt; p && *p && pos + 16 < sizeof buf; ) {
            if (*p == '\'') { p++; while (*p && *p != '\'' && pos + 2 < sizeof buf) buf[pos++] = *p++; if (*p == '\'') p++; }
            else if (*p == 'H') { int k = 0; while (p[k] == 'H') k++; pos += (size_t)snprintf(buf + pos, sizeof buf - pos, k >= 2 ? "%02d" : "%d", tm.tm_hour); p += k; }
            else if (*p == 'h') { int k = 0; while (p[k] == 'h') k++; pos += (size_t)snprintf(buf + pos, sizeof buf - pos, k >= 2 ? "%02d" : "%d", h12); p += k; }
            else if (*p == 'm') { int k = 0; while (p[k] == 'm') k++; pos += (size_t)snprintf(buf + pos, sizeof buf - pos, k >= 2 ? "%02d" : "%d", tm.tm_min); p += k; }
            else if (*p == 's') { int k = 0; while (p[k] == 's') k++; pos += (size_t)snprintf(buf + pos, sizeof buf - pos, k >= 2 ? "%02d" : "%d", tm.tm_sec); p += k; }
            else if (*p == 't') { int k = 0; while (p[k] == 't') k++; pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s", k >= 2 ? ampm : (tm.tm_hour >= 12 ? "P" : "A")); p += k; }
            else buf[pos++] = *p++;
        }
        buf[pos] = 0;
    }
    u32 need_u = str_units(W, buf);
    if (!cap) return need_u;
    if (!out_p || (u32)cap < need_u) return fail(c, 122);
    str_cut(W, out_p, (u32)cap, buf);
    return need_u;
}

AW(GetDateFormat) { return fmt_date_common(c, W, U(1), P(u16, 2), A(3), A(4), I(5)); }
API(GetDateFormatEx) { return fmt_date_common(c, true, U(1), P(u16, 2), A(3), A(4), I(5)); }
AW(GetTimeFormat) { return fmt_time_common(c, W, U(1), P(u16, 2), A(3), A(4), I(5)); }
API(GetTimeFormatEx) { return fmt_time_common(c, true, U(1), P(u16, 2), A(3), A(4), I(5)); }

API(GetSystemDefaultLocaleName) {
    u64 out = A(0); i32 cap = I(1);
    if (!out || cap < 6) return fail(c, 122);
    str_cut(true, out, (u32)cap, "en-US");
    return 6;
}
API(IsValidLocaleName) {
    char *s = A(0) ? str_in(c, true, A(0)) : NULL;
    if (!s || !*s) return 0;
    return isalpha((u8)s[0]) && isalpha((u8)s[1]);
}
API(GetStringTypeExW) {
    /* GetStringTypeExW(lcid, infoType, src, cch, charType) -> GetStringTypeW(infoType, src, cch, charType) */
    u16 *s = P(u16, 2), *o = P(u16, 4);
    if (!s || !o) return fail(c, E_PARAM);
    i64 n = I(3) < 0 ? (i64)len16(s) + 1 : I(3);
    pthread_once(&g_loc_once, loc_init);
    for (i64 i = 0; i < n; i++) {
        wint_t h = s[i];
        o[i] = (u16)((iswupper_l(h, g_loc) ? 1 : 0) | (iswlower_l(h, g_loc) ? 2 : 0) |
                     (h >= '0' && h <= '9' ? 4 : 0) | (iswspace_l(h, g_loc) ? 8 : 0) |
                     (iswpunct_l(h, g_loc) ? 16 : 0) | (h < 32 || h == 127 ? 32 : 0) |
                     (h == ' ' || h == '\t' ? 64 : 0) | (iswxdigit_l(h, g_loc) ? 128 : 0) |
                     (iswalpha_l(h, g_loc) ? 0x100 : 0));
    }
    return 1;
}
API(GetStringTypeExA) {
    u8 *s = P(u8, 2); u16 *o = P(u16, 4);
    if (!s || !o) return fail(c, E_PARAM);
    i64 n = I(3) < 0 ? (i64)strlen((char *)s) + 1 : I(3);
    for (i64 i = 0; i < n; i++) {
        int h = s[i];
        o[i] = (u16)(h > 127 ? 0 : (isupper(h) ? 1 : 0) | (islower(h) ? 2 : 0) | (isdigit(h) ? 4 : 0) |
                     (isspace(h) ? 8 : 0) | (ispunct(h) ? 16 : 0) | (iscntrl(h) ? 32 : 0) |
                     (isblank(h) ? 64 : 0) | (isxdigit(h) ? 128 : 0) | (isalpha(h) ? 0x100 : 0));
    }
    return 1;
}
API(CompareFileTime) {
    const u32 *a = P(u32, 0), *b = P(u32, 1);
    if (!a || !b) return 0;
    u64 va = (u64)a[0] | ((u64)a[1] << 32), vb = (u64)b[0] | ((u64)b[1] << 32);
    return va < vb ? (u64)-1 : va > vb ? 1 : 0;
}
API(GetProductInfo) { PUT(u32, 4, 48); return 1; } /* PRODUCT_PROFESSIONAL = 48 */

API(IsTextUnicode) {
    const u8 *b = P(u8, 0);
    i32 n = I(1);
    u32 *flags = P(u32, 2);
    u32 req = flags ? *flags : 0xFFFFu;
    u32 res = 0;
    if (!b || n < 2) { if (flags) *flags = 0; return 0; }
    if ((req & 0x08) && b[0] == 0xFF && b[1] == 0xFE) res |= 0x08;       /* IS_TEXT_UNICODE_SIGNATURE */
    if ((req & 0x80) && b[0] == 0xFE && b[1] == 0xFF) res |= 0x80;       /* IS_TEXT_UNICODE_REVERSE_SIGNATURE */
    int even_null = 0, odd_null = 0, ascii_lo = 0, pairs = n / 2;
    if (pairs > 512) pairs = 512;
    for (int i = 0; i < pairs; i++) {
        u8 lo = b[i * 2], hi = b[i * 2 + 1];
        if (hi == 0 && lo != 0) { odd_null++; if (lo >= 9 && lo < 127) ascii_lo++; }
        if (lo == 0 && hi != 0) even_null++;
    }
    if ((req & 0x01) && ascii_lo > pairs / 2) res |= 0x01; /* IS_TEXT_UNICODE_ASCII16 */
    if ((req & 0x02) && odd_null > pairs / 2 && even_null < pairs / 8) res |= 0x02; /* STATISTICS */
    if ((req & 0x04) && odd_null > 0) res |= 0x04; /* CONTROLS */
    if ((req & 0x10) && even_null > pairs / 2 && odd_null < pairs / 8) res |= 0x10; /* REVERSE_ASCII16 */
    if ((req & 0x100) && (n & 1)) res |= 0x100; /* ODD_LENGTH */
    if (flags) *flags = res;
    return (res & ~0x100u) != 0;
}

/* ---- Directory Change Notification & Application Restart & NTFS Streams ---- */
API(FindFirstChangeNotificationW) {
    char *hp = host_path(c, str_in(c, true, A(0)));
    struct stat st;
    if (!hp || stat(hp, &st) || !S_ISDIR(st.st_mode)) { set_err(c, E_NOPATH); return ~0ull; }
    Obj *o = obj_new(T_EVENT);
    o->manual = true;
    o->signaled = false;
    return h_add(o);
}
API(FindNextChangeNotification) { return h_get(c, A(0), T_EVENT) ? 1 : 0; }
API(FindCloseChangeNotification) { return h_close(A(0)) ? 1 : fail(c, E_HANDLE); }
API(ReadDirectoryChangesW) {
    /* Non-blocking/overlapped directory watcher: fail cleanly if invalid handle, else pend or report 0 */
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0;
    if (A(6)) { /* OVERLAPPED: leave pending */
        set_err(c, 997); /* ERROR_IO_PENDING */
        return 0;
    }
    return fail(c, E_UNSUP);
}
API(RegisterApplicationRestart) { (void)c; return 0; }
API(UnregisterApplicationRestart) { (void)c; return 0; }
API(GetApplicationRestartSettings) { (void)c; return 0x80070490u; } /* HRESULT_FROM_WIN32(ERROR_NOT_FOUND) */
API(FindFirstStreamW) { set_err(c, 38); return ~0ull; } /* ERROR_HANDLE_EOF: no alternate data streams on POSIX FS */
API(FindNextStreamW) { set_err(c, 38); return 0; }

/* ---- dbghelp.dll: ImageNtHeader ---- */
API(ImageNtHeader) {
    const u8 *base = P(u8, 0);
    if (!base || base[0] != 'M' || base[1] != 'Z') return 0;
    u32 pe = 0; memcpy(&pe, base + 0x3c, 4);
    if (pe > 0x100000 || memcmp(base + pe, "PE\0\0", 4) != 0) return 0;
    return (u64)(base + pe);
}

/* ---- sensapi.dll ---- */
API(IsNetworkAlive) {
    u32 *flags = P(u32, 0);
    if (!flags) return fail(c, E_PARAM);
    *flags = 0;
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) == 0 && ifa) {
        for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
            if ((p->ifa_flags & IFF_UP) && !(p->ifa_flags & IFF_LOOPBACK) && p->ifa_addr &&
                (p->ifa_addr->sa_family == AF_INET || p->ifa_addr->sa_family == AF_INET6)) {
                *flags = 1; /* NETWORK_ALIVE_LAN */
                break;
            }
        }
        freeifaddrs(ifa);
    }
    return *flags != 0;
}
API(IsDestinationReachableW) {
    if (A(1)) memset(P(u8, 1), 0, 16);
    u32 fl = 0;
    struct ifaddrs *ifa = NULL;
    if (getifaddrs(&ifa) == 0 && ifa) {
        for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
            if ((p->ifa_flags & IFF_UP) && !(p->ifa_flags & IFF_LOOPBACK)) { fl = 1; break; }
        }
        freeifaddrs(ifa);
    }
    return fl;
}

/* ---- wininet.dll: InternetCrackUrlW ---- */
API(InternetCrackUrlW) {
    const u16 *url = P(u16, 0);
    u32 len = U(1);
    u8 *uc = P(u8, 3);
    if (!url || !uc) return fail(c, E_PARAM);
    size_t ulen = len ? len : len16(url);
    /* Parse scheme://[user[:pass]@]host[:port][/path[?extra]] */
    const u16 *p = url, *end = url + ulen;
    const u16 *colon = NULL;
    for (const u16 *q = p; q + 2 < end; q++) {
        if (q[0] == ':' && q[1] == '/' && q[2] == '/') { colon = q; break; }
    }
    const u16 *sch_p = p; size_t sch_n = colon ? (size_t)(colon - p) : 0;
    u32 scheme_id = 0;
    if (sch_n == 4 && !cmp16(sch_p, 4, u"http", 4, true)) scheme_id = 3;
    else if (sch_n == 5 && !cmp16(sch_p, 5, u"https", 5, true)) scheme_id = 4;
    else if (sch_n == 3 && !cmp16(sch_p, 3, u"ftp", 3, true)) scheme_id = 1;
    else if (sch_n == 4 && !cmp16(sch_p, 4, u"file", 4, true)) scheme_id = 2;
    p = colon ? colon + 3 : p;
    const u16 *slash = p;
    while (slash < end && *slash != '/' && *slash != '?' && *slash != '#') slash++;
    const u16 *host_p = p, *host_end = slash;
    u16 port = (scheme_id == 4) ? 443 : (scheme_id == 3) ? 80 : (scheme_id == 1) ? 21 : 0;
    for (const u16 *q = host_p; q < host_end; q++) {
        if (*q == ':') {
            u32 pv = 0;
            for (const u16 *d = q + 1; d < host_end && *d >= '0' && *d <= '9'; d++) pv = pv * 10 + (u32)(*d - '0');
            if (pv) port = (u16)pv;
            host_end = q;
            break;
        }
    }
    const u16 *path_p = slash, *extra_p = slash;
    while (extra_p < end && *extra_p != '?' && *extra_p != '#') extra_p++;
    /* URL_COMPONENTSW x64 offsets:
     * 0: dwStructSize(4)
     * 8: lpszScheme(8), 16: dwSchemeLength(4), 20: nScheme(4)
     * 24: lpszHostName(8), 32: dwHostNameLength(4), 36: nPort(2)
     * 40: lpszUserName(8), 48: dwUserNameLength(4)
     * 56: lpszPassword(8), 64: dwPasswordLength(4)
     * 72: lpszUrlPath(8), 80: dwUrlPathLength(4)
     * 88: lpszExtraInfo(8), 96: dwExtraInfoLength(4) */
    #define UC_SET(off_p, off_l, src, srclen) do { \
        u64 _dp = 0; u32 _dl = 0; memcpy(&_dp, uc + (off_p), 8); memcpy(&_dl, uc + (off_l), 4); \
        if (_dp && _dl) { u32 _c = (srclen) < _dl - 1 ? (u32)(srclen) : _dl - 1; if (_c) memcpy((u16 *)_dp, (src), _c * 2); ((u16 *)_dp)[_c] = 0; memcpy(uc + (off_l), &_c, 4); } \
        else if (_dl) { u64 _sp = (u64)(src); u32 _c = (u32)(srclen); memcpy(uc + (off_p), &_sp, 8); memcpy(uc + (off_l), &_c, 4); } \
    } while (0)
    UC_SET(8, 16, sch_p, sch_n);
    memcpy(uc + 20, &scheme_id, 4);
    UC_SET(24, 32, host_p, (size_t)(host_end - host_p));
    memcpy(uc + 36, &port, 2);
    UC_SET(40, 48, url, 0);
    UC_SET(56, 64, url, 0);
    UC_SET(72, 80, path_p, (size_t)(extra_p - path_p));
    UC_SET(88, 96, extra_p, (size_t)(end - extra_p));
    #undef UC_SET
    return 1;
}

/* ---- shlwapi.dll ---- */
API(StrCmpLogicalW) {
    const u16 *a = P(u16, 0), *b = P(u16, 1);
    if (!a || !b) return a ? 1 : b ? (u64)-1 : 0;
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            u64 na = 0, nb = 0;
            size_t za = 0, zb = 0;
            while (*a == '0') { a++; za++; }
            while (*b == '0') { b++; zb++; }
            while (*a >= '0' && *a <= '9') { na = na * 10 + (u64)(*a - '0'); a++; }
            while (*b >= '0' && *b <= '9') { nb = nb * 10 + (u64)(*b - '0'); b++; }
            if (na != nb) return na < nb ? (u64)-1 : 1;
            if (za != zb) return za < zb ? 1 : (u64)-1;
        } else {
            u16 ca = (*a >= 'A' && *a <= 'Z') ? *a + 32 : *a;
            u16 cb = (*b >= 'A' && *b <= 'Z') ? *b + 32 : *b;
            if (ca != cb) return ca < cb ? (u64)-1 : 1;
            a++; b++;
        }
    }
    return *a ? 1 : *b ? (u64)-1 : 0;
}
API(StrStrW) {
    const u16 *a = P(u16, 0), *b = P(u16, 1);
    if (!a || !b) return 0;
    size_t n = len16(b), m = len16(a);
    if (!n) return (u64)a;
    for (size_t i = 0; i + n <= m; i++)
        if (!memcmp(a + i, b, n * 2)) return (u64)(a + i);
    return 0;
}
API(StrStrIA) {
    const char *a = P(char, 0), *b = P(char, 1);
    if (!a || !b) return 0;
    return (u64)strcasestr(a, b);
}
API(StrChrW) {
    const u16 *s = P(u16, 0); u16 ch = (u16)U(1);
    if (!s) return 0;
    for (; *s; s++) if (*s == ch) return (u64)s;
    return 0;
}
API(StrRChrW) {
    const u16 *s = P(u16, 0), *end = P(u16, 1); u16 ch = (u16)U(2);
    if (!s) return 0;
    const u16 *hit = NULL;
    for (; *s && (!end || s < end); s++) if (*s == ch) hit = s;
    return (u64)hit;
}
API(StrTrimW) {
    u16 *s = P(u16, 0); const u16 *trim = P(u16, 1);
    if (!s || !trim) return 0;
    u16 *p = s;
    while (*p) {
        bool m = false; for (const u16 *t = trim; *t; t++) if (*t == *p) { m = true; break; }
        if (!m) break;
        p++;
    }
    bool changed = (p != s);
    size_t n = len16(p);
    if (changed) memmove(s, p, (n + 1) * 2);
    while (n) {
        bool m = false; for (const u16 *t = trim; *t; t++) if (*t == s[n - 1]) { m = true; break; }
        if (!m) break;
        s[--n] = 0; changed = true;
    }
    return changed;
}
API(StrTrimA) {
    char *s = P(char, 0); const char *trim = P(char, 1);
    if (!s || !trim) return 0;
    char *p = s;
    while (*p && strchr(trim, *p)) p++;
    bool changed = (p != s);
    size_t n = strlen(p);
    if (changed) memmove(s, p, n + 1);
    while (n && strchr(trim, s[n - 1])) { s[--n] = 0; changed = true; }
    return changed;
}
API(StrCatBuffW) {
    u16 *dst = P(u16, 0); const u16 *src = P(u16, 1); i32 max = I(2);
    if (!dst || !src || max <= 0) return A(0);
    size_t dl = len16(dst), sl = len16(src);
    if ((i32)dl < max - 1) {
        size_t avail = (size_t)(max - 1) - dl;
        size_t cp = sl < avail ? sl : avail;
        memcpy(dst + dl, src, cp * 2);
        dst[dl + cp] = 0;
    }
    return A(0);
}
API(StrFormatByteSizeW) {
    u64 n = A(0); u64 out = A(1); u32 cap = U(2);
    if (!out || !cap) return 0;
    char buf[64];
    if (n < 1024) snprintf(buf, sizeof buf, "%llu bytes", (unsigned long long)n);
    else if (n < (1024ULL << 10)) snprintf(buf, sizeof buf, "%.1f KB", (double)n / 1024.0);
    else if (n < (1024ULL << 20)) snprintf(buf, sizeof buf, "%.2f MB", (double)n / (1024.0 * 1024.0));
    else snprintf(buf, sizeof buf, "%.2f GB", (double)n / (1024.0 * 1024.0 * 1024.0));
    str_cut(true, out, cap, buf);
    return out;
}
API(StrRetToBufW) {
    const u8 *sr = P(u8, 0); u64 out = A(2); u32 cap = U(3);
    if (!sr || !out || !cap) return 0x80070057u;
    u32 type = 0; memcpy(&type, sr, 4);
    if (type == 0) { /* STRRET_WSTR */
        u64 p = 0; memcpy(&p, sr + 8, 8);
        if (p) { str_cut(true, out, cap, str_in(c, true, p)); free((void *)p); return 0; }
    } else if (type == 2) { /* STRRET_CSTR */
        str_cut(true, out, cap, (const char *)(sr + 8));
        return 0;
    }
    *(u16 *)out = 0;
    return 0;
}
API(PathUnquoteSpacesW) {
    u16 *s = P(u16, 0);
    if (!s) return 0;
    size_t n = len16(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        memmove(s, s + 1, (n - 2) * 2);
        s[n - 2] = 0;
        return 1;
    }
    return 0;
}
API(PathQuoteSpacesW) {
    u16 *s = P(u16, 0);
    if (!s) return 0;
    bool has_sp = false;
    size_t n = len16(s);
    for (size_t i = 0; i < n; i++) if (s[i] == ' ') { has_sp = true; break; }
    if (!has_sp || (n >= 2 && s[0] == '"' && s[n - 1] == '"')) return 0;
    memmove(s + 1, s, n * 2);
    s[0] = '"'; s[n + 1] = '"'; s[n + 2] = 0;
    return 1;
}
API(PathIsUNCW) { const u16 *s = P(u16, 0); return s && s[0] == '\\' && s[1] == '\\'; }
API(PathIsNetworkPathW) { return api_PathIsUNCW(c); }
API(PathIsRootW) {
    const u16 *s = P(u16, 0);
    if (!s || !*s) return 0;
    if ((s[0] == '\\' || s[0] == '/') && s[1] == 0) return 1;
    if (s[0] && s[1] == ':' && (s[2] == '\\' || s[2] == '/') && s[3] == 0) return 1;
    return 0;
}
API(PathIsDirectoryW) {
    char *hp = host_path(c, str_in(c, true, A(0))); struct stat st;
    return (hp && !stat(hp, &st) && S_ISDIR(st.st_mode)) ? 16 : 0;
}
API(PathGetDriveNumberW) {
    const u16 *s = P(u16, 0);
    if (!s || !s[0] || s[1] != ':') return (u64)-1;
    u16 ch = s[0];
    if (ch >= 'a' && ch <= 'z') return (u64)(ch - 'a');
    if (ch >= 'A' && ch <= 'Z') return (u64)(ch - 'A');
    return (u64)-1;
}
API(PathStripToRootW) {
    u16 *s = P(u16, 0);
    if (!s) return 0;
    if (s[0] && s[1] == ':') { if (s[2] == '\\' || s[2] == '/') { s[3] = 0; return 1; } s[2] = 0; return 1; }
    if (s[0] == '\\' && s[1] == '\\') {
        u16 *p = s + 2; while (*p && *p != '\\') p++;
        if (*p == '\\') { p++; while (*p && *p != '\\') p++; *p = 0; return 1; }
    }
    if (s[0] == '\\') { s[1] = 0; return 1; }
    return 0;
}
API(PathCanonicalizeW) {
    u16 *dst = P(u16, 0); const u16 *src = P(u16, 1);
    if (!dst || !src) return 0;
    char *in = str_in(c, true, A(1));
    char out[260] = "";
    char *parts[128]; int np = 0;
    char *dup = strdup(in);
    char prefix[8] = "";
    char *p = dup;
    if (p[0] && p[1] == ':') { prefix[0] = p[0]; prefix[1] = ':'; prefix[2] = (p[2] == '\\' || p[2] == '/') ? '\\' : 0; p += prefix[2] ? 3 : 2; }
    else if (p[0] == '\\' && p[1] == '\\') { strcpy(prefix, "\\\\"); p += 2; }
    else if (p[0] == '\\' || p[0] == '/') { strcpy(prefix, "\\"); p++; }
    while (*p) {
        while (*p == '\\' || *p == '/') p++;
        if (!*p) break;
        char *seg = p;
        while (*p && *p != '\\' && *p != '/') p++;
        if (*p) *p++ = 0;
        if (!strcmp(seg, ".")) continue;
        if (!strcmp(seg, "..")) { if (np > 0 && strcmp(parts[np - 1], "..")) np--; else if (!prefix[0]) parts[np++] = seg; }
        else if (np < 128) parts[np++] = seg;
    }
    size_t pos = (size_t)snprintf(out, sizeof out, "%s", prefix);
    for (int i = 0; i < np && pos + 2 < sizeof out; i++) {
        if (i) out[pos++] = '\\';
        pos += (size_t)snprintf(out + pos, sizeof out - pos, "%s", parts[i]);
    }
    free(dup);
    str_cut(true, A(0), 260, out);
    return 1;
}
API(PathCommonPrefixW) {
    char *a = str_in(c, true, A(0)), *b = str_in(c, true, A(1));
    u64 out = A(2);
    if (!a || !b) return 0;
    size_t last = 0, i = 0;
    while (a[i] && b[i] && tolower((u8)a[i]) == tolower((u8)b[i])) {
        if (a[i] == '\\' || a[i] == '/') last = i;
        i++;
    }
    if ((!a[i] || a[i] == '\\') && (!b[i] || b[i] == '\\')) last = i;
    if (last == 2 && a[1] == ':') last = 3;
    if (out) {
        char buf[260];
        size_t n = last < 259 ? last : 259;
        memcpy(buf, a, n); buf[n] = 0;
        str_cut(true, out, 260, buf);
    }
    return last;
}
API(PathIsPrefixW) {
    char *pre = str_in(c, true, A(0)), *path = str_in(c, true, A(1));
    if (!pre || !path) return 0;
    size_t n = strlen(pre);
    if (n && pre[n - 1] == '\\') n--;
    return !strncasecmp(pre, path, n) && (path[n] == 0 || path[n] == '\\' || path[n] == '/');
}
API(PathRelativePathToW) {
    char *from = str_in(c, true, A(1)), *to = str_in(c, true, A(3));
    if (!A(0) || !from || !to) return 0;
    if ((from[0] && from[1] == ':') && (to[0] && to[1] == ':') && tolower((u8)from[0]) != tolower((u8)to[0]))
        return 0;
    char fdir[260]; snprintf(fdir, sizeof fdir, "%s", from);
    if (!(U(2) & FA_DIR)) { char *sl = strrchr(fdir, '\\'); if (sl) *sl = 0; }
    size_t ci = 0, last = 0;
    while (fdir[ci] && to[ci] && tolower((u8)fdir[ci]) == tolower((u8)to[ci])) {
        if (fdir[ci] == '\\') last = ci;
        ci++;
    }
    if ((!fdir[ci] || fdir[ci] == '\\') && (!to[ci] || to[ci] == '\\')) last = ci;
    char out[260] = "";
    const char *fp = fdir + last;
    if (*fp == '\\') fp++;
    if (!*fp) strcpy(out, ".");
    while (*fp) {
        if (out[0]) strcat(out, "\\");
        strcat(out, "..");
        while (*fp && *fp != '\\') fp++;
        if (*fp == '\\') fp++;
    }
    const char *tp = to + last;
    if (*tp == '\\') tp++;
    if (*tp) {
        if (out[0]) strcat(out, "\\");
        strncat(out, tp, sizeof out - strlen(out) - 1);
    }
    str_cut(true, A(0), 260, out);
    return 1;
}
API(PathUnExpandEnvStringsW) {
    char *in = str_in(c, true, A(0));
    u64 out = A(1); u32 cap = U(2);
    if (!in || !out || !cap) return 0;
    str_cut(true, out, cap, in);
    return 0;
}
static bool glob_match_ci(const u16 *s, const u16 *p) {
    while (*p) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p) return true;
            for (; *s; s++) if (glob_match_ci(s, p)) return true;
            return false;
        } else if (*p == '?') {
            if (!*s) return false;
            s++; p++;
        } else {
            u16 ca = (*s >= 'A' && *s <= 'Z') ? *s + 32 : *s;
            u16 cb = (*p >= 'A' && *p <= 'Z') ? *p + 32 : *p;
            if (ca != cb) return false;
            s++; p++;
        }
    }
    return *s == 0;
}
API(PathMatchSpecW) {
    const u16 *file = P(u16, 0), *spec = P(u16, 1);
    if (!file || !spec) return 0;
    const u16 *p = spec;
    while (*p) {
        while (*p == ';' || *p == ' ') p++;
        if (!*p) break;
        const u16 *e = p;
        while (*e && *e != ';') e++;
        size_t n = (size_t)(e - p);
        u16 pat[260];
        if (n >= 260) n = 259;
        memcpy(pat, p, n * 2); pat[n] = 0;
        if (glob_match_ci(file, pat)) return 1;
        p = e;
    }
    return 0;
}
API(PathCompactPathExW) {
    u64 out = A(0); char *src = str_in(c, true, A(1)); u32 max = U(2);
    if (!out || !src || !max) return 0;
    size_t n = strlen(src);
    if (n < max) { str_cut(true, out, max, src); return 1; }
    char buf[260];
    if (max <= 4) { snprintf(buf, sizeof buf, "%.*s", (int)(max - 1), src); }
    else {
        size_t keep = max - 4;
        size_t head = keep / 2, tail = keep - head;
        snprintf(buf, sizeof buf, "%.*s...%s", (int)head, src, src + (n - tail));
    }
    str_cut(true, out, max, buf);
    return 1;
}
API(UrlUnescapeW) {
    u16 *url = P(u16, 0), *out = P(u16, 1);
    u32 *cap = P(u32, 2); u32 fl = U(3);
    if (!url) return 0x80070057u;
    bool inplace = (fl & 0x00100000u) != 0;
    u16 *dst = inplace ? url : out;
    u32 max = inplace ? (u32)len16(url) + 1 : (cap ? *cap : 0);
    if (!dst || !max) return 0x80070057u;
    u32 oi = 0;
    for (const u16 *p = url; *p && oi + 1 < max; ) {
        if (*p == '%' && isxdigit((u8)p[1]) && isxdigit((u8)p[2])) {
            auto int h1 = p[1] >= 'a' ? p[1] - 'a' + 10 : p[1] >= 'A' ? p[1] - 'A' + 10 : p[1] - '0';
            auto int h2 = p[2] >= 'a' ? p[2] - 'a' + 10 : p[2] >= 'A' ? p[2] - 'A' + 10 : p[2] - '0';
            dst[oi++] = (u16)((h1 << 4) | h2);
            p += 3;
        } else dst[oi++] = *p++;
    }
    dst[oi] = 0;
    if (cap && !inplace) *cap = oi;
    return 0;
}
API(UrlEscapeW) {
    const u16 *url = P(u16, 0); u16 *out = P(u16, 1); u32 *cap = P(u32, 2);
    if (!url || !out || !cap || !*cap) return 0x80070057u;
    u32 oi = 0, max = *cap;
    for (const u16 *p = url; *p; p++) {
        u16 ch = *p;
        bool safe = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
                    ch == '-' || ch == '_' || ch == '.' || ch == '/' || ch == ':' || ch == '~';
        if (safe) {
            if (oi + 1 >= max) return 0x8000000Au;
            out[oi++] = ch;
        } else {
            if (oi + 3 >= max) return 0x8000000Au;
            static const char hx[] = "0123456789ABCDEF";
            out[oi++] = '%'; out[oi++] = (u16)hx[(ch >> 4) & 15]; out[oi++] = (u16)hx[ch & 15];
        }
    }
    out[oi] = 0; *cap = oi;
    return 0;
}
API(PathCreateFromUrlW) {
    char *url = str_in(c, true, A(0)); u64 out = A(1); u32 *cap = P(u32, 2);
    if (!url || !out || !cap || !*cap) return 0x80070057u;
    if (strncasecmp(url, "file://", 7) != 0) return 0x80070057u;
    const char *p = url + 7;
    if (*p == '/') p++;
    char buf[512]; size_t oi = 0;
    for (; *p && oi + 1 < sizeof buf; p++) {
        if (*p == '%' && isxdigit((u8)p[1]) && isxdigit((u8)p[2])) {
            int h1 = p[1] >= 'a' ? p[1] - 'a' + 10 : p[1] >= 'A' ? p[1] - 'A' + 10 : p[1] - '0';
            int h2 = p[2] >= 'a' ? p[2] - 'a' + 10 : p[2] >= 'A' ? p[2] - 'A' + 10 : p[2] - '0';
            buf[oi++] = (char)((h1 << 4) | h2); p += 2;
        } else buf[oi++] = (*p == '/') ? '\\' : *p;
    }
    buf[oi] = 0;
    str_cut(true, out, *cap, buf);
    *cap = (u32)oi;
    return 0;
}
/* HLS color conversion (Windows shlwapi scale: 0..240) */
API(ColorRGBToHLS) {
    u32 rgb = U(0);
    double r = (rgb & 255) / 255.0, g = ((rgb >> 8) & 255) / 255.0, b = ((rgb >> 16) & 255) / 255.0;
    double mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    double mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    double l = (mx + mn) * 0.5, s = 0, h = 160.0 / 240.0;
    if (mx != mn) {
        double d = mx - mn;
        s = l <= 0.5 ? d / (mx + mn) : d / (2.0 - mx - mn);
        if (mx == r) h = (g - b) / d + (g < b ? 6.0 : 0.0);
        else if (mx == g) h = (b - r) / d + 2.0;
        else h = (r - g) / d + 4.0;
        h /= 6.0;
    }
    PUT(u16, 1, (u16)(h * 240.0 + 0.5));
    PUT(u16, 2, (u16)(l * 240.0 + 0.5));
    PUT(u16, 3, (u16)(s * 240.0 + 0.5));
    return 0;
}
static double hls_q(double m1, double m2, double h) {
    if (h < 0) h += 1.0; else if (h > 1.0) h -= 1.0;
    if (h * 6.0 < 1.0) return m1 + (m2 - m1) * h * 6.0;
    if (h * 2.0 < 1.0) return m2;
    if (h * 3.0 < 2.0) return m1 + (m2 - m1) * (2.0 / 3.0 - h) * 6.0;
    return m1;
}
static u32 hls_to_rgb(u16 h, u16 l, u16 s) {
    double lf = l / 240.0, sf = s / 240.0, hf = h / 240.0;
    double r, g, b;
    if (s == 0) { r = g = b = lf; }
    else {
        double m2 = lf <= 0.5 ? lf * (1.0 + sf) : lf + sf - lf * sf;
        double m1 = 2.0 * lf - m2;
        r = hls_q(m1, m2, hf + 1.0 / 3.0);
        g = hls_q(m1, m2, hf);
        b = hls_q(m1, m2, hf - 1.0 / 3.0);
    }
    u32 ri = (u32)(r * 255.0 + 0.5), gi = (u32)(g * 255.0 + 0.5), bi = (u32)(b * 255.0 + 0.5);
    return (ri & 255) | ((gi & 255) << 8) | ((bi & 255) << 16);
}
API(ColorHLSToRGB) { return hls_to_rgb((u16)U(0), (u16)U(1), (u16)U(2)); }
API(ColorAdjustLuma) {
    u32 rgb = U(0); i32 n = I(1); bool fScale = U(2) != 0;
    double r = (rgb & 255) / 255.0, g = ((rgb >> 8) & 255) / 255.0, b = ((rgb >> 16) & 255) / 255.0;
    double mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    double mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    double l = (mx + mn) * 0.5, s = 0, h = 160.0 / 240.0;
    if (mx != mn) {
        double d = mx - mn;
        s = l <= 0.5 ? d / (mx + mn) : d / (2.0 - mx - mn);
        if (mx == r) h = (g - b) / d + (g < b ? 6.0 : 0.0);
        else if (mx == g) h = (b - r) / d + 2.0;
        else h = (r - g) / d + 4.0;
        h /= 6.0;
    }
    double lv = l * 240.0;
    if (fScale) lv = n > 0 ? lv + (240.0 - lv) * (n / 1000.0) : lv + lv * (n / 1000.0);
    else lv += n;
    if (lv < 0) lv = 0; if (lv > 240) lv = 240;
    return hls_to_rgb((u16)(h * 240.0 + 0.5), (u16)(lv + 0.5), (u16)(s * 240.0 + 0.5));
}
API(AssocQueryStringW) { (void)c; return 0x80070483u; } /* ERROR_NO_ASSOCIATION */
API(SHAutoComplete) { (void)c; return 0; }

/* ---- ole32.dll & shell32.dll additions ---- */
API(CLSIDFromProgID) { (void)c; return 0x800401F3u; } /* CO_E_CLASSSTRING */
API(DoDragDrop) { PUT(u32, 3, 0); return 0x00040101u; } /* DRAGDROP_S_CANCEL */

API(SHCreateDirectoryExW) {
    char *hp = host_path(c, str_in(c, true, A(1)));
    if (!hp) return E_PARAM;
    char buf[PATH_MAX];
    snprintf(buf, sizeof buf, "%s", hp);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(buf, 0755); *p = '/'; }
    }
    if (mkdir(buf, 0755) && errno != EEXIST) return (u32)err_of(errno);
    return 0;
}

/* Simple PIDL encoding: 2-byte length + UTF-8 path + NUL + 2-byte zero terminator */
static u8 *pidl_from_winpath(const char *winpath) {
    size_t sl = strlen(winpath);
    u16 cb = (u16)(2 + sl + 1);
    u8 *p = need(calloc(1, (size_t)cb + 2));
    memcpy(p, &cb, 2);
    memcpy(p + 2, winpath, sl + 1);
    return p;
}
static const char *pidl_to_winpath(const u8 *pidl) {
    if (!pidl) return NULL;
    u16 cb = 0; memcpy(&cb, pidl, 2);
    if (cb < 3) return "";
    return (const char *)(pidl + 2);
}

API(SHParseDisplayName) {
    char *name = str_in(c, true, A(0));
    if (!name || !A(2)) return 0x80070057u;
    *P(u64, 2) = (u64)pidl_from_winpath(name);
    if (A(4)) *P(u32, 4) = U(3);
    return 0;
}
API(SHGetPathFromIDListW) {
    const char *wp = pidl_to_winpath(P(u8, 0));
    if (!wp || !A(1)) return 0;
    str_cut(true, A(1), 260, wp);
    return 1;
}
API(SHGetSpecialFolderLocation) {
    u32 csidl = U(1);
    if (!A(2)) return 0x80070057u;
    u16 wbuf[260] = {0};
    folder_path(c, true, csidl, (u64)wbuf);
    char *wp = str_in(c, true, (u64)wbuf);
    *P(u64, 2) = (u64)pidl_from_winpath(wp ? wp : "C:\\");
    return 0;
}
API(SHGetFileInfoW) {
    u64 path_or_pidl = A(0); u32 attr = U(1); u8 *sfi = P(u8, 2); u32 cb = U(3); u32 flags = U(4);
    if (!sfi || cb < 16) return 0;
    memset(sfi, 0, cb);
    const char *winp = (flags & 0x08) ? pidl_to_winpath((const u8 *)path_or_pidl) : (path_or_pidl ? str_in(c, true, path_or_pidl) : "");
    if (!winp) winp = "";
    char *hp = (flags & 0x10) ? NULL : host_path(c, winp);
    struct stat st;
    bool exists = hp && !stat(hp, &st);
    if (flags & 0x100) { /* SHGFI_ICON */
        u64 ico = icon_new();
        memcpy(sfi, &ico, 8);
    }
    if (flags & 0x200) { /* SHGFI_DISPLAYNAME: offset 16 */
        const char *bn = strrchr(winp, '\\'); bn = bn ? bn + 1 : winp;
        str_cut(true, (u64)(sfi + 16), 260, *bn ? bn : winp);
    }
    if (flags & 0x400) { /* SHGFI_TYPENAME: offset 536 */
        bool isdir = (flags & 0x10) ? (attr & FA_DIR) != 0 : (exists && S_ISDIR(st.st_mode));
        str_cut(true, (u64)(sfi + 536), 80, isdir ? "File folder" : "File");
    }
    if (flags & 0x800) { /* SHGFI_ATTRIBUTES: offset 12 */
        u32 a = 0x40000000u; /* SFGAO_FILESYSTEM */
        if ((exists && S_ISDIR(st.st_mode)) || (attr & FA_DIR)) a |= 0x20000000u; /* SFGAO_FOLDER */
        memcpy(sfi + 12, &a, 4);
    }
    if (flags & 0x4000) return 1; /* SHGFI_SYSICONINDEX: non-zero imagelist handle */
    return 1;
}
API(SHGetDataFromIDListW) { (void)c; return 0x80004001u; } /* E_NOTIMPL */
API(SHGetDesktopFolder) { (void)c; PUT(u64, 0, 0); return 0x80004001u; } /* E_NOTIMPL */
API(SHAddToRecentDocs) { (void)c; return 0; }
API(SHOpenFolderAndSelectItems) { (void)c; return 0; }
API(SHChangeNotify) { (void)c; return 0; }
API(SHBrowseForFolderW) { (void)c; return 0; } /* cancelled in headless mode */
API(ExtractIconExW) {
    /* Return 0 icons unless asked for count or handle */
    u32 n = U(4);
    if (I(1) == -1) return 1;
    if (A(2) && n) *P(u64, 2) = icon_new();
    if (A(3) && n) *P(u64, 3) = icon_new();
    return n ? 1 : 0;
}

static bool rm_rf_host(const char *path) {
    struct stat st;
    if (lstat(path, &st)) return false;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            for (struct dirent *e; (e = readdir(d)); ) {
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
                char sub[PATH_MAX];
                snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
                rm_rf_host(sub);
            }
            closedir(d);
        }
        return rmdir(path) == 0;
    }
    return unlink(path) == 0;
}

API(SHFileOperationW) {
    const u8 *op = P(u8, 0);
    if (!op) return E_PARAM;
    u32 func = 0; u64 pfrom = 0, pto = 0;
    memcpy(&func, op + 8, 4);
    memcpy(&pfrom, op + 16, 8);
    memcpy(&pto, op + 24, 8);
    if (!pfrom) return E_PARAM;
    const u16 *src = (const u16 *)pfrom;
    const u16 *dst = (const u16 *)pto;
    while (*src) {
        char *sh = host_path(c, str_in(c, true, (u64)src));
        if (func == 3) { /* FO_DELETE */
            if (!sh || !rm_rf_host(sh)) return 2;
        } else if (func == 1 || func == 4) { /* FO_MOVE / FO_RENAME */
            if (!dst || !*dst) return E_PARAM;
            char *dh = host_path(c, str_in(c, true, (u64)dst));
            if (!sh || !dh || rename(sh, dh)) return 2;
        }
        src += len16(src) + 1;
        if (dst && *dst) dst += len16(dst) + 1;
    }
    return 0;
}

/* ---- SList (kernel32.dll) ---- */
static pthread_mutex_t g_slist_mu = PTHREAD_MUTEX_INITIALIZER;
API(InterlockedPushEntrySList) {
    u64 *head = P(u64, 0), *ent = P(u64, 1);
    if (!head || !ent) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u64 old = head[0];
    ent[0] = old;
    head[0] = (u64)ent;
    head[1]++;
    pthread_mutex_unlock(&g_slist_mu);
    return old;
}
API(InterlockedPopEntrySList) {
    u64 *head = P(u64, 0);
    if (!head) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u64 first = head[0];
    if (first) { head[0] = *(u64 *)first; if (head[1]) head[1]--; }
    pthread_mutex_unlock(&g_slist_mu);
    return first;
}
API(InterlockedFlushSList) {
    u64 *head = P(u64, 0);
    if (!head) return 0;
    pthread_mutex_lock(&g_slist_mu);
    u64 first = head[0];
    head[0] = 0; head[1] = 0;
    pthread_mutex_unlock(&g_slist_mu);
    return first;
}
API(QueryDepthSList) { u64 *head = P(u64, 0); return head ? (u16)head[1] : 0; }

/* ---- Additional kernel32 / advapi32 APIs for 7-Zip File Manager & PuTTY ---- */
API(GetLargePageMinimum) { return 2u << 20; }
API(GlobalMemoryStatus) {
    u8 *ms = P(u8, 0);
    if (!ms) return 0;
    memset(ms, 0, 56);
    u32 sz = 56, load = 25; u64 tot = 8ULL << 30, avail = 4ULL << 30;
    memcpy(ms, &sz, 4); memcpy(ms + 4, &load, 4);
    memcpy(ms + 8, &tot, 8); memcpy(ms + 16, &avail, 8);
    memcpy(ms + 24, &tot, 8); memcpy(ms + 32, &avail, 8);
    memcpy(ms + 40, &tot, 8); memcpy(ms + 48, &avail, 8);
    return 0;
}
API(GetLogicalDriveStringsW) {
    u32 cap = U(0); u64 dst = A(1);
    static const u16 drv[] = {67, 58, 92, 0, 90, 58, 92, 0, 0};
    u32 need_n = 8;
    if (!dst || cap <= need_n) return need_n;
    memcpy((void *)dst, drv, sizeof drv);
    return need_n;
}
API(GetDiskFreeSpaceW) {
    PUT(u32, 1, 8);        /* sectors per cluster */
    PUT(u32, 2, 512);      /* bytes per sector */
    PUT(u32, 3, 1000000);  /* free clusters */
    PUT(u32, 4, 2000000);  /* total clusters */
    return 1;
}
API(GetCompressedFileSizeW) {
    char *hp = host_path(c, str_in(c, true, A(0)));
    struct stat st;
    if (!hp || stat(hp, &st)) { set_err(c, E_NOFILE); return 0xFFFFFFFFu; }
    if (A(1)) *P(u32, 1) = (u32)((u64)st.st_size >> 32);
    set_err(c, 0);
    return (u32)st.st_size;
}
API(FileTimeToDosDateTime) {
    const u32 *ft = P(u32, 0);
    if (!ft) return fail(c, E_PARAM);
    u64 v = (u64)ft[0] | ((u64)ft[1] << 32);
    time_t sec = (time_t)((i64)(v - EPOCH_DIFF) / 10000000LL);
    struct tm tm; localtime_r(&sec, &tm);
    int yr = tm.tm_year + 1900 - 1980; if (yr < 0) yr = 0; if (yr > 127) yr = 127;
    u16 date = (u16)((yr << 9) | ((tm.tm_mon + 1) << 5) | tm.tm_mday);
    u16 tim  = (u16)((tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec / 2));
    PUT(u16, 1, date); PUT(u16, 2, tim);
    return 1;
}
API(MoveFileWithProgressW) {
    char *src = host_path(c, str_in(c, true, A(0)));
    char *dst = host_path(c, str_in(c, true, A(1)));
    if (!src || !dst) return fail(c, E_PARAM);
    if (rename(src, dst)) return fail_errno(c);
    return 1;
}
API(GetCommState) { return fail(c, E_HANDLE); }
API(SetCommState) { return fail(c, E_HANDLE); }
API(SetCommTimeouts) { return fail(c, E_HANDLE); }
API(SetCommBreak) { return fail(c, E_HANDLE); }
API(ClearCommBreak) { return fail(c, E_HANDLE); }

/* LSA & File Security (advapi32.dll) */
API(LsaOpenPolicy) { PUT(u64, 3, 0x08000001u); return 0; }
API(LsaAddAccountRights) { return 0xC0000022u; } /* STATUS_ACCESS_DENIED */
API(LsaClose) { return 0; }
API(LookupAccountNameW) { return fail(c, 1332); } /* ERROR_NONE_MAPPED */
API(GetFileSecurityW) { return fail(c, E_UNSUP); }
API(SetFileSecurityW) { return fail(c, E_UNSUP); }

/* ---- MSVCRT C++ runtime helpers (for 7-Zip File Manager & VC++ apps) ---- */
API(__dllonexit) {
    u64 fn = A(0); u64 *pbeg = P(u64, 1), *pend = P(u64, 2);
    if (!fn || !pbeg || !pend) return 0;
    size_t n = (*pbeg && *pend >= *pbeg) ? (size_t)((*pend - *pbeg) / 8) : 0;
    u64 *arr = need(realloc((void *)*pbeg, (n + 1) * 8));
    arr[n] = fn;
    *pbeg = (u64)arr;
    *pend = (u64)(arr + n + 1);
    return fn;
}
static u64 api_cxx_terminate(Cpu *c) { return api_terminate(c); }
SECT const ApiDef def_cxx_terminate = {"?terminate@@YAXXZ", api_cxx_terminate};
static u64 api_type_info_dtor(Cpu *c) { (void)c; return 0; }
SECT const ApiDef def_type_info_dtor = {"??1type_info@@UEAA@XZ", api_type_info_dtor};
API(_CxxThrowException) {
    u64 args[4] = {0x19930520u, A(0), A(1), 0};
    Module *m = ps_module_at(A(1));
    if (m) args[3] = (u64)m->base;
    u8 ctx[1232] __attribute__((aligned(16)));
    u64 rec[19] = {0};
    ps_capture(c, ctx);
    u64 ip = *(u64 *)c->r[RSP], sp = c->r[RSP] + 8;
    memcpy(ctx + 0xF8, &ip, 8); memcpy(ctx + 0x98, &sp, 8);
    rec[0] = 0xE06D7363u | (1ULL << 32);
    rec[2] = ip;
    rec[3] = 4;
    memcpy(rec + 4, args, 32);
    ps_dispatch(c, (u8 *)rec, ctx);
}
API(__CxxFrameHandler) { (void)c; return 1; } /* ExceptionContinueSearch */
ALIAS(__CxxFrameHandler3, __CxxFrameHandler)
