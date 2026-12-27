/* PicoSoft host surface for Linux: a built-in 5x7 font for offscreen drawing. There are no host windows here. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <pthread.h>
#include <arpa/inet.h>
#include "../picosoft_platform.h"

/* One byte per column, lowest bit on top, for ASCII 32 to 126. */
static const u8 glyphs[95][5] = {
    {0, 0, 0, 0, 0}, {0, 0, 0x5F, 0, 0}, {0, 7, 0, 7, 0}, {0x14, 0x7F, 0x14, 0x7F, 0x14}, {0x24, 0x2A, 0x7F, 0x2A, 0x12}, {0x23, 0x13, 8, 0x64, 0x62}, {0x36, 0x49, 0x55, 0x22, 0x50}, {0, 5, 3, 0, 0},
    {0, 0x1C, 0x22, 0x41, 0}, {0, 0x41, 0x22, 0x1C, 0}, {0x14, 8, 0x3E, 8, 0x14}, {8, 8, 0x3E, 8, 8}, {0, 0x50, 0x30, 0, 0}, {8, 8, 8, 8, 8}, {0, 0x60, 0x60, 0, 0}, {0x20, 0x10, 8, 4, 2},
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0, 0x42, 0x7F, 0x40, 0}, {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31}, {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39}, {0x3C, 0x4A, 0x49, 0x49, 0x30}, {1, 0x71, 9, 5, 3},
    {0x36, 0x49, 0x49, 0x49, 0x36}, {6, 0x49, 0x49, 0x29, 0x1E}, {0, 0x36, 0x36, 0, 0}, {0, 0x56, 0x36, 0, 0}, {8, 0x14, 0x22, 0x41, 0}, {0x14, 0x14, 0x14, 0x14, 0x14}, {0, 0x41, 0x22, 0x14, 8}, {2, 1, 0x51, 9, 6},
    {0x32, 0x49, 0x79, 0x41, 0x3E}, {0x7E, 0x11, 0x11, 0x11, 0x7E}, {0x7F, 0x49, 0x49, 0x49, 0x36}, {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x41, 0x41, 0x22, 0x1C}, {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 9, 9, 9, 1}, {0x3E, 0x41, 0x49, 0x49, 0x7A},
    {0x7F, 8, 8, 8, 0x7F}, {0, 0x41, 0x7F, 0x41, 0}, {0x20, 0x40, 0x41, 0x3F, 1}, {0x7F, 8, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40}, {0x7F, 2, 0x0C, 2, 0x7F}, {0x7F, 4, 8, 0x10, 0x7F}, {0x3E, 0x41, 0x41, 0x41, 0x3E},
    {0x7F, 9, 9, 9, 6}, {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 9, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31}, {1, 1, 0x7F, 1, 1}, {0x3F, 0x40, 0x40, 0x40, 0x3F}, {0x1F, 0x20, 0x40, 0x20, 0x1F}, {0x3F, 0x40, 0x38, 0x40, 0x3F},
    {0x63, 0x14, 8, 0x14, 0x63}, {7, 8, 0x70, 8, 7}, {0x61, 0x51, 0x49, 0x45, 0x43}, {0, 0x7F, 0x41, 0x41, 0}, {2, 4, 8, 0x10, 0x20}, {0, 0x41, 0x41, 0x7F, 0}, {4, 2, 1, 2, 4}, {0x40, 0x40, 0x40, 0x40, 0x40},
    {0, 1, 2, 4, 0}, {0x20, 0x54, 0x54, 0x54, 0x78}, {0x7F, 0x48, 0x44, 0x44, 0x38}, {0x38, 0x44, 0x44, 0x44, 0x20}, {0x38, 0x44, 0x44, 0x48, 0x7F}, {0x38, 0x54, 0x54, 0x54, 0x18}, {8, 0x7E, 9, 1, 2}, {0x0C, 0x52, 0x52, 0x52, 0x3E},
    {0x7F, 8, 4, 4, 0x78}, {0, 0x44, 0x7D, 0x40, 0}, {0x20, 0x40, 0x44, 0x3D, 0}, {0x7F, 0x10, 0x28, 0x44, 0}, {0, 0x41, 0x7F, 0x40, 0}, {0x7C, 4, 0x18, 4, 0x78}, {0x7C, 8, 4, 4, 0x78}, {0x38, 0x44, 0x44, 0x44, 0x38},
    {0x7C, 0x14, 0x14, 0x14, 8}, {8, 0x14, 0x14, 0x18, 0x7C}, {0x7C, 8, 4, 4, 8}, {0x48, 0x54, 0x54, 0x54, 0x20}, {4, 0x3F, 0x44, 0x40, 0x20}, {0x3C, 0x40, 0x40, 0x20, 0x7C}, {0x1C, 0x20, 0x40, 0x20, 0x1C}, {0x3C, 0x40, 0x30, 0x40, 0x3C},
    {0x44, 0x28, 0x10, 0x28, 0x44}, {0x0C, 0x50, 0x50, 0x50, 0x3C}, {0x44, 0x64, 0x54, 0x4C, 0x44}, {0, 8, 0x36, 0x41, 0}, {0, 0, 0x7F, 0, 0}, {0, 0x41, 0x36, 8, 0}, {8, 4, 8, 0x10, 8},
};

static int scale_of(const PsFont *f) {
    int h = f->height < 0 ? -f->height : f->height ? f->height : 16;
    return h >= 2000 ? 200 : h < 15 ? 1 : (h + 4) / 10;
}

void ps_text_size(const PsFont *f, const u16 *s, int n, int *w, int *h, int *ascent) {
    int k = scale_of(f), units = 0;
    for (int i = 0; i < n; i++) units += s[i] < 0xDC00 || s[i] > 0xDFFF;
    *w = units * 6 * k;
    *h = 10 * k;
    *ascent = 8 * k;
}

void ps_text_draw(PsBitmap *bm, const PsFont *f, const u16 *s, int n, int x, int y, u32 color, PsClip clip) {
    static const u8 box[5] = {0x7F, 0x41, 0x41, 0x41, 0x7F};
    int k = scale_of(f), bold = f->weight >= 600 ? k : 0;
    for (int i = 0; i < n; i++) {
        if (s[i] >= 0xDC00 && s[i] <= 0xDFFF) continue;
        const u8 *g = s[i] >= 32 && s[i] < 127 ? glyphs[s[i] - 32] : s[i] == 0xA0 || s[i] < 32 ? glyphs[0] : box;
        for (int cy = 0; cy < 9 * k; cy++) {
            int row = cy / k, py = y + k + cy;
            if (py < clip.t || py >= clip.b) continue;
            for (int cx = 0; cx < 6 * k + bold; cx++) {
                int col = cx / k, was = (cx - bold) / k, px = x + cx;
                bool on = row < 7 && ((col < 5 && (g[col] >> row & 1)) || (bold && cx >= bold && was < 5 && (g[was] >> row & 1)));
                on |= f->underline && row == 8;
                if (on && px >= clip.l && px < clip.r) bm->px[(i64)py * bm->stride + px] = color;
            }
        }
        x += 6 * k;
    }
}

bool ps_gui_available(void) { return false; }
int ps_gui_loop(void) { return 1; }
void ps_gui_open(u64 hwnd, int x, int y, int w, int h, u32 style, const char *title) { (void)hwnd; (void)x; (void)y; (void)w; (void)h; (void)style; (void)title; }
void ps_gui_close(u64 hwnd) { (void)hwnd; }
void ps_gui_title(u64 hwnd, const char *title) { (void)hwnd; (void)title; }
void ps_gui_show(u64 hwnd, bool on) { (void)hwnd; (void)on; }
void ps_gui_blit(u64 hwnd, const u32 *px, int w, int h) { (void)hwnd; (void)px; (void)w; (void)h; }
int ps_gui_message_box(const char *text, const char *title, u32 type) { (void)type; fprintf(stderr, "[%s] %s\n", title ? title : "", text ? text : ""); return 1; }

char *ps_gui_clip_get(void) { return NULL; }
void ps_gui_clip_set(const char *utf8) { (void)utf8; }
size_t ps_gui_file_dialog(const PsFileDlgReq *req, char ***out_paths) { (void)req; if (out_paths) *out_paths = NULL; return 0; }

static int b64_val(int c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static size_t pem_decode_certs(const char *path, PsCertCb cb, void *ctx) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t count = 0;
    char line[1024];
    bool in_cert = false;
    u8 *der = NULL;
    size_t cap = 0, len = 0;
    u32 acc = 0;
    int bits = 0;
    while (fgets(line, sizeof line, f)) {
        if (strstr(line, "-----BEGIN CERTIFICATE-----")) {
            in_cert = true; len = 0; acc = 0; bits = 0;
            continue;
        }
        if (strstr(line, "-----END CERTIFICATE-----")) {
            if (in_cert && len > 0) { cb(der, len, ctx); count++; }
            in_cert = false;
            continue;
        }
        if (!in_cert) continue;
        for (const char *p = line; *p; p++) {
            int v = b64_val((unsigned char)*p);
            if (v < 0) continue;
            acc = (acc << 6) | (u32)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                if (len >= cap) { cap = cap ? cap * 2 : 2048; der = realloc(der, cap); }
                if (der) der[len++] = (u8)((acc >> bits) & 0xFF);
            }
        }
    }
    free(der);
    fclose(f);
    return count;
}

size_t ps_host_root_certs(PsCertCb cb, void *ctx) {
    if (!cb) return 0;
    const char *env = getenv("SSL_CERT_FILE");
    const char *paths[] = {
        env && env[0] ? env : NULL,
        "/etc/ssl/certs/ca-certificates.crt",
        "/etc/pki/tls/certs/ca-bundle.crt",
        "/etc/ssl/ca-bundle.pem",
        "/etc/ssl/cert.pem",
    };
    for (size_t i = 0; i < sizeof paths / sizeof paths[0]; i++) {
        if (!paths[i]) continue;
        size_t n = pem_decode_certs(paths[i], cb, ctx);
        if (n > 0) return n;
    }
    return 0;
}

void ps_host_chain_free(PsChainOut *out) {
    if (!out) return;
    for (size_t i = 0; i < out->n; i++) free(out->ders[i]);
    free(out->ders);
    free(out->lens);
    memset(out, 0, sizeof *out);
}

static void *crypto;
static void open_crypto(void) {
    crypto = dlopen("libcrypto.so.3", RTLD_LAZY);
    if (!crypto) crypto = dlopen("libcrypto.so.1.1", RTLD_LAZY);
    if (!crypto) crypto = dlopen("libcrypto.so", RTLD_LAZY);
}
void *ps_host_crypto(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once,open_crypto);
    return crypto;
}
bool ps_host_verify_chain(const u8 *leaf_der, size_t leaf_len,
                          const u8 *const *extra_ders, const size_t *extra_lens, size_t extra_n,
                          const u8 *const *anchor_ders, const size_t *anchor_lens, size_t anchor_n,
                          const char *hostname, i64 verify_time_unix, PsChainOut *out) {
    memset(out, 0, sizeof *out);
    if (!leaf_der || !leaf_len) { out->win_err = 0x800B010Au; return false; }
    out->win_err = 0x800B0109u;
    void *lib = ps_host_crypto();
    typedef void *(*fn_d2i)(void **, const u8 **, long);
    typedef void (*fn_xfree)(void *);
    typedef int (*fn_i2d)(void *, u8 **);
    typedef void *(*fn_new)(void);
    typedef int (*fn_def)(void *);
    typedef int (*fn_add)(void *, void *);
    typedef void *(*fn_sk_new)(void);
    typedef int (*fn_sk_push)(void *, void *);
    typedef int (*fn_sk_num)(const void *);
    typedef void *(*fn_sk_val)(const void *, int);
    typedef void (*fn_sk_pop_free)(void *, void (*)(void *));
    typedef int (*fn_ctx_init)(void *, void *, void *, void *);
    typedef void *(*fn_ctx_param)(void *);
    typedef int (*fn_set_host)(void *, const char *, size_t);
    typedef void (*fn_set_time)(void *, long);
    typedef int (*fn_verify)(void *);
    typedef int (*fn_get_err)(void *);
    typedef void *(*fn_get_chain)(void *);
    fn_d2i f_d2i = lib ? (fn_d2i)dlsym(lib, "d2i_X509") : NULL;
    fn_xfree f_xfree = lib ? (fn_xfree)dlsym(lib, "X509_free") : NULL;
    fn_i2d f_i2d = lib ? (fn_i2d)dlsym(lib, "i2d_X509") : NULL;
    fn_new f_st_new = lib ? (fn_new)dlsym(lib, "X509_STORE_new") : NULL;
    fn_xfree f_st_free = lib ? (fn_xfree)dlsym(lib, "X509_STORE_free") : NULL;
    fn_def f_st_def = lib ? (fn_def)dlsym(lib, "X509_STORE_set_default_paths") : NULL;
    fn_add f_st_add = lib ? (fn_add)dlsym(lib, "X509_STORE_add_cert") : NULL;
    fn_sk_new f_sk_new = lib ? (fn_sk_new)dlsym(lib, "OPENSSL_sk_new_null") : NULL;
    fn_sk_push f_sk_push = lib ? (fn_sk_push)dlsym(lib, "OPENSSL_sk_push") : NULL;
    fn_sk_num f_sk_num = lib ? (fn_sk_num)dlsym(lib, "OPENSSL_sk_num") : NULL;
    fn_sk_val f_sk_val = lib ? (fn_sk_val)dlsym(lib, "OPENSSL_sk_value") : NULL;
    fn_sk_pop_free f_sk_pop = lib ? (fn_sk_pop_free)dlsym(lib, "OPENSSL_sk_pop_free") : NULL;
    fn_new f_ctx_new = lib ? (fn_new)dlsym(lib, "X509_STORE_CTX_new") : NULL;
    fn_xfree f_ctx_free = lib ? (fn_xfree)dlsym(lib, "X509_STORE_CTX_free") : NULL;
    fn_ctx_init f_ctx_init = lib ? (fn_ctx_init)dlsym(lib, "X509_STORE_CTX_init") : NULL;
    fn_ctx_param f_ctx_param = lib ? (fn_ctx_param)dlsym(lib, "X509_STORE_CTX_get0_param") : NULL;
    fn_set_host f_set_host = lib ? (fn_set_host)dlsym(lib, "X509_VERIFY_PARAM_set1_host") : NULL;
    fn_set_time f_set_time = lib ? (fn_set_time)dlsym(lib, "X509_VERIFY_PARAM_set_time") : NULL;
    fn_verify f_verify = lib ? (fn_verify)dlsym(lib, "X509_verify_cert") : NULL;
    fn_get_err f_get_err = lib ? (fn_get_err)dlsym(lib, "X509_STORE_CTX_get_error") : NULL;
    fn_get_chain f_get_chain = lib ? (fn_get_chain)dlsym(lib, "X509_STORE_CTX_get1_chain") : NULL;

    bool ok = false;
    if (f_d2i && f_xfree && f_st_new && f_st_free && f_st_def && f_ctx_new && f_ctx_free && f_ctx_init && f_verify) {
        const u8 *p = leaf_der;
        void *leaf = f_d2i(NULL, &p, (long)leaf_len);
        void *store = f_st_new();
        void *untrusted = f_sk_new ? f_sk_new() : NULL;
        void *ctx = f_ctx_new();
        if (leaf && store && ctx) {
            f_st_def(store);
            for (size_t i = 0; i < anchor_n && f_st_add; i++) {
                const u8 *ap = anchor_ders[i];
                void *ac = f_d2i(NULL, &ap, (long)anchor_lens[i]);
                if (ac) { f_st_add(store, ac); f_xfree(ac); }
            }
            for (size_t i = 0; i < extra_n && untrusted && f_sk_push; i++) {
                const u8 *ep = extra_ders[i];
                void *ec = f_d2i(NULL, &ep, (long)extra_lens[i]);
                if (ec) f_sk_push(untrusted, ec);
            }
            if (f_ctx_init(ctx, store, leaf, untrusted) == 1) {
                void *param = f_ctx_param ? f_ctx_param(ctx) : NULL;
                bool configured = true;
                if (hostname && *hostname) {
                    int (*purpose)(void *,int)=dlsym(lib,"X509_VERIFY_PARAM_set_purpose");
                    int (*ip)(void *,const char *)=dlsym(lib,"X509_VERIFY_PARAM_set1_ip_asc");
                    u8 addr[16];
                    bool literal=inet_pton(AF_INET,hostname,addr)==1 || inet_pton(AF_INET6,hostname,addr)==1;
                    configured=param && purpose && purpose(param,2)==1 && (literal ? ip && ip(param,hostname)==1 : f_set_host && f_set_host(param,hostname,strlen(hostname))==1);
                }
                if (param && verify_time_unix > 0 && f_set_time) f_set_time(param, (long)verify_time_unix);
                ok = configured && f_verify(ctx) == 1;
                if (ok) out->win_err = 0;
                if (!ok && f_get_err) {
                    int e = f_get_err(ctx);
                    if (e == 10 || e == 9) out->win_err = 0x800B0101u; /* EXPIRED / NOT_YET_VALID */
                    else if (e == 62 || e == 64) out->win_err = 0x800B010Fu;      /* HOSTNAME_MISMATCH */
                    else if (e == 23) out->win_err = 0x800B010Cu;      /* REVOKED */
                    else out->win_err = 0x800B0109u;                   /* UNTRUSTEDROOT */
                }
                if (f_get_chain && f_sk_num && f_sk_val && f_i2d) {
                    void *ch = f_get_chain(ctx);
                    if (ch) {
                        int cn = f_sk_num(ch);
                        if (cn > 0) {
                            out->ders = calloc((size_t)cn, sizeof(u8 *));
                            out->lens = calloc((size_t)cn, sizeof(size_t));
                            for (int i = 0; i < cn; i++) {
                                void *xc = f_sk_val(ch, i);
                                int l = xc ? f_i2d(xc, NULL) : 0;
                                if (l > 0) {
                                    u8 *buf = malloc((size_t)l), *bp = buf;
                                    f_i2d(xc, &bp);
                                    out->ders[out->n] = buf;
                                    out->lens[out->n] = (size_t)l;
                                    out->n++;
                                }
                            }
                        }
                        if (f_sk_pop) f_sk_pop(ch, f_xfree);
                    }
                }
            }
        }
        if (ctx) f_ctx_free(ctx);
        if (untrusted && f_sk_pop) f_sk_pop(untrusted, f_xfree);
        if (store) f_st_free(store);
        if (leaf) f_xfree(leaf);
    } else {
        out->win_err = 0x800B0109u;
    }
    if (out->n == 0) {
        out->ders = calloc(1, sizeof(u8 *));
        out->lens = calloc(1, sizeof(size_t));
        out->ders[0] = malloc(leaf_len);
        memcpy(out->ders[0], leaf_der, leaf_len);
        out->lens[0] = leaf_len;
        out->n = 1;
    }
    return ok;
}

/* OpenSSL's memory BIOs are the Linux counterpart of Secure Transport I/O. */
static struct {
    void *(*TLS_client_method)(void), *(*SSL_CTX_new)(void *), *(*SSL_new)(void *);
    void (*SSL_CTX_free)(void *), (*SSL_free)(void *), (*SSL_set_bio)(void *,void *,void *), (*SSL_set_connect_state)(void *);
    long (*SSL_ctrl)(void *,int,long,void *);
    int (*SSL_do_handshake)(void *), (*SSL_write)(void *,const void *,int), (*SSL_read)(void *,void *,int), (*SSL_shutdown)(void *), (*SSL_get_error)(void *,int);
    void *(*BIO_new)(const void *), *(*BIO_s_mem)(void), *(*SSL_get_peer_cert_chain)(void *), *(*OPENSSL_sk_value)(const void *,int);
    int (*BIO_write)(void *,const void *,int), (*BIO_read)(void *,void *,int), (*BIO_free)(void *), (*OPENSSL_sk_num)(const void *), (*i2d_X509)(void *,u8 **);
    void (*ERR_clear_error)(void);
    bool ready;
} tls;
static void load_tls(void) {
    void *lib=dlopen("libssl.so.3",RTLD_LAZY);
    if (!lib) lib=dlopen("libssl.so.1.1",RTLD_LAZY);
    if (!lib) return;
#define LOAD(f) if (!(tls.f=dlsym(lib,#f))) return
    LOAD(TLS_client_method); LOAD(SSL_CTX_new); LOAD(SSL_new); LOAD(SSL_CTX_free); LOAD(SSL_free);
    LOAD(SSL_set_bio); LOAD(SSL_set_connect_state); LOAD(SSL_ctrl); LOAD(SSL_do_handshake);
    LOAD(SSL_write); LOAD(SSL_read); LOAD(SSL_shutdown); LOAD(SSL_get_error); LOAD(ERR_clear_error);
    LOAD(BIO_new); LOAD(BIO_s_mem); LOAD(BIO_read); LOAD(BIO_write); LOAD(BIO_free);
    LOAD(SSL_get_peer_cert_chain); LOAD(OPENSSL_sk_value); LOAD(OPENSSL_sk_num); LOAD(i2d_X509);
#undef LOAD
    tls.ready=true;
}
bool ps_tls_open(PsTLS *t, const char *host) {
    static pthread_once_t once=PTHREAD_ONCE_INIT;
    pthread_once(&once,load_tls);
    if (!tls.ready) return false;
    void *ctx=tls.SSL_CTX_new(tls.TLS_client_method());
    if (!ctx) return false;
    t->ssl=tls.SSL_new(ctx); tls.SSL_CTX_free(ctx);
    if (!t->ssl) return false;
    t->in=tls.BIO_new(tls.BIO_s_mem()); t->out=tls.BIO_new(tls.BIO_s_mem());
    if (!t->in || !t->out) { tls.BIO_free(t->in); tls.BIO_free(t->out); return false; }
    tls.SSL_set_bio(t->ssl,t->in,t->out); tls.SSL_set_connect_state(t->ssl);
    return tls.SSL_ctrl(t->ssl,123,0x303,NULL)==1 && (!*host || tls.SSL_ctrl(t->ssl,55,0,(void *)host)==1);
}
int ps_tls_step(PsTLS *t, int op, u8 *data, size_t *n) {
    if (t->avail && tls.BIO_write(t->in,t->input,t->avail)!=(int)t->avail) return -1;
    t->avail=0;
    tls.ERR_clear_error();
    int r=op==PS_TLS_READ ? tls.SSL_read(t->ssl,data,*n) : op==PS_TLS_WRITE ? tls.SSL_write(t->ssl,data,*n) :
        op==PS_TLS_CLOSE ? tls.SSL_shutdown(t->ssl) : tls.SSL_do_handshake(t->ssl);
    int e=r>0 ? 0 : tls.SSL_get_error(t->ssl,r);
    if (op==PS_TLS_READ || op==PS_TLS_WRITE) *n=r>0 ? r : 0;
    int sent=tls.BIO_read(t->out,t->wire+t->used,t->capacity-t->used);
    if (sent>0) t->used+=sent;
    if (op==PS_TLS_CLOSE && r>=0) return 0;
    if (r<=0) return e==2 ? 1 : e==6 ? 2 : -1;
    if (op==PS_TLS_HANDSHAKE && !t->peer.n) {
        void *chain=tls.SSL_get_peer_cert_chain(t->ssl);
        int count=chain ? tls.OPENSSL_sk_num(chain) : 0;
        if (count<=0) return -1;
        t->peer.ders=calloc(count,sizeof(u8 *)); t->peer.lens=calloc(count,sizeof(size_t));
        for (int i=0;i<count;i++) {
            void *cert=tls.OPENSSL_sk_value(chain,i); int len=tls.i2d_X509(cert,NULL);
            if (len<=0) return -1;
            u8 *p=t->peer.ders[i]=malloc(len); t->peer.lens[i]=len; t->peer.n++;
            if (!p || tls.i2d_X509(cert,&p)!=len) return -1;
        }
    }
    return 0;
}
void ps_tls_close(PsTLS *t) { if (t->ssl) tls.SSL_free(t->ssl); }

bool ps_host_verify_sig(const u8 *cert_der, size_t cert_len, int hash_len,
                        const u8 *data, size_t data_len,
                        const u8 *sig, size_t sig_len) {
    if (!cert_der || !cert_len || !data || !sig || !sig_len) return false;
    void *lib = ps_host_crypto();
    if (!lib) return false;
    typedef void *(*fn_d2i)(void **, const u8 **, long);
    typedef void (*fn_free)(void *);
    typedef void *(*fn_get_pk)(void *);
    typedef void *(*fn_ctx_new)(void);
    typedef const void *(*fn_md)(void);
    typedef int (*fn_init)(void *, void **, const void *, void *, void *);
    typedef int (*fn_upd)(void *, const void *, size_t);
    typedef int (*fn_fin)(void *, const u8 *, size_t);
    fn_d2i f_d2i = (fn_d2i)dlsym(lib, "d2i_X509");
    fn_free f_xfree = (fn_free)dlsym(lib, "X509_free");
    fn_get_pk f_pk = (fn_get_pk)dlsym(lib, "X509_get0_pubkey");
    fn_ctx_new f_cnew = (fn_ctx_new)dlsym(lib, "EVP_MD_CTX_new");
    fn_free f_cfree = (fn_free)dlsym(lib, "EVP_MD_CTX_free");
    fn_init f_init = (fn_init)dlsym(lib, "EVP_DigestVerifyInit");
    fn_upd f_upd = (fn_upd)dlsym(lib, "EVP_DigestVerifyUpdate");
    fn_fin f_fin = (fn_fin)dlsym(lib, "EVP_DigestVerifyFinal");
    const char *md_name = hash_len == 20 ? "EVP_sha1" : hash_len == 32 ? "EVP_sha256" : hash_len == 48 ? "EVP_sha384" : hash_len == 64 ? "EVP_sha512" : hash_len == 16 ? "EVP_md5" : NULL;
    fn_md f_md = md_name ? (fn_md)dlsym(lib, md_name) : NULL;
    if (!f_d2i || !f_xfree || !f_pk || !f_cnew || !f_cfree || !f_init || !f_upd || !f_fin || !f_md) return false;
    const u8 *p = cert_der;
    void *x = f_d2i(NULL, &p, (long)cert_len);
    if (!x) return false;
    void *pk = f_pk(x);
    void *ctx = pk ? f_cnew() : NULL;
    bool ok = false;
    if (ctx && f_init(ctx, NULL, f_md(), NULL, pk) == 1 && f_upd(ctx, data, data_len) == 1 && f_fin(ctx, sig, sig_len) == 1)
        ok = true;
    if (ctx) f_cfree(ctx);
    f_xfree(x);
    return ok;
}
