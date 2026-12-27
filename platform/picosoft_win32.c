/* PicoSoft Win32 layer: the Windows functions a program calls, written on top of the host system.
 *
 * Every function is defined with API(Name) and reads its arguments with A(n). AW(Name) defines
 * NameA and NameW from one body; W is then true for the UTF-16 form. The ANSI code page is UTF-8. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#include "picosoft_platform.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#ifdef __APPLE__
#include <libproc.h>
#endif
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach/mach_init.h>
#include <malloc/malloc.h>
#include <sys/clonefile.h>
#include <sys/event.h>
#if __has_include(<os/os_sync_wait_on_address.h>)
#include <os/os_sync_wait_on_address.h>
#endif
#include <xlocale.h>
#define SECT __attribute__((used, section("__DATA,__psapi")))
extern const ApiDef api_begin[] __asm("section$start$__DATA$__psapi");
extern const ApiDef api_end[] __asm("section$end$__DATA$__psapi");
#define block_size(p) malloc_size(p)
#else
#include <malloc.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <sys/epoll.h>
#include <linux/futex.h>
#define SECT __attribute__((used, section("psapi")))
extern const ApiDef __start_psapi[], __stop_psapi[];
#define api_begin __start_psapi
#define api_end __stop_psapi
#define block_size(p) malloc_usable_size(p)
#endif
extern char **environ;

Options ps_opt;
#include "picosoft_locks.inc"
void ps_api_table(const ApiDef **b, const ApiDef **e) { *b = api_begin; *e = api_end; }

#define API(name) static u64 api_##name(Cpu *c); SECT const ApiDef def_##name = {#name, api_##name}; static u64 api_##name(__attribute__((unused)) Cpu *c)
#define AW(name) static u64 aw_##name(Cpu *c, bool W); API(name##A) { return aw_##name(c, false); } API(name##W) { return aw_##name(c, true); } static u64 aw_##name(__attribute__((unused)) Cpu *c, __attribute__((unused)) bool W)
#define ALIAS(name, target) SECT const ApiDef def_##name = {#name, api_##target};
/* A function that only reports a fixed result. */
#define CONST(name, value) API(name) { return (u64)(value); }
#define A(n) ps_arg(c, n)
#define P(T, n) ((T *)A(n))
#define I(n) ((i32)A(n))
#define U(n) ((u32)A(n))
#define PUT(T, n, v) do { if (A(n)) *(T *)A(n) = (T)(v); } while (0)
#define D0 (c->x[0].f[0])
#define F0 (c->x[0].s[0])

enum { E_OK = 0, E_FUNC = 1, E_NOFILE = 2, E_NOPATH = 3, E_ACCESS = 5, E_HANDLE = 6, E_MEM = 8, E_NOMORE = 18, E_SHARE = 32, E_EOF = 38, E_UNSUP = 50, E_EXISTS = 80, E_PARAM = 87, E_PIPE = 109,
    E_BUF = 122, E_NAME = 123, E_MOD = 126, E_PROC = 127, E_NOTEMPTY = 145, E_AEXISTS = 183, E_MORE = 234, E_NOITEMS = 259, E_DIR = 267, E_NOTFOUND = 1168, E_TIMEOUT = 1460 };

static void set_err(Cpu *c, u32 e) { memcpy((ps_bias ? (u8 *)ptr32(c->r[RFS])+0x34 : c->teb + 0x68), &e, 4); }
static u32 get_err(Cpu *c) { u32 e; memcpy(&e, ps_bias ? (u8 *)ptr32(c->r[RFS])+0x34 : c->teb + 0x68, 4); return e; }
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }
static u32 err_of(int e) {
    switch (e) {
    case 0: return 0;
    case ENOENT: return E_NOFILE;
    case ENOTDIR: return E_NOPATH;
    case EACCES: case EPERM: case EROFS: case EISDIR: return E_ACCESS;
    case EBADF: return E_HANDLE;
    case ENOMEM: return E_MEM;
    case EEXIST: return E_AEXISTS;
    case ENOTEMPTY: return E_NOTEMPTY;
    case EPIPE: return E_PIPE;
    case ENOSPC: return 112;
    case EMFILE: case ENFILE: return 4;
    case ENAMETOOLONG: return 206;
    case ELOOP: return 1921;
    case EXDEV: return 17;
    case EBUSY: case ETXTBSY: return E_SHARE;
    case ENOEXEC: return 193;
    case EINVAL: return E_PARAM;
    default: return 31;
    }
}
static u64 fail_errno(Cpu *c) { return fail(c, err_of(errno)); }
_Noreturn void ps_fatal(u32 code, const char *fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = snprintf(b, sizeof b, "picosoft: ");
    int m = vsnprintf(b + n, sizeof b - (size_t)n - 1, fmt, ap);
    va_end(ap);
    size_t len = strlen(b);
    (void)m;
    b[len++] = '\n';
    if (write(2, b, len) < 0) {}
    _exit(code & 255 ? (int)(code & 255) : 1);
}
static void *need(void *p) { if (!p) ps_fatal(1, "out of memory"); return p; }

/* ---- text ---- */
u32 ps_utf16_to_8(const u16 *s, i64 n, char *out, u32 cap) { /* bytes needed; writes what fits; n < 0: up to and with the NUL */
    u32 o = 0;
    for (i64 i = 0; n < 0 || i < n; i++) {
        u32 ch = s[i];
        if (ch >= 0xD800 && ch < 0xDC00 && (n < 0 || i + 1 < n) && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) { ch = 0x10000 + ((ch - 0xD800) << 10) + (s[i + 1] - 0xDC00u); i++; }
        else if (ch >= 0xD800 && ch < 0xE000) ch = 0xFFFD;
        char t[4];
        u32 k;
        if (ch < 0x80) { t[0] = (char)ch; k = 1; }
        else if (ch < 0x800) { t[0] = (char)(0xC0 | ch >> 6); t[1] = (char)(0x80 | (ch & 63)); k = 2; }
        else if (ch < 0x10000) { t[0] = (char)(0xE0 | ch >> 12); t[1] = (char)(0x80 | (ch >> 6 & 63)); t[2] = (char)(0x80 | (ch & 63)); k = 3; }
        else { t[0] = (char)(0xF0 | ch >> 18); t[1] = (char)(0x80 | (ch >> 12 & 63)); t[2] = (char)(0x80 | (ch >> 6 & 63)); t[3] = (char)(0x80 | (ch & 63)); k = 4; }
        if (out && o + k <= cap) memcpy(out + o, t, k);
        o += k;
        if (n < 0 && !ch) break;
    }
    return o;
}
static u32 utf8_next(const u8 *s, i64 left, u32 *ch) { /* bytes used; bad input gives U+FFFD */
    u32 a = s[0], n = a < 0x80 ? 1 : a >= 0xC2 && a < 0xE0 ? 2 : (a & 0xF0) == 0xE0 ? 3 : a >= 0xF0 && a < 0xF5 ? 4 : 0;
    if (n == 1) { *ch = a; return 1; }
    *ch = 0xFFFD;
    if (!n) return 1;
    u32 v = a & (0x7F >> n);
    for (u32 i = 1; i < n; i++) { if ((i64)i >= left || (s[i] & 0xC0) != 0x80) return i; v = v << 6 | (s[i] & 63u); }
    if ((n == 3 && (v < 0x800 || (v >= 0xD800 && v < 0xE000))) || (n == 4 && (v < 0x10000 || v > 0x10FFFF))) return 1;
    *ch = v;
    return n;
}
u32 ps_utf8_to_16(const char *s, i64 n, u16 *out, u32 cap) { /* units needed; n < 0: with the NUL */
    u32 o = 0;
    if (n < 0) n = (i64)strlen(s) + 1;
    for (i64 i = 0; i < n;) {
        u32 ch;
        i += utf8_next((const u8 *)s + i, n - i, &ch);
        if (ch >= 0x10000) {
            if (out && o + 2 <= cap) { out[o] = (u16)(0xD800 + ((ch - 0x10000) >> 10)); out[o + 1] = (u16)(0xDC00 + ((ch - 0x10000) & 1023)); }
            o += 2;
        } else { if (out && o < cap) out[o] = (u16)ch; o++; }
    }
    return o;
}
static size_t len16(const u16 *s) { size_t n = 0; while (s[n]) n++; return n; }

typedef struct Crt { /* per-thread state of the C library and of short-lived texts */
    int err;
    i32 tm[9];
    char text[128];
    u16 wtext[128];
    u64 tok;
    i64 rand;
    u64 fls[128];
} Crt;
static Crt *crt(Cpu *c) { if (!c->crt) c->crt = need(calloc(1, sizeof(Crt))); return c->crt; }
/* Scratch text lives until the outer API that allocated it returns. Nested
 * callbacks release only their own allocations, including on guest faults. */
typedef struct Temp { struct Temp *prev; char text[]; } Temp;
void ps_drop_temps(Cpu *c, void *floor) {
    while (c->temps != floor) {
        Temp *t = c->temps;
        c->temps = t->prev;
        free(t);
    }
}
static char *tmp(Cpu *c, size_t n) {
    if (n >= SIZE_MAX - sizeof(Temp)) ps_fatal(E_MEM, "temporary text too large");
    Temp *t = need(calloc(1,sizeof *t+n+1));
    t->prev = c->temps;
    c->temps = t;
    return t->text;
}
static char *str_in(Cpu *c, bool w, u64 p) { /* guest text as UTF-8, or NULL */
    if (!p) return NULL;
    if (!w) { size_t n = strlen((char *)p); char *t = tmp(c, n); memcpy(t, (void *)p, n + 1); return t; }
    u32 n = ps_utf16_to_8((u16 *)p, -1, NULL, 0);
    char *t = tmp(c, n);
    ps_utf16_to_8((u16 *)p, -1, t, n);
    return t;
}
static char *str_n(Cpu *c, bool w, u64 p, i64 n) {
    if (n < 0) return str_in(c, w, p);
    if (!w) { char *t = tmp(c, (size_t)n); memcpy(t, (void *)p, (size_t)n); return t; }
    u32 k = ps_utf16_to_8((u16 *)p, n, NULL, 0);
    char *t = tmp(c, k);
    ps_utf16_to_8((u16 *)p, n, t, k);
    return t;
}
/* Units with the NUL. */
static u32 str_units(bool w, const char *s) { return w ? ps_utf8_to_16(s, -1, NULL, 0) : (u32)strlen(s) + 1; }
/* Copies a text out the way most functions do: the length, or the room needed when it does not fit. */
static u32 str_out(bool w, u64 dst, u32 cap, const char *s) {
    u32 n = str_units(w, s);
    if (n > cap || !dst) return n;
    if (w) ps_utf8_to_16(s, -1, (u16 *)dst, cap); else memcpy((void *)dst, s, n);
    return n - 1;
}
static void str_cut(bool w, u64 dst, u32 cap, const char *s) { /* always ends the text, cutting it if needed */
    if (!cap) return;
    if (w) { u32 n = ps_utf8_to_16(s, -1, (u16 *)dst, cap); if (n > cap) ((u16 *)dst)[cap - 1] = 0; }
    else snprintf((char *)dst, cap, "%s", s);
}
static u16 *wide_dup(const char *s) { u32 n = str_units(true, s); u16 *w = need(calloc(n, 2)); ps_utf8_to_16(s, -1, w, n); return w; }
static locale_t g_loc;
static pthread_once_t g_loc_once = PTHREAD_ONCE_INIT;
static void loc_init(void) { g_loc = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", NULL); if (!g_loc) g_loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", NULL); if (!g_loc) g_loc = newlocale(LC_CTYPE_MASK, "C", NULL); }
static u32 up(u32 ch) { if (ch < 128) return ch >= 'a' && ch <= 'z' ? ch - 32 : ch; pthread_once(&g_loc_once, loc_init); return (u32)towupper_l((wint_t)ch, g_loc); }
static u32 low(u32 ch) { if (ch < 128) return ch >= 'A' && ch <= 'Z' ? ch + 32 : ch; pthread_once(&g_loc_once, loc_init); return (u32)towlower_l((wint_t)ch, g_loc); }

/* ---- time ---- */
#define EPOCH_DIFF 116444736000000000ull
static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static u64 ft_of(struct timespec t) { return (u64)((i64)t.tv_sec * 10000000 + t.tv_nsec / 100) + EPOCH_DIFF; }
static struct timespec ts_of(u64 ft) { i64 v = (i64)(ft - EPOCH_DIFF); i64 s = v / 10000000, r = v % 10000000; if (r < 0) { r += 10000000; s--; } return (struct timespec){.tv_sec = s, .tv_nsec = r * 100}; }
static u64 now_ft(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return ft_of(t); }

#include "picosoft_cond.inc"
/* ---- objects behind handles ---- */
enum { T_FREE, T_FILE, T_FIND, T_EVENT, T_MUTEX, T_SEM, T_THREAD, T_PROC, T_KEY, T_TIMER, T_MAP, T_JOB, T_TOKEN, T_HASH, T_ALG, T_HTTP, T_PORT, T_SNAP, T_BKEY, T_QUEUE, T_PIPE_DIR };
typedef struct Obj {
    int type, refs, fd, pidfd;
    bool async, anon_pipe, reaping;
    u32 killing;
    char *path;                 /* files: host path; keys: registry path */
    bool dir, append, tty, signaled, manual, sock, del, inherit;
    i32 count, max;
    u32 owner, depth;           /* mutex */
    u32 exit, id;               /* threads and processes */
    pthread_t pt;
    Cpu *cpu;
    struct Obj *next;           /* the next running thread */
    u64 fn, arg;
    int suspended;
    pid_t pid;
    u64 due, period;            /* timers, in ns */
    struct Obj *job, *primary;
    DIR *d; char *mask;         /* directory search */
    char *names; size_t names_n, names_at; /* what a listing by handle still has to tell */
    void *data;
    u64 size;
    char *name;
    u8 *sd;                     /* the security descriptor it was made with, self-relative */
    struct Pipe *pipe;          /* a named pipe; its socket is fd */
    struct Named *shared;       /* what other programs see of a named object */
    bool abandoned;             /* a mutex whose last owner ended without giving it back */
    PsCond cv;
    u32 waiters;
    struct Apc *apc_head, *apc_tail;
} Obj;
typedef struct Apc { u64 fn, arg, a1, a2; int nargs; struct Apc *next; } Apc;
typedef struct Pipe Pipe;
static void obj_drop(Obj *o);
static u64 pipe_open(Cpu *c, const char *w, u32 acc, u32 disp, u32 fl);
static u64 pipe_io(Cpu *c, u64 h, bool wr, u64 buf, u32 n, u64 count, u64 ov);
static u64 pipe_peek(Cpu *c, u64 h, u64 buf, u32 n, u64 got, u64 avail, u64 left);
static void pipe_free(Obj *o);
static u32 shared_open(Cpu *c, Obj *o, const char *name, bool create);
static void shared_free(Obj *o);
static bool shared_ready(Cpu *c, Obj *o, bool take);
static void shared_undo(Obj *o);
static void shared_signal(Obj *o, bool on);
static bool shared_park(Obj *o, u64 ns);
static void shared_leave(Obj *o, bool lost);
static bool shared_release(Obj *o, i32 k, i32 *was);
static void ipc_end(void);
static u64 mapping_named(Cpu *, const char *, u64, u32, bool, Obj *);
static void mapping_drop(Obj *);
static Obj *g_children;
static void job_end(Obj *, u32); /* under g_lock */
#define SOCK0 0x200000ull
static Obj **g_h;
static u32 g_hn;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;   /* handles and everything that can be waited for */
static PsCond g_cond = PS_COND_INIT;
static u32 g_multi_waiters;
/* Mixed and alertable file waits need a self-pipe. A private write end for
 * each waiter avoids losing a broadcast to a different thread. */
typedef struct PollWait { int fd; struct PollWait *next; } PollWait;
static PollWait *g_poll_wait;
static void wake_waiters(void) { /* g_lock held */
    ps_cond_broadcast(&g_cond);
    for (PollWait *w = g_poll_wait; w; w = w->next) (void)!write(w->fd, "", 1);
}
static void wake_obj(Obj *o, bool all) { if (o && o->waiters) { if (all) ps_cond_broadcast(&o->cv); else ps_cond_signal(&o->cv); } if (g_multi_waiters || g_poll_wait) wake_waiters(); }
static Obj *obj_new(int type) { Obj *o = need(calloc(1, sizeof *o)); o->type = type; o->refs = 0; o->fd = -1; ps_cond_init(&o->cv); return o; }
static u64 h_add(Obj *o) {
    pthread_mutex_lock(&g_lock);
    u32 i = 16;
    for (;;) {
        if (i == SOCK0 / 4) i = SOCK0 / 2;  /* reserved for socket handles */
        if (i >= g_hn || !g_h[i]) break;
        i++;
    }
    if (i >= g_hn) { u32 n = g_hn ? g_hn * 2 : 256; while (n <= i) n *= 2; g_h = need(realloc(g_h, n * sizeof *g_h)); memset(g_h + g_hn, 0, (n - g_hn) * sizeof *g_h); g_hn = n; }
    g_h[i] = o;
    o->refs++;
    pthread_mutex_unlock(&g_lock);
    return (u64)i * 4;
}
static Obj *h_raw(u64 h) { u32 i = (u32)h / 4; return h >> 32 || i >= g_hn ? NULL : g_h[i]; } /* the low two bits are the program's to use */
static Obj *g_self_thread(Cpu *c) { return c->thread; }
static Obj g_self_proc = {.type = T_PROC, .refs = 1 << 20, .fd = -1, .exit = 259, .cv = PS_COND_INIT};
static void port_free(void *vp);
static void reg_flush(void);
static void h_put(Obj *o);
static Obj *h_get(Cpu *c, u64 h, int type) { /* retains o; caller releases with h_put / HOBJ */
    Obj *o = NULL;
    if (h == ~0ull) {
        o = &g_self_proc;
    } else if (h == ~1ull) {
        pthread_mutex_lock(&g_lock);
        o = g_self_thread(c);
        if (o) o->refs++;
        pthread_mutex_unlock(&g_lock);
    } else {
        pthread_mutex_lock(&g_lock);
        o = h_raw(h);
        if (o && (!type || o->type == type)) o->refs++; else o = NULL;
        pthread_mutex_unlock(&g_lock);
    }
    if (!o || (type && o->type != type)) { if (o && o != &g_self_proc) h_put(o); set_err(c, E_HANDLE); return NULL; }
    return o;
}
static const char *obj_path(Obj *o, char *buf) { /* where an open file is now; NULL when its name is gone or something else has it */
    struct stat a, b;
    if (fstat(o->fd, &a)) return NULL;
    if (o->path && !lstat(o->path, &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev) return o->path;
#ifdef __APPLE__
    if (fcntl(o->fd, F_GETPATH, buf) < 0) return NULL;
#else
    char l[40];
    snprintf(l, sizeof l, "/proc/self/fd/%d", o->fd);
    ssize_t n = readlink(l, buf, PATH_MAX - 1);
    if (n < 0) return NULL;
    buf[n] = 0;
#endif
    return !lstat(buf, &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev ? buf : NULL;
}
static void file_detach(Obj *o);
static u64 file_async(Cpu *c, Obj *o, bool write_op);
static void obj_free(Obj *o) {
    if (o->type==T_FILE && !o->pipe && o->fd>2) file_detach(o);
    if (o->pipe) pipe_free(o);
    if (o->shared) shared_free(o);
    if (o->type == T_FILE && o->fd > 2) {
        char t[PATH_MAX];
        const char *p = o->del ? obj_path(o, t) : NULL;
        if (p) { if (o->dir) rmdir(p); else unlink(p); }
        close(o->fd);
    } else if (o->type == T_MAP && o->fd >= 0) {
        if (o->name) mapping_drop(o);
        close(o->fd);
    }
    if (o->type == T_PORT && o->data) port_free(o->data);
    if (o->type == T_PROC && o->job) { h_put(o->job); o->job = NULL; }
    free(o->names);
    if (o->d) closedir(o->d);
    if (o->type == T_HASH || o->type == T_BKEY) {
        if (o->type == T_BKEY && o->data) { volatile u8 *key=o->data; for (int i=0;i<32;i++) key[i]=0; }
        free(o->data);
    }
    while (o->apc_head) { Apc *ap = o->apc_head; o->apc_head = ap->next; free(ap); }
    ps_cond_destroy(&o->cv);
    free(o->path); free(o->mask); free(o->name); free(o->sd);
    free(o);
}
static void h_put(Obj *o) {
    if (!o || o == &g_self_proc) return;
    pthread_mutex_lock(&g_lock);
    bool dead = --o->refs <= 0 && !(o->type == T_THREAD && !o->signaled);
    pthread_mutex_unlock(&g_lock);
    if (dead) obj_free(o);
}
static void h_put_p(Obj **p) { if (*p) h_put(*p); }
#define HOBJ __attribute__((cleanup(h_put_p))) Obj *
static bool h_close(u64 h) {
    pthread_mutex_lock(&g_lock);
    Obj *o = h_raw(h);
    if (o) { g_h[h / 4] = NULL;
        if (o->type == T_JOB && (o->max & 0x2000)) {
            u32 i = 0;
            while (i < g_hn && g_h[i] != o) i++;
            if (i == g_hn) job_end(o, 0xC000013A);
        }
        if (--o->refs > 0) o = NULL; else if (o->type == T_THREAD && !o->signaled) o = NULL; pthread_mutex_unlock(&g_lock); if (o) obj_free(o); return true; }
    pthread_mutex_unlock(&g_lock);
    return false;
}
static u64 file_obj(int fd, const char *path) {
    Obj *o = obj_new(T_FILE);
    struct stat st;
    o->fd = fd;
    o->path = path ? strdup(path) : NULL;
    o->tty = isatty(fd);
    if (!fstat(fd, &st)) o->dir = S_ISDIR(st.st_mode);
    return h_add(o);
}

/* ---- paths: C: is the bottle's drive, Z: is the host's root ---- */
static char g_c[PATH_MAX];      /* host path of C:\ */
static char *fold(Cpu *c, char *p) { /* finds a differently cased name on case-sensitive disks */
    struct stat st;
    if (!lstat(p, &st)) return p;
    char *out = tmp(c, strlen(p) + 1), *s = p;
    size_t n = 0;
    if (*s == '/') { out[n++] = '/'; while (*s == '/') s++; }
    while (*s) {
        size_t k = strcspn(s, "/");
        memcpy(out + n, s, k);
        out[n + k] = 0;
        if (lstat(out, &st)) {
            out[n] = 0;
            DIR *d = opendir(n ? out : ".");
            for (struct dirent *e; d && (e = readdir(d));) if (strlen(e->d_name) == k && !strncasecmp(e->d_name, s, k)) { memcpy(out + n, e->d_name, k); break; }
            if (d) closedir(d);
            if (!out[n]) memcpy(out + n, s, k);
        }
        n += k;
        s += k;
        while (*s == '/') s++;
        if (*s) out[n++] = '/';
        out[n] = 0;
    }
    return out;
}
static bool is_dev(const char *p, const char *name) { size_t n = strlen(name); return !strncasecmp(p, name, n) && (!p[n] || p[n] == ':' || p[n] == '.'); }
static char *host_path(Cpu *c, const char *w) {
    if (!w) return NULL;
    if (!strncmp(w, "\\\\?\\", 4) || !strncmp(w, "\\\\.\\", 4)) w += 4;
    const char *b = w;
    for (const char *p = w; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    if (is_dev(b, "NUL")) { char *t = tmp(c, 16); memcpy(t, "/dev/null", 10); return t; }
    size_t n = strlen(w) + sizeof g_c + 8;
    char *t = tmp(c, n);
    if (isalpha((u8)w[0]) && w[1] == ':') {
        bool abs = w[2] == '\\' || w[2] == '/';
        if (!abs) snprintf(t, n, "%s", w[2] ? w + 2 : ".");
        else if (up((u8)w[0]) == 'Z') snprintf(t, n, "%s", w + 2);
        else if (up((u8)w[0]) == 'C') snprintf(t, n, "%s%s", g_c, w + 2);
        else snprintf(t, n, "/nonexistent-drive%s", w + 2);
    } else if (w[0] == '\\' && w[1] != '\\') {
        char cwd[PATH_MAX];
        bool in_c = getcwd(cwd, sizeof cwd) && !strncmp(cwd, g_c, strlen(g_c));
        snprintf(t, n, "%s%s", in_c ? g_c : "", w);
    } else snprintf(t, n, "%s", w);
    size_t o = 0;
    for (size_t i = 0; t[i]; i++) { char ch = t[i] == '\\' ? '/' : t[i]; if (ch == '/' && o && t[o - 1] == '/') continue; t[o++] = ch; }
    t[o] = 0;
    while (o > 1 && t[o - 1] == '/') t[--o] = 0;
    if (ps_bias && !strncmp(t,g_c,strlen(g_c))) {
        char *path=t+strlen(g_c);
        if (!strncasecmp(path,"/windows/system32",17) && (!path[17] || path[17]=='/')) memcpy(path+9,"syswow64",8);
    }
    return fold(c, t);
}
static char *win_path(Cpu *c, const char *h) { /* absolute host path as a Windows path */
    size_t n = strlen(g_c), k = strlen(h);
    char *t = tmp(c, k + 8);
    bool in = !strncmp(h, g_c, n) && (h[n] == '/' || !h[n]);
    snprintf(t, k + 8, "%s%s", in ? "C:" : "Z:", in ? h + n : h);
    if (!t[2]) strcpy(t + 2, "\\");
    for (char *p = t; *p; p++) if (*p == '/') *p = '\\';
    return t;
}
bool ps_host_to_win(const char *h, char *out, size_t cap) {
    if (!h || !out || cap < 4) return false;
    size_t n = strlen(g_c);
    bool in = n && !strncmp(h, g_c, n) && (h[n] == '/' || !h[n]);
    snprintf(out, cap, "%s%s", in ? "C:" : "Z:", in ? h + n : h);
    if (!out[2] && cap > 3) strcpy(out + 2, "\\");
    for (char *p = out; *p; p++) if (*p == '/') *p = '\\';
    return true;
}
static char *full_path(Cpu *c, const char *w) { /* absolute, with . and .. resolved */
    char cwd[PATH_MAX] = "/";
    if (!w || !*w) return NULL;
    if (!strncmp(w, "\\\\?\\", 4)) { char *t = tmp(c, strlen(w)); strcpy(t, w); return t; }
    if (is_dev(w, "NUL")) { char *t = tmp(c, 8); strcpy(t, "\\\\.\\NUL"); return t; }
    if (!getcwd(cwd, sizeof cwd)) strcpy(cwd, "/");
    char *base = win_path(c, cwd), *t = tmp(c, strlen(base) + strlen(w) + 4);
    if ((w[0] == '\\' || w[0] == '/') && (w[1] == '\\' || w[1] == '/')) strcpy(t, w);
    else if (isalpha((u8)w[0]) && w[1] == ':') { if (w[2] == '\\' || w[2] == '/') strcpy(t, w); else sprintf(t, "%s\\%s", base, w + 2); }
    else if (w[0] == '\\' || w[0] == '/') sprintf(t, "%.2s%s", base, w);
    else sprintf(t, "%s\\%s", base, w);
    for (char *p = t; *p; p++) if (*p == '/') *p = '\\';
    bool unc = t[0] == '\\';
    char *out = tmp(c, strlen(t) + 4), *o = out, *root;
    size_t skip = 2;
    memcpy(o, t, skip);
    o += skip;
    root = o;
    bool slash = false;
    for (char *p = t + skip; *p;) {
        while (*p == '\\') p++;
        size_t k = strcspn(p, "\\");
        slash = p[k] == '\\' && !p[k + 1];
        if (k == 0) break;
        if (k == 1 && *p == '.') {}
        else if (k == 2 && p[0] == '.' && p[1] == '.') { while (o > root && *--o != '\\') {} }
        else { if (!(unc && o == root)) *o++ = '\\'; memcpy(o, p, k); o += k; }
        p += k;
    }
    if (!slash) while (o > root + 1 && (o[-1] == '.' || o[-1] == ' ')) o--;
    if (o == root || (slash && o[-1] != '\\')) *o++ = '\\';
    *o = 0;
    return out;
}
#define PATHARG(n) host_path(c, str_in(c, W, A(n)))
bool ps_dll_path(const char *name, char *out, size_t n) {
    struct stat st;
    char f[600];
    const char *b = name;
    bool full = false;
    for (const char *p = name; *p; p++) if (*p == '/' || *p == '\\') { b = p + 1; full = true; }
    snprintf(f, sizeof f, "%s%s", b, strchr(b, '.') ? "" : ".dll");
    if (full && ps_cpu) {
        char *h = host_path(ps_cpu, name);
        snprintf(out, n, "%s", h);
        if (!stat(out, &st) && S_ISREG(st.st_mode)) return true;
        snprintf(out, n, "%s.dll", h);
        if (!stat(out, &st) && S_ISREG(st.st_mode)) return true;
    }
    if (ps_system_dll(f)) return false; /* Windows' own libraries are always PicoSoft's */
    char dir[PATH_MAX], sys[PATH_MAX + 32];
    snprintf(dir, sizeof dir, "%s", ps_opt.exe);
    char *s = strrchr(dir, '/');
    if (s) *s = 0; else strcpy(dir, ".");
    snprintf(sys, sizeof sys, "%s/windows/%s", g_c, ps_bias ? "syswow64" : "system32");
    const char *dirs[] = {dir, sys, "."};
    for (int i = 0; i < 3; i++) {
        snprintf(out, n, "%s/%s", dirs[i], f);
        if (!stat(out, &st) && S_ISREG(st.st_mode)) return true;
        DIR *d = opendir(dirs[i]);
        for (struct dirent *e; d && (e = readdir(d));) if (!strcasecmp(e->d_name, f)) { snprintf(out, n, "%s/%s", dirs[i], e->d_name); closedir(d); return true; }
        if (d) closedir(d);
    }
    return false;
}
bool ps_system_dll(const char *name) {
    static const char *const k[] = {"kernel32", "kernelbase", "ntdll", "msvcrt", "ucrtbase", "user32", "gdi32", "advapi32", "shell32", "shfolder", "shlwapi", "ole32", "oleaut32", "comdlg32", "comctl32", "dwmapi", "version",
        "ws2_32", "wsock32", "bcrypt", "bcryptprimitives", "winhttp", "uxtheme", "userenv", "psapi", "winmm", "secur32", "imm32", "shcore", "rpcrt4", "mswsock", "wer", "iphlpapi", "dbghelp", "crypt32", "wintrust", "sensapi", "wininet", "msimg32", "ucrtbased", "normaliz", "wldap32", NULL};
    char b[64];
    snprintf(b, sizeof b, "%s", name);
    char *dot = strrchr(b, '.');
    if (dot && !strcasecmp(dot, ".dll")) *dot = 0;
    if (!strncasecmp(b, "api-ms-win-", 11) || !strncasecmp(b, "ext-ms-win-", 11)) return true;
    for (int i = 0; k[i]; i++) if (!strcasecmp(k[i], b)) return true;
    return false;
}

/* ---- files ---- */
#define RAWFD(o) ((o)->fd)
#define FA_RO 1u
#define FA_HIDDEN 2u
#define FA_DIR 16u
#define FA_ARCHIVE 32u
#define FA_NORMAL 128u
#define FA_LINK 1024u
static u32 attrs_of(const struct stat *st, const char *name) {
    u32 a = S_ISDIR(st->st_mode) ? FA_DIR : S_ISREG(st->st_mode) ? FA_ARCHIVE : FA_NORMAL;
    if (S_ISLNK(st->st_mode)) a = FA_LINK;
    else if (!(st->st_mode & 0222)) a |= FA_RO;
    (void)name;
    return a;
}
#ifdef __APPLE__
#define MTIM(s) (s)->st_mtimespec
#define ATIM(s) (s)->st_atimespec
#define BTIM(s) (s)->st_birthtimespec
#define CTIM(s) (s)->st_ctimespec
#else
#define MTIM(s) (s)->st_mtim
#define ATIM(s) (s)->st_atim
#define BTIM(s) (s)->st_ctim
#define CTIM(s) (s)->st_ctim
#endif
/* attributes, three times and size, as WIN32_FILE_ATTRIBUTE_DATA and the start of WIN32_FIND_DATA have them */
static void put_attr(u8 *p, const struct stat *st, const char *name) {
    u32 a = attrs_of(st, name), hi = (u32)((u64)st->st_size >> 32), lo = (u32)st->st_size;
    u64 cr = ft_of(BTIM(st)), ac = ft_of(ATIM(st)), mo = ft_of(MTIM(st));
    if (S_ISDIR(st->st_mode)) hi = lo = 0;
    memcpy(p, &a, 4); memcpy(p + 4, &cr, 8); memcpy(p + 12, &ac, 8); memcpy(p + 20, &mo, 8); memcpy(p + 28, &hi, 4); memcpy(p + 32, &lo, 4);
}
static bool own_path(const char *p, char *out) { /* absolute path of a name itself, not of what a link there points to */
    char dir[PATH_MAX], abs[PATH_MAX];
    const char *b = strrchr(p, '/');
    snprintf(dir, sizeof dir, "%.*s", b ? (int)(b == p ? 1 : b - p) : 1, b ? p : ".");
    if (!realpath(dir, abs)) return false;
    return snprintf(out, PATH_MAX, "%s/%s", strcmp(abs, "/") ? abs : "", b ? b + 1 : p) < PATH_MAX;
}
static u64 open_file(Cpu *c, char *w, u32 acc, u32 disp, u32 fl) {
    if (!w) { fail(c, E_PARAM); return ~0ull; }
    /* Do not reopen a controlling terminal or inject console diagnostics into redirected stdout. */
    if (ps_opt.headless && (!strcasecmp(w, "CONIN$") || !strcasecmp(w, "CONOUT$") || !strcasecmp(w, "CON"))) { set_err(c, E_NOFILE); return ~0ull; }
    if (!strcasecmp(w, "CONIN$")) { int fd = open("/dev/tty", O_RDWR | O_CLOEXEC); if (fd < 0) fd = dup(0); return file_obj(fd, NULL); }
    if (!strcasecmp(w, "CONOUT$") || !strcasecmp(w, "CON")) { int fd = open("/dev/tty", O_RDWR | O_CLOEXEC); if (fd < 0) fd = dup(1); return file_obj(fd, NULL); }
    if (!strncasecmp(w, "\\\\.\\pipe\\", 9) || !strncasecmp(w, "\\\\?\\pipe\\", 9)) return pipe_open(c, w, acc, disp, fl);
    char *p = host_path(c, w);
    bool rd = acc & 0x80000000u || acc & 0x10000000u || acc & 1, wr = acc & 0x40000000u || acc & 0x10000000u || acc & 6;
    int f = wr ? (rd ? O_RDWR : O_WRONLY) : O_RDONLY;
    struct stat st;
    bool there = !stat(p, &st);
    size_t wl = strlen(w);
    if (wl && (w[wl - 1] == '\\' || w[wl - 1] == '/') && !(there && S_ISDIR(st.st_mode))) { fail(c, there ? E_NAME : E_NOPATH); return ~0ull; }
    if (there && S_ISDIR(st.st_mode)) {
        if (!(fl & 0x02000000) || disp == 1 || disp == 2) { fail(c, disp == 1 ? E_EXISTS : E_ACCESS); return ~0ull; }
        f = O_RDONLY;
        disp = 3;
    }
    switch (disp) {
    case 1: f |= O_CREAT | O_EXCL; break;
    case 2: f |= O_CREAT | O_TRUNC; break;
    case 3: break;
    case 4: f |= O_CREAT; break;
    case 5: f |= O_TRUNC; break;
    default: fail(c, E_PARAM); return ~0ull;
    }
    if ((acc & 0x40000006u) == 4) f |= O_APPEND;
    bool link = (fl & 0x00200000) && !lstat(p, &st) && S_ISLNK(st.st_mode);
#ifdef O_SYMLINK
    if (link) f |= O_SYMLINK;
#elif defined O_PATH
    if (link && (disp == 3 || disp == 4)) f = O_PATH | O_NOFOLLOW;
#endif
    int fd = open(p, f | O_CLOEXEC, (fl & FA_RO) && !there ? 0444 : 0666);
    if (fd < 0) {
        u32 e = errno == EEXIST ? E_EXISTS : err_of(errno);
        if (errno == ENOENT) { char *t = tmp(c, strlen(p)); strcpy(t, p); char *s = strrchr(t, '/'); if (s && s != t) { *s = 0; if (stat(t, &st)) e = E_NOPATH; } }
        fail(c, e);
        return ~0ull;
    }
    char abs[PATH_MAX];
    u64 h = file_obj(fd, (link ? own_path(p, abs) : realpath(p, abs) != NULL) ? abs : p);
    Obj *o = h_raw(h);
    o->async = !!(fl & 0x40000000);
    o->append = f & O_APPEND;
    o->del = fl & 0x04000000;
    set_err(c, there && (disp == 2 || disp == 4) ? E_AEXISTS : 0);
    return h;
}
static bool sa_inh(u64 sa) { u32 v = 0; if (sa) memcpy(&v, (const u8 *)sa + 16, 4); return v != 0; }
AW(CreateFile) { u64 h = open_file(c, str_in(c, W, A(0)), U(1), U(4), U(5)); if (h != ~0ull && sa_inh(A(3))) { pthread_mutex_lock(&g_lock); Obj *o = h_raw(h); if (o) o->inherit = true; pthread_mutex_unlock(&g_lock); } return h; }
static u32 status_of(u32 e) { return e == 0 ? 0 : e == E_NOFILE ? 0xC0000034 : e == E_NOPATH ? 0xC000003A : e == E_ACCESS ? 0xC0000022 : e == E_EXISTS || e == E_AEXISTS ? 0xC0000035 : e == E_DIR ? 0xC0000103 : e == E_NOTEMPTY ? 0xC0000101 : e == E_PARAM ? 0xC000000D : e == E_HANDLE ? 0xC0000008 : 0xC0070000u | e; }
static u32 dos_of(u32 s) {
    static const struct { u32 s; u32 e; } t[] = {{0, 0}, {0xC0000034, 2}, {0xC000003A, 3}, {0xC0000022, 5}, {0xC0000035, 183}, {0xC0000103, 267}, {0xC0000101, 145}, {0xC000000D, 87}, {0xC0000008, 6}, {0xC0000017, 8}, {0xC0000003, 87}, {0xC0000002, 1}, {0xC00000BA, 5}, {0xC0000120, 995}, {0xC0000043, 32}, {0x103, 997}, {0xC0000011, 38}, {0xC000014B, 109}, {0x80000006, 18}, {0x80000005, 234}, {0xC0000023, 122}, {0xC0000004, 24}, {0xC000004F, 282}};
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i].s == s) return t[i].e;
    return (s & 0xFFFF0000u) == 0xC0070000u ? s & 0xffff : 317;
}
/* The native calls name a file by its folder's handle and a counted text. */
static u32 nt_open(Cpu *c, u64 out, u32 acc, const u64 *oa, u64 *iosb, u32 disp, u32 opt) {
    static const u8 how[6] = {2, 3, 1, 4, 5, 2};
    if (!oa || !out) return 0xc000000du;
    const u16 *us = (const u16 *)oa[2];
    if (!us || disp > 5) return 0xC000000D;
    u64 text;
    memcpy(&text, us + 4, 8);
    char *n = str_n(c, true, text, us[0] / 2), *w = n;
    struct stat st;
    const char *pipe_path = "\\Device\\NamedPipe\\";
    size_t prefix = strlen(pipe_path);
    if (!n) return 0xc000000du;
    if (!oa[1] && !strncasecmp(n, pipe_path, prefix)) {
        if (!n[prefix]) {
            *(u64 *)out = h_add(obj_new(T_PIPE_DIR));
            if (iosb) { iosb[0] = 0; iosb[1] = 1; }
            return 0;
        }
        n += prefix;
    } else if (oa[1]) {
        HOBJ d = h_get(c, oa[1], 0);
        if (!d) return 0xC0000008;
        if (d->type != T_PIPE_DIR) goto disk;
    } else goto disk;
    if (!*n || disp != 1) return 0xc000000du;
    char *pipe = tmp(c, strlen(n) + 10);
    sprintf(pipe, "\\\\.\\pipe\\%s", n);
    u64 handle = pipe_open(c, pipe, acc, 3, (opt & 0x30) ? 0 : 0x40000000);
    if (handle == ~0ull) return status_of(get_err(c));
    *(u64 *)out = handle;
    if (iosb) { iosb[0] = 0; iosb[1] = 1; }
    return 0;
disk:
    if (oa[1]) {
        HOBJ d = h_get(c, oa[1], T_FILE);
        if (!d || !d->path) return 0xC0000008;
        char at[PATH_MAX];
        const char *dp = obj_path(d, at);
        if (!dp) return 0xC0000034;
        char *b = win_path(c, dp);
        w = tmp(c, strlen(b) + strlen(n) + 2);
        sprintf(w, "%s%s%s", b, *n ? "\\" : "", n);
    } else if (!strncmp(n, "\\??\\", 4)) w = n + 4;
    char *h = host_path(c, w);
    bool had = !(opt & 0x200000 ? lstat(h, &st) : stat(h, &st)), dir = had && S_ISDIR(st.st_mode);
    if ((opt & 1) && had && !dir) return 0xC0000103;
    if ((opt & 0x40) && dir) return 0xC00000BA;
    if ((opt & 1) && !had && disp >= 2 && disp != 4) { if (mkdir(h, 0777)) return status_of(err_of(errno)); }
    else if (had && disp == 2) return 0xC0000035;
    if (dir || (opt & 1)) disp = 1;
    set_err(c, 0);
    u64 f = open_file(c, w, acc & 0x10000000 ? 0xC0000000 : ((acc & 1) ? 0x80000000u : 0) | ((acc & 6) ? 0x40000000u : 0) | (acc & 0xF0000000) | (acc & 0x1FFFFF), how[disp], 0x02000000 | (opt & 0x200000) | (opt & 0x1000 ? 0x04000000 : 0));
    if (f == ~0ull) return status_of(get_err(c));
    *(u64 *)out = f;
    if (iosb) { iosb[0] = 0; iosb[1] = had ? 1 : 2; }
    return 0;
}
API(NtCreateFile) { return nt_open(c, A(0), U(1), P(u64, 2), P(u64, 3), U(7), U(8)); }
API(NtOpenFile) { return nt_open(c, A(0), U(1), P(u64, 2), P(u64, 3), 1, U(5)); }
ALIAS(ZwCreateFile, NtCreateFile)
static u32 nt_done(u64 *iosb, u32 st, u64 n) { if (iosb) { iosb[0] = st; iosb[1] = n; } return st; }
API(NtQueryInformationFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1), *q = P(u64, 2);
    struct stat st;
    if (!o) return 0xC0000008;
    if (fstat(o->fd, &st)) return status_of(err_of(errno));
    switch (U(4)) {
    case 4: q[0] = ft_of(BTIM(&st)); q[1] = ft_of(ATIM(&st)); q[2] = ft_of(MTIM(&st)); q[3] = ft_of(CTIM(&st)); q[4] = attrs_of(&st, ""); return nt_done(io, 0, 40);
    case 5: q[0] = (u64)st.st_blocks * 512; q[1] = (u64)st.st_size; q[2] = (u32)st.st_nlink | (u64)(S_ISDIR(st.st_mode) ? 1 : 0) << 40; return nt_done(io, 0, 24);
    case 6: q[0] = st.st_ino; return nt_done(io, 0, 8);
    case 9: {
        char pt[PATH_MAX];
        const char *hp = obj_path(o, pt);
        char *wp = hp ? win_path(c, hp) : "\\";
        const char *rel = (isalpha((u8)wp[0]) && wp[1] == ':') ? wp + 2 : wp;
        u16 wbuf[PATH_MAX]; u32 wn = ps_utf8_to_16(rel, -1, wbuf, PATH_MAX); if (wn) wn--;
        u32 nb = wn * 2, cap = U(3);
        if (cap < 4) return nt_done(io, 0xC0000004u, 0);
        *(u32 *)q = nb;
        u32 cp = cap - 4 < nb ? cap - 4 : nb;
        if (cp) memcpy((u8 *)q + 4, wbuf, cp);
        return nt_done(io, cp < nb ? 0x80000005u : 0, 4 + cp);
    }
    case 14: q[0] = (u64)lseek(o->fd, 0, SEEK_CUR); return nt_done(io, 0, 8);
    case 8: { /* FileAccessInformation */
        int fl = fcntl(o->fd, F_GETFL);
        int am = fl < 0 ? O_RDWR : (fl & O_ACCMODE);
        u32 acc = am == O_RDONLY ? 0x00120089u : am == O_WRONLY ? 0x00120116u : 0x0012019Fu;
        *(u32 *)q = acc;
        return nt_done(io, 0, 4);
    }
    case 16: *(u32 *)q = o->async ? 0u : 0x20u; return nt_done(io, 0, 4);
    case 23: { /* FilePipeInformation */
        if (U(3) < 8) return nt_done(io, 0xC0000004u, 0);
        u32 rm = false ? 1u : 0u;
        u32 cm = false ? 1u : 0u;
        memcpy(q, &rm, 4); memcpy((u8 *)q + 4, &cm, 4);
        return nt_done(io, 0, 8);
    }
    case 24: { /* FilePipeLocalInformation */
        if (U(3) < 40) return nt_done(io, 0xC0000004u, 0);
        u32 info[10] = {0};
        info[0] = false ? 1u : 0u;
        info[1] = 2u; /* FILE_PIPE_FULL_DUPLEX */
        info[2] = 0xffffffffu;
        info[3] = 1u;
        info[4] = 65536u;
        info[6] = 65536u;
        info[7] = 65536u;
        info[8] = 3u; /* FILE_PIPE_CONNECTED_STATE */
        info[9] = false ? 1u : 0u;
        memcpy(q, info, 40);
        return nt_done(io, 0, 40);
    }
    case 18: { /* FileAllInformation */
        u32 cap = U(3);
        if (cap < 100) return nt_done(io, 0xC0000004u, 0);
        u8 *b = (u8 *)q;
        memset(b, 0, cap < 104 ? cap : 104);
        u64 cr = ft_of(BTIM(&st)), ac = ft_of(ATIM(&st)), mo = ft_of(MTIM(&st)), ch = ft_of(CTIM(&st));
        u32 attr = attrs_of(&st, "");
        u64 alloc = (u64)st.st_blocks * 512, eof = S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size;
        u32 nlink = (u32)st.st_nlink;
        u64 ino = (u64)st.st_ino;
        u64 pos = (u64)lseek(o->fd, 0, SEEK_CUR);
        if ((i64)pos < 0) pos = 0;
        u32 mode = 0x20, access_f = 0x0012019Fu;
        memcpy(b + 0, &cr, 8); memcpy(b + 8, &ac, 8); memcpy(b + 16, &mo, 8); memcpy(b + 24, &ch, 8); memcpy(b + 32, &attr, 4);
        memcpy(b + 40, &alloc, 8); memcpy(b + 48, &eof, 8); memcpy(b + 56, &nlink, 4); b[60] = o->del ? 1 : 0; b[61] = S_ISDIR(st.st_mode) ? 1 : 0;
        memcpy(b + 64, &ino, 8);
        memcpy(b + 76, &access_f, 4);
        memcpy(b + 80, &pos, 8);
        memcpy(b + 88, &mode, 4);
        char pt[PATH_MAX];
        const char *hp = obj_path(o, pt);
        char *wp = hp ? win_path(c, hp) : "\\";
        const char *rel = (isalpha((u8)wp[0]) && wp[1] == ':') ? wp + 2 : wp;
        u16 wbuf[PATH_MAX]; u32 wn = ps_utf8_to_16(rel, -1, wbuf, PATH_MAX); if (wn) wn--;
        u32 nb = wn * 2;
        memcpy(b + 96, &nb, 4);
        u32 cp = cap - 100 < nb ? cap - 100 : nb;
        if (cp) memcpy(b + 100, wbuf, cp);
        return nt_done(io, cp < nb ? 0x80000005u : 0, 100 + cp);
    }
    }
    return 0xC0000003;
}
static u32 dispose(Obj *o, u32 fl) { /* FILE_DISPOSITION flags; the name goes when the handle is closed */
    char t[PATH_MAX], up_[PATH_MAX];
    struct stat st;
    if (!(fl & 1)) { o->del = false; return 0; }
    const char *p = o->fd > 2 ? obj_path(o, t) : NULL;
    if (!p) return E_ACCESS;
    if (fstat(o->fd, &st)) return err_of(errno);
    if (!S_ISLNK(st.st_mode) && !(st.st_mode & 0222) && !(fl & 0x10)) return E_ACCESS;
    if (o->dir) {
        int fd = openat(o->fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *d = fd < 0 ? NULL : fdopendir(fd);
        if (!d) { u32 e = err_of(errno); if (fd >= 0) close(fd); return e; }
        bool any = false;
        for (struct dirent *e; !any && (e = readdir(d));) any = strcmp(e->d_name, ".") && strcmp(e->d_name, "..");
        closedir(d);
        if (any) return E_NOTEMPTY;
    }
    snprintf(up_, sizeof up_, "%s", p);
    char *s = strrchr(up_, '/');
    if (!s) return E_ACCESS;
    s[s == up_] = 0;
    if (access(up_, W_OK | X_OK)) return err_of(errno);
    o->del = true;
    return 0;
}
static u64 move(Cpu *c, const char *a, const char *b, u32 fl);
static u32 rename_open(Cpu *c, Obj *o, const u64 *q, u32 size, bool ex) { /* FILE_RENAME_INFO */
    char at[PATH_MAX], to[PATH_MAX];
    if (size < 20) return 24;
    u32 n = ((const u32 *)q)[4], fl = ex ? *(const u32 *)q : *(const u8 *)q;
    if (!n || n & 1 || n > size - 20) return E_PARAM;
    char *w = str_n(c, true, (u64)q + 20, n / 2);
    if (!strncmp(w, "\\??\\", 4)) w += 4;
    if (q[1]) {
        HOBJ d = h_get(c, q[1], T_FILE);
        const char *dp = d ? obj_path(d, at) : NULL;
        if (!dp) return E_HANDLE;
        char *b = win_path(c, dp), *j = tmp(c, strlen(b) + strlen(w) + 2);
        sprintf(j, "%s\\%s", b, w);
        w = j;
    }
    const char *p = obj_path(o, at);
    if (!p) return E_ACCESS;
    char *h = host_path(c, w);
    if (!move(c, p, h, fl & 1)) return get_err(c);
    if (own_path(h, to)) { free(o->path); o->path = strdup(to); }
    return 0;
}
API(NtSetInformationFile) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *io = P(u64, 1), *q = P(u64, 2);
    if (!o) return 0xC0000008;
    switch (U(4)) {
    case 10: case 65: return nt_done(io, status_of(rename_open(c, o, q, U(3), U(4) == 65)), 0);
    case 13: return nt_done(io, status_of(dispose(o, *(u8 *)q & 1)), 0);
    case 64: return nt_done(io, status_of(dispose(o, *(u32 *)q)), 0);
    case 14: return nt_done(io, lseek(o->fd, (off_t)q[0], SEEK_SET) < 0 ? 0xC000000D : 0, 0);
    case 20: return nt_done(io, ftruncate(o->fd, (off_t)q[0]) ? status_of(err_of(errno)) : 0, 0);
    case 19: return nt_done(io, 0, 0);
    }
    return 0xC0000003;
}
API(RtlIsDosDeviceName_U) { return 0; }
static u64 api_closesocket(Cpu *c);
static bool is_sock(u64 h);
API(CloseHandle) { if (A(0) >= ~1ull) return 1; if (is_sock(A(0))) return api_closesocket(c) == 0; return h_close(A(0)) ? 1 : fail(c, E_HANDLE); }
static int console_out(Obj *o, const void *p, size_t n) {
    size_t at = 0;
    while (at < n) {
        ssize_t k = write(o->fd, (const char *)p + at, n - at);
        if (k < 0) { if (errno == EINTR) continue; if (errno == EAGAIN) { struct pollfd pf = {o->fd, POLLOUT, 0}; poll(&pf, 1, -1); continue; } return -1; }
        at += (size_t)k;
    }
    return 0;
}
API(WriteFile) {
    u32 n = U(2);
    u64 ov = A(4);
    PUT(u32, 3, 0);
    HOBJ o = h_get(c, A(0), 0);
    int fd = o ? o->fd : -1;
    if (!o || (o->type != T_FILE)) return fail(c, E_HANDLE);
    if (ov && (o->async || o->anon_pipe)) return file_async(c,o,true);
    if (o->pipe) return pipe_io(c, A(0), true, A(1), n, A(3), ov);
    if (ov && !o->tty) {
        u64 off = ((u64 *)ov)[2];
        ssize_t k = off == ~0ull ? write(fd, P(void, 1), n) : pwrite(fd, P(void, 1), n, (off_t)off);
        if (k < 0 && errno == ESPIPE) k = write(fd, P(void, 1), n);
        if (k < 0) return fail_errno(c);
        ((u64 *)ov)[0] = 0; ((u64 *)ov)[1] = (u64)k;
        PUT(u32, 3, k);
        return 1;
    }
    if (console_out(o, P(void, 1), n)) return fail_errno(c);
    PUT(u32, 3, n);
    return 1;
}
API(ReadFile) {
    u64 ov = A(4);
    PUT(u32, 3, 0);
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0;
    if (ov && (o->async || o->anon_pipe)) return file_async(c,o,false);
    if (o->pipe) return pipe_io(c, A(0), false, A(1), U(2), A(3), ov);
    ssize_t k;
    struct stat st;
    do k = ov && !o->tty ? pread(o->fd, P(void, 1), U(2), (off_t)((u64 *)ov)[2]) : read(o->fd, P(void, 1), U(2)); while (k < 0 && errno == EINTR);
    if (k < 0 && errno == ESPIPE) k = read(o->fd, P(void, 1), U(2));
    if (k < 0) return fail_errno(c);
    PUT(u32, 3, k);
    if (ov) { ((u64 *)ov)[0] = 0; ((u64 *)ov)[1] = (u64)k; if (!k && U(2)) return fail(c, E_EOF); }
    if (!k && U(2) && !fstat(o->fd, &st) && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))) return fail(c, E_PIPE);
    return 1;
}
API(FlushFileBuffers) { HOBJ o = h_get(c, A(0), T_FILE); if (!o) return 0; if (o->pipe) return 1; /* what was written is with the reader's end already and stays there */ if (fsync(o->fd) && errno != EINVAL && errno != ENOTSUP) return fail_errno(c); return 1; }
API(SetFilePointerEx) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0;
    off_t p = lseek(o->fd, (off_t)A(1), I(3) == 0 ? SEEK_SET : I(3) == 1 ? SEEK_CUR : SEEK_END);
    if (p < 0) return fail(c, errno == EINVAL ? 131 : err_of(errno));
    PUT(i64, 2, p);
    return 1;
}
API(SetFilePointer) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0xffffffff;
    i32 *hi = P(i32, 2);
    i64 d = hi ? (i64)((u64)(u32)*hi << 32 | U(1)) : I(1);
    off_t p = lseek(o->fd, d, I(3) == 0 ? SEEK_SET : I(3) == 1 ? SEEK_CUR : SEEK_END);
    if (p < 0) { fail(c, 131); return 0xffffffff; }
    if (hi) *hi = (i32)(p >> 32);
    set_err(c, 0);
    return (u32)p;
}
API(SetEndOfFile) { HOBJ o = h_get(c, A(0), T_FILE); if (!o) return 0; off_t p = lseek(o->fd, 0, SEEK_CUR); return p < 0 || ftruncate(o->fd, p) ? fail_errno(c) : 1; }
API(GetFileSizeEx) { HOBJ o = h_get(c, A(0), T_FILE); struct stat st; if (!o) return 0; if (fstat(o->fd, &st)) return fail_errno(c); PUT(i64, 1, st.st_size); return 1; }
API(GetFileSize) { HOBJ o = h_get(c, A(0), T_FILE); struct stat st; if (!o || fstat(o->fd, &st)) return 0xffffffff; PUT(u32, 1, (u64)st.st_size >> 32); set_err(c, 0); return (u32)st.st_size; }
API(GetFileType) {
    HOBJ o = h_get(c, A(0), T_FILE);
    struct stat st;
    if (!o || fstat(o->fd, &st)) return 0;
    set_err(c, 0);
    return S_ISCHR(st.st_mode) ? 2 : S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode) ? 3 : 1;
}
API(GetFileInformationByHandle) {
    HOBJ o = h_get(c, A(0), T_FILE);
    struct stat st;
    if (!o) return 0;
    if (fstat(o->fd, &st)) return fail_errno(c);
    u8 t[36];
    u32 *q = P(u32, 1);
    put_attr(t, &st, "");
    memcpy(q, t, 28);
    q[7] = (u32)st.st_dev;
    memcpy(q + 8, t + 28, 8);
    q[10] = (u32)st.st_nlink; q[11] = (u32)((u64)st.st_ino >> 32); q[12] = (u32)st.st_ino;
    return 1;
}
static pthread_mutex_t g_list_lock = PTHREAD_MUTEX_INITIALIZER;
/* Lists an open folder, as many names as fit. The names are read at the start, so removing them meanwhile skips none. */
static u32 list_dir(Obj *o, int cls, u8 *out, u32 room) {
    bool first = cls == 11 || cls == 15 || cls == 20;
    int kind = cls - first;                                  /* 10 with short name and number, 14 plain, 19 with a long number */
    u32 head = kind == 10 ? 104 : kind == 14 ? 68 : 88, used = 0, e = 0;
    u8 *last = NULL;
    if (!o->dir) return E_PARAM;
    if (room < head + 2) return 24;
    pthread_mutex_lock(&g_list_lock);
    if (first || !o->names) {
        int fd = openat(o->fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *d = fd < 0 ? NULL : fdopendir(fd);
        if (!d) { e = err_of(errno); if (fd >= 0) close(fd); pthread_mutex_unlock(&g_list_lock); return e; }
        size_t cap = 4096;
        free(o->names);
        o->names = need(malloc(cap));
        o->names_n = o->names_at = 0;
        errno = 0;
        for (struct dirent *x; (x = readdir(d)); errno = 0) {
            size_t k = strlen(x->d_name) + 1;
            while (o->names_n + k > cap) o->names = need(realloc(o->names, cap *= 2));
            memcpy(o->names + o->names_n, x->d_name, k);
            o->names_n += k;
        }
        if (errno) e = err_of(errno);
        closedir(d);
        if (e) { free(o->names); o->names = NULL; }
    }
    while (!e && o->names_at < o->names_n) {
        const char *s = o->names + o->names_at;
        struct stat st, to;
        u16 name[1024];
        u32 at = (used + 7) & ~7u, n = (str_units(true, s) - 1) * 2;
        if (fstatat(o->fd, s, &st, AT_SYMLINK_NOFOLLOW)) { o->names_at += strlen(s) + 1; continue; } /* gone meanwhile */
        if (at > room || head + n > room - at) { if (!last) e = E_MORE; break; }
        u8 *p = out + at;
        bool link = S_ISLNK(st.st_mode);
        u32 a = attrs_of(&st, s), tag = link ? 0xA000000C : 0;
        u64 v[6] = {ft_of(BTIM(&st)), ft_of(ATIM(&st)), ft_of(MTIM(&st)), ft_of(CTIM(&st)), S_ISDIR(st.st_mode) ? 0 : (u64)st.st_size, S_ISDIR(st.st_mode) ? 0 : (u64)st.st_blocks * 512}, id = st.st_ino;
        if (link && !fstatat(o->fd, s, &to, 0) && S_ISDIR(to.st_mode)) a |= FA_DIR;
        memset(p, 0, head);
        memcpy(p + 8, v, 48);
        memcpy(p + 56, &a, 4); memcpy(p + 60, &n, 4); memcpy(p + 64, &tag, 4);
        if (kind == 10) memcpy(p + 96, &id, 8);
        if (kind == 19) { memcpy(p + 68, &tag, 4); memcpy(p + 72, &id, 8); }
        str_out(true, (u64)name, 1024, s);
        memcpy(p + head, name, n);
        if (last) { u32 d = (u32)(p - last); memcpy(last, &d, 4); }
        last = p;
        used = at + head + n;
        o->names_at += strlen(s) + 1;
    }
    pthread_mutex_unlock(&g_list_lock);
    return e ? e : last ? 0 : E_NOMORE;
}
API(GetFileInformationByHandleEx) {
    HOBJ o = h_get(c, A(0), T_FILE);
    struct stat st;
    u64 *q = P(u64, 2);
    if (!o) return 0;
    if (fstat(o->fd, &st)) return fail_errno(c);
    switch (I(1)) {
    case 0: q[0] = ft_of(BTIM(&st)); q[1] = ft_of(ATIM(&st)); q[2] = ft_of(MTIM(&st)); q[3] = ft_of(CTIM(&st)); q[4] = attrs_of(&st, ""); return 1;
    case 1: q[0] = (u64)st.st_blocks * 512; q[1] = (u64)st.st_size; q[2] = (u32)st.st_nlink | (u64)(S_ISDIR(st.st_mode) ? 1 : 0) << 40; return 1;
    case 9: q[0] = (u64)attrs_of(&st, "") | (S_ISLNK(st.st_mode) ? 0xA000000Cull << 32 : 0); return 1;
    case 18: q[0] = (u64)st.st_dev; q[1] = st.st_ino; q[2] = 0; return 1;
    case 10: case 11: case 14: case 15: case 19: case 20: { u32 e = list_dir(o, I(1), (u8 *)q, U(3)); return e ? fail(c, e) : 1; }
    }
    return fail(c, E_PARAM);
}
API(SetFileInformationByHandle) {
    HOBJ o = h_get(c, A(0), T_FILE);
    u64 *q = P(u64, 2);
    if (!o) return 0;
    switch (I(1)) {
    case 0: {
        struct timespec t[2] = {{.tv_nsec = UTIME_OMIT}, {.tv_nsec = UTIME_OMIT}};
        if (q[1]) t[0] = ts_of(q[1]);
        if (q[2]) t[1] = ts_of(q[2]);
        u32 a = (u32)q[4];
        struct stat st;
        if (a && !fstat(o->fd, &st)) fchmod(o->fd, a & FA_RO ? st.st_mode & 07555u : st.st_mode | 0200);
        return futimens(o->fd, t) ? fail_errno(c) : 1;
    }
    case 3: case 22: { u32 e = rename_open(c, o, q, U(3), I(1) == 22); return e ? fail(c, e) : 1; }
    case 4: case 21: { u32 e = dispose(o, I(1) == 4 ? *(u8 *)q & 1 : *(u32 *)q); return e ? fail(c, e) : 1; }
    case 6: return ftruncate(o->fd, (off_t)q[0]) ? fail_errno(c) : 1;
    case 5: return 1;
    }
    return fail(c, E_PARAM);
}
API(GetFileTime) { HOBJ o = h_get(c, A(0), T_FILE); struct stat st; if (!o || fstat(o->fd, &st)) return 0; PUT(u64, 1, ft_of(BTIM(&st))); PUT(u64, 2, ft_of(ATIM(&st))); PUT(u64, 3, ft_of(MTIM(&st))); return 1; }
API(SetFileTime) {
    HOBJ o = h_get(c, A(0), T_FILE);
    struct timespec t[2] = {{.tv_nsec = UTIME_OMIT}, {.tv_nsec = UTIME_OMIT}};
    if (!o) return 0;
    if (A(2)) t[0] = ts_of(*P(u64, 2));
    if (A(3)) t[1] = ts_of(*P(u64, 3));
    return futimens(o->fd, t) ? fail_errno(c) : 1;
}
API(LockFileEx) { HOBJ o = h_get(c, A(0), T_FILE); if (!o) return 0; if (flock(o->fd, (U(1) & 2 ? LOCK_EX : LOCK_SH) | (U(1) & 1 ? LOCK_NB : 0))) return fail(c, errno == EWOULDBLOCK ? 33 : err_of(errno)); return 1; }
API(LockFile) { HOBJ o = h_get(c, A(0), T_FILE); return o && !flock(o->fd, LOCK_EX | LOCK_NB) ? 1 : fail(c, 33); }
API(UnlockFileEx) { HOBJ o = h_get(c, A(0), T_FILE); return o && !flock(o->fd, LOCK_UN) ? 1 : 0; }
ALIAS(UnlockFile, UnlockFileEx)
AW(DeleteFile) { char *p = PATHARG(0); struct stat st; if (!lstat(p, &st)) { if (S_ISDIR(st.st_mode) || !(st.st_mode & 0222)) return fail(c, E_ACCESS); } return unlink(p) ? fail_errno(c) : 1; }
AW(CreateDirectory) { char *p = PATHARG(0); if (!mkdir(p, 0777)) return 1; return fail(c, errno == ENOENT ? E_NOPATH : err_of(errno)); }
AW(RemoveDirectory) { char *p = PATHARG(0); struct stat st; if (!lstat(p, &st) && S_ISLNK(st.st_mode)) return unlink(p) ? fail_errno(c) : 1; if (!rmdir(p)) return 1; return fail(c, errno == ENOTDIR ? E_DIR : err_of(errno)); }
static bool copy_file(const char *a, const char *b, bool keep) { /* sets errno */
    struct stat sa, sb;
    if (stat(a, &sa)) return false;
    if (S_ISDIR(sa.st_mode)) { errno = EACCES; return false; }
    if (!stat(b, &sb)) {
        if (sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino) { errno = EINVAL; return false; }
        if (keep) { errno = EEXIST; return false; }
    }
#ifdef __APPLE__
    if (keep ? !clonefile(a, b, 0) : (unlink(b), !clonefile(a, b, 0))) { utimes(b, NULL); return true; }
    if (errno == EEXIST && keep) return false;
#endif
    int i = open(a, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (i < 0) return false;
    if (fstat(i, &st) || S_ISDIR(st.st_mode)) { close(i); errno = EACCES; return false; }
    int o = open(b, O_WRONLY | O_CREAT | O_CLOEXEC | (keep ? O_EXCL : O_TRUNC), st.st_mode & 0777);
    if (o < 0) { int e = errno; close(i); errno = e; return false; }
    char *buf = need(malloc(1 << 18));
    ssize_t n;
    bool ok = true;
    while ((n = read(i, buf, 1 << 18)) > 0) if (write(o, buf, (size_t)n) != n) { ok = false; break; }
    int e = errno;
    free(buf); close(i); close(o);
    errno = e;
    return ok && n == 0;
}
AW(CopyFile) { return copy_file(PATHARG(0), PATHARG(1), I(2)) ? 1 : fail(c, errno == EEXIST ? E_EXISTS : err_of(errno)); }
AW(CopyFileEx) { return copy_file(PATHARG(0), PATHARG(1), U(5) & 1) ? 1 : fail(c, errno == EEXIST ? E_EXISTS : err_of(errno)); }
static u64 move(Cpu *c, const char *a, const char *b, u32 fl) {
    struct stat sa, sb;
    if (lstat(a, &sa)) return fail_errno(c);
    if (!b) return 1;
    if (!lstat(b, &sb) && !(sa.st_ino == sb.st_ino && sa.st_dev == sb.st_dev)) { if (!(fl & 1)) return fail(c, E_AEXISTS); if (S_ISDIR(sb.st_mode)) return fail(c, E_ACCESS); }
    if (!rename(a, b)) return 1;
    if (errno == EXDEV && (fl & 2) && copy_file(a, b, false)) return unlink(a) ? fail_errno(c) : 1;
    return fail_errno(c);
}
AW(MoveFileEx) { return move(c, PATHARG(0), PATHARG(1), U(2)); }
AW(MoveFile) { return move(c, PATHARG(0), PATHARG(1), 2); }
AW(ReplaceFile) { char *a = PATHARG(0), *b = PATHARG(1), *k = PATHARG(2); if (k && !copy_file(a, k, false)) return fail_errno(c); return move(c, b, a, 3); }
AW(CreateHardLink) { return link(PATHARG(1), PATHARG(0)) ? fail_errno(c) : 1; }
AW(CreateSymbolicLink) {
    char *t = str_in(c, W, A(1));
    bool abs = (t[0] && t[1] == ':') || t[0] == '\\';
    if (abs) t = host_path(c, t); else for (char *p = t; *p; p++) if (*p == '\\') *p = '/';
    return symlink(t, PATHARG(0)) ? fail_errno(c) : 1;
}
AW(GetFileAttributes) { char *p = PATHARG(0); struct stat st; if (!p || lstat(p, &st)) { fail(c, errno == ENOTDIR ? E_NOPATH : err_of(errno)); return 0xffffffff; } u32 a = attrs_of(&st, p); struct stat t; if ((a & FA_LINK) && !stat(p, &t) && S_ISDIR(t.st_mode)) a |= FA_DIR; return a; }
AW(GetFileAttributesEx) { char *p = PATHARG(0); struct stat st; if (!p || lstat(p, &st)) return fail(c, errno == ENOTDIR ? E_NOPATH : err_of(errno)); put_attr(P(u8, 2), &st, p); return 1; }
AW(SetFileAttributes) { char *p = PATHARG(0); struct stat st; if (stat(p, &st)) return fail_errno(c); return chmod(p, U(1) & FA_RO ? st.st_mode & 0555 : st.st_mode | 0200) ? fail_errno(c) : 1; }
static bool glob(const char *m, const char *s) { /* case-insensitive * and ? */
    for (; *m; m++, s++) {
        if (*m == '*') { while (*m == '*') m++; if (!*m) return true; for (; *s; s++) if (glob(m, s)) return true; return false; }
        if (!*s || (*m != '?' && low((u8)*m) != low((u8)*s))) return false;
    }
    return !*s;
}
static bool find_next(Cpu *c, Obj *o, bool w, u8 *out) {
    for (struct dirent *e; (e = readdir(o->d));) {
        if (!glob(o->mask, e->d_name)) continue;
        char p[PATH_MAX];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", o->path, e->d_name);
        if (lstat(p, &st)) continue;
        memset(out, 0, w ? 592 : 320);
        put_attr(out, &st, e->d_name);
        if (S_ISLNK(st.st_mode)) { u32 tag = 0xA000000C; memcpy(out + 36, &tag, 4); }
        str_cut(w, (u64)(out + 44), 260, e->d_name);
        return true;
    }
    set_err(c, E_NOMORE);
    return false;
}
static u64 find_first(Cpu *c, bool w, u64 name, u64 out) {
    char *g = str_in(c, w, name), *b = g;
    if (!g) { fail(c, E_PARAM); return ~0ull; }
    for (char *p = g; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    if (!*b) { fail(c, E_NOFILE); return ~0ull; }
    char *mask = strdup(b);
    *b = 0;
    char *dir = host_path(c, *g ? g : ".");
    if (!strcmp(mask, "*.*")) strcpy(mask, "*");
    Obj *o = obj_new(T_FIND);
    o->mask = mask;
    o->path = strdup(dir);
    o->d = opendir(dir);
    if (!o->d) { struct stat st; u32 e = errno == ENOENT ? E_NOPATH : errno == ENOTDIR && !stat(dir, &st) ? E_DIR : err_of(errno); obj_free(o); fail(c, e); return ~0ull; }
    if (!find_next(c, o, w, (u8 *)out)) { obj_free(o); fail(c, E_NOFILE); return ~0ull; }
    return h_add(o);
}
AW(FindFirstFile) { return find_first(c, W, A(0), A(1)); }
AW(FindFirstFileEx) { return find_first(c, W, A(0), A(2)); }
AW(FindNextFile) { HOBJ o = h_get(c, A(0), T_FIND); return o && find_next(c, o, W, P(u8, 1)); }
API(FindClose) { return h_close(A(0)) ? 1 : fail(c, E_HANDLE); }
AW(GetFullPathName) {
    char *f = full_path(c, str_in(c, W, A(0)));
    if (!f) return fail(c, E_NAME);
    u32 n = str_out(W, A(2), U(1), f);
    if (n < U(1) && A(3)) {
        u64 last = 0;
        char *s = strrchr(f, '\\');
        if (s && s[1]) { *s = 0; last = A(2) + (str_units(W, f)) * (W ? 2u : 1u); }
        *P(u64, 3) = last;
    }
    return n;
}
AW(GetLongPathName) { char *p = str_in(c, W, A(0)); struct stat st; if (stat(host_path(c, p), &st)) return fail_errno(c); return str_out(W, A(1), U(2), p); }
ALIAS(GetShortPathNameW, GetLongPathNameW) ALIAS(GetShortPathNameA, GetLongPathNameA)
AW(GetFinalPathNameByHandle) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o || !o->path) return fail(c, E_HANDLE);
    char at[PATH_MAX];
    const char *p = obj_path(o, at);
    char *w = win_path(c, p ? p : o->path), *t = tmp(c, strlen(w) + 8);
    sprintf(t, "%s%s", U(3) & 2 ? "" : "\\\\?\\", U(3) & 4 ? w + 2 : w);
    return str_out(W, A(1), U(2), t);
}
AW(GetCurrentDirectory) { char p[PATH_MAX]; if (!getcwd(p, sizeof p)) return fail_errno(c); return str_out(W, A(1), U(0), win_path(c, p)); }
AW(SetCurrentDirectory) { return chdir(PATHARG(0)) ? fail_errno(c) : 1; }
AW(GetTempPath) { return str_out(W, A(1), U(0), "C:\\users\\user\\Temp\\"); }
ALIAS(GetTempPath2W, GetTempPathW)
AW(GetTempFileName) {
    char *dir0 = str_in(c, W, A(0)), *pre0 = str_in(c, W, A(1));
    if (!dir0) return fail(c, E_PARAM);
    char *dir = strdup(dir0), *pre = pre0 ? strdup(pre0) : NULL;
    size_t l = strlen(dir);
    char *t = need(malloc(l + 32));
    u32 id = U(2) & 0xffff, res = 0;
    for (int i = 0; i < 65536; i++) {
        u32 k = id ? id : ((u32)(now_ns() >> 10) + (u32)i) & 0xffff;
        if (!k) continue;
        snprintf(t, l + 32, "%s%s%.3s%x.tmp", dir, l && dir[l - 1] == '\\' ? "" : "\\", pre ? pre : "", k);
        if (!id) {
            int fd = open(host_path(c, t), O_CREAT | O_EXCL | O_RDWR, 0666);
            if (fd < 0) { if (errno == EEXIST) continue; free(t); free(pre); free(dir); return fail_errno(c); }
            close(fd);
        }
        str_out(W, A(3), 260, t);
        res = k;
        break;
    }
    free(t); free(pre); free(dir);
    return res ? res : fail(c, E_EXISTS);
}
AW(GetWindowsDirectory) { return str_out(W, A(0), U(1), "C:\\windows"); }
AW(GetSystemWow64Directory) { return str_out(W, A(0), U(1), "C:\\windows\\SysWOW64"); }
AW(GetSystemDirectory) { return str_out(W, A(0), U(1), ps_bias ? "C:\\windows\\SysWOW64" : "C:\\windows\\system32"); }
ALIAS(GetSystemWindowsDirectoryW, GetWindowsDirectoryW)
API(GetLogicalDrives) { return 1u << 2 | 1u << 25; }
AW(GetDriveType) { char *p = str_in(c, W, A(0)); u32 d = p ? up((u8)p[0]) : 'C'; return d == 'C' || d == 'Z' ? 3 : 1; }
API(GetVolumeInformationByHandleW) { if (A(1)) str_cut(true, A(1), U(2), "PicoSoft"); PUT(u32, 3, 0x5049434F); PUT(u32, 4, 255); PUT(u32, 5, 0x80000 | 7); if (A(6)) str_cut(true, A(6), U(7), "NTFS"); return 1; }
API(GetUserProfileDirectoryW) { u32 *n = P(u32, 2), k = 14; if (!A(1) || *n < k) { *n = k; return fail(c, E_BUF); } str_cut(true, A(1), *n, "C:\\users\\user"); *n = k; return 1; }
AW(GetVolumeInformation) { if (A(1)) str_cut(W, A(1), U(2), "PicoSoft"); PUT(u32, 3, 0x5049434F); PUT(u32, 4, 255); PUT(u32, 5, 0x80000 | 7); if (A(6)) str_cut(W, A(6), U(7), "NTFS"); return 1; }
AW(GetDiskFreeSpaceEx) {
    char *p = A(0) ? PATHARG(0) : g_c;
#include <sys/statvfs.h>
    struct statvfs v;
    if (statvfs(p, &v)) return fail_errno(c);
    PUT(u64, 1, (u64)v.f_bavail * v.f_frsize); PUT(u64, 2, (u64)v.f_blocks * v.f_frsize); PUT(u64, 3, (u64)v.f_bfree * v.f_frsize);
    return 1;
}
AW(CreateFileMapping) {
    HOBJ f = A(0) == ~0ull ? NULL : h_get(c, A(0), T_FILE);
    u64 size = (u64)U(3) << 32 | U(4);
    if (A(0) != ~0ull && !f) return 0;
    struct stat st = {0};
    if (f && fstat(f->fd, &st)) return fail_errno(c);
    if (!size) size = (u64)st.st_size;
    const char *name = str_in(c, W, A(5));
    if (name && *name) return mapping_named(c, name, size, U(2), true, f);
    if (!size) return fail(c, 1006);
    if (f && (u64)st.st_size < size && ftruncate(f->fd, (off_t)size)) return fail_errno(c);
    Obj *o = obj_new(T_MAP);
    o->size = size;
    o->inherit = sa_inh(A(1));
    o->max = I(2) & 0xff;
    if (f) {
        o->fd = fcntl(f->fd, F_DUPFD_CLOEXEC, 3);
        if (o->fd < 0) { obj_free(o); return fail_errno(c); }
    } else { /* shared memory without a file */
        char t[] = "/tmp/picosoft-map-XXXXXX";
        o->fd = mkstemp(t);
        if (o->fd < 0) { obj_free(o); return fail_errno(c); }
        unlink(t);
        fcntl(o->fd, F_SETFD, FD_CLOEXEC);
        if (ftruncate(o->fd, (off_t)size)) { obj_free(o); return fail_errno(c); }
    }
    set_err(c, 0);
    return h_add(o);
}
AW(OpenFileMapping) {
    const char *name = str_in(c, W, A(2));
    return !name || !*name ? fail(c, E_PARAM) : mapping_named(c, name, 0, U(0), false, NULL);
}
typedef struct Region { struct Region *next; u64 base, size; u32 prot, type; u16 *commit; Obj *mapping; bool had_code; } Region; /* commit: protection (incl. PAGE_GUARD) per 4 KB, zero if reserved */
static Region *g_regions;
static pthread_rwlock_t g_rl = PTHREAD_RWLOCK_INITIALIZER;
static void region_add(u64 b, u64 n, u32 prot, u32 type, bool commit_all, Obj *mapping) {
    Region *r = need(calloc(1, sizeof *r));
    r->mapping = mapping;
    r->had_code = commit_all && (prot & 0xf0);
    r->base = b; r->size = n; r->prot = prot; r->type = type; r->commit = need(calloc(n / 4096 + 1, sizeof(u16)));
    if (commit_all) { u16 pv = (u16)(prot & 0x3ffu); for (u64 i = 0; i < n / 4096; i++) r->commit[i] = pv; }
    pthread_rwlock_wrlock(&g_rl);
    r->next = g_regions; g_regions = r;
    pthread_rwlock_unlock(&g_rl);
}
static Region *region_at(u64 a) { for (Region *r = g_regions; r; r = r->next) if (a - r->base < r->size) return r; return NULL; }
static u64 g_pg;
API(MapViewOfFile) {
    HOBJ o = h_get(c, A(0), T_MAP);
    u64 off = (u64)U(2) << 32 | U(3), n = A(4);
    if (!o) return 0;
    if (off >= o->size) return fail(c, E_PARAM);
    if (!n) n = o->size - off;
    if (n > o->size - off) return fail(c, E_PARAM);
    u64 pre = off & (g_pg - 1);
    bool wr = U(1) & 2, cow = (U(1) & 1) && !(U(1) & 2);
    void *p = mmap(NULL, n + pre, PROT_READ | (wr || cow ? PROT_WRITE : 0), cow ? MAP_PRIVATE : MAP_SHARED, o->fd, (off_t)(off - pre));
    if (p == MAP_FAILED) return fail_errno(c);
    u64 rlen = (n + pre + g_pg - 1) & ~(g_pg - 1);
    region_add((u64)p, rlen, wr ? 4 : 2, 0x40000, true, o);
    o = NULL; /* the view owns this reference */
    return (u64)p + pre;
}
static u64 region_free(u64 a, bool exact) {
    pthread_rwlock_wrlock(&g_rl);
    for (Region **p = &g_regions; *p; p = &(*p)->next)
        if (exact ? (*p)->base == a : (a - (*p)->base < (*p)->size)) {
            Region *r = *p; *p = r->next;
            bool code = r->had_code; /* never scan untouched pages of large reservations */
            pthread_rwlock_unlock(&g_rl);
            if (code) ps_code_changed();
            munmap((void *)r->base, r->size); h_put(r->mapping); free(r->commit); free(r); return 1;
        }
    pthread_rwlock_unlock(&g_rl);
    return 0;
}
API(UnmapViewOfFile) { return region_free(A(0), false) ? 1 : fail(c, 487); }
API(FlushViewOfFile) {
    u64 a = A(0) & ~(g_pg - 1), len = 0;
    pthread_rwlock_rdlock(&g_rl);
    Region *r = region_at(A(0));
    if (r) len = r->base + r->size - a;
    pthread_rwlock_unlock(&g_rl);
    return len && !msync((void *)a, len, MS_SYNC) ? 1 : fail(c, 487);
}
API(DeviceIoControl) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (o && U(1) == 0x900A8 && o->path) { /* read where a link points */
        char t[PATH_MAX];
        ssize_t n = readlink(o->path, t, sizeof t - 1);
        if (n < 0) return fail(c, 4390);
        t[n] = 0;
        char *w = t[0] == '/' ? win_path(c, t) : t;
        for (char *p = w; *p; p++) if (*p == '/') *p = '\\';
        u16 *u = wide_dup(w);
        u32 b = (u32)len16(u) * 2, need_n = 20 + b * 2 + 4;
        u8 *q = P(u8, 4);
        if (U(5) < need_n) { free(u); return fail(c, E_BUF); }
        memset(q, 0, need_n);
        u32 tag = 0xA000000C, rel = t[0] != '/';
        u16 h[6] = {(u16)(need_n - 8), 0, 0, (u16)b, (u16)(b + 2), (u16)b};
        memcpy(q, &tag, 4); memcpy(q + 4, h, 12); memcpy(q + 16, &rel, 4); memcpy(q + 20, u, b); memcpy(q + 20 + b + 2, u, b);
        free(u);
        PUT(u32, 6, need_n);
        return 1;
    }
    return fail(c, E_FUNC);
}

/* ---- console ---- */
static u64 g_std[3];
void ps_std_handles(void *dest) { memcpy(dest, g_std, sizeof g_std); }
static int std_ix(u32 n) { return n == (u32)-10 ? 0 : n == (u32)-11 ? 1 : n == (u32)-12 ? 2 : -1; }
API(GetStdHandle) { int i = std_ix(U(0)); if (i < 0) { fail(c, E_HANDLE); return ~0ull; } return g_std[i]; }
API(SetStdHandle) { int i = std_ix(U(0)); if (i < 0) return fail(c, E_HANDLE); g_std[i] = A(1); return 1; }
static u32 g_cmode[2] = {0x1F7, 7};
API(GetConsoleMode) { HOBJ o = h_get(c, A(0), T_FILE); if (!o || !o->tty) return fail(c, E_HANDLE); PUT(u32, 1, g_cmode[o->fd != 0]); return 1; }
#include <termios.h>
static struct termios g_tio;
static bool g_tio_set;
API(SetConsoleMode) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o || !o->tty) return fail(c, E_HANDLE);
    g_cmode[o->fd != 0] = U(1);
    if (o->fd == 0) {
        struct termios t;
        if (!tcgetattr(0, &t)) {
            if (!g_tio_set) { g_tio = t; g_tio_set = true; }
            t.c_lflag = (t.c_lflag & ~(tcflag_t)(ICANON | ECHO | ISIG)) | (U(1) & 2 ? ICANON : 0) | (U(1) & 4 ? ECHO : 0) | (U(1) & 1 ? ISIG : 0);
            tcsetattr(0, TCSANOW, &t);
        }
    }
    return 1;
}
API(WriteConsoleW) { HOBJ o = h_get(c, A(0), T_FILE); if (!o) return 0; char *s = str_n(c, true, A(1), U(2)); if (console_out(o, s, strlen(s))) return fail_errno(c); PUT(u32, 3, U(2)); return 1; }
API(WriteConsoleA) { HOBJ o = h_get(c, A(0), T_FILE); if (!o) return 0; if (console_out(o, P(void, 1), U(2))) return fail_errno(c); PUT(u32, 3, U(2)); return 1; }
AW(ReadConsole) {
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o) return 0;
    char *b = tmp(c, U(2) + 2);
    ssize_t n = read(o->fd, b, U(2) > 1 ? U(2) - 1 : U(2));
    if (n < 0) return fail_errno(c);
    if (n && b[n - 1] == '\n' && (g_cmode[0] & 2) && U(2) > 1) { b[n - 1] = '\r'; b[n++] = '\n'; }
    if (W) PUT(u32, 3, ps_utf8_to_16(b, n, P(u16, 1), U(2))); else { memcpy(P(void, 1), b, (size_t)n); PUT(u32, 3, n); }
    return 1;
}
API(GetConsoleScreenBufferInfo) {
    struct winsize ws = {.ws_row = 25, .ws_col = 80};
    HOBJ o = h_get(c, A(0), T_FILE);
    if (!o || !o->tty) return fail(c, E_HANDLE);
    ioctl(o->fd, TIOCGWINSZ, &ws);
    i16 v[11] = {(i16)ws.ws_col, (i16)ws.ws_row, 0, 0, 7, 0, 0, (i16)(ws.ws_col - 1), (i16)(ws.ws_row - 1), (i16)ws.ws_col, (i16)ws.ws_row};
    memcpy(P(void, 1), v, 22);
    return 1;
}
CONST(GetConsoleOutputCP, 65001) CONST(GetConsoleCP, 65001) CONST(SetConsoleOutputCP, 1) CONST(SetConsoleCP, 1) CONST(SetConsoleCtrlHandler, 1) CONST(SetConsoleTextAttribute, 1)
CONST(SetConsoleCursorPosition, 1) CONST(AllocConsole, 1) CONST(AttachConsole, 1) CONST(FreeConsole, 1) CONST(GetConsoleWindow, 0) CONST(FlushConsoleInputBuffer, 1)
API(GetConsoleProcessList) {
    if (ps_opt.headless || !isatty(0)) return fail(c, E_HANDLE);
    if (!U(1) || !A(0)) return fail(c, E_PARAM);
    *P(u32, 0) = (u32)getpid();
    return 1;
}
API(GetNumberOfConsoleInputEvents) { HOBJ o = h_get(c, A(0), T_FILE); if (!o || !o->tty) return fail(c, E_HANDLE); struct pollfd p = {o->fd, POLLIN, 0}; PUT(u32, 1, poll(&p, 1, 0) > 0 ? 1 : 0); return 1; }
API(ReadConsoleInputW) { /* one key press per character */
    u8 b;
    ssize_t n = read(0, &b, 1);
    if (n < 0) return fail_errno(c);
    PUT(u32, 3, n);
    if (n) { u8 *r = P(u8, 1); memset(r, 0, 20); r[0] = 1; r[4] = 1; r[8] = 1; u16 vk = b == '\n' ? 13 : (u16)up(b), ch = b == '\n' ? 13 : b; memcpy(r + 10, &vk, 2); memcpy(r + 14, &ch, 2); }
    return 1;
}
API(PeekNamedPipe) { HOBJ o = h_get(c, A(0), T_FILE); int n = 0; if (o && o->pipe) return pipe_peek(c, A(0), A(1), U(2), A(3), A(4), A(5)); if (!o || ioctl(o->fd, FIONREAD, &n)) return fail(c, E_HANDLE); struct pollfd p = {o->fd, POLLIN, 0}; if (!n && poll(&p, 1, 0) > 0 && (p.revents & POLLHUP)) return fail(c, E_PIPE); PUT(u32, 3, 0); PUT(u32, 4, n); PUT(u32, 5, 0); return 1; }
API(CreatePipe) { int f[2]; if (pipe(f)) return fail_errno(c); fcntl(f[0], F_SETFD, FD_CLOEXEC); fcntl(f[1], F_SETFD, FD_CLOEXEC); u64 a=file_obj(f[0],NULL),b=file_obj(f[1],NULL);
    bool inh = sa_inh(A(2));
    pthread_mutex_lock(&g_lock); h_raw(a)->anon_pipe=h_raw(b)->anon_pipe=true; h_raw(a)->inherit=h_raw(b)->inherit=inh; pthread_mutex_unlock(&g_lock);
    *P(u64,0)=a; *P(u64,1)=b; return 1; }
static u64 dup_handle(Cpu *c) {
    u64 h = A(1);
    HOBJ o = h_get(c, h, 0);
    if (!o) return 0;
    /* Never create a host descriptor without a receiving handle. A leaked
     * pipe writer keeps the reader blocked after the last child exits. */
    if (!A(3)) return fail(c, E_PARAM);
    if (o->type == T_FILE && !o->pipe) { int fd = fcntl(o->fd, F_DUPFD_CLOEXEC, 3); if (fd < 0) return fail_errno(c); PUT(u64, 3, file_obj(fd, o->path)); }
    else if (o == &g_self_proc) PUT(u64, 3, ~0ull);
    else PUT(u64, 3, h_add(o));
    return 1;
}
API(DuplicateHandle) { /* option 1 closes the source, also when no copy is asked for */
    u64 from = A(1);
    bool end = U(6) & 1;
    if (end && (!A(2) || !A(3))) return h_close(from) ? 1 : fail(c, E_HANDLE);
    u64 r = dup_handle(c);
    if (r && A(3) && U(5)) { pthread_mutex_lock(&g_lock); Obj *o = h_raw(*P(u64, 3)); if (o) o->inherit = true; pthread_mutex_unlock(&g_lock); }
    if (end && from < ~1ull) h_close(from);
    return r;
}
static int sock_fd(u64 h);
API(SetHandleInformation) { if (is_sock(A(0))) { int fd = sock_fd(A(0)); int fl = fcntl(fd, F_GETFD); if (fl < 0) return fail(c, E_HANDLE); if (U(1) & 1) fcntl(fd, F_SETFD, (U(2) & 1) ? (fl & ~FD_CLOEXEC) : (fl | FD_CLOEXEC)); return 1; } HOBJ o = h_get(c, A(0), 0); if (!o) return 0; if (U(1) & 1) o->inherit = U(2) & 1; return 1; }
API(GetHandleInformation) { if (is_sock(A(0))) { int fd = sock_fd(A(0)); int fl = fcntl(fd, F_GETFD); if (fl < 0) return fail(c, E_HANDLE); PUT(u32, 1, (fl & FD_CLOEXEC) ? 0 : 1); return 1; } HOBJ o = h_get(c, A(0), 0); if (!o) return 0; PUT(u32, 1, o->inherit); return 1; }
API(OutputDebugStringA) { (void)c; return 0; }
ALIAS(OutputDebugStringW, OutputDebugStringA)

/* ---- environment and command line ---- */
static char **g_env, **g_cenv;
static int g_envn;
static void env_sync_locked(void);
static pthread_mutex_t g_env_lock = PTHREAD_MUTEX_INITIALIZER;
static int env_find(const char *k, size_t n) {
    /* Most lookups while importing the host environment miss. Avoid a
     * locale-aware comparison for keys with different ASCII initials. */
    for (int i = 0; i < g_envn; i++) {
        const char *s = g_env[i];
        if (n && (u8)*s < 128 && (u8)*k < 128 && ((*s ^ *k) & ~32)) continue;
        if (!strncasecmp(s, k, n) && s[n] == '=') return i;
    }
    return -1;
}
static void env_set(const char *k, const char *v) {
    pthread_mutex_lock(&g_env_lock);
    size_t n = strlen(k);
    int i = env_find(k, n);
    if (!v) { if (i >= 0) { memmove(g_env + i, g_env + i + 1, (size_t)(g_envn - i) * sizeof *g_env); g_envn--; } }
    else {
        size_t size = strlen(v) + 1;
        char *t = need(malloc(n + size + 1));
        memcpy(t, k, n); t[n] = '='; memcpy(t + n + 1, v, size);
        if (i < 0) { g_env = need(realloc(g_env, (size_t)(g_envn + 2) * sizeof *g_env)); i = g_envn++; g_env[g_envn] = NULL; }
        g_env[i] = t; /* the old text may still be in use by the C library's getenv */
    }
    if (g_cenv) env_sync_locked();
    pthread_mutex_unlock(&g_env_lock);
}
static const char *env_get(const char *k) { pthread_mutex_lock(&g_env_lock); int i = env_find(k, strlen(k)); const char *v = i < 0 ? NULL : g_env[i] + strlen(k) + 1; pthread_mutex_unlock(&g_env_lock); return v; }
AW(GetEnvironmentVariable) { char *k = str_in(c, W, A(0)); const char *v = k ? env_get(k) : NULL; if (!v) return fail(c, 203); set_err(c, 0); return str_out(W, A(1), U(2), v); }
AW(SetEnvironmentVariable) { char *k = str_in(c, W, A(0)); if (!k || !*k || strchr(k + 1, '=')) return fail(c, E_PARAM); env_set(k, str_in(c, W, A(1))); return 1; }
static int env_cmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
AW(GetEnvironmentStrings) {
    size_t n = 1, at = 0;
    pthread_mutex_lock(&g_env_lock);
    if (g_envn) qsort(g_env, (size_t)g_envn, sizeof *g_env, env_cmp);
    /* UTF-16 never needs more units than the UTF-8 input has bytes. */
    for (int i = 0; i < g_envn; i++) n += strlen(g_env[i]) + 1;
    u8 *b = need(calloc(n + 1, W ? 2 : 1));
    for (int i = 0; i < g_envn; i++) {
        u32 k = (u32)strlen(g_env[i]) + 1;
        if (W) k = ps_utf8_to_16(g_env[i], -1, (u16 *)(void *)b + at, k);
        else memcpy(b + at, g_env[i], k);
        at += k;
    }
    pthread_mutex_unlock(&g_env_lock);
    return (u64)b;
}
ALIAS(GetEnvironmentStrings, GetEnvironmentStringsA)
API(FreeEnvironmentStringsW) { free(P(void, 0)); return 1; }
ALIAS(FreeEnvironmentStringsA, FreeEnvironmentStringsW)
static char *expand_env_alloc(const char *s) {
    size_t cap = strlen(s) + 1, n = 0;
    char *o = need(malloc(cap));
    for (const char *p = s; *p;) {
        const char *e = *p == '%' ? strchr(p + 1, '%') : NULL;
        const char *v = NULL;
        if (e && e > p + 1) {
            size_t kl = (size_t)(e - p - 1);
            char *k = need(malloc(kl + 1));
            memcpy(k, p + 1, kl);
            k[kl] = 0;
            v = env_get(k);
            free(k);
        }
        size_t l = v ? strlen(v) : 1;
        if (n + l + 1 > cap) { cap = (cap + l + 1) * 2; o = need(realloc(o, cap)); }
        memcpy(o + n, v ? v : p, l);
        n += l;
        p = v ? e + 1 : p + 1;
    }
    o[n] = 0;
    return o;
}
AW(ExpandEnvironmentStrings) {
    char *s0 = str_in(c, W, A(0));
    if (!s0) return fail(c, E_PARAM);
    char *o = expand_env_alloc(s0);
    u32 k = str_units(W, o);
    str_out(W, A(1), U(2), o);
    free(o);
    return k;
}
static char *g_cmd, *g_pgmptr;
static u16 *g_cmdw, *g_wpgmptr;
API(GetCommandLineW) { return (u64)g_cmdw; }
API(GetCommandLineA) { return (u64)g_cmd; }
static char **split_args(const char *s, int *n) { /* the C runtime's rules for quotes and backslashes */
    char **v = need(calloc(strlen(s) / 2 + 3, sizeof *v)), *o = need(malloc(strlen(s) * 2 + 2));
    *n = 0;
    bool first = true;
    while (*s == ' ' || *s == '\t') s++;
    while (*s || first) {
        bool q = false;
        v[(*n)++] = o;
        while (*s && (q || (*s != ' ' && *s != '\t'))) {
            size_t b = 0;
            while (!first && *s == '\\') { b++; s++; }
            if (*s == '"') {
                for (size_t i = 0; i < b / 2; i++) *o++ = '\\';
                if (b & 1) *o++ = '"';
                else if (!first && q && s[1] == '"') { *o++ = '"'; s++; }
                else q = !q;
                s++;
            } else { while (b--) *o++ = '\\'; if (*s && (q || (*s != ' ' && *s != '\t'))) *o++ = *s++; }
        }
        *o++ = 0;
        first = false;
        while (*s == ' ' || *s == '\t') s++;
    }
    return v;
}
API(CommandLineToArgvW) {
    int n;
    char **v = split_args(str_in(c, true, A(0)), &n);
    size_t t = 0;
    for (int i = 0; i < n; i++) t += str_units(true, v[i]);
    u64 *r = need(malloc((size_t)(n + 1) * 8 + t * 2));
    u16 *w = (u16 *)(void *)(r + n + 1);
    for (int i = 0; i < n; i++) { u32 k = str_units(true, v[i]); r[i] = (u64)w; ps_utf8_to_16(v[i], -1, w, k); w += k; }
    r[n] = 0;
    free(v[0]); free(v);
    PUT(i32, 1, n);
    return (u64)r;
}

/* ---- memory ---- */
API(GetProcessHeap) { return 0x10000; }
static u64 api_RaiseException(Cpu *c);
#include "picosoft_heap.inc"
API(HeapSetInformation) { return fail(c,E_UNSUP); }
API(HeapLock) { return fail(c,E_UNSUP); }
API(HeapUnlock) { return fail(c,E_UNSUP); }
API(HeapCompact) { return fail(c,E_UNSUP); }
static void *zalloc(u64 n, bool zero) { if (n > 1ull << 46) return NULL; return zero ? calloc(1, n ? n : 1) : malloc(n ? n : 1); }
API(HeapAlloc) {
    if (A(0) != 0x10000) return heap_op(c, HEAP_NEW);
    void *p = zalloc(A(2), U(1) & 8); return p ? (u64)p : fail(c, E_MEM); }
API(HeapReAlloc) {
    if (A(0) != 0x10000) return heap_op(c, HEAP_RESIZE);
    u64 n = A(3), old = block_size(P(void, 2));
    if (U(1) & 16) return n <= old ? A(2) : 0;
    u8 *p = realloc(P(void, 2), n ? n : 1);
    if (!p) return fail(c, E_MEM);
    if ((U(1) & 8) && n > old) memset(p + old, 0, n - old);
    return (u64)p;
}
API(HeapFree) {
    if (A(0) != 0x10000) return heap_op(c, HEAP_DELETE);
    free(P(void, 2)); return 1; }
API(HeapSize) {
    if (A(0) != 0x10000) return heap_op(c, HEAP_SIZE);
    return block_size(P(void, 2)); }
API(LocalAlloc) { return (u64)zalloc(A(1), U(0) & 0x40); }
API(LocalReAlloc) { return (u64)realloc(P(void, 0), A(1) ? A(1) : 1); }
API(LocalFree) { free(P(void, 0)); return 0; }
API(LocalSize) { return block_size(P(void, 0)); }
API(GlobalLock) { return A(0); }
ALIAS(GlobalAlloc, LocalAlloc) ALIAS(GlobalFree, LocalFree) ALIAS(GlobalReAlloc, LocalReAlloc) ALIAS(GlobalSize, LocalSize) ALIAS(LocalLock, GlobalLock) ALIAS(GlobalHandle, GlobalLock) CONST(GlobalUnlock, 1) CONST(LocalUnlock, 1)
API(GlobalMemoryStatusEx) {
    u64 t = (u64)sysconf(_SC_PHYS_PAGES) * (u64)sysconf(_SC_PAGESIZE), *q = P(u64, 0);
    ((u32 *)q)[1] = 50; q[1] = t; q[2] = t / 2; q[3] = t * 2; q[4] = t; q[5] = 1ull << 47; q[6] = 1ull << 46; q[7] = 0;
    return 1;
}
static int prot_of(u32 p) {
    if (p & 0x100) return PROT_NONE;
    p &= 0xff;
    if (p == 1) return PROT_NONE;
    int pr = PROT_READ;
    if (p == 4 || p == 8 || p == 0x40 || p == 0x80) pr |= PROT_WRITE;
    if (p == 0x10 || p == 0x20 || p == 0x40 || p == 0x80) pr |= PROT_EXEC;
    return pr;
}
static void protect(u64 a, u64 n, int prot) { /* whole host pages only; a shared page stays open */
    u64 lo = (a + g_pg - 1) & ~(g_pg - 1), hi = (a + n) & ~(g_pg - 1);
    if (prot & PROT_WRITE) { lo = a & ~(g_pg - 1); hi = (a + n + g_pg - 1) & ~(g_pg - 1); }
    if (hi > lo && mprotect((void *)lo, hi - lo, prot) && (prot & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC))
        mprotect((void *)lo, hi - lo, PROT_READ | PROT_WRITE);
}
/* macOS may group four guest pages into one hardware page. Apply the
 * union of their permissions; instruction fetch still checks each page. */
static bool region_protect(Region *r, u64 lo, u64 hi, u16 prot) {
    if (prot & 0xf0) r->had_code = true;
    u64 page = lo & ~(g_pg-1);
    while (page < hi) {
        int perms = 0;
        u64 end = page+g_pg;
        if (page >= lo && end <= hi) {
            end = hi & ~(g_pg-1);
            if (prot) perms = prot_of(prot);
        } else for (u64 p=page; p<end; p+=4096) {
            u16 value = p >= lo && p < hi ? prot : r->commit[(p-r->base)/4096];
            if (value) perms |= prot_of(value);
        }
        if (!ps_cpu->native) perms &= ~PROT_EXEC;
        if (mprotect((void *)page,end-page,perms)) return false;
        page = end;
    }
    for (u64 p = lo; p < hi; p += 4096) r->commit[(p - r->base) / 4096] = prot;
    return true;
}
/* A guest can switch to a stack reserved with VirtualAlloc. Grow only
 * within the reservation recorded in this thread's TEB. A mixed host
 * page can hide several Windows guard pages before the first fault. */
bool ps_grow_stack(Cpu *c, u64 addr) {
    u64 base, hi, limit;
    memcpy(&base, c->teb + 0x1478, 8);
    memcpy(&hi, c->teb + 8, 8);
    memcpy(&limit, c->teb + 16, 8);
    if (base == c->stack_map || addr < base + 4096 || addr >= limit || limit > hi || (limit & 4095)) return false;
    pthread_rwlock_wrlock(&g_rl);
    Region *r = region_at(addr);
    bool ok = false;
    if (r && r->base == base && r->type == 0x20000 && hi == base + r->size && limit > base) {
        u64 p = limit;
        while (p > base && r->commit[(p - base)/4096 - 1] == 0x104) p -= 4096;
        u64 lo = addr & ~4095ull;
        /* The first touch below a mixed guard page can be one guest
         * page beyond the guard. Then align the limit to a host page. */
        bool hidden = lo + 4096 == p && !(p & (g_pg - 1)) && limit - p < g_pg;
        u64 next = lo & ~(g_pg - 1);
        bool clear = true;
        for (u64 at = next; at < p && clear; at += 4096) clear = !r->commit[(at - base)/4096];
        if (p < limit && (lo >= p || hidden) && clear && next > base) {
            ok = region_protect(r, next, limit, 4);
            if (ok) {
                memcpy(c->teb + 16, &next, 8);
                if (next > base + g_pg && !r->commit[(next - base)/4096 - 1])
                    region_protect(r, next - 4096, next, 0x104);
            }
        }
    }
    pthread_rwlock_unlock(&g_rl);
    return ok;
}
bool ps_check_guard(u64 addr) {
    pthread_rwlock_wrlock(&g_rl);
    Region *r = region_at(addr);
    if (!r || !r->commit) { pthread_rwlock_unlock(&g_rl); return false; }
    u64 idx = (addr - r->base) / 4096;
    u16 cur = r->commit[idx];
    if (!(cur & 0x100)) { pthread_rwlock_unlock(&g_rl); return false; }
    u16 np = cur & ~0x100u;
    u64 pg = addr & ~4095ull;
    region_protect(r, pg, pg + 4096, np);
    pthread_rwlock_unlock(&g_rl);
    return true;
}
API(VirtualAlloc) {
    u64 a = A(0), n = A(1);
    u32 t = U(2), prot = U(3);
    if (!n || n > 1ull << 46) return fail(c, E_PARAM);
    if (a && !(t & 0x2000)) {
        pthread_rwlock_wrlock(&g_rl);
        Region *r = region_at(a);
        if (!r) { pthread_rwlock_unlock(&g_rl); return fail(c, 487); }
        u64 lo = a & ~4095ull, hi = (a + n + 4095) & ~4095ull;
        if (hi < lo || hi > r->base + r->size) { pthread_rwlock_unlock(&g_rl); return fail(c, 487); }
        /* Non-executable heap commits (common in Go) do not invalidate
         * the process-wide translated code pool. Check both directions. */
        bool code = prot & 0xf0;
        for (u64 p=lo; r->had_code && !code && p<hi; p+=4096) code = r->commit[(p-r->base)/4096] & 0xf0;
        bool ok = region_protect(r,lo,hi,(u16)(prot & 0x3ffu));
        pthread_rwlock_unlock(&g_rl);
        if (!ok) return fail_errno(c);
        if (code) ps_code_changed();
        return lo;
    }
    n = (n + (a & 0xffff) + 65535) & ~65535ull;
    a &= ~0xffffull;
    int pr = t & 0x1000 ? prot_of(prot) : PROT_NONE;
    if (!c->native) pr &= ~PROT_EXEC;
    int mflags = MAP_PRIVATE | MAP_ANON | MAP_NORESERVE;
    u8 *p = MAP_FAILED;
    if (a) {
#if defined(__APPLE__)
        mach_vm_address_t ma = (mach_vm_address_t)a;
        if (mach_vm_allocate(mach_task_self(), &ma, (mach_vm_size_t)n, VM_FLAGS_FIXED) == KERN_SUCCESS) {
            p = (u8 *)ma;
            if (mprotect(p, n, pr) != 0) {
                if ((pr & (PROT_WRITE | PROT_EXEC)) != (PROT_WRITE | PROT_EXEC) || mprotect(p, n, PROT_READ | PROT_WRITE)) {
                    munmap(p, n); p = MAP_FAILED;
                }
            }
        }
        u32 error = 487;
#elif defined(MAP_FIXED_NOREPLACE)
        p = mmap((void *)a, n, pr, mflags | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == MAP_FAILED && (pr & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC))
            p = mmap((void *)a, n, PROT_READ | PROT_WRITE, mflags | MAP_FIXED_NOREPLACE, -1, 0);
        u32 error = errno == EEXIST ? 487 : E_MEM;
#else
        p = mmap((void *)a, n, pr, mflags, -1, 0);
        u32 error = E_MEM;
#endif
        if (p == MAP_FAILED || (u64)p != a) {
            if (p != MAP_FAILED) { munmap(p, n); error = 487; }
            /* Failed probes are normal. Report one only as context for a
             * subsequent unhandled null dereference in the same module. */
            u64 sp = c->r[RSP];
            if (!c->native && !ps_bias && sp >= c->stack_lo && sp <= c->stack_hi - 8) {
                u64 ret;
                memcpy(&ret, (void *)sp, 8);
                c->reserve_caller = ps_module_at(ret);
                c->failed_reserve = a;
                c->reserve_size = n;
            }
            return fail(c, error);
        }
        if (a == c->failed_reserve) c->failed_reserve = 0;
    } else {
#ifdef __APPLE__
        /* A single aligned reservation rather than mmap and two unmaps.
         * Keep executable allocations on the existing MAP_JIT path. */
        if (!(pr & PROT_EXEC)) {
            mach_vm_address_t base = 0;
            if (mach_vm_map(mach_task_self(), &base, n, 65535, VM_FLAGS_ANYWHERE,
                            MEMORY_OBJECT_NULL, 0, FALSE, pr, VM_PROT_ALL, VM_INHERIT_DEFAULT) == KERN_SUCCESS) {
                region_add(base, n, prot, 0x20000, (t & 0x1000) != 0, NULL);
                return base;
            }
        }
#endif
        p = mmap(NULL, n + 65536, pr, mflags, -1, 0);
        if (p == MAP_FAILED && (pr & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC)) {
#if defined(__APPLE__) && defined(MAP_JIT)
            if (c->native) p = mmap(NULL, n + 65536, pr, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
#endif
            if (p == MAP_FAILED) p = mmap(NULL, n + 65536, PROT_READ | PROT_WRITE, mflags, -1, 0);
        }
        if (p == MAP_FAILED) return fail(c, E_MEM);
    }
    if (!a) {
        u64 at = ((u64)p + 65535) & ~65535ull, pre = at - (u64)p;
        if (pre) munmap(p, pre);
        if (pre < 65536) munmap((void *)(at + n), 65536 - pre);
        a = at;
    }
    region_add(a, n, prot, 0x20000, (t & 0x1000) != 0, NULL);
    return a;
}
API(VirtualFree) {
    u64 a = A(0), n = A(1);
    if (U(2) & 0x8000) return !n && region_free(a, true) ? 1 : fail(c, 487);
    pthread_rwlock_wrlock(&g_rl);
    Region *r = region_at(a);
    if (!r) { pthread_rwlock_unlock(&g_rl); return fail(c, 487); }
    if (!n) { a = r->base; n = r->size; }
    if (a < r->base || n > r->base + r->size - a) { pthread_rwlock_unlock(&g_rl); return fail(c, 487); }
    u64 lo = a & ~4095ull, hi = (a+n+4095) & ~4095ull;
    bool code = false;
    for (u64 p=lo; r->had_code && !code && p<hi; p+=4096) code = (r->commit[(p-r->base)/4096] & 0xf0) != 0;
    u64 full = (lo+g_pg-1) & ~(g_pg-1), last = hi & ~(g_pg-1);
    bool fail_map = last > full && mmap((void *)full, last-full, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_NORESERVE, -1, 0) == MAP_FAILED;
    /* Zero partial host pages without discarding committed neighbours. */
    for (u64 p=lo; p<hi && !fail_map;) {
        if (p == full && p < last) { p = last; continue; }
        if (r->commit[(p-r->base)/4096]) {
            if (mprotect((void *)(p & ~(g_pg-1)),g_pg,PROT_READ|PROT_WRITE)) fail_map = true;
            else memset((void *)p,0,4096);
        }
        p += 4096;
    }
    if (!fail_map) fail_map = !region_protect(r,lo,hi,0);
    pthread_rwlock_unlock(&g_rl);
    if (code) ps_code_changed();
    return fail_map ? fail_errno(c) : 1;
}
API(VirtualProtect) {
    u64 a = A(0), n = A(1);
    pthread_rwlock_wrlock(&g_rl);
    Region *r = region_at(a);
    u32 old = 0x40;
    if (!n || a+n < a || !A(3) || !(U(2)&255)) { pthread_rwlock_unlock(&g_rl); return fail(c,E_PARAM); }
    if (r) {
        if (n > r->base+r->size-a) { pthread_rwlock_unlock(&g_rl); return fail(c,487); }
        u64 lo = a & ~4095ull, hi = (a+n+4095) & ~4095ull;
        old = r->commit[(lo-r->base)/4096];
        bool uncom = false;
        for (u64 p = lo; p < hi; p += 4096) if (!r->commit[(p - r->base) / 4096]) { uncom = true; break; }
        if (uncom) { pthread_rwlock_unlock(&g_rl); return fail(c,487); }
        if (!region_protect(r,lo,hi,(u16)(U(2) & 0x3ffu))) { pthread_rwlock_unlock(&g_rl); return fail_errno(c); }
    }
    pthread_rwlock_unlock(&g_rl);
    if (!r) {
        Module *m = ps_module_at(a);
        if (!m || n > (u64)m->base+m->size-a) return fail(c, 487);
        protect(a, n, prot_of(U(2)));
    }
    ps_code_changed();
    PUT(u32, 3, old);
    return 1;
}
API(VirtualProtectEx) { c->r[RCX] = c->r[RDX]; c->r[RDX] = c->r[R8]; c->r[R8] = c->r[R9]; c->r[R9] = A(4); return api_VirtualProtect(c); }
API(VirtualQuery) {
    u64 a = A(0) & ~4095ull, *q = P(u64, 1);
    if (A(2) < 48) return fail(c, 24);
    memset(q, 0, 48);
    q[0] = a;
    u32 *w = (u32 *)q;
    Module *m = ps_module_at(a);
    pthread_rwlock_rdlock(&g_rl);
    Region *r = region_at(a);
    u64 hi, lo;
    memcpy(&hi, c->teb + 8, 8);
    memcpy(&lo, c->teb + 16, 8);
    if (m) { q[1] = (u64)m->base; w[4] = 0x80; q[3] = (u64)m->base + m->size - a; w[8] = 0x1000; w[9] = 0x40; w[10] = 0x1000000; }
    else if (c->native && a >= lo && a < hi) { q[1] = lo; w[4] = 4; q[3] = hi - a; w[8] = 0x1000; w[9] = 4; w[10] = 0x20000; }
    else if (a >= c->stack_map && a < c->stack_hi) { q[1] = c->stack_map; w[4] = 4; q[3] = c->stack_hi - a; w[8] = 0x1000; w[9] = 4; w[10] = 0x20000; }
    else if (r) {
        u64 i = (a - r->base) / 4096, k = i, n = r->size / 4096;
        while (k < n && r->commit[k] == r->commit[i]) k++;
        q[1] = r->base; w[4] = r->prot; q[3] = (k - i) * 4096; w[8] = r->commit[i] ? 0x1000 : 0x2000; w[9] = r->commit[i]; w[10] = r->type;
    } else { q[3] = 4096; w[8] = 0x10000; w[9] = 1; }
    pthread_rwlock_unlock(&g_rl);
    return 48;
}
API(FlushInstructionCache) { ps_code_changed(); return 1; }
CONST(VirtualLock, 1) CONST(VirtualUnlock, 1)
u64 ps_code_end(u64 a) {
    Module *m = ps_module_at(a);
    if (m) {
        u64 off = a - (u64)m->base;
        for (u32 i = 0; i < m->exec_n; i++)
            if (off >= m->exec[i].lo && off < m->exec[i].hi) return (u64)m->base + m->exec[i].hi;
        return a;
    }
    pthread_rwlock_rdlock(&g_rl);
    Region *r = region_at(a);
    bool ok = r && (r->commit[(a - r->base) / 4096] & 0xf0);
    pthread_rwlock_unlock(&g_rl);
    return ok ? (a | 4095) + 1 : a;
}
API(IsBadReadPtr) { return A(0) < 65536; }
ALIAS(IsBadWritePtr, IsBadReadPtr)

/* ---- waiting ---- */
static void cond_wait_ns(PsCond *cv, pthread_mutex_t *m, u64 ns) { ps_cond_wait_ns(cv, m, ns); }
static u32 tid(Cpu *c) { u32 v; memcpy(&v, c->teb + 0x48, 4); return v; }
static bool message_ready(Cpu *c, u32 mask, u64 *due);
static bool ready(Cpu *c, Obj *o, bool take, u64 *due) { /* with g_lock held */
    if (o->shared) { if (shared_ready(c, o, take)) return true; u64 t = now_ns() + 5000000; if (t < *due) *due = t; return false; }
    switch (o->type) {
    case T_QUEUE: return message_ready(c,o->id,due);
    case T_EVENT: if (!o->signaled) return false; if (take && !o->manual) o->signaled = false; return true;
    case T_SEM: if (o->count <= 0) return false; if (take) o->count--; return true;
    case T_MUTEX: if (o->depth && o->owner != tid(c)) return false; if (take) { o->owner = tid(c); o->depth++; } return true;
    case T_TIMER:
        if (!o->due) return false;
        if (now_ns() < o->due) { if (o->due < *due) *due = o->due; return o->signaled; }
        if (take) { if (o->period) o->due += o->period; else if (!o->manual) o->due = 0; }
        return true;
    case T_FILE: { struct pollfd p = {o->fd, POLLIN, 0}; return poll(&p, 1, 0) > 0; }
    default: return o->signaled;
    }
}
static bool apc_push_obj(Obj *t, u64 fn, int nargs, u64 a0, u64 a1, u64 a2) {
    if (!t || !fn) return false;
    Apc *ap = need(calloc(1, sizeof *ap));
    ap->fn = fn; ap->arg = a0; ap->a1 = a1; ap->a2 = a2; ap->nargs = nargs;
    pthread_mutex_lock(&g_lock);
    if (t->signaled) { pthread_mutex_unlock(&g_lock); free(ap); return false; }
    if (t->apc_tail) t->apc_tail->next = ap; else t->apc_head = ap;
    t->apc_tail = ap;
    wake_obj(t, true);
    pthread_mutex_unlock(&g_lock);
    return true;
}
bool ps_drain_apcs(Cpu *c) {
    Obj *t = c->thread;
    if (!t) return false;
    pthread_mutex_lock(&g_lock);
    Apc *list = t->apc_head;
    t->apc_head = t->apc_tail = NULL;
    pthread_mutex_unlock(&g_lock);
    if (!list) return false;
    while (list) {
        Apc *ap = list;
        list = ap->next;
        if (ap->nargs == 3) PS_CALL(c, ap->fn, ap->arg, ap->a1, ap->a2);
        else PS_CALL(c, ap->fn, ap->arg);
        free(ap);
    }
    return true;
}
static u32 wait_objs_ex(Cpu *c, Obj **o, u32 n, bool all, u32 ms, bool alertable) {
    u64 end = ms == 0xffffffff ? ~0ull : now_ns() + ms * 1000000ull;
    pthread_mutex_lock(&g_lock);
    struct pollfd fds[65]; u32 nf = 0;
    for (u32 i = 0; i < n; i++) {
        o[i]->refs++;
        if (o[i]->type == T_FILE && nf < 64) fds[nf++] = (struct pollfd){o[i]->fd, POLLIN, 0};
    }
    u32 r = 258;
    Obj *self_t = c->thread;
    for (;;) {
        if (alertable && self_t && self_t->apc_head) { r = 192; break; }
        u64 due = end;
        if (all) {
            u32 k = 0;
            while (k < n && ready(c, o[k], false, &due)) k++;
            /* Only the first unsatisfied object can advance a wait-all.
             * Do not poll already-ready descriptors or consume signals. */
            nf = 0;
            if (k < n && o[k]->type == T_FILE) fds[nf++] = (struct pollfd){o[k]->fd,POLLIN,0};
            if (!alertable && k < n && o[k]->shared && o[k]->type != T_MUTEX) {
                u64 now = now_ns();
                if (now < end && shared_park(o[k],end == ~0ull ? end : end-now)) continue;
            }
            if (k == n) { /* first what another program can still take away */
                for (k = 0; k < n && (!o[k]->shared || ready(c, o[k], true, &due)); k++) {}
                if (k == n) {
                    r = 0;
                    for (k = 0; k < n; k++) { if (!o[k]->shared) ready(c, o[k], true, &due); if (o[k]->abandoned) r = 128; o[k]->abandoned = false; }
                    break;
                }
                while (k--) if (o[k]->shared) shared_undo(o[k]);
            }
        } else {
            u32 k = 0;
            while (k < n && !ready(c, o[k], true, &due)) k++;
            if (k < n) { r = k | (o[k]->abandoned ? 128 : 0); o[k]->abandoned = false; break; }
        }
        u64 t = now_ns();
        if (end != ~0ull && t >= end) break;
        if (!alertable && n == 1 && o[0]->shared && shared_park(o[0], end == ~0ull ? end : end - t)) continue;
        u64 ns = due == ~0ull ? due : due > t ? due - t : 1;
        if (!nf) {
            if (!alertable && n == 1 && !o[0]->shared && o[0]->type != T_QUEUE) {
                o[0]->waiters++;
                cond_wait_ns(&o[0]->cv, &g_lock, ns);
                o[0]->waiters--;
            } else {
                g_multi_waiters++;
                for (u32 i = 0; i < n; i++) o[i]->waiters++;
                cond_wait_ns(&g_cond, &g_lock, ns);
                for (u32 i = 0; i < n; i++) o[i]->waiters--;
                g_multi_waiters--;
            }
        } else {
            int p[2] = {-1,-1};
            PollWait w = {.next = g_poll_wait};
            bool interruptible = alertable || nf != n;
            if (interruptible) {
                if (pipe(p)) { fail_errno(c); r = 0xffffffff; break; }
                for (int j = 0; j < 2; j++) fcntl(p[j], F_SETFD, FD_CLOEXEC);
                fcntl(p[1], F_SETFL, O_NONBLOCK);
                fds[nf] = (struct pollfd){p[0], POLLIN, 0}; w.fd = p[1]; g_poll_wait = &w;
            }
            pthread_mutex_unlock(&g_lock);
            poll(fds, nf + interruptible, ns == ~0ull ? -1 : ns > 2147483647000000ull ? INT_MAX : (int)((ns+999999)/1000000));
            pthread_mutex_lock(&g_lock);
            if (interruptible) {
                PollWait **link = &g_poll_wait; while (*link != &w) link = &(*link)->next;
                *link = w.next; close(p[0]); close(p[1]);
            }
        }
    }
    Obj *dead[64];
    u32 nd = 0;
    for (u32 i = 0; i < n; i++) {
        if (o[i] != &g_self_proc && --o[i]->refs <= 0 && !(o[i]->type == T_THREAD && !o[i]->signaled))
            if (nd < 64) dead[nd++] = o[i];
    }
    pthread_mutex_unlock(&g_lock);
    for (u32 i = 0; i < nd; i++) obj_free(dead[i]);
    if (r == 192) ps_drain_apcs(c);
    return r;
}
static u32 wait_objs(Cpu *c, Obj **o, u32 n, bool all, u32 ms) { return wait_objs_ex(c, o, n, all, ms, false); }
API(WaitForSingleObject) { HOBJ o = h_get(c, A(0), 0); if (!o) return 0xffffffff; return wait_objs_ex(c, &o, 1, false, U(1), false); }
API(WaitForSingleObjectEx) { HOBJ o = h_get(c, A(0), 0); if (!o) return 0xffffffff; return wait_objs_ex(c, &o, 1, false, U(1), I(2) != 0); }
static u64 wait_many(Cpu *c, bool alertable) {
    Obj *o[64];
    u32 n = U(0);
    if (!n || n > 64) { fail(c, E_PARAM); return 0xffffffff; }
    for (u32 i = 0; i < n; i++) {
        if (!(o[i] = h_get(c, P(u64, 1)[i], 0))) {
            while (i--) h_put(o[i]);
            return 0xffffffff;
        }
    }
    u32 r = wait_objs_ex(c, o, n, I(2), U(3), alertable);
    for (u32 i = 0; i < n; i++) h_put(o[i]);
    return r;
}
API(WaitForMultipleObjects) { return wait_many(c, false); }
API(WaitForMultipleObjectsEx) { return wait_many(c, I(4) != 0); }
/* ---- who runs the program, and who may use what it makes ---- */
/* The user and group are the host's: S-1-22-1-uid and S-1-22-2-gid, the way Samba writes Unix accounts. A program is an ordinary user
 * unless the host runs it as root. Everything here only tells; what the user may do is up to the host. */
enum { E_BADOWNER = 1307, E_REV = 1305, E_BADACL = 1336, E_BADSID = 1337, E_BADSD = 1338, SID_MAX = 68 };
static u32 sid_len(const u8 *s) { return 8 + 4u * s[1]; }
static bool sid_ok(const u8 *s) { return s && s[0] == 1 && s[1] <= 15; }
static bool sid_eq(const u8 *a, const u8 *b) { return sid_ok(a) && sid_ok(b) && a[1] == b[1] && !memcmp(a, b, sid_len(a)); }
static void sid_make(u8 *s, u64 auth, u32 n, const u32 *sub) {
    s[0] = 1; s[1] = (u8)n;
    for (int i = 0; i < 6; i++) s[2 + i] = (u8)(auth >> (40 - 8 * i));
    if (n) memcpy(s + 8, sub, 4 * n);
}
static void sid_user(u8 *s) { sid_make(s, 22, 2, (u32[]){1, (u32)geteuid()}); }
static void sid_group(u8 *s) { sid_make(s, 22, 2, (u32[]){2, (u32)getegid()}); }
static const struct { char id[3]; u8 auth, n; u32 sub[2]; } g_sids[] = {
    {"WD", 1, 1, {0}}, {"CO", 3, 1, {0}}, {"CG", 3, 1, {1}}, {"OW", 3, 1, {4}}, {"NU", 5, 1, {2}}, {"IU", 5, 1, {4}}, {"SU", 5, 1, {6}}, {"AN", 5, 1, {7}}, {"PS", 5, 1, {10}},
    {"AU", 5, 1, {11}}, {"RC", 5, 1, {12}}, {"SY", 5, 1, {18}}, {"LS", 5, 1, {19}}, {"NS", 5, 1, {20}}, {"BA", 5, 2, {32, 544}}, {"BU", 5, 2, {32, 545}}, {"BG", 5, 2, {32, 546}},
    {"PU", 5, 2, {32, 547}}, {"AC", 15, 2, {2, 1}}, {"LW", 16, 1, {4096}}, {"ME", 16, 1, {8192}}, {"HI", 16, 1, {12288}}, {"SI", 16, 1, {16384}}};
static bool sid_known(const char *id, u8 *s) {
    for (size_t i = 0; i < sizeof g_sids / sizeof *g_sids; i++) if (!strncmp(g_sids[i].id, id, 2)) { sid_make(s, g_sids[i].auth, g_sids[i].n, g_sids[i].sub); return true; }
    return false;
}
static bool num_in(const char **p, u64 max, u64 *v) { /* decimal, or hexadecimal after 0x */
    const char *s = *p;
    int base = s[0] == '0' && (s[1] | 32) == 'x' ? 16 : 10;
    char *e;
    if (base == 16) s += 2;
    if (!(base == 16 ? isxdigit((u8)*s) : isdigit((u8)*s))) return false;
    errno = 0;
    *v = strtoull(s, &e, base);
    *p = e;
    return !errno && *v <= max;
}
static bool sid_read(const char **p, u8 *out) { /* S-1-..., or the two letters of a well-known one */
    const char *s = *p;
    u64 v, auth;
    u32 sub[15], n = 0;
    if (strncasecmp(s, "S-1-", 4)) { if (!sid_known(s, out)) return false; *p += 2; return true; }
    s += 4;
    if (!num_in(&s, (1ull << 48) - 1, &auth)) return false;
    while (*s == '-') { s++; if (n == 15 || !isdigit((u8)*s)) return false; v = 0; while (isdigit((u8)*s)) { v = v * 10 + (u64)(*s++ - '0'); if (v > 0xffffffff) return false; } sub[n++] = (u32)v; }
    if (!n) return false;
    sid_make(out, auth, n, sub);
    *p = s;
    return true;
}
static void sid_text(const u8 *s, char *t, size_t cap) {
    u64 auth = 0;
    for (int i = 2; i < 8; i++) auth = auth << 8 | s[i];
    int n = snprintf(t, cap, auth >> 32 ? "S-1-0x%012llx" : "S-1-%llu", (unsigned long long)auth);
    for (u32 i = 0; i < s[1]; i++) { u32 v; memcpy(&v, s + 8 + 4 * i, 4); n += snprintf(t + n, cap - (size_t)n, "-%u", v); }
}
API(IsValidSid) { return sid_ok(P(u8, 0)); }
API(EqualSid) { return sid_eq(P(u8, 0), P(u8, 1)); }
API(GetLengthSid) { return sid_len(P(u8, 0)); }
API(GetSidLengthRequired) { return 8 + 4 * (A(0) & 255); }
API(GetSidIdentifierAuthority) { return A(0) + 2; }
API(GetSidSubAuthorityCount) { return A(0) + 1; }
API(GetSidSubAuthority) { return A(0) + 8 + 4ull * U(1); }
API(CopySid) { u8 *s = P(u8, 2); if (!sid_ok(s)) return fail(c, E_BADSID); if (U(0) < sid_len(s)) return fail(c, E_BUF); memmove(P(void, 1), s, sid_len(s)); return 1; }
API(InitializeSid) { u8 *a = P(u8, 1); u32 n = U(2) & 255; if (n > 15) return fail(c, E_PARAM); memset(P(u8, 0), 0, 8 + 4 * n); P(u8, 0)[0] = 1; P(u8, 0)[1] = (u8)n; memcpy(P(u8, 0) + 2, a, 6); return 1; }
API(AllocateAndInitializeSid) {
    u32 n = U(1) & 255, sub[8];
    if (!A(0) || !A(10) || !n || n > 8) return fail(c, E_PARAM);
    for (u32 i = 0; i < n; i++) sub[i] = U(2 + (int)i);
    u8 *s = need(malloc(SID_MAX));
    sid_make(s, 0, n, sub);
    memcpy(s + 2, P(void, 0), 6);
    *P(u64, 10) = (u64)s;
    return 1;
}
API(FreeSid) { free(P(void, 0)); return 0; }
AW(ConvertSidToStringSid) {
    char t[256];
    if (!A(1)) return fail(c, E_PARAM);
    if (!sid_ok(P(u8, 0))) return fail(c, E_BADSID);
    sid_text(P(u8, 0), t, sizeof t);
    *P(u64, 1) = W ? (u64)wide_dup(t) : (u64)need(strdup(t));
    return 1;
}
AW(ConvertStringSidToSid) {
    const char *s = str_in(c, W, A(0));
    u8 b[SID_MAX];
    if (!s || !A(1)) return fail(c, E_PARAM);
    if (!sid_read(&s, b) || *s) return fail(c, E_BADSID);
    u8 *r = need(malloc(sid_len(b)));
    memcpy(r, b, sid_len(b));
    *P(u64, 1) = (u64)r;
    return 1;
}
API(CreateWellKnownSid) {
    static const struct { u8 type; char id[3]; } k[] = {{1, "WD"}, {3, "CO"}, {4, "CG"}, {9, "NU"}, {11, "IU"}, {12, "SU"}, {13, "AN"}, {16, "PS"}, {17, "AU"}, {18, "RC"}, {22, "SY"}, {23, "LS"}, {24, "NS"}, {26, "BA"}, {27, "BU"}, {28, "BG"}};
    u8 s[SID_MAX];
    u32 *n = P(u32, 3), have;
    size_t i = 0;
    while (i < sizeof k / sizeof *k && k[i].type != U(0)) i++;
    if (!n || i == sizeof k / sizeof *k) return fail(c, E_PARAM);
    sid_known(k[i].id, s);
    have = *n;
    *n = sid_len(s);
    if (!A(2) || have < *n) return fail(c, E_BUF);
    memcpy(P(void, 2), s, *n);
    return 1;
}
AW(LookupAccountSid) { /* names the user as GetUserName does; accounts of the host stay unknown */
    u8 me[SID_MAX], all[SID_MAX];
    u32 *n = P(u32, 3), *d = P(u32, 5);
    if (!sid_ok(P(u8, 1))) return fail(c, E_BADSID);
    if (!n || !d) return fail(c, E_PARAM);
    sid_user(me);
    sid_known("WD", all);
    bool mine = sid_eq(P(u8, 1), me);
    if (!mine && !sid_eq(P(u8, 1), all)) return fail(c, 1332);
    const char *name = mine ? "user" : "Everyone", *dom = mine ? "PICOSOFT" : "";
    u32 a = str_units(W, name), b = str_units(W, dom);
    if (*n < a || *d < b || !A(2) || !A(4)) { *n = a; *d = b; return fail(c, E_BUF); }
    *n = str_out(W, A(2), *n, name);
    *d = str_out(W, A(4), *d, dom);
    PUT(u32, 6, mine ? 1 : 5);
    return 1;
}

/* Tokens: only the program's own can be opened, and only to be read. */
static u64 token_open(u32 access) { Obj *o = obj_new(T_TOKEN); o->max = (i32)access; return h_add(o); }
API(OpenProcessToken) {
    if (!A(2)) return fail(c, E_PARAM);
    HOBJ o = h_get(c, A(0), T_PROC);
    if (!o) return 0;
    if (o != &g_self_proc) return fail(c, E_ACCESS);
    *P(u64, 2) = token_open(U(1));
    return 1;
}
API(OpenThreadToken) { HOBJ t = h_get(c, A(0), T_THREAD); return !t ? 0 : fail(c, 1008); } /* no thread acts for somebody else */
static bool token_ok(Cpu *c, u64 h, u32 want) {
    if (h == (u64)-4 || h == (u64)-6) return want == 8 || fail(c, E_ACCESS); /* GetCurrentProcessToken, GetCurrentThreadEffectiveToken */
    if (h == (u64)-5) return fail(c, 1008);
    HOBJ o = h_get(c, h, T_TOKEN);
    if (!o) return false;
    u32 a = (u32)o->max;
    return a & (want | 0x12000000) || (want == 8 && a & 0x80000000) || fail(c, E_ACCESS);
}
static u32 token_groups(u8 (*s)[SID_MAX]) { u32 n = 3; sid_group(s[0]); sid_known("WD", s[1]); sid_known("AU", s[2]); if (!geteuid()) sid_known("BA", s[n++]); return n; }
API(GetTokenInformation) {
    u8 b[512] = {0}, s[4][SID_MAX], *out = P(u8, 2);
    u32 n = 4, k = 1, v = 0, attr = 0, at = 0, cls = U(1);
    bool list = false;
    if (!token_ok(c, A(0), 8)) return 0;
    switch (cls) {
    case 1: sid_user(s[0]); at = 16; break;                                         /* TokenUser */
    case 2: k = token_groups(s); attr = 7; list = true; at = 8 + 16 * k; break;     /* TokenGroups */
    case 3: break;                                                                  /* TokenPrivileges: none */
    case 4: sid_user(s[0]); at = 8; break;                                          /* TokenOwner */
    case 5: sid_group(s[0]); at = 8; break;                                         /* TokenPrimaryGroup */
    case 8: case 12: case 18: v = 1; break;                                         /* TokenType: primary; TokenSessionId; TokenElevationType: default */
    case 20: v = !geteuid(); break;                                                 /* TokenElevation */
    case 25: sid_known(geteuid() ? "ME" : "HI", s[0]); attr = 0x60; at = 16; break; /* TokenIntegrityLevel */
    case 24: case 26: case 29: break;                                               /* virtualization, UI access, app container: off */
    default: return fail(c, cls && cls < 49 ? E_UNSUP : E_PARAM);
    }
    if (at) {
        n = at;
        if (list) memcpy(b, &k, 4);
        for (u32 i = 0; i < k; i++) {
            u8 *e = b + (list ? 8 + 16 * i : 0);
            u64 p = (u64)out + n;
            memcpy(e, &p, 8);
            if (at >= 16) memcpy(e + 8, &attr, 4);
            memcpy(b + n, s[i], sid_len(s[i]));
            n += sid_len(s[i]);
        }
    } else memcpy(b, &v, 4);
    PUT(u32, 4, n);
    if (!out || U(3) < n) return fail(c, E_BUF);
    memcpy(out, b, n);
    return 1;
}
API(CheckTokenMembership) {
    u8 s[5][SID_MAX];
    if (A(0)) return token_ok(c, A(0), 8) ? fail(c, 1309) : 0; /* asks for an impersonation token, and there is none */
    if (!sid_ok(P(u8, 1))) return fail(c, E_BADSID);
    if (!A(2)) return fail(c, E_PARAM);
    u32 n = token_groups(s), yes = 0;
    sid_user(s[n++]);
    for (u32 i = 0; i < n; i++) yes |= sid_eq(s[i], P(u8, 1));
    *P(u32, 2) = yes;
    return 1;
}
API(IsUserAnAdmin) { return !geteuid(); }
AW(LookupPrivilegeValue) {
    static const struct { const char *name; u32 id; } k[] = {{"SeSecurityPrivilege", 8}, {"SeTakeOwnershipPrivilege", 9}, {"SeBackupPrivilege", 17}, {"SeRestorePrivilege", 18}, {"SeShutdownPrivilege", 19}, {"SeDebugPrivilege", 20}, {"SeChangeNotifyPrivilege", 23}, {"SeCreateSymbolicLinkPrivilege", 35}};
    const char *s = str_in(c, W, A(1));
    for (size_t i = 0; s && A(2) && i < sizeof k / sizeof *k; i++) if (!strcasecmp(k[i].name, s)) { *P(u64, 2) = k[i].id; return 1; }
    return fail(c, s && A(2) ? 1313 : E_PARAM);
}
API(AdjustTokenPrivileges) { /* the token has no privileges, so none can be turned on */
    if (!token_ok(c, A(0), 0x20)) return 0;
    if (!U(1) && !A(2)) return fail(c, E_PARAM);
    if (A(4)) { PUT(u32, 5, 4); if (U(3) < 4) return fail(c, E_BUF); *P(u32, 4) = 0; }
    set_err(c, !U(1) && *P(u32, 2) ? 1300 : 0);
    return 1;
}
API(ProcessIdToSessionId) { /* one session; processes of the host are not the program's business */
    bool ok = U(0) == (u32)getpid();
    if (!A(1)) return fail(c, E_PARAM);
    pthread_mutex_lock(&g_lock);
    for (u32 i = 0; i < g_hn && !ok; i++) ok = g_h[i] && g_h[i]->type == T_PROC && (u32)g_h[i]->pid == U(0);
    pthread_mutex_unlock(&g_lock);
    if (!ok) return fail(c, E_PARAM);
    *P(u32, 1) = 1;
    return 1;
}

/* Security descriptors: a head with offsets (self-relative) or with addresses. */
enum { SD_DACL = 4, SD_SACL = 16, SD_REL = 0x8000 };
typedef struct Sd { u32 ctl; const u8 *part[4]; } Sd; /* owner, group, SACL, DACL */
static u32 acl_len(const u8 *a) { u16 n; memcpy(&n, a + 2, 2); return n; }
static bool sd_open(const u8 *p, Sd *d) {
    u16 ctl;
    if (!p || p[0] != 1) return false;
    memcpy(&ctl, p + 2, 2);
    d->ctl = ctl;
    for (int i = 0; i < 4; i++) {
        u32 at;
        u64 to;
        memcpy(&at, p + 4 + 4 * i, 4);
        if (ctl & SD_REL) to = at ? (u64)p + at : 0; else memcpy(&to, p + 8 + 8 * i, 8);
        if (i > 1 && !(ctl & (i == 2 ? SD_SACL : SD_DACL))) to = 0;
        d->part[i] = (const u8 *)to;
        if (to && (i < 2 ? !sid_ok((u8 *)to) : acl_len((u8 *)to) < 8)) return false;
    }
    return true;
}
static u32 sd_size(const Sd *d) { u32 n = 20; for (int i = 0; i < 4; i++) if (d->part[i]) n += i < 2 ? sid_len(d->part[i]) : (acl_len(d->part[i]) + 3) & ~3u; return n; }
static u8 *sd_pack(const Sd *d) { /* one self-relative block, to be freed with LocalFree */
    u8 *b = need(calloc(1, sd_size(d)));
    u16 ctl = (u16)(d->ctl | SD_REL);
    u32 at = 20;
    b[0] = 1;
    memcpy(b + 2, &ctl, 2);
    for (int i = 0; i < 4; i++) if (d->part[i]) {
        u32 n = i < 2 ? sid_len(d->part[i]) : acl_len(d->part[i]);
        memcpy(b + 4 + 4 * i, &at, 4);
        memcpy(b + at, d->part[i], n);
        at += (n + 3) & ~3u;
    }
    return b;
}
/* What a new object gets from its SECURITY_ATTRIBUTES: an error, or a copy of the descriptor with the owner filled in (NULL when none was given).
 * The owner can be the user or the bottle's administrators, never somebody else. */
static u32 sd_from_attr(u64 attr, u8 **out) {
    u8 me[SID_MAX], grp[SID_MAX], ba[SID_MAX];
    u64 p = 0;
    Sd d;
    *out = NULL;
    if (attr) memcpy(&p, (u8 *)attr + 8, 8);
    if (!p) return 0;
    if (!sd_open((u8 *)p, &d)) return E_BADSD;
    sid_user(me); sid_group(grp); sid_known("BA", ba);
    if (!d.part[0]) d.part[0] = me;
    if (!d.part[1]) d.part[1] = grp;
    if (!sid_eq(d.part[0], me) && !sid_eq(d.part[0], ba)) return E_BADOWNER;
    *out = sd_pack(&d);
    return 0;
}
static u32 ace_rights(const char **p, u32 *mask) {
    static const struct { char id[3]; u32 v; } k[] = {{"GA", 0x10000000}, {"GR", 0x80000000}, {"GW", 0x40000000}, {"GX", 0x20000000}, {"RC", 0x20000}, {"SD", 0x10000}, {"WD", 0x40000}, {"WO", 0x80000},
        {"CC", 1}, {"DC", 2}, {"LC", 4}, {"SW", 8}, {"RP", 16}, {"WP", 32}, {"DT", 64}, {"LO", 128}, {"CR", 256}, {"FA", 0x1F01FF}, {"FR", 0x120089}, {"FW", 0x120116}, {"FX", 0x1200A0},
        {"KA", 0xF003F}, {"KR", 0x20019}, {"KW", 0x20006}, {"KX", 0x20019}, {"NW", 1}, {"NR", 2}, {"NX", 4}};
    u64 v;
    *mask = 0;
    if (isdigit((u8)**p)) { if (!num_in(p, 0xffffffff, &v)) return E_BADACL; *mask = (u32)v; }
    while (**p && **p != ';') {
        size_t i = 0;
        while (i < sizeof k / sizeof *k && strncmp(k[i].id, *p, 2)) i++;
        if (i == sizeof k / sizeof *k) return E_BADACL;
        *mask |= k[i].v;
        *p += 2;
    }
    return 0;
}
static u32 sddl_acl(const char **p, bool sacl, u8 **acl, u32 *ctl) { /* flags, then (type;flags;rights;;;SID)... */
    static const char fl[][3] = {"OI", "CI", "NP", "IO", "ID", "", "SA", "FA"};
    const char *s = *p;
    u32 n = 8, count = 0;
    u8 *b = need(calloc(1, 65536 + 8 + SID_MAX));
    *acl = b;
    *ctl |= sacl ? SD_SACL : SD_DACL;
    for (;;) {
        if (!sacl && !strncmp(s, "NO_ACCESS_CONTROL", 17)) { *p = s + 17; free(b); *acl = NULL; return 0; }
        if (!strncmp(s, "AR", 2)) { *ctl |= sacl ? 0x200 : 0x100; s += 2; }
        else if (!strncmp(s, "AI", 2)) { *ctl |= sacl ? 0x800 : 0x400; s += 2; }
        else if (*s == 'P') { *ctl |= sacl ? 0x2000 : 0x1000; s++; }
        else break;
    }
    for (; *s == '('; count++) {
        u8 type, flags = 0, *e = b + n;
        u32 mask;
        s++;
        if (!strncmp(s, "A;", 2) && !sacl) { type = 0; s += 2; }
        else if (!strncmp(s, "D;", 2) && !sacl) { type = 1; s += 2; }
        else if (!strncmp(s, "AU;", 3) && sacl) { type = 2; s += 3; }
        else if (!strncmp(s, "ML;", 3) && sacl) { type = 17; s += 3; }
        else return E_BADACL; /* object and conditional entries too: leaving one out would change who gets in */
        while (*s != ';') { int i = 0; while (i < 8 && (!*fl[i] || strncmp(fl[i], s, 2))) i++; if (i == 8) return E_BADACL; flags |= (u8)(i < 5 ? 1 << i : i == 6 ? 0x40 : 0x80); s += 2; }
        s++;
        if (ace_rights(&s, &mask)) return E_BADACL;
        if (strncmp(s, ";;;", 3)) return E_BADACL;
        s += 3;
        if (!sid_read(&s, e + 8)) return E_BADSID;
        if (*s++ != ')') return E_BADACL;
        u16 z = (u16)(8 + sid_len(e + 8));
        e[0] = type; e[1] = flags;
        memcpy(e + 2, &z, 2);
        memcpy(e + 4, &mask, 4);
        if ((n += z) > 65532) return E_BADACL;
    }
    u16 size = (u16)n, k = (u16)count;
    b[0] = 2;
    memcpy(b + 2, &size, 2);
    memcpy(b + 4, &k, 2);
    *p = s;
    return 0;
}
AW(ConvertStringSecurityDescriptorToSecurityDescriptor) {
    static const char part[] = "OGSD";
    const char *s = str_in(c, W, A(0)), *at;
    u8 sid[2][SID_MAX], *acl[2] = {0};
    u32 e = 0, seen = 0;
    Sd d = {0};
    if (!s || !A(2)) return fail(c, E_PARAM);
    if (U(1) != 1) return fail(c, E_REV);
    while (*s && !e) {
        at = strchr(part, *s);
        int i = at ? (int)(at - part) : 0;
        if (!at || s[1] != ':' || seen & 1u << i) { e = E_PARAM; break; }
        seen |= 1u << i;
        s += 2;
        if (i < 2) { if (sid_read(&s, sid[i])) d.part[i] = sid[i]; else e = E_BADSID; }
        else { e = sddl_acl(&s, i == 2, &acl[i - 2], &d.ctl); d.part[i] = acl[i - 2]; }
    }
    if (!e) { PUT(u32, 3, sd_size(&d)); *P(u64, 2) = (u64)sd_pack(&d); }
    free(acl[0]); free(acl[1]);
    return e ? fail(c, e) : 1;
}
API(InitializeSecurityDescriptor) { if (U(1) != 1) return fail(c, E_REV); memset(P(void, 0), 0, 40); *P(u8, 0) = 1; return 1; }
API(IsValidSecurityDescriptor) { Sd d; return sd_open(P(u8, 0), &d) ? 1 : fail(c, E_BADSD); }
API(GetSecurityDescriptorLength) { Sd d; return !sd_open(P(u8, 0), &d) ? 0 : d.ctl & SD_REL ? sd_size(&d) : sd_size(&d) + 20; }
API(GetSecurityDescriptorControl) { Sd d; if (!sd_open(P(u8, 0), &d)) return fail(c, E_BADSD); PUT(u16, 1, d.ctl); PUT(u32, 2, 1); return 1; }
static u64 sd_sid(Cpu *c, int i) { Sd d; if (!sd_open(P(u8, 0), &d)) return fail(c, E_BADSD); if (!A(1)) return fail(c, E_PARAM); *P(u64, 1) = (u64)d.part[i]; PUT(u32, 2, d.ctl >> i & 1); return 1; }
API(GetSecurityDescriptorOwner) { return sd_sid(c, 0); }
API(GetSecurityDescriptorGroup) { return sd_sid(c, 1); }
API(GetSecurityDescriptorDacl) {
    Sd d;
    if (!sd_open(P(u8, 0), &d)) return fail(c, E_BADSD);
    if (!A(1)) return fail(c, E_PARAM);
    *P(u32, 1) = !!(d.ctl & SD_DACL);
    if (d.ctl & SD_DACL) { PUT(u64, 2, (u64)d.part[3]); PUT(u32, 3, d.ctl >> 3 & 1); }
    return 1;
}
static u64 sd_put(Cpu *c, int i, u64 part, u32 set, u32 clear) { /* only a descriptor made of addresses can be changed */
    Sd d;
    if (!sd_open(P(u8, 0), &d) || d.ctl & SD_REL) return fail(c, E_BADSD);
    u16 ctl = (u16)((d.ctl & ~clear) | set);
    if (part && (i < 2 ? !sid_ok((u8 *)part) : acl_len((u8 *)part) < 8)) return fail(c, i < 2 ? E_BADSID : E_BADACL);
    memcpy(P(u8, 0) + 2, &ctl, 2);
    memcpy(P(u8, 0) + 8 + 8 * i, &part, 8);
    return 1;
}
API(SetSecurityDescriptorOwner) { return sd_put(c, 0, A(1), I(2) ? 1 : 0, 1); }
API(SetSecurityDescriptorGroup) { return sd_put(c, 1, A(1), I(2) ? 2 : 0, 2); }
API(SetSecurityDescriptorDacl) { return sd_put(c, 3, I(1) ? A(2) : 0, I(1) ? SD_DACL | (I(3) ? 8u : 0) : 0, SD_DACL | 8); }
API(GetSecurityInfo) { /* returns its error. Tells what is known for certain: the descriptor an object was made with, or the owner that the host has */
    u8 own[SID_MAX], grp[SID_MAX];
    u32 what = U(2);
    struct stat st;
    Sd d = {0};
    HOBJ o = h_get(c, A(0), 0);
    if (!o) return E_HANDLE;
    if (!what || what & ~7u || (U(1) != 6 && !(U(1) == 1 && o->type == T_FILE))) return E_UNSUP;
    if (!A(7)) return E_PARAM;
    if (o->sd) { if (!sd_open(o->sd, &d)) return E_BADSD; }
    else if (o->type == T_FILE) {
        if (fstat(o->fd, &st)) return err_of(errno);
        if (!S_ISREG(st.st_mode) && !S_ISDIR(st.st_mode)) return E_UNSUP; /* the other end of a pipe or socket can be anybody's */
        sid_make(own, 22, 2, (u32[]){1, (u32)st.st_uid});
        sid_make(grp, 22, 2, (u32[]){2, (u32)st.st_gid});
        d.part[0] = own; d.part[1] = grp;
    } else if (o->type == T_EVENT || o->type == T_MUTEX || o->type == T_SEM || o->type == T_TIMER || o->type == T_THREAD || o->type == T_PROC || o->type == T_TOKEN) {
        sid_user(own); sid_group(grp);
        d.part[0] = own; d.part[1] = grp;
    } else return E_UNSUP;
    if (what & 4 && !(d.ctl & SD_DACL)) return E_UNSUP; /* no list is known; an empty answer would read as open to all */
    if (!(what & 1)) d.part[0] = NULL;
    if (!(what & 2)) d.part[1] = NULL;
    if (!(what & 4)) { d.part[3] = NULL; d.ctl &= ~0x150Cu; }
    d.part[2] = NULL;
    d.ctl &= ~0x2A30u;
    u8 *r = sd_pack(&d);
    sd_open(r, &d);
    if (what & 1) PUT(u64, 3, (u64)d.part[0]);
    if (what & 2) PUT(u64, 4, (u64)d.part[1]);
    if (what & 4) PUT(u64, 5, (u64)d.part[3]);
    *P(u64, 7) = (u64)r;
    return 0;
}

static void event_set(Obj *o, bool on) { if (o->shared) shared_signal(o, on); else o->signaled = on; if (on) wake_obj(o, o->manual); } /* with g_lock held */
static void signal_obj(Obj *o, bool on) { pthread_mutex_lock(&g_lock); event_set(o, on); pthread_mutex_unlock(&g_lock); }
/* Makes an object with the state in `first`, or opens the one that has the name. Names of mutexes, events and semaphores reach every program
 * of the bottle, those of timers the threads of one. signaled of a mutex: its maker owns it. */
static pthread_mutex_t g_named = PTHREAD_MUTEX_INITIALIZER;
static u64 named(Cpu *c, int type, const char *name, Obj first, bool create) {
    set_err(c, 0);
    if (name && !strncasecmp(name, "Local\\", 6)) name += 6; /* the names of a session, which a bottle is one of */
    if (!name || !*name) { if (!create) return fail(c, E_PARAM); name = NULL; }
    Obj *o = NULL;
    u32 e = 0;
    pthread_mutex_lock(&g_named);
    if (name) {
        pthread_mutex_lock(&g_lock);
        for (u32 i = 0; i < g_hn && !o; i++) if (g_h[i] && g_h[i]->name && !strcmp(g_h[i]->name, name)) o = g_h[i];
        if (o && o->type == type) o->refs++; else if (o) { o = NULL; e = E_HANDLE; }
        pthread_mutex_unlock(&g_lock);
    }
    if (e) { pthread_mutex_unlock(&g_named); return fail(c, e); }
    if (o) {
        u64 h = h_add(o);
        obj_drop(o);
        pthread_mutex_unlock(&g_named);
        if (create) set_err(c, E_AEXISTS);
        return h;
    }
    o = obj_new(type);
    if (create && (e = sd_from_attr(A(0), &o->sd))) { obj_free(o); pthread_mutex_unlock(&g_named); return fail(c, e); }
    o->manual = first.manual; o->signaled = first.signaled; o->count = first.count; o->max = first.max;
    if (name && type != T_TIMER) e = shared_open(c, o, name, create);
    if (e && e != E_AEXISTS) { obj_free(o); pthread_mutex_unlock(&g_named); return fail(c, e); }
    if (type == T_MUTEX && !name && o->signaled) { o->owner = tid(c); o->depth = 1; }
    if (name) o->name = strdup(name);
    u64 h = h_add(o);
    pthread_mutex_unlock(&g_named);
    if (create) set_err(c, e);
    return h;
}
AW(CreateEvent) { return named(c, T_EVENT, str_in(c, W, A(3)), (Obj){.manual = I(1), .signaled = I(2)}, true); }
AW(CreateEventEx) { return named(c, T_EVENT, str_in(c, W, A(1)), (Obj){.manual = U(2) & 1, .signaled = U(2) & 2}, true); }
AW(CreateMutex) { return named(c, T_MUTEX, str_in(c, W, A(2)), (Obj){.signaled = I(1)}, true); }
AW(CreateMutexEx) { return named(c, T_MUTEX, str_in(c, W, A(1)), (Obj){.signaled = U(2) & 1}, true); }
AW(OpenEvent) { return named(c, T_EVENT, str_in(c, W, A(2)), (Obj){0}, false); }
AW(OpenMutex) { return named(c, T_MUTEX, str_in(c, W, A(2)), (Obj){0}, false); }
AW(OpenSemaphore) { return named(c, T_SEM, str_in(c, W, A(2)), (Obj){0}, false); }
API(SetEvent) { HOBJ o = h_get(c, A(0), T_EVENT); if (!o) return 0; signal_obj(o, true); return 1; }
API(ResetEvent) { HOBJ o = h_get(c, A(0), T_EVENT); if (!o) return 0; signal_obj(o, false); return 1; }
API(PulseEvent) { HOBJ o = h_get(c, A(0), T_EVENT); if (!o) return 0; signal_obj(o, true); if (o->shared) usleep(10000); else sched_yield(); signal_obj(o, false); return 1; }
API(ReleaseMutex) {
    HOBJ o = h_get(c, A(0), T_MUTEX);
    if (!o) return 0;
    pthread_mutex_lock(&g_lock);
    bool ok = o->depth && o->owner == tid(c);
    if (ok && !--o->depth) { if (o->shared) shared_leave(o, false); o->owner = 0; wake_obj(o, false); }
    pthread_mutex_unlock(&g_lock);
    return ok ? 1 : fail(c, 288);
}
AW(CreateSemaphore) { return I(1) < 0 || I(2) <= 0 || I(1) > I(2) ? fail(c, E_PARAM) : named(c, T_SEM, str_in(c, W, A(3)), (Obj){.count = I(1), .max = I(2)}, true); }
AW(CreateSemaphoreEx) { return aw_CreateSemaphore(c, W); }
API(ReleaseSemaphore) {
    HOBJ o = h_get(c, A(0), T_SEM);
    if (!o) return 0;
    pthread_mutex_lock(&g_lock);
    i32 was = o->count;
    bool ok = o->shared ? shared_release(o, I(1), &was) : I(1) > 0 && o->count <= o->max - I(1);
    PUT(i32, 2, was);
    if (ok) { if (!o->shared) o->count += I(1); wake_obj(o, I(1) > 1); }
    pthread_mutex_unlock(&g_lock);
    return ok ? 1 : fail(c, 298);
}
AW(CreateWaitableTimer) { return named(c, T_TIMER, str_in(c, W, A(2)), (Obj){.manual = I(1)}, true); }
AW(CreateWaitableTimerEx) { return named(c, T_TIMER, str_in(c, W, A(1)), (Obj){.manual = U(2) & 1}, true); }
API(SetWaitableTimer) {
    HOBJ o = h_get(c, A(0), T_TIMER);
    if (!o) return 0;
    i64 d = *P(i64, 1);
    u64 rel = d < 0 ? (u64)-d : (u64)d > now_ft() ? (u64)d - now_ft() : 0;
    pthread_mutex_lock(&g_lock);
    o->due = now_ns() + rel * 100 + 1; o->period = U(2) * 1000000ull;
    if (o->waiters) wake_obj(o, true);
    pthread_mutex_unlock(&g_lock);
    return 1;
}
API(CancelWaitableTimer) { HOBJ o = h_get(c, A(0), T_TIMER); if (!o) return 0; o->due = 0; return 1; }

/* Locks that live in the program's own memory sleep on the bucket their address falls in. */
typedef struct Park { pthread_mutex_t m; PsCond cv; u32 n; } Park;
static Park g_park[64];
static Park *park(const void *a) { u64 x = (u64)a >> 3; return &g_park[(x ^ x >> 6 ^ x >> 12) & 63]; }
#define ALOAD(p) __atomic_load_n((p), __ATOMIC_SEQ_CST)
static bool park_while(u32 *a, u32 v, u64 ns) { /* sleeps while *a == v; false when time ran out */
    Park *p = park(a);
    u64 end = ns == ~0ull ? ns : now_ns() + ns;
    bool ok = true;
    pthread_mutex_lock(&p->m);
    __atomic_fetch_add(&p->n, 1, __ATOMIC_SEQ_CST);
    while (ALOAD(a) == v) {
        u64 t = ns == ~0ull ? 0 : now_ns();
        if (ns != ~0ull && t >= end) { ok = false; break; }
        cond_wait_ns(&p->cv, &p->m, ns == ~0ull ? ns : end - t);
    }
    __atomic_fetch_sub(&p->n, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&p->m);
    return ok;
}
static void unpark(const void *a) { Park *p = park(a); if (!ALOAD(&p->n)) return; pthread_mutex_lock(&p->m); ps_cond_broadcast(&p->cv); pthread_mutex_unlock(&p->m); }
static void lock32(u32 *a) { /* 0 free, 1 held, 2 held and wanted */
    u32 e = 0;
    if (__atomic_compare_exchange_n(a, &e, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
    for (int i = 0; i < 100 && ALOAD(a); i++) sched_yield();
    while (__atomic_exchange_n(a, 2, __ATOMIC_ACQUIRE)) park_while(a, 2, ~0ull);
}
static bool try32(u32 *a) { u32 e = 0; return __atomic_compare_exchange_n(a, &e, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED); }
static void unlock32(u32 *a) { if (__atomic_exchange_n(a, 0, __ATOMIC_SEQ_CST) == 2) unpark(a); }
/* CRITICAL_SECTION: +8 LockCount, +12 RecursionCount, +16 OwningThread, +24 (ours) the lock word */
typedef struct CritSec { u64 debug; i32 count, depth; u64 owner; u32 word, pad; u64 spin; } CritSec;
API(InitializeCriticalSection) { CritSec *s = P(CritSec, 0); *s = (CritSec){.debug = ~0ull, .count = -1}; return 1; }
ALIAS(InitializeCriticalSectionAndSpinCount, InitializeCriticalSection) ALIAS(InitializeCriticalSectionEx, InitializeCriticalSection) ALIAS(RtlInitializeCriticalSection, InitializeCriticalSection)
static void cs_enter(Cpu *c, CritSec *s) {
    u32 t = tid(c);
    if (ALOAD(&s->owner) == t) { s->depth++; return; }
    lock32(&s->word);
    __atomic_store_n(&s->owner, t, __ATOMIC_SEQ_CST); s->depth = 1; s->count = 0;
}
static void cs_leave(CritSec *s) { if (--s->depth > 0) return; s->depth = 0; s->count = -1; __atomic_store_n(&s->owner, 0, __ATOMIC_SEQ_CST); unlock32(&s->word); }
API(EnterCriticalSection) { cs_enter(c, P(CritSec, 0)); return 0; }
API(TryEnterCriticalSection) { CritSec *s = P(CritSec, 0); u32 t = tid(c); if (ALOAD(&s->owner) == t) { s->depth++; return 1; } if (!try32(&s->word)) return 0; __atomic_store_n(&s->owner, t, __ATOMIC_SEQ_CST); s->depth = 1; s->count = 0; return 1; }
API(LeaveCriticalSection) { cs_leave(P(CritSec, 0)); return 0; }
API(DeleteCriticalSection) { memset(P(void, 0), 0, 40); return 0; }
CONST(SetCriticalSectionSpinCount, 0)
ALIAS(RtlEnterCriticalSection, EnterCriticalSection) ALIAS(RtlLeaveCriticalSection, LeaveCriticalSection) ALIAS(RtlDeleteCriticalSection, DeleteCriticalSection)
/* SRWLOCK: low word 0 free, ~0 writer, else number of readers; high word: someone waits */
API(InitializeSRWLock) { *P(u64, 0) = 0; return 0; }
ALIAS(InitializeConditionVariable, InitializeSRWLock) ALIAS(InitOnceInitialize, InitializeSRWLock)
static bool srw_try(u32 *a, bool wr) {
    u32 v = ALOAD(a);
    for (;;) {
        if (wr ? v != 0 : v == ~0u) return false;
        if (__atomic_compare_exchange_n(a, &v, wr ? ~0u : v + 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return true;
    }
}
static void srw_lock(u32 *a, bool wr) {
    for (int i = 0; i < 100; i++) { if (srw_try(a, wr)) return; sched_yield(); }
    while (!srw_try(a, wr)) { u32 v = ALOAD(a); if (wr ? v != 0 : v == ~0u) park_while(a, v, ~0ull); }
}
static void srw_unlock(u32 *a, bool wr) { if (wr) __atomic_store_n(a, 0, __ATOMIC_SEQ_CST); else __atomic_fetch_sub(a, 1, __ATOMIC_SEQ_CST); unpark(a); }
API(AcquireSRWLockExclusive) { srw_lock(P(u32, 0), true); return 0; }
API(AcquireSRWLockShared) { srw_lock(P(u32, 0), false); return 0; }
API(ReleaseSRWLockExclusive) { srw_unlock(P(u32, 0), true); return 0; }
API(ReleaseSRWLockShared) { srw_unlock(P(u32, 0), false); return 0; }
API(TryAcquireSRWLockExclusive) { return srw_try(P(u32, 0), true); }
API(TryAcquireSRWLockShared) { return srw_try(P(u32, 0), false); }
static u64 ms_ns(u32 ms) { return ms == 0xffffffff ? ~0ull : ms * 1000000ull; }
API(SleepConditionVariableCS) { u32 *v = P(u32, 0), seq = ALOAD(v); CritSec *s = P(CritSec, 1); cs_leave(s); bool ok = park_while(v, seq, ms_ns(U(2))); cs_enter(c, s); return ok ? 1 : fail(c, E_TIMEOUT); }
API(SleepConditionVariableSRW) { u32 *v = P(u32, 0), seq = ALOAD(v), *l = P(u32, 1); bool wr = !(U(3) & 1); srw_unlock(l, wr); bool ok = park_while(v, seq, ms_ns(U(2))); srw_lock(l, wr); return ok ? 1 : fail(c, E_TIMEOUT); }
API(WakeAllConditionVariable) { __atomic_fetch_add(P(u32, 0), 1, __ATOMIC_SEQ_CST); unpark(P(u32, 0)); return 0; }
ALIAS(WakeConditionVariable, WakeAllConditionVariable)
API(WaitOnAddress) {
    u64 a = A(0), n = A(2), ns = ms_ns(U(3)), end = ns == ~0ull ? ns : now_ns() + ns;
    Park *p = park((void *)a);
    bool ok = true;
    pthread_mutex_lock(&p->m);
    __atomic_fetch_add(&p->n, 1, __ATOMIC_SEQ_CST);
    if (!memcmp((void *)a, P(void, 1), n)) {
        u64 t = now_ns();
        if (ns != ~0ull && t >= end) ok = false; else { cond_wait_ns(&p->cv, &p->m, ns == ~0ull ? ns : end - t); ok = ns == ~0ull || now_ns() < end; }
    }
    __atomic_fetch_sub(&p->n, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&p->m);
    return ok ? 1 : fail(c, E_TIMEOUT);
}
API(WakeByAddressAll) { unpark(P(void, 0)); return 0; }
ALIAS(WakeByAddressSingle, WakeByAddressAll)
API(InitOnceExecuteOnce) { /* word: 0 new, 1 running, 2 done */
    u32 *w = P(u32, 0), e = 0;
    u64 ctx = A(3);
    if (ALOAD(w) == 2) return 1;
    if (__atomic_compare_exchange_n(w, &e, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        bool ok = (u32)PS_CALL(c, A(1), (u64)w, A(2), ctx) != 0;
        __atomic_store_n(w, ok ? 2 : 0, __ATOMIC_SEQ_CST);
        unpark(w);
        return ok;
    }
    while (ALOAD(w) == 1) park_while(w, 1, ~0ull);
    return ALOAD(w) == 2;
}
API(InitOnceBeginInitialize) { u32 *w = P(u32, 0), e = 0; if (__atomic_compare_exchange_n(w, &e, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) { PUT(u32, 2, 1); return 1; } while (ALOAD(w) == 1) park_while(w, 1, ~0ull); PUT(u32, 2, ALOAD(w) != 2); return 1; }
API(InitOnceComplete) { __atomic_store_n(P(u32, 0), U(1) & 4 ? 0 : 2, __ATOMIC_SEQ_CST); unpark(P(void, 0)); return 1; }

/* ---- threads ---- */
static atomic_uint g_tid;
static atomic_int g_threads = 1;
static void fls_run(Cpu *c);
static Obj *g_running;          /* every thread that has not ended, with or without a handle; under g_lock */
static void thread_gone(Obj *o) { for (Obj **p = &g_running; *p; p = &(*p)->next) if (*p == o) { *p = o->next; break; } }
static void thread_done(Cpu *c, u32 code) {
    Obj *o = c->thread;
    fls_run(c);
    ps_attach(c, 3);
    ps_drop_temps(c,NULL);
    free(c->crt); c->crt = NULL;
    atomic_fetch_sub(&g_threads, 1);
    pthread_mutex_lock(&g_lock);
    o->exit = code; o->signaled = true; o->cpu = NULL;
    thread_gone(o);
    for (u32 i = 0; i < g_hn; i++) if (g_h[i] && g_h[i]->type == T_MUTEX && g_h[i]->depth && g_h[i]->owner == tid(c)) { if (g_h[i]->shared) shared_leave(g_h[i], true); else g_h[i]->abandoned = true; g_h[i]->depth = 0; g_h[i]->owner = 0; wake_obj(g_h[i], false); }
    wake_obj(o, true);
    bool last = o->refs <= 0;
    pthread_mutex_unlock(&g_lock);
    if (last) obj_free(o);
}
static void thread_free(Cpu *c) { ps_tls_free(c); ps_cpu = NULL; ps_cpu_free(c); }
static void *thread_main(void *a) {
    Obj *o = a;
    Cpu *c = o->cpu;
    c->multi = true;
    ps_native_enter(c);
    pthread_mutex_lock(&g_lock);
    while (o->suspended > 0) ps_cond_wait(&g_cond, &g_lock);
    pthread_mutex_unlock(&g_lock);
    ps_tls_thread(c);
    ps_attach(c, 2);
    ps_drain_apcs(c);
    u32 code = (u32)ps_call(c, o->fn, 1, &o->arg);
    thread_done(c, code);
    thread_free(c);
    return NULL;
}
static Obj *thread_new(Cpu *c, u32 id) { Obj *o = obj_new(T_THREAD); o->id = id; o->exit = 259; o->cpu = c; c->thread = o; u64 t = id; if (ps_bias) ((u32 *)ptr32(c->r[RFS]))[9]=id; memcpy(c->teb + 0x48, &t, 8); pthread_mutex_lock(&g_lock); o->next = g_running; g_running = o; pthread_mutex_unlock(&g_lock); return o; }
static u64 thread_start(Cpu *c, u64 stack, u64 fn, u64 arg, u32 flags, u32 *id) {
    if (!(flags & 0x10000) || !stack) stack = stack > ps_exe->stack_reserve ? stack : ps_exe->stack_reserve;
    if (stack > 256u << 20) stack = 256u << 20;
    Cpu *n = ps_cpu_new(stack);
    if (!n) return fail(c, E_MEM);
    c->multi = true;
    Obj *o = thread_new(n, atomic_fetch_add(&g_tid, 4));
    o->fn = fn; o->arg = arg; o->suspended = flags & 4 ? 1 : 0;
    if (id) *id = o->id;
    u64 h = h_add(o);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 8u << 20);
    atomic_fetch_add(&g_threads, 1);
    int e = pthread_create(&o->pt, &at, thread_main, o);
    pthread_attr_destroy(&at);
    if (e) { atomic_fetch_sub(&g_threads, 1); pthread_mutex_lock(&g_lock); thread_gone(o); pthread_mutex_unlock(&g_lock); h_close(h); ps_cpu_free(n); return fail(c, E_MEM); }
    return h;
}
API(CreateThread) { u32 id; u64 h = thread_start(c, A(1), A(2), A(3), U(4), &id); if (h) PUT(u32, 5, id); return h; }
API(_beginthreadex) { u32 id; u64 h = thread_start(c, U(1), A(2), A(3), U(4), &id); if (h) PUT(u32, 5, id); return h; }
API(_beginthread) { return thread_start(c, U(1), A(0), A(2), 0, NULL); }
API(ExitThread) {
    if (atomic_load(&g_threads) <= 1) ps_exit(U(0));
    bool started = ((Obj *)c->thread)->fn; /* the first thread's stack and block stay: others may still read them */
    thread_done(c, U(0));
    if (started) thread_free(c);
    pthread_exit(NULL);
}
ALIAS(_endthreadex, ExitThread)
API(_endthread) { c->r[RCX] = 0; return api_ExitThread(c); }
ALIAS(FreeLibraryAndExitThread, _endthread)
API(TerminateThread) { return fail(c, E_ACCESS); }
API(GetExitCodeThread) { HOBJ o = h_get(c, A(0), T_THREAD); if (!o) return 0; PUT(u32, 1, o->exit); return 1; }
API(ResumeThread) { HOBJ o = h_get(c, A(0), T_THREAD); if (!o) return 0xffffffff; pthread_mutex_lock(&g_lock); int p = o->suspended; if (p && !--o->suspended && o->fd >= 0) {
        (void)!write(o->fd, "R", 1); close(o->fd); o->fd = -1;
    } wake_waiters(); pthread_mutex_unlock(&g_lock); return (u32)p; }
API(SuspendThread) { fail(c, E_ACCESS); return 0xffffffff; }
CONST(GetThreadContext, 0) CONST(SetThreadContext, 0) CONST(GetThreadPriority, 0) CONST(SetThreadPriority, 1) CONST(SetThreadDescription, 0) CONST(SetThreadPriorityBoost, 1) CONST(SetThreadExecutionState, 0x80000000u) CONST(SetThreadErrorMode, 1)
CONST(SetErrorMode, 0) CONST(GetErrorMode, 0) CONST(SetPriorityClass, 1) CONST(GetPriorityClass, 32) CONST(SetProcessAffinityMask, 1) CONST(SetProcessPriorityBoost, 1) CONST(SetProcessShutdownParameters, 1) CONST(SetThreadStackGuarantee, 1)
static u64 cpu_mask(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n >= 64 ? ~0ull : n <= 0 ? 1ull : (1ull << n) - 1; }
API(SetThreadAffinityMask) { return cpu_mask(); }
API(GetProcessAffinityMask) { u64 m = cpu_mask(); PUT(u64, 1, m); PUT(u64, 2, m); return 1; }
API(GetCurrentThread) { return ~1ull; }
API(GetCurrentThreadId) { return tid(c); }
API(GetThreadId) { HOBJ o = h_get(c, A(0), T_THREAD); return o ? o->id : 0; }
API(GetCurrentProcess) { return ~0ull; }
API(GetCurrentProcessId) { return (u32)getpid(); }
API(GetProcessId) { HOBJ o = h_get(c, A(0), T_PROC); return !o ? 0 : o == &g_self_proc ? (u32)getpid() : (u32)o->pid; }
API(OpenThread) { u32 id = U(2); pthread_mutex_lock(&g_lock); Obj *f = NULL; for (u32 i = 0; i < g_hn; i++) if (g_h[i] && g_h[i]->type == T_THREAD && g_h[i]->id == id) f = g_h[i]; pthread_mutex_unlock(&g_lock); if (id == tid(c)) f = c->thread; return f ? h_add(f) : fail(c, E_PARAM); }
API(Sleep) { u32 ms = U(0); if (!ms) sched_yield(); else if (ms == 0xffffffff) for (;;) pause(); else ps_sleep_ns((u64)ms * 1000000ull); return 0; }
API(SleepEx) {
    u32 ms = U(0);
    bool alert = I(1) != 0;
    if (!alert) return api_Sleep(c);
    if (ps_drain_apcs(c)) return 192; /* WAIT_IO_COMPLETION */
    if (!ms) { sched_yield(); return 0; }
    Obj *t = c->thread;
    u64 end = ms == 0xffffffffu ? ~0ull : now_ns() + (u64)ms * 1000000ull;
    pthread_mutex_lock(&g_lock);
    t->waiters++;
    while (!t->apc_head) {
        u64 now = now_ns();
        if (end != ~0ull && now >= end) break;
        cond_wait_ns(&t->cv, &g_lock, end == ~0ull ? ~0ull : end - now);
    }
    t->waiters--;
    pthread_mutex_unlock(&g_lock);
    return ps_drain_apcs(c) ? 192 : 0;
}
API(SwitchToThread) { sched_yield(); return 1; }
API(QueueUserAPC) {
    u64 fn = A(0), th = A(1), data = A(2);
    if (!fn) return fail(c, E_PARAM);
    HOBJ to = th == ~1ull ? NULL : h_get(c, th, T_THREAD);
    Obj *t = th == ~1ull ? (Obj *)c->thread : to;
    if (!t) return fail(c, E_HANDLE);
    return apc_push_obj(t, fn, 1, data, 0, 0) ? 1 : fail(c, E_PARAM);
}
/* Thread-local slots: 64 in the TEB, 1024 more behind it */
static u8 g_tls[1088], g_fls[128];
static u64 g_fls_cb[128];
static u64 *tls_slot(Cpu *c, u32 i) {
    if (i < 64) return (u64 *)(void *)(c->teb + 0x1480) + i;
    if (i >= 1088) return NULL;
    u64 *x;
    memcpy(&x, c->teb + 0x1780, 8);
    if (!x) { x = need(calloc(1024, 8)); memcpy(c->teb + 0x1780, &x, 8); }
    return x + (i - 64);
}
API(TlsAlloc) { pthread_mutex_lock(&g_lock); u32 i = 0; while (i < 1088 && g_tls[i]) i++; if (i < 1088) g_tls[i] = 1; pthread_mutex_unlock(&g_lock); if (i == 1088) { fail(c, E_NOITEMS); return 0xffffffff; } ps_tls_zero_slot(i); *tls_slot(c, i) = 0; return i; }
API(TlsFree) { u32 i = U(0); pthread_mutex_lock(&g_lock); bool ok = i < 1088 && g_tls[i]; if (ok) g_tls[i] = 0; pthread_mutex_unlock(&g_lock); return ok ? 1 : fail(c, E_PARAM); }
API(TlsGetValue) { u64 *s = tls_slot(c, U(0)); if (!s) return fail(c, E_PARAM); set_err(c, 0); return *s; }
API(TlsSetValue) { u64 *s = tls_slot(c, U(0)); if (!s) return fail(c, E_PARAM); *s = A(1); return 1; }
API(FlsAlloc) { pthread_mutex_lock(&g_lock); u32 i = 1; while (i < 128 && g_fls[i]) i++; if (i < 128) { g_fls[i] = 1; g_fls_cb[i] = A(0); } pthread_mutex_unlock(&g_lock); if (i == 128) { fail(c, E_NOITEMS); return 0xffffffff; } crt(c)->fls[i] = 0; return i; }
API(FlsFree) { u32 i = U(0); pthread_mutex_lock(&g_lock); bool ok = i < 128 && g_fls[i]; u64 cb = ok ? g_fls_cb[i] : 0; if (ok) { g_fls[i] = 0; g_fls_cb[i] = 0; } pthread_mutex_unlock(&g_lock); if (!ok) return fail(c, E_PARAM); u64 v = crt(c)->fls[i]; crt(c)->fls[i] = 0; if (v && cb) PS_CALL(c, cb, v); return 1; }
API(FlsGetValue) { u32 i = U(0); if (i >= 128) return fail(c, E_PARAM); set_err(c, 0); return crt(c)->fls[i]; }
API(FlsSetValue) { u32 i = U(0); if (i >= 128) return fail(c, E_PARAM); crt(c)->fls[i] = A(1); return 1; }
static void fls_run(Cpu *c) { if (!c->crt) return; for (u32 i = 1; i < 128; i++) { u64 v = crt(c)->fls[i]; if (v && g_fls[i] && g_fls_cb[i]) { crt(c)->fls[i] = 0; PS_CALL(c, g_fls_cb[i], v); } } }

/* ---- processes ---- */
/* The host keeps 8 bits of an exit code, Windows 32. The whole code goes through a pipe, which a program that we start finds as descriptor 3. */
static int g_exit_fd = -1;
__attribute__((constructor)) static void exit_fd_init(void) {
    const char *v = getenv("PICOSOFT_EXIT_FD");
    struct stat st;
    if (!v) return;
    if (!strcmp(v, "3") && !fstat(3, &st) && S_ISFIFO(st.st_mode) && (g_exit_fd = fcntl(3, F_DUPFD_CLOEXEC, 64)) >= 0) close(3);
    unsetenv("PICOSOFT_EXIT_FD");
}
static void exit_tell(u32 code) { if (g_exit_fd >= 0 && write(g_exit_fd, &code, 4) != 4) {} }
API(ExitProcess) { ps_exit(U(0)); }
ALIAS(RtlExitUserProcess, ExitProcess)
API(TerminateProcess) {
    HOBJ o = h_get(c, A(0), T_PROC);
    if (!o) return 0;
    if (o == &g_self_proc) ps_exit(U(1));
    pthread_mutex_lock(&g_lock);
    u32 e = o->signaled || o->reaping ? E_ACCESS : kill(o->pid,SIGKILL) ? err_of(errno) : 0;
    if (!e) { o->max=1; o->count=I(1); }
    pthread_mutex_unlock(&g_lock);
    return e ? fail(c,e) : 1;
}
API(GetExitCodeProcess) { HOBJ o = h_get(c, A(0), T_PROC); if (!o) return 0; PUT(u32, 1, o->exit); return 1; }
API(OpenProcess) { u32 id = U(2); if (id == (u32)getpid()) return ~0ull; pthread_mutex_lock(&g_lock); Obj *f = NULL; for (u32 i = 0; i < g_hn; i++) if (g_h[i] && g_h[i]->type == T_PROC && (u32)g_h[i]->pid == id) f = g_h[i]; pthread_mutex_unlock(&g_lock); return f ? h_add(f) : fail(c, E_PARAM); }
API(GetProcessTimes) {
    struct rusage r;
    HOBJ o = h_get(c, A(0), T_PROC);
    if (!o) return 0;
    getrusage(o == &g_self_proc ? RUSAGE_SELF : RUSAGE_CHILDREN, &r);
    PUT(u64, 1, now_ft()); PUT(u64, 2, 0);
    PUT(u64, 3, (u64)r.ru_stime.tv_sec * 10000000 + (u64)r.ru_stime.tv_usec * 10); PUT(u64, 4, (u64)r.ru_utime.tv_sec * 10000000 + (u64)r.ru_utime.tv_usec * 10);
    return 1;
}
API(GetThreadTimes) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); PUT(u64, 1, now_ft()); PUT(u64, 2, 0); PUT(u64, 3, 0); PUT(u64, 4, (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100); return 1; }
/* --timeout holds for everything that the run starts: each program gets the time of the end, on a clock that all processes share, and ends itself then.
 * That also reaches a program whose parent is gone. g_kids are the programs of this process that still run. */
static u64 g_deadline; /* ms; 0: none */
static pid_t *g_kids;
static int g_kidn;
static pthread_mutex_t g_kid_lock = PTHREAD_MUTEX_INITIALIZER;
static u64 clock_ms(void) { /* like nanosleep, it stands still while the computer sleeps */
    struct timespec t;
#ifdef __APPLE__
    clock_gettime(CLOCK_UPTIME_RAW, &t);
#else
    clock_gettime(CLOCK_MONOTONIC, &t);
#endif
    return (u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000;
}
static void kid_add(pid_t pid) {
    pthread_mutex_lock(&g_kid_lock);
    g_kids = need(realloc(g_kids, (size_t)(g_kidn + 1) * sizeof *g_kids));
    g_kids[g_kidn++] = pid;
    pthread_mutex_unlock(&g_kid_lock);
}
static void kid_gone(pid_t pid) {
    pthread_mutex_lock(&g_kid_lock);
    for (int i = 0; i < g_kidn; i++) if (g_kids[i] == pid) { g_kids[i] = g_kids[--g_kidn]; break; }
    pthread_mutex_unlock(&g_kid_lock);
}
static u32 proc_end(pid_t pid, int from) { /* waits for a program that we started; its 32-bit exit code */
    int st = 0;
    u32 code = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    kid_gone(pid);
    if (g_deadline && clock_ms() >= g_deadline) for (;;) pause(); /* the time is up for this program too: it must not go on with the next step */
    if (!WIFEXITED(st)) code = 0xC0000005;
    else if (read(from, &code, 4) != 4) code = (u32)WEXITSTATUS(st);
    close(from);
    return code;
}
static void *proc_wait(void *a) {
    Obj *o = a;
    /* Wait without reaping first. Keep the pid reserved while a job
     * snapshot is walking this process outside the handle lock. */
    siginfo_t si = {0};
    while (waitid(P_PID,o->pid,&si,WEXITED|WNOWAIT) && errno == EINTR) {}
    pthread_mutex_lock(&g_lock);
    o->reaping = true;
    while (o->killing) ps_cond_wait(&g_cond,&g_lock);
    pthread_mutex_unlock(&g_lock);
    u32 code = proc_end(o->pid, o->fd);
    pthread_mutex_lock(&g_lock);
    if (o->max) code = (u32)o->count;
    Obj **link = &g_children;
    while (*link != o) link = &(*link)->next;
    *link = o->next;
    Obj *t = o->primary;
    if (t) {
        t->exit = code; t->signaled = true;
        if (t->fd >= 0) { close(t->fd); t->fd = -1; }
    }
    o->exit = code; o->signaled = true;
    bool last = --o->refs <= 0;
    if (t) wake_obj(t, true);
    wake_obj(o, true);
    pthread_mutex_unlock(&g_lock);
    h_put(t);
    if (last) obj_free(o);
    return NULL;
}
#include "picosoft_wait.inc"
/* Starts another PicoSoft for the program, or for a line of cmd.exe when exe is NULL. from: gets the pipe with its exit code. Returns an errno. */
static _Thread_local bool tls_spawn_inherit;
static _Thread_local char *tls_crt_fds;
static char *crt_fds_env_build(void);
static int start_self(const char *exe, const char *cmdline, char **e, const char *cwd, const int fds[3], pid_t *pid, int *from, int gate) {
    int told[2];
    if (pipe(told)) return errno;
    fcntl(told[0], F_SETFD, FD_CLOEXEC);
    fcntl(told[0], F_SETFL, O_NONBLOCK);
    struct { u64 h; int type; int src_fd; int hi_fd; u64 size; u32 flags; i32 max; } inh[64];
    int inh_n = 0;
    if (exe && tls_spawn_inherit) {
        pthread_mutex_lock(&g_lock);
        for (u32 i = 16; i < g_hn && inh_n < 64; i++) {
            Obj *o = g_h[i];
            if (!o || !o->inherit || o->fd < 0 || o->pipe) continue;
            if (o->type != T_FILE && o->type != T_MAP) continue;
            inh[inh_n].h = (u64)i * 4;
            inh[inh_n].type = o->type;
            inh[inh_n].src_fd = o->fd;
            inh[inh_n].hi_fd = -1;
            inh[inh_n].size = o->size;
            inh[inh_n].flags = (o->anon_pipe ? 1u : 0u) | (o->dir ? 2u : 0u) | (o->append ? 4u : 0u);
            inh[inh_n].max = o->max;
            inh_n++;
        }
        pthread_mutex_unlock(&g_lock);
    }
    int min_tmp = 10 + inh_n;
    int to = fcntl(told[1], F_DUPFD_CLOEXEC, min_tmp);
    close(told[1]);
    if (to < 0) { int was = errno; close(told[0]); return was; }
    int gate_hi = gate >= 0 ? fcntl(gate, F_DUPFD_CLOEXEC, min_tmp) : -1;
    int hi[3];
    for (int i = 0; i < 3; i++) hi[i] = fcntl(fds[i] >= 0 ? fds[i] : i, F_DUPFD_CLOEXEC, min_tmp);
    for (int i = 0; i < inh_n; i++) inh[i].hi_fd = fcntl(inh[i].src_fd, F_DUPFD_CLOEXEC, min_tmp);
    char *inh_env = NULL;
    if (inh_n > 0) {
        size_t cap = (size_t)inh_n * 64 + 32;
        inh_env = need(malloc(cap));
        size_t pos = (size_t)snprintf(inh_env, cap, "PICOSOFT_INHERIT=");
        int dst = 5;
        for (int i = 0; i < inh_n; i++) {
            if (inh[i].hi_fd < 0) continue;
            pos += (size_t)snprintf(inh_env + pos, cap - pos, "%s%llx:%d:%d:%llx:%x:%x",
                pos > 17 ? "," : "", (unsigned long long)inh[i].h, inh[i].type, dst++,
                (unsigned long long)inh[i].size, inh[i].flags, (unsigned)inh[i].max);
        }
    }
    posix_spawn_file_actions_t fa;
    posix_spawnattr_t at;
    int n = 0;
    while (e && e[n]) n++;
    char **ev = need(calloc((size_t)n + 7, sizeof *ev)), mark[] = "PICOSOFT_GUEST_ENV=1", tell[] = "PICOSOFT_EXIT_FD=3", until[48];
    int k = 0;
    ev[k++] = mark;
    ev[k++] = tell;
    if (gate_hi >= 0) ev[k++] = "PICOSOFT_RESUME=4";
    if (inh_env) ev[k++] = inh_env;
    if (exe && tls_crt_fds) ev[k++] = tls_crt_fds;
    if (g_deadline) { snprintf(until, sizeof until, "PICOSOFT_DEADLINE=%llu", (unsigned long long)g_deadline); ev[k++] = until; }
    for (int i = 0; i < n; i++) if (strncmp(e[i], "PICOSOFT_RESUME=", 16) && strncmp(e[i], "PICOSOFT_GUEST_ENV=", 19) && strncmp(e[i], "PICOSOFT_EXIT_FD=", 17) && strncmp(e[i], "PICOSOFT_DEADLINE=", 18) && strncmp(e[i], "PICOSOFT_INHERIT=", 17) && strncmp(e[i], "PICOSOFT_CRT_FDS=", 17)) ev[k++] = e[i];
    posix_spawn_file_actions_init(&fa);
    posix_spawnattr_init(&at);
    for (int i = 0; i < 3; i++) if (hi[i] >= 0) posix_spawn_file_actions_adddup2(&fa, hi[i], i);
    posix_spawn_file_actions_adddup2(&fa, to, 3);
    if (gate_hi >= 0) posix_spawn_file_actions_adddup2(&fa, gate_hi, 4);
    for (int i = 0, dst = 5; i < inh_n; i++) if (inh[i].hi_fd >= 0) posix_spawn_file_actions_adddup2(&fa, inh[i].hi_fd, dst++);
#ifdef __APPLE__
    posix_spawnattr_setflags(&at, POSIX_SPAWN_CLOEXEC_DEFAULT);
#endif
    reg_flush();
    char *argv[24];
    int ak = 0;
    argv[ak++] = ps_opt.self;
    argv[ak++] = "run";
    argv[ak++] = "--bottle-path"; argv[ak++] = ps_opt.bottle;
    if (ps_opt.gui) argv[ak++] = "--gui";
    else if (ps_opt.headless) { argv[ak++] = "--headless"; argv[ak++] = "--mute-audio"; }
    if (ps_opt.lf) argv[ak++] = "--lf";
    if (ps_opt.backend && ps_opt.backend[0]) { argv[ak++] = "--backend"; argv[ak++] = ps_opt.backend; }
    argv[ak++] = "--cwd"; argv[ak++] = (char *)(cwd ? cwd : ".");
    argv[ak++] = "--cmdline"; argv[ak++] = (char *)cmdline;
    argv[ak++] = (char *)exe;
    argv[ak] = NULL;
    char *sh[] = {ps_opt.self, "cmd-c", "--bottle-path", ps_opt.bottle, "--cwd", (char *)(cwd ? cwd : "."), (char *)cmdline, NULL};
    int r = posix_spawn(pid, ps_opt.self, &fa, &at, exe ? argv : sh, ev);
    close(to);
    if (gate_hi >= 0) close(gate_hi);
    for (int i = 0; i < 3; i++) if (hi[i] >= 0) close(hi[i]);
    for (int i = 0; i < inh_n; i++) if (inh[i].hi_fd >= 0) close(inh[i].hi_fd);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    free(inh_env);
    free(ev);
    if (r) close(told[0]); else { *from = told[0]; kid_add(*pid); }
    return r;
}
static Obj *spawn(Cpu *c, const char *exe, const char *cmdline, char **env, const char *cwd, const int fds[3], Obj *primary) {
    pid_t pid;
    int gate[2] = {-1, -1};
    if (primary && primary->suspended) {
        if (pipe(gate)) { fail_errno(c); return NULL; }
        for (int i = 0; i < 2; i++) fcntl(gate[i], F_SETFD, FD_CLOEXEC);
    }
    int from, r = start_self(exe, cmdline, env ? env : g_env, cwd, fds, &pid, &from, gate[0]);
    if (gate[0] >= 0) { close(gate[0]); if (r) close(gate[1]); else primary->fd = gate[1]; }
    if (r) { set_err(c, err_of(r)); return NULL; }
    Obj *o = obj_new(T_PROC);
    o->pid = pid; o->fd = from; o->exit = 259; o->refs = 2; /* waiter and caller */
    o->primary = primary;
    if (primary) { primary->refs = 2; primary->exit = 259; primary->id = (u32)pid + 1; }
    pthread_mutex_lock(&g_lock);
    o->next = g_children; g_children = o;
    if (!watch_child(o)) {
        g_children = o->next; pthread_mutex_unlock(&g_lock);
        kill(pid, SIGKILL); proc_end(pid, from); if (gate[1] >= 0) close(gate[1]); obj_free(o); set_err(c, E_MEM); return NULL;
    }
    pthread_mutex_unlock(&g_lock);
    return o;
}
static char *exe_search(Cpu *c, const char *name) { /* host path of a program, or NULL */
    char dir[PATH_MAX];
    struct stat st;
    bool path = strpbrk(name, "\\/:") != NULL;
    char *name_dup = strdup(name[0] == '/' && name[1] != '/' ? full_path(c, name) : name);
    snprintf(dir, sizeof dir, "%s", ps_opt.exe);
    char *s = strrchr(dir, '/');
    if (s) *s = 0;
    const char *pv = env_get("PATH");
    char *list = need(malloc(strlen(pv ? pv : "") + 64));
    sprintf(list, "%s;C:\\windows\\system32;%s", ".", pv ? pv : "");
    char *found = NULL;
    for (int ext = 0; ext < 2 && !found; ext++) {
        char *n = need(malloc(strlen(name_dup) + 8));
        sprintf(n, "%s%s", name_dup, ext ? ".exe" : "");
        if (path) {
            char *h = host_path(c, n);
            if (h && !stat(h, &st) && S_ISREG(st.st_mode)) found = strdup(h);
            free(n);
            continue;
        }
        char *t = need(malloc(strlen(dir) + strlen(n) + 4));
        sprintf(t, "%s/%s", dir, n);
        char *ft = fold(c, t);
        free(t);
        if (ft && !stat(ft, &st) && S_ISREG(st.st_mode)) { found = strdup(ft); free(n); break; }
        char *l = strdup(list);
        for (char *p = l, *q; p && !found; p = q) {
            if ((q = strchr(p, ';'))) *q++ = 0;
            if (!*p) continue;
            char *w = need(malloc(strlen(p) + strlen(n) + 4));
            sprintf(w, "%s\\%s", p, n);
            char *h = host_path(c, w);
            free(w);
            if (h && !stat(h, &st) && S_ISREG(st.st_mode)) found = strdup(h);
        }
        free(l);
        free(n);
    }
    free(list);
    free(name_dup);
    if (!found) return NULL;
    char *ret = tmp(c, strlen(found));
    strcpy(ret, found);
    free(found);
    return ret;
}
static int std_fd(Cpu *c, u64 h, int dflt) { HOBJ o = h ? h_get(c, h, T_FILE) : NULL; return o ? o->fd : dflt; }
static bool is_batch(const char *p) { size_t n = strlen(p); return n > 4 && (!strcasecmp(p + n - 4, ".bat") || !strcasecmp(p + n - 4, ".cmd")); }
static const char *after_first(const char *s) { /* a command line without the program's name */
    bool q = false;
    while (*s == ' ' || *s == '\t') s++;
    for (; *s && (q || (*s != ' ' && *s != '\t')); s++) if (*s == '"') q = !q;
    while (*s == ' ' || *s == '\t') s++;
    return s;
}
AW(CreateProcess) {
    char *app = str_in(c, W, A(0)), *cmd = str_in(c, W, A(1)), *cwd = str_in(c, W, A(7)), *exe = NULL;
    u64 envp = A(6);
    u8 *si = P(u8, 8);
    if (!app && !cmd) return fail(c, E_PARAM);
    if (!app && !*cmd) return fail(c, E_NOFILE);
    if (!cmd || !*cmd) { cmd = tmp(c, strlen(app) + 3); sprintf(cmd, "\"%s\"", app); }
    int n;
    char *first;
    if (app) first = app; else { char **v = split_args(cmd, &n); first = tmp(c, strlen(v[0])); strcpy(first, v[0]); free(v[0]); free(v); }
    const char *base = first;
    for (const char *p = first; *p; p++) if (*p == '\\' || *p == '/') base = p + 1;
    bool shell = !strcasecmp(base, "cmd.exe") || !strcasecmp(base, "cmd");
    /* An explicit lpApplicationName is a filename, not a PATH search.
     * Neither form changes argv[0] of a supplied nonempty command line. */
    if (!shell) {
        if (!*first) return fail(c, E_NOFILE);
        if (app) exe = host_path(c, app[0] == '/' && app[1] != '/' ? full_path(c, app) : app);
        else exe = exe_search(c, first);
        if (!exe) return fail(c, E_NOFILE);
    }
    if (cwd) { struct stat st; if (stat(host_path(c, cwd), &st) || !S_ISDIR(st.st_mode)) return fail(c, E_DIR); }
    if (shell) { const char *a = after_first(cmd); cmd = tmp(c, strlen(a) + 1); strcpy(cmd, a); }
    else if (is_batch(exe)) { /* the system gives a batch file to cmd.exe */
        char full[PATH_MAX];
        const char *w = win_path(c, realpath(exe, full) ? full : exe), *a = after_first(cmd);
        char *l = tmp(c, strlen(w) + strlen(a) + 12);
        sprintf(l, "/s /c \"\"%s\" %s\"", w, a);
        cmd = l; exe = NULL;
    } else {
        char mz[2] = "";
        int fd = open(exe, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return fail_errno(c);
        bool ok = read(fd, mz, 2) == 2 && mz[0] == 'M' && mz[1] == 'Z';
        close(fd);
        if (!ok) return fail(c, 193);
    }
    /* Opaque child startup data is not a CRT descriptor list. Replaying
     * the same image and command without that state can turn a fork into
     * an unbounded chain of fresh processes. Fail before spawning. */
    if (exe && si && ps_opt.cmdline && !strcmp(cmd, ps_opt.cmdline)) {
        u16 len;
        const void *data;
        memcpy(&len, si + 66, 2);
        memcpy(&data, si + 72, 8);
        if (len && data) {
            u32 count = 0;
            if (len >= 4) memcpy(&count, data, 4);
            struct stat child, self;
            if ((count > 2048 || len != 4 + count * 9) && !stat(exe, &child) && !stat(ps_opt.exe, &self) &&
                child.st_dev == self.st_dev && child.st_ino == self.st_ino) return fail(c, E_UNSUP);
        }
    }
    /* Reading the environment reuses the short-lived text buffers, so these are copied first. */
    char *own[3] = {exe ? strdup(exe) : NULL, strdup(cmd), cwd ? strdup(host_path(c, cwd)) : NULL};
    exe = own[0]; cmd = own[1];
    char **env = NULL;
    int en = 0;
    if (envp) {
        bool ew = U(5) & 0x400;
        for (u64 p = envp; ew ? *(u16 *)p : *(u8 *)p;) {
            char *e = str_in(c, ew, p);
            env = need(realloc(env, (size_t)(en + 2) * sizeof *env));
            env[en++] = strdup(e);
            p += ew ? (len16((u16 *)p) + 1) * 2 : strlen((char *)p) + 1;
        }
        if (!env) env = need(calloc(1, sizeof *env));
        env[en] = NULL;
    }
    u32 fl = 0;
    if (si) memcpy(&fl, si + 60, 4);
    int fds[3];
    for (int i = 0; i < 3; i++) { u64 h = g_std[i]; if (fl & 0x100) memcpy(&h, si + 80 + 8 * i, 8); fds[i] = std_fd(c, h, i); }
    Obj *t = obj_new(T_THREAD); t->suspended = !!(U(5) & 4);
    tls_spawn_inherit = !!U(4);
    char *crt_fds_env = NULL;
    if (U(4)) {
        u16 cb2 = 0; u64 lp2 = 0;
        if (si) { memcpy(&cb2, si + 66, 2); memcpy(&lp2, si + 72, 8); }
        if (cb2 >= 4 && lp2) {
            i32 cnt = 0; memcpy(&cnt, (void *)lp2, 4);
            if (cnt > 0 && cnt <= 2048 && (u32)(4 + cnt + cnt * 8) <= (u32)cb2) {
                const u8 *flb = (const u8 *)lp2 + 4;
                const u8 *hb = (const u8 *)lp2 + 4 + cnt;
                size_t cap = (size_t)cnt * 32 + 32, pos = 0;
                crt_fds_env = need(malloc(cap));
                pos = (size_t)snprintf(crt_fds_env, cap, "PICOSOFT_CRT_FDS=");
                for (int i = 3; i < cnt; i++) {
                    u64 fh = 0; memcpy(&fh, hb + i * 8, 8);
                    if ((flb[i] & 1) && fh != ~0ull && fh != 0)
                        pos += (size_t)snprintf(crt_fds_env + pos, cap - pos, "%s%d:%llx:%x", pos > 17 ? "," : "", i, (unsigned long long)fh, (unsigned)flb[i]);
                }
                if (pos == 17) { free(crt_fds_env); crt_fds_env = NULL; }
            }
        } else {
            crt_fds_env = crt_fds_env_build();
        }
    }
    tls_crt_fds = crt_fds_env;
    HOBJ o = spawn(c, exe, cmd, env, own[2], fds, t);
    tls_spawn_inherit = false;
    tls_crt_fds = NULL;
    free(crt_fds_env);
    for (int i = 0; i < 3; i++) free(own[i]);
    for (int i = 0; i < en; i++) free(env[i]);
    free(env);
    if (!o) { obj_free(t); return 0; }
    u64 *pi = P(u64, 9);
    pi[0] = h_add(o); pi[1] = h_add(t); h_put(t);
    ((u32 *)pi)[4] = (u32)o->pid; ((u32 *)pi)[5] = (u32)o->pid + 1;
    return 1;
}
static i32 run_command(Cpu *c, const char *cmd) {
    int fds[3] = {0, 1, 2};
    char *line = need(malloc(strlen(cmd) + 4));
    sprintf(line, "/c %s", cmd);
    HOBJ o = spawn(c, NULL, line, NULL, NULL, fds, NULL);
    free(line);
    if (!o) return -1;
    u64 h = h_add(o);
    wait_objs(c, &o, 1, false, 0xffffffff);
    i32 v = (i32)o->exit;
    h_close(h);
    return v;
}
API(CreateJobObjectW) { return h_add(obj_new(T_JOB)); }
ALIAS(CreateJobObjectA, CreateJobObjectW)
API(SetInformationJobObject) {
    HOBJ j = h_get(c, A(0), T_JOB);
    if (!j) return 0;
    if ((U(1) != 9 && U(1) != 2) || !A(2) || U(3) < 20) return fail(c, E_PARAM);
    pthread_mutex_lock(&g_lock); j->max = P(u32,2)[4]; pthread_mutex_unlock(&g_lock);
    return 1;
}
API(QueryInformationJobObject) {
    HOBJ j = h_get(c, A(0), T_JOB);
    if (!j) return 0;
    if (U(1) == 3) { /* JobObjectBasicProcessIdList */
        if (!A(2) || U(3)<8) return fail(c,24);
        u32 cap = (U(3)-8)/8, n = 0;
        pthread_mutex_lock(&g_lock);
        for (Obj *p=g_children; p; p=p->next) if (p->job == j) {
            if (n < cap) P(u64,2)[1+n] = p->pid;
            n++;
        }
        pthread_mutex_unlock(&g_lock);
        P(u32,2)[0] = n; P(u32,2)[1] = n < cap ? n : cap;
        PUT(u32,4,8+8*n);
        return n <= cap ? 1 : fail(c,234);
    }
    u32 n = U(1) == 9 ? 144 : U(1) == 2 ? 64 : 0;
    if (!n || !A(2) || U(3) < n) return fail(c, E_PARAM);
    memset(P(void,2), 0, n); P(u32,2)[4] = j->max; PUT(u32,4,n); return 1;
}
API(AssignProcessToJobObject) {
    HOBJ j = h_get(c, A(0), T_JOB);
    HOBJ p = h_get(c, A(1), T_PROC);
    if (!j || !p) return 0;
    pthread_mutex_lock(&g_lock);
    Obj *old = p->job;
    j->refs++;
    p->job = j;
    pthread_mutex_unlock(&g_lock);
    if (old) h_put(old);
    return 1;
}
static void kill_tree(pid_t pid) { /* a job ends with everything that its programs started */
    pid_t kids[256];
    int n = 0;
#ifdef __APPLE__
    n = proc_listchildpids(pid, kids, sizeof kids);
#else
    char p[64];
    snprintf(p, sizeof p, "/proc/%d/task/%d/children", (int)pid, (int)pid);
    FILE *f = fopen(p, "re");
    for (int k; f && n < 256 && fscanf(f, "%d", &k) == 1;) kids[n++] = k;
    if (f) fclose(f);
#endif
    kill(pid, SIGKILL);
    for (int i = 0; i < n && i < 256; i++) kill_tree(kids[i]);
}
/* Called and returned with g_lock held. The reaper owns a reference
 * until killing drops to zero. No /proc or process-tree I/O under g_lock. */
static void job_end(Obj *j, u32 code) {
    size_t cap = 0, n = 0;
    for (Obj *p = g_children; p; p = p->next) cap++;
    if (!cap) return;
    Obj **list = need(calloc(cap,sizeof *list));
    for (Obj *p = g_children; p; p = p->next) {
        if (!p->job || (j ? p->job != j : !(p->job->max & 0x2000)) || p->reaping) continue;
        p->max = 1; p->count = code;
        p->killing++;
        list[n++] = p;
    }
    pthread_mutex_unlock(&g_lock);
    for (size_t i=0; i<n; i++) kill_tree(list[i]->pid);
    pthread_mutex_lock(&g_lock);
    for (size_t i=0; i<n; i++) list[i]->killing--;
    ps_cond_broadcast(&g_cond);
    free(list);
}
API(TerminateJobObject) {
    HOBJ j = h_get(c, A(0), T_JOB);
    if (!j) return 0;
    pthread_mutex_lock(&g_lock); job_end(j, U(1)); pthread_mutex_unlock(&g_lock);
    return 1;
}
API(IsProcessInJob) {
    HOBJ p = h_get(c, A(0), T_PROC);
    HOBJ j = A(1) ? h_get(c, A(1), T_JOB) : NULL;
    if (!p || (A(1) && !j)) return 0;
    pthread_mutex_lock(&g_lock); PUT(u32, 2, j ? (p->job == j) : (p->job != NULL)); pthread_mutex_unlock(&g_lock);
    return 1;
}
API(InitializeProcThreadAttributeList) { u64 *n = P(u64, 3); if (!A(0) || *n < 64) { *n = 64; return fail(c, E_BUF); } memset(P(void, 0), 0, 64); return 1; }
CONST(UpdateProcThreadAttribute, 1) CONST(DeleteProcThreadAttributeList, 0)
API(IsWow64Process) { PUT(u32, 1, !!ps_bias); return 1; }
API(IsProcessorFeaturePresent) {
    u32 f = U(0);
    if (c->native) return f < 64 && ((ps_arm_pf_mask() >> f) & 1);
    return f == 2 || f == 28 || f == 32 || f == 42 || f == 6 || f == 8 || f == 10 || f == 12 || f == 13 || f == 14 || f == 23 || f == 36 || f == 37 || f == 38;
}
/* A snapshot shows the program itself; processes of the host are not its business. */
API(CreateToolhelp32Snapshot) { return h_add(obj_new(T_SNAP)); }
API(Process32FirstW) { u8 *p = P(u8, 1); u32 id = (u32)getpid(), n = 1; HOBJ sn = h_get(c, A(0), T_SNAP); if (!sn) return 0; memset(p + 4, 0, 564); memcpy(p + 8, &id, 4); memcpy(p + 28, &n, 4); str_cut(true, (u64)(p + 44), 260, ps_exe->name); return 1; }
API(Process32NextW) { return fail(c, E_NOMORE); }
CONST(WerGetFlags, 0x80004005) CONST(WerSetFlags, 0) CONST(GenerateConsoleCtrlEvent, 0)
API(SetHandleCount) { return A(0); }
API(RaiseFailFastException) { u32 code = A(0) ? *P(u32, 0) : 0xC0000602; ps_fatal(code, "the program stopped itself (fail fast, 0x%08X)", code); }
AW(SearchPath) { char *f = str_in(c, W, A(1)), *x = str_in(c, W, A(2)), *n = tmp(c, strlen(f) + (x ? strlen(x) : 0) + 1); sprintf(n, "%s%s", f, x && !strrchr(f, '.') ? x : ""); char *h = exe_search(c, n); if (!h) return fail(c, E_NOFILE); char *w = win_path(c, h); u32 r = str_out(W, A(4), U(3), w); if (A(5) && A(4) && r < U(3)) { char *b = strrchr(w, '\\'); u32 at = 0; if (b) { b[1] = 0; at = str_units(W, w) - 1; } *P(u64, 5) = A(4) + at * (W ? 2u : 1u); } return r; }
API(ImageDirectoryEntryToData) { u8 *b = P(u8, 0); u32 pe, v[2]; memcpy(&pe, b + 60, 4); PUT(u32, 3, 0); if (U(2) > 15) return 0; memcpy(v, b + pe + 24 + 112 + 8 * U(2), 8); PUT(u32, 3, v[1]); return v[0] ? (u64)b + v[0] : 0; }
API(QueryFullProcessImageNameW) { char *w = win_path(c, ps_opt.exe); u32 *n = P(u32, 3), k = str_units(true, w); if (k > *n) return fail(c, E_BUF); *n = str_out(true, A(2), *n, w); return 1; }
API(K32GetProcessMemoryInfo) { u64 *q = P(u64, 1); struct rusage r; getrusage(RUSAGE_SELF, &r); u64 b = (u64)r.ru_maxrss; memset((u8 *)q + 8, 0, 64); for (int i = 1; i < 9; i++) q[i] = b; return 1; }
ALIAS(GetProcessMemoryInfo, K32GetProcessMemoryInfo)

/* ---- modules ---- */
static Module *mod_of(u64 h) { if (!h) return ps_exe; if (ps_bias && h <= UINT32_MAX) h = ptr32(h); for (Module *m = ps_modules; m; m = m->next) if ((u64)m->base == h) return m; return NULL; }
static char *mod_path(Cpu *c, Module *m) { if (m->path) { char t[PATH_MAX]; return win_path(c, own_path(m->path, t) ? t : m->path); } char *t = tmp(c, 100); sprintf(t, "C:\\windows\\system32\\%s", m->name); return t; }
AW(GetModuleHandle) { char *n = str_in(c, W, A(0)); Module *m = n ? ps_module_named(n) : ps_exe; if (!m && n && ps_system_dll(n)) { char e[300]; m = ps_load_name(n, e, sizeof e); } return m ? (u64)m->base : fail(c, E_MOD); }
AW(GetModuleHandleEx) { u32 f = U(0); Module *m; if (f & 4) m = ps_module_at(A(1)); else { char *n = str_in(c, W, A(1)); m = n ? ps_module_named(n) : ps_exe; } PUT(u64, 2, m ? (u64)m->base : 0); return m ? 1 : fail(c, E_MOD); }
AW(GetModuleFileName) {
    Module *m = mod_of(A(0));
    if (!m) return fail(c, E_MOD);
    char *p = mod_path(c, m);
    u32 n = str_units(W, p);
    set_err(c, 0);
    if (n > U(2)) { str_cut(W, A(1), U(2), p); set_err(c, E_BUF); return U(2); }
    return str_out(W, A(1), U(2), p);
}
static u64 load_dll(Cpu *c, const char *name) {
    char e[PATH_MAX + 200] = "";
    if (!name) return fail(c, E_PARAM);
    Module *m = ps_load_and_attach(c, name, e, sizeof e);
    if (!m) { if (strncmp(e, "cannot find", 11)) fprintf(stderr, "picosoft: %s\n", e); return fail(c, E_MOD); }
    return (u64)m->base;
}
AW(LoadLibrary) { return load_dll(c, str_in(c, W, A(0))); }
AW(LoadLibraryEx) { return load_dll(c, str_in(c, W, A(0))); }
API(FreeLibrary) { Module *m = mod_of(A(0)); if (!m) return fail(c, E_MOD); ps_unload(m); return 1; }
CONST(DisableThreadLibraryCalls, 1) CONST(SetDllDirectoryW, 1) CONST(SetDllDirectoryA, 1) CONST(SetDefaultDllDirectories, 1) CONST(AddDllDirectory, 1)
char ps_not_found[128];
API(GetProcAddress) { Module *m = mod_of(A(0)); if (!m) return fail(c, E_MOD); u64 v = A(1) < 65536 ? ps_proc(m, NULL, U(1)) : ps_proc(m, P(char, 1), 0); if (!v && A(1) >= 65536) snprintf(ps_not_found, sizeof ps_not_found, "%s from %s", P(char, 1), m->name); return v ? v : fail(c, E_PROC); }
API(RtlGetCurrentPeb) { u64 p; memcpy(&p, c->teb + 0x60, 8); return p; }

/* ---- exceptions ---- */
API(SetUnhandledExceptionFilter) { u64 o = ps_unhandled_filter; ps_unhandled_filter = A(0); return o; }
API(UnhandledExceptionFilter) { (void)c; return 0; }
API(AddVectoredExceptionHandler) { return ps_veh_add(U(0), A(1)); }
API(RemoveVectoredExceptionHandler) { return ps_veh_remove(A(0)); }
CONST(AddVectoredContinueHandler, 1) CONST(RemoveVectoredContinueHandler, 1)
API(RtlCaptureContext) { u8 *ctx = P(u8, 0); ps_capture(c, ctx); u64 ip = *(u64 *)c->r[RSP], sp = c->r[RSP] + 8; memcpy(ctx + 0xF8, &ip, 8); memcpy(ctx + 0x98, &sp, 8); return 0; }
API(RtlRestoreContext) { ps_restore(c, P(u8, 0)); }
API(RtlLookupFunctionEntry) { u64 b = 0, e = ps_lookup_entry(A(0), &b); PUT(u64, 1, b); return e; }
API(RtlVirtualUnwind) { u64 d = 0, f = 0, h = ps_virtual_unwind(U(0), A(1), A(2), A(3), P(u8, 4), &d, &f); PUT(u64, 5, d); PUT(u64, 6, f); return h; }
API(RtlUnwindEx) { ps_unwind_ex(c, A(0), A(1), P(u8, 2), A(3)); }
API(RtlUnwind) { ps_unwind_ex(c, A(0), A(1), P(u8, 2), A(3)); }
API(RtlAddFunctionTable) { return ps_add_func_table(A(0), U(1), A(2)) ? 1 : 0; }
API(RtlDeleteFunctionTable) { return ps_del_func_table(A(0)) ? 1 : 0; }
API(RtlPcToFileHeader) { Module *m = ps_module_at(A(0)); u64 b = m ? (u64)m->base : 0; PUT(u64, 1, b); return b; }
API(RaiseException) {
    u8 ctx[1232] __attribute__((aligned(16)));
    u64 rec[19] = {0};
    if (c->native) ps_fatal(U(0), "unhandled exception 0x%08X", U(0));
    ps_capture(c, ctx);
    u64 ip = *(u64 *)c->r[RSP], sp = c->r[RSP] + 8;
    memcpy(ctx + 0xF8, &ip, 8); memcpy(ctx + 0x98, &sp, 8);
    rec[0] = U(0) | (u64)(U(1) & 1) << 32;
    rec[2] = ip;
    u32 n = U(2) > 15 ? 15 : U(2);
    rec[3] = n;
    if (A(3)) memcpy(rec + 4, P(void, 3), n * 8);
    ps_dispatch(c, (u8 *)rec, ctx);
}
/* Runs __try/__except and __try/__finally of compiled C code. The table lists the guarded ranges. */
API(__C_specific_handler) {
    u32 *rec = P(u32, 0), *t;
    u64 frame = A(1), *dc = P(u64, 3), base = dc[1], pc = dc[0] - base;
    t = (u32 *)dc[7];
    for (u32 i = (u32)dc[9]; i < t[0]; i++) {
        u32 *s = t + 1 + 4 * i;
        if (pc < s[0] || pc >= s[1]) continue;
        if (!(rec[1] & 6)) {
            if (!s[3]) continue;
            u64 ptrs[2] = {(u64)rec, A(2)};
            i32 v = s[2] == 1 ? 1 : (i32)PS_CALL(c, base + s[2], (u64)ptrs, frame);
            if (v < 0) return 0;
            if (v > 0) ps_unwind_ex(c, frame, base + s[3], (u8 *)rec, rec[0]);
        } else if (s[3]) { if ((rec[1] & 0x20) && dc[4] - base == s[3]) break; }
        else { dc[9] = i + 1; PS_CALL(c, base + s[2], 1, frame); }
    }
    return 1;
}
API(GetLastError) { return get_err(c); }
API(SetLastError) { set_err(c, U(0)); return 0; }
ALIAS(RtlSetLastWin32Error, SetLastError) ALIAS(RtlGetLastWin32Error, GetLastError)
API(RtlNtStatusToDosError) { return dos_of(U(0)); }
ALIAS(RtlNtStatusToDosErrorNoTeb, RtlNtStatusToDosError)
static const struct { u32 n; const char *s; } g_msgs[] = {
    {0, "The operation completed successfully."}, {1, "Incorrect function."}, {2, "The system cannot find the file specified."}, {3, "The system cannot find the path specified."}, {4, "The system cannot open the file."},
    {5, "Access is denied."}, {6, "The handle is invalid."}, {8, "Not enough memory resources are available to process this command."}, {17, "The system cannot move the file to a different disk drive."}, {18, "There are no more files."},
    {31, "A device attached to the system is not functioning."}, {32, "The process cannot access the file because it is being used by another process."}, {33, "The process cannot access the file because another process has locked a portion of the file."},
    {38, "Reached the end of the file."}, {50, "The request is not supported."}, {80, "The file exists."}, {87, "The parameter is incorrect."}, {109, "The pipe has been ended."}, {112, "There is not enough space on the disk."},
    {122, "The data area passed to a system call is too small."}, {123, "The filename, directory name, or volume label syntax is incorrect."}, {126, "The specified module could not be found."}, {127, "The specified procedure could not be found."},
    {145, "The directory is not empty."}, {183, "Cannot create a file when that file already exists."}, {193, "%1 is not a valid Win32 application."}, {203, "The system could not find the environment option that was entered."},
    {206, "The filename or extension is too long."}, {234, "More data is available."}, {259, "No more data is available."}, {267, "The directory name is invalid."}, {487, "Attempt to access invalid address."}, {995, "The I/O operation has been aborted because of either a thread exit or an application request."},
    {998, "Invalid access to memory location."}, {1168, "Element not found."}, {1400, "Invalid window handle."}, {1460, "This operation returned because the timeout period expired."}, {4390, "The file or directory is not a reparse point."},
    {10004, "A blocking operation was interrupted by a call to WSACancelBlockingCall."}, {10013, "An attempt was made to access a socket in a way forbidden by its access permissions."}, {10035, "A non-blocking socket operation could not be completed immediately."},
    {10048, "Only one usage of each socket address (protocol/network address/port) is normally permitted."}, {10049, "The requested address is not valid in its context."}, {10051, "A socket operation was attempted to an unreachable network."},
    {10053, "An established connection was aborted by the software in your host machine."}, {10054, "An existing connection was forcibly closed by the remote host."}, {10057, "A request to send or receive data was disallowed because the socket is not connected and (when sending on a datagram socket using a sendto call) no address was supplied."},
    {10060, "A connection attempt failed because the connected party did not properly respond after a period of time, or established connection failed because connected host has failed to respond."}, {10061, "No connection could be made because the target machine actively refused it."}, {11001, "No such host is known."}};
AW(FormatMessage) {
    u32 f = U(0), id = U(2);
    const char *src = NULL;
    u64 *args = P(u64, 6);
    char *src_owned = NULL;
    if (f & 0x400) { char *s0 = str_in(c, W, A(1)); if (s0) src = src_owned = strdup(s0); }
    else for (size_t i = 0; i < sizeof g_msgs / sizeof *g_msgs; i++) if (g_msgs[i].n == id) src = g_msgs[i].s;
    if (!src) return fail(c, 317);
    size_t cap = strlen(src) + 8, n = 0;
    char *o = need(malloc(cap));
    for (const char *p = src; *p;) {
        char num[32];
        const char *ins = NULL;
        size_t l = 1, used = 1;
        if (*p == '%' && !(f & 0x200) && p[1]) {
            used = 2;
            if (p[1] == 'n') ins = "\r\n"; else if (p[1] == '%') ins = "%"; else if (p[1] == '0') { ins = ""; }
            else if (isdigit((u8)p[1]) && args) {
                u64 v = (f & 0x2000 ? args : *(u64 **)args)[p[1] - '1'];
                if (p[2] == '!') { const char *e = strchr(p + 3, '!'); used = e ? (size_t)(e - p) + 1 : 2; if (e && e[-1] != 's') { snprintf(num, sizeof num, e[-1] == 'x' ? "%x" : e[-1] == 'u' ? "%u" : "%d", (u32)v); ins = num; } }
                if (!ins) ins = str_in(c, W, v);
            } else ins = NULL, used = 1;
        }
        if (ins) l = strlen(ins);
        o = need(realloc(o, cap += l));
        memcpy(o + n, ins ? ins : p, l);
        n += l;
        p += used;
    }
    o[n] = 0;
    free(src_owned);
    if (!(f & 0x400)) strcpy(o + n, (f & 0xff) == 0xff ? " " : "\r\n");
    u32 k = str_units(W, o), r;
    if (f & 0x100) { u64 b = (u64)need(calloc(k, W ? 2 : 1)); r = str_out(W, b, k, o); *P(u64, 4) = b; }
    else if (k > U(5)) { free(o); return fail(c, E_BUF); }
    else r = str_out(W, A(4), U(5), o);
    free(o);
    return r;
}
CONST(IsDebuggerPresent, 0) CONST(DebugBreak, 0) CONST(EncodePointer_, 0)
API(EncodePointer) { return A(0); }
ALIAS(DecodePointer, EncodePointer)
API(InitializeSListHead) { memset(P(void, 0), 0, ps_bias ? 8 : 16); return 0; }

/* ---- time and system ---- */
API(QueryUnbiasedInterruptTime) {
    if (!A(0)) return fail(c, E_PARAM);
    struct timespec t;
#ifdef __APPLE__
    clock_gettime(CLOCK_UPTIME_RAW, &t);
#else
    clock_gettime(CLOCK_MONOTONIC, &t);
#endif
    *P(u64, 0) = (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100;
    return 1;
}
ALIAS(QueryUnbiasedInterruptTimePrecise, QueryUnbiasedInterruptTime)
API(QueryInterruptTime) { *P(u64, 0) = now_ns() / 100; return 0; }
ALIAS(QueryInterruptTimePrecise, QueryInterruptTime)
API(GetTickCount64) { (void)c; return now_ns() / 1000000; }
API(GetTickCount) { (void)c; return (u32)(now_ns() / 1000000); }
ALIAS(timeGetTime, GetTickCount) CONST(timeBeginPeriod, 0) CONST(timeEndPeriod, 0)
API(QueryPerformanceCounter) { *P(u64, 0) = now_ns() / 100; return 1; }
API(QueryPerformanceFrequency) { *P(u64, 0) = 10000000; return 1; }
ALIAS(RtlQueryPerformanceCounter, QueryPerformanceCounter)
API(GetSystemTimeAsFileTime) { *P(u64, 0) = now_ft(); return 0; }
ALIAS(GetSystemTimePreciseAsFileTime, GetSystemTimeAsFileTime)
API(GetSystemTimeAdjustment) { PUT(u32, 0, 156250); PUT(u32, 1, 156250); PUT(u32, 2, 1); return 1; }
CONST(SetSystemTime, 0)
static void put_systime(u16 *o, const struct tm *t, u32 ms) { u16 v[8] = {(u16)(t->tm_year + 1900), (u16)(t->tm_mon + 1), (u16)t->tm_wday, (u16)t->tm_mday, (u16)t->tm_hour, (u16)t->tm_min, (u16)t->tm_sec, (u16)ms}; memcpy(o, v, 16); }
API(FileTimeToSystemTime) { struct timespec t = ts_of(*P(u64, 0)); struct tm g; time_t s = t.tv_sec; gmtime_r(&s, &g); put_systime(P(u16, 1), &g, (u32)(t.tv_nsec / 1000000)); return 1; }
API(SystemTimeToFileTime) { u16 *s = P(u16, 0); struct tm t = {.tm_year = s[0] - 1900, .tm_mon = s[1] - 1, .tm_mday = s[3], .tm_hour = s[4], .tm_min = s[5], .tm_sec = s[6]}; if (!s[1] || s[1] > 12) return fail(c, E_PARAM); *P(u64, 1) = ft_of((struct timespec){timegm(&t), s[7] * 1000000l}); return 1; }
static i64 zone_off(time_t s) { struct tm l; localtime_r(&s, &l); return l.tm_gmtoff; }
API(FileTimeToLocalFileTime) { u64 f = *P(u64, 0); *P(u64, 1) = f + (u64)(zone_off(ts_of(f).tv_sec) * 10000000); return 1; }
API(LocalFileTimeToFileTime) { u64 f = *P(u64, 0); *P(u64, 1) = f - (u64)(zone_off(ts_of(f).tv_sec) * 10000000); return 1; }
API(SystemTimeToTzSpecificLocalTime) { u64 f; u16 *in = P(u16, 1); struct tm t = {.tm_year = in[0] - 1900, .tm_mon = in[1] - 1, .tm_mday = in[3], .tm_hour = in[4], .tm_min = in[5], .tm_sec = in[6]}; time_t s = timegm(&t); (void)f; localtime_r(&s, &t); put_systime(P(u16, 2), &t, in[7]); return 1; }
API(GetLocalTime) { struct timespec t; struct tm g; clock_gettime(CLOCK_REALTIME, &t); localtime_r(&t.tv_sec, &g); put_systime(P(u16, 0), &g, (u32)(t.tv_nsec / 1000000)); return 0; }
API(GetSystemTime) { struct timespec t; struct tm g; clock_gettime(CLOCK_REALTIME, &t); gmtime_r(&t.tv_sec, &g); put_systime(P(u16, 0), &g, (u32)(t.tv_nsec / 1000000)); return 0; }
API(GetTimeZoneInformation) { memset(P(void, 0), 0, 172); struct timespec t; clock_gettime(CLOCK_REALTIME, &t); struct tm l; localtime_r(&t.tv_sec, &l); *P(i32, 0) = (i32)(-(l.tm_gmtoff - (l.tm_isdst > 0 ? 3600 : 0)) / 60); str_cut(true, A(0) + 4, 32, l.tm_zone); str_cut(true, A(0) + 88, 32, l.tm_zone); *(i32 *)(A(0) + 168) = -60; return l.tm_isdst > 0 ? 2 : 1; }
API(GetDynamicTimeZoneInformation) { memset(P(void, 0), 0, 432); return api_GetTimeZoneInformation(c); }
API(GetSystemInfo) {
    u8 *p = P(u8, 0);
    memset(p, 0, 48);
    u16 arch = ps_exe && ps_exe->machine == 0xAA64 ? 12 : 9;
    u32 pg = 4096, n = (u32)sysconf(_SC_NPROCESSORS_ONLN), ty = 8664, gr = 65536;
    u64 lo = 65536, hi = 0x7FFFFFFEFFFF, mask = cpu_mask();
    memcpy(p, &arch, 2); memcpy(p + 4, &pg, 4); memcpy(p + 8, &lo, 8); memcpy(p + 16, &hi, 8); memcpy(p + 24, &mask, 8); memcpy(p + 32, &n, 4); memcpy(p + 36, &ty, 4); memcpy(p + 40, &gr, 4);
    return 0;
}
ALIAS(GetNativeSystemInfo, GetSystemInfo)
API(GetActiveProcessorCount) { (void)c; return (u64)sysconf(_SC_NPROCESSORS_ONLN); }
CONST(GetActiveProcessorGroupCount, 1) CONST(GetCurrentProcessorNumber, 0) CONST(GetVersion, 0x4A65000A)
static void put_version(u8 *p, bool w) { u32 v[4] = {10, 0, 19045, 2}, sz, base = w ? 276u : 148u, ex = w ? 284u : 156u; memcpy(&sz, p, 4); u32 n = sz == ex ? ex : base; memcpy(p + 4, v, 16); memset(p + 20, 0, n - 20); if (n == ex) p[w ? 282 : 154] = 1; }
API(GetVersionExW) { put_version(P(u8, 0), true); return 1; }
API(GetVersionExA) { put_version(P(u8, 0), false); return 1; }
API(RtlGetVersion) { put_version(P(u8, 0), true); return 0; }
CONST(VerSetConditionMask, 1) CONST(VerifyVersionInfoW, 1) CONST(VerifyVersionInfoA, 1)
API(RtlGetNtVersionNumbers) { PUT(u32, 0, 10); PUT(u32, 1, 0); PUT(u32, 2, 0xF0004A65u); return 0; }
AW(GetComputerName) { u32 *n = P(u32, 1), k = str_units(W, "PICOSOFT"); if (*n < k) { *n = k; return fail(c, 111); } *n = str_out(W, A(0), *n, "PICOSOFT"); return 1; }
AW(GetComputerNameEx) { u32 *n = P(u32, 2), k = str_units(W, "PICOSOFT"); if (*n < k) { *n = k; return fail(c, E_MORE); } *n = str_out(W, A(1), *n, "PICOSOFT"); return 1; }
AW(GetUserName) { u32 *n = P(u32, 1), k = str_units(W, "user"); if (*n < k) { *n = k; return fail(c, E_BUF); } str_out(W, A(0), *n, "user"); *n = k; return 1; }
AW(GetStartupInfo) { u8 *p = P(u8, 0); memset(p, 0, 104); u32 sz = 104, fl = 0x100; memcpy(p, &sz, 4); memcpy(p + 60, &fl, 4); memcpy(p + 80, g_std, 24); return 0; }

/* ---- code pages and comparing ---- */
CONST(GetACP, 65001) CONST(GetOEMCP, 65001) CONST(IsValidCodePage, 1) CONST(IsDBCSLeadByte, 0) CONST(IsDBCSLeadByteEx, 0) CONST(GetUserDefaultLCID, 0x409) CONST(GetSystemDefaultLCID, 0x409) CONST(GetThreadLocale, 0x409) CONST(GetUserDefaultLangID, 0x409)
CONST(GetSystemDefaultLangID, 0x409) CONST(GetUserDefaultUILanguage, 0x409) CONST(GetSystemDefaultUILanguage, 0x409) CONST(IsValidLocale, 1)
AW(GetCPInfo) { u32 cp = U(0); u8 *p = P(u8, 1); memset(p, 0, 20); u32 m = cp == 65001 || cp < 4 ? 4 : 1; memcpy(p, &m, 4); p[4] = '?'; return 1; }
ALIAS(GetCPInfo, GetCPInfoA)
static const u16 cp1252[32] = {0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178};
API(MultiByteToWideChar) {
    u32 cp = U(0), cap = U(5), k;
    i64 n = I(3);
    const u8 *s = P(u8, 2);
    if (!s || !n) return fail(c, E_PARAM);
    if (n < 0) n = (i64)strlen((char *)s) + 1;
    if (cp == 1252 || cp == 28591 || cp == 20127 || cp == 437) {
        if (!cap) return (u64)n;
        if (n > cap) return fail(c, E_BUF);
        for (i64 i = 0; i < n; i++) P(u16, 4)[i] = cp == 1252 && s[i] >= 128 && s[i] < 160 ? cp1252[s[i] - 128] : s[i];
        return (u64)n;
    }
    if (U(1) & 8) for (i64 i = 0; i < n;) { u32 ch; u32 u = utf8_next(s + i, n - i, &ch); if (ch == 0xFFFD && !(u == 3 && s[i] == 0xEF)) return fail(c, 1113); i += u; }
    k = ps_utf8_to_16((char *)s, n, cap ? P(u16, 4) : NULL, cap);
    return cap && k > cap ? fail(c, E_BUF) : k;
}
API(WideCharToMultiByte) {
    u32 cp = U(0), cap = U(5), k;
    i64 n = I(3);
    const u16 *s = P(u16, 2);
    if (!s || !n) return fail(c, E_PARAM);
    if (n < 0) n = (i64)len16(s) + 1;
    if (cp == 1252 || cp == 28591 || cp == 20127 || cp == 437) {
        u32 bad = 0;
        if (cap && n > cap) return fail(c, E_BUF);
        for (i64 i = 0; i < n; i++) {
            u32 ch = s[i];
            if (cp == 1252 && ch >= 128) { u32 j = 0; while (j < 32 && cp1252[j] != ch) j++; if (j < 32) ch = 128 + j; else if (ch < 160) ch = 256; }
            if (ch > 255 || (cp == 20127 && ch > 127)) { ch = A(6) ? *P(u8, 6) : '?'; bad = 1; }
            if (cap) P(u8, 4)[i] = (u8)ch;
        }
        PUT(u32, 7, bad);
        return (u64)n;
    }
    if (U(1) & 0x80) for (i64 i = 0; i < n; i++) if (s[i] >= 0xD800 && s[i] < 0xE000) { if (s[i] < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) i++; else return fail(c, 1113); }
    k = ps_utf16_to_8(s, n, cap ? P(char, 4) : NULL, cap);
    return cap && k > cap ? fail(c, E_BUF) : k;
}
static int cmp16(const u16 *a, i64 n, const u16 *b, i64 m, bool ic) {
    if (n < 0) n = (i64)len16(a);
    if (m < 0) m = (i64)len16(b);
    for (i64 i = 0; i < n && i < m; i++) { u32 x = ic ? up(a[i]) : a[i], y = ic ? up(b[i]) : b[i]; if (x != y) return x < y ? -1 : 1; }
    return n < m ? -1 : n > m;
}
API(CompareStringOrdinal) { return (u64)(2 + cmp16(P(u16, 0), I(1), P(u16, 2), I(3), I(4))); }
static int cmp_words(const u16 *a, i64 n, const u16 *b, i64 m, bool ic) { int r = cmp16(a, n, b, m, true); return r || ic ? r : -cmp16(a, n, b, m, false); } /* letters first, then lower before upper case */
API(CompareStringW) { return (u64)(2 + cmp_words(P(u16, 2), I(3), P(u16, 4), I(5), U(1) & 0x10000001)); }
API(CompareStringEx) { return (u64)(2 + cmp_words(P(u16, 2), I(3), P(u16, 4), I(5), U(1) & 0x10000001)); }
static u64 lcmap(Cpu *c, u32 f, const u16 *s, i64 n, u16 *d, u32 cap) { if (n < 0) n = (i64)len16(s) + 1; if (f & 0x400) { if (cap) memset(d, 0, cap); return (u64)n * 2; } if (!cap) return (u64)n; if (n > cap) return fail(c, E_BUF); for (i64 i = 0; i < n; i++) d[i] = (u16)(f & 0x200 ? up(s[i]) : f & 0x100 ? low(s[i]) : s[i]); return (u64)n; }
API(LCMapStringW) { return lcmap(c, U(1), P(u16, 2), I(3), P(u16, 4), U(5)); }
ALIAS(LCMapStringEx, LCMapStringW)
API(GetStringTypeW) { u16 *s = P(u16, 1), *o = P(u16, 3); i64 n = I(2) < 0 ? (i64)len16(s) + 1 : I(2); pthread_once(&g_loc_once, loc_init); for (i64 i = 0; i < n; i++) { wint_t h = s[i]; o[i] = (u16)((iswupper_l(h, g_loc) ? 1 : 0) | (iswlower_l(h, g_loc) ? 2 : 0) | (h >= '0' && h <= '9' ? 4 : 0) | (iswspace_l(h, g_loc) ? 8 : 0) | (iswpunct_l(h, g_loc) ? 16 : 0) | (h < 32 || h == 127 ? 32 : 0) | (iswalpha_l(h, g_loc) ? 0x100 : 0)); } return 1; }
AW(GetLocaleInfo) { const char *v = ""; switch (U(1) & 0xffff) { case 0x0E: v = "."; break; case 0x0F: v = ","; break; case 0x59: v = "en"; break; case 0x5A: v = "US"; break; case 0x5C: v = "en-US"; break; case 0x1004: v = "65001"; break; case 0x02: v = "English (United States)"; break; } if (!U(3)) return str_units(W, v); u32 k = str_units(W, v); str_cut(W, A(2), U(3), v); return k; }
API(GetLocaleInfoEx) { return aw_GetLocaleInfo(c, true); }
API(GetUserDefaultLocaleName) { str_out(true, A(0), U(1), "en-US"); return 6; }
API(LCMapStringA) { char *s = str_n(c, false, A(2), I(3)); u32 n = str_units(true, s), k; u16 *w = wide_dup(s); lcmap(c, U(1) & 0x300, w, n, w, n); k = ps_utf16_to_8(w, -1, NULL, 0); if (I(3) >= 0) k--; if (U(5)) { if (k > U(5)) { free(w); return fail(c, E_BUF); } char *t = need(malloc(k + 1)); ps_utf16_to_8(w, -1, t, k + 1); memcpy(P(char, 4), t, k); free(t); } free(w); return k; }
API(GetStringTypeA) { u8 *s = P(u8, 2); u16 *o = P(u16, 4); i64 n = I(3) < 0 ? (i64)strlen((char *)s) + 1 : I(3); for (i64 i = 0; i < n; i++) { int h = s[i]; o[i] = (u16)(h > 127 ? 0 : (isupper(h) ? 1 : 0) | (islower(h) ? 2 : 0) | (isdigit(h) ? 4 : 0) | (isspace(h) ? 8 : 0) | (ispunct(h) ? 16 : 0) | (iscntrl(h) ? 32 : 0) | (isblank(h) ? 64 : 0) | (isxdigit(h) ? 128 : 0) | (isalpha(h) ? 0x100 : 0)); } return 1; }
API(CompareStringA) { u16 *a = wide_dup(str_n(c, false, A(2), I(3))), *b = wide_dup(str_n(c, false, A(4), I(5))); int r = cmp_words(a, -1, b, -1, U(1) & 0x10000001); free(a); free(b); return (u64)(2 + r); }
API(EnumSystemLocalesW) { u16 *w = (u16 *)(void *)tmp(c, 32); ps_utf8_to_16("00000409", -1, w, 16); PS_CALL(c, A(0), (u64)w); return 1; }
API(lstrlenW) { return A(0) ? len16(P(u16, 0)) : 0; }
API(lstrlenA) { return A(0) ? strlen(P(char, 0)) : 0; }
API(lstrcmpW) { return (u64)(i64)cmp16(P(u16, 0), -1, P(u16, 1), -1, false); }
API(lstrcmpiW) { return (u64)(i64)cmp16(P(u16, 0), -1, P(u16, 1), -1, true); }
API(lstrcmpA) { return (u64)(i64)strcmp(P(char, 0), P(char, 1)); }
API(lstrcmpiA) { return (u64)(i64)strcasecmp(P(char, 0), P(char, 1)); }
AW(lstrcpyn) { i32 n = I(2); if (!A(0) || !A(1) || n < 1) return 0; size_t k = W ? 2 : 1, l = 0; while (l + 1 < (size_t)n && (W ? P(u16, 1)[l] : P(u8, 1)[l])) l++; memmove(P(void, 0), P(void, 1), l * k); memset(P(u8, 0) + l * k, 0, k); return A(0); }
API(lstrcpyW) { memcpy(P(void, 0), P(void, 1), (len16(P(u16, 1)) + 1) * 2); return A(0); }
API(lstrcpyA) { strcpy(P(char, 0), P(char, 1)); return A(0); }
API(lstrcatW) { u16 *d = P(u16, 0) + len16(P(u16, 0)); memcpy(d, P(void, 1), (len16(P(u16, 1)) + 1) * 2); return A(0); }
API(MulDiv) { i64 d = I(2); if (!d) return (u64)-1; i64 p = (i64)I(0) * I(1); return (u32)(i32)((p + ((p < 0) != (d < 0) ? -d / 2 : d / 2)) / d); }

/* ---- resources ---- */
static u64 res_find(Module *m, u64 type, u64 name, bool w, u64 lang) { /* address of the data entry */
    if (!m || !m->rsrc_rva) return 0;
    u8 *b = m->base + m->rsrc_rva;
    u32 at = 0;
    u64 key[3] = {type, name, lang};
    for (int lvl = 0; lvl < 3; lvl++) {
        if ((u64)at + 16 > m->rsrc_size) return 0;
        u32 nn = *(u16 *)(void *)(b + at + 12), ni = *(u16 *)(void *)(b + at + 14), hit = 0;
        for (u32 i = 0; i < nn + ni && !hit; i++) {
            u32 *e = (u32 *)(void *)(b + at + 16 + 8 * i);
            if ((u64)((u8 *)e - b) + 8 > m->rsrc_size) return 0;
            if (lvl == 2) hit = e[1];
            else if (key[lvl] < 65536) { if (!(e[0] >> 31) && e[0] == key[lvl]) hit = e[1]; }
            else if (e[0] >> 31) {
                u16 *s = (u16 *)(void *)(b + (e[0] & 0x7fffffff));
                u16 *k = w ? NULL : wide_dup((char *)key[lvl]);
                if (!cmp16(s + 1, s[0], w ? (u16 *)key[lvl] : k, -1, true)) hit = e[1];
                free(k);
            }
        }
        if (!hit) return 0;
        at = hit & 0x7fffffff;
        if (!(hit >> 31)) return (u64)at + 16 <= m->rsrc_size ? (u64)(b + at) : 0;
    }
    return 0;
}
AW(FindResource) { u64 r = res_find(mod_of(A(0)), A(2), A(1), W, 0); return r ? r : fail(c, 1813); }
AW(FindResourceEx) { u64 r = res_find(mod_of(A(0)), A(1), A(2), W, 0); return r ? r : fail(c, 1813); }
API(LoadResource) { Module *m = mod_of(A(0)); if (!m || !A(1)) return 0; u32 rva = *P(u32, 1); return rva < m->size ? (u64)m->base + rva : 0; }
API(LockResource) { return A(0); }
API(SizeofResource) { return A(1) ? P(u32, 1)[1] : 0; }
CONST(FreeResource, 0)
AW(LoadString) {
    u32 id = U(1);
    Module *m = mod_of(A(0));
    u64 r = res_find(m, 6, (id >> 4) + 1, true, 0);
    if (!r) return fail(c, 1813);
    u16 *s = (u16 *)(void *)(m->base + *(u32 *)r);
    for (u32 i = 0; i < (id & 15); i++) s += 1 + s[0];
    if (W && !U(3)) { *P(u64, 2) = (u64)(s + 1); return s[0]; }
    char *t = str_n(c, true, (u64)(s + 1), s[0]);
    str_cut(W, A(2), U(3), t);
    return str_units(W, t) - 1;
}
static bool pe_rva_to_off(const u8 *sec, u32 nsec, u32 rva, u32 *off) {
    for (u32 i = 0; i < nsec; i++) {
        const u8 *s = sec + 40 * i;
        u32 vsize, va, rsize, roff;
        memcpy(&vsize, s + 8, 4); memcpy(&va, s + 12, 4); memcpy(&rsize, s + 16, 4); memcpy(&roff, s + 20, 4);
        u32 span = vsize > rsize ? vsize : rsize;
        if (rva >= va && rva - va < span && rva - va < rsize) { *off = roff + (rva - va); return true; }
    }
    return false;
}
static u32 pe_version_read(const char *path, void *dst, u32 cap) {
    if (!path) return 0;
    for (Module *m = ps_modules; m; m = m->next) if (m->path && !strcmp(m->path, path)) {
        u64 r = res_find(m, 16, 1, true, 0);
        if (!r) return 0;
        u32 rva = ((u32 *)r)[0], n = ((u32 *)r)[1];
        if (dst && n) memcpy(dst, m->base + rva, n < cap ? n : cap);
        return n;
    }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    if (fstat(fd, &st) || st.st_size < 0x100) { close(fd); return 0; }
    size_t flen = (size_t)st.st_size;
    u8 *f = mmap(NULL, flen, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (f == MAP_FAILED) return 0;
    u32 out = 0;
    if (f[0] == 'M' && f[1] == 'Z') {
        u32 pe = 0; memcpy(&pe, f + 0x3C, 4);
        if ((u64)pe + 24 <= flen && !memcmp(f + pe, "PE\0\0", 4)) {
            u16 nsec = 0, opsz = 0, magic = 0;
            memcpy(&nsec, f + pe + 6, 2); memcpy(&opsz, f + pe + 20, 2);
            if ((u64)pe + 24 + opsz + (u64)nsec * 40 <= flen && opsz >= 120) {
                memcpy(&magic, f + pe + 24, 2);
                u32 dd_off = magic == 0x20B ? 112 : 96;
                if (opsz >= dd_off + 24) {
                    u32 rsrc_rva = 0, rsrc_sz = 0, rsrc_off = 0;
                    memcpy(&rsrc_rva, f + pe + 24 + dd_off + 16, 4);
                    memcpy(&rsrc_sz, f + pe + 24 + dd_off + 20, 4);
                    const u8 *sec = f + pe + 24 + opsz;
                    if (rsrc_rva && rsrc_sz && pe_rva_to_off(sec, nsec, rsrc_rva, &rsrc_off) && (u64)rsrc_off + 16 <= flen) {
                        u64 max_r = flen - rsrc_off;
                        if (rsrc_sz > max_r) rsrc_sz = (u32)max_r;
                        const u8 *b = f + rsrc_off;
                        u32 at = 0, keys[3] = {16, 1, 0};
                        for (int lvl = 0; lvl < 3; lvl++) {
                            if ((u64)at + 16 > rsrc_sz) { at = ~0u; break; }
                            u16 nn = 0, ni = 0; memcpy(&nn, b + at + 12, 2); memcpy(&ni, b + at + 14, 2);
                            u32 hit = 0;
                            for (u32 i = 0; i < (u32)nn + ni && !hit; i++) {
                                if ((u64)at + 16 + 8 * (u64)i + 8 > rsrc_sz) break;
                                u32 id = 0, off2 = 0; memcpy(&id, b + at + 16 + 8 * i, 4); memcpy(&off2, b + at + 20 + 8 * i, 4);
                                if (lvl == 2) hit = off2;
                                else if (!(id >> 31) && id == keys[lvl]) hit = off2;
                            }
                            if (!hit) { at = ~0u; break; }
                            at = hit & 0x7fffffff;
                            if (!(hit >> 31)) {
                                if ((u64)at + 16 <= rsrc_sz) {
                                    u32 drva = 0, dsz = 0, doff = 0;
                                    memcpy(&drva, b + at, 4); memcpy(&dsz, b + at + 4, 4);
                                    if (pe_rva_to_off(sec, nsec, drva, &doff) && (u64)doff + dsz <= flen) {
                                        if (dst && dsz) memcpy(dst, f + doff, dsz < cap ? dsz : cap);
                                        out = dsz;
                                    }
                                }
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    munmap(f, flen);
    return out;
}
AW(GetFileVersionInfoSize) {
    char *p = host_path(c, str_in(c, W, A(0)));
    u32 n = pe_version_read(p, NULL, 0);
    PUT(u32, 1, 0);
    return n ? n : fail(c, 1813);
}
AW(GetFileVersionInfo) {
    char *p = host_path(c, str_in(c, W, A(0)));
    u32 n = pe_version_read(p, P(void, 3), U(2));
    return n ? 1 : fail(c, 1813);
}
AW(VerQueryValue) {
    u8 *b = P(u8, 0), *end = b + *(u16 *)(void *)b;
    char *q0 = str_in(c, W, A(1));
    char *q_own = q0 ? strdup(q0) : NULL;
    char *q = q_own;
    while (q && *q) {
        while (*q == '\\') q++;
        size_t k = strcspn(q, "\\");
        if (!k) break;
        char *want = need(malloc(k + 1));
        memcpy(want, q, k);
        want[k] = 0;
        u16 *h = (u16 *)(void *)b;
        u8 *p = (u8 *)(h + 3) + (len16(h + 3) + 1) * 2, *stop = b + h[0], *found = NULL;
        p = b + (((u64)(p - b) + 3) & ~3ull);
        p += (h[1] * (h[2] ? 2u : 1u) + 3) & ~3u;
        for (; p + 6 < stop && *(u16 *)(void *)p; p = b + (((u64)(p - b) + *(u16 *)(void *)p + 3) & ~3ull)) {
            u32 gn = ps_utf16_to_8((const u16 *)(const void *)(p + 6), -1, NULL, 0);
            char *got = need(malloc(gn + 1));
            ps_utf16_to_8((const u16 *)(const void *)(p + 6), -1, got, gn);
            bool eq = !strcasecmp(got, want);
            free(got);
            if (eq) { found = p; break; }
        }
        free(want);
        if (!found) { free(q_own); return fail(c, 1813); }
        b = found; /* a node starts on a 4-byte boundary, so offsets keep their alignment */
        q += k;
    }
    free(q_own);
    if (b >= end && b != P(u8, 0)) return fail(c, 1813);
    u16 *h = (u16 *)(void *)b;
    u8 *v = (u8 *)(h + 3) + (len16(h + 3) + 1) * 2;
    v = b + (((u64)(v - b) + 3) & ~3ull);
    if (!W && h[2] == 1 && h[1]) {
        u32 an = ps_utf16_to_8((const u16 *)(const void *)v, h[1], NULL, 0);
        char *a = tmp(c, an);
        ps_utf16_to_8((const u16 *)(const void *)v, h[1], a, an);
        *P(u64, 2) = (u64)a;
        PUT(u32, 3, an);
        return 1;
    }
    *P(u64, 2) = (u64)v;
    PUT(u32, 3, h[1]);
    return 1;
}

/* ==== C library ==== */
static int *c_errno(Cpu *c) { return &crt(c)->err; }
static int errno_win(int e) { /* host errno as the Windows C library numbers it */
    if (e <= 34 && e != EAGAIN && e != EDEADLK) return e;
    if (e == EAGAIN) return 11;
    if (e == EDEADLK) return 36;
    if (e == ENAMETOOLONG) return 38;
    if (e == ENOTEMPTY) return 41;
    if (e == EILSEQ) return 42;
    if (e == ENOSYS) return 40;
    if (e == ECONNREFUSED) return 107;
    if (e == ETIMEDOUT) return 138;
    return 22;
}
static void set_errno(Cpu *c, int e) { *c_errno(c) = errno_win(e); if (e) set_err(c, err_of(e)); }
API(_errno) { return (u64)c_errno(c); }
API(__doserrno) { return (u64)(c->teb + 0x68); }
API(_set_errno) { *c_errno(c) = I(0); return 0; }
API(_get_errno) { *P(i32, 0) = *c_errno(c); return 0; }
static const char *err_text(int e) {
    static const char *const t[] = {"No error", "Operation not permitted", "No such file or directory", "No such process", "Interrupted function call", "Input/output error", "No such device or address", "Arg list too long", "Exec format error", "Bad file descriptor", "No child processes",
        "Resource temporarily unavailable", "Not enough space", "Permission denied", "Bad address", "Unknown error", "Resource device", "File exists", "Improper link", "No such device", "Not a directory", "Is a directory", "Invalid argument", "Too many open files in system", "Too many open files",
        "Inappropriate I/O control operation", "Unknown error", "File too large", "No space left on device", "Invalid seek", "Read-only file system", "Too many links", "Broken pipe", "Domain error", "Result too large", "Unknown error", "Resource deadlock avoided", "Unknown error", "Filename too long",
        "No locks available", "Function not implemented", "Directory not empty", "Illegal byte sequence"};
    return e >= 0 && e < 43 ? t[e] : "Unknown error";
}
API(strerror) { char *t = crt(c)->text; snprintf(t, 128, "%s", err_text(I(0))); return (u64)t; }
API(strerror_s) { str_cut(false, A(0), U(1), err_text(I(2))); return 0; }
ALIAS(_strerror, strerror)

/* File numbers: a small table over handles. */
typedef struct Fd { u64 h; bool text, used, append, has_un; u8 un; } Fd;
static u32 g_fmode;
static Fd g_fd[2048];
static int fd_new(u64 h, u32 fl) { bool txt = (fl & 0x8000) ? false : (fl & 0x4000) ? true : !(g_fmode & 0x8000); pthread_mutex_lock(&g_lock); int i = 3; while (i < 2048 && g_fd[i].used) i++; if (i < 2048) g_fd[i] = (Fd){h, txt, true, fl & 8, false, 0}; pthread_mutex_unlock(&g_lock); return i < 2048 ? i : -1; }
static int host_fd(int fd) { if (fd < 0 || fd >= 2048 || !g_fd[fd].used) return -1; Obj *o = h_raw(g_fd[fd].h); return o ? o->fd : -1; }
static i64 raw_write(int fd, const u8 *p, u64 n) { /* text files get CR LF */
    int h = host_fd(fd);
    if (h < 0) { errno = EBADF; return -1; }
    Obj o = {.fd = h};
    if (!g_fd[fd].text || (ps_opt.lf && fd < 3) || !memchr(p, '\n', n)) return console_out(&o, p, n) ? -1 : (i64)n;
    u8 *b = need(malloc(n * 2));
    u64 k = 0;
    for (u64 i = 0; i < n; i++) { if (p[i] == '\n') b[k++] = '\r'; b[k++] = p[i]; }
    int r = console_out(&o, b, k);
    free(b);
    return r ? -1 : (i64)n;
}
static i64 raw_read(int fd, u8 *p, u64 n) {
    int h = host_fd(fd);
    if (h < 0) { errno = EBADF; return -1; }
    if (!n) return 0;
    for (;;) {
        ssize_t pre = 0;
        if (g_fd[fd].has_un) { p[0] = g_fd[fd].un; g_fd[fd].has_un = false; pre = 1; if (n == 1) return 1; }
        ssize_t k = read(h, p + pre, n - (u64)pre);
        if (k < 0 && errno == EINTR) { if (pre) { g_fd[fd].un = p[0]; g_fd[fd].has_un = true; } continue; }
        if (k < 0) return pre ? pre : -1;
        k += pre;
        if (k == 0 || !g_fd[fd].text) return k;
        i64 o = 0;
        for (ssize_t i = 0; i < k; i++) {
            if (p[i] == '\r') {
                if (i + 1 < k) { if (p[i + 1] == '\n') continue; }
                else {
                    bool can_peek = lseek(h, 0, SEEK_CUR) >= 0;
                    if (!can_peek) { struct pollfd pf = {h, POLLIN, 0}; can_peek = poll(&pf, 1, 0) > 0 && (pf.revents & POLLIN); }
                    u8 nx = 0;
                    if (can_peek && read(h, &nx, 1) == 1) {
                        if (nx == '\n') { p[o++] = '\n'; continue; }
                        p[o++] = '\r';
                        if (o < (i64)n) p[o++] = nx; else { g_fd[fd].un = nx; g_fd[fd].has_un = true; }
                        continue;
                    }
                }
            }
            p[o++] = p[i];
        }
        if (o) return o;
    }
}
typedef struct GFile {
    /* Legacy MinGW accesses the 48-byte FILE header and calls
     * EnterCriticalSection(FILE + 48) directly. Keep both away from
     * pthread_mutex_t and the host descriptor, even on glibc. */
    u8 guest_header[48];
    CritSec guest_lock;
    pthread_mutex_t m;
    bool m_init;
    int fd;
    bool rd, wr, eof, err, dirty, used, tmp;
    int mode;                   /* 0 full, 1 line, 2 none */
    u8 *buf; u32 pos, len, cap;
    int un[64], unn;
    i32 pid;
} GFile;
static GFile g_files[512];
static u8 g_iob[20][48];         /* old programs index an array of 48-byte entries */
static GFile *gf(u64 p) { u64 d = p - (u64)g_iob; return d < sizeof g_iob ? &g_files[d / 48] : (GFile *)p; }
static u64 gf_ptr(GFile *f) { u64 i = (u64)(f - g_files); return i < 3 ? (u64)g_iob[i] : (u64)f; }
static int f_flush(GFile *f) {
    int r = 0;
    if (f->dirty && f->pos) r = raw_write(f->fd, f->buf, f->pos) < 0 ? -1 : 0;
    if (f->dirty) { f->pos = f->len = 0; f->dirty = false; }
    if (r) f->err = true;
    return r;
}
static void f_drop_read(GFile *f) { if (!f->dirty && (f->len > f->pos || f->unn)) { if (!g_fd[f->fd].text) lseek(host_fd(f->fd), -(off_t)(f->len - f->pos + (u32)f->unn), SEEK_CUR); } if (!f->dirty) f->pos = f->len = 0; f->unn = 0; }
static bool f_room(GFile *f) { if (!f->buf) { f->cap = 4096; f->buf = malloc(f->cap); } return f->buf != NULL; }
static u64 f_write(GFile *f, const u8 *p, u64 n) {
    if (!f->used || !f->wr) { f->err = true; errno = EBADF; return 0; }
    if (!f->dirty) f_drop_read(f);
    if (f->mode == 2 || !f_room(f)) { if (raw_write(f->fd, p, n) < 0) { f->err = true; return 0; } return n; }
    if (n >= f->cap) { if (f_flush(f) || raw_write(f->fd, p, n) < 0) { f->err = true; return 0; } return n; }
    if (f->pos + n > f->cap && f_flush(f)) return 0;
    memcpy(f->buf + f->pos, p, n);
    f->pos += (u32)n;
    f->dirty = true;
    if (f->mode == 1 && memchr(p, '\n', n) && f_flush(f)) return 0;
    return n;
}
static int f_getc(GFile *f) {
    if (f->unn) return f->un[--f->unn];
    if (!f->used || !f->rd) { f->err = true; return -1; }
    if (f->dirty) f_flush(f);
    if (f->pos >= f->len) {
        if (!f_room(f)) return -1;
        if (f->fd == 0 && g_files[1].dirty) f_flush(&g_files[1]);
        i64 n = raw_read(f->fd, f->buf, f->cap);
        f->pos = f->len = 0;
        if (n <= 0) { if (n < 0) f->err = true; else f->eof = true; return -1; }
        f->len = (u32)n;
    }
    return f->buf[f->pos++];
}
static GFile *f_new(int fd, bool rd, bool wr) {
    pthread_mutex_lock(&g_lock);
    GFile *f = NULL;
    for (int i = 3; i < 512 && !f; i++) if (!g_files[i].used) f = &g_files[i];
    if (f) {
        if (!f->m_init) {
            pthread_mutexattr_t a;
            pthread_mutexattr_init(&a);
            pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
            pthread_mutex_init(&f->m, &a);
            pthread_mutexattr_destroy(&a);
            f->m_init = true;
        }
        f->fd = fd; f->rd = rd; f->wr = wr; f->eof = f->err = f->dirty = f->tmp = false;
        f->mode = 0; f->buf = NULL; f->pos = f->len = f->cap = 0; f->unn = 0; f->pid = 0;
        f->used = true;
    }
    pthread_mutex_unlock(&g_lock);
    if (!f) { errno = EMFILE; return NULL; }
    return f;
}
static void stdio_init(void) {
    for (int i = 0; i < 3; i++) {
        pthread_mutexattr_t a;
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&g_files[i].m, &a);
        pthread_mutexattr_destroy(&a);
        g_files[i].m_init = true;
        g_files[i].used = true; g_files[i].fd = i; g_files[i].rd = i == 0; g_files[i].wr = i > 0;
        g_files[i].mode = i == 2 ? 2 : i == 1 && isatty(1) ? 1 : 0;
        g_std[i] = file_obj(i, NULL);
        g_fd[i] = (Fd){g_std[i], true, true, false, false, 0};
    }
}
static void flush_all(void) { for (int i = 0; i < 512; i++) if (g_files[i].used && g_files[i].dirty) { if (pthread_mutex_trylock(&g_files[i].m)) continue; f_flush(&g_files[i]); pthread_mutex_unlock(&g_files[i].m); } }
#define LOCKF(n) GFile *f = gf(A(n)); pthread_mutex_lock(&f->m)
#define UNLOCKF pthread_mutex_unlock(&f->m)
static i32 crt_open(Cpu *c, const char *w, u32 fl, u32 mode) {
    static const int acc[4] = {O_RDONLY, O_WRONLY, O_RDWR, O_RDONLY};
    int f = acc[fl & 3] | O_CLOEXEC | (fl & 8 ? O_APPEND : 0) | (fl & 0x100 ? O_CREAT : 0) | (fl & 0x200 ? O_TRUNC : 0) | (fl & 0x400 ? O_EXCL : 0);
    char *p = host_path(c, w);
    int fd = p ? open(p, f, mode & 0x80 ? 0666 : 0444) : -1;
    if (fd < 0) { set_errno(c, p ? errno : EINVAL); set_err(c, err_of(errno)); return -1; }
    struct stat st;
    if (!fstat(fd, &st) && S_ISDIR(st.st_mode)) { close(fd); set_errno(c, EACCES); return -1; }
    char abs[PATH_MAX];
    u64 fh = file_obj(fd, realpath(p, abs) ? abs : p);
    if (!(fl & 0x80)) { pthread_mutex_lock(&g_lock); Obj *fo = h_raw(fh); if (fo) fo->inherit = true; pthread_mutex_unlock(&g_lock); }
    return fd_new(fh, fl);
}
API(_open) { return (u32)crt_open(c, str_in(c, false, A(0)), U(1), U(2)); }
API(_wopen) { return (u32)crt_open(c, str_in(c, true, A(0)), U(1), U(2)); }
API(_sopen) { return (u32)crt_open(c, str_in(c, false, A(0)), U(1), U(3)); }
API(_wsopen) { return (u32)crt_open(c, str_in(c, true, A(0)), U(1), U(3)); }
API(_sopen_s) { i32 r = crt_open(c, str_in(c, false, A(1)), U(2), U(4)); *P(i32, 0) = r; return r < 0 ? (u32)*c_errno(c) : 0; }
API(_wsopen_s) { i32 r = crt_open(c, str_in(c, true, A(1)), U(2), U(4)); *P(i32, 0) = r; return r < 0 ? (u32)*c_errno(c) : 0; }
ALIAS(open, _open)
static int crt_close(int fd) { if (fd < 0 || fd >= 2048 || !g_fd[fd].used) { errno = EBADF; return -1; } g_fd[fd].used = false; h_close(g_fd[fd].h); return 0; }
#define RETE(x) do { i64 r_ = (i64)(x); if (r_ < 0) set_errno(c, errno); return (u64)r_; } while (0)
API(_close) { RETE(crt_close(I(0))); }
API(_read) { RETE(raw_read(I(0), P(u8, 1), U(2))); }
API(_write) { RETE(raw_write(I(0), P(u8, 1), U(2))); }
API(_lseeki64) { int fd = I(0); if (fd >= 0 && fd < 2048) g_fd[fd].has_un = false; RETE(lseek(host_fd(fd), (off_t)A(1), I(2))); }
API(_lseek) { int fd = I(0); if (fd >= 0 && fd < 2048) g_fd[fd].has_un = false; RETE((i32)lseek(host_fd(fd), I(1), I(2))); }
API(_telli64) { RETE(lseek(host_fd(I(0)), 0, SEEK_CUR)); }
ALIAS(close, _close) ALIAS(read, _read) ALIAS(write, _write) ALIAS(lseek, _lseek)
API(_get_osfhandle) { int i = I(0); if (i < 0 || i >= 2048 || !g_fd[i].used) { set_errno(c, EBADF); return ~0ull; } return g_fd[i].h; }
API(_open_osfhandle) { int i = fd_new(A(0), U(1) & 0x4000 ? 0 : U(1)); return (u32)i; }
API(_isatty) { int h = host_fd(I(0)); return h >= 0 && isatty(h) ? 64 : 0; }
ALIAS(isatty, _isatty)
API(_setmode) { int i = I(0); if (i < 0 || i >= 2048 || !g_fd[i].used) { set_errno(c, EBADF); return (u64)-1; } bool t = g_fd[i].text; g_fd[i].text = !(U(1) & 0x8000); return t ? 0x4000 : 0x8000; }
ALIAS(setmode, _setmode)
API(_dup) { int h = host_fd(I(0)); if (h < 0) { set_errno(c, EBADF); return (u64)-1; } u64 nh = file_obj(fcntl(h, F_DUPFD_CLOEXEC, 3), NULL); pthread_mutex_lock(&g_lock); Obj *no = h_raw(nh); if (no) { no->inherit = true; Obj *oo = h_raw(g_fd[I(0)].h); if (oo) no->anon_pipe = oo->anon_pipe; } pthread_mutex_unlock(&g_lock); return (u32)fd_new(nh, g_fd[I(0)].text ? 0x4000 : 0x8000); }
API(_dup2) { int a = I(0), b = I(1), h = host_fd(a); if (h < 0 || b < 0 || b >= 2048) { set_errno(c, EBADF); return (u64)-1; } if (a == b) return 0; int n = fcntl(h, F_DUPFD_CLOEXEC, 3); if (g_fd[b].used) h_close(g_fd[b].h); u64 nh = file_obj(n, NULL); pthread_mutex_lock(&g_lock); Obj *no = h_raw(nh); if (no) { no->inherit = true; Obj *oo = h_raw(g_fd[a].h); if (oo) no->anon_pipe = oo->anon_pipe; } pthread_mutex_unlock(&g_lock); g_fd[b] = (Fd){nh, g_fd[a].text, true, g_fd[a].append, false, 0}; if (b < 3) g_std[b] = g_fd[b].h; return 0; }
API(_commit) { RETE(fsync(host_fd(I(0)))); }
API(_chsize_s) { RETE(ftruncate(host_fd(I(0)), (off_t)A(1))); }
ALIAS(_chsize, _chsize_s)
API(_pipe) { int p[2]; if (pipe(p)) RETE(-1); fcntl(p[0], F_SETFD, FD_CLOEXEC); fcntl(p[1], F_SETFD, FD_CLOEXEC); u64 ha = file_obj(p[0], NULL), hb = file_obj(p[1], NULL); bool inh = !(U(2) & 0x80); pthread_mutex_lock(&g_lock); h_raw(ha)->anon_pipe = h_raw(hb)->anon_pipe = true; h_raw(ha)->inherit = h_raw(hb)->inherit = inh; pthread_mutex_unlock(&g_lock); P(i32, 0)[0] = fd_new(ha, U(2)); P(i32, 0)[1] = fd_new(hb, U(2)); return 0; }
static u32 mode_flags(const char *m, bool *rd, bool *wr) {
    bool plus = strchr(m, '+'), bin = strchr(m, 'b'), txt = strchr(m, 't');
    while (*m == ' ') m++;
    u32 f = *m == 'r' ? (plus ? 2 : 0) : *m == 'w' ? 0x300 | (plus ? 2 : 1) : *m == 'a' ? 0x108 | (plus ? 2 : 1) : ~0u;
    if (f == ~0u) return f;
    if (strchr(m, 'x')) f |= 0x400;
    *rd = *m == 'r' || plus; *wr = *m != 'r' || plus;
    return f | (bin ? 0x8000 : txt ? 0x4000 : 0);
}
static u64 f_open(Cpu *c, const char *w, const char *m) {
    bool rd, wr;
    u32 fl = m ? mode_flags(m, &rd, &wr) : ~0u;
    if (fl == ~0u || !w) { set_errno(c, EINVAL); return 0; }
    i32 fd = crt_open(c, w, fl, 0x180);
    if (fd < 0) return 0;
    GFile *f = f_new(fd, rd, wr);
    if (!f) { crt_close(fd); set_errno(c, EMFILE); return 0; }
    return gf_ptr(f);
}
API(fopen) { return f_open(c, str_in(c, false, A(0)), str_in(c, false, A(1))); }
API(_wfopen) { return f_open(c, str_in(c, true, A(0)), str_in(c, true, A(1))); }
API(fopen_s) { u64 f = f_open(c, str_in(c, false, A(1)), str_in(c, false, A(2))); *P(u64, 0) = f; return f ? 0 : (u32)*c_errno(c); }
API(_wfopen_s) { u64 f = f_open(c, str_in(c, true, A(1)), str_in(c, true, A(2))); *P(u64, 0) = f; return f ? 0 : (u32)*c_errno(c); }
API(_fsopen) { return f_open(c, str_in(c, false, A(0)), str_in(c, false, A(1))); }
API(_wfsopen) { return f_open(c, str_in(c, true, A(0)), str_in(c, true, A(1))); }
ALIAS(fopen64, fopen)
static u64 f_dopen(Cpu *c, int fd, const char *m) { bool rd = false, wr = false; u32 fl = mode_flags(m, &rd, &wr); if (host_fd(fd) < 0 || fl == ~0u) { set_errno(c, EINVAL); return 0; } if (fl & 0x8000) g_fd[fd].text = false; GFile *f = f_new(fd, rd, wr); return f ? gf_ptr(f) : 0; }
API(_fdopen) { return f_dopen(c, I(0), str_in(c, false, A(1))); }
API(_wfdopen) { return f_dopen(c, I(0), str_in(c, true, A(1))); }
API(tmpfile) { char t[] = "/tmp/picosoft-XXXXXX"; int h = mkstemp(t); if (h < 0) { set_errno(c, errno); return 0; } unlink(t); fcntl(h, F_SETFD, FD_CLOEXEC); GFile *f = f_new(fd_new(file_obj(h, NULL), 0x8000), true, true); return f ? gf_ptr(f) : 0; }
static int f_close(GFile *f) { pthread_mutex_lock(&f->m); int r = f->used ? f_flush(f) : -1; if (f->used) { crt_close(f->fd); free(f->buf); f->buf = NULL; f->used = false; } pthread_mutex_unlock(&f->m); return r; }
API(fclose) { return (u64)(i64)f_close(gf(A(0))); }
static u64 f_reopen(Cpu *c, const char *w, const char *m, GFile *f) { f_close(f); bool rd = false, wr = false; u32 fl = mode_flags(m, &rd, &wr); i32 fd = w && fl != ~0u ? crt_open(c, w, fl, 0x180) : -1; if (fd < 0) return 0; if (f < g_files + 3) { int k = (int)(f - g_files); g_fd[k] = g_fd[fd]; g_fd[fd].used = false; g_std[k] = g_fd[k].h; fd = k; } f->fd = fd; f->rd = rd; f->wr = wr; f->used = true; f->eof = f->err = f->dirty = false; f->pos = f->len = 0; f->unn = 0; return gf_ptr(f); }
API(freopen) { return f_reopen(c, str_in(c, false, A(0)), str_in(c, false, A(1)), gf(A(2))); }
API(_wfreopen) { return f_reopen(c, str_in(c, true, A(0)), str_in(c, true, A(1)), gf(A(2))); }
API(fflush) { if (!A(0)) { flush_all(); return 0; } LOCKF(0); int r = f_flush(f); UNLOCKF; return (u64)(i64)r; }
ALIAS(_flushall, fflush) ALIAS(_fflush_nolock, fflush)
API(fwrite) { u64 n = A(1) * A(2); if (!n) return 0; LOCKF(3); u64 k = f_write(f, P(u8, 0), n); UNLOCKF; if (k < n) set_errno(c, errno); return k == n ? A(2) : k / A(1); }
API(fread) {
    u64 n = A(1) * A(2), k = 0;
    u8 *p = P(u8, 0);
    if (!n) return 0;
    LOCKF(3);
    while (k < n) {
        if (!f->unn && !f->dirty && f->len > f->pos) { u64 t = f->len - f->pos; if (t > n - k) t = n - k; memcpy(p + k, f->buf + f->pos, t); f->pos += (u32)t; k += t; continue; }
        if (!f->unn && !f->dirty && f->rd && f->used && n - k >= 4096) { i64 r = raw_read(f->fd, p + k, n - k); if (r <= 0) { if (r < 0) f->err = true; else f->eof = true; break; } f->pos = f->len = 0; k += (u64)r; continue; }
        int ch = f_getc(f);
        if (ch < 0) break;
        p[k++] = (u8)ch;
    }
    UNLOCKF;
    return k / A(1);
}
API(fgetc) { LOCKF(0); int r = f_getc(f); UNLOCKF; return (u32)r; }
ALIAS(getc, fgetc) ALIAS(_getc_nolock, fgetc) ALIAS(_fgetc_nolock, fgetc)
API(getchar) { (void)c; GFile *f = &g_files[0]; pthread_mutex_lock(&f->m); int r = f_getc(f); UNLOCKF; return (u32)r; }
API(ungetc) { LOCKF(1); if (I(0) >= 0 && f->unn < 4) { f->un[f->unn++] = I(0) & 255; f->eof = false; } UNLOCKF; return U(0); }
API(fgets) { char *s = P(char, 0); int n = I(1), k = 0, ch = 0; LOCKF(2); while (k + 1 < n && (ch = f_getc(f)) >= 0) { s[k++] = (char)ch; if (ch == '\n') break; } UNLOCKF; if (!k || n <= 0) return 0; s[k] = 0; return A(0); }
API(gets) { char *s = P(char, 0); int k = 0, ch; GFile *f = &g_files[0]; while ((ch = f_getc(f)) >= 0 && ch != '\n') s[k++] = (char)ch; s[k] = 0; return ch < 0 && !k ? 0 : A(0); }
API(perror) { char t[1024]; const char *m = P(char, 0), *e = err_text(*c_errno(c)); GFile *f = &g_files[2]; pthread_mutex_lock(&f->m); if (m && *m) { f_write(f, (const u8 *)m, strlen(m)); f_write(f, (const u8 *)": ", 2); } int n = snprintf(t, sizeof t, "%s\n", e); f_write(f, (const u8 *)t, (size_t)n); UNLOCKF; return 0; }
API(fputs) { const char *s = P(char, 0); size_t n = strlen(s); LOCKF(1); u64 k = f_write(f, (const u8 *)s, n); UNLOCKF; return k == n ? 0 : (u64)-1; }
API(fputc) { u8 b = (u8)A(0); LOCKF(1); u64 k = f_write(f, &b, 1); UNLOCKF; return k ? b : (u32)-1; }
ALIAS(putc, fputc) ALIAS(_fputc_nolock, fputc) ALIAS(_putc_nolock, fputc)
API(putchar) { u8 b = (u8)A(0); GFile *f = &g_files[1]; pthread_mutex_lock(&f->m); f_write(f, &b, 1); UNLOCKF; return b; }
API(puts) { const char *s = P(char, 0); GFile *f = &g_files[1]; pthread_mutex_lock(&f->m); f_write(f, (const u8 *)s, strlen(s)); f_write(f, (const u8 *)"\n", 1); UNLOCKF; return 0; }
static void f_putw(Cpu *c, GFile *f, const u16 *s, i64 n) { char *t = str_n(c, true, (u64)s, n); f_write(f, (u8 *)t, strlen(t)); }
API(fputwc) { u16 w = (u16)A(0); LOCKF(1); f_putw(c, f, &w, 1); UNLOCKF; return w; }
ALIAS(putwc, fputwc)
API(putwchar) { u16 w = (u16)A(0); f_putw(c, &g_files[1], &w, 1); return w; }
API(fputws) { LOCKF(1); f_putw(c, f, P(u16, 0), (i64)len16(P(u16, 0))); UNLOCKF; return 0; }
API(_putws) { GFile *f = &g_files[1]; pthread_mutex_lock(&f->m); f_putw(c, f, P(u16, 0), (i64)len16(P(u16, 0))); f_write(f, (const u8 *)"\n", 1); UNLOCKF; return 0; }
static u32 f_getwc(GFile *f) { u8 b[4]; int ch = f_getc(f); u32 r, n = 1; if (ch < 0) return 0xffff; b[0] = (u8)ch; u32 want = ch < 0x80 ? 1 : (ch & 0xE0) == 0xC0 ? 2 : (ch & 0xF0) == 0xE0 ? 3 : (ch & 0xF8) == 0xF0 ? 4 : 1; while (n < want && (ch = f_getc(f)) >= 0) b[n++] = (u8)ch; utf8_next(b, n, &r); return r > 0xffff ? 0xfffd : r; }
API(fgetwc) { LOCKF(0); u32 r = f_getwc(f); UNLOCKF; return r; }
ALIAS(getwc, fgetwc)
API(ungetwc) { LOCKF(1); u16 w = (u16)A(0); char t[4]; u32 n = ps_utf16_to_8(&w, 1, t, 4); while (n && f->unn < 4) f->un[f->unn++] = (u8)t[--n]; UNLOCKF; return w; }
API(fgetws) { u16 *s = P(u16, 0); int n = I(1), k = 0; LOCKF(2); while (k + 1 < n) { u32 ch = f_getwc(f); if (ch == 0xffff) break; s[k++] = (u16)ch; if (ch == '\n') break; } UNLOCKF; if (!k) return 0; s[k] = 0; return A(0); }
static i64 f_tell(GFile *f) { i64 p = lseek(host_fd(f->fd), 0, SEEK_CUR); if (p < 0) return -1; return f->dirty ? p + f->pos : p - (f->len - f->pos) - f->unn; }
static i32 f_seek(Cpu *c, GFile *f, i64 off, int wh) { if (f->dirty) f_flush(f); else if (wh == 1) off -= (i64)(f->len - f->pos) + f->unn; f->pos = f->len = 0; f->unn = 0; f->eof = false; if (lseek(host_fd(f->fd), off, wh) < 0) { set_errno(c, errno); return -1; } return 0; }
API(fseek) { LOCKF(0); i32 r = f_seek(c, f, I(1), I(2)); UNLOCKF; return (u32)r; }
API(_fseeki64) { LOCKF(0); i32 r = f_seek(c, f, (i64)A(1), I(2)); UNLOCKF; return (u32)r; }
API(ftell) { LOCKF(0); i64 r = f_tell(f); UNLOCKF; return (u32)r; }
API(_ftelli64) { LOCKF(0); i64 r = f_tell(f); UNLOCKF; return (u64)r; }
API(fgetpos) { LOCKF(0); *P(i64, 1) = f_tell(f); UNLOCKF; return 0; }
API(fsetpos) { LOCKF(0); f_seek(c, f, *P(i64, 1), 0); UNLOCKF; return 0; }
API(rewind) { LOCKF(0); f_seek(c, f, 0, 0); f->err = false; UNLOCKF; return 0; }
API(feof) { return gf(A(0))->eof; }
API(ferror) { return gf(A(0))->err; }
API(clearerr) { GFile *f = gf(A(0)); f->eof = f->err = false; return 0; }
API(_fileno) { GFile *f = gf(A(0)); return (u32)f->fd; }
ALIAS(fileno, _fileno)
API(setvbuf) { LOCKF(0); f_flush(f); f->mode = I(2) == 0 ? 0 : I(2) == 0x40 ? 0 : 2; UNLOCKF; return 0; }
API(setbuf) { LOCKF(0); f_flush(f); f->mode = A(1) ? 0 : 2; UNLOCKF; return 0; }
API(_lock_file) { (pthread_mutex_lock)(&gf(A(0))->m); return 0; }
API(_unlock_file) { (pthread_mutex_unlock)(&gf(A(0))->m); return 0; }
API(__acrt_iob_func) { return (u64)g_iob[U(0) < 3 ? U(0) : 0]; }
API(__iob_func) { (void)c; return (u64)g_iob; }
API(remove) { char *p = host_path(c, str_in(c, false, A(0))); RETE(unlink(p)); }
API(_wremove) { char *p = host_path(c, str_in(c, true, A(0))); RETE(unlink(p)); }
ALIAS(_unlink, remove) ALIAS(unlink, remove) ALIAS(_wunlink, _wremove)
static i64 c_rename(Cpu *c, bool w) { char *a = host_path(c, str_in(c, w, A(0))), *b = host_path(c, str_in(c, w, A(1))); struct stat s, t; if (!lstat(b, &s) && !(!lstat(a, &t) && s.st_ino == t.st_ino)) { errno = EEXIST; return -1; } return rename(a, b); }
API(rename) { RETE(c_rename(c, false)); }
API(_wrename) { RETE(c_rename(c, true)); }
API(_mkdir) { RETE(mkdir(host_path(c, str_in(c, false, A(0))), 0777)); }
API(_wmkdir) { RETE(mkdir(host_path(c, str_in(c, true, A(0))), 0777)); }
API(_rmdir) { RETE(rmdir(host_path(c, str_in(c, false, A(0))))); }
API(_wrmdir) { RETE(rmdir(host_path(c, str_in(c, true, A(0))))); }
API(_chdir) { RETE(chdir(host_path(c, str_in(c, false, A(0))))); }
API(_wchdir) { RETE(chdir(host_path(c, str_in(c, true, A(0))))); }
ALIAS(mkdir, _mkdir) ALIAS(rmdir, _rmdir) ALIAS(chdir, _chdir)
static u64 c_getcwd(Cpu *c, bool w) { char t[PATH_MAX]; if (!getcwd(t, sizeof t)) { set_errno(c, errno); return 0; } char *p = win_path(c, t); u32 n = str_units(w, p); u64 d = A(0); if (!d) d = (u64)need(calloc(n > U(1) ? n : U(1), w ? 2 : 1)); else if (n > U(1)) { set_errno(c, ERANGE); return 0; } str_out(w, d, n, p); return d; }
API(_getcwd) { return c_getcwd(c, false); }
API(_wgetcwd) { return c_getcwd(c, true); }
ALIAS(getcwd, _getcwd)
static u64 c_fullpath(Cpu *c, bool w) { char *p = full_path(c, str_in(c, w, A(1))); if (!p) return 0; u32 n = str_units(w, p); u64 d = A(0); if (!d) d = (u64)need(calloc(n, w ? 2 : 1)); else if (n > A(2)) return 0; str_out(w, d, n, p); return d; }
API(_fullpath) { return c_fullpath(c, false); }
API(_wfullpath) { return c_fullpath(c, true); }
API(_access) { RETE(access(host_path(c, str_in(c, false, A(0))), I(1) & 6)); }
API(_waccess) { RETE(access(host_path(c, str_in(c, true, A(0))), I(1) & 6)); }
ALIAS(access, _access)
API(_chmod) { char *p = host_path(c, str_in(c, false, A(0))); RETE(chmod(p, I(1) & 0x80 ? 0666 : 0444)); }
API(_wchmod) { char *p = host_path(c, str_in(c, true, A(0))); RETE(chmod(p, I(1) & 0x80 ? 0666 : 0444)); }
static i64 put_stat(Cpu *c, int r, const struct stat *s, u8 *o, bool big) {
    if (r) { set_errno(c, errno); return -1; }
    memset(o, 0, big ? 56 : 48);
    u32 dev = 2;
    u16 mode = (u16)((S_ISDIR(s->st_mode) ? 0x4000 : S_ISCHR(s->st_mode) ? 0x2000 : S_ISFIFO(s->st_mode) ? 0x1000 : 0x8000) | 0x124 | (s->st_mode & 0200 ? 0x92 : 0) | (S_ISDIR(s->st_mode) || (s->st_mode & 0111) ? 0x49 : 0)), nl = 1;
    i64 t[4] = {S_ISDIR(s->st_mode) ? 0 : s->st_size, ATIM(s).tv_sec, MTIM(s).tv_sec, BTIM(s).tv_sec};
    memcpy(o, &dev, 4); memcpy(o + 6, &mode, 2); memcpy(o + 8, &nl, 2); memcpy(o + 16, &dev, 4);
    if (big) memcpy(o + 24, t, 32); else { i32 z = (i32)t[0]; memcpy(o + 20, &z, 4); memcpy(o + 24, t + 1, 24); }
    return 0;
}
#define STATS(N, W, BIG) API(N) { struct stat s; int r = stat(host_path(c, str_in(c, W, A(0))), &s); return (u64)put_stat(c, r, &s, P(u8, 1), BIG); }
STATS(_stat64, false, true) STATS(_wstat64, true, true) STATS(_stat64i32, false, false) STATS(_wstat64i32, true, false)
API(_fstat64) { struct stat s; int r = fstat(host_fd(I(0)), &s); return (u64)put_stat(c, r, &s, P(u8, 1), true); }
API(_fstat64i32) { struct stat s; int r = fstat(host_fd(I(0)), &s); return (u64)put_stat(c, r, &s, P(u8, 1), false); }

/* ---- formatted output ---- */
typedef struct Out { u8 *p; size_t n, cap; bool w; } Out;
static void out_ch(Out *o, u32 ch) { size_t e = o->w ? 2 : 1; if (o->n + e > o->cap) o->p = need(realloc(o->p, o->cap = o->cap ? o->cap * 2 : 256)); if (o->w) { u16 v = (u16)ch; memcpy(o->p + o->n, &v, 2); } else o->p[o->n] = (u8)ch; o->n += e; }
static void out_text(Out *o, const char *s, size_t n) { for (size_t i = 0; i < n; i++) out_ch(o, (u8)s[i]); }
static void out_pad(Out *o, i64 n, u32 ch) { while (n-- > 0) out_ch(o, ch); }
#define FCH(i) (w ? (u32)((const u16 *)fmt)[i] : (u32)((const u8 *)fmt)[i])
/* args: eight-byte slots. wide_s: %s in a wide format means wide text. */
static u64 fmt_arg(const u64 **ap, bool wide) {
    u64 v=0; size_t width=ps_bias && !wide ? 4 : 8;
    memcpy(&v,*ap,width); *ap=(const void *)((const u8 *)*ap+width); return v;
}
static void format(Cpu *c, Out *o, u64 fmt, bool w, const u64 *ap, bool wide_s) {
    for (size_t i = 0; FCH(i); i++) {
        u32 ch = FCH(i);
        if (ch != '%') { out_ch(o, ch); continue; }
        ch = FCH(++i);
        if (ch == '%') { out_ch(o, '%'); continue; }
        bool left = false, plus = false, sp = false, alt = false, zero = false;
        for (;; ch = FCH(++i)) { if (ch == '-') left = true; else if (ch == '+') plus = true; else if (ch == ' ') sp = true; else if (ch == '#') alt = true; else if (ch == '0') zero = true; else break; }
        i64 width = 0, prec = -1;
        if (ch == '*') { width = (i32)fmt_arg(&ap,false); if (width < 0) { left = true; width = -width; } ch = FCH(++i); } else while (ch >= '0' && ch <= '9') { width = width * 10 + ch - '0'; ch = FCH(++i); }
        if (ch == '.') { prec = 0; ch = FCH(++i); if (ch == '*') { prec = (i32)fmt_arg(&ap,false); ch = FCH(++i); } else while (ch >= '0' && ch <= '9') { prec = prec * 10 + ch - '0'; ch = FCH(++i); } }
        int size = 4, lng = 0, sh = 0;
        for (;; ch = FCH(++i)) {
            if (ch == 'l') { if (++lng > 1) size = 8; } else if (ch == 'h') { size = ++sh > 1 ? 1 : 2; } else if (ch == 'j') size = 8; else if (ch == 'z' || ch == 't') size = ps_bias ? 4 : 8; else if (ch == 'w') lng = 1; else if (ch == 'L') {}
            else if (ch == 'I') { if (FCH(i + 1) == '6' && FCH(i + 2) == '4') { size = 8; i += 2; } else if (FCH(i + 1) == '3' && FCH(i + 2) == '2') { size = 4; i += 2; } else size = ps_bias ? 4 : 8; }
            else break;
        }
        if (!ch) break;
        char b[512], pre[4] = "";
        size_t n = 0;
        if (strchr("diuoxXpbB", (int)ch)) {
            u64 v = fmt_arg(&ap,size == 8);
            bool neg = false;
            if (ch == 'p') { size = ps_bias ? 4 : 8; prec = ps_bias ? 8 : 16; ch = 'X'; }
            if (ch == 'd' || ch == 'i') { i64 s = size == 8 ? (i64)v : size == 4 ? (i32)v : size == 2 ? (i16)v : (i8)v; neg = s < 0; v = neg ? 0 - (u64)s : (u64)s; }
            else v = size == 8 ? v : size == 4 ? (u32)v : size == 2 ? (u16)v : (u8)v;
            u32 base = ch == 'o' ? 8 : ch == 'x' || ch == 'X' ? 16 : ch == 'b' || ch == 'B' ? 2 : 10;
            const char *dg = ch == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            char t[70];
            size_t k = 0;
            u64 q = v;
            while (q) { t[k++] = dg[q % base]; q /= base; }
            if (!k && prec != 0) t[k++] = '0';
            if (alt && ch == 'o' && (!k || t[k - 1] != '0')) t[k++] = '0';
            if (alt && base == 16 && v) { pre[0] = '0'; pre[1] = (char)ch; }
            if (ch == 'd' || ch == 'i') { if (neg) strcpy(pre, "-"); else if (plus) strcpy(pre, "+"); else if (sp) strcpy(pre, " "); }
            i64 zeros = prec > (i64)k ? prec - (i64)k : 0, total = (i64)(k + strlen(pre)) + zeros;
            if (zero && !left && prec < 0 && width > total) { zeros += width - total; total = width; }
            if (!left) out_pad(o, width - total, ' ');
            out_text(o, pre, strlen(pre));
            out_pad(o, zeros, '0');
            while (k) out_ch(o, (u8)t[--k]);
            if (left) out_pad(o, width - total, ' ');
            continue;
        }
        if (strchr("fFeEgGaA", (int)ch)) {
            double v;
            memcpy(&v, ap++, 8);
            char f[24], *big = b;
            if (isnan(v) || isinf(v)) {
                bool up_ = ch < 'a';
                u64 bits;
                memcpy(&bits, &v, 8);
                const char *s = isinf(v) ? "inf" : bits == 0xFFF8000000000000ull ? "nan(ind)" : bits >> 51 & 1 ? "nan" : "nan(snan)";
                n = (size_t)snprintf(b, sizeof b, "%s%s", signbit(v) ? "-" : plus ? "+" : sp ? " " : "", s);
                if (up_) for (size_t k = 0; k < n; k++) b[k] = (char)toupper(b[k]);
            } else {
                snprintf(f, sizeof f, "%%%s%s%s%s.*%c", plus ? "+" : "", sp ? " " : "", alt ? "#" : "", zero && !left ? "0*" : "", (int)ch);
                if (prec < 0 && ch != 'a' && ch != 'A') prec = 6;
                size_t need_n = 400 + (size_t)(prec > 0 ? prec : 0) + (size_t)width;
                big = need(malloc(need_n));
                if (prec < 0) { snprintf(f, sizeof f, "%%%s%s%s%c", plus ? "+" : "", sp ? " " : "", alt ? "#" : "", (int)ch); n = (size_t)snprintf(big, need_n, f, v); }
                else n = zero && !left ? (size_t)snprintf(big, need_n, f, (int)width, (int)prec, v) : (size_t)snprintf(big, need_n, f, (int)prec, v);
            }
            if (!left) out_pad(o, width - (i64)n, ' ');
            out_text(o, big, n);
            if (left) out_pad(o, width - (i64)n, ' ');
            if (big != b) free(big);
            continue;
        }
        if (ch == 'n') { fmt_arg(&ap,false); continue; } /* writing through the format is refused, as Windows does */
        if (ch == 'c' || ch == 'C' || ch == 's' || ch == 'S') {
            bool ws = lng || (!sh && ((ch == 'S' || ch == 'C') ? !(w && wide_s) : w && wide_s));
            if (sh) ws = false;
            u64 a = fmt_arg(&ap,false); if (ps_bias && (ch=='s' || ch=='S')) a=ptr32(a);
            u16 one[2] = {(u16)a, 0};
            char s1[2] = {(char)a, 0};
            bool chr = ch == 'c' || ch == 'C';
            u64 s = chr ? (ws ? (u64)one : (u64)s1) : a ? a : (u64)(ws ? (const void *)L"" : (const void *)"");
            if (!chr && !a) { ws = false; s = (u64) "(null)"; }
            size_t len = 0;
            if (chr) len = 1;
            else while ((prec < 0 || (i64)len < prec) && (ws ? ((u16 *)s)[len] : ((u8 *)s)[len])) len++;
            u64 src = s;
            if (ws != o->w) { /* convert between the two text forms */
                if (ws) { char *t = str_n(c, true, s, (i64)len); src = (u64)t; len = chr && !a ? 1 : strlen(t); if (prec >= 0 && !chr && (i64)len > prec) len = (size_t)prec; }
                else { u32 k = ps_utf8_to_16((char *)s, (i64)len, NULL, 0); u16 *t = (u16 *)(void *)tmp(c, k * 2 + 2); ps_utf8_to_16((char *)s, (i64)len, t, k); src = (u64)t; len = k; }
            }
            if (!left) out_pad(o, width - (i64)len, zero ? '0' : ' ');
            for (size_t k = 0; k < len; k++) out_ch(o, o->w ? ((u16 *)src)[k] : ((u8 *)src)[k]);
            if (left) out_pad(o, width - (i64)len, ' ');
            continue;
        }
        out_ch(o, ch);
    }
}
static u32 f_print(Cpu *c, GFile *f, u64 fmt, bool w, const u64 *ap, bool ws) {
    Out o = {0};
    format(c, &o, fmt, w, ap, ws);
    u32 r = (u32)o.n;
    pthread_mutex_lock(&f->m);
    if (f_write(f, o.p, o.n) < o.n) r = (u32)-1;
    pthread_mutex_unlock(&f->m);
    free(o.p);
    return r;
}
static u32 f_wprint(Cpu *c, GFile *f, u64 fmt, const u64 *ap, bool ws) {
    Out o = {.w = true};
    format(c, &o, fmt, true, ap, ws);
    pthread_mutex_lock(&f->m);
    f_putw(c, f, (u16 *)(void *)o.p, (i64)(o.n / 2));
    pthread_mutex_unlock(&f->m);
    free(o.p);
    return (u32)(o.n / 2);
}
/* style 0: C99 (length even when cut), 1: old _snprintf (-1 when cut), 2: checked (-1 and empty) */
static u32 s_print(Cpu *c, u64 dst, u64 cap, u64 fmt, bool w, const u64 *ap, int style, u64 max, bool ws) {
    Out o = {.w = w};
    format(c, &o, fmt, w, ap, ws);
    size_t e = w ? 2 : 1, n = o.n / e, k = n;
    if (max != ~0ull && k > max) k = max;
    u32 r = (u32)n;
    if (dst && cap) {
        if (style == 2 && k >= cap) { memset((void *)dst, 0, e); free(o.p); *c_errno(c) = 34; return (u32)-1; }
        bool cut = k > cap - (style == 1 ? 0 : 1);
        if (cut) k = cap - (style == 1 ? 0 : 1);
        if (k) memcpy((void *)dst, o.p, k * e);
        if (k < cap) memset((void *)(dst + k * e), 0, e);
        if (style == 1 && cut) r = (u32)-1;
        if (style == 2 && k < n) r = (u32)-1;
    }
    free(o.p);
    return r;
}
#define VA(n) ((const u64 *)(c->r[RSP] + 8 + 8 * (n)))
/* Variable arguments start in registers; put them in their home slots so they can be walked. */
static void home(Cpu *c) { u64 *s = (u64 *)c->r[RSP]; s[1] = c->r[RCX]; s[2] = c->r[RDX]; s[3] = c->r[R8]; s[4] = c->r[R9]; }
API(__stdio_common_vfprintf) { return f_print(c, gf(A(1)), A(2), false, P(u64, 4), false); }
ALIAS(__stdio_common_vfprintf_s, __stdio_common_vfprintf) ALIAS(__stdio_common_vfprintf_p, __stdio_common_vfprintf)
API(__stdio_common_vfwprintf) { return f_wprint(c, gf(A(1)), A(2), P(u64, 4), A(0) & 4); }
ALIAS(__stdio_common_vfwprintf_s, __stdio_common_vfwprintf)
API(__stdio_common_vsprintf) { u64 o = A(0); return s_print(c, A(1), A(2), A(3), false, P(u64, 5), o & 1 ? 1 : o & 2 ? 0 : 2, ~0ull, false); }
API(__stdio_common_vswprintf) { u64 o = A(0); return s_print(c, A(1), A(2), A(3), true, P(u64, 5), o & 1 ? 1 : o & 2 ? 0 : 2, ~0ull, o & 4); }
API(__stdio_common_vsprintf_s) { return s_print(c, A(1), A(2), A(3), false, P(u64, 5), 2, ~0ull, false); }
API(__stdio_common_vswprintf_s) { return s_print(c, A(1), A(2), A(3), true, P(u64, 5), 2, ~0ull, A(0) & 4); }
API(__stdio_common_vsnprintf_s) { return s_print(c, A(1), A(2), A(4), false, P(u64, 6), 2, A(3), false); }
API(__stdio_common_vsnwprintf_s) { return s_print(c, A(1), A(2), A(4), true, P(u64, 6), 2, A(3), A(0) & 4); }
API(printf) { home(c); return f_print(c, &g_files[1], A(0), false, VA(1), true); }
API(fprintf) { home(c); return f_print(c, gf(A(0)), A(1), false, VA(2), true); }
API(sprintf) { home(c); return s_print(c, A(0), 1ull << 40, A(1), false, VA(2), 0, ~0ull, true); }
API(snprintf) { home(c); return s_print(c, A(0), A(1), A(2), false, VA(3), 0, ~0ull, true); }
API(_snprintf) { home(c); return s_print(c, A(0), A(1), A(2), false, VA(3), 1, ~0ull, true); }
API(vprintf) { return f_print(c, &g_files[1], A(0), false, P(u64, 1), true); }
API(vfprintf) { return f_print(c, gf(A(0)), A(1), false, P(u64, 2), true); }
API(vsprintf) { return s_print(c, A(0), 1ull << 40, A(1), false, P(u64, 2), 0, ~0ull, true); }
API(vsnprintf) { return s_print(c, A(0), A(1), A(2), false, P(u64, 3), 0, ~0ull, true); }
API(_vsnprintf) { return s_print(c, A(0), A(1), A(2), false, P(u64, 3), 1, ~0ull, true); }
API(_scprintf) { home(c); return s_print(c, 0, 0, A(0), false, VA(1), 0, ~0ull, true); }
API(_vscprintf) { return s_print(c, 0, 0, A(0), false, P(u64, 1), 0, ~0ull, true); }
API(_vscwprintf) { return s_print(c, 0, 0, A(0), true, P(u64, 1), 0, ~0ull, true); }
API(wprintf) { home(c); return f_wprint(c, &g_files[1], A(0), VA(1), true); }
API(fwprintf) { home(c); return f_wprint(c, gf(A(0)), A(1), VA(2), true); }
API(vwprintf) { return f_wprint(c, &g_files[1], A(0), P(u64, 1), true); }
API(vfwprintf) { return f_wprint(c, gf(A(0)), A(1), P(u64, 2), true); }
API(_snwprintf) { home(c); return s_print(c, A(0), A(1), A(2), true, VA(3), 1, ~0ull, true); }
API(_vsnwprintf) { return s_print(c, A(0), A(1), A(2), true, P(u64, 3), 1, ~0ull, true); }
API(wsprintfW) { home(c); return s_print(c, A(0), 1024, A(1), true, VA(2), 0, ~0ull, true); }
API(wsprintfA) { home(c); return s_print(c, A(0), 1024, A(1), false, VA(2), 0, ~0ull, true); }
API(wvsprintfW) { return s_print(c, A(0), 1024, A(1), true, P(u64, 2), 0, ~0ull, true); }

/* ---- formatted input ---- */
/* Accept only prefixes of floating tokens. An unrelated suffix must not
 * exhaust stream pushback, even if it spans more than one input buffer. */
static bool float_prefix(const char *b, size_t n, int ch) {
    if (ch < 0 || ch > 127) return false;
    if (!n && (ch == '+' || ch == '-')) return true;
    if (n && (*b == '+' || *b == '-')) { b++; n--; }
    int c = tolower(ch);
    int first = n ? tolower((u8)b[0]) : c;
    if (first == 'i') return n < 8 && c == "infinity"[n];
    if (first == 'n') return n < 3 && c == "nan"[n];
    if (c == 'x') return n == 1 && b[0] == '0';
    bool hex = n >= 2 && tolower((u8)b[1]) == 'x';
    if (isdigit(c)) return true;
    char exp = hex ? 'p' : 'e';
    bool dot = false;
    for (size_t i=0; i<n; i++) {
        if (tolower((u8)b[i]) == exp) return i+1 == n && (c=='+' || c=='-');
        if (b[i] == '.') dot = true;
    }
    return (hex && isxdigit(c)) || (c == '.' && !dot) || (c == exp && n > (hex ? 2u : 0u));
}
typedef struct In { GFile *f; const u8 *s; const u16 *w; u64 left; i64 n; } In;
static int in_get(In *i) { int ch; if (i->f) ch = f_getc(i->f); else if (!i->left) return -1; else { ch = i->w ? *i->w : *i->s; if (!ch) return -1; if (i->w) i->w++; else i->s++; i->left--; } if (ch >= 0) i->n++; return ch; }
static void in_back(In *i, int ch) { if (ch < 0) return; i->n--; if (i->f) { if (i->f->unn < 64) { i->f->un[i->f->unn++] = ch; i->f->eof = false; } } else { if (i->w) i->w--; else i->s--; i->left++; } }
static u32 scan(In *in, u64 fmt, bool w, const u64 *ap, bool secure) {
    u32 got = 0;
    int ch = -1;
    for (size_t i = 0; FCH(i); i++) {
        u32 f = FCH(i);
        if (f < 128 && isspace((int)f)) { while ((ch = in_get(in)) >= 0 && ch < 128 && isspace(ch)) {} in_back(in, ch); continue; }
        if (f != '%' || FCH(i + 1) == '%') { if (f == '%') i++; ch = in_get(in); if (ch != (int)f) { in_back(in, ch); return ch < 0 && !got ? (u32)-1 : got; } continue; }
        f = FCH(++i);
        bool skip = false;
        if (f == '*') { skip = true; f = FCH(++i); }
        i64 width = 0;
        while (f >= '0' && f <= '9') { width = width * 10 + f - '0'; f = FCH(++i); }
        int size = 4;
        bool lng = false, sh = false;
        for (;; f = FCH(++i)) { if (f == 'l') { if (lng) size = 8; lng = true; } else if (f == 'h') { size = sh ? 1 : 2; sh = true; } else if (f == 'z' || f == 'j' || f == 't') size = 8; else if (f == 'L') lng = true; else if (f == 'I') { if (FCH(i + 1) == '6') { size = 8; i += 2; } else if (FCH(i + 1) == '3') i += 2; else size = 8; } else break; }
        if (f == 'n') { if (!skip) { u64 d = *ap++; i64 v = (i64)in->n; memcpy((void *)d, &v, (size_t)size); } continue; }
        if (f != 'c' && f != '[') { while ((ch = in_get(in)) >= 0 && ch < 128 && isspace(ch)) {} if (ch < 0) return got ? got : (u32)-1; in_back(in, ch); }
        if (!width) width = f == 'c' ? 1 : INT32_MAX;
        if (f == 's' || f == 'c' || f == '[' || f == 'S') {
            u8 set[32] = {0};
            bool inv = false, ws = lng || (w && !sh) || f == 'S';
            if (f == '[') {
                f = FCH(++i);
                if (f == '^') { inv = true; f = FCH(++i); }
                for (bool first = true; f && (f != ']' || first); f = FCH(++i), first = false) { u32 hi = f; if (FCH(i + 1) == '-' && FCH(i + 2) && FCH(i + 2) != ']') { hi = FCH(i + 2); i += 2; } for (u32 k = f; k <= hi && k < 256; k++) set[k / 8] |= (u8)(1 << (k & 7)); }
                f = '[';
            }
            u64 d = skip ? 0 : *ap++, cap = !skip && secure ? *ap++ & 0xffffffff : ~0ull;
            i64 k = 0;
            while (k < width && (ch = in_get(in)) >= 0) {
                bool ok = f == 'c' || (f == '[' ? (ch < 256 && (set[ch / 8] >> (ch & 7) & 1)) != inv : !(ch < 128 && isspace(ch)));
                if (!ok) { in_back(in, ch); break; }
                if (d && (u64)k + (f != 'c') >= cap) { if (ws) *(u16 *)d = 0; else *(u8 *)d = 0; return got; }
                if (d) { if (ws) ((u16 *)d)[k] = (u16)ch; else ((u8 *)d)[k] = (u8)ch; }
                k++;
            }
            if (!k || (f == 'c' && k < width)) return got || ch >= 0 ? got : (u32)-1;
            if (d) { if (f != 'c') { if (ws) ((u16 *)d)[k] = 0; else ((u8 *)d)[k] = 0; } got++; }
            continue;
        }
        char b[400];
        size_t k = 0;
        bool flt = strchr("fFeEgGaA", (int)f) != NULL, any = false;
        int base = f == 'd' || f == 'u' ? 10 : f == 'o' ? 8 : f == 'x' || f == 'X' || f == 'p' ? 16 : 0;
        while (k < sizeof b - 1 && (i64)k < width && (ch = in_get(in)) >= 0) {
            bool ok;
            char p = k ? b[k - 1] : 0;
            if (flt) ok = float_prefix(b,k,ch);
            else if (!k && (ch == '+' || ch == '-')) ok = true;
            else if ((ch == 'x' || ch == 'X') && p == '0' && (k == 1 || (k == 2 && !isdigit((u8)b[0]))) && (base == 16 || base == 0)) { base = 16; ok = true; }
            else { if (!base) base = ch == '0' ? 8 : 10; ok = ch < 128 && (base == 16 ? isxdigit(ch) : base == 8 ? ch >= '0' && ch < '8' : isdigit(ch)); any |= ok; }
            if (!ok) { in_back(in, ch); break; }
            b[k++] = (char)ch;
        }
        b[k] = 0;
        if (flt) { char *e; double v = strtod(b, &e); size_t used = (size_t)(e - b); for (size_t j = k; j > used; j--) in_back(in, (u8)b[j - 1]); if (e == b) return got; if (!skip) { u64 d = *ap++; if (lng || size == 8) *(double *)d = v; else *(float *)d = (float)v; got++; } continue; }
        if (!any) return got;
        if (!skip) {
            u64 d = *ap++, v = f == 'd' || f == 'i' ? (b[0] == '-' || size == 8 ? (u64)strtoll(b, NULL, base) : strtoull(b, NULL, base)) : strtoull(b, NULL, base);
            if (f == 'p') size = 8;
            memcpy((void *)d, &v, (size_t)size);
            got++;
        }
    }
    return got;
}
API(__stdio_common_vfscanf) { LOCKF(1); In in = {.f = f}; u32 r = scan(&in, A(2), false, P(u64, 4), A(0) & 1); UNLOCKF; return r; }
API(__stdio_common_vfwscanf) { LOCKF(1); In in = {.f = f}; u32 r = scan(&in, A(2), true, P(u64, 4), A(0) & 1); UNLOCKF; return r; }
API(__stdio_common_vsscanf) { In in = {.s = P(u8, 1), .left = A(2)}; return scan(&in, A(3), false, P(u64, 5), A(0) & 1); }
API(__stdio_common_vswscanf) { In in = {.w = P(u16, 1), .left = A(2)}; return scan(&in, A(3), true, P(u64, 5), A(0) & 1); }
API(sscanf) { home(c); In in = {.s = P(u8, 0), .left = ~0ull}; return scan(&in, A(1), false, VA(2), false); }
API(swscanf) { home(c); In in = {.w = P(u16, 0), .left = ~0ull}; return scan(&in, A(1), true, VA(2), false); }
API(scanf) { home(c); In in = {.f = &g_files[0]}; return scan(&in, A(0), false, VA(1), false); }
API(fscanf) { home(c); In in = {.f = gf(A(0))}; return scan(&in, A(1), false, VA(2), false); }

/* ---- memory and text ---- */
API(malloc) { void *p = zalloc(A(0), false); if (!p) *c_errno(c) = 12; return (u64)p; }
API(calloc) { u64 n; if (__builtin_mul_overflow(A(0), A(1), &n)) { *c_errno(c) = 12; return 0; } return (u64)zalloc(n, true); }
API(realloc) { if (A(0) && !A(1)) { free(P(void, 0)); return 0; } if (A(1) > 1ull << 46) return 0; return (u64)realloc(P(void, 0), A(1) ? A(1) : 1); }
API(_recalloc) { u64 n; if (__builtin_mul_overflow(A(1), A(2), &n)) return 0; u64 o = A(0) ? block_size(P(void, 0)) : 0; u8 *p = realloc(P(void, 0), n ? n : 1); if (p && n > o) memset(p + o, 0, n - o); return (u64)p; }
API(free) { free(P(void, 0)); return 0; }
API(_msize) { return block_size(P(void, 0)); }
API(_expand) { return A(1) <= block_size(P(void, 0)) ? A(0) : 0; }
API(_aligned_malloc) { u64 al = A(1) < 16 ? 16 : A(1); if (al & (al - 1)) return 0; u8 *p = zalloc(A(0) + al + 16, false); if (!p) return 0; u64 a = ((u64)p + 16 + al - 1) & ~(al - 1); ((u64 *)a)[-1] = (u64)p; ((u64 *)a)[-2] = A(0); return a; }
API(_aligned_free) { if (A(0)) free((void *)P(u64, 0)[-1]); return 0; }
API(_aligned_realloc) { u64 old = A(0), n = A(1), al = A(2); c->r[RCX] = n; c->r[RDX] = al; u64 p = api__aligned_malloc(c); if (p && old) { u64 k = ((u64 *)old)[-2]; memcpy((void *)p, (void *)old, k < n ? k : n); free((void *)((u64 *)old)[-1]); } return p; }
CONST(_set_new_mode, 0) CONST(_get_heap_handle, 0x10000) CONST(_heapmin, 0) CONST(_callnewh, 0) CONST(_query_new_mode, 0) CONST(_set_new_handler, 0)
#ifdef __APPLE__
/* _heapwalk: as on Windows, the walk covers the heap of the whole process. The first call lists every live block; later calls go on from the entry they are given. */
typedef struct { u64 at, size; } Block;
static struct { pthread_mutex_t m; Block *v; size_t n, cap; bool failed; } g_walk = {.m = PTHREAD_MUTEX_INITIALIZER};
static kern_return_t walk_read(task_t t, vm_address_t a, vm_size_t n, void **o) { (void)t; (void)n; *o = (void *)a; return KERN_SUCCESS; }
static void walk_add(task_t t, void *x, unsigned type, vm_range_t *r, unsigned n) { /* the zone is locked: nothing here may use malloc */
    (void)t; (void)x; (void)type;
    if (g_walk.n + n > g_walk.cap && !g_walk.failed) {
        size_t cap = g_walk.cap ? g_walk.cap * 2 : 1 << 16;
        while (cap < g_walk.n + n) cap *= 2;
        Block *v = mmap(NULL, cap * sizeof *v, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (v == MAP_FAILED) g_walk.failed = true;
        else { if (g_walk.v) { memcpy(v, g_walk.v, g_walk.n * sizeof *v); munmap(g_walk.v, g_walk.cap * sizeof *v); } g_walk.v = v; g_walk.cap = cap; }
    }
    if (g_walk.failed) return;
    for (unsigned i = 0; i < n; i++) g_walk.v[g_walk.n++] = (Block){r[i].address, r[i].size};
}
static int block_order(const void *a, const void *b) { u64 x = ((const Block *)a)->at, y = ((const Block *)b)->at; return (x > y) - (x < y); }
static void walk_drop(void) { if (g_walk.v) munmap(g_walk.v, g_walk.cap * sizeof *g_walk.v); g_walk.v = NULL; g_walk.n = g_walk.cap = 0; g_walk.failed = false; }
static bool walk_list(void) {
    vm_address_t *z;
    unsigned n;
    walk_drop();
    if (malloc_get_all_zones(mach_task_self(), walk_read, &z, &n) != KERN_SUCCESS) return false;
    for (unsigned i = 0; i < n; i++) {
        malloc_zone_t *q = (malloc_zone_t *)z[i];
        if (!q || !q->introspect || !q->introspect->enumerator) continue;
        q->introspect->force_lock(q);
        kern_return_t r = q->introspect->enumerator(mach_task_self(), NULL, MALLOC_PTR_IN_USE_RANGE_TYPE, z[i], walk_read, walk_add);
        q->introspect->force_unlock(q);
        if (r != KERN_SUCCESS) g_walk.failed = true;
    }
    if (g_walk.failed) { walk_drop(); return false; }
    if (g_walk.n) heapsort(g_walk.v, g_walk.n, sizeof *g_walk.v, block_order);
    return true;
}
API(_heapwalk) {
    struct { u64 at, size; i32 used; } *e = P(void, 0);
    i32 r = -5; /* _HEAPEND */
    if (!e) { *c_errno(c) = 22; return (u32)-6; }
    pthread_mutex_lock(&g_walk.m);
    if ((!e->at || !g_walk.v) && !walk_list()) r = -3;
    else {
        size_t lo = 0, hi = g_walk.n;
        if (e->at) {
            while (lo < hi) { size_t m = (lo + hi) / 2; if (g_walk.v[m].at < e->at) lo = m + 1; else hi = m; }
            if (lo == g_walk.n || g_walk.v[lo].at != e->at) r = -4;
            else lo++;
        }
        if (r != -4) {
            while (lo < g_walk.n && !malloc_size((void *)g_walk.v[lo].at)) lo++; /* freed since it was listed */
            if (lo < g_walk.n) { e->at = g_walk.v[lo].at; e->size = g_walk.v[lo].size; e->used = 1; r = -2; }
            else walk_drop();
        }
    }
    pthread_mutex_unlock(&g_walk.m);
    return (u32)r;
}
#endif
static void fence_if(Cpu *c) { if (c->multi) atomic_thread_fence(memory_order_seq_cst); }
API(memcpy) { u64 d = A(0); fence_if(c); memmove((void *)d, P(void, 1), A(2)); fence_if(c); return d; }
ALIAS(memmove, memcpy) ALIAS(RtlMoveMemory, memcpy) ALIAS(RtlCopyMemory, memcpy)
API(memset) { memset(P(void, 0), I(1), A(2)); return A(0); }
API(RtlZeroMemory) { memset(P(void, 0), 0, A(1)); return 0; }
API(memcmp) { return (u64)(i64)memcmp(P(void, 0), P(void, 1), A(2)); }
API(RtlCompareMemory) { u64 i = 0; while (i < A(2) && P(u8, 0)[i] == P(u8, 1)[i]) i++; return i; }
API(memchr) { return (u64)memchr(P(void, 0), I(1), A(2)); }
API(memcpy_s) { if (A(3) > A(1)) { if (A(0)) memset(P(void, 0), 0, A(1)); return 34; } memmove(P(void, 0), P(void, 2), A(3)); return 0; }
ALIAS(memmove_s, memcpy_s)
API(_memicmp) { for (u64 i = 0; i < A(2); i++) { int d = (int)low(P(u8, 0)[i]) - (int)low(P(u8, 1)[i]); if (d) return (u64)(i64)d; } return 0; }
API(wmemcpy) { memmove(P(void, 0), P(void, 1), A(2) * 2); return A(0); }
API(strlen) { return strlen(P(char, 0)); }
API(strnlen) { return strnlen(P(char, 0), A(1)); }
API(strcmp) { return (u64)(i64)strcmp(P(char, 0), P(char, 1)); }
ALIAS(strcoll, strcmp)
API(strncmp) { return (u64)(i64)strncmp(P(char, 0), P(char, 1), A(2)); }
API(_stricmp) { return (u64)(i64)strcasecmp(P(char, 0), P(char, 1)); }
API(_strnicmp) { return (u64)(i64)strncasecmp(P(char, 0), P(char, 1), A(2)); }
ALIAS(stricmp, _stricmp) ALIAS(strcasecmp, _stricmp) ALIAS(_strcmpi, _stricmp) ALIAS(strnicmp, _strnicmp) ALIAS(strncasecmp, _strnicmp)
API(strcpy) { strcpy(P(char, 0), P(char, 1)); return A(0); }
API(strncpy) {
    /* BusyBox can normalize a path in place. Do not pass overlapping
     * buffers to the host's fortified strncpy. */
    char *dst = P(char, 0), *src = P(char, 1);
    size_t n = A(2), k = strnlen(src, n);
    memmove(dst, src, k);
    if (k < n) memset(dst + k, 0, n - k);
    return (u64)dst;
}
API(strcat) { strcat(P(char, 0), P(char, 1)); return A(0); }
API(strncat) { strncat(P(char, 0), P(char, 1), A(2)); return A(0); }
API(strcpy_s) { u64 n = strlen(P(char, 2)) + 1; if (n > A(1)) { *P(char, 0) = 0; return 34; } memcpy(P(void, 0), P(void, 2), n); return 0; }
API(strcat_s) { u64 k = strnlen(P(char, 0), A(1)), n = strlen(P(char, 2)) + 1; if (k + n > A(1)) { *P(char, 0) = 0; return 34; } memcpy(P(char, 0) + k, P(void, 2), n); return 0; }
API(strncpy_s) { u64 n = strnlen(P(char, 2), A(3)); bool cut = A(3) == ~0ull && n >= A(1); if (cut) n = A(1) - 1; if (n >= A(1)) { *P(char, 0) = 0; return 34; } memcpy(P(void, 0), P(void, 2), n); P(char, 0)[n] = 0; return cut ? 80 : 0; }
API(strchr) { return (u64)strchr(P(char, 0), I(1)); }
API(strrchr) { return (u64)strrchr(P(char, 0), I(1)); }
API(strstr) { return (u64)strstr(P(char, 0), P(char, 1)); }
API(strpbrk) { return (u64)strpbrk(P(char, 0), P(char, 1)); }
API(strspn) { return strspn(P(char, 0), P(char, 1)); }
API(strcspn) { return strcspn(P(char, 0), P(char, 1)); }
API(strtok) { return (u64)strtok_r(P(char, 0), P(char, 1), (char **)&crt(c)->tok); }
API(strtok_s) { return (u64)strtok_r(P(char, 0), P(char, 1), P(char *, 2)); }
API(_strdup) { return A(0) ? (u64)strdup(P(char, 0)) : 0; }
ALIAS(strdup, _strdup)
API(_strlwr) { for (char *p = P(char, 0); *p; p++) *p = (char)low((u8)*p); return A(0); }
API(_strupr) { for (char *p = P(char, 0); *p; p++) *p = (char)up((u8)*p); return A(0); }
API(_strrev) { char *s = P(char, 0); for (size_t i = 0, j = strlen(s); i + 1 < j; i++) { char t = s[--j]; s[j] = s[i]; s[i] = t; } return A(0); }
API(strxfrm) { u64 n = strlen(P(char, 1)); if (A(2)) str_cut(false, A(0), U(2), P(char, 1)); return n; }
API(wcslen) { return len16(P(u16, 0)); }
API(wcsnlen) { u64 n = 0; while (n < A(1) && P(u16, 0)[n]) n++; return n; }
static i64 wcmp(const u16 *a, const u16 *b, u64 n, bool ic) { for (u64 i = 0; i < n; i++) { u32 x = ic ? low(a[i]) : a[i], y = ic ? low(b[i]) : b[i]; if (x != y) return x < y ? -1 : 1; if (!x) return 0; } return 0; }
API(wcscmp) { return (u64)wcmp(P(u16, 0), P(u16, 1), ~0ull, false); }
API(wcsncmp) { return (u64)wcmp(P(u16, 0), P(u16, 1), A(2), false); }
API(_wcsicmp) { return (u64)wcmp(P(u16, 0), P(u16, 1), ~0ull, true); }
API(_wcsnicmp) { return (u64)wcmp(P(u16, 0), P(u16, 1), A(2), true); }
ALIAS(wcscoll, wcscmp)
API(wcscpy) { memmove(P(void, 0), P(void, 1), len16(P(u16, 1)) * 2 + 2); return A(0); }
API(wcsncpy) { u16 *d = P(u16, 0), *s = P(u16, 1); u64 i = 0; for (; i < A(2) && s[i]; i++) d[i] = s[i]; for (; i < A(2); i++) d[i] = 0; return A(0); }
API(wcscat) { memmove(P(u16, 0) + len16(P(u16, 0)), P(void, 1), len16(P(u16, 1)) * 2 + 2); return A(0); }
API(wcsncat) { u16 *d = P(u16, 0) + len16(P(u16, 0)), *s = P(u16, 1); u64 i = 0; for (; i < A(2) && s[i]; i++) d[i] = s[i]; d[i] = 0; return A(0); }
API(wcscpy_s) { u64 n = len16(P(u16, 2)) + 1; if (n > A(1)) { *P(u16, 0) = 0; return 34; } memcpy(P(void, 0), P(void, 2), n * 2); return 0; }
API(wcscat_s) { u64 k = len16(P(u16, 0)), n = len16(P(u16, 2)) + 1; if (k + n > A(1)) { *P(u16, 0) = 0; return 34; } memcpy(P(u16, 0) + k, P(void, 2), n * 2); return 0; }
API(wcsncpy_s) { u16 *s = P(u16, 2); u64 n = 0; while (n < A(3) && s[n]) n++; bool cut = A(3) == ~0ull && n >= A(1); if (cut) n = A(1) - 1; if (n >= A(1)) { *P(u16, 0) = 0; return 34; } memcpy(P(void, 0), s, n * 2); P(u16, 0)[n] = 0; return cut ? 80 : 0; }
API(wcschr) { for (u16 *p = P(u16, 0);; p++) { if (*p == (u16)A(1)) return (u64)p; if (!*p) return 0; } }
API(wcsrchr) { u64 r = 0; for (u16 *p = P(u16, 0);; p++) { if (*p == (u16)A(1)) r = (u64)p; if (!*p) return r; } }
API(wcsstr) { u16 *n = P(u16, 1); u64 k = len16(n); for (u16 *p = P(u16, 0);; p++) { u64 i = 0; while (i < k && p[i] == n[i]) i++; if (i == k) return (u64)p; if (!*p) return 0; } }
static bool in_set(u16 ch, const u16 *s) { for (; *s; s++) if (*s == ch) return true; return false; }
API(wcspbrk) { for (u16 *p = P(u16, 0); *p; p++) if (in_set(*p, P(u16, 1))) return (u64)p; return 0; }
API(wcsspn) { u64 n = 0; while (P(u16, 0)[n] && in_set(P(u16, 0)[n], P(u16, 1))) n++; return n; }
API(wcscspn) { u64 n = 0; while (P(u16, 0)[n] && !in_set(P(u16, 0)[n], P(u16, 1))) n++; return n; }
API(wcstok) { u64 *sv = A(2) ? P(u64, 2) : &crt(c)->tok; u16 *p = A(0) ? P(u16, 0) : (u16 *)*sv; if (!p) return 0; while (*p && in_set(*p, P(u16, 1))) p++; if (!*p) { *sv = 0; return 0; } u16 *s = p; while (*p && !in_set(*p, P(u16, 1))) p++; if (*p) { *p = 0; *sv = (u64)(p + 1); } else *sv = 0; return (u64)s; }
ALIAS(wcstok_s, wcstok)
API(_wcsdup) { if (!A(0)) return 0; size_t n = len16(P(u16, 0)) * 2 + 2; void *p = need(malloc(n)); memcpy(p, P(void, 0), n); return (u64)p; }
API(_wcslwr) { for (u16 *p = P(u16, 0); *p; p++) *p = (u16)low(*p); return A(0); }
API(_wcsupr) { for (u16 *p = P(u16, 0); *p; p++) *p = (u16)up(*p); return A(0); }
API(wcsxfrm) { u64 n = len16(P(u16, 1)); if (A(2) > n) memcpy(P(void, 0), P(void, 1), n * 2 + 2); return n; }
#define CT(N, F) API(N) { return U(0) < 128 && F(I(0)) ? 1 : 0; }
CT(isalpha, isalpha) CT(isdigit, isdigit) CT(isalnum, isalnum) CT(isspace, isspace) CT(isupper, isupper) CT(islower, islower) CT(ispunct, ispunct) CT(isxdigit, isxdigit) CT(isprint, isprint) CT(iscntrl, iscntrl) CT(isgraph, isgraph)
API(tolower) { return U(0) < 128 ? low(U(0)) : U(0); }
API(toupper) { return U(0) < 128 ? up(U(0)) : U(0); }
API(towlower) { return low((u16)A(0)); }
API(towupper) { return up((u16)A(0)); }
static u32 ctype16(u32 h) { pthread_once(&g_loc_once, loc_init); return (iswupper_l((wint_t)h, g_loc) ? 1u : 0) | (iswlower_l((wint_t)h, g_loc) ? 2u : 0) | (h >= '0' && h <= '9' ? 4u : 0) | (iswspace_l((wint_t)h, g_loc) ? 8u : 0) | (iswpunct_l((wint_t)h, g_loc) ? 16u : 0) | (h < 32 || h == 127 ? 32u : 0) | (h == ' ' ? 64u : 0) | (h < 128 && isxdigit((int)h) ? 128u : 0) | (iswalpha_l((wint_t)h, g_loc) ? 0x100u : 0); }
API(iswctype) { return ctype16((u16)A(0)) & U(1); }
ALIAS(_isctype, iswctype)
#define WT(N, M) API(N) { return ctype16((u16)A(0)) & (M); }
WT(iswalpha, 0x103) WT(iswdigit, 4) WT(iswalnum, 0x107) WT(iswspace, 8) WT(iswupper, 1) WT(iswlower, 2) WT(iswpunct, 16) WT(iswxdigit, 128) WT(iswcntrl, 32) WT(iswprint, 0x157)
API(wctype) { static const struct { const char *n; u32 m; } t[] = {{"alnum", 0x107}, {"alpha", 0x103}, {"cntrl", 32}, {"digit", 4}, {"graph", 0x117}, {"lower", 2}, {"print", 0x157}, {"punct", 16}, {"space", 8}, {"upper", 1}, {"xdigit", 128}}; for (size_t i = 0; i < 11; i++) if (!strcmp(t[i].n, P(char, 0))) return t[i].m; return 0; }
API(mbrtowc) { u32 ch; u16 *d = P(u16, 0); if (!A(1)) return 0; if (!A(2)) return (u64)-2; u32 n = utf8_next(P(u8, 1), (i64)A(2), &ch); if (ch == 0xFFFD && P(u8, 1)[0] != 0xEF) { *c_errno(c) = 42; return (u64)-1; } if (d) *d = ch > 0xffff ? 0xFFFD : (u16)ch; return ch ? n : 0; }
API(mbrlen) { u32 ch; if (!A(0)) return 0; if (!A(1)) return (u64)-2; u32 n = utf8_next(P(u8, 0), (i64)A(1), &ch); if (ch == 0xFFFD && P(u8, 0)[0] != 0xEF) { *c_errno(c) = 42; return (u64)-1; } return ch ? n : 0; }
API(mbtowc) { if (!A(1)) return 0; u32 ch; u32 n = utf8_next(P(u8, 1), (i64)A(2), &ch); PUT(u16, 0, ch); return ch ? n : 0; }
API(wcrtomb) { if (!A(0)) return 1; u16 w = (u16)A(1); return ps_utf16_to_8(&w, 1, P(char, 0), 4); }
API(mbstowcs) { u32 n = ps_utf8_to_16(P(char, 1), -1, P(u16, 0), U(2)); return n - 1; }
API(wcstombs) { u32 n = ps_utf16_to_8(P(u16, 1), -1, P(char, 0), U(2)); return n - 1; }
API(mbsrtowcs) { u64 *s = P(u64, 1); u32 n = ps_utf8_to_16((char *)*s, -1, P(u16, 0), U(2)); if (A(0) && n <= A(2)) *s = 0; return n - 1; }
API(wcsrtombs) { u64 *s = P(u64, 1); u32 n = ps_utf16_to_8((u16 *)*s, -1, P(char, 0), U(2)); if (A(0) && n <= A(2)) *s = 0; return n - 1; }
API(mbstowcs_s) { u32 n = ps_utf8_to_16(P(char, 3), -1, NULL, 0); PUT(u64, 0, n); if (A(1)) { if (n > A(2)) { *P(u16, 1) = 0; return 34; } ps_utf8_to_16(P(char, 3), -1, P(u16, 1), n); } return 0; }
API(wcstombs_s) { u32 n = ps_utf16_to_8(P(u16, 3), -1, NULL, 0); PUT(u64, 0, n); if (A(1)) { if (n > A(2)) { *P(char, 1) = 0; return 34; } ps_utf16_to_8(P(u16, 3), -1, P(char, 1), n); } return 0; }
CONST(___mb_cur_max_func, 4) CONST(___lc_codepage_func, 65001) CONST(__mb_cur_max_func, 4)
API(btowc) { return U(0) < 128 ? U(0) : 0xffff; }
API(wctob) { return U(0) < 128 ? U(0) : (u32)-1; }
API(atoi) { return (u32)strtol(P(char, 0), NULL, 10); }
API(atol) { return (u32)strtol(P(char, 0), NULL, 10); }
API(_atoi64) { return (u64)strtoll(P(char, 0), NULL, 10); }
ALIAS(atoll, _atoi64)
API(atof) { D0 = strtod(P(char, 0), NULL); return 0; }
static u64 clamp_l(Cpu *c, i64 v) { if (v > INT32_MAX) { *c_errno(c) = 34; return INT32_MAX; } if (v < INT32_MIN) { *c_errno(c) = 34; return (u32)INT32_MIN; } return (u32)v; }
API(strtol) { errno = 0; i64 v = strtoll(P(char, 0), P(char *, 1), I(2)); return clamp_l(c, v); }
API(strtoul) { errno = 0; const char *s = P(char, 0); u64 v = strtoull(s, P(char *, 1), I(2)); if (errno || (v > 0xffffffffull && !(v >> 32 == 0xffffffff && strchr(s, '-')))) { *c_errno(c) = 34; return 0xffffffff; } return (u32)v; }
API(strtoll) { errno = 0; i64 v = strtoll(P(char, 0), P(char *, 1), I(2)); if (errno) set_errno(c, errno); return (u64)v; }
API(strtoull) { errno = 0; u64 v = strtoull(P(char, 0), P(char *, 1), I(2)); if (errno) set_errno(c, errno); return v; }
ALIAS(_strtoi64, strtoll) ALIAS(_strtoui64, strtoull)
API(strtod) { errno = 0; D0 = strtod(P(char, 0), P(char *, 1)); if (errno) set_errno(c, errno); return 0; }
API(strtof) { errno = 0; F0 = strtof(P(char, 0), P(char *, 1)); if (errno) set_errno(c, errno); return 0; }
static u64 wcsto(Cpu *c, int kind) { /* through UTF-8; numbers are plain ASCII, so lengths agree */
    char b[128];
    u16 *s = P(u16, 0);
    size_t n = 0, k = 0;
    while (s[n] && s[n] < 128 && isspace(s[n])) n++;
    while (k < sizeof b - 1 && s[n + k] && s[n + k] < 128) { b[k] = (char)s[n + k]; k++; }
    b[k] = 0;
    char *e;
    u64 v = 0;
    errno = 0;
    if (kind == 0) v = clamp_l(c, strtoll(b, &e, I(2))); else if (kind == 1) v = (u32)strtoul(b, &e, I(2)); else if (kind == 2) v = (u64)strtoll(b, &e, I(2)); else if (kind == 3) v = strtoull(b, &e, I(2)); else D0 = strtod(b, &e);
    if (errno) set_errno(c, errno);
    if (kind != 5) PUT(u64, 1, e == b ? A(0) : (u64)(s + n + (e - b)));
    return v;
}
API(wcstol) { return wcsto(c, 0); }
API(wcstoul) { return wcsto(c, 1); }
API(wcstoll) { return wcsto(c, 2); }
API(wcstoull) { return wcsto(c, 3); }
ALIAS(_wcstoi64, wcstoll) ALIAS(_wcstoui64, wcstoull)
API(wcstod) { return wcsto(c, 4); }
API(_wtoi) { c->r[R8] = 10; c->r[RDX] = 0; return wcsto(c, 0); }
API(_wtof) { return wcsto(c, 5); }
static u64 itoa_(Cpu *c, u64 v, bool neg, u64 d, u32 base, bool w) { char t[70]; int k = 69; (void)c; t[k] = 0; if (neg) v = 0 - v; do { t[--k] = "0123456789abcdefghijklmnopqrstuvwxyz"[v % base]; v /= base; } while (v); if (neg) t[--k] = '-'; str_cut(w, d, 70, t + k); return d; }
API(_itoa) { return itoa_(c, U(2) == 10 ? (u64)(i64)I(0) : U(0), U(2) == 10 && I(0) < 0, A(1), U(2), false); }
API(_itow) { return itoa_(c, U(2) == 10 ? (u64)(i64)I(0) : U(0), U(2) == 10 && I(0) < 0, A(1), U(2), true); }
API(_i64toa) { return itoa_(c, A(0), U(2) == 10 && (i64)A(0) < 0, A(1), U(2), false); }
API(_ui64toa) { return itoa_(c, A(0), false, A(1), U(2), false); }
API(_ultoa) { return itoa_(c, U(0), false, A(1), U(2), false); }
ALIAS(_ltoa, _itoa) ALIAS(_i64tow, _itow)

/* ---- sorting, with the program's own comparison ---- */
static _Thread_local struct { Cpu *c; u64 fn, ctx; bool s; } t_cmp;
static i32 g_compare(const void *a, const void *b) { return t_cmp.s ? (i32)PS_CALL(t_cmp.c, t_cmp.fn, t_cmp.ctx, (u64)a, (u64)b) : (i32)PS_CALL(t_cmp.c, t_cmp.fn, (u64)a, (u64)b); }
static void msort(u8 *a, u8 *t, u64 n, u64 w) {
    if (n < 2) return;
    u64 m = n / 2, i = 0, j = m, k = 0;
    msort(a, t, m, w); msort(a + m * w, t, n - m, w);
    if (g_compare(a + (m - 1) * w, a + m * w) <= 0) return;
    memcpy(t, a, m * w);
    while (i < m && j < n) { if (g_compare(t + i * w, a + j * w) <= 0) memcpy(a + k++ * w, t + i++ * w, w); else memcpy(a + k++ * w, a + j++ * w, w); }
    memcpy(a + k * w, t + i * w, (m - i) * w);
}
static u64 sort(Cpu *c, u64 fn, u64 ctx, bool s) { u64 n = A(1), w = A(2), a = A(0); if (n < 2 || !w) return 0; __typeof__(t_cmp) keep = t_cmp; t_cmp.c = c; t_cmp.fn = fn; t_cmp.ctx = ctx; t_cmp.s = s; u8 *t = need(malloc(n * w)); msort((u8 *)a, t, n, w); free(t); t_cmp = keep; return 0; }
API(qsort) { return sort(c, A(3), 0, false); }
API(qsort_s) { return sort(c, A(3), A(4), true); }
API(bsearch) { u64 k = A(0), b = A(1), lo = 0, hi = A(2), w = A(3), fn = A(4); while (lo < hi) { u64 m = (lo + hi) / 2, p = b + m * w; i32 d = (i32)PS_CALL(c, fn, k, p); if (!d) return p; if (d < 0) hi = m; else lo = m + 1; } return 0; }

/* ---- start and end of a program ---- */
static u64 g_exitfn[1024];
static int g_exitn;
static int g_argc;
static char **g_argv;
static u16 **g_wargv, **g_wenv;
static u32 g_fmode, g_commode;
static int *argc_p(void) { return &g_argc; }
API(_crt_atexit) { pthread_mutex_lock(&g_env_lock); bool ok = g_exitn < 1024; if (ok) g_exitfn[g_exitn++] = A(0); pthread_mutex_unlock(&g_env_lock); return ok ? 0 : (u64)-1; }
ALIAS(atexit, _crt_atexit)
API(_onexit) { return api__crt_atexit(c) ? 0 : A(0); }
API(_initialize_onexit_table) { u64 *t = P(u64, 0); t[0] = t[1] = t[2] = 0; return 0; }
API(_register_onexit_function) { u64 *t = P(u64, 0), n = (t[1] - t[0]) / 8, *p = need(realloc((void *)t[0], (n + 1) * 8)); p[n] = A(1); t[0] = (u64)p; t[1] = t[2] = (u64)(p + n + 1); return 0; }
API(_execute_onexit_table) { u64 *t = P(u64, 0); while (t[1] > t[0]) { t[1] -= 8; u64 f = *(u64 *)t[1]; if (f) PS_CALL(c, f, 0); } free((void *)t[0]); t[0] = t[1] = t[2] = 0; return 0; }
static void run_exit(Cpu *c) { while (g_exitn > 0) { u64 f = g_exitfn[--g_exitn]; if (f) PS_CALL(c, f, 0); } flush_all(); }
API(exit) { u32 v = U(0); run_exit(c); ps_exit(v); }
API(_exit) { ps_exit(U(0)); }
ALIAS(_Exit, _exit) ALIAS(quick_exit, _exit)
API(_cexit) { run_exit(c); return 0; }
API(_c_exit) { (void)c; return 0; }
API(abort) { flush_all(); ps_exit(3); }
API(_amsg_exit) { ps_exit(255); }
API(_assert) { fprintf(stderr, "Assertion failed: %s, file %s, line %u\n", P(char, 0), P(char, 1), U(2)); flush_all(); ps_exit(3); }
API(_wassert) { fprintf(stderr, "Assertion failed: %s, file %s, line %u\n", str_in(c, true, A(0)), str_in(c, true, A(1)), U(2)); flush_all(); ps_exit(3); }
API(_purecall) { ps_fatal(3, "the program called a pure virtual function"); }
API(terminate) { flush_all(); ps_fatal(0xC0000409, "the program ended itself after an error it did not handle"); }
ALIAS(_invalid_parameter_noinfo_noreturn, terminate)
API(_initterm) { for (u64 *p = P(u64, 0), *e = P(u64, 1); p < e; p++) if (*p) PS_CALL(c, *p, 0); return 0; }
API(_initterm_e) { for (u64 *p = P(u64, 0), *e = P(u64, 1); p < e; p++) if (*p) { u32 r = (u32)PS_CALL(c, *p, 0); if (r) return r; } return 0; }
static void env_sync_locked(void) {
    g_cenv = need(calloc((size_t)g_envn + 1, sizeof *g_cenv));
    g_wenv = need(calloc((size_t)g_envn + 1, sizeof *g_wenv));
    for (int i = 0; i < g_envn; i++) { g_cenv[i] = g_env[i]; g_wenv[i] = wide_dup(g_env[i]); }
}
static void env_blocks(void) {
    pthread_mutex_lock(&g_env_lock);
    if (!g_cenv) env_sync_locked();
    pthread_mutex_unlock(&g_env_lock);
}
CONST(_set_app_type, 0) CONST(__set_app_type, 0) CONST(_configure_narrow_argv, 0) CONST(_configure_wide_argv, 0) CONST(_set_invalid_parameter_handler, 0) CONST(_set_thread_local_invalid_parameter_handler, 0) CONST(_controlfp_s, 0) CONST(_controlfp, 0x9001F) CONST(_control87, 0x9001F)
CONST(_configthreadlocale, 1) CONST(__setusermatherr, 0) CONST(_set_abort_behavior, 0) CONST(_set_error_mode, 0) CONST(_invalid_parameter_noinfo, 0) CONST(_register_thread_local_exe_atexit_callback, 0) CONST(_crt_debugger_hook, 0) CONST(_fpreset, 0) CONST(_clearfp, 0) CONST(_statusfp, 0)
CONST(_lock, 0) CONST(_unlock, 0) CONST(_XcptFilter, 0) CONST(_seh_filter_exe, 0) CONST(_seh_filter_dll, 0) CONST(_CrtSetReportMode, 0) CONST(_set_printf_count_output, 0) CONST(_get_printf_count_output, 0)
API(_initialize_narrow_environment) { (void)c; env_blocks(); return 0; }
API(_initialize_wide_environment) { (void)c; env_blocks(); return 0; }
API(_get_initial_narrow_environment) { (void)c; env_blocks(); return (u64)g_cenv; }
API(_get_initial_wide_environment) { (void)c; env_blocks(); return (u64)g_wenv; }
API(__p___argc) { (void)c; return (u64)argc_p(); }
API(__p___argv) { (void)c; return (u64)&g_argv; }
API(__p___wargv) { (void)c; return (u64)&g_wargv; }
API(__p__environ) { (void)c; env_blocks(); return (u64)&g_cenv; }
API(__p__wenviron) { (void)c; env_blocks(); return (u64)&g_wenv; }
API(__p__fmode) { (void)c; return (u64)&g_fmode; }
API(__p__commode) { (void)c; return (u64)&g_commode; }
API(__p__acmdln) { (void)c; return (u64)&g_cmd; }
API(__p__wcmdln) { (void)c; return (u64)&g_cmdw; }
API(_get_narrow_winmain_command_line) { (void)c; char *p = g_cmd; bool q = false; while (*p && (q || (*p != ' ' && *p != '\t'))) { if (*p == '"') q = !q; p++; } while (*p == ' ' || *p == '\t') p++; return (u64)p; }
API(_get_wide_winmain_command_line) { (void)c; u16 *p = g_cmdw; bool q = false; while (*p && (q || (*p != ' ' && *p != '\t'))) { if (*p == '"') q = !q; p++; } while (*p == ' ' || *p == '\t') p++; return (u64)p; }
API(__getmainargs) { env_blocks(); PUT(i32, 0, g_argc); *P(u64, 1) = (u64)g_argv; *P(u64, 2) = (u64)g_cenv; return 0; }
API(__wgetmainargs) { env_blocks(); PUT(i32, 0, g_argc); *P(u64, 1) = (u64)g_wargv; *P(u64, 2) = (u64)g_wenv; return 0; }
API(_get_pgmptr) { *P(u64, 0) = (u64)(g_pgmptr ? g_pgmptr : g_argv[0]); return 0; }
CONST(_ismbblead, 0)
#include "picosoft_arch_apis.inc"
#include "picosoft_wow.inc"
static u64 api___timezone(Cpu *c); static u64 api___daylight(Cpu *c); static u64 api___tzname(Cpu *c);
u64 ps_data_export(const char *n) {
    if (ps_bias) return data32(n);
    static u16 ctab[257];
    static u64 ctp;
    if (n[0] != '_') return 0;
    if (!strcmp(n, "_fmode")) return (u64)&g_fmode;
    if (!strcmp(n, "_commode")) return (u64)&g_commode;
    if (!strcmp(n, "__argc")) return (u64)&g_argc;
    if (!strcmp(n, "__argv")) return (u64)&g_argv;
    if (!strcmp(n, "__wargv")) return (u64)&g_wargv;
    if (!strcmp(n, "_acmdln")) return (u64)&g_cmd;
    if (!strcmp(n, "_wcmdln")) return (u64)&g_cmdw;
    if (!strcmp(n, "_iob")) return (u64)g_iob;
    if (!strcmp(n, "_environ") || !strcmp(n, "__initenv")) { env_blocks(); return (u64)&g_cenv; }
    if (!strcmp(n, "_wenviron") || !strcmp(n, "__winitenv")) { env_blocks(); return (u64)&g_wenv; }
    if (!strcmp(n, "_timezone")) return api___timezone(NULL);
    if (!strcmp(n, "_daylight")) return api___daylight(NULL);
    if (!strcmp(n, "_tzname")) return api___tzname(NULL);
    if (!strcmp(n, "_pgmptr")) return (u64)&g_pgmptr;
    if (!strcmp(n, "_wpgmptr")) return (u64)&g_wpgmptr;
    if (!strcmp(n, "_pctype")) { for (u32 i = 0; i < 128; i++) ctab[i + 1] = (u16)ctype16(i); ctp = (u64)(ctab + 1); return (u64)&ctp; }
    return 0;
}
API(getenv) { return (u64)env_get(P(char, 0)); }
API(_wgetenv) {
    char *k = str_in(c, true, A(0));
    if (!k) return 0;
    const char *v = env_get(k);
    if (!v) return 0;
    static struct { const char *src; u16 *w; } cache[256];
    static int cn;
    pthread_mutex_lock(&g_env_lock);
    for (int i = 0; i < cn; i++) if (cache[i].src == v) { u16 *r = cache[i].w; pthread_mutex_unlock(&g_env_lock); return (u64)r; }
    u16 *w = wide_dup(v);
    if (cn < 256) { cache[cn].src = v; cache[cn].w = w; cn++; }
    pthread_mutex_unlock(&g_env_lock);
    return (u64)w;
}
API(getenv_s) { const char *v = env_get(P(char, 3)); u64 n = v ? strlen(v) + 1 : 0; PUT(u64, 0, n); if (!v) return 0; if (n > A(2)) return 34; memcpy(P(void, 1), v, n); return 0; }
static u64 c_putenv(const char *kv) { char *t = strdup(kv), *e = strchr(t, '='); if (e) { *e = 0; env_set(t, e[1] ? e + 1 : NULL); } free(t); return e ? 0 : (u64)-1; }
API(_putenv) { return c_putenv(P(char, 0)); }
API(_wputenv) { return c_putenv(str_in(c, true, A(0))); }
API(_putenv_s) { env_set(P(char, 0), *P(char, 1) ? P(char, 1) : NULL); return 0; }
API(_wputenv_s) { char *v = str_in(c, true, A(1)); env_set(str_in(c, true, A(0)), *v ? v : NULL); return 0; }
API(system) { if (!A(0)) return 1; flush_all(); return (u64)(i64)run_command(c, P(char, 0)); }
API(_wsystem) { if (!A(0)) return 1; flush_all(); return (u64)(i64)run_command(c, str_in(c, true, A(0))); }
API(_getpid) { (void)c; return (u32)getpid(); }
CONST(_beep, 0) CONST(Beep, 1) CONST(MessageBeep, 1)
API(_sleep) { return api_Sleep(c); }
static u64 g_sig[32];
API(signal) { u32 s = U(0); if (s >= 32) return ~0ull; u64 o = g_sig[s]; g_sig[s] = A(1); return o; }
API(raise) { u32 s = U(0); if (s < 32 && g_sig[s] > 1) { u64 f = g_sig[s]; g_sig[s] = 0; PS_CALL(c, f, s); return 0; } if (s < 32 && g_sig[s] == 1) return 0; flush_all(); ps_exit(3); }
static struct { u64 p[10]; i8 b[8]; u64 w[8]; } g_lconv;
API(localeconv) { (void)c; static const char dot[] = ".", none[] = ""; static const u16 wd[] = {'.', 0}; g_lconv.p[0] = (u64)dot; for (int i = 1; i < 10; i++) g_lconv.p[i] = (u64)none; memset(g_lconv.b, 127, 8); g_lconv.w[0] = (u64)wd; for (int i = 1; i < 8; i++) g_lconv.w[i] = (u64)(wd + 1); return (u64)&g_lconv; }
API(setlocale) { (void)c; static const char k[] = "C"; const char *n = P(char, 1); return !n || !*n || !strcmp(n, "C") || strstr(n, "UTF-8") || strstr(n, "utf8") || !strcmp(n, "POSIX") ? (u64)k : 0; }
API(_wsetlocale) { static const u16 k[] = {'C', 0}; return (u64)k; }
CONST(_create_locale, 0) CONST(_free_locale, 0) CONST(_get_current_locale, 0) CONST(___lc_locale_name_func, 0) CONST(_getmbcp, 65001) CONST(_setmbcp, 0)
/* setjmp keeps the registers a function must preserve; longjmp drops callbacks in between */
static u64 set_jmp(Cpu *c, u64 frame) { u64 *b = P(u64, 0); if (c->native) ps_fatal(1, "setjmp is not available to ARM64 programs"); b[0] = frame; b[1] = c->r[RBX]; b[2] = c->r[RSP] + 8; b[3] = c->r[RBP]; b[4] = c->r[RSI]; b[5] = c->r[RDI]; memcpy(b + 6, c->r + R12, 32); b[10] = *(u64 *)c->r[RSP]; memcpy(b + 11, &c->mxcsr, 4); memcpy((u8 *)(b + 11) + 4, &c->fcw, 2); memcpy(b + 12, c->x + 6, 160); return 0; }
API(_setjmp) { return set_jmp(c, 0); }
API(_setjmpex) { return set_jmp(c, 0); }
ALIAS(__intrinsic_setjmp, _setjmp) ALIAS(__intrinsic_setjmpex, _setjmpex) ALIAS(setjmp, _setjmp)
API(longjmp) { u8 ctx[1232] __attribute__((aligned(16))); u64 *b = P(u64, 0), *r = (u64 *)(void *)(ctx + 0x78); u32 v = U(1) ? U(1) : 1; ps_capture(c, ctx); r[RBX] = b[1]; r[RSP] = b[2]; r[RBP] = b[3]; r[RSI] = b[4]; r[RDI] = b[5]; memcpy(r + R12, b + 6, 32); r[RAX] = v; memcpy(ctx + 0xF8, b + 10, 8); memcpy(ctx + 0x34, b + 11, 4); memcpy(ctx + 0x1A0 + 96, b + 12, 160); ps_restore(c, ctx); }
API(__chkstk) { return c->r[RAX]; }
ALIAS(___chkstk_ms, __chkstk) ALIAS(_chkstk, __chkstk)

/* ---- numbers ---- */
#define M1(N, F) API(N) { D0 = F(D0); return 0; } API(N##f) { F0 = (float)F((double)F0); return 0; }
#define M2(N, F) API(N) { D0 = F(D0, c->x[1].f[0]); return 0; } API(N##f) { F0 = (float)F((double)F0, (double)c->x[1].s[0]); return 0; }
M1(sin, sin) M1(cos, cos) M1(tan, tan) M1(asin, asin) M1(acos, acos) M1(atan, atan) M1(sinh, sinh) M1(cosh, cosh) M1(tanh, tanh) M1(asinh, asinh) M1(acosh, acosh) M1(atanh, atanh) M1(exp, exp) M1(exp2, exp2) M1(expm1, expm1)
M1(log, log) M1(log2, log2) M1(log10, log10) M1(log1p, log1p) M1(sqrt, sqrt) M1(cbrt, cbrt) M1(ceil, ceil) M1(floor, floor) M1(fabs, fabs) M1(round, round) M1(trunc, trunc) M1(rint, rint) M1(nearbyint, nearbyint) M1(tgamma, tgamma) M1(lgamma, lgamma) M1(erf, erf) M1(erfc, erfc) M1(logb, logb)
M2(atan2, atan2) M2(pow, pow) M2(fmod, fmod) M2(hypot, hypot) M2(fmax, fmax) M2(fmin, fmin) M2(fdim, fdim) M2(remainder, remainder) M2(copysign, copysign)
API(nextafter) { D0 = nextafter(D0, c->x[1].f[0]); return 0; }
API(nextafterf) { F0 = nextafterf(F0, c->x[1].s[0]); return 0; }
ALIAS(_hypot, hypot) ALIAS(_copysign, copysign) ALIAS(_logb, logb) ALIAS(_hypotf, hypotf)
API(fma) { D0 = fma(D0, c->x[1].f[0], c->x[2].f[0]); return 0; }
API(fmaf) { F0 = fmaf(F0, c->x[1].s[0], c->x[2].s[0]); return 0; }
API(ldexp) { D0 = ldexp(D0, (i32)ps_iarg(c, 1, 1)); return 0; }
ALIAS(scalbn, ldexp) ALIAS(_scalb, ldexp) ALIAS(scalbln, ldexp)
API(ldexpf) { F0 = ldexpf(F0, (i32)ps_iarg(c, 1, 1)); return 0; }
ALIAS(scalbnf, ldexpf)
API(frexp) { int e; D0 = frexp(D0, &e); *(i32 *)ps_iarg(c, 1, 1) = e; return 0; }
API(modf) { double i; double f = modf(D0, &i); *(double *)ps_iarg(c, 1, 1) = i; D0 = f; return 0; }
API(modff) { float i; float f = modff(F0, &i); *(float *)ps_iarg(c, 1, 1) = i; F0 = f; return 0; }
/* what does not fit gives the lowest number, as the processor's own conversion does */
static u64 to_long(double v) { return v >= -2147483648.0 && v <= 2147483647.0 ? (u32)(i32)v : 0x80000000u; }
static u64 to_llong(double v) { return v >= -0x1p63 && v < 0x1p63 ? (u64)(i64)v : 1ull << 63; }
API(lround) { return to_long(round(D0)); }
API(lroundf) { return to_long(round((double)F0)); }
API(llround) { return to_llong(round(D0)); }
API(llroundf) { return to_llong(round((double)F0)); }
API(lrint) { return to_long(rint(D0)); }
API(lrintf) { return to_long(rint((double)F0)); }
API(llrint) { return to_llong(rint(D0)); }
API(llrintf) { return to_llong(rint((double)F0)); }
API(ilogbf) { return (u32)ilogbf(F0); }
API(nan) { D0 = (double)NAN; return 0; }
API(nanf) { F0 = NAN; return 0; }
API(remquo) { int q; D0 = remquo(D0, c->x[1].f[0], &q); *(i32 *)ps_iarg(c, 2, 2) = q; return 0; }
API(remquof) { int q; F0 = remquof(F0, c->x[1].s[0], &q); *(i32 *)ps_iarg(c, 2, 2) = q; return 0; }
API(_chgsign) { D0 = -D0; return 0; }
API(_chgsignf) { F0 = -F0; return 0; }
ALIAS(_copysignf, copysignf) ALIAS(_nextafter, nextafter) ALIAS(_nextafterf, nextafterf) ALIAS(scalblnf, ldexpf)
API(_isnanf) { return isnan(F0); }
API(_finitef) { return isfinite(F0); }
API(ilogb) { return (u32)ilogb(D0); }
API(_isnan) { return isnan(D0); }
API(_finite) { return isfinite(D0); }
API(_fdclass) { return isnan(D0) ? 2 : isinf(D0) ? 1 : D0 == 0 ? 0 : isnormal(D0) ? (u64)-1 : (u64)-2; }
API(_dclass) { return api__fdclass(c); }
API(_fpclass) { bool n = signbit(D0); return isnan(D0) ? 2 : isinf(D0) ? (n ? 4 : 512) : D0 == 0 ? (n ? 32 : 64) : isnormal(D0) ? (n ? 8 : 256) : (n ? 16 : 128); }
API(abs) { return (u32)abs(I(0)); }
ALIAS(labs, abs)
API(llabs) { return (u64)llabs((i64)A(0)); }
ALIAS(_abs64, llabs)
API(div) { i32 a = I(0), b = I(1); return (u32)(a / b) | (u64)(u32)(a % b) << 32; }
ALIAS(ldiv, div)
API(_byteswap_ulong) { return __builtin_bswap32(U(0)); }
API(_byteswap_uint64) { return __builtin_bswap64(A(0)); }
API(_rotl) { u32 n = U(1) & 31; return n ? (U(0) << n | U(0) >> (32 - n)) & 0xffffffff : U(0); }
API(_rotr) { u32 n = U(1) & 31; return n ? (U(0) >> n | U(0) << (32 - n)) & 0xffffffff : U(0); }
API(srand) { crt(c)->rand = U(0); return 0; }
API(rand) { Crt *t = crt(c); if (!t->rand) t->rand = 1; t->rand = (u32)(t->rand * 214013 + 2531011); return (u64)(t->rand >> 16 & 0x7fff); }
void ps_random(void *p, size_t n) {
#ifdef __APPLE__
    arc4random_buf(p, n);
#else
    for (size_t at = 0; at < n;) { ssize_t k = getrandom((u8 *)p + at, n - at, 0); if (k < 0) { if (errno == EINTR) continue; ps_fatal(1, "the system gave no random numbers"); } at += (size_t)k; }
#endif
}
API(rand_s) { ps_random(P(void, 0), 4); return 0; }

/* ---- dates ---- */
API(_time64) { i64 t = time(NULL); PUT(i64, 0, t); return (u64)t; }
API(_time32) { i64 t = time(NULL); PUT(i32, 0, t); return (u32)t; }
ALIAS(time, _time64)
API(clock) { struct timespec t; (void)c; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return (u32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
API(_difftime64) { D0 = (double)((i64)A(0) - (i64)A(1)); return 0; }
ALIAS(difftime, _difftime64)
static void tm_out(i32 *o, const struct tm *t) { i32 v[9] = {t->tm_sec, t->tm_min, t->tm_hour, t->tm_mday, t->tm_mon, t->tm_year, t->tm_wday, t->tm_yday, t->tm_isdst}; memcpy(o, v, 36); }
static struct tm tm_in(const i32 *v) { return (struct tm){.tm_sec = v[0], .tm_min = v[1], .tm_hour = v[2], .tm_mday = v[3], .tm_mon = v[4], .tm_year = v[5], .tm_wday = v[6], .tm_yday = v[7], .tm_isdst = v[8]}; }
static u64 tm_of(Cpu *c, i64 t, bool loc, i32 *o) { struct tm g; time_t s = t; if (!(loc ? localtime_r(&s, &g) : gmtime_r(&s, &g)) || t < 0) { *c_errno(c) = 22; return 0; } tm_out(o, &g); return (u64)o; }
API(_gmtime64) { return tm_of(c, *P(i64, 0), false, crt(c)->tm); }
API(_localtime64) { return tm_of(c, *P(i64, 0), true, crt(c)->tm); }
API(_gmtime64_s) { return tm_of(c, *P(i64, 1), false, P(i32, 0)) ? 0 : 22; }
API(_localtime64_s) { return tm_of(c, *P(i64, 1), true, P(i32, 0)) ? 0 : 22; }
ALIAS(gmtime, _gmtime64) ALIAS(localtime, _localtime64)
API(_mktime64) { struct tm t = tm_in(P(i32, 0)); i64 r = mktime(&t); tm_out(P(i32, 0), &t); return (u64)r; }
API(_mkgmtime64) { struct tm t = tm_in(P(i32, 0)); i64 r = timegm(&t); tm_out(P(i32, 0), &t); return (u64)r; }
ALIAS(mktime, _mktime64)
API(strftime) { struct tm t = tm_in(P(i32, 3)); mktime(&(struct tm){0}); return strftime(P(char, 0), A(1), P(char, 2), &t); }
API(wcsftime) { struct tm t = tm_in(P(i32, 3)); char b[1024]; size_t n = strftime(b, sizeof b, str_in(c, true, A(2)), &t); b[n] = 0; u32 k = str_units(true, b); if (k > A(1)) return 0; str_out(true, A(0), k, b); return k - 1; }
API(asctime) { struct tm t = tm_in(P(i32, 0)); strftime(crt(c)->text, 64, "%a %b %d %H:%M:%S %Y\n", &t); return (u64)crt(c)->text; }
API(_ctime64) { time_t s = *P(i64, 0); struct tm t; localtime_r(&s, &t); strftime(crt(c)->text, 64, "%a %b %d %H:%M:%S %Y\n", &t); return (u64)crt(c)->text; }
ALIAS(ctime, _ctime64)
API(_tzset) { (void)c; tzset(); return 0; }
API(_ftime64) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); u8 *p = P(u8, 0); i64 s = t.tv_sec; u16 ms = (u16)(t.tv_nsec / 1000000); memset(p, 0, 16); memcpy(p, &s, 8); memcpy(p + 8, &ms, 2); return 0; }

/* ==== sockets: a SOCKET is the host descriptor ==== */
static u32 wsa_of(int e) {
    switch (e) {
    case 0: return 0;
    case EINTR: return 10004; case EBADF: return 10038; case EACCES: case EPERM: return 10013; case EFAULT: return 10014; case EINVAL: return 10022; case EMFILE: return 10024;
    case EWOULDBLOCK: return 10035; case EINPROGRESS: return 10035; case EALREADY: return 10037; case ENOTSOCK: return 10038; case EDESTADDRREQ: return 10039; case EMSGSIZE: return 10040;
    case EPROTOTYPE: return 10041; case ENOPROTOOPT: return 10042; case EPROTONOSUPPORT: return 10043; case EOPNOTSUPP: return 10045; case EAFNOSUPPORT: return 10047; case EADDRINUSE: return 10048;
    case EADDRNOTAVAIL: return 10049; case ENETDOWN: return 10050; case ENETUNREACH: return 10051; case ENETRESET: return 10052; case ECONNABORTED: return 10053; case ECONNRESET: case EPIPE: return 10054;
    case ENOBUFS: return 10055; case EISCONN: return 10056; case ENOTCONN: return 10057; case ESHUTDOWN: return 10058; case ETIMEDOUT: return 10060; case ECONNREFUSED: return 10061; case EHOSTUNREACH: return 10065;
    default: return 10022;
    }
}
#define RETS(x) do { i64 r_ = (i64)(x); if (r_ < 0) { set_err(c, wsa_of(errno)); return 0xffffffffu; } return (u64)r_; } while (0)
static int af_host(u32 a) { return a == 23 ? AF_INET6 : a == 1 ? AF_UNIX : (int)a; }
static u16 af_win(int a) { return a == AF_INET6 ? 23 : (u16)a; }
static socklen_t sa_in(u64 p, i32 n, struct sockaddr_storage *o) {
    memset(o, 0, sizeof *o);
    if (!p || n < 2 || n > (i32)sizeof *o) return 0;
    u16 f;
    memcpy(&f, (void *)p, 2);
    memcpy((u8 *)o + 2, (u8 *)p + 2, (size_t)n - 2);
    o->ss_family = (sa_family_t)af_host(f);
    socklen_t l = (socklen_t)(f == 23 ? sizeof(struct sockaddr_in6) : f == 2 ? sizeof(struct sockaddr_in) : (size_t)n);
#ifdef __APPLE__
    o->ss_len = (u8)l;
#endif
    return l;
}
static void sa_out(const struct sockaddr_storage *s, socklen_t l, u64 p, i32 *n) {
    if (!p || !n) return;
    u8 t[sizeof *s];
    u16 f = af_win(s->ss_family);
    memcpy(t, s, sizeof *s);
    memcpy(t, &f, 2);
    memcpy((void *)p, t, (size_t)(*n < (i32)l ? *n : (i32)l));
    *n = (i32)l;
}
/* iphlpapi: build the Windows linked lists in the caller's buffer. Group
 * addresses by interface, so IPv4 and IPv6 share the same IfIndex. */
static u32 adapters(u32 family,u32 flags,u8 *dst,u32 *size,bool old) {
    if (!size || (family && family!=2 && family!=23)) return E_PARAM;
    struct ifaddrs *list=NULL;
    if (getifaddrs(&list)) return err_of(errno);
    u32 room=*size, total=0; u8 *prev=NULL;
    for (struct ifaddrs *a=list;a;a=a->ifa_next) {
        if (!a->ifa_addr || (a->ifa_addr->sa_family!=AF_INET && a->ifa_addr->sa_family!=AF_INET6) ||
            (family && af_win(a->ifa_addr->sa_family)!=family)) continue;
        bool seen=false;
        for (struct ifaddrs *i=list;i!=a;i=i->ifa_next) if (i->ifa_addr && !strcmp(i->ifa_name,a->ifa_name) &&
            (i->ifa_addr->sa_family==AF_INET || i->ifa_addr->sa_family==AF_INET6) && (!family || af_win(i->ifa_addr->sa_family)==family)) { seen=true; break; }
        if (seen) continue;
        u32 index=if_nametoindex(a->ifa_name), type=(a->ifa_flags & IFF_LOOPBACK)?24:6;
        u32 start=total; total+=old?704:576;
        u8 *p=dst && total<=room ? dst+start : NULL;
        if (p) {
            memset(p,0,total-start);
            if (prev) memcpy(prev+(old?0:8),&p,8);
            prev=p;
            if (old) {
                snprintf((char *)p+12,260,"%s",a->ifa_name); snprintf((char *)p+272,132,"%s",a->ifa_name);
                memcpy(p+416,&index,4); memcpy(p+420,&type,4);
                inet_ntop(AF_INET,&((struct sockaddr_in *)a->ifa_addr)->sin_addr,(char *)p+448,16);
                if (a->ifa_netmask) inet_ntop(AF_INET,&((struct sockaddr_in *)a->ifa_netmask)->sin_addr,(char *)p+464,16);
            } else {
                u32 *u=(u32 *)p; u64 *v=(u64 *)p;
                u[0]=448; u[1]=index; v[2]=(u64)(p+448); snprintf((char *)p+448,32,"%s",a->ifa_name);
                v[7]=(u64)(p+480); v[8]=v[9]=(u64)(p+488); str_cut(true,v[9],44,a->ifa_name);
                u[24]=1500; u[25]=type; u[26]=(a->ifa_flags&IFF_UP)?1:2; u[27]=index;
            }
        }
        if (old || (flags&1)) continue;
        u8 *link=p?p+24:NULL;
        for (struct ifaddrs *i=a;i;i=i->ifa_next) {
            if (!i->ifa_addr || strcmp(i->ifa_name,a->ifa_name)) continue;
            int af=i->ifa_addr->sa_family;
            if ((af!=AF_INET && af!=AF_INET6) || (family && family!=af_win(af))) continue;
            total+=96;
            if (!link || total>room) continue;
            u8 *item=dst+total-96; memcpy(link,&item,8); link=item+8; memset(item,0,96);
            u32 *u=(u32 *)item; u16 f=af_win(af);
            u[0]=64; u[1]=1; ((u64 *)item)[2]=(u64)(item+64); u[6]=af==AF_INET?16:28;
            u[10]=4; u[11]=u[12]=u[13]=0xffffffff;
            memcpy(item+64,i->ifa_addr,u[6]); memcpy(item+64,&f,2);
            if (i->ifa_netmask) {
                u8 *mask=(u8 *)i->ifa_netmask+(af==AF_INET?4:8);
                for (int k=0;k<(af==AF_INET?4:16);k++) item[56]+=__builtin_popcount(mask[k]);
            }
        }
    }
    freeifaddrs(list); *size=total;
    return !total ? 232 : !dst || room<total ? 111 : 0;
}
API(GetAdaptersAddresses) { return adapters(U(0),U(1),P(u8,3),P(u32,4),false); }
API(GetAdaptersInfo) { return adapters(2,0,P(u8,0),P(u32,1),true); }
API(GetNetworkParams) {
    if (!A(1)) return E_PARAM;
    u32 room=*P(u32,1); PUT(u32,1,600);
    if (!A(0) || room<600) return 111;
    u8 *p=P(u8,0); memset(p,0,600); strcpy((char *)p,"PICOSOFT"); p[320]=8;
    FILE *f=fopen("/etc/resolv.conf","r");
    if (f) {
        char line[256],addr[64]; struct in_addr ip;
        while (fgets(line,sizeof line,f)) if (sscanf(line," nameserver %63s",addr)==1 && inet_pton(AF_INET,addr,&ip)==1) {
            inet_ntop(AF_INET,&ip,(char *)p+280,16); break;
        }
        fclose(f);
    }
    return 0;
}
CONST(SymInitialize,1) ALIAS(SymInitializeW,SymInitialize) CONST(SymCleanup,1)
static atomic_uint sym_options;
API(SymSetOptions) { atomic_store(&sym_options,U(0)); return U(0); }
API(SymGetOptions) { return atomic_load(&sym_options); }
API(SymFromAddr) {
    Module *m=ps_module_at(A(1)); u8 *info=P(u8,3);
    if (!m || !info || !*(u32 *)(info+80)) return fail(c,E_PARAM);
    u64 base=(u64)m->base, best=base;
    const char *name=m->name;
    if (m->exp_rva && !m->builtin && m->exp_rva+40ull<=m->size) {
        u32 *dir=(u32 *)(m->base+m->exp_rva);
        if (dir[7]+4ull*dir[5]<=m->size && dir[8]+4ull*dir[6]<=m->size && dir[9]+2ull*dir[6]<=m->size) {
            for (u32 i=0;i<dir[6];i++) {
                u16 ord=((u16 *)(m->base+dir[9]))[i];
                u32 at=((u32 *)(m->base+dir[8]))[i];
                if (ord>=dir[5] || at>=m->size || !memchr(m->base+at,0,m->size-at)) continue;
                u64 addr=base+((u32 *)(m->base+dir[7]))[ord];
                if (addr>best && addr<=A(1)) { best=addr; name=(char *)m->base+at; }
            }
        }
    }
    PUT(u64,2,A(1)-best); memcpy(info+32,&base,8); memcpy(info+56,&best,8);
    str_cut(false,(u64)info+84,*(u32 *)(info+80),name); *(u32 *)(info+76)=strlen((char *)info+84); return 1;
}
API(RtlCaptureStackBackTrace) {
    u32 skip=U(0), n=0, hash=0;
    if (!A(2)) return 0;
    for (u64 ptr=c->r[RSP]; ptr>=c->stack_lo && ptr<c->stack_hi && n<U(1) && ptr-c->r[RSP]<65536;ptr+=8) {
        u64 ip=*(u64 *)ptr;
        if (!ps_module_at(ip)) continue;
        if (skip) { skip--; continue; }
        P(u64,2)[n++]=ip; hash+=(u32)ip;
    }
    PUT(u32,3,hash); return n;
}
ALIAS(CaptureStackBackTrace,RtlCaptureStackBackTrace)

API(WSAStartup) { u8 *p = P(u8, 1); if (p) { memset(p, 0, 408); u16 v[2] = {(u16)A(0), 0x202}; memcpy(p, v, 4); u16 m = 32767; memcpy(p + 4, &m, 2); } return 0; }
CONST(WSACleanup, 0)
API(WSAGetLastError) { return get_err(c); }
API(WSASetLastError) { set_err(c, U(0)); return 0; }
/* A socket handle is its host descriptor times four above SOCK0: clear of every other handle, and as small as Windows' own,
   for programs that keep a table by handle. */
static bool is_sock(u64 h) { return h >= SOCK0 && h < 2 * SOCK0 && !(h & 3); }
static int sock_fd(u64 h) { return is_sock(h) ? (int)((h - SOCK0) / 4) : -1; }
static atomic_uchar g_sock_conn[65536];
static void sock_mark_conn(int fd, bool v) { if (fd >= 0 && fd < 65536) atomic_store(&g_sock_conn[fd], v ? 1 : 0); }
#define S(n) sock_fd(A(n))
static i64 sock_new(Cpu *c, u32 af, u32 ty, u32 pr) {
    int s = socket(af_host(af), (int)(ty & 15), (int)pr);
    if (s >= (int)(SOCK0 / 4)) { close(s); s = -1; errno = EMFILE; }
    if (s < 0) { set_err(c, wsa_of(errno)); return -1; }
    fcntl(s, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    return (i64)(SOCK0 + (u64)s * 4);
}
API(socket) { return (u64)sock_new(c, U(0), U(1), U(2)); }
/* WSAPROTOCOL_INFO, as far as the two forms agree; the name of the protocol follows. */
typedef struct WProto { u32 service[4], provider, guid[4], entry, chain[8]; i32 version, family, most, least, type, proto, off, order, scheme; u32 message, handle; } WProto;
static atomic_bool g_dups[SOCK0 / 4];                          /* by host descriptor: copies that no WSASocket has taken yet */
static u64 sock_dup(Cpu *c, size_t room) { /* socket, process, WSAPROTOCOL_INFO */
    WProto *w = P(WProto, 2);
    int fd = S(0), type = 0;
    struct sockaddr_storage s = {0};
    socklen_t l = sizeof s, n = sizeof type;
    if (!w) { set_err(c, 10014); return 10014; }
    if (fd < 0 || getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &n) || getsockname(fd, (struct sockaddr *)&s, &l)) { set_err(c, 10038); return 10038; }
    if (U(1) != (u32)getpid()) { set_err(c, 10045); return 10045; } /* a descriptor cannot be put into another process */
    int d = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (d >= (int)(SOCK0 / 4)) { close(d); d = -1; errno = EMFILE; }
    if (d < 0) { u32 e = wsa_of(errno); set_err(c, e); return e; }
    bool inet = s.ss_family == AF_INET || s.ss_family == AF_INET6;
    memset(w, 0, sizeof *w + room);
    w->service[0] = type == SOCK_STREAM ? 0x20066 : 0x20609;
    w->chain[0] = 1;
    w->version = 2; w->family = af_win(s.ss_family); w->type = type;
    w->most = w->least = s.ss_family == AF_INET6 ? 28 : s.ss_family == AF_INET ? 16 : 110;
    w->proto = !inet ? 0 : type == SOCK_STREAM ? 6 : type == SOCK_DGRAM ? 17 : 0;
    w->handle = (u32)(SOCK0 + (u64)d * 4);
    atomic_store(&g_dups[d], true);
    return 0;
}
API(WSADuplicateSocketW) { return sock_dup(c, 512); }
API(WSADuplicateSocketA) { return sock_dup(c, 256); }
API(WSASocketW) {
    WProto *w = P(WProto, 3);
    if (w && w->handle) { /* made by WSADuplicateSocket, and good for one time */
        int d = sock_fd(w->handle);
        if (d >= 0 && atomic_exchange(&g_dups[d], false)) return w->handle;
        set_err(c, 10022);
        return ~0ull;
    }
    return (u64)sock_new(c, w && I(0) == -1 ? (u32)w->family : U(0), w && I(1) == -1 ? (u32)w->type : U(1), w && I(2) == -1 ? (u32)w->proto : U(2));
}
ALIAS(WSASocketA, WSASocketW)
API(bind) { struct sockaddr_storage s; socklen_t l = sa_in(A(1), I(2), &s); RETS(bind(S(0), (struct sockaddr *)&s, l)); }
API(connect) { struct sockaddr_storage s; socklen_t l = sa_in(A(1), I(2), &s); int fd = S(0), r; do r = connect(fd, (struct sockaddr *)&s, l); while (r < 0 && errno == EINTR); if (!r) sock_mark_conn(fd, true); RETS(r); }
API(listen) { RETS(listen(S(0), I(1) > 1024 || I(1) < 0 ? 1024 : I(1))); }
API(accept) { struct sockaddr_storage s; socklen_t l = sizeof s; int r; do r = accept(S(0), (struct sockaddr *)&s, &l); while (r < 0 && errno == EINTR); if (r >= (int)(SOCK0 / 4)) { close(r); r = -1; errno = EMFILE; } if (r >= 0) { sock_mark_conn(r, true); fcntl(r, F_SETFD, FD_CLOEXEC); fcntl(r, F_SETFL, fcntl(r, F_GETFL) & ~O_NONBLOCK); sa_out(&s, l, A(1), P(i32, 2)); r = (int)(SOCK0 + (u64)r * 4); } if (r < 0) { set_err(c, wsa_of(errno)); return ~0ull; } return (u64)r; }
/* Where the time of a socket that blocks is up, the host says EAGAIN and Windows WSAETIMEDOUT. */
static i64 timed(int fd, i64 r) { if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) { int f = fcntl(fd, F_GETFL); errno = f >= 0 && !(f & O_NONBLOCK) ? ETIMEDOUT : EAGAIN; } return r; }
static int msg_flags(u32 f) { return (f & 1 ? MSG_OOB : 0) | (f & 2 ? MSG_PEEK : 0) | (f & 8 ? MSG_WAITALL : 0); }
#ifdef MSG_NOSIGNAL
#define NOSIG MSG_NOSIGNAL
#else
#define NOSIG 0
#endif
API(send) { ssize_t r; do r = send(S(0), P(void, 1), U(2), msg_flags(U(3)) | NOSIG); while (r < 0 && errno == EINTR); RETS(timed(S(0), r)); }
API(recv) { ssize_t r; do r = recv(S(0), P(void, 1), U(2), msg_flags(U(3))); while (r < 0 && errno == EINTR); RETS(timed(S(0), r)); }
API(sendto) { struct sockaddr_storage s; socklen_t l = A(4) ? sa_in(A(4), I(5), &s) : 0; RETS(timed(S(0), sendto(S(0), P(void, 1), U(2), msg_flags(U(3)) | NOSIG, l ? (struct sockaddr *)&s : NULL, l))); }
API(recvfrom) { struct sockaddr_storage s; socklen_t l = sizeof s; ssize_t r = recvfrom(S(0), P(void, 1), U(2), msg_flags(U(3)), (struct sockaddr *)&s, &l); if (r >= 0) sa_out(&s, l, A(4), P(i32, 5)); RETS(timed(S(0), r)); }
API(getsockname) { struct sockaddr_storage s; socklen_t l = sizeof s; int r = getsockname(S(0), (struct sockaddr *)&s, &l); if (!r) sa_out(&s, l, A(1), P(i32, 2)); RETS(r); }
API(getpeername) { struct sockaddr_storage s; socklen_t l = sizeof s; int r = getpeername(S(0), (struct sockaddr *)&s, &l); if (!r) sa_out(&s, l, A(1), P(i32, 2)); RETS(r); }
API(shutdown) { int fd = S(0), r = shutdown(fd, I(1)); if (r < 0 && errno == ENOTCONN && fd >= 0 && fd < 65536 && atomic_load(&g_sock_conn[fd])) return 0; RETS(r); }
static bool opt_host(u32 lv, u32 op, int *l, int *o) {
    if (lv == 0xffff) {
        *l = SOL_SOCKET;
        switch (op) {
        case 4: *o = SO_REUSEADDR; return true; case 8: *o = SO_KEEPALIVE; return true; case 0x20: *o = SO_BROADCAST; return true; case 0x80: *o = SO_LINGER; return true; case 0x1001: *o = SO_SNDBUF; return true;
        case 0x1002: *o = SO_RCVBUF; return true; case 0x1005: *o = SO_SNDTIMEO; return true; case 0x1006: *o = SO_RCVTIMEO; return true; case 0x1007: *o = SO_ERROR; return true; case 0x1008: *o = SO_TYPE; return true; case 0x100: *o = SO_OOBINLINE; return true;
        }
        return false;
    }
    *l = (int)lv;
    if (lv == 6 && op == 1) { *o = TCP_NODELAY; return true; }
    if (lv == 41 && op == 27) { *o = IPV6_V6ONLY; return true; }
    if (lv == 0) switch (op) { case 4: *o = IP_TTL; return true; case 9: *o = IP_MULTICAST_IF; return true; case 10: *o = IP_MULTICAST_TTL; return true; case 11: *o = IP_MULTICAST_LOOP; return true; case 12: *o = IP_ADD_MEMBERSHIP; return true; case 13: *o = IP_DROP_MEMBERSHIP; return true; }
    return false;
}
API(setsockopt) {
    int l, o;
    u32 op = U(2);
    if (U(1) == 0xffff && (op == (u32)~4 || op == 0x700B || op == 0x7010)) return 0; /* exclusive use is how the host behaves anyway */
    if (!opt_host(U(1), op, &l, &o)) { errno = ENOPROTOOPT; RETS(-1); }
    if (l == SOL_SOCKET && (o == SO_RCVTIMEO || o == SO_SNDTIMEO)) { u32 ms = *P(u32, 3); struct timeval t = {ms / 1000, (int)(ms % 1000) * 1000}; RETS(setsockopt(S(0), l, o, &t, sizeof t)); }
    if (l == SOL_SOCKET && o == SO_LINGER) { u16 *v = P(u16, 3); struct linger g = {v[0], v[1]}; RETS(setsockopt(S(0), l, o, &g, sizeof g)); }
    int v = 0;
    if (I(4) < 4) { memcpy(&v, P(void, 3), (size_t)I(4)); RETS(setsockopt(S(0), l, o, &v, sizeof v)); }
    RETS(setsockopt(S(0), l, o, P(void, 3), (socklen_t)I(4)));
}
API(getsockopt) {
    int l, o;
    if (!opt_host(U(1), U(2), &l, &o)) { errno = ENOPROTOOPT; RETS(-1); }
    if (l == SOL_SOCKET && (o == SO_RCVTIMEO || o == SO_SNDTIMEO)) {
        struct timeval t = {0};
        socklen_t n = sizeof t;
        int r = getsockopt(S(0), l, o, &t, &n);
        if (!r) { *P(u32, 3) = (u32)(t.tv_sec * 1000 + t.tv_usec / 1000); *P(i32, 4) = 4; }
        RETS(r);
    }
    if (l == SOL_SOCKET && o == SO_LINGER) {
        struct linger g = {0};
        socklen_t n = sizeof g;
        int r = getsockopt(S(0), l, o, &g, &n);
        if (!r) {
            u16 out[2] = {(u16)g.l_onoff, (u16)g.l_linger};
            i32 k = *P(i32, 4) < 4 ? *P(i32, 4) : 4;
            if (k > 0) memcpy(P(void, 3), out, (size_t)k);
            *P(i32, 4) = 4;
        }
        RETS(r);
    }
    u8 buf[256] = {0};
    i32 req = *P(i32, 4);
    socklen_t n = (req > 0 && req <= (i32)sizeof buf) ? (socklen_t)req : (socklen_t)sizeof(int);
    if (n < (socklen_t)sizeof(int)) n = (socklen_t)sizeof(int);
    int r = getsockopt(S(0), l, o, buf, &n);
    if (!r) {
        if (l == SOL_SOCKET && o == SO_ERROR && n >= 4) { int v = 0; memcpy(&v, buf, 4); if (v) { v = (int)wsa_of(v); memcpy(buf, &v, 4); } }
        i32 k = req < (i32)n ? req : (i32)n;
        if (k > 0) memcpy(P(void, 3), buf, (size_t)k);
        *P(i32, 4) = k > 0 ? k : 0;
    }
    RETS(r);
}
API(ioctlsocket) { u32 k = U(1); int v = (int)*P(u32, 2); if (k == 0x8004667E) { int f = fcntl(S(0), F_GETFL); RETS(fcntl(S(0), F_SETFL, v ? f | O_NONBLOCK : f & ~O_NONBLOCK)); } if (k == 0x4004667F) { int r = ioctl(S(0), FIONREAD, &v); *P(u32, 2) = (u32)v; RETS(r); } errno = EINVAL; RETS(-1); }
typedef struct WSet { u32 n, pad; u64 s[64]; } WSet;
API(__WSAFDIsSet) { WSet *w = P(WSet, 1); for (u32 i = 0; i < w->n; i++) if (w->s[i] == A(0)) return 1; return 0; }
API(select) {
    WSet *w[3] = {P(WSet, 1), P(WSet, 2), P(WSet, 3)};
    u32 tot = 0;
    for (int k = 0; k < 3; k++) if (w[k]) { if (w[k]->n > 65536) { set_err(c, 10022); return 0xffffffffu; } tot += w[k]->n; }
    struct pollfd stack_p[192];
    struct pollfd *p = tot <= 192 ? stack_p : need(malloc((size_t)tot * sizeof *p));
    u32 n = 0;
    i32 *tv = P(i32, 4);
    int ms = tv ? tv[0] * 1000 + (tv[1] + 999) / 1000 : -1;
    static const short ev[3] = {POLLIN, POLLOUT, POLLPRI};
    for (int k = 0; k < 3; k++) if (w[k]) for (u32 i = 0; i < w[k]->n; i++) p[n++] = (struct pollfd){sock_fd(w[k]->s[i]), ev[k], 0};
    for (u32 i = 0; i < n; i++) if (p[i].fd < 0) { if (p != stack_p) free(p); set_err(c, 10038); return 0xffffffffu; }
    if (!n && !tv) { if (p != stack_p) free(p); set_err(c, 10022); return 0xffffffffu; }
    int r;
    do r = poll(p, n, ms); while (r < 0 && errno == EINTR);
    if (r < 0) { int e = errno; if (p != stack_p) free(p); errno = e; RETS(-1); }
    u32 at = 0, total = 0;
    for (int k = 0; k < 3; k++) if (w[k]) {
        u32 o = 0, m = w[k]->n;
        for (u32 i = 0; i < m; i++, at++) {
            short v = p[at].revents;
            bool hit = k == 0 ? v & (POLLIN | POLLHUP | POLLERR) : k == 1 ? (v & POLLOUT) && !(v & POLLERR) : v & (POLLPRI | POLLERR);
            if (v & POLLNVAL) { if (p != stack_p) free(p); set_err(c, 10038); return 0xffffffffu; }
            if (hit) w[k]->s[o++] = SOCK0 + (u64)p[at].fd * 4;
        }
        w[k]->n = o; total += o;
    }
    if (p != stack_p) free(p);
    return total;
}
API(WSAPoll) {
    struct { u64 s; i16 ev, re; u32 pad; } *q = P(void, 0);
    u32 n = U(1);
    if (n > 4096) { set_err(c, 10022); return 0xffffffffu; }
    struct pollfd *p = need(calloc(n ? n : 1, sizeof *p));
    for (u32 i = 0; i < n; i++) p[i] = (struct pollfd){sock_fd(q[i].s), (short)((q[i].ev & 0x300 ? POLLIN : 0) | (q[i].ev & 0x10 ? POLLOUT : 0) | (q[i].ev & 0x400 ? POLLPRI : 0)), 0};
    int r;
    do r = poll(p, n, I(2)); while (r < 0 && errno == EINTR);
    for (u32 i = 0; i < n; i++) q[i].re = (i16)((p[i].revents & POLLIN ? q[i].ev & 0x300 : 0) | (p[i].revents & POLLOUT ? 0x10 : 0) | (p[i].revents & POLLERR ? 1 : 0) | (p[i].revents & POLLHUP ? 2 : 0) | (p[i].revents & POLLNVAL ? 4 : 0));
    free(p);
    RETS(r);
}
typedef struct WAddr { i32 flags, family, type, proto; u64 len, name, addr; struct WAddr *next; } WAddr;
static u64 addrinfo(Cpu *c, bool w) {
    WAddr *h = P(WAddr, 2), *first = NULL, **tail = &first;
    struct addrinfo hi = {0}, *r = NULL;
    if (h) {
        hi.ai_family = af_host((u32)h->family); hi.ai_socktype = h->type; hi.ai_protocol = h->proto;
        hi.ai_flags = (h->flags & 1 ? AI_PASSIVE : 0) | (h->flags & 2 ? AI_CANONNAME : 0) | (h->flags & 4 ? AI_NUMERICHOST : 0) | (h->flags & 8 ? AI_NUMERICSERV : 0) | (h->flags & 0x400 ? AI_ADDRCONFIG : 0);
    }
    int e = getaddrinfo(str_in(c, w, A(0)), str_in(c, w, A(1)), &hi, &r);
    if (e) { u32 v = e == EAI_AGAIN ? 11002 : e == EAI_FAMILY ? 10047 : e == EAI_SERVICE ? 10109 : 11001; set_err(c, v); return v; }
    for (struct addrinfo *a = r; a; a = a->ai_next) {
        if (a->ai_family != AF_INET && a->ai_family != AF_INET6) continue;
        WAddr *o = need(calloc(1, sizeof *o + sizeof(struct sockaddr_storage)));
        i32 n = sizeof(struct sockaddr_storage);
        struct sockaddr_storage s = {0};
        memcpy(&s, a->ai_addr, a->ai_addrlen);
        sa_out(&s, a->ai_addrlen, (u64)(o + 1), &n);
        *o = (WAddr){.flags = h ? h->flags : 0, .family = af_win(a->ai_family), .type = a->ai_socktype, .proto = a->ai_protocol, .len = a->ai_addrlen, .addr = (u64)(o + 1)};
        if (a->ai_canonname) o->name = w ? (u64)wide_dup(a->ai_canonname) : (u64)strdup(a->ai_canonname);
        *tail = o;
        tail = &o->next;
    }
    freeaddrinfo(r);
    *P(u64, 3) = (u64)first;
    return 0;
}
API(getaddrinfo) { return addrinfo(c, false); }
API(GetAddrInfoW) { return addrinfo(c, true); }
API(freeaddrinfo) { for (WAddr *a = P(WAddr, 0), *n; a; a = n) { n = a->next; free((void *)a->name); free(a); } return 0; }
ALIAS(FreeAddrInfoW, freeaddrinfo)
API(getnameinfo) { struct sockaddr_storage s; socklen_t l = sa_in(A(0), I(1), &s); u32 f = U(6); int e = getnameinfo((struct sockaddr *)&s, l, P(char, 2), U(3), P(char, 4), U(5), (f & 2 ? NI_NUMERICHOST : 0) | (f & 8 ? NI_NUMERICSERV : 0) | (f & 4 ? NI_NAMEREQD : 0) | (f & 16 ? NI_DGRAM : 0)); if (e) { set_err(c, 11001); return 11001; } return 0; }
API(gethostname) { RETS(gethostname(P(char, 0), U(1))); }
API(gethostbyname) { static _Thread_local struct { u64 name, alias; i16 type, len; u32 pad; u64 list; u64 l[2], none; u32 ip; } h; struct addrinfo hi = {.ai_family = AF_INET}, *r; if (getaddrinfo(P(char, 0), NULL, &hi, &r)) { set_err(c, 11001); return 0; } h.ip = ((struct sockaddr_in *)(void *)r->ai_addr)->sin_addr.s_addr; freeaddrinfo(r); h.name = A(0); h.none = 0; h.alias = (u64)&h.none; h.type = 2; h.len = 4; h.l[0] = (u64)&h.ip; h.l[1] = 0; h.list = (u64)h.l; return (u64)&h; }
API(inet_ntop) { char b[64]; if (!inet_ntop(af_host(U(0)), P(void, 1), b, sizeof b) || strlen(b) >= A(3)) { set_err(c, 10022); return 0; } strcpy(P(char, 2), b); return A(2); }
API(InetNtopW) { char b[64]; if (!inet_ntop(af_host(U(0)), P(void, 1), b, sizeof b) || strlen(b) >= A(3)) { set_err(c, 10022); return 0; } str_cut(true, A(2), U(3), b); return A(2); }
API(inet_pton) { return (u64)(i64)inet_pton(af_host(U(0)), P(char, 1), P(void, 2)); }
API(InetPtonW) { return (u64)(i64)inet_pton(af_host(U(0)), str_in(c, true, A(1)), P(void, 2)); }
API(inet_addr) { return (u32)inet_addr(P(char, 0)); }
API(inet_ntoa) { struct in_addr a = {.s_addr = U(0)}; char *t = crt(c)->text; inet_ntop(AF_INET, &a, t, 128); return (u64)t; }
API(htons) { return htons((u16)A(0)); }
API(htonl) { return htonl(U(0)); }
ALIAS(ntohs, htons) ALIAS(ntohl, htonl)
API(WSACreateEvent) { Obj *o = obj_new(T_EVENT); o->manual = true; return h_add(o); }
ALIAS(WSACloseEvent, CloseHandle) ALIAS(WSASetEvent, SetEvent) ALIAS(WSAResetEvent, ResetEvent) ALIAS(WSAWaitForMultipleEvents, WaitForMultipleObjectsEx)

/* ==== completion ports and overlapped socket calls ==== */
/* A call that cannot finish at once waits in g_pend; one helper thread polls for all of them. */
#define PENDING 0x103u
#define CANCELLED 0xC0000120u
typedef struct Packet { u64 key, ov, status; u32 n; struct Packet *next; } Packet;
typedef struct Port { pthread_mutex_t m; PsCond cv; Packet *first, *last; } Port;
typedef struct Tie { Port *port; Obj *port_obj; u64 key; bool quiet; } Tie; /* quiet: no packet for a call that finished at once */
static Tie g_ties[65536];                                     /* by host descriptor */
static pthread_mutex_t g_ties_mu = PTHREAD_MUTEX_INITIALIZER;
static void port_free(void *vp) {
    Port *p = vp;
    pthread_mutex_lock(&g_ties_mu);
    for (u32 i = 0; i < 65536; i++) if (g_ties[i].port == p) memset(&g_ties[i], 0, sizeof g_ties[i]);
    pthread_mutex_unlock(&g_ties_mu);
    pthread_mutex_lock(&p->m);
    for (Packet *k = p->first, *nx; k; k = nx) { nx = k->next; free(k); }
    p->first = p->last = NULL;
    pthread_mutex_unlock(&p->m);
    ps_cond_destroy(&p->cv);
    pthread_mutex_destroy(&p->m);
    free(p);
}
typedef struct WBuf { u32 n, pad; u64 p; } WBuf;
enum { OV_RECV, OV_SEND, OV_ACCEPT, OV_CONNECT, OV_PIPE_READ, OV_PIPE_WRITE, OV_PIPE_CONNECT, OV_ANON_READ, OV_ANON_WRITE };
typedef struct Pend {
    int kind, fd, flags, other;     /* other: the socket that AcceptEx fills, or the flags to restore after ConnectEx */
    u64 ov, addr, addrn;            /* where the sender's address goes, or AcceptEx' buffer and sizes */
    struct sockaddr_storage to; socklen_t ton;
    WBuf *b; u32 bn; u64 done;
    struct iovec *iov;
    Obj *pipe;
    struct Pend *next;
} Pend;
static Pend *g_pend;
static int g_wake[2] = {-1, -1};
static pthread_mutex_t g_pm = PTHREAD_MUTEX_INITIALIZER;
static u64 nt_of(u32 wsa) { return wsa ? 0xC0070000u | wsa : 0; }
static u32 win_of(u64 st) { return st == 0 ? 0 : (u32)st == CANCELLED ? 995 : ((u32)st & 0xFFFF0000u) == 0xC0070000u ? (u32)st & 0xffff : (u32)st == PENDING ? 996 : 31; }
static void port_post(Port *p, u64 key, u64 ov, u32 n, u64 st) {
    Packet *k = need(calloc(1, sizeof *k));
    *k = (Packet){.key = key, .ov = ov, .status = st, .n = n};
    pthread_mutex_lock(&p->m);
    if (p->last) p->last->next = k; else p->first = k;
    p->last = k;
    ps_cond_signal(&p->cv);
    pthread_mutex_unlock(&p->m);
}
static void ov_done(int fd, u64 ov, u64 st, u64 n, bool at_once) {
    u64 ev = ((u64 *)ov)[3];
    Tie t = {0};
    Obj *po = NULL;
    if (fd >= 0 && fd < 65536) {
        pthread_mutex_lock(&g_ties_mu);
        t = g_ties[fd];
        if (t.port_obj) {
            pthread_mutex_lock(&g_lock);
            if (t.port_obj->refs > 0) { t.port_obj->refs++; po = t.port_obj; }
            pthread_mutex_unlock(&g_lock);
        }
        pthread_mutex_unlock(&g_ties_mu);
    }
    ((u64 *)ov)[1] = n;
    __atomic_store_n((u64 *)ov, st, __ATOMIC_RELEASE);
    Obj *e = NULL;
    if (ev & ~1ull) { pthread_mutex_lock(&g_lock); e = h_raw(ev & ~1ull); if (e && e->type == T_EVENT) event_set(e, true); pthread_mutex_unlock(&g_lock); }
    if (po && t.port && !(ev & 1) && !(at_once && t.quiet)) port_post(t.port, t.key, ov, (u32)n, st);
    if (po) h_put(po);
    pthread_mutex_lock(&g_lock);
    wake_waiters();
    pthread_mutex_unlock(&g_lock);
}
static void pend_free(Pend *p) { free(p->iov); free(p->b); free(p); }
static bool pipe_step(Pend *p, u32 *err);
/* Goes as far as the socket allows. 1 finished, 0 has to wait; *err is a Winsock error. */
static bool pend_step(Pend *p, u32 *err) {
    if (p->pipe) return pipe_step(p, err);
    *err = 0;
    ssize_t r;
    if (p->kind == OV_ANON_READ || p->kind == OV_ANON_WRITE) {
        bool wr=p->kind==OV_ANON_WRITE;
        if (p->bn==p->done) return true;
        struct pollfd q={p->fd,wr?POLLOUT:POLLIN,0};
        if (poll(&q,1,0)<=0) return false;
        int fl=fcntl(p->fd,F_GETFL);
        if (fl<0 || fcntl(p->fd,F_SETFL,fl|O_NONBLOCK)<0) {*err=err_of(errno); return true;}
        r=wr?write(p->fd,(void *)(p->addr+p->done),p->bn-p->done):read(p->fd,(void *)p->addr,p->bn);
        int e=errno; fcntl(p->fd,F_SETFL,fl);
        if(r<0 && (e==EAGAIN || e==EINTR)) return false;
        if(r<=0){*err=r==0||e==EPIPE?E_PIPE:err_of(e);return true;}
        p->done+=r;return !wr || p->done==p->bn;
    }
    if (p->kind == OV_RECV || p->kind == OV_SEND) {
        int stype = SOCK_STREAM;
        socklen_t stl = sizeof stype;
        getsockopt(p->fd, SOL_SOCKET, SO_TYPE, &stype, &stl);
        u64 total_len = 0;
        for (u32 i = 0; i < p->bn; i++) total_len += p->b[i].n;
        if (p->kind == OV_RECV && total_len == 0 && stype == SOCK_STREAM) {
            struct pollfd q = {p->fd, POLLIN, 0};
            if (poll(&q, 1, 0) <= 0) return false;
            int soe = 0; socklen_t soel = sizeof soe;
            if (q.revents & POLLERR) { getsockopt(p->fd, SOL_SOCKET, SO_ERROR, &soe, &soel); if (soe) *err = wsa_of(soe); }
            return true;
        }
        for (;;) {
            struct iovec small[16], *v = p->iov ? p->iov : small;
            u64 skip = p->done;
            int n = 0;
            for (u32 i = 0; i < p->bn; i++) { if (skip >= p->b[i].n) { skip -= p->b[i].n; continue; } v[n++] = (struct iovec){(u8 *)p->b[i].p + skip, p->b[i].n - skip}; skip = 0; }
            struct sockaddr_storage from;
            struct msghdr h = {.msg_iov = v, .msg_iovlen = n};
            if (p->kind == OV_RECV) { h.msg_name = &from; h.msg_namelen = sizeof from; } else if (p->ton) { h.msg_name = &p->to; h.msg_namelen = p->ton; }
            if (p->kind == OV_SEND && !n) return true;
            r = p->kind == OV_RECV ? recvmsg(p->fd, &h, p->flags | MSG_DONTWAIT) : sendmsg(p->fd, &h, p->flags | MSG_DONTWAIT | NOSIG);
            if (r < 0 && errno == EINTR) continue;
            if (r < 0 && (errno == EAGAIN || errno == ENOBUFS)) return false;
            if (r < 0) { *err = wsa_of(errno); return true; }
            p->done += (u64)r;
            if (p->kind == OV_RECV) { if (p->addr) sa_out(&from, h.msg_namelen, p->addr, (i32 *)p->addrn); if (stype != SOCK_STREAM && (h.msg_flags & MSG_TRUNC)) *err = 10040; return true; }
            if (p->done >= total_len) return true;
        }
    }
    if (p->kind == OV_CONNECT) {
        int e = 0;
        socklen_t n = sizeof e;
        struct pollfd q = {p->fd, POLLOUT, 0};
        if (poll(&q, 1, 0) <= 0) return false;
        getsockopt(p->fd, SOL_SOCKET, SO_ERROR, &e, &n);
        fcntl(p->fd, F_SETFL, p->other);
        if (!e) sock_mark_conn(p->fd, true);
        *err = e ? wsa_of(e) : 0;
        return true;
    }
    struct pollfd q = {p->fd, POLLIN, 0};
    if (poll(&q, 1, 0) <= 0) return false;
    struct sockaddr_storage s;
    socklen_t l = sizeof s;
    int fd = accept(p->fd, (struct sockaddr *)&s, &l);
    if (fd < 0) { if (errno == EAGAIN || errno == EINTR || errno == ECONNABORTED) return false; *err = wsa_of(errno); return true; }
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    dup2(fd, p->other);
    close(fd);
    sock_mark_conn(p->other, true);
    fcntl(p->other, F_SETFD, FD_CLOEXEC);
    i32 a = (i32)p->addrn, b = (i32)(p->addrn >> 32);
    if (b) sa_out(&s, l, p->addr + (u64)a, &b);
    l = sizeof s;
    if (a && !getsockname(p->other, (struct sockaddr *)&s, &l)) sa_out(&s, l, p->addr, &a);
    return true;
}
static void *pend_main(void *u) {
    (void)u;
    struct pollfd *q = NULL;
    for (;;) {
        pthread_mutex_lock(&g_pm);
        nfds_t n = 1;
        for (Pend *p = g_pend; p; p = p->next) n++;
        q = need(realloc(q, n * sizeof *q));
        q[0] = (struct pollfd){g_wake[0], POLLIN, 0};
        nfds_t i = 1;
        for (Pend *p = g_pend; p; p = p->next) q[i++] = (struct pollfd){p->fd, p->kind == OV_SEND || p->kind == OV_CONNECT || p->kind == OV_PIPE_WRITE || p->kind == OV_ANON_WRITE ? POLLOUT : POLLIN, 0};
        pthread_mutex_unlock(&g_pm);
        if (poll(q, n, -1) < 0 && errno != EINTR) usleep(1000);
        if (q[0].revents) { char b[64]; while (read(g_wake[0], b, sizeof b) == sizeof b) {} }
        pthread_mutex_lock(&g_pm);
        for (Pend **p = &g_pend; *p;) {
            Pend *k = *p;
            u32 err;
            bool ready_ = false;
            short want = (k->kind == OV_SEND || k->kind == OV_CONNECT || k->kind == OV_PIPE_WRITE || k->kind == OV_ANON_WRITE) ? POLLOUT : POLLIN;
            for (i = 1; i < n; i++) if (q[i].fd == k->fd && (q[i].events & want) && (q[i].revents & (want | POLLERR | POLLHUP | POLLNVAL))) { ready_ = true; break; }
            if (k->pipe) for (Pend *e = g_pend; ready_ && e != k; e = e->next) if (e->pipe == k->pipe && e->kind == k->kind) ready_ = false; /* one after the other */
            if (!ready_ || !pend_step(k, &err)) { p = &k->next; continue; }
            for (p = &g_pend; *p != k;) p = &(*p)->next; /* the step may have ended calls before this one */
            *p = k->next;
            ov_done(k->fd, k->ov, nt_of(err), k->done, false);
            pend_free(k);
        }
        pthread_mutex_unlock(&g_pm);
    }
    return NULL;
}
static u64 pend_start(Cpu *c, Pend *k, u64 count) { /* takes k */
    static bool on;
    u32 err;
    u64 ov = k->ov;
    ((u64 *)ov)[0] = PENDING; ((u64 *)ov)[1] = 0;
    pthread_mutex_lock(&g_pm);
    bool wait = false;
    for (Pend *p = g_pend; p; p = p->next) wait |= p->fd == k->fd && p->kind == k->kind; /* calls finish in the order they were made */
    if (!wait && pend_step(k, &err)) {
        pthread_mutex_unlock(&g_pm);
        u64 n = k->done;
        int fd = k->fd;
        bool k_is_pipe = k->pipe != NULL;
        pend_free(k);
        if (err) { if (k_is_pipe) { ((u64 *)ov)[1] = n; if (count) *(u32 *)count = n; } ((u64 *)ov)[0] = nt_of(err); set_err(c, err); return 0xffffffffu; }
        if (count) *(u32 *)count = (u32)n;
        ov_done(fd, ov, 0, n, true);
        return 0;
    }
    if (!on) {
        pthread_t t;
        if (pipe(g_wake) || pthread_create(&t, NULL, pend_main, NULL)) ps_fatal(1, "cannot start the thread for overlapped calls");
        pthread_detach(t);
        for (int i = 0; i < 2; i++) { fcntl(g_wake[i], F_SETFD, FD_CLOEXEC); fcntl(g_wake[i], F_SETFL, O_NONBLOCK); }
        on = true;
    }
    Pend **t = &g_pend;
    while (*t) t = &(*t)->next;
    *t = k;
    (void)!write(g_wake[1], "", 1);
    pthread_mutex_unlock(&g_pm);
    set_err(c, 997);
    return 0xffffffffu;
}
static u32 pend_end_locked(int fd, u64 ov, u64 st) { /* with g_pm held; ov 0: every call on this socket */
    u32 n = 0;
    for (Pend **p = &g_pend; *p;) {
        Pend *k = *p;
        if (k->fd != fd || (ov && k->ov != ov)) { p = &k->next; continue; }
        *p = k->next;
        if (k->kind == OV_CONNECT) fcntl(fd, F_SETFL, k->other);
        ov_done(k->fd, k->ov, st, k->done, false);
        pend_free(k);
        n++;
    }
    if (n) (void)!write(g_wake[1], "", 1); /* the helper lets go of the descriptor */
    return n;
}
static u32 pend_end(int fd, u64 ov, u64 st) { pthread_mutex_lock(&g_pm); u32 n = pend_end_locked(fd, ov, st); pthread_mutex_unlock(&g_pm); return n; }
static u32 pend_cancel(int fd, u64 ov) { return pend_end(fd, ov, CANCELLED); }
static Pend *pend_new(int kind, int fd, u64 ov) { Pend *k = need(calloc(1, sizeof *k)); k->kind = kind; k->fd = fd; k->ov = ov; return k; }
static void pend_bufs(Pend *k, u64 b, u32 n) { k->bn = n; k->b = need(calloc(n ? n : 1, sizeof *k->b)); if (n) memcpy(k->b, (void *)b, n * sizeof *k->b); }
static u64 sock_io(Cpu *c, int kind, u32 flags, u64 count, u64 addr, u64 addrn, u64 ov) {
    /* Never split one datagram across multiple sendmsg/recvmsg calls.
     * Retain larger vectors for the life of the overlapped operation. */
    if (!U(2) || U(2) > IOV_MAX) { set_err(c,10022); return 0xffffffffu; }
    Pend *k = pend_new(kind, S(0), ov);
    if (U(2)>16 && !(k->iov = calloc(U(2),sizeof *k->iov))) {
        pend_free(k); set_err(c,10055); return 0xffffffffu;
    }
    pend_bufs(k, A(1), U(2));
    k->flags = msg_flags(flags);
    if (kind == OV_RECV) { k->addr = addr; k->addrn = addrn; } else if (addr) k->ton = sa_in(addr, (i32)addrn, &k->to);
    if (ov) return pend_start(c, k, count);
    /* Without an OVERLAPPED the call blocks, unless the socket was made non-blocking. */
    u32 err;
    bool block = !(fcntl(k->fd, F_GETFL) & O_NONBLOCK);
    while (!pend_step(k, &err)) {
        if (!block) { if (k->done) { err = 0; break; } err = 10035; break; }
        struct pollfd q = {k->fd, kind == OV_SEND ? POLLOUT : POLLIN, 0};
        struct timeval tv = {0};
        socklen_t n = sizeof tv;
        getsockopt(k->fd, SOL_SOCKET, kind == OV_SEND ? SO_SNDTIMEO : SO_RCVTIMEO, &tv, &n);
        int ms = tv.tv_sec || tv.tv_usec ? (int)(tv.tv_sec * 1000 + tv.tv_usec / 1000) : -1;
        if (!poll(&q, 1, ms)) { err = 10060; break; }
    }
    if (!err && count) *(u32 *)count = (u32)k->done;
    pend_free(k);
    if (err) { set_err(c, err); return 0xffffffffu; }
    return 0;
}
API(WSASend) { return sock_io(c, OV_SEND, U(4), A(3), 0, 0, A(5)); }
API(WSARecv) { return sock_io(c, OV_RECV, A(4) ? *P(u32, 4) : 0, A(3), 0, 0, A(5)); }
API(WSASendTo) { return sock_io(c, OV_SEND, U(4), A(3), A(5), A(6), A(7)); }
API(WSARecvFrom) { return sock_io(c, OV_RECV, A(4) ? *P(u32, 4) : 0, A(3), A(5), A(6), A(7)); }
API(AcceptEx) { Pend *k = pend_new(OV_ACCEPT, S(0), A(7)); k->other = S(1); k->addr = A(2) + U(3); k->addrn = U(4) | A(5) << 32; return pend_start(c, k, A(6)) == 0; }
API(GetAcceptExSockaddrs) { /* buffer, received, local size, remote size, local, its size, remote, its size */
    for (int i = 0; i < 2; i++) { u64 at = A(0) + U(1) + (i ? U(2) : 0); *P(u64, 4 + 2 * i) = at; *P(i32, 5 + 2 * i) = *(u16 *)at == 23 ? 28 : 16; }
    return 0;
}
API(ConnectEx) {
    struct sockaddr_storage s;
    socklen_t l = sa_in(A(1), I(2), &s);
    int fd = S(0), fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    if (connect(fd, (struct sockaddr *)&s, l) && errno != EINPROGRESS) { u32 e = wsa_of(errno); fcntl(fd, F_SETFL, fl); return fail(c, e); }
    Pend *k = pend_new(OV_CONNECT, fd, A(6));
    k->other = fl;
    return pend_start(c, k, A(5)) == 0;
}
API(DisconnectEx) { if (shutdown(S(0), SHUT_RDWR)) return fail(c, wsa_of(errno)); if (A(1)) ov_done(S(0), A(1), 0, 0, true); return 1; }
API(WSAIoctl) {
    static const struct { u32 g; const char *n; } ext[] = {{0x25a207b9, "ConnectEx"}, {0xb5367df1, "AcceptEx"}, {0xb5367df2, "GetAcceptExSockaddrs"}, {0x7fda2e11, "DisconnectEx"}, {0xb5367df0, "TransmitFile"}};
    u32 k = U(1);
    PUT(u32, 6, 0);
    if (k == 0xC8000006) for (size_t i = 0; i < sizeof ext / sizeof *ext; i++) if (*P(u32, 2) == ext[i].g) { *P(u64, 4) = ps_thunk(ext[i].n); PUT(u32, 6, 8); return 0; }
    if (k == 0x98000004 || k == 0x98000010 || k == 0x98000011 || k == 0x9800000C) return 0; /* tuning that the host does by itself */
    set_err(c, 10045);
    return 0xffffffffu;
}
CONST(WSAEnumProtocolsW, 0)
API(TransmitFile) { /* socket, file, bytes, bytes per send, overlapped, buffers, flags; done before it returns */
    HOBJ f = h_get(c, A(1), T_FILE);
    int s = S(0);
    u64 left = U(2) ? U(2) : ~0ull, sent = 0, ov = A(4), *tb = P(u64, 5);
    if (!f || s < 0) return fail(c, E_HANDLE);
    u8 *b = (u8 *)tmp(c, 65536);
    off_t at = ov ? (off_t)((u64 *)ov)[2] : -1;
    for (int part = 0; part < 3; part++) {
        const u8 *from = part == 1 ? b : tb ? (u8 *)tb[part ? 2 : 0] : NULL;
        i64 n = part == 1 ? 0 : tb && from ? (i64)(u32)tb[part ? 3 : 1] : 0;
        do {
            if (part == 1) { size_t w = left < 65536 ? (size_t)left : 65536; n = w ? (at >= 0 ? pread(f->fd, b, w, at) : read(f->fd, b, w)) : 0; if (n < 0) return fail_errno(c); if (at >= 0) at += n; left -= (u64)n; }
            for (i64 k = 0; k < n;) {
                ssize_t r = send(s, from + k, (size_t)(n - k), NOSIG);
                if (r < 0 && errno == EAGAIN) { struct pollfd q = {s, POLLOUT, 0}; poll(&q, 1, -1); continue; }
                if (r < 0 && errno != EINTR) return fail(c, wsa_of(errno));
                if (r > 0) { k += r; sent += (u64)r; }
            }
        } while (part == 1 && n > 0);
    }
    if (ov) ov_done(s, ov, 0, sent, true);
    return 1;
}
API(getservbyname) { static _Thread_local struct { u64 name, alias; i16 port; u16 pad[3]; u64 proto, none; } r; struct servent *e = getservbyname(P(char, 0), P(char, 1)); if (!e) { set_err(c, 11004); return 0; } r.name = A(0); r.none = 0; r.alias = (u64)&r.none; r.port = (i16)e->s_port; r.proto = A(1) ? A(1) : (u64)"tcp"; return (u64)&r; }
static u64 ov_result(Cpu *c, u64 ov, u64 n, u32 ms, bool timed_err) {
    u64 *st = (u64 *)ov;
    if (ms != 0) {
        u64 end = ms == 0xffffffffu ? ~0ull : now_ns() + ms * 1000000ull;
        pthread_mutex_lock(&g_lock);
        while ((u32)__atomic_load_n(st, __ATOMIC_ACQUIRE) == PENDING) {
            u64 t = now_ns();
            if (end != ~0ull && t >= end) { pthread_mutex_unlock(&g_lock); return fail(c, timed_err ? 258 : 996); }
            u64 left = end == ~0ull ? end : end-t;
            cond_wait_ns(&g_cond, &g_lock, left ? left : 1);
        }
        pthread_mutex_unlock(&g_lock);
    }
    u32 e = win_of(__atomic_load_n(st, __ATOMIC_ACQUIRE));
    if (n) *(u32 *)n = (u32)st[1];
    return e ? fail(c, e) : 1;
}
API(GetOverlappedResult) { return ov_result(c, A(1), A(2), I(3) ? 0xffffffffu : 0u, false); }
API(GetOverlappedResultEx) { return ov_result(c, A(1), A(2), U(3), true); }
API(WSAGetOverlappedResult) { PUT(u32, 4, 0); return ov_result(c, A(1), A(2), I(3) ? 0xffffffffu : 0u, false); }
#include "picosoft_fileio.inc"
static int io_fd(u64 h) { pthread_mutex_lock(&g_lock); Obj *o = is_sock(h) ? NULL : h_raw(h); int fd = o ? o->type==T_FILE ? o->fd : -1 : sock_fd(h); pthread_mutex_unlock(&g_lock); return fd; }
API(CancelIoEx) { int fd = io_fd(A(0)); return fd >= 0 && (pend_cancel(fd, A(1)) || disk_cancel(fd,A(1),false)) ? 1 : fail(c, E_NOTFOUND); }
API(CancelIo) { int fd = io_fd(A(0)); if (fd >= 0) { pend_cancel(fd,0); disk_cancel(fd,0,false); } return 1; }
API(closesocket) { int fd = S(0); if (fd < 0) { errno = ENOTSOCK; RETS(-1); } sock_mark_conn(fd, false); pend_cancel(fd, 0); if (fd < 65536) { pthread_mutex_lock(&g_ties_mu); memset(&g_ties[fd], 0, sizeof *g_ties); pthread_mutex_unlock(&g_ties_mu); } RETS(close(fd)); }
API(CreateIoCompletionPort) {
    HOBJ o = NULL;
    u64 h = A(1);
    if (!h) {
        Obj *po = obj_new(T_PORT);
        Port *p = need(calloc(1, sizeof *p));
        pthread_mutex_init(&p->m, NULL);
        ps_cond_init(&p->cv);
        po->data = p;
        h = h_add(po);
        o = h_get(c, h, T_PORT);
        if (!o) return 0;
    } else if (!(o = h_get(c, h, T_PORT))) return 0;
    if (A(0) == ~0ull) return h;
    HOBJ f = is_sock(A(0)) ? NULL : h_get(c, A(0), T_FILE);
    int fd = f ? f->fd : S(0);
    if (fd < 0 || fd >= 65536) return fail(c, E_HANDLE);
    pthread_mutex_lock(&g_ties_mu);
    if (g_ties[fd].port) { pthread_mutex_unlock(&g_ties_mu); return fail(c, E_PARAM); }
    g_ties[fd] = (Tie){.port = o->data, .port_obj = o, .key = A(2)};
    pthread_mutex_unlock(&g_ties_mu);
    return h;
}
API(SetFileCompletionNotificationModes) {
    HOBJ f = is_sock(A(0)) ? NULL : h_get(c, A(0), T_FILE);
    int fd = f ? f->fd : S(0);
    if (fd < 0 || fd >= 65536) return fail(c, E_HANDLE);
    pthread_mutex_lock(&g_ties_mu);
    g_ties[fd].quiet = U(1) & 1;
    pthread_mutex_unlock(&g_ties_mu);
    return 1;
}
API(PostQueuedCompletionStatus) { HOBJ o = h_get(c, A(0), T_PORT); if (!o) return 0; port_post(o->data, A(2), A(3), U(1), 0); return 1; }
static u32 port_take(Port *p, Packet *out, u32 cap, u32 ms) {
    u64 end = ms == 0xffffffff ? ~0ull : now_ns() + ms * 1000000ull;
    u32 n = 0;
    pthread_mutex_lock(&p->m);
    while (!p->first) { u64 t = now_ns(); if (end != ~0ull && t >= end) break; cond_wait_ns(&p->cv, &p->m, end == ~0ull ? end : end - t); }
    while (p->first && n < cap) { Packet *k = p->first; out[n++] = *k; p->first = k->next; if (!p->first) p->last = NULL; free(k); }
    pthread_mutex_unlock(&p->m);
    return n;
}
API(GetQueuedCompletionStatus) {
    HOBJ o = h_get(c, A(0), T_PORT);
    Packet k;
    *P(u64, 3) = 0;
    if (!o) return 0;
    if (!port_take(o->data, &k, 1, U(4))) return fail(c, 258);
    PUT(u32, 1, k.n); PUT(u64, 2, k.key); *P(u64, 3) = k.ov;
    u32 e = win_of(k.status);
    return e ? fail(c, e) : 1;
}
API(GetQueuedCompletionStatusEx) {
    HOBJ o = h_get(c, A(0), T_PORT);
    Packet k[128];
    u64 *e = P(u64, 1);
    PUT(u32, 3, 0);
    if (!o) return 0;
    u32 n = port_take(o->data, k, U(2) < 128 ? U(2) : 128, U(4));
    if (!n) return fail(c, 258);
    for (u32 i = 0; i < n; i++, e += 4) { e[0] = k[i].key; e[1] = k[i].ov; e[2] = k[i].status; e[3] = k[i].n; }
    PUT(u32, 3, n);
    return 1;
}

/* ==== hashing, symmetric crypto, certificates (crypt32) and SSPI (secur32) ==== */
static u64 sha_bs(int kind) { return kind > 32 ? 128 : 64; }
#ifdef __APPLE__
#include <CommonCrypto/CommonCrypto.h>
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
/* Legacy digests are needed for the Windows certificate properties. */
typedef struct Digest {
    int kind;
    union { CC_MD5_CTX md5; CC_SHA1_CTX sha1; CC_SHA256_CTX sha256; CC_SHA512_CTX sha512; } u;
} Digest;
typedef Digest Sha;
static void sha_init(Digest *s,int kind) {
    s->kind=kind;
    switch(kind) {
    case 16: CC_MD5_Init(&s->u.md5); break;
    case 20: CC_SHA1_Init(&s->u.sha1); break;
    case 32: CC_SHA256_Init(&s->u.sha256); break;
    case 48: CC_SHA384_Init(&s->u.sha512); break;
    case 64: CC_SHA512_Init(&s->u.sha512); break;
    }
}
static void sha_add(Digest *s,const u8 *p,u64 n) {
    while (n) {
        CC_LONG len=n>UINT32_MAX ? UINT32_MAX : (CC_LONG)n;
        switch(s->kind) {
        case 16: CC_MD5_Update(&s->u.md5,p,len); break;
        case 20: CC_SHA1_Update(&s->u.sha1,p,len); break;
        case 32: CC_SHA256_Update(&s->u.sha256,p,len); break;
        case 48: CC_SHA384_Update(&s->u.sha512,p,len); break;
        case 64: CC_SHA512_Update(&s->u.sha512,p,len); break;
        }
        p+=len; n-=len;
    }
}
static void sha_end(Digest *s,u8 *out) {
    switch(s->kind) {
    case 16: CC_MD5_Final(out,&s->u.md5); break;
    case 20: CC_SHA1_Final(out,&s->u.sha1); break;
    case 32: CC_SHA256_Final(out,&s->u.sha256); break;
    case 48: CC_SHA384_Final(out,&s->u.sha512); break;
    case 64: CC_SHA512_Final(out,&s->u.sha512); break;
    }
}
#pragma clang diagnostic pop
#else
typedef struct Digest {
    u64 h[8];
    u8 b[128];
    u64 n;
    int kind; /* 16=MD5, 20=SHA1, 32=SHA256, 48=SHA384, 64=SHA512 */
} Digest;
typedef Digest Sha;

static const u64 K512[80] = {
    0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe,
    0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65,
    0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5, 0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
    0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
    0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8, 0x19a4c116b8d2d0c8, 0x1e376c085141ab53,
    0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
    0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b, 0xca273eceea26619c, 0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6,
    0x113f9804bef90dae, 0x1b710b35131c471b, 0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
static u32 rr32(u32 x, u32 n) { return x >> n | x << (32 - n); }
static u32 rl32(u32 x, u32 n) { return x << n | x >> (32 - n); }
static u64 rr64(u64 x, u32 n) { return x >> n | x << (64 - n); }

static void md5_block(Digest *s) {
    static const u32 k[64] = {
        0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
        0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
        0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
        0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
        0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
        0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
        0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
        0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
    static const u8 sh[64] = {
        7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22, 5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
        4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23, 6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
    u32 m[16], a = (u32)s->h[0], b = (u32)s->h[1], c = (u32)s->h[2], d = (u32)s->h[3];
    memcpy(m, s->b, 64);
    for (int i = 0; i < 64; i++) {
        u32 f, g;
        if (i < 16) { f = (b & c) | (~b & d); g = (u32)i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (u32)((5 * i + 1) & 15); }
        else if (i < 48) { f = b ^ c ^ d; g = (u32)((3 * i + 5) & 15); }
        else { f = c ^ (b | ~d); g = (u32)((7 * i) & 15); }
        u32 t = d; d = c; c = b; b = b + rl32(a + f + k[i] + m[g], sh[i]); a = t;
    }
    s->h[0] = (u32)(s->h[0] + a); s->h[1] = (u32)(s->h[1] + b); s->h[2] = (u32)(s->h[2] + c); s->h[3] = (u32)(s->h[3] + d);
}

static void sha1_block(Digest *s) {
    u32 w[80], a = (u32)s->h[0], b = (u32)s->h[1], c = (u32)s->h[2], d = (u32)s->h[3], e = (u32)s->h[4];
    for (int i = 0; i < 16; i++) { u32 t; memcpy(&t, s->b + 4 * i, 4); w[i] = __builtin_bswap32(t); }
    for (int i = 16; i < 80; i++) w[i] = rl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++) {
        u32 f, k;
        if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
        else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
        else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        u32 t = rl32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rl32(b, 30); b = a; a = t;
    }
    s->h[0] = (u32)(s->h[0] + a); s->h[1] = (u32)(s->h[1] + b); s->h[2] = (u32)(s->h[2] + c); s->h[3] = (u32)(s->h[3] + d); s->h[4] = (u32)(s->h[4] + e);
}

static void sha_block(Digest *s) {
    if (s->kind == 16) { md5_block(s); return; }
    if (s->kind == 20) { sha1_block(s); return; }
    bool big = s->kind > 32;
    int rounds = big ? 80 : 64;
    u64 w[80], v[8];
    for (int i = 0; i < 16; i++) { if (big) { u64 t; memcpy(&t, s->b + 8 * i, 8); w[i] = __builtin_bswap64(t); } else { u32 t; memcpy(&t, s->b + 4 * i, 4); w[i] = __builtin_bswap32(t); } }
    for (int i = 16; i < rounds; i++) {
        u64 a = w[i - 15], b = w[i - 2];
        w[i] = big ? w[i - 16] + (rr64(a, 1) ^ rr64(a, 8) ^ a >> 7) + w[i - 7] + (rr64(b, 19) ^ rr64(b, 61) ^ b >> 6)
                   : (u32)(w[i - 16] + (rr32((u32)a, 7) ^ rr32((u32)a, 18) ^ (u32)a >> 3) + w[i - 7] + (rr32((u32)b, 17) ^ rr32((u32)b, 19) ^ (u32)b >> 10));
    }
    memcpy(v, s->h, 64);
    for (int i = 0; i < rounds; i++) {
        u64 e = v[4], a = v[0];
        u64 s1 = big ? rr64(e, 14) ^ rr64(e, 18) ^ rr64(e, 41) : rr32((u32)e, 6) ^ rr32((u32)e, 11) ^ rr32((u32)e, 25);
        u64 s0 = big ? rr64(a, 28) ^ rr64(a, 34) ^ rr64(a, 39) : rr32((u32)a, 2) ^ rr32((u32)a, 13) ^ rr32((u32)a, 22);
        u64 t1 = v[7] + s1 + ((e & v[5]) ^ (~e & v[6])) + (big ? K512[i] : K512[i] >> 32) + w[i], t2 = s0 + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 56);
        v[4] += t1; v[0] = t1 + t2;
        if (!big) { v[4] = (u32)v[4]; v[0] = (u32)v[0]; }
    }
    for (int i = 0; i < 8; i++) { s->h[i] += v[i]; if (!big) s->h[i] = (u32)s->h[i]; }
}


static void sha_init(Digest *s, int kind) {
    static const u64 iv[5][8] = {
        {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0, 0, 0, 0},
        {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0, 0, 0, 0},
        {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19},
        {0xcbbb9d5dc1059ed8, 0x629a292a367cd507, 0x9159015a3070dd17, 0x152fecd8f70e5939, 0x67332667ffc00b31, 0x8eb44a8768581511, 0xdb0c2e0d64f98fa7, 0x47b5481dbefa4fa4},
        {0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1, 0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179}};
    int idx = kind == 16 ? 0 : kind == 20 ? 1 : kind == 32 ? 2 : kind == 48 ? 3 : 4;
    memcpy(s->h, iv[idx], 64);
    s->n = 0; s->kind = kind;
}
static void sha_add(Digest *s, const u8 *p, u64 n) { u64 bs = sha_bs(s->kind); while (n) { u64 at = s->n % bs, k = bs - at < n ? bs - at : n; memcpy(s->b + at, p, k); s->n += k; p += k; n -= k; if (at + k == bs) sha_block(s); } }
static void sha_end(Digest *s, u8 *out) {
    u64 bs = sha_bs(s->kind), raw_bits = s->n * 8;
    u64 bits = s->kind == 16 ? raw_bits : __builtin_bswap64(raw_bits);
    u8 one = 0x80, z = 0;
    sha_add(s, &one, 1);
    while (s->n % bs != bs - (bs == 128 ? 16 : 8)) sha_add(s, &z, 1);
    if (bs == 128) { u64 high = 0; sha_add(s, (u8 *)&high, 8); }
    sha_add(s, (u8 *)&bits, 8);
    if (s->kind == 16) {
        for (int i = 0; i < 4; i++) { u32 t = (u32)s->h[i]; memcpy(out + 4 * i, &t, 4); }
    } else if (s->kind <= 32) {
        for (int i = 0; i < s->kind / 4; i++) { u32 t = __builtin_bswap32((u32)s->h[i]); memcpy(out + 4 * i, &t, 4); }
    } else {
        for (int i = 0; i < s->kind / 8; i++) { u64 t = __builtin_bswap64(s->h[i]); memcpy(out + 8 * i, &t, 8); }
    }
}
#endif
typedef struct Hash { Digest s, outer; bool mac; } Hash;
static void mac_init(Hash *h, const u8 *key, u32 n) {
    int kind = h->s.kind;
    u32 bs = (u32)sha_bs(kind);
    u8 k[128] = {0};
    if (n > bs) { Digest t; sha_init(&t, kind); sha_add(&t, key, n); sha_end(&t, k); } else if (n) memcpy(k, key, n);
    sha_init(&h->s, kind); sha_init(&h->outer, kind);
    for (u32 i = 0; i < bs; i++) k[i] ^= 0x36;
    sha_add(&h->s, k, bs);
    for (u32 i = 0; i < bs; i++) k[i] ^= 0x36 ^ 0x5c;
    sha_add(&h->outer, k, bs);
    h->mac = true;
}
static void hash_end(Hash *h, u8 *out) { sha_end(&h->s, out); if (h->mac) { sha_add(&h->outer, out, (u64)h->s.kind); sha_end(&h->outer, out); } }

/* ---- AES-128/192/256 + CBC + ECB + GCM (for Windows CNG BCrypt compatibility) ---- */
typedef struct AesKey { u8 raw[32]; int bits, mode; } AesKey;
/* Host crypto keeps both key-dependent operations and tag checks out of the emulator. */
static bool aes_run(AesKey *k, bool enc, const u8 *iv, u32 ivn, const u8 *aad, u32 an,
                    const u8 *in, u8 *out, u32 n, u8 *tag, u32 tn) {
#ifdef __APPLE__
    if (k->mode == 1) {
        typedef int (*OneShot)(int,const void *,size_t,const void *,size_t,const void *,size_t,const void *,size_t,void *,void *,size_t);
        OneShot run = (OneShot)dlsym(RTLD_DEFAULT,enc ? "CCCryptorGCMOneshotEncrypt" : "CCCryptorGCMOneshotDecrypt");
        return run && run(kCCAlgorithmAES,k->raw,k->bits/8,iv,ivn,aad,an,in,n,out,tag,tn)==0;
    }
    size_t used=0;
    return !CCCrypt(enc?kCCEncrypt:kCCDecrypt,kCCAlgorithmAES,k->mode==2?kCCOptionECBMode:0,
                    k->raw,k->bits/8,iv,in,n,out,n,&used) && used==n;
#else
    void *lib=ps_host_crypto();
    if (!lib || n>INT_MAX || an>INT_MAX || ivn>INT_MAX) return false;
    char method[40]; snprintf(method,sizeof method,"EVP_aes_%d_%s",k->bits,k->mode==1?"gcm":k->mode==2?"ecb":"cbc");
    void *(*cipher)(void)=dlsym(lib,method), *(*make)(void)=dlsym(lib,"EVP_CIPHER_CTX_new");
    void (*drop)(void *)=dlsym(lib,"EVP_CIPHER_CTX_free");
    int (*init)(void *,void *,void *,const u8 *,const u8 *,int)=dlsym(lib,"EVP_CipherInit_ex");
    int (*ctrl)(void *,int,int,void *)=dlsym(lib,"EVP_CIPHER_CTX_ctrl");
    int (*pad)(void *,int)=dlsym(lib,"EVP_CIPHER_CTX_set_padding");
    int (*update)(void *,u8 *,int *,const u8 *,int)=dlsym(lib,"EVP_CipherUpdate");
    int (*finish)(void *,u8 *,int *)=dlsym(lib,"EVP_CipherFinal_ex");
    if (!cipher || !make || !drop || !init || !ctrl || !pad || !update || !finish) return false;
    void *ctx=make(); int used=0,tail=0;
    bool ok=ctx && init(ctx,cipher(),NULL,NULL,NULL,enc)==1 && (!tag || ctrl(ctx,9,ivn,NULL)==1) &&
        init(ctx,NULL,NULL,k->raw,iv,enc)==1 && pad(ctx,0)==1 && (!an || update(ctx,NULL,&used,aad,an)==1) &&
        update(ctx,out,&used,in,n)==1 && (!tag || enc || ctrl(ctx,17,tn,tag)==1) &&
        finish(ctx,out+used,&tail)==1 && used+tail==(int)n && (!tag || !enc || ctrl(ctx,16,tn,tag)==1);
    if (ctx) drop(ctx);
    return ok;
#endif
}

enum { ST_HANDLE = 0xC0000008, ST_PARAM = 0xC000000D, ST_NOTFOUND = 0xC0000225, ST_SMALL = 0xC0000023, ST_NOTSUP = 0xC00000BB, ST_TAGFAIL = 0xC000A002 };
API(BCryptGenRandom) { if (A(1)) ps_random(P(void, 1), U(2)); return 0; }
API(SystemFunction036) { ps_random(P(void, 0), U(1)); return 1; }
API(ProcessPrng) { ps_random(P(void, 0), A(1)); return 1; }
CONST(CryptReleaseContext, 1)
AW(CryptAcquireContext) { PUT(u64, 0, 1); return 1; }
API(CryptGenRandom) { ps_random(P(void, 2), U(1)); return 1; }
API(BCryptOpenAlgorithmProvider) {
    char *n = str_in(c, true, A(1));
    if (!n || !A(0)) return ST_PARAM;
    int k = !strcasecmp(n, "MD5") ? 16 : !strcasecmp(n, "SHA1") ? 20 : !strcasecmp(n, "SHA256") ? 32 : !strcasecmp(n, "SHA384") ? 48 : !strcasecmp(n, "SHA512") ? 64 : !strcasecmp(n, "RNG") ? 1 : !strcasecmp(n, "AES") ? 0x100 : 0;
    if (!k) return ST_NOTFOUND;
    Obj *o = obj_new(T_ALG);
    o->max = k;
    o->count = k == 0x100 ? 0 : (i32)(U(3) & 8); /* for AES: chaining mode 0=CBC; for hash: HMAC flag */
    *P(u64, 0) = h_add(o);
    return 0;
}
API(BCryptCloseAlgorithmProvider) { return h_close(A(0)) ? 0 : ST_HANDLE; }
API(BCryptGetProperty) {
    HOBJ o = h_get(c, A(0), 0);
    char *n = str_in(c, true, A(1));
    if (!o || !n) return ST_HANDLE;
    if (!strcasecmp(n, "ChainingMode")) {
        int m = o->type == T_ALG ? o->count : o->type == T_BKEY ? ((AesKey *)o->data)->mode : 0;
        const char *s = m == 1 ? "ChainingModeGCM" : m == 2 ? "ChainingModeECB" : "ChainingModeCBC";
        u32 bytes = (u32)(strlen(s) + 1) * 2;
        PUT(u32, 4, bytes);
        if (A(2)) { if (U(3) < bytes) return ST_SMALL; str_out(true, A(2), U(3) / 2, s); }
        return 0;
    }
    if (!strcasecmp(n, "AuthTagLength")) {
        u32 v[3] = {12, 16, 1};
        PUT(u32, 4, 12);
        if (A(2)) { if (U(3) < 12) return ST_SMALL; memcpy(P(void, 2), v, 12); }
        return 0;
    }
    if (!strcasecmp(n, "KeyLengths")) {
        u32 v[3] = {128, 256, 64};
        PUT(u32, 4, 12);
        if (A(2)) { if (U(3) < 12) return ST_SMALL; memcpy(P(void, 2), v, 12); }
        return 0;
    }
    u32 v = 0;
    if (!strcasecmp(n, "ObjectLength")) v = 512;
    else if (!strcasecmp(n, "BlockLength")) v = 16;
    else if (!strcasecmp(n, "KeyLength") && o->type == T_BKEY) v = (u32)((AesKey *)o->data)->bits;
    else if (!strcasecmp(n, "HashDigestLength")) v = (u32)(o->type == T_ALG ? o->max : o->type == T_HASH ? ((Hash *)o->data)->s.kind : 0);
    else if (!strcasecmp(n, "HashBlockLength")) { u32 k = (u32)(o->type == T_ALG ? o->max : o->type == T_HASH ? ((Hash *)o->data)->s.kind : 0); v = k ? (u32)sha_bs((int)k) : 0; }
    if (!v) return ST_NOTSUP;
    PUT(u32, 4, 4);
    if (A(2)) { if (U(3) < 4) return ST_SMALL; *P(u32, 2) = v; }
    return 0;
}
API(BCryptSetProperty) {
    HOBJ o = h_get(c, A(0), 0);
    char *n = str_in(c, true, A(1));
    if (!o || !n || (o->type!=T_ALG && o->type!=T_BKEY)) return ST_HANDLE;
    if (!strcasecmp(n, "ChainingMode") && A(2)) {
        char *v = str_in(c, true, A(2));
        int m = !strcasecmp(v, "ChainingModeGCM") ? 1 : !strcasecmp(v, "ChainingModeECB") ? 2 : !strcasecmp(v, "ChainingModeCBC") ? 0 : -1;
        if (m < 0) return ST_NOTSUP;
        if (o->type == T_ALG) o->count = m;
        else if (o->type == T_BKEY) ((AesKey *)o->data)->mode = m;
        return 0;
    }
    return ST_NOTSUP;
}
API(BCryptCreateHash) { HOBJ a = h_get(c, A(0), T_ALG); if (!a || a->max < 16 || a->max > 64) return ST_HANDLE; Obj *o = obj_new(T_HASH); Hash *h = o->data = need(calloc(1, sizeof *h)); sha_init(&h->s, a->max); if (a->count) mac_init(h, P(u8, 4), U(5)); *P(u64, 1) = h_add(o); return 0; }
API(BCryptHashData) { HOBJ o = h_get(c, A(0), T_HASH); if (!o) return ST_HANDLE; sha_add(&((Hash *)o->data)->s, P(u8, 1), U(2)); return 0; }
API(BCryptFinishHash) { HOBJ o = h_get(c, A(0), T_HASH); if (!o) return ST_HANDLE; Hash *h = o->data; if (U(2) != (u32)h->s.kind) return ST_PARAM; hash_end(h, P(u8, 1)); return 0; }
API(BCryptDuplicateHash) { HOBJ o = h_get(c, A(0), T_HASH); if (!o) return ST_HANDLE; Obj *n = obj_new(T_HASH); n->data = need(malloc(sizeof(Hash))); memcpy(n->data, o->data, sizeof(Hash)); *P(u64, 1) = h_add(n); return 0; }
API(BCryptDestroyHash) { return h_close(A(0)) ? 0 : ST_HANDLE; }
API(BCryptHash) { HOBJ a = h_get(c, A(0), T_ALG); Hash h = {0}; if (!a || a->max < 16 || a->max > 64) return ST_HANDLE; if (U(6) != (u32)a->max) return ST_PARAM; sha_init(&h.s, a->max); if (a->count) mac_init(&h, P(u8, 1), U(2)); sha_add(&h.s, P(u8, 3), U(4)); hash_end(&h, P(u8, 5)); return 0; }
API(BCryptGenerateSymmetricKey) {
    HOBJ a = h_get(c, A(0), T_ALG);
    u32 klen = U(5);
    if (!a || a->max != 0x100) return ST_HANDLE;
    if (!A(1) || !A(4) || (klen != 16 && klen != 24 && klen != 32)) return ST_PARAM;
    Obj *o = obj_new(T_BKEY);
    AesKey *k = o->data = need(calloc(1, sizeof *k));
    k->bits=klen*8; k->mode=a->count; memcpy(k->raw,P(u8,4),klen);
    *P(u64, 1) = h_add(o);
    return 0;
}
API(BCryptDestroyKey) { return h_close(A(0)) ? 0 : ST_HANDLE; }
static u64 bcrypt_crypt(Cpu *c, bool enc) {
    HOBJ o = h_get(c, A(0), T_BKEY);
    if (!o) return ST_HANDLE;
    AesKey *k = o->data;
    const u8 *in = P(u8, 1); u32 in_len = U(2);
    u8 *pad_info = P(u8, 3), *iv = P(u8, 4); u32 iv_len = U(5);
    u8 *out = P(u8, 6); u32 out_len = U(7), flags = U(9);
    if (k->mode == 1) { /* AES-GCM */
        if (!pad_info) return ST_PARAM;
        u64 nonce_p, aad_p, tag_p; u32 nonce_n, aad_n, tag_n;
        memcpy(&nonce_p, pad_info + 8, 8); memcpy(&nonce_n, pad_info + 16, 4);
        memcpy(&aad_p, pad_info + 24, 8); memcpy(&aad_n, pad_info + 32, 4);
        memcpy(&tag_p, pad_info + 40, 8); memcpy(&tag_n, pad_info + 48, 4);
        if (!nonce_p || !nonce_n || !tag_p || tag_n < 12 || tag_n > 16 || (aad_n && !aad_p) || (in_len && !in)) return ST_PARAM;
        PUT(u32,8,in_len);
        if (!out && in_len) return 0;
        if (out_len < in_len) return ST_SMALL;
        u8 empty=0;
        if (!aes_run(k,enc,(u8 *)nonce_p,nonce_n,(u8 *)aad_p,aad_n,in?in:&empty,out?out:&empty,in_len,(u8 *)tag_p,tag_n)) {
            if (out) memset(out,0,in_len);
            return enc ? ST_PARAM : ST_TAGFAIL;
        }
        return 0;
    }
    bool pad=flags & 1;
    if ((in_len && !in) || (iv && iv_len<16) || (!enc && pad && !in_len) || (enc && pad && in_len>UINT32_MAX-16)) return ST_PARAM;
    u32 n=enc && pad ? (in_len/16+1)*16 : in_len;
    if (n%16) return ST_PARAM;
    PUT(u32,8,n);
    if (!out || !n) return 0;
    if (out_len<n && (!pad || enc)) return ST_SMALL;
    u8 *buf=need(malloc(n)), chain[16]={0};
    if (k->mode==0 && iv) memcpy(chain,iv,16);
    if (in_len) memcpy(buf,in,in_len);
    if (n>in_len) memset(buf+in_len,n-in_len,n-in_len);
    if (!aes_run(k,enc,chain,16,NULL,0,buf,buf,n,NULL,0)) { free(buf); return ST_NOTSUP; }
    u32 used=n;
    if (!enc && pad) {
        u8 v=buf[n-1], diff=0;
        for (u32 i=0;i<16;i++) diff |= (buf[n-1-i]^v) & -(i<v);
        if (diff || !v || v>16) { free(buf); return ST_PARAM; }
        used-=v; PUT(u32,8,used);
    }
    if (out_len<used) { free(buf); return ST_SMALL; }
    if (k->mode==0 && iv) memcpy(iv,(enc?buf:in)+n-16,16);
    memcpy(out,buf,used); free(buf); return 0;
}
API(BCryptEncrypt) { return bcrypt_crypt(c, true); }
API(BCryptDecrypt) { return bcrypt_crypt(c, false); }
API(BCryptDeriveKeyPBKDF2) {
    HOBJ a = h_get(c, A(0), T_ALG);
    if (!a || a->max < 16 || a->max > 64) return ST_HANDLE;
    const u8 *pw = P(u8, 1); u32 pwl = U(2);
    const u8 *salt = P(u8, 3); u32 sl = U(4);
    u64 iters = A(5);
    u8 *out = P(u8, 6); u32 outl = U(7);
    if (!iters || !out || !outl || (!pw && pwl) || (!salt && sl)) return ST_PARAM;
#ifdef __APPLE__
    int prf=a->max==20?kCCPRFHmacAlgSHA1:a->max==32?kCCPRFHmacAlgSHA256:a->max==48?kCCPRFHmacAlgSHA384:a->max==64?kCCPRFHmacAlgSHA512:0;
    if (prf && iters<=UINT32_MAX && pw && salt)
        return CCKeyDerivationPBKDF(kCCPBKDF2,(const char *)pw,pwl,salt,sl,prf,(u32)iters,out,outl) ? ST_PARAM : 0;
#endif
    int kind = a->max;
    u32 hlen = (u32)kind, done = 0;
    for (u32 blk = 1; done < outl; blk++) {
        u8 be[4] = {(u8)(blk >> 24), (u8)(blk >> 16), (u8)(blk >> 8), (u8)blk};
        u8 u[64], t[64];
        Hash h = {0};
        sha_init(&h.s, kind); mac_init(&h, pw, pwl);
        if (salt && sl) sha_add(&h.s, salt, sl);
        sha_add(&h.s, be, 4);
        hash_end(&h, u);
        memcpy(t, u, hlen);
        for (u64 it = 1; it < iters; it++) {
            Hash h2 = {0};
            sha_init(&h2.s, kind); mac_init(&h2, pw, pwl);
            sha_add(&h2.s, u, hlen);
            hash_end(&h2, u);
            for (u32 j = 0; j < hlen; j++) t[j] ^= u[j];
        }
        u32 take = outl - done < hlen ? outl - done : hlen;
        memcpy(out + done, t, take);
        done += take;
    }
    return 0;
}

/* ==== crypt32.dll: Windows Certificate Store & Chain Verification ==== */
typedef struct CryptBlob { u32 cb; u32 pad; u64 pb; } CryptBlob;
typedef struct CryptBitBlob { u32 cb; u32 pad; u64 pb; u32 unused; u32 pad2; } CryptBitBlob;
typedef struct CryptAlgId { u64 oid; CryptBlob params; } CryptAlgId;
typedef struct CertPubKeyInfo { CryptAlgId alg; CryptBitBlob key; } CertPubKeyInfo;
typedef struct WinCertInfo {
    u32 version; u32 pad0;
    CryptBlob serial;
    CryptAlgId sig_alg;
    CryptBlob issuer;
    u64 not_before;
    u64 not_after;
    CryptBlob subject;
    CertPubKeyInfo spki;
    CryptBitBlob issuer_uid;
    CryptBitBlob subject_uid;
    u32 ext_count; u32 pad1;
    u64 exts;
} WinCertInfo; /* 208 bytes */
typedef struct WinCertStore WinCertStore;
typedef struct WinCertContext {
    u32 encoding; u32 pad0;
    u8 *encoded;
    u32 len; u32 pad1;
    WinCertInfo *info;
    u64 store;
    /* internal */
    atomic_int refs;
    u8 sha1[20];
    u8 md5[16];
    WinCertInfo info_data;
    u8 *serial_le;
    char *friendly;
} WinCertContext;
struct WinCertStore {
    pthread_mutex_t mu;
    atomic_int refs;
    char name[64];
    bool is_root;
    WinCertContext **certs;
    size_t n, cap;
};
typedef struct WinTrustStatus { u32 err, info; } WinTrustStatus;
typedef struct WinChainElem {
    u32 size; u32 pad0;
    WinCertContext *cert;
    WinTrustStatus status;
    u64 rev_info, iss_usage, app_usage, ext_text;
} WinChainElem; /* 56 bytes */
typedef struct WinSimpleChain {
    u32 size;
    WinTrustStatus status;
    u32 count;
    WinChainElem **elems;
    u64 trust_list_info;
    u32 has_rev_fresh; u32 rev_fresh;
} WinSimpleChain; /* 40 bytes */
typedef struct WinChainContext {
    u32 size;
    WinTrustStatus status;
    u32 count;
    WinSimpleChain **chains;
    u32 lower_count; u32 pad0;
    u64 lower_chains;
    u32 has_rev_fresh; u32 rev_fresh;
    u32 flags; u8 chain_id[16]; u32 pad1;
    /* internal metadata after 72-byte CERT_CHAIN_CONTEXT */
    u32 win_err;
    i64 verify_time;
    u8 *leaf_der; size_t leaf_len;
    u8 **extra_ders; size_t *extra_lens; size_t extra_n;
} WinChainContext;

/* Process-local custom roots added to the ROOT store */
static pthread_mutex_t g_roots_mu = PTHREAD_MUTEX_INITIALIZER;
static u8 **g_custom_roots;
static size_t *g_custom_root_lens;
static size_t g_custom_root_n;

/* Minimal ASN.1 DER reader */
typedef struct Der { const u8 *p; size_t n; } Der;
static bool der_read(Der *in, u8 *tag, Der *val, Der *raw) {
    if (in->n < 2) return false;
    const u8 *start = in->p;
    u8 t = in->p[0];
    size_t pos = 1, len = in->p[pos++];
    if (len & 0x80) {
        size_t nb = len & 0x7f;
        if (!nb || nb > 4 || pos + nb > in->n) return false;
        len = 0;
        for (size_t i = 0; i < nb; i++) len = (len << 8) | in->p[pos++];
    }
    if (pos + len > in->n) return false;
    if (tag) *tag = t;
    if (val) { val->p = in->p + pos; val->n = len; }
    if (raw) { raw->p = start; raw->n = pos + len; }
    in->p += pos + len; in->n -= pos + len;
    return true;
}
static u64 der_time_to_ft(u8 tag, const u8 *p, size_t n) {
    char b[24];
    if (n >= sizeof b) return 0;
    memcpy(b, p, n); b[n] = 0;
    struct tm tm = {0};
    int yr = 0;
    if (tag == 0x17 && n >= 12) { /* UTCTime YYMMDDHHMMSSZ */
        yr = (b[0] - '0') * 10 + (b[1] - '0');
        yr += yr >= 50 ? 1900 : 2000;
        tm.tm_year = yr - 1900;
        tm.tm_mon = (b[2] - '0') * 10 + (b[3] - '0') - 1;
        tm.tm_mday = (b[4] - '0') * 10 + (b[5] - '0');
        tm.tm_hour = (b[6] - '0') * 10 + (b[7] - '0');
        tm.tm_min = (b[8] - '0') * 10 + (b[9] - '0');
        tm.tm_sec = (b[10] - '0') * 10 + (b[11] - '0');
    } else if (tag == 0x18 && n >= 14) { /* GeneralizedTime YYYYMMDDHHMMSSZ */
        yr = (b[0] - '0') * 1000 + (b[1] - '0') * 100 + (b[2] - '0') * 10 + (b[3] - '0');
        tm.tm_year = yr - 1900;
        tm.tm_mon = (b[4] - '0') * 10 + (b[5] - '0') - 1;
        tm.tm_mday = (b[6] - '0') * 10 + (b[7] - '0');
        tm.tm_hour = (b[8] - '0') * 10 + (b[9] - '0');
        tm.tm_min = (b[10] - '0') * 10 + (b[11] - '0');
        tm.tm_sec = (b[12] - '0') * 10 + (b[13] - '0');
    } else return 0;
    time_t sec = timegm(&tm);
    return (u64)((i64)sec * 10000000LL + EPOCH_DIFF);
}
static bool cert_parse_der(WinCertContext *ctx) {
    Der top = {ctx->encoded, ctx->len}, cert, tbs, fld, raw;
    u8 tag = 0;
    if (!der_read(&top, &tag, &cert, NULL) || tag != 0x30 || top.n) return false;
    if (!der_read(&cert, &tag, &tbs, NULL) || tag != 0x30) return false;
    if (tbs.n && tbs.p[0] == 0xA0) {
        Der vwrap, vint;
        if (der_read(&tbs, &tag, &vwrap, NULL) && der_read(&vwrap, &tag, &vint, NULL) && vint.n == 1)
            ctx->info_data.version = vint.p[0];
    }
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x02) return false; /* serial */
    if (fld.n) {
        ctx->serial_le = need(malloc(fld.n));
        for (size_t i = 0; i < fld.n; i++) ctx->serial_le[i] = fld.p[fld.n - 1 - i];
        ctx->info_data.serial.cb = (u32)fld.n;
        ctx->info_data.serial.pb = (u64)ctx->serial_le;
    }
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false; /* sig alg */
    if (!der_read(&tbs, &tag, &fld, &raw) || tag != 0x30) return false; /* issuer */
    ctx->info_data.issuer.cb = (u32)raw.n; ctx->info_data.issuer.pb = (u64)raw.p;
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false; /* validity */
    {
        Der nb, na; u8 t1 = 0, t2 = 0;
        if (der_read(&fld, &t1, &nb, NULL)) ctx->info_data.not_before = der_time_to_ft(t1, nb.p, nb.n);
        if (der_read(&fld, &t2, &na, NULL)) ctx->info_data.not_after = der_time_to_ft(t2, na.p, na.n);
    }
    if (!der_read(&tbs, &tag, &fld, &raw) || tag != 0x30) return false; /* subject */
    ctx->info_data.subject.cb = (u32)raw.n; ctx->info_data.subject.pb = (u64)raw.p;
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false;
    { /* SPKI */
        Der alg, bit;
        if (der_read(&fld, &tag, &alg, NULL) && der_read(&fld, &tag, &bit, NULL) && tag == 0x03 && bit.n >= 1) {
            ctx->info_data.spki.key.unused = bit.p[0];
            ctx->info_data.spki.key.cb = (u32)(bit.n - 1);
            ctx->info_data.spki.key.pb = (u64)(bit.p + 1);
        }
    }
    return ctx->info_data.spki.key.cb && der_read(&cert,&tag,&fld,NULL) && tag==0x30 &&
        der_read(&cert,&tag,&fld,NULL) && tag==3 && fld.n>1 && !cert.n;
}

static bool der_name_find(const u8 *der, size_t len, const u8 *oid_bytes, size_t oid_len, char *out, size_t cap) {
    Der top = {der, len}, seq, rdn, atv, oid, val;
    u8 tag = 0;
    if (!der_read(&top, &tag, &seq, NULL) || tag != 0x30) return false;
    while (seq.n) {
        if (!der_read(&seq, &tag, &rdn, NULL) || tag != 0x31) break;
        while (rdn.n) {
            if (!der_read(&rdn, &tag, &atv, NULL) || tag != 0x30) break;
            if (!der_read(&atv, &tag, &oid, NULL) || tag != 0x06) continue;
            if (!der_read(&atv, &tag, &val, NULL)) continue;
            if (oid.n == oid_len && !memcmp(oid.p, oid_bytes, oid_len)) {
                size_t k = val.n < cap - 1 ? val.n : cap - 1;
                memcpy(out, val.p, k); out[k] = 0;
                return true;
            }
        }
    }
    return false;
}

static void der_name_display(const u8 *der, size_t len, char *out, size_t cap) {
    static const u8 oid_cn[3] = {0x55, 0x04, 0x03};
    static const u8 oid_ou[3] = {0x55, 0x04, 0x0B};
    static const u8 oid_o[3]  = {0x55, 0x04, 0x0A};
    static const u8 oid_em[9] = {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x09, 0x01};
    out[0] = 0;
    if (der_name_find(der, len, oid_cn, 3, out, cap)) return;
    if (der_name_find(der, len, oid_o, 3, out, cap)) return;
    if (der_name_find(der, len, oid_ou, 3, out, cap)) return;
    der_name_find(der, len, oid_em, 9, out, cap);
}

_Static_assert(sizeof(WinCertInfo)==208 && sizeof(WinChainElem)==56 && offsetof(WinChainContext,win_err)==72, "crypt32 ABI");
static void cert_store_release(WinCertStore *st);
static void cert_ctx_free(WinCertContext *ctx) {
    if (!ctx) return;
    /* Every external context reference pins its store. The store's own
     * reference is the only one that doesn't, so deferred close cannot cycle. */
    WinCertStore *store=(WinCertStore *)ctx->store;
    if (atomic_fetch_sub(&ctx->refs, 1) > 1) { if (store) cert_store_release(store); return; }
    free(ctx->encoded);
    free(ctx->serial_le);
    free(ctx->friendly);
    free(ctx);
}
static WinCertContext *cert_ctx_dup(WinCertContext *ctx) {
    if (ctx) {
        if (ctx->store) atomic_fetch_add(&((WinCertStore *)ctx->store)->refs,1);
        atomic_fetch_add(&ctx->refs, 1);
    }
    return ctx;
}
static WinCertContext *cert_ctx_new(const u8 *der, size_t len, WinCertStore *st) {
    if (!der || !len) return NULL;
    WinCertContext *ctx = need(calloc(1, sizeof *ctx));
    ctx->encoding = 1; /* X509_ASN_ENCODING */
    ctx->encoded = need(malloc(len));
    memcpy(ctx->encoded, der, len);
    ctx->len = (u32)len;
    ctx->info = &ctx->info_data;
    if (st) { atomic_fetch_add(&st->refs, 1); ctx->store = (u64)st; }
    atomic_store(&ctx->refs, 1);
    Digest d1, d2;
    sha_init(&d1, 20); sha_add(&d1, der, len); sha_end(&d1, ctx->sha1);
    sha_init(&d2, 16); sha_add(&d2, der, len); sha_end(&d2, ctx->md5);
    if (!cert_parse_der(ctx)) { cert_ctx_free(ctx); return NULL; }
    return ctx;
}

static WinCertStore *cert_store_new(const char *name, bool is_root) {
    WinCertStore *st = need(calloc(1, sizeof *st));
    pthread_mutex_init(&st->mu, NULL);
    atomic_store(&st->refs, 1);
    if (name) snprintf(st->name, sizeof st->name, "%s", name);
    st->is_root = is_root;
    return st;
}
static void cert_store_release(WinCertStore *st) {
    if (!st) return;
    if (atomic_fetch_sub(&st->refs, 1) > 1) return;
    for (size_t i = 0; i < st->n; i++) {
        st->certs[i]->store = 0; /* break cycle without double release */
        cert_ctx_free(st->certs[i]);
    }
    free(st->certs);
    pthread_mutex_destroy(&st->mu);
    free(st);
}
static WinCertContext *cert_store_add_der(WinCertStore *st, const u8 *der, size_t len, u32 disp) {
    if (!st || !der || !len) return NULL;
    Digest d; u8 sha1[20];
    sha_init(&d, 20); sha_add(&d, der, len); sha_end(&d, sha1);
    pthread_mutex_lock(&st->mu);
    for (size_t i = 0; i < st->n; i++) {
        if (!memcmp(st->certs[i]->sha1, sha1, 20)) {
            WinCertContext *ex = st->certs[i];
            if (disp == 1) { pthread_mutex_unlock(&st->mu); return NULL; } /* CERT_STORE_ADD_NEW */
            if (disp == 2 || disp == 3 || disp == 6) { /* USE_EXISTING / REPLACE / NEWER */
                cert_ctx_dup(ex);
                pthread_mutex_unlock(&st->mu);
                return ex;
            }
        }
    }
    WinCertContext *ctx = cert_ctx_new(der, len, NULL);
    if (!ctx) { pthread_mutex_unlock(&st->mu); return NULL; }
    ctx->store = (u64)st; /* store owns this entry; released when store closes */
    if (st->n >= st->cap) { st->cap = st->cap ? st->cap * 2 : 16; st->certs = need(realloc(st->certs, st->cap * sizeof *st->certs)); }
    st->certs[st->n++] = ctx;
    WinCertContext *ret = cert_ctx_dup(ctx);
    pthread_mutex_unlock(&st->mu);
    if (st->is_root) {
        pthread_mutex_lock(&g_roots_mu);
        g_custom_roots = need(realloc(g_custom_roots, (g_custom_root_n + 1) * sizeof *g_custom_roots));
        g_custom_root_lens = need(realloc(g_custom_root_lens, (g_custom_root_n + 1) * sizeof *g_custom_root_lens));
        g_custom_roots[g_custom_root_n] = need(malloc(len));
        memcpy(g_custom_roots[g_custom_root_n], der, len);
        g_custom_root_lens[g_custom_root_n] = len;
        g_custom_root_n++;
        pthread_mutex_unlock(&g_roots_mu);
    }
    return ret;
}
static void root_cb(const u8 *der, size_t len, void *ctx) {
    WinCertStore *st = ctx;
    bool prev = st->is_root;
    st->is_root = false; /* system roots already trusted by host */
    WinCertContext *c = cert_store_add_der(st, der, len, 2);
    st->is_root = prev;
    if (c) cert_ctx_free(c);
}
static WinCertStore *cert_open_named_store(const char *name) {
    bool is_root = name && !strcasecmp(name, "ROOT");
    WinCertStore *st = cert_store_new(name ? name : "", is_root);
    if (is_root) {
        ps_host_root_certs(root_cb, st);
        pthread_mutex_lock(&g_roots_mu);
        for (size_t i = 0; i < g_custom_root_n; i++) {
            st->is_root = false;
            WinCertContext *cc = cert_store_add_der(st, g_custom_roots[i], g_custom_root_lens[i], 2);
            st->is_root = true;
            if (cc) cert_ctx_free(cc);
        }
        pthread_mutex_unlock(&g_roots_mu);
    }
    return st;
}

AW(CertOpenSystemStore) {
    char *name = str_in(c, W, A(1));
    if (!name || !*name) return fail(c, E_PARAM);
    return (u64)cert_open_named_store(name);
}
API(CertOpenStore) {
    u64 prov = A(0);
    u32 flags = U(3);
    u64 para = A(4);
    bool is_mem = (prov == 2 || prov == 11) || (prov >= 0x10000 && (!strcasecmp((const char *)prov, "Memory") || !strcasecmp((const char *)prov, "Collection")));
    bool is_sys_w = (prov == 10 || prov == 13) || (prov >= 0x10000 && !strcasecmp((const char *)prov, "System"));
    bool is_sys_a = (prov == 9 || prov == 12);
    (void)flags;
    if (is_mem) return (u64)cert_store_new("MEMORY", false);
    if (is_sys_w || is_sys_a) {
        char *name = para ? str_in(c, is_sys_w, para) : "MY";
        return (u64)cert_open_named_store(name);
    }
    return fail(c,E_UNSUP);
}
API(CertCloseStore) {
    WinCertStore *st = P(WinCertStore, 0);
    if (!st) return 1;
    cert_store_release(st);
    return 1;
}
API(CertCreateCertificateContext) {
    const u8 *der = P(u8, 1);
    u32 len = U(2);
    if (!der || !len) return fail(c, E_PARAM);
    WinCertContext *ctx = cert_ctx_new(der, len, NULL);
    return ctx ? (u64)ctx : fail(c,0x8009310bu);
}
API(CertDuplicateCertificateContext) { return (u64)cert_ctx_dup(P(WinCertContext, 0)); }
API(CertFreeCertificateContext) { cert_ctx_free(P(WinCertContext, 0)); return 1; }
API(CertAddCertificateContextToStore) {
    WinCertStore *st = P(WinCertStore, 0);
    WinCertContext *src = P(WinCertContext, 1);
    u32 disp = U(2);
    if (!st || !src) return fail(c, E_PARAM);
    WinCertContext *added = cert_store_add_der(st, src->encoded, src->len, disp);
    if (!added) return fail(c, 0x80092005u); /* CRYPT_E_EXISTS */
    if (A(3)) *P(u64, 3) = (u64)added;
    else cert_ctx_free(added);
    return 1;
}
API(CertAddEncodedCertificateToStore) {
    WinCertStore *st = P(WinCertStore, 0);
    const u8 *der = P(u8, 2);
    u32 len = U(3), disp = U(4);
    if (!st || !der || !len) return fail(c, E_PARAM);
    WinCertContext *added = cert_store_add_der(st, der, len, disp);
    if (!added) return fail(c, 0x80092005u);
    if (A(5)) *P(u64, 5) = (u64)added;
    else cert_ctx_free(added);
    return 1;
}
API(CertEnumCertificatesInStore) {
    WinCertStore *st = P(WinCertStore, 0);
    WinCertContext *prev = P(WinCertContext, 1);
    if (!st) { if (prev) cert_ctx_free(prev); return fail(c, E_HANDLE); }
    WinCertContext *next = NULL;
    pthread_mutex_lock(&st->mu);
    if (!prev) {
        if (st->n > 0) next = cert_ctx_dup(st->certs[0]);
    } else {
        for (size_t i = 0; i < st->n; i++) {
            if (st->certs[i] == prev) {
                if (i + 1 < st->n) next = cert_ctx_dup(st->certs[i + 1]);
                break;
            }
        }
    }
    pthread_mutex_unlock(&st->mu);
    if (prev) cert_ctx_free(prev);
    if (!next) set_err(c, 0x80092004u); /* CRYPT_E_NOT_FOUND */
    return (u64)next;
}
API(CertFindCertificateInStore) {
    WinCertStore *st = P(WinCertStore, 0);
    u32 find_type = U(3);
    u64 find_para = A(4);
    WinCertContext *prev = P(WinCertContext, 5);
    if (!st) { if (prev) cert_ctx_free(prev); return fail(c, E_HANDLE); }
    u32 compare = find_type >> 16;
    WinCertContext *found = NULL;
    pthread_mutex_lock(&st->mu);
    size_t start = 0;
    if (prev) {
        start = st->n;
        for (size_t i = 0; i < st->n; i++) {
            if (st->certs[i] == prev) { start = i + 1; break; }
        }
    }
    for (size_t i = start; i < st->n; i++) {
        WinCertContext *cc = st->certs[i];
        bool hit = false;
        if (compare == 0) hit = true; /* CERT_FIND_ANY */
        else if (compare == 1 && find_para) { /* SHA1 hash */
            CryptBlob *b = (CryptBlob *)find_para;
            hit = b->cb == 20 && b->pb && !memcmp(cc->sha1, (const u8 *)b->pb, 20);
        } else if (compare == 4 && find_para) { /* MD5 hash */
            CryptBlob *b = (CryptBlob *)find_para;
            hit = b->cb == 16 && b->pb && !memcmp(cc->md5, (const u8 *)b->pb, 16);
        } else if ((compare == 7 || compare == 8) && find_para) { /* SUBJECT_STR / ISSUER_STR */
            bool issuer = (find_type & 0xFFFF) == 4;
            char *needle = str_in(c, compare == 8, find_para);
            char hay[512];
            CryptBlob *nb = issuer ? &cc->info_data.issuer : &cc->info_data.subject;
            der_name_display((const u8 *)nb->pb, nb->cb, hay, sizeof hay);
            hit = needle && strcasestr(hay, needle) != NULL;
        } else if (compare == 2 && find_para) { /* NAME blob */
            CryptBlob *b = (CryptBlob *)find_para;
            bool issuer = (find_type & 0xFFFF) == 4;
            CryptBlob *nb = issuer ? &cc->info_data.issuer : &cc->info_data.subject;
            hit = b->cb == nb->cb && b->pb && nb->pb && !memcmp((const u8 *)b->pb, (const u8 *)nb->pb, b->cb);
        } else if (compare == 11 && find_para) { /* CERT_FIND_SUBJECT_CERT */
            WinCertInfo *ci = (WinCertInfo *)find_para;
            if (ci->issuer.cb == cc->info_data.issuer.cb && ci->issuer.pb && cc->info_data.issuer.pb &&
                !memcmp((const u8 *)ci->issuer.pb, (const u8 *)cc->info_data.issuer.pb, ci->issuer.cb) &&
                ci->serial.pb && cc->info_data.serial.pb) {
                size_t an = ci->serial.cb, bn = cc->info_data.serial.cb;
                const u8 *ap = (const u8 *)ci->serial.pb, *bp = (const u8 *)cc->info_data.serial.pb;
                while (an > 1 && ap[an - 1] == 0) an--;
                while (bn > 1 && bp[bn - 1] == 0) bn--;
                hit = an == bn && !memcmp(ap, bp, an);
            }
        } else if (compare == 13 && find_para) { /* EXISTING */
            WinCertContext *ex = (WinCertContext *)find_para;
            hit = !memcmp(cc->sha1, ex->sha1, 20);
        }
        if (hit) { found = cert_ctx_dup(cc); break; }
    }
    pthread_mutex_unlock(&st->mu);
    if (prev) cert_ctx_free(prev);
    if (!found) set_err(c, 0x80092004u);
    return (u64)found;
}
AW(CertGetNameString) {
    WinCertContext *ctx = P(WinCertContext, 0);
    u32 type = U(1), flags = U(2);
    u64 out = A(4); u32 cap = U(5);
    if (!ctx) return 0;
    bool issuer = (flags & 1) != 0; /* CERT_NAME_ISSUER_FLAG */
    CryptBlob *nb = issuer ? &ctx->info_data.issuer : &ctx->info_data.subject;
    char buf[512] = "";
    if (type == 5 && ctx->friendly) snprintf(buf, sizeof buf, "%s", ctx->friendly);
    else if (nb->pb && nb->cb) der_name_display((const u8 *)nb->pb, nb->cb, buf, sizeof buf);
    u32 need_u = str_units(W, buf);
    if (!out || !cap) return need_u;
    str_cut(W,out,cap,buf); return need_u < cap ? need_u : cap;
}
API(CertGetCertificateContextProperty) {
    WinCertContext *ctx = P(WinCertContext, 0);
    u32 prop = U(1);
    u8 *out = P(u8, 2);
    u32 *len = P(u32, 3);
    if (!ctx || !len) return fail(c, E_PARAM);
    if (prop == 3) { /* CERT_SHA1_HASH_PROP_ID */
        if (!out) { *len = 20; return 1; }
        if (*len < 20) { *len = 20; return fail(c, E_MORE); }
        memcpy(out, ctx->sha1, 20); *len = 20; return 1;
    }
    if (prop == 4) { /* CERT_MD5_HASH_PROP_ID */
        if (!out) { *len = 16; return 1; }
        if (*len < 16) { *len = 16; return fail(c, E_MORE); }
        memcpy(out, ctx->md5, 16); *len = 16; return 1;
    }
    return fail(c, 0x80092004u);
}
static i64 ft_to_unix(u64 ft) { return ft ? ((i64)ft - EPOCH_DIFF) / 10000000LL : 0; }
static u32 win_err_to_trust_status(u32 we) {
    if (!we) return 0;
    if (we == 0x800B0101u) return 0x00000001u; /* CERT_TRUST_IS_NOT_TIME_VALID */
    if (we == 0x800B010Cu) return 0x00000004u; /* CERT_TRUST_IS_REVOKED */
    if (we == 0x800B0109u) return 0x00000020u; /* CERT_TRUST_IS_UNTRUSTED_ROOT */
    if (we == 0x800B010Fu) return 0x00000100u; /* CERT_TRUST_IS_NOT_VALID_FOR_USAGE */
    return 0x00010000u; /* CERT_TRUST_IS_PARTIAL_CHAIN */
}
API(CertGetCertificateChain) {
    WinCertContext *leaf = P(WinCertContext, 1);
    u64 *p_time = P(u64, 2);
    WinCertStore *extra = P(WinCertStore, 3);
    u64 *pp_chain = P(u64, 7);
    if (!leaf || !pp_chain) return fail(c, E_PARAM);
    i64 vtime = p_time && *p_time ? ft_to_unix(*p_time) : 0;

    /* Snapshot extra certs and custom roots */
    u8 **ed = NULL; size_t *el = NULL; size_t en = 0;
    if (extra) {
        pthread_mutex_lock(&extra->mu);
        if (extra->n) {
            ed = need(malloc(extra->n * sizeof *ed));
            el = need(malloc(extra->n * sizeof *el));
            for (size_t i = 0; i < extra->n; i++) {
                ed[en] = need(malloc(extra->certs[i]->len));
                memcpy(ed[en], extra->certs[i]->encoded, extra->certs[i]->len);
                el[en] = extra->certs[i]->len;
                en++;
            }
        }
        pthread_mutex_unlock(&extra->mu);
    }
    u8 **ad = NULL; size_t *al = NULL; size_t an = 0;
    pthread_mutex_lock(&g_roots_mu);
    if (g_custom_root_n) {
        ad = need(malloc(g_custom_root_n * sizeof *ad));
        al = need(malloc(g_custom_root_n * sizeof *al));
        for (size_t i = 0; i < g_custom_root_n; i++) {
            ad[an] = need(malloc(g_custom_root_lens[i]));
            memcpy(ad[an], g_custom_roots[i], g_custom_root_lens[i]);
            al[an] = g_custom_root_lens[i];
            an++;
        }
    }
    pthread_mutex_unlock(&g_roots_mu);

    PsChainOut out;
    ps_host_verify_chain(leaf->encoded, leaf->len, (const u8 *const *)ed, el, en, (const u8 *const *)ad, al, an, NULL, vtime, &out);
    for (size_t i = 0; i < an; i++) free(ad[i]);
    free(ad); free(al);

    WinChainContext *cc = need(calloc(1, sizeof *cc));
    cc->size = 72;
    cc->win_err = out.win_err;
    cc->status.err = win_err_to_trust_status(out.win_err);
    cc->verify_time = vtime;
    cc->leaf_der = need(malloc(leaf->len));
    memcpy(cc->leaf_der, leaf->encoded, leaf->len);
    cc->leaf_len = leaf->len;
    cc->extra_ders = ed; cc->extra_lens = el; cc->extra_n = en;

    WinSimpleChain *sc = need(calloc(1, sizeof *sc));
    sc->size = 40;
    sc->status = cc->status;
    sc->count = (u32)out.n;
    sc->elems = need(calloc(out.n ? out.n : 1, sizeof *sc->elems));
    for (size_t i = 0; i < out.n; i++) {
        WinChainElem *el_ctx = need(calloc(1, sizeof *el_ctx));
        el_ctx->size = 56;
        el_ctx->cert = cert_ctx_new(out.ders[i], out.lens[i], NULL);
        if (i == out.n - 1) el_ctx->status.info = 0x00000008u; /* CERT_TRUST_IS_SELF_SIGNED */
        sc->elems[i] = el_ctx;
    }
    cc->count = 1;
    cc->chains = need(malloc(sizeof *cc->chains));
    cc->chains[0] = sc;
    ps_host_chain_free(&out);
    *pp_chain = (u64)cc;
    return 1;
}
API(CertFreeCertificateChain) {
    WinChainContext *cc = P(WinChainContext, 0);
    if (!cc) return 0;
    for (u32 i = 0; i < cc->count; i++) {
        WinSimpleChain *sc = cc->chains[i];
        if (!sc) continue;
        for (u32 j = 0; j < sc->count; j++) {
            if (sc->elems[j]) { cert_ctx_free(sc->elems[j]->cert); free(sc->elems[j]); }
        }
        free(sc->elems);
        free(sc);
    }
    free(cc->chains);
    free(cc->leaf_der);
    for (size_t i = 0; i < cc->extra_n; i++) free(cc->extra_ders[i]);
    free(cc->extra_ders); free(cc->extra_lens);
    free(cc);
    return 0;
}
API(CertVerifyCertificateChainPolicy) {
    u64 oid = A(0);
    WinChainContext *cc = P(WinChainContext, 1);
    u8 *para = P(u8, 2);
    u8 *status = P(u8, 3);
    if (!cc || !status) return fail(c, E_PARAM);
    u32 flags = para ? *(u32 *)(para + 4) : 0;
    u64 extra_p = para ? *(u64 *)(para + 8) : 0;
    u32 dw_err = cc->win_err;

    if (oid == 4 && extra_p) { /* CERT_CHAIN_POLICY_SSL */
        u32 fdw_checks = *(u32 *)(extra_p + 8);
        u64 host_w = *(u64 *)(extra_p + 16);
        char *host = host_w ? str_in(c, true, host_w) : NULL;
        u8 **ad = NULL; size_t *al = NULL; size_t an = 0;
        pthread_mutex_lock(&g_roots_mu);
        if (g_custom_root_n) {
            ad = need(malloc(g_custom_root_n * sizeof *ad));
            al = need(malloc(g_custom_root_n * sizeof *al));
            for (size_t i = 0; i < g_custom_root_n; i++) {
                ad[an] = need(malloc(g_custom_root_lens[i]));
                memcpy(ad[an], g_custom_roots[i], g_custom_root_lens[i]);
                al[an] = g_custom_root_lens[i];
                an++;
            }
        }
        pthread_mutex_unlock(&g_roots_mu);
        PsChainOut out;
        ps_host_verify_chain(cc->leaf_der, cc->leaf_len, (const u8 *const *)cc->extra_ders, cc->extra_lens, cc->extra_n,
                             (const u8 *const *)ad, al, an, host, cc->verify_time, &out);
        dw_err = out.win_err;
        ps_host_chain_free(&out);
        for (size_t i = 0; i < an; i++) free(ad[i]);
        free(ad); free(al);
        if ((fdw_checks & 0x1000) && dw_err == 0x800B010Fu) dw_err = 0;
        if ((fdw_checks & 0x2000) && dw_err == 0x800B0101u) dw_err = 0;
        if ((fdw_checks & 0x0100) && dw_err == 0x800B0109u) dw_err = 0;
    }
    if ((flags & 0x00000001u) && dw_err == 0x800B0101u) dw_err = 0; /* IGNORE_NOT_TIME_VALID */
    if ((flags & 0x00000010u) && dw_err == 0x800B0109u) dw_err = 0; /* ALLOW_UNKNOWN_CA */
    u32 zero = 0, neg1 = UINT32_MAX;
    memcpy(status + 4, &dw_err, 4);
    memcpy(status + 8, dw_err ? &zero : &neg1, 4);
    memcpy(status + 12, dw_err ? &zero : &neg1, 4);
    memset(status + 16, 0, 8);
    return 1;
}
API(CryptDecodeObjectEx) {
    u64 kind=A(1); u32 *size=P(u32,7); u8 tag;
    Der in={P(u8,2),U(3)}, val;
    if (!size || !in.p || !der_read(&in,&tag,&val,NULL) || in.n) return fail(c,E_PARAM);
    /* X509_OCTET_STRING, X509_BITS, X509_INTEGER and X509_MULTI_BYTE_INTEGER. */
    bool bits=kind==26, integer=kind==27, big=kind==28;
    if (kind!=25 && !bits && !integer && !big) return fail(c,E_UNSUP);
    if (tag!=(bits?3:integer||big?2:4) || (bits && !val.n) || (integer && (!val.n || val.n>4))) return fail(c,E_PARAM);
    u32 header=bits?sizeof(CryptBitBlob):sizeof(CryptBlob), n=val.n-bits;
    u32 need_n=integer?4:header+n, room=*size; *size=need_n;
    if (!A(6)) return 1;
    u8 *dst=P(u8,6);
    if (U(4)&0x8000) { dst=need(calloc(1,need_n)); *P(u8 *,6)=dst; }
    else if (room<need_n) return fail(c,E_MORE);
    if (integer) {
        u32 v=val.p[0]&128 ? ~0u : 0;
        for (u32 i=0;i<n;i++) v=(v<<8)|val.p[i];
        memcpy(dst,&v,4);
    } else {
        CryptBlob *b=(CryptBlob *)dst; b->cb=n; b->pb=(u64)(dst+header);
        if (bits) ((CryptBitBlob *)dst)->unused=val.p[0];
        if (big) for (u32 i=0;i<n;i++) dst[header+i]=val.p[n-i-1];
        else memcpy(dst+header,val.p+bits,n);
    }
    return 1;
}
typedef struct WinCryptMsg WinCryptMsg;
static bool wintrust_query_pkcs7_file(const u8 *data, size_t len, u32 expected_content, u32 *out_content_type, WinCertStore **out_store, WinCryptMsg **out_msg);
API(CryptQueryObject) {
    u32 obj_type = U(0);
    const void *obj = P(void, 1);
    u32 expected_content = U(2);
    u32 enc_type = 0x10001u, content_type = 1, fmt_type = 1;
    if (!obj) return fail(c, E_PARAM);
    u8 *data = NULL; size_t len = 0;
    if (obj_type == 2) { /* CERT_QUERY_OBJECT_BLOB */
        const CryptBlob *b = obj;
        if (!b->pb || !b->cb) return fail(c, E_PARAM);
        data = need(malloc(b->cb));
        memcpy(data, (const u8 *)b->pb, b->cb);
        len = b->cb;
    } else if (obj_type == 1) { /* CERT_QUERY_OBJECT_FILE */
        char *hp = host_path(c, str_in(c, true, (u64)obj));
        FILE *f = hp ? fopen(hp, "rb") : NULL;
        if (!f) return fail(c, E_NOFILE);
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > (256 << 20)) { fclose(f); return fail(c, E_PARAM); }
        data = need(malloc((size_t)sz));
        len = fread(data, 1, (size_t)sz, f);
        fclose(f);
    } else return fail(c, E_PARAM);
    if (expected_content & 0x500u) {
        u32 p7_ctype = 0; WinCertStore *p7_st = NULL; WinCryptMsg *p7_msg = NULL;
        if (wintrust_query_pkcs7_file(data, len, expected_content, &p7_ctype, A(8) ? &p7_st : NULL, A(9) ? &p7_msg : NULL)) {
            free(data);
            PUT(u32, 5, enc_type); PUT(u32, 6, p7_ctype); PUT(u32, 7, fmt_type);
            if (A(8)) *P(u64, 8) = (u64)p7_st;
            if (A(9)) *P(u64, 9) = (u64)p7_msg;
            if (A(10)) *P(u64, 10) = 0;
            return 1;
        }
    }
    WinCertContext *ctx = cert_ctx_new(data, len, NULL);
    free(data);
    if (!ctx) return fail(c, 0x80092009u);
    PUT(u32, 5, enc_type); PUT(u32, 6, content_type); PUT(u32, 7, fmt_type);
    if (A(8)) { WinCertStore *st = cert_store_new("QUERY", false); WinCertContext *t = cert_store_add_der(st, ctx->encoded, ctx->len, 2); if (t) cert_ctx_free(t); *P(u64, 8) = (u64)st; }
    PUT(u64, 9, 0);
    if (A(10)) *P(u64, 10) = (u64)ctx;
    else cert_ctx_free(ctx);
    return 1;
}
API(PFXImportCertStore) {
    /* Never report a successful private-key import when no keys were imported. */
    return fail(c,A(0)?E_UNSUP:E_PARAM);
}
AW(CryptStringToBinary) {
    if (!A(0)) return fail(c,E_PARAM);
    char *s = U(1) ? str_n(c,W,A(0),U(1)) : str_in(c,W,A(0));
    u32 slen = (u32)strlen(s), flags = U(2);
    u8 *out = P(u8, 3); u32 *olen = P(u32, 4);
    if (!s || !olen) return fail(c, E_PARAM);
    u8 *buf = need(malloc((size_t)slen + 4));
    u32 n = 0;
    if ((flags & 0x0f) == 4 || (flags & 0x0f) == 10 || (flags & 0x0f) == 11) { /* HEX */
        int hi = -1;
        for (u32 i = 0; i < slen; i++) {
            int ch = s[i], v = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
            if (v < 0) continue;
            if (hi < 0) hi = v; else { buf[n++] = (u8)((hi << 4) | v); hi = -1; }
        }
    } else { /* BASE64 (with optional PEM header) */
        const char *p = s, *end = s + slen;
        const char *hdr = strstr(p, "-----BEGIN ");
        if (hdr) { const char *nl = strchr(hdr, '\n'); if (nl) p = nl + 1; }
        const char *ftr = strstr(p, "-----END ");
        if (ftr && ftr < end) end = ftr;
        u32 acc = 0; int bits = 0;
        for (; p < end; p++) {
            int ch = (u8)*p;
            int v = ch >= 'A' && ch <= 'Z' ? ch - 'A' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 26 : ch >= '0' && ch <= '9' ? ch - '0' + 52 : ch == '+' ? 62 : ch == '/' ? 63 : -1;
            if (v < 0) continue;
            acc = (acc << 6) | (u32)v; bits += 6;
            if (bits >= 8) { bits -= 8; buf[n++] = (u8)((acc >> bits) & 0xFF); }
        }
    }
    if (!out) { *olen = n; PUT(u32, 5, 0); PUT(u32, 6, flags); free(buf); return 1; }
    if (*olen < n) { *olen = n; free(buf); return fail(c, E_MORE); }
    memcpy(out, buf, n); *olen = n; PUT(u32, 5, 0); PUT(u32, 6, flags);
    free(buf);
    return 1;
}

#include "picosoft_wintrust.inc"

/* ==== secur32.dll: SSPI / Schannel & user identity ==== */
AW(GetUserNameEx) {
    u32 fmt = U(0);
    u32 *cap = P(u32, 2);
    if (!cap) return fail(c, E_PARAM);
    const char *u = "user";
    char host[128] = "PICOSOFT", buf[300];

    if (fmt == 2) snprintf(buf, sizeof buf, "%s\\%s", host, u); /* NameSamCompatible */
    else if (fmt == 8) snprintf(buf, sizeof buf, "%s@%s", u, host); /* NameUserPrincipal */
    else snprintf(buf, sizeof buf, "%s", u);
    u32 need_u = str_units(W, buf);
    if (!A(1) || *cap < need_u) { *cap = need_u; return fail(c, E_MORE); }
    *cap = str_out(W, A(1), *cap, buf);
    return 1;
}
/* SSPI stream buffers carry complete TLS records. Leave partial records with
 * the caller (SEC_E_INCOMPLETE_MESSAGE) and report any bytes not consumed. */
typedef struct SecBuf { u32 n, type; u8 *p; } SecBuf;
typedef struct SecDesc { u32 version, count; SecBuf *buf; } SecDesc;
typedef struct Channel {
    PsTLS tls;
    char *name;
    WinCertStore *store;
    bool manual, established, shutdown;
} Channel;
enum { SEC_BAD_HANDLE=0x80090301, SEC_UNSUPPORTED=0x80090302, SEC_TOKEN=0x80090308, SEC_SMALL=0x80090321,
    SEC_MORE=0x00090312, SEC_INCOMPLETE=0x80090318, SEC_CLOSED=0x00090317, SEC_FAIL=0x80090326 };
#define CHANNEL_MAGIC 0x5343545800000001ull
#define CRED_MAGIC 0x5343524400000001ull
static SecBuf *sec_buffer(SecDesc *d, u32 type) {
    if (d && d->buf && d->count<=64) for (u32 i=0;i<d->count;i++) if ((d->buf[i].type&0xffff)==type) return &d->buf[i];
    return NULL;
}
static Channel *sec_channel(u64 *h) { return h && h[1]==CHANNEL_MAGIC ? (Channel *)h[0] : NULL; }
static void sec_drop(Channel *s) {
    ps_tls_close(&s->tls); ps_host_chain_free(&s->tls.peer); cert_store_release(s->store);
    free(s->tls.wire); free(s->name); free(s);
}
static u32 sec_verify(Channel *s) {
    PsChainOut *peer=&s->tls.peer, chain={0};
    if (!peer->n) return SEC_FAIL;
    s->store=cert_store_new("TLS",false);
    for (size_t i=0;i<peer->n;i++) {
        WinCertContext *cc=cert_store_add_der(s->store,peer->ders[i],peer->lens[i],2);
        if (!cc) return SEC_FAIL;
        cert_ctx_free(cc);
    }
    if (s->manual) return 0;
    if (!*s->name) return 0x80090322;
    pthread_mutex_lock(&g_roots_mu);
    bool ok=ps_host_verify_chain(peer->ders[0],peer->lens[0],(const u8 *const *)(peer->ders+1),peer->lens+1,peer->n-1,
            (const u8 *const *)g_custom_roots,g_custom_root_lens,g_custom_root_n,s->name,0,&chain);
    pthread_mutex_unlock(&g_roots_mu);
    u32 err=chain.win_err;
    ps_host_chain_free(&chain);
    return ok ? 0 : err==0x800b010f ? 0x80090322 : err==0x800b0101 ? 0x80090328 : 0x80090325;
}
AW(AcquireCredentialsHandle) {
    u64 *h=P(u64,7);
    const char *package=str_in(c,W,A(1));
    if (!h) return SEC_BAD_HANDLE;
    if (!package || (strcasecmp(package,"Schannel") && strcasecmp(package,"Microsoft Unified Security Protocol Provider"))) return 0x80090305;
    if (!(U(2)&2)) return SEC_UNSUPPORTED;
    u32 *cred=P(u32,4);
    h[0]=cred && cred[0]==4 ? cred[18] : cred && cred[0]==5 ? cred[13] : 0;
    h[1]=CRED_MAGIC; PUT(u64,8,INT64_MAX); return 0;
}
API(FreeCredentialsHandle) {
    if (!A(0) || P(u64,0)[1]!=CRED_MAGIC) return SEC_BAD_HANDLE;
    memset(P(void,0),0,16); return 0;
}
static u32 sec_record(SecDesc *in,const u8 *p,u32 n) {
    if (n && !p) return 0;
    u32 size=n<5 ? 5 : 5+((u32)p[3]<<8)+p[4];
    if (n>=size) return size;
    SecBuf *missing=sec_buffer(in,0);
    if (missing) *missing=(SecBuf){size-n,4,NULL};
    return 0;
}
AW(InitializeSecurityContext) {
    u64 *cred=P(u64,0), *ctx=P(u64,8);
    Channel *s=sec_channel(P(u64,1));
    SecDesc *in=P(SecDesc,6), *out=P(SecDesc,9);
    SecBuf *src=sec_buffer(in,2), *dst=sec_buffer(out,2);
    u32 flags=U(3), status=SEC_MORE;
    if (!ctx || !dst) return SEC_TOKEN;
    if (flags&0x100) { dst->p=NULL; dst->n=0; }
    bool fresh=!s;
    if (fresh) {
        if (!cred || cred[1]!=CRED_MAGIC || A(1)) return SEC_BAD_HANDLE;
        s=need(calloc(1,sizeof *s));
        s->name=strdup(A(2)?str_in(c,W,A(2)):"");
        s->manual=(flags&0x80000) || (cred[0]&8);
        s->tls.capacity=65536; s->tls.wire=need(malloc(s->tls.capacity));
        if (!ps_tls_open(&s->tls,s->name)) { sec_drop(s); return SEC_UNSUPPORTED; }
        ctx[0]=(u64)s; ctx[1]=CHANNEL_MAGIC;
    } else { ctx[0]=(u64)s; ctx[1]=CHANNEL_MAGIC; }
    PsTLS *t=&s->tls; t->used=0;
    u32 left=src ? src->n : 0, used=0;
    size_t dummy=0;
    do {
        u32 record=0;
        if (left && !s->shutdown) {
            if (!src->p) return SEC_TOKEN;
            record=sec_record(used?NULL:in,src->p+used,left);
            if (!record) { if (!used) return SEC_INCOMPLETE; break; }
            t->input=src->p+used; t->avail=record;
        } else { t->input=NULL; t->avail=0; }
        int r=ps_tls_step(t,s->shutdown?PS_TLS_CLOSE:PS_TLS_HANDSHAKE,NULL,&dummy);
        u32 took=record-t->avail; used+=took; left-=took;
        if (r<0) { status=SEC_FAIL; break; }
        if (!r || r==2) {
            status=s->shutdown || r==2 ? SEC_CLOSED : s->established ? 0 : sec_verify(s);
            s->established=!status;
            break;
        }
        if (!took) break;
    } while (left && !t->used);
    if (left) { SecBuf *extra=sec_buffer(in,0); if (extra) *extra=(SecBuf){left,5,src->p+used}; }
    if (flags&0x100) dst->p=t->used ? need(malloc(t->used)) : NULL;
    else if (t->used && (!dst->p || dst->n<t->used)) { dst->n=t->used; return SEC_SMALL; }
    dst->n=t->used;
    if (t->used) memcpy(dst->p,t->wire,t->used);
    PUT(u32,10,flags|0x8010); PUT(u64,11,INT64_MAX);
    return status;
}
API(AcceptSecurityContext) { return SEC_UNSUPPORTED; }
API(DeleteSecurityContext) {
    Channel *s=sec_channel(P(u64,0)); if (!s) return SEC_BAD_HANDLE;
    memset(P(void,0),0,16); sec_drop(s); return 0;
}
API(FreeContextBuffer) { free(P(void,0)); return 0; }
AW(QueryContextAttributes) {
    Channel *s=sec_channel(P(u64,0));
    if (!s || !A(2)) return SEC_BAD_HANDLE;
    if (U(1)==4) { u32 sizes[]={5,256,16384,4,1}; memcpy(P(void,2),sizes,sizeof sizes); return 0; }
    if (U(1)==0) { u32 sizes[]={65536,0,1,256}; memcpy(P(void,2),sizes,sizeof sizes); return 0; }
    if (U(1)==0x53 && s->store && s->store->n) { PUT(u64,2,cert_ctx_dup(s->store->certs[0])); return 0; }
    return SEC_UNSUPPORTED;
}
API(EncryptMessage) {
    Channel *s=sec_channel(P(u64,0)); SecDesc *d=P(SecDesc,2);
    if (!s || !s->established || s->shutdown) return SEC_BAD_HANDLE;
    SecBuf *hdr=sec_buffer(d,7), *msg=sec_buffer(d,1), *tail=sec_buffer(d,6);
    if (!hdr || !msg || !tail || !hdr->p || !msg->p || !tail->p || msg->n>16384 || hdr->n<5) return SEC_TOKEN;
    PsTLS *t=&s->tls; t->used=t->avail=0;
    size_t n=msg->n;
    if (ps_tls_step(t,PS_TLS_WRITE,msg->p,&n) || n!=msg->n || t->used<5+n) return SEC_FAIL;
    if (t->used-5-n>tail->n) return SEC_SMALL;
    hdr->n=5; tail->n=t->used-5-n;
    memcpy(hdr->p,t->wire,5); memcpy(msg->p,t->wire+5,n); memcpy(tail->p,t->wire+5+n,tail->n);
    return 0;
}
API(DecryptMessage) {
    Channel *s=sec_channel(P(u64,0)); SecDesc *d=P(SecDesc,1);
    if (!s || !s->established || s->shutdown) return SEC_BAD_HANDLE;
    SecBuf *msg=sec_buffer(d,1);
    if (!msg || !msg->p || d->count<4) return SEC_TOKEN;
    u8 *bytes=msg->p; u32 available=msg->n, record=sec_record(d,bytes,available);
    if (!record) return SEC_INCOMPLETE;
    PsTLS *t=&s->tls; t->input=bytes; t->avail=record; t->used=0;
    u8 plain[16384]; size_t n=sizeof plain;
    int r=ps_tls_step(t,PS_TLS_READ,plain,&n);
    if (r==2) return SEC_CLOSED;
    if (r<0 || n+5>record) return 0x8009030f;
    memcpy(bytes+5,plain,n);
    d->buf[0]=(SecBuf){5,7,bytes}; d->buf[1]=(SecBuf){n,1,bytes+5};
    d->buf[2]=(SecBuf){record-5-n,6,bytes+5+n};
    d->buf[3]=available>record ? (SecBuf){available-record,5,bytes+record} : (SecBuf){0};
    PUT(u32,3,0); return 0;
}
API(ApplyControlToken) {
    Channel *s=sec_channel(P(u64,0)); SecBuf *tok=sec_buffer(P(SecDesc,1),2);
    if (!s || !tok || tok->n<4 || !tok->p || *(u32 *)tok->p!=1) return SEC_TOKEN;
    s->shutdown=true; return 0;
}
AW(EnumerateSecurityPackages) { PUT(u32, 0, 0); PUT(u64, 1, 0); return 0; }
AW(QuerySecurityPackageInfo) { PUT(u64, 1, 0); return 0x80090305u; /* SEC_E_SECPKG_NOT_FOUND */ }

/* ==== named pipes and named objects between programs ==== */
/* The programs of a bottle meet in its folder `ipc`, which only the user can enter. What a program made there it keeps locked with flock, so the
 * host tells at any time whether it still exists, also after a crash; the file `lock` is held while the folder changes. Lock order: g_named, ipc_lock,
 * g_pm, g_lock.
 *   o<hash>       a named mutex, event or semaphore: its state, mapped by everyone who has it open and locked by them as readers
 *   o<hash>.o     locked by the owner of a mutex
 *   p<hash>.<n>   one instance of a pipe, locked by its server
 *   p<hash>.<n>.s its socket, there only while the instance waits for a client: the client that connects takes the name away */
typedef struct Shared { u32 magic, type, manual, signaled, held; i32 count, max; u32 sdn; } Shared;
typedef struct Named { Shared *s; int fd, own; char file[72]; } Named;
#define IPC_MAGIC 0x31495350u
#define PIPE_SD_MAX 4096
typedef struct PipeInfo { u32 magic, pid, access, type, max, out, in, ms, sdn; } PipeInfo; /* the server's descriptor follows in the file */
enum { P_LISTEN, P_OPEN, P_OFF };
struct Pipe { bool server, overlapped; int state, mark; u32 access, mode, header, remaining; char file[72]; PipeInfo i; }; /* access: 1 this end reads, 2 it writes */
static pthread_mutex_t g_ipc = PTHREAD_MUTEX_INITIALIZER;
static int g_ipc_dir = -1;
#ifdef __APPLE__
int pthread_fchdir_np(int fd);
#endif
static void ipc_drop(const char *f) { /* with ipc_lock held */
    char t[96];
    int e = errno;
    unlinkat(g_ipc_dir, f, 0);
    snprintf(t, sizeof t, "%s.s", f); unlinkat(g_ipc_dir, t, 0);
    snprintf(t, sizeof t, "%s.o", f); unlinkat(g_ipc_dir, t, 0);
    errno = e;
}
static int ipc_peek(const char *f) { /* opens what a program still has; what nobody has any more goes away */
    int fd = openat(g_ipc_dir, f, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    if (flock(fd, LOCK_EX | LOCK_NB)) return fd;
    ipc_drop(f);
    close(fd);
    errno = ENOENT;
    return -1;
}
static bool ipc_enter(void) {
    char p[PATH_MAX];
    struct stat st;
    if (g_ipc_dir >= 0) {
        if (!fstat(g_ipc_dir, &st) && st.st_nlink) return true;
        close(g_ipc_dir);
        g_ipc_dir = -1;
    }
    snprintf(p, sizeof p, "%s/ipc", ps_opt.bottle);
    if (mkdir(p, 0700) && errno != EEXIST) return false;
    int d = open(p, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0) return false;
    if (fstat(d, &st) || st.st_uid != geteuid() || ((st.st_mode & 077) && fchmod(d, 0700))) { close(d); errno = EACCES; return false; }
    g_ipc_dir = d;
    return true;
}
static int ipc_lock(int how) { /* how: 0 or LOCK_NB. The descriptor for ipc_unlock, or -1 with errno */
    static bool swept;
    if (!how) pthread_mutex_lock(&g_ipc); else if (pthread_mutex_trylock(&g_ipc)) return -1;
    int f = ipc_enter() ? openat(g_ipc_dir, "lock", O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600) : -1;
    while (f >= 0 && flock(f, LOCK_EX | how)) if (errno != EINTR) { int e = errno; close(f); f = -1; errno = e; }
    if (f < 0) { int e = errno; pthread_mutex_unlock(&g_ipc); errno = e; return -1; }
    if (!swept) { /* what programs left that were killed */
        int fd = openat(g_ipc_dir, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        DIR *d = fd < 0 ? NULL : fdopendir(fd);
        for (struct dirent *e; d && (e = readdir(d));) {
            size_t n = strlen(e->d_name);
            if (n == 36 && !strncmp(e->d_name, "shm_", 4) && strspn(e->d_name + 4, "0123456789abcdef") == 32) {
                int k = ipc_peek(e->d_name); if (k >= 0) close(k); continue;
            }
            if ((e->d_name[0] != 'o' && e->d_name[0] != 'p') || n > 70 || (n > 2 && (!strcmp(e->d_name + n - 2, ".s") || !strcmp(e->d_name + n - 2, ".o")))) continue;
            if (n < 33 || strspn(e->d_name + 1, "0123456789abcdef") != 32) continue;
            if (e->d_name[0] == 'o' ? n != 33 : n < 35 || n > 37 || e->d_name[33] != '.' || strspn(e->d_name + 34, "0123456789") != n - 34) continue;
            int k = ipc_peek(e->d_name);
            if (k >= 0) close(k);
        }
        if (d) closedir(d); else if (fd >= 0) close(fd);
        swept = true;
    }
    return f;
}
static void ipc_unlock(int f) { int e = errno; flock(f, LOCK_UN); close(f); pthread_mutex_unlock(&g_ipc); errno = e; }
static void ipc_name(char out[40], char kind, const char *name) { /* names of pipes are the same in any case */
    Sha s;
    u8 d[32];
    i64 n = (i64)strlen(name);
    sha_init(&s, 32);
    if (kind == 'p') for (i64 i = 0; i < n;) { u32 ch; i += utf8_next((const u8 *)name + i, n - i, &ch); ch = low(ch); sha_add(&s, (u8 *)&ch, 4); }
    else sha_add(&s, (const u8 *)name, (u64)n);
    sha_end(&s, d);
    out[0] = kind;
    for (int i = 0; i < 16; i++) sprintf(out + 1 + 2 * i, "%02x", d[i]);
}

/* The shared lock belongs to the mapping, including all outstanding views.
 * A named disk-backed section uses a separate lock file containing its path. */
static u64 mapping_named(Cpu *c, const char *name, u64 size, u32 access, bool create, Obj *file) {
    char hash[40], key[48], path[PATH_MAX];
    if (!strncasecmp(name,"Local\\",6)) name+=6;
    ipc_name(hash, 'm', name);
    snprintf(key, sizeof key, "shm_%s", hash + 1);
    int l = ipc_lock(0);
    if (l < 0) return fail_errno(c);
    int fd = ipc_peek(key), data = -1;
    char meta[64]; snprintf(meta,sizeof meta,"%s.o",key);
    bool exists = fd >= 0;
    u32 err = 0;
    struct stat st;
    if (!exists) {
        if (!create) err = E_NOFILE;
        else if (!size || size > INT64_MAX) err = 1006;
        else if ((fd = openat(g_ipc_dir, key, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600)) < 0) err = err_of(errno);
        else if (file) {
            int marker=openat(g_ipc_dir,meta,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
            if (marker>=0) close(marker);
            const char *p = marker<0 ? NULL : obj_path(file, path);
            if (!p || (data = fcntl(file->fd, F_DUPFD_CLOEXEC, 3)) < 0 || fstat(data, &st) || ((u64)st.st_size < size && ftruncate(data, size)) ||
                pwrite(fd, p, strlen(p), 8) != (ssize_t)strlen(p) || pwrite(fd, &size, 8, 0) != 8) err = E_ACCESS;
        } else if (ftruncate(fd, size)) err = err_of(errno);
    } else if (fstat(fd, &st)) err = err_of(errno);
    else if (!faccessat(g_ipc_dir,meta,F_OK,0)) {
        ssize_t n = pread(fd, path, sizeof path - 1, 8);
        if (n <= 0 || pread(fd, &size, 8, 0) != 8) err = E_ACCESS;
        else { path[n] = 0; data = open(path, O_CLOEXEC | O_NOFOLLOW | ((create || (access & 2)) ? O_RDWR : O_RDONLY)); if (data < 0) err = err_of(errno); }
    } else size = st.st_size;
    if (!err && flock(fd, LOCK_SH | LOCK_NB)) err = err_of(errno);
    if (err && fd >= 0 && !exists) ipc_drop(key);
    ipc_unlock(l);
    if (err) { if (fd >= 0) close(fd); if (data >= 0) close(data); return fail(c, err); }
    Obj *o = obj_new(T_MAP);
    o->fd = data >= 0 ? data : fd; o->count = fd; o->size = size; o->name = strdup(key);
    set_err(c, exists && create ? E_AEXISTS : 0);
    return h_add(o);
}
static void mapping_drop(Obj *o) {
    int l = ipc_lock(0);
    if (l >= 0 && !flock(o->count, LOCK_EX | LOCK_NB)) ipc_drop(o->name);
    if (o->count != o->fd) close(o->count);
    if (l >= 0) ipc_unlock(l);
}

/* The other process supplies data, never pointers. Accept only the packed
 * form above, from a same-user peer, with every part inside its buffer. */
static bool ipc_sd_valid(const u8 *sd, u32 n) {
    if (!sd || n < 20 || sd[0] != 1 || !(sd[3] & 0x80)) return false;
    u32 next = 20;
    for (int i = 0; i < 4; i++) {
        u32 at;
        memcpy(&at, sd + 4 + i * 4, 4);
        if (!at && i >= 2) continue;
        if (at != next || at > n - 8) return false;
        const u8 *p = sd + at;
        if (i < 2 && !sid_ok(p)) return false;
        u32 size = i < 2 ? sid_len(p) : acl_len(p);
        if (size < 8 || size > n - at) return false;
        next += (size + 3) & ~3u;
    }
    Sd d;
    if (next != n || !sd_open(sd, &d) || sd_size(&d) != n) return false;
    u8 own[SID_MAX], ba[SID_MAX];
    sid_user(own); sid_known("BA", ba);
    return sid_eq(d.part[0], own) || sid_eq(d.part[0], ba);
}
/* State lives in a shared mapping. The kernel compares the value and parks
 * atomically, including when another process signals just before the wait.
 * Wait sets and abandoned mutexes still use bounded timed rechecks. */
static bool shared_park(Obj *o, u64 ns) {
    if (o->type == T_MUTEX) return false;
    Shared *s = o->shared->s;
    void *word = o->type == T_EVENT ? (void *)&s->signaled : (void *)&s->count;
    pthread_mutex_unlock(&g_lock);
    bool supported = true;
#ifdef __linux__
    struct timespec timeout = {(time_t)(ns/1000000000), (long)(ns%1000000000)};
    if (syscall(SYS_futex,word,FUTEX_WAIT,0,ns==~0ull ? NULL : &timeout,NULL,0)<0 && errno==ENOSYS) supported = false;
#elif defined(OS_WAIT_ON_ADDR_AVAILABILITY)
    if (__builtin_available(macOS 14.4,*)) {
        if (ns==~0ull) os_sync_wait_on_address(word,0,4,OS_SYNC_WAIT_ON_ADDRESS_SHARED);
        else os_sync_wait_on_address_with_timeout(word,0,4,OS_SYNC_WAIT_ON_ADDRESS_SHARED,OS_CLOCK_MACH_ABSOLUTE_TIME,ns);
    } else supported = false;
#else
    supported = false;
#endif
    pthread_mutex_lock(&g_lock);
    return supported;
}
static void shared_wake(void *word) {
#ifdef __linux__
    syscall(SYS_futex,word,FUTEX_WAKE,INT_MAX,NULL,NULL,0);
#elif defined(OS_WAIT_ON_ADDR_AVAILABILITY)
    if (__builtin_available(macOS 14.4,*)) os_sync_wake_by_address_all(word,4,OS_SYNC_WAKE_BY_ADDRESS_SHARED);
#endif
}

static u32 shared_open(Cpu *c, Obj *o, const char *name, bool create) { /* 0: made with the state in o; E_AEXISTS: there already; or an error */
    Named n = {.fd = -1, .own = -1};
    char t[80];
    int l = ipc_lock(0);
    if (l < 0) return err_of(errno);
    ipc_name(n.file, 'o', name);
    u32 r = E_AEXISTS;
    n.fd = ipc_peek(n.file);
    if (n.fd < 0) {
        r = 0;
        if (!create) { ipc_unlock(l); return E_NOFILE; }
        n.fd = openat(g_ipc_dir, n.file, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (n.fd < 0 || ftruncate(n.fd, sizeof(Shared))) r = err_of(errno);
    }
    if (r == E_AEXISTS) { struct stat st; if (fstat(n.fd, &st) || !S_ISREG(st.st_mode) || st.st_size < (off_t)sizeof(Shared)) r = E_HANDLE; }
    if ((!r || r == E_AEXISTS) && flock(n.fd, LOCK_SH | LOCK_NB)) r = err_of(errno);
    if (!r || r == E_AEXISTS) {
        void *m = mmap(NULL, sizeof(Shared), PROT_READ | PROT_WRITE, MAP_SHARED, n.fd, 0);
        if (m == MAP_FAILED) r = err_of(errno); else n.s = m;
    }
    if (!r) {
        Sd d;
        u32 size = o->sd && sd_open(o->sd, &d) ? sd_size(&d) : 0;
        if (size > PIPE_SD_MAX) r = E_PARAM;
        else if (size && pwrite(n.fd, o->sd, size, sizeof(Shared)) != (ssize_t)size) r = E_ACCESS;
        else *n.s = (Shared){.magic = IPC_MAGIC, .type = (u32)o->type, .manual = o->manual, .signaled = o->signaled, .count = o->count, .max = o->max, .sdn = size};
    } else if (r == E_AEXISTS) {
        u32 size = n.s->sdn;
        if (n.s->magic != IPC_MAGIC || n.s->type != (u32)o->type || size > PIPE_SD_MAX) r = E_HANDLE;
        else {
            free(o->sd);
            o->sd = size ? need(malloc(size)) : NULL;
            if (size && (pread(n.fd, o->sd, size, sizeof(Shared)) != (ssize_t)size || !ipc_sd_valid(o->sd, size))) r = E_ACCESS;
        }
    }
    if ((!r || r == E_AEXISTS) && o->type == T_MUTEX) {
        snprintf(t, sizeof t, "%s.o", n.file);
        n.own = openat(g_ipc_dir, t, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (n.own < 0) r = err_of(errno);
        else if (!r && o->signaled) { /* made by its first owner */
            if (flock(n.own, LOCK_EX | LOCK_NB)) r = err_of(errno); else { n.s->held = 1; o->owner = tid(c); o->depth = 1; }
        }
    }
    if (r && r != E_AEXISTS) {
        if (n.s) munmap(n.s, sizeof(Shared));
        if (n.own >= 0) close(n.own);
        if (n.fd >= 0) close(n.fd);
        int k = ipc_peek(n.file); /* takes away what was only half made */
        if (k >= 0) close(k);
    } else { o->shared = need(malloc(sizeof n)); *o->shared = n; }
    ipc_unlock(l);
    return r;
}
static void shared_free(Obj *o) {
    Named *n = o->shared;
    int l = ipc_lock(0);
    munmap(n->s, sizeof(Shared));
    if (n->own >= 0) close(n->own);
    if (l >= 0 && !flock(n->fd, LOCK_EX | LOCK_NB)) ipc_drop(n->file); /* nobody else has it */
    close(n->fd);
    if (l >= 0) ipc_unlock(l);
    free(n);
}
static bool shared_ready(Cpu *c, Obj *o, bool take) { /* with g_lock held */
    Shared *s = o->shared->s;
    if (o->type == T_EVENT) {
        u32 on = 1;
        if (!take || s->manual) return __atomic_load_n(&s->signaled, __ATOMIC_SEQ_CST);
        return __atomic_compare_exchange_n(&s->signaled, &on, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
    if (o->type == T_SEM) {
        i32 n = __atomic_load_n(&s->count, __ATOMIC_SEQ_CST);
        while (n > 0 && take && !__atomic_compare_exchange_n(&s->count, &n, n - 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {}
        return n > 0;
    }
    if (o->depth) { if (o->owner != tid(c)) return false; if (take) o->depth++; return true; }
    if (flock(o->shared->own, LOCK_EX | LOCK_NB)) return false;
    if (!take) { flock(o->shared->own, LOCK_UN); return true; }
    o->abandoned = __atomic_exchange_n(&s->held, 1, __ATOMIC_SEQ_CST); /* the last owner ended without giving it back */
    o->owner = tid(c); o->depth = 1;
    return true;
}
static void shared_undo(Obj *o) { /* gives back what shared_ready took */
    Shared *s = o->shared->s;
    if (o->type == T_EVENT) { if (!s->manual) { __atomic_store_n(&s->signaled, 1, __ATOMIC_SEQ_CST); shared_wake(&s->signaled); } }
    else if (o->type == T_SEM) { __atomic_fetch_add(&s->count, 1, __ATOMIC_SEQ_CST); shared_wake(&s->count); }
    else if (!--o->depth) { o->owner = 0; __atomic_store_n(&s->held, o->abandoned, __ATOMIC_SEQ_CST); o->abandoned = false; flock(o->shared->own, LOCK_UN); }
}
static void shared_signal(Obj *o, bool on) {
    __atomic_store_n(&o->shared->s->signaled, on, __ATOMIC_SEQ_CST);
    if (on) shared_wake(&o->shared->s->signaled);
}
static void shared_leave(Obj *o, bool lost) { o->owner = 0; __atomic_store_n(&o->shared->s->held, lost, __ATOMIC_SEQ_CST); flock(o->shared->own, LOCK_UN); }
static bool shared_release(Obj *o, i32 k, i32 *was) {
    Shared *s = o->shared->s;
    i32 n = __atomic_load_n(&s->count, __ATOMIC_SEQ_CST);
    do { *was = n; if (k <= 0 || n > s->max - k) return false; } while (!__atomic_compare_exchange_n(&s->count, &n, n + k, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    shared_wake(&s->count);
    return true;
}

/* Pipes: a stream socket for each instance. The host names the user at the other end, and nobody else gets in. */
static bool peer_is_me(int fd) {
#ifdef __APPLE__
    uid_t u; gid_t g;
    return !getpeereid(fd, &u, &g) && u == geteuid();
#else
    struct ucred u; socklen_t n = sizeof u;
    return !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &u, &n) && u.uid == geteuid();
#endif
}
static u32 peer_pid(int fd) {
#ifdef __APPLE__
    pid_t p = 0; socklen_t n = sizeof p;
    return getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &p, &n) ? 0 : (u32)p;
#else
    struct ucred u; socklen_t n = sizeof u;
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &u, &n) ? 0 : (u32)u.pid;
#endif
}
static void put_fd(int from, int to) { /* `to` keeps its number, and calls that wait for it by number go on */
#ifdef __linux__
    dup3(from, to, O_CLOEXEC);
#else
    dup2(from, to); fcntl(to, F_SETFD, FD_CLOEXEC);
#endif
    close(from);
}
static int pipe_socket(u32 out, u32 in) {
#ifdef __linux__
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#else
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
#endif
    int a = (int)(out < 4096 ? 4096 : out > 1 << 20 ? 1 << 20 : out), b = (int)(in < 4096 ? 4096 : in > 1 << 20 ? 1 << 20 : in);
    if (s < 0) return -1;
#ifndef __linux__
    fcntl(s, F_SETFD, FD_CLOEXEC);
#endif
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, &a, sizeof a); setsockopt(s, SOL_SOCKET, SO_RCVBUF, &b, sizeof b); /* sizes are advice, as on Windows */
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    return s;
}
static int pipe_at(int s, const char *file, bool to) { /* connects or binds; the folder's own path may be too long for a socket address */
    struct sockaddr_un a = {.sun_family = AF_UNIX};
#ifdef __APPLE__
    if (pthread_fchdir_np(g_ipc_dir)) return -1;
    snprintf(a.sun_path, sizeof a.sun_path, "%s.s", file);
#else
    snprintf(a.sun_path, sizeof a.sun_path, "/proc/self/fd/%d/%s.s", g_ipc_dir, file);
#endif
    int r = to ? connect(s, (struct sockaddr *)&a, sizeof a) : bind(s, (struct sockaddr *)&a, sizeof a);
#ifdef __APPLE__
    int e = errno;
    pthread_fchdir_np(-1);
    errno = e;
#endif
    return r;
}
static int pipe_listen(const Pipe *q) { /* with ipc_lock held */
    int s = pipe_socket(q->i.out, q->i.in);
    char t[80];
    snprintf(t, sizeof t, "%s.s", q->file);
    unlinkat(g_ipc_dir, t, 0);
    if (s < 0) return -1;
    if (pipe_at(s, q->file, false) || listen(s, 1) || fcntl(s, F_SETFL, O_NONBLOCK)) { int e = errno; close(s); errno = e; return -1; }
    return s;
}
/* A client is there, whichever call found it: every ConnectNamedPipe that waits for one ends now. */
static void pipe_met(Obj *o, const Pend *self, u32 err) { /* with g_pm held; self is ended by its caller */
    for (Pend **p = &g_pend; *p;) {
        Pend *k = *p;
        if (k == self || k->pipe != o || k->kind != OV_PIPE_CONNECT) { p = &k->next; continue; }
        *p = k->next;
        ov_done(k->fd, k->ov, nt_of(err), 0, false);
        pend_free(k);
    }
    if (g_wake[1] >= 0) (void)!write(g_wake[1], "", 1); /* the helper lets go of the listening socket */
}
static bool pipe_accept(Obj *o, const Pend *self, u32 *err) { /* with g_pm held; false: no client yet */
#ifdef __linux__
    int s = accept4(o->fd, NULL, NULL, SOCK_CLOEXEC); /* does not take O_NONBLOCK from the listening socket */
#else
    int s = accept(o->fd, NULL, NULL);
#endif
    *err = 0;
    if (s < 0) { if (errno == EAGAIN || errno == EINTR || errno == ECONNABORTED) return false; *err = err_of(errno); return true; }
#ifndef __linux__
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) & ~O_NONBLOCK);
#endif
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    bool me = peer_is_me(s);
    if (!me) shutdown(s, SHUT_RDWR);
    put_fd(s, o->fd);
    o->pipe->state = me ? P_OPEN : P_OFF;
    if (!me) *err = E_ACCESS;
    pipe_met(o, self, *err);
    return true;
}
static ssize_t send_now(int fd, const u8 *b, size_t n) {
#ifdef __APPLE__ /* MSG_DONTWAIT does not hold for sending here, and a program that got the socket at its start needs one that waits */
    int fl = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
    ssize_t r = send(fd, b, n, NOSIG);
    int e = errno;
    fcntl(fd, F_SETFL, fl);
    errno = e;
    return r;
#else
    return send(fd, b, n, MSG_DONTWAIT | NOSIG);
#endif
}
static bool pipe_step(Pend *p, u32 *err) { /* as pend_step, with g_pm held */
    Pipe *q = p->pipe->pipe;
    *err = 0;
    if (p->kind == OV_PIPE_CONNECT) { if (q->state == P_LISTEN) {
        if (pipe_accept(p->pipe, p, err)) return true;
        if (!(q->mode & 1)) return false;
        *err = 536; return true;
    } *err = q->state == P_OPEN ? 535 : 233; return true; }
    if (q->state == P_LISTEN && !pipe_accept(p->pipe, p, err)) { *err = 536; return true; }
    if (*err) return true;
    if (q->state == P_OFF) { *err = 233; return true; }
    bool read = p->kind == OV_PIPE_READ;
    for (;;) {
        size_t left = p->b[0].n - p->done;
        u8 *at = (u8 *)p->b[0].p + p->done;
        /* Frame metadata is never counted in OVERLAPPED.InternalHigh. Retain a
         * partial header across polls, and unread message bytes across reads. */
        bool header = q->i.type && (read ? q->header < 4 : p->flags < 4);
        if (!left && (read || !header)) return true;
        if (header) {
            int pos = read ? q->header : (u32)p->flags;
            at = (u8 *)(read ? &q->remaining : &p->b[0].n) + pos;
            left = 4 - pos;
        } else if (read && q->i.type && left > q->remaining) left = q->remaining;
        ssize_t r = read ? recv(p->fd, at, left, MSG_DONTWAIT) : send_now(p->fd, at, left);
        if (r > 0) {
            if (header) {
                if (read) {
                    q->header += r;
                    if (q->header == 4 && !q->remaining) { q->header = 0; return true; }
                } else p->flags += r;
                continue;
            }
            p->done += r;
            if (!read) continue;
            if (!q->i.type) return true;
            q->remaining -= r;
            if (!q->remaining) { q->header = 0; return true; }
            if (q->mode & 2) {
                if (p->done < p->b[0].n) continue;
                *err = E_MORE;
            }
            return true;
        }
        if (!r) { *err = E_PIPE; return true; }
        if (errno == EINTR) continue;
        if (errno == EAGAIN || errno == ENOBUFS) {
            if (!(q->mode & 1) || (!read && p->flags)) return false;
            *err = read ? (p->done ? E_MORE : 232) : 0;
            return true;
        }
        *err = errno == EPIPE || errno == ECONNRESET || errno == ENOTCONN ? (read ? E_PIPE : 232) : err_of(errno);
        return true;
    }
}
static Obj *pipe_get(Cpu *c, u64 h, bool server) { /* to be given back with obj_drop */
    pthread_mutex_lock(&g_lock);
    Obj *o = h_raw(h);
    if (o && o->type == T_FILE && o->pipe) o->refs++; else o = NULL;
    pthread_mutex_unlock(&g_lock);
    if (!o) { set_err(c, E_HANDLE); return NULL; }
    if (server && !o->pipe->server) { obj_drop(o); set_err(c, E_FUNC); return NULL; }
    return o;
}
static void obj_drop(Obj *o) { pthread_mutex_lock(&g_lock); bool last = --o->refs <= 0; pthread_mutex_unlock(&g_lock); if (last) obj_free(o); }
/* A call without OVERLAPPED, or on a handle that was not opened for it, waits here for its end. */
static u64 pipe_run(Cpu *c, Obj *o, int kind, u64 buf, u32 n, u64 count, u64 ov) {
    u64 own[4] = {0, 0, 0, 1}, at = ov ? ov : (u64)own, ev = ((u64 *)at)[3] & ~1ull;
    u32 was = get_err(c);
    if (ev) { pthread_mutex_lock(&g_lock); Obj *e = h_raw(ev); if (e && e->type == T_EVENT) event_set(e, false); pthread_mutex_unlock(&g_lock); }
    WBuf b = {n, 0, buf};
    Pend *k = pend_new(kind, o->fd, at);
    k->pipe = o;
    pend_bufs(k, (u64)&b, 1);
    if (!pend_start(c, k, count)) return 1;
    if (get_err(c) != 997 || (ov && o->pipe->overlapped)) return 0;
    if (!ov_result(c, at, count, 0xffffffffu, false)) return 0;
    set_err(c, was);
    return 1;
}
static u64 pipe_io(Cpu *c, u64 h, bool wr, u64 buf, u32 n, u64 count, u64 ov) {
    Obj *o = pipe_get(c, h, false);
    if (!o) return 0;
    u64 r = o->pipe->access & (wr ? 2 : 1) ? pipe_run(c, o, wr ? OV_PIPE_WRITE : OV_PIPE_READ, buf, n, count, ov) : fail(c, E_ACCESS);
    obj_drop(o);
    return r;
}
static void pipe_free(Obj *o) { /* obj_free closes the socket itself */
    Pipe *q = o->pipe;
    if (q->server) {
        int l = ipc_lock(0);
        if (l >= 0) ipc_drop(q->file);
        close(q->mark);
        if (l >= 0) ipc_unlock(l);
    }
    pend_end(o->fd, 0, CANCELLED);
    if (o->fd >= 0 && o->fd < 65536) { pthread_mutex_lock(&g_ties_mu); memset(&g_ties[o->fd], 0, sizeof *g_ties); pthread_mutex_unlock(&g_ties_mu); }
    free(q);
}
static const char *pipe_name(const char *w) { /* what follows \\.\pipe\, or NULL */
    if (!w || (strncasecmp(w, "\\\\.\\pipe\\", 9) && strncasecmp(w, "\\\\?\\pipe\\", 9)) || !w[9]) return NULL;
    return str_units(true, w) <= 257 ? w + 9 : NULL;
}
/* Looks at instance k of a pipe, with ipc_lock held: its open file and what its server wrote there, or -1. */
static int pipe_look(const char *base, int k, char file[72], PipeInfo *i) {
    snprintf(file, 72, "%s.%d", base, k);
    int fd = ipc_peek(file);
    if (fd >= 0 && (pread(fd, i, sizeof *i, 0) != sizeof *i || i->magic != IPC_MAGIC || i->sdn > PIPE_SD_MAX)) { close(fd); return -1; }
    return fd;
}
/* The descriptor that a server gives its pipe, as one self-relative block. The pipe carries it to the clients. */
static u32 pipe_sd(u64 attr, u8 **sd, u32 *n) {
    u32 e = sd_from_attr(attr, sd);
    if (e) return e;
    Sd d;
    if (!*sd) {
        u8 own[SID_MAX], grp[SID_MAX];
        sid_user(own); sid_group(grp);
        d = (Sd){.part = {own, grp}};
        *sd = sd_pack(&d);
    }
    if (!sd_open(*sd, &d) || (*n = sd_size(&d)) > PIPE_SD_MAX) { free(*sd); return E_BADSD; }
    return 0;
}
static u64 pipe_add(int fd, const Pipe *q, bool inherit, u8 *sd) {
    Obj *o = obj_new(T_FILE);
    o->fd = fd; o->inherit = inherit; o->sd = sd;
    o->pipe = need(malloc(sizeof *q));
    *o->pipe = *q;
    return h_add(o);
}
AW(CreateNamedPipe) {
    const char *name = pipe_name(str_in(c, W, A(0)));
    u32 mode = U(1), type = U(2), sdn, e;
    i32 inherit = 0;
    Pipe q = {.server = true, .overlapped = mode & 0x40000000, .access = mode & 3, .mark = -1};
    char base[40], file[72];
    u8 *sd;
    if (!name) { fail(c, E_NAME); return ~0ull; }
    if (!(mode & 3) || !U(3) || U(3) > 255 || (type & 6) == 2 || type & ~15u) { fail(c, E_PARAM); return ~0ull; }
    q.mode = type & 3;
    if ((e = pipe_sd(A(7), &sd, &sdn))) { fail(c, e); return ~0ull; }
    if (A(7)) memcpy(&inherit, P(u8, 7) + 16, 4);
    q.i = (PipeInfo){.magic = IPC_MAGIC, .pid = (u32)getpid(), .access = mode & 3, .type = type & 4, .max = U(3), .out = U(4), .in = U(5), .ms = U(6) ? U(6) : 50, .sdn = sdn};
    ipc_name(base, 'p', name);
    int l = ipc_lock(0), at = -1, s = -1;
    u32 n = 0;
    if (l < 0) { free(sd); fail_errno(c); return ~0ull; }
    for (int k = 0; k < 255; k++) {
        PipeInfo i;
        int fd = pipe_look(base, k, file, &i);
        if (fd < 0) { if (at < 0) at = k; continue; }
        close(fd);
        if (!n++) q.i.max = i.max;
        if (i.access != q.i.access || i.type != q.i.type) e = E_ACCESS;
    }
    if (n && mode & 0x80000) e = E_ACCESS; /* FILE_FLAG_FIRST_PIPE_INSTANCE */
    if (!e && (at < 0 || (n && n >= q.i.max))) e = 231;
    if (!e) {
        snprintf(q.file, sizeof q.file, "%s.%d", base, at);
        q.mark = openat(g_ipc_dir, q.file, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (q.mark < 0 || flock(q.mark, LOCK_EX | LOCK_NB) || pwrite(q.mark, &q.i, sizeof q.i, 0) != sizeof q.i || pwrite(q.mark, sd, sdn, sizeof q.i) != (ssize_t)sdn || (s = pipe_listen(&q)) < 0) {
            e = err_of(errno);
            if (q.mark >= 0) { ipc_drop(q.file); close(q.mark); }
        }
    }
    ipc_unlock(l);
    if (e) { free(sd); fail(c, e); return ~0ull; }
    set_err(c, 0);
    return pipe_add(s, &q, inherit, sd);
}
static u64 pipe_open(Cpu *c, const char *w, u32 acc, u32 disp, u32 fl) { /* CreateFile */
    const char *name = pipe_name(w);
    Pipe q = {.overlapped = fl & 0x40000000, .state = P_OPEN, .mark = -1, .access = (acc & 0x90000001u ? 1 : 0) | (acc & 0x50000006u ? 2 : 0)};
    char base[40];
    u32 e = E_NOFILE;
    u8 *sd = NULL;
    int s = -1;
    if (!name) { fail(c, E_NAME); return ~0ull; }
    if (disp != 3 && disp != 4) { fail(c, E_PARAM); return ~0ull; }
    ipc_name(base, 'p', name);
    int l = ipc_lock(0);
    if (l < 0) { fail_errno(c); return ~0ull; }
    for (int k = 0; k < 255 && s < 0; k++) {
        int fd = pipe_look(base, k, q.file, &q.i);
        if (fd < 0) continue;
        e = 231; /* all instances are busy, unless this one is not */
        if ((q.access & 1 && !(q.i.access & 2)) || (q.access & 2 && !(q.i.access & 1))) { close(fd); e = E_ACCESS; break; }
        s = pipe_socket(q.i.in, q.i.out);
        if (s < 0) { e = err_of(errno); close(fd); break; }
        if (pipe_at(s, q.file, true)) {
            if (errno != ENOENT && errno != ECONNREFUSED) { e = err_of(errno); k = 255; }
            close(s); s = -1;
        } else {
            char t[80];
            snprintf(t, sizeof t, "%s.s", q.file);
            unlinkat(g_ipc_dir, t, 0);
            if (q.i.sdn && pread(fd, sd = need(malloc(q.i.sdn)), q.i.sdn, sizeof q.i) != (ssize_t)q.i.sdn) e = E_ACCESS;
            else e = peer_is_me(s) && ipc_sd_valid(sd, q.i.sdn) ? 0 : E_ACCESS;
            if (e) { close(s); s = -1; k = 255; }
        }
        close(fd);
    }
    ipc_unlock(l);
    if (e) { free(sd); fail(c, e); return ~0ull; }
    set_err(c, 0);
    return pipe_add(s, &q, false, sd);
}
API(ConnectNamedPipe) {
    Obj *o = pipe_get(c, A(0), true);
    if (!o) return 0;
    Pipe *q = o->pipe;
    u32 e = 0;
    int l = -1;
    pthread_mutex_lock(&g_pm);
    bool off = q->state == P_OFF;
    pthread_mutex_unlock(&g_pm);
    if (off && (l = ipc_lock(0)) < 0) e = err_of(errno);
    pthread_mutex_lock(&g_pm);
    if (l >= 0 && q->state == P_OFF) {
        int s = pipe_listen(q);
        if (s < 0) e = err_of(errno); else { put_fd(s, o->fd); q->state = P_LISTEN; }
    }
    if (!e && q->state == P_OPEN) {
        struct pollfd p = {o->fd, POLLIN, 0};
        e = poll(&p, 1, 0) > 0 && p.revents & POLLHUP ? 232 : 535;
    } else if (!e && pipe_accept(o, NULL, &e) && !e) e = 535; /* it was faster than this call */
    pthread_mutex_unlock(&g_pm);
    if (l >= 0) ipc_unlock(l);
    u64 r = e ? fail(c, e) : pipe_run(c, o, OV_PIPE_CONNECT, 0, 0, 0, A(1));
    obj_drop(o);
    return r;
}
API(DisconnectNamedPipe) {
    Obj *o = pipe_get(c, A(0), true);
    if (!o) return 0;
    Pipe *q = o->pipe;
    u32 e = 0;
    int s = pipe_socket(0, 0), l = ipc_lock(0);
    if (s < 0 || l < 0) e = err_of(errno);
    pthread_mutex_lock(&g_pm);
    if (!e && q->state == P_OFF) e = 233;
    if (!e) {
        char t[80];
        snprintf(t, sizeof t, "%s.s", q->file);
        unlinkat(g_ipc_dir, t, 0);
        if (q->state == P_OPEN) shutdown(o->fd, SHUT_RDWR);
        put_fd(s, o->fd);
        s = -1;
        q->state = P_OFF; q->remaining = q->header = 0;
        pend_end_locked(o->fd, 0, nt_of(233)); /* before another thread can listen again */
    }
    pthread_mutex_unlock(&g_pm);
    if (l >= 0) ipc_unlock(l);
    if (s >= 0) close(s);
    obj_drop(o);
    return e ? fail(c, e) : 1;
}
AW(WaitNamedPipe) {
    const char *name = pipe_name(str_in(c, W, A(0)));
    char base[40], file[72], t[80];
    u32 ms = U(1);
    if (!name) return fail(c, E_NAME);
    ipc_name(base, 'p', name);
    for (u64 from = now_ns();; usleep(10000)) {
        PipeInfo i;
        bool any = false, idle = false;
        int l = ipc_lock(0);
        if (l < 0) return fail_errno(c);
        for (int k = 0; k < 255 && !idle; k++) {
            int fd = pipe_look(base, k, file, &i);
            if (fd < 0) continue;
            close(fd);
            if (!any && !ms) ms = i.ms;
            any = true;
            snprintf(t, sizeof t, "%s.s", file);
            idle = !faccessat(g_ipc_dir, t, F_OK, 0);
        }
        ipc_unlock(l);
        if (!any) return fail(c, E_NOFILE);
        if (idle) return 1;
        if (ms != 0xffffffff && now_ns() - from >= ms * 1000000ull) return fail(c, 121);
    }
}
static u64 pipe_peek(Cpu *c, u64 h, u64 buf, u32 n, u64 got, u64 avail, u64 left) {
    Obj *o = pipe_get(c, h, false);
    if (!o) return 0;
    u32 e = 0;
    int all = 0; u32 remain = 0;
    ssize_t r = 0;
    pthread_mutex_lock(&g_pm);
    if (!(o->pipe->access & 1)) e = E_ACCESS;
    else if (o->pipe->state == P_LISTEN && !pipe_accept(o, NULL, &e)) e = 536;
    else if (!e && o->pipe->state == P_OFF) e = 233;
    if (!e) {
        struct pollfd p = {o->fd, POLLIN, 0};
        bool hup = poll(&p, 1, 0) > 0 && p.revents & POLLHUP; /* before the count: nothing comes after it */
        if (ioctl(o->fd, FIONREAD, &all)) e = err_of(errno);
        else if (!all && hup) e = E_PIPE;
        else if (all && o->pipe->i.type) {
            Pipe *q = o->pipe;
            u8 *bytes = need(malloc(all));
            ssize_t len = recv(o->fd, bytes, all, MSG_PEEK | MSG_DONTWAIT);
            all = 0;
            if (len < 0) e = err_of(errno);
            for (ssize_t i = 0; i < len;) {
                u32 msg = i ? 0 : q->remaining, used = i ? 0 : q->header;
                if (len - i < 4 - used) break;
                memcpy((u8 *)&msg + used, bytes + i, 4 - used);
                bool first = !i;
                i += 4 - used;
                u32 part = msg < len - i ? msg : (u32)(len - i);
                if (first) {
                    r = !buf ? 0 : n < part ? n : part;
                    if (r) memcpy((void *)buf, bytes + i, r);
                    remain = msg - r;
                }
                all += part; i += part;
            }
            free(bytes);
        }
        else if (all && buf && n && (r = recv(o->fd, (void *)buf, n, MSG_PEEK | MSG_DONTWAIT)) < 0) e = err_of(errno);
    }
    pthread_mutex_unlock(&g_pm);
    obj_drop(o);
    if (e) return fail(c, e);
    if (got) *(u32 *)got = (u32)r;
    if (avail) *(u32 *)avail = (u32)all;
    if (left) *(u32 *)left = remain;
    return 1;
}
static bool is_posix_pipe(Obj *o) {
    struct stat st;
    return o && o->type == T_FILE && o->fd >= 0 && !fstat(o->fd, &st) && (S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode));
}
API(GetNamedPipeInfo) {
    HOBJ f = h_get(c, A(0), T_FILE);
    if (!f) return 0;
    if (!f->pipe) {
        if (!is_posix_pipe(f)) return fail(c, E_HANDLE);
        PUT(u32, 1, 0); PUT(u32, 2, 65536); PUT(u32, 3, 65536); PUT(u32, 4, 1);
        return 1;
    }
    PipeInfo i = f->pipe->i;
    PUT(u32, 1, i.type | f->pipe->server); PUT(u32, 2, i.out); PUT(u32, 3, i.in); PUT(u32, 4, i.max);
    return 1;
}
API(SetNamedPipeHandleState) {
    HOBJ f = h_get(c, A(0), T_FILE);
    if (!f) return 0;
    u32 mode = A(1) ? *P(u32,1) : 0;
    if (!f->pipe) {
        if (!is_posix_pipe(f)) return fail(c, E_HANDLE);
        if ((mode & ~3u) || (mode & 2)) return fail(c, E_PARAM);
        if (A(1)) {
            int fl = fcntl(f->fd, F_GETFL);
            if (fl >= 0) fcntl(f->fd, F_SETFL, (mode & 1) ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK));
        }
        return 1;
    }
    bool ok = !(mode & ~3u) && (!(mode & 2) || f->pipe->i.type);
    pthread_mutex_lock(&g_pm);
    if (ok && A(1)) f->pipe->mode = mode;
    pthread_mutex_unlock(&g_pm);
    return ok ? 1 : fail(c, E_PARAM);
}
AW(GetNamedPipeHandleState) {
    HOBJ f = h_get(c, A(0), T_FILE);
    if (!f) return 0;
    if (!f->pipe) {
        if (!is_posix_pipe(f)) return fail(c, E_HANDLE);
        int fl = fcntl(f->fd, F_GETFL);
        PUT(u32, 1, (fl >= 0 && (fl & O_NONBLOCK)) ? 1u : 0u);
        PUT(u32, 2, 1u); PUT(u32, 3, 0u); PUT(u32, 4, 0u);
        if (A(5)) str_out(W, A(5), U(6), "user");
        return 1;
    }
    Obj *o = pipe_get(c, A(0), false);
    if (!o) return 0;
    pthread_mutex_lock(&g_pm);
    PUT(u32,1,o->pipe->mode);
    pthread_mutex_unlock(&g_pm);
    u32 instances = 0;
    if (A(2)) {
        char key[72], file[72]; PipeInfo info;
        strcpy(key, o->pipe->file); char *dot = strchr(key, '.'); if (dot) *dot = 0;
        int l = ipc_lock(0);
        if (l >= 0) {
            for (u32 i = 0; i < o->pipe->i.max; i++) { int k = pipe_look(key, i, file, &info); if (k >= 0) { close(k); instances++; } }
            ipc_unlock(l);
        }
    }
    PUT(u32,2,instances); PUT(u32,3,0); PUT(u32,4,0);
    if (A(5)) str_out(W,A(5),U(6),"user");
    obj_drop(o); return 1;
}
static u64 pipe_transact(Cpu *c, u64 h, u64 ov) {
    HOBJ o = h_get(c,h,T_FILE);
    if (!o || !o->pipe || !o->pipe->i.type || o->pipe->access != 3) return fail(c,E_PARAM);
    PUT(u32,5,0);
    if (!pipe_io(c,h,true,A(1),U(2),0,0)) return 0;
    return pipe_io(c,h,false,A(3),U(4),A(5),ov);
}
API(TransactNamedPipe) { return pipe_transact(c,A(0),A(6)); }
AW(CallNamedPipe) {
    const char *name = str_in(c,W,A(0));
    u64 end = now_ns() + (U(6) ? U(6) : 50) * 1000000ull;
    u64 h;
    while ((h = pipe_open(c,name,0xc0000000,3,0)) == ~0ull) {
        if (get_err(c) != 231) return 0;
        if (now_ns() >= end) return fail(c,121);
        usleep(10000);
    }
    HOBJ o = h_get(c,h,T_FILE);
    o->pipe->mode = 2;
    u64 ok = pipe_transact(c,h,0); h_close(h); return ok;
}
static u64 pipe_pid(Cpu *c, bool server) { /* which program is at that end */
    Obj *o = pipe_get(c, A(0), false);
    if (!o) return 0;
    u32 pid = o->pipe->server == server ? (u32)getpid() : o->pipe->state != P_OPEN ? 0 : peer_pid(o->fd);
    obj_drop(o);
    if (!pid) return fail(c, 233);
    PUT(u32, 1, pid);
    return 1;
}
API(GetNamedPipeServerProcessId) { return pipe_pid(c, true); }
API(GetNamedPipeClientProcessId) { return pipe_pid(c, false); }
/* The host ends every lock with the program; its files go here. If somebody is busy with the folder, the next program tidies up. */
static void ipc_end(void) {
    if (g_ipc_dir < 0 || pthread_mutex_trylock(&g_lock)) return;
    int l = ipc_lock(LOCK_NB);
    for (u32 i = 0; l >= 0 && i < g_hn; i++) {
        Obj *o = g_h[i];
        if (!o) continue;
        if (o->type == T_FILE && o->pipe && o->pipe->server) ipc_drop(o->pipe->file);
        if (o->type == T_MAP && o->name && !flock(o->count, LOCK_EX | LOCK_NB)) ipc_drop(o->name);
        if (o->shared && !flock(o->shared->fd, LOCK_EX | LOCK_NB)) ipc_drop(o->shared->file);
    }
    if (l >= 0) ipc_unlock(l);
    pthread_mutex_unlock(&g_lock);
}

/* ==== JSON, for the settings handed over at start and for the registry file ==== */
typedef struct J { char t; char *s, *k; double n; bool b; struct J *kid, *next; } J; /* t: n l(ist) o(bject) s b z */
static void j_free(J *j) { while (j) { J *n = j->next; j_free(j->kid); free(j->s); free(j->k); free(j); j = n; } }
static const char *j_ws(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r') p++; return p; }
static const char *j_str(const char *p, char **out) {
    if (*p != '"') return NULL;
    char *o = need(malloc(strlen(p) + 1)), *q = o;
    u32 hi = 0;
    for (p++; *p != '"'; ) {
        if (!*p) { free(o); return NULL; }
        if (*p != '\\') { *q++ = *p++; continue; }
        p++;
        switch (*p) {
        case 'n': *q++ = '\n'; break; case 't': *q++ = '\t'; break; case 'r': *q++ = '\r'; break; case 'b': *q++ = '\b'; break; case 'f': *q++ = '\f'; break;
        case 'u': {
            u32 v = 0;
            for (int i = 1; i <= 4; i++) { if (!isxdigit((u8)p[i])) { free(o); return NULL; } v = v * 16 + (u32)(isdigit((u8)p[i]) ? p[i] - '0' : (p[i] | 32) - 'a' + 10); }
            p += 4;
            if (v >= 0xD800 && v < 0xDC00) { hi = v; break; }
            u16 w[2] = {(u16)hi, (u16)v};
            q += v >= 0xDC00 && v < 0xE000 && hi ? ps_utf16_to_8(w, 2, q, 4) : ps_utf16_to_8(w + 1, 1, q, 4);
            hi = 0;
            break;
        }
        case 0: free(o); return NULL;
        default: *q++ = *p;
        }
        p++;
    }
    *q = 0;
    *out = o;
    return p + 1;
}
static const char *j_val(const char *p, J **out, int depth) {
    J *j = need(calloc(1, sizeof *j)), **tail = &j->kid;
    *out = j;
    p = j_ws(p);
    if (depth > 64) return NULL;
    if (*p == '"') { j->t = 's'; return j_str(p, &j->s); }
    if (*p == '{' || *p == '[') {
        bool obj = *p == '{';
        char end = obj ? '}' : ']';
        j->t = obj ? 'o' : 'l';
        p = j_ws(p + 1);
        if (*p == end) return p + 1;
        for (;;) {
            char *k = NULL;
            if (obj) { p = j_str(j_ws(p), &k); if (!p) return NULL; p = j_ws(p); if (*p++ != ':') { free(k); return NULL; } }
            p = j_val(p, tail, depth + 1);
            (*tail)->k = k;
            if (!p) return NULL;
            tail = &(*tail)->next;
            p = j_ws(p);
            if (*p == end) return p + 1;
            if (*p++ != ',') return NULL;
        }
    }
    if (!strncmp(p, "true", 4)) { j->t = 'b'; j->b = true; return p + 4; }
    if (!strncmp(p, "false", 5)) { j->t = 'b'; return p + 5; }
    if (!strncmp(p, "null", 4)) { j->t = 'z'; return p + 4; }
    char *e;
    j->t = 'n';
    j->n = strtod(p, &e);
    return e == p ? NULL : e;
}
static J *j_parse(const char *s) { J *j; const char *e = j_val(s, &j, 0); if (e && !*j_ws(e)) return j; j_free(j); return NULL; }
static J *j_at(J *j, const char *k) { for (J *i = j ? j->kid : NULL; i; i = i->next) if (i->k && !strcmp(i->k, k)) return i; return NULL; }
static char *j_dup(J *j, const char *k) { J *v = j_at(j, k); return v && v->t == 's' && *v->s ? strdup(v->s) : NULL; }
static void j_quote(FILE *f, const char *s) {
    fputc('"', f);
    for (; *s; s++) { u8 b = (u8)*s; if (b == '"' || b == '\\') fprintf(f, "\\%c", b); else if (b < 32) fprintf(f, "\\u%04x", b); else fputc(b, f); }
    fputc('"', f);
}

/* ==== registry: registry.json in the bottle, the same file `picosoft reg` edits ==== */
typedef struct RVal { char *name; u32 type; u8 *data; u32 n; struct RVal *next; } RVal;
typedef struct RKey { char *path; RVal *vals; struct RKey *next; } RKey;
static RKey *g_reg;
static struct timespec g_reg_time;
static off_t g_reg_size = -1;
static pthread_mutex_t g_reg_lock = PTHREAD_MUTEX_INITIALIZER;
static const char *const g_types[] = {"REG_NONE", "REG_SZ", "REG_EXPAND_SZ", "REG_BINARY", "REG_DWORD", "REG_DWORD_BIG_ENDIAN", "REG_LINK", "REG_MULTI_SZ", "REG_RESOURCE_LIST", "REG_FULL_RESOURCE_DESCRIPTOR", "REG_RESOURCE_REQUIREMENTS_LIST", "REG_QWORD"};
static void reg_drop(void) { while (g_reg) { RKey *k = g_reg; g_reg = k->next; while (k->vals) { RVal *v = k->vals; k->vals = v->next; free(v->name); free(v->data); free(v); } free(k->path); free(k); } }
static RKey *reg_key(const char *p) { for (RKey *k = g_reg; k; k = k->next) if (!strcasecmp(k->path, p)) return k; return NULL; }
static RKey *reg_add(const char *p) { /* with every key above it */
    RKey *k = reg_key(p);
    if (k) return k;
    char *up_ = strdup(p), *s = strrchr(up_, '\\');
    if (s) { *s = 0; reg_add(up_); }
    free(up_);
    RKey **t = &g_reg;
    while (*t) t = &(*t)->next;
    k = *t = need(calloc(1, sizeof *k));
    k->path = strdup(p);
    return k;
}
static RVal *reg_val(RKey *k, const char *n) { for (RVal *v = k->vals; v; v = v->next) if (!strcasecmp(v->name, n)) return v; return NULL; }
static void reg_set(RKey *k, const char *n, u32 type, const void *d, u32 len) {
    RVal *v = reg_val(k, n);
    if (!v) { RVal **t = &k->vals; while (*t) t = &(*t)->next; v = *t = need(calloc(1, sizeof *v)); v->name = strdup(n); }
    u8 *b = need(malloc(len ? len : 1));
    if (len) memcpy(b, d, len);
    free(v->data);
    v->data = b; v->n = len; v->type = type;
}
static void reg_file(char *p, size_t n, const char *ext) { snprintf(p, n, "%s/registry.json%s", ps_opt.bottle, ext); }
static void reg_load(void) { /* when the file changed since the last look */
    char p[PATH_MAX];
    struct stat st;
    reg_file(p, sizeof p, "");
    if (stat(p, &st)) { if (g_reg_size < 0) g_reg_size = 0; return; }
    if (st.st_size == g_reg_size && MTIM(&st).tv_sec == g_reg_time.tv_sec && MTIM(&st).tv_nsec == g_reg_time.tv_nsec) return;
    FILE *f = fopen(p, "r");
    if (!f) return;
    char *s = need(malloc((size_t)st.st_size + 1));
    s[fread(s, 1, (size_t)st.st_size, f)] = 0;
    fclose(f);
    J *j = j_parse(s);
    free(s);
    if (!j) {
        usleep(5000);
        FILE *f2 = fopen(p, "r");
        if (f2) {
            struct stat st2;
            if (!fstat(fileno(f2), &st2) && st2.st_size > 0) {
                char *s2 = need(malloc((size_t)st2.st_size + 1));
                s2[fread(s2, 1, (size_t)st2.st_size, f2)] = 0;
                j = j_parse(s2);
                free(s2);
                st = st2;
            }
            fclose(f2);
        }
        if (!j) return;
    }
    reg_drop();
    J *keys = j_at(j, "keys");
    for (J *k = keys ? keys->kid : NULL; k; k = k->next) {
        if (!k->k) continue;
        RKey *rk = reg_add(k->k);
        for (J *v = k->kid; v; v = v->next) {
            J *t = j_at(v, "type"), *d = j_at(v, "data"), *hx = j_at(v, "hex");
            u32 type = 0;
            if (!t || t->t != 's' || !v->k) continue;
            while (type < 11 && strcmp(g_types[type], t->s)) type++;
            if (type == 11 && strcmp(g_types[11], t->s)) type = (u32)strtoul(t->s, NULL, 0);
            if (hx && hx->t == 's') {
                size_t n = strlen(hx->s) / 2;
                u8 *b = need(malloc(n + 1));
                for (size_t i = 0; i < n; i++) { char h[3] = {hx->s[2 * i], hx->s[2 * i + 1], 0}; b[i] = (u8)strtoul(h, NULL, 16); }
                reg_set(rk, v->k, type, b, (u32)n);
                free(b);
            } else if (d && d->t == 's' && type == 11) { u64 q = strtoull(d->s, NULL, 0); reg_set(rk, v->k, type, &q, 8); }
            else if (d && d->t == 's') { u16 *w = wide_dup(d->s); reg_set(rk, v->k, type, w, (u32)(len16(w) + 1) * 2); free(w); }
            else if (d && d->t == 'n' && type == 11) { u64 q = (u64)d->n; reg_set(rk, v->k, type, &q, 8); }
            else if (d && d->t == 'n') { u32 q = (u32)(i64)d->n; reg_set(rk, v->k, type, &q, 4); }
            else if (d && d->t == 'l') {
                u16 *b = need(calloc(1, 2));
                size_t n = 0;
                for (J *e = d->kid; e; e = e->next) { u16 *w = wide_dup(e->s ? e->s : ""); size_t l = len16(w) + 1; b = need(realloc(b, (n + l + 1) * 2)); memcpy(b + n, w, l * 2); n += l; b[n] = 0; free(w); }
                reg_set(rk, v->k, type, b, (u32)(n + 1) * 2);
                free(b);
            }
        }
    }
    j_free(j);
    g_reg_size = st.st_size; g_reg_time = MTIM(&st);
}
static bool plain_text(const u16 *w, u32 n) { /* survives a trip through UTF-8, and ends with its only NUL */
    if (n < 2 || (n & 1) || w[n / 2 - 1]) return false;
    for (u32 i = 0; i < n / 2 - 1; i++) { if (!w[i]) return false; if (w[i] >= 0xD800 && w[i] < 0xE000) { if (w[i] >= 0xDC00 || w[i + 1] < 0xDC00 || w[i + 1] >= 0xE000) return false; i++; } }
    return true;
}
static u32 reg_save(void) {
    char p[PATH_MAX], t[PATH_MAX];
    struct stat st;
    reg_file(p, sizeof p, "");
    snprintf(t, sizeof t, "%s.%d", p, (int)getpid());
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    FILE *f = fd >= 0 ? fdopen(fd, "w") : NULL;
    if (!f) { if (fd >= 0) close(fd); return err_of(errno); }
    fputs("{\n  \"version\": 1,\n  \"keys\": {", f);
    for (RKey *k = g_reg; k; k = k->next) {
        fputs(k == g_reg ? "\n    " : ",\n    ", f);
        j_quote(f, k->path);
        fputs(": {", f);
        for (RVal *v = k->vals; v; v = v->next) {
            fputs(v == k->vals ? "\n      " : ",\n      ", f);
            j_quote(f, v->name);
            if (v->type < 12) fprintf(f, ": {\"type\": \"%s\", ", g_types[v->type]); else fprintf(f, ": {\"type\": \"%u\", ", v->type);
            u16 *w = (u16 *)(void *)v->data;
            if ((v->type == 1 || v->type == 2) && plain_text(w, v->n)) { u32 n = ps_utf16_to_8(w, -1, NULL, 0); char *s = need(malloc(n)); ps_utf16_to_8(w, -1, s, n); fputs("\"data\": ", f); j_quote(f, s); free(s); }
            else if (v->type == 4 && v->n == 4) { u32 q; memcpy(&q, v->data, 4); fprintf(f, "\"data\": %u", q); }
            else if (v->type == 11 && v->n == 8) { u64 q; memcpy(&q, v->data, 8); fprintf(f, "\"data\": \"%llu\"", (unsigned long long)q); }
            else if (v->type == 7 && v->n >= 2 && !(v->n & 1) && !w[v->n / 2 - 1]) {
                fputs("\"data\": [", f);
                for (u16 *e = w, *end = w + v->n / 2 - 1; e < end && *e; e += len16(e) + 1) { u32 n = ps_utf16_to_8(e, -1, NULL, 0); char *s = need(malloc(n)); ps_utf16_to_8(e, -1, s, n); if (e != w) fputs(", ", f); j_quote(f, s); free(s); }
                fputc(']', f);
            } else { fputs("\"hex\": \"", f); for (u32 i = 0; i < v->n; i++) fprintf(f, "%02x", v->data[i]); fputc('"', f); }
            fputc('}', f);
        }
        fputs(k->vals ? "\n    }" : "}", f);
    }
    fputs("\n  }\n}\n", f);
    bool ok = !ferror(f);
    ok = !fclose(f) && ok && !rename(t, p);
    if (!ok) { u32 e = err_of(errno); unlink(t); return e; }
    if (!stat(p, &st)) { g_reg_size = st.st_size; g_reg_time = MTIM(&st); }
    return 0;
}
static bool g_reg_dirty;
static u64 g_reg_dirty_ms;
static u32 reg_flush_locked(void) {
    if (!g_reg_dirty || !ps_opt.bottle) return 0;
    char lp[PATH_MAX];
    reg_file(lp, sizeof lp, ".lock");
    int lfd = open(lp, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lfd >= 0) flock(lfd, LOCK_EX);
    u32 r = reg_save();
    if (!r) g_reg_dirty = false;
    if (lfd >= 0) close(lfd);
    return r;
}
static void reg_flush(void) {
    pthread_mutex_lock(&g_reg_lock);
    reg_flush_locked();
    pthread_mutex_unlock(&g_reg_lock);
}
static void reg_begin(bool write) {
    (void)write;
    pthread_mutex_lock(&g_reg_lock);
    if (!g_reg_dirty) reg_load();
}
static u32 reg_end(u32 r, bool write) {
    if (write && !r) {
        u64 now = now_ns() / 1000000ull;
        if (!g_reg_dirty) { g_reg_dirty = true; g_reg_dirty_ms = now; }
        else if (now - g_reg_dirty_ms >= 250) r = reg_flush_locked();
    }
    pthread_mutex_unlock(&g_reg_lock);
    return r;
}
static bool is_hkcr(const char *p) { return !strncasecmp(p, "HKCR", 4) && (!p[4] || p[4] == '\\'); }
static void hkcr_paths(const char *p, char *cu, size_t cun, char *lm, size_t lmn) {
    const char *rest = p + 4;
    snprintf(cu, cun, "HKCU\\Software\\Classes%s", rest);
    snprintf(lm, lmn, "HKLM\\Software\\Classes%s", rest);
}
static RKey *reg_key_view(const char *p) {
    if (is_hkcr(p)) {
        char cu[1024], lm[1024];
        hkcr_paths(p, cu, sizeof cu, lm, sizeof lm);
        RKey *k = reg_key(cu);
        return k ? k : reg_key(lm);
    }
    return reg_key(p);
}
static RVal *reg_val_view(const char *p, const char *name) {
    if (is_hkcr(p)) {
        char cu[1024], lm[1024];
        hkcr_paths(p, cu, sizeof cu, lm, sizeof lm);
        RKey *kc = reg_key(cu);
        RVal *vc = kc ? reg_val(kc, name) : NULL;
        if (vc) return vc;
        RKey *kl = reg_key(lm);
        return kl ? reg_val(kl, name) : NULL;
    }
    RKey *k = reg_key(p);
    return k ? reg_val(k, name) : NULL;
}
static const char *reg_write_target(const char *p, char *buf, size_t n) {
    if (!is_hkcr(p)) return p;
    char cu[1024], lm[1024];
    hkcr_paths(p, cu, sizeof cu, lm, sizeof lm);
    snprintf(buf, n, "%s", reg_key(cu) ? cu : lm);
    return buf;
}
static char *reg_path(Cpu *c, u64 h, const char *sub) { /* full path of a key below an open one, or NULL */
    const char *root = NULL;
    HOBJ key_obj = NULL;
    if ((u32)(h >> 32) == 0 || (u32)(h >> 32) == 0xffffffff) switch ((u32)h) {
        case 0x80000000: root = "HKCR"; break; case 0x80000001: root = "HKCU"; break; case 0x80000002: root = "HKLM"; break; case 0x80000003: root = "HKU"; break; case 0x80000005: root = "HKLM\\System\\CurrentControlSet\\Hardware Profiles\\Current"; break;
    }
    if (!root) { key_obj = h_get(c, h, T_KEY); if (!key_obj) return NULL; root = key_obj->path; }
    while (sub && *sub == '\\') sub++;
    char *t = tmp(c, strlen(root) + (sub ? strlen(sub) : 0) + 2);
    sprintf(t, "%s%s%s", root, sub && *sub ? "\\" : "", sub ? sub : "");
    size_t n = strlen(t);
    while (n && t[n - 1] == '\\') t[--n] = 0;
    return t;
}
static u64 key_handle(const char *p) { Obj *o = obj_new(T_KEY); o->path = strdup(p); return h_add(o); }
static bool is_root(const char *p) { return !strchr(p, '\\'); }
static u32 reg_open(Cpu *c, bool w, u64 out, bool create, u64 disp, u32 access) {
    char *p = reg_path(c, A(0), str_in(c, w, A(1)));
    if (!p) return E_HANDLE;
    if ((access & 0x300) == 0x300) return E_PARAM;
    if (((access & 0x200) || (ps_bias && !(access & 0x100))) && (u32)A(0)==0x80000002 && !strncasecmp(p,"HKLM\\Software\\",14)) {
        char *q=tmp(c,strlen(p)+16);
        sprintf(q,"HKLM\\Software\\Wow6432Node\\%s",p+14); p=q;
    }
    if (create) {
        reg_begin(true);
        bool had = reg_key_view(p) || is_root(p);
        char tb[1024];
        const char *wp = reg_write_target(p, tb, sizeof tb);
        if (!had) reg_add(wp);
        u32 r = reg_end(0, !had);
        if (r) return r;
        if (disp) *(u32 *)disp = had ? 2 : 1;
    } else { reg_begin(false); bool had = reg_key_view(p) || is_root(p); reg_end(0, false); if (!had) return E_NOFILE; }
    if (ps_bias) *(u32 *)out = (u32)key_handle(p); else *(u64 *)out = key_handle(p);
    return 0;
}
AW(RegCreateKeyEx) { return reg_open(c, W, A(7), true, A(8), U(5)); }
AW(RegCreateKey) { return reg_open(c, W, A(2), true, 0, 0); }
AW(RegOpenKeyEx) { return reg_open(c, W, A(4), false, 0, U(3)); }
AW(RegOpenKey) { return reg_open(c, W, A(2), false, 0, 0); }
API(RegCloseKey) { if ((u32)A(0) >= 0x80000000u) return 0; return h_close(A(0)) ? 0 : E_HANDLE; }
API(RegFlushKey) { (void)c; reg_flush(); return 0; }
CONST(RegNotifyChangeKeyValue, 0)
static u32 reg_write(Cpu *c, bool w, u64 key, const char *sub, const char *name, u32 type, const void *d, u32 n) {
    char *p = reg_path(c, key, sub);
    if (!p) return E_HANDLE;
    u16 *conv = NULL;
    if (!w && (type == 1 || type == 2 || type == 7) && d) { u32 k = ps_utf8_to_16(d, n, NULL, 0); conv = need(calloc(k + 1, 2)); ps_utf8_to_16(d, n, conv, k); d = conv; n = k * 2; }
    reg_begin(true);
    char tb[1024];
    const char *wp = reg_write_target(p, tb, sizeof tb);
    reg_set(reg_add(wp), name ? name : "", type, d, d ? n : 0);
    u32 r = reg_end(0, true);
    free(conv);
    return r;
}
AW(RegSetValueEx) { return reg_write(c, W, A(0), NULL, str_in(c, W, A(1)), U(3), P(void, 4), U(5)); }
AW(RegSetKeyValue) { return reg_write(c, W, A(0), str_in(c, W, A(1)), str_in(c, W, A(2)), U(3), P(void, 4), U(5)); }
static u32 val_out(const RVal *v, bool w, u32 *type, void *data, u32 *cb) { /* text is stored as UTF-16 */
    const u8 *d = v->data;
    u32 n = v->n;
    char *conv = NULL;
    if (type) *type = v->type;
    if (!w && (v->type == 1 || v->type == 2 || v->type == 7)) { n = ps_utf16_to_8((const u16 *)(const void *)v->data, v->n / 2, NULL, 0); conv = need(malloc(n + 1)); ps_utf16_to_8((const u16 *)(const void *)v->data, v->n / 2, conv, n); d = (u8 *)conv; }
    u32 r = 0;
    if (data && (!cb || *cb < n)) r = E_MORE; else if (data) memcpy(data, d, n);
    if (cb) *cb = n;
    free(conv);
    return r;
}
AW(RegQueryValueEx) {
    char *p = reg_path(c, A(0), NULL), *n = str_in(c, W, A(1));
    if (!p) return E_HANDLE;
    reg_begin(false);
    RVal *v = reg_val_view(p, n ? n : "");
    return reg_end(v ? val_out(v, W, P(u32, 3), P(void, 4), P(u32, 5)) : E_NOFILE, false);
}
AW(RegGetValue) {
    char *p = reg_path(c, A(0), str_in(c, W, A(1))), *n = str_in(c, W, A(2));
    if (!p) return E_HANDLE;
    u32 fl = U(3);
    reg_begin(false);
    RVal *v = reg_val_view(p, n ? n : "");
    if (!v) return reg_end(E_NOFILE, false);
    static const u32 mask[12] = {1, 2, 4, 8, 16, 0, 0, 32, 0, 0, 0, 64};
    bool expand = v->type == 2 && !(fl & 0x10000000u);
    u32 eff_mask = v->type < 12 ? mask[v->type] : 0;
    if (expand) eff_mask |= 2; /* expanded REG_EXPAND_SZ satisfies RRF_RT_REG_SZ */
    if ((fl & 0xffff) != 0xffff && !(fl & eff_mask)) return reg_end(1630, false);
    if (expand) {
        u32 u8n = ps_utf16_to_8((const u16 *)(const void *)v->data, v->n / 2, NULL, 0);
        char *raw = need(malloc(u8n + 1));
        ps_utf16_to_8((const u16 *)(const void *)v->data, v->n / 2, raw, u8n);
        raw[u8n] = 0;
        char *exp = expand_env_alloc(raw);
        free(raw);
        u16 *wexp = wide_dup(exp);
        RVal tmpv = {.name = v->name, .type = 1, .data = (u8 *)wexp, .n = (u32)(len16(wexp) + 1) * 2};
        u32 r = val_out(&tmpv, W, P(u32, 4), P(void, 5), P(u32, 6));
        free(wexp); free(exp);
        return reg_end(r, false);
    }
    return reg_end(val_out(v, W, P(u32, 4), P(void, 5), P(u32, 6)), false);
}
AW(RegDeleteValue) {
    char *p = reg_path(c, A(0), NULL), *n = str_in(c, W, A(1));
    if (!p) return E_HANDLE;
    reg_begin(true);
    char tb[1024];
    RKey *k = reg_key(reg_write_target(p, tb, sizeof tb));
    for (RVal **v = k ? &k->vals : NULL; v && *v; v = &(*v)->next) if (!strcasecmp((*v)->name, n ? n : "")) { RVal *d = *v; *v = d->next; free(d->name); free(d->data); free(d); return reg_end(0, true); }
    reg_end(1, false);
    return E_NOFILE;
}
static u32 reg_remove(const char *p, bool tree) {
    reg_begin(true);
    char tb[1024];
    p = reg_write_target(p, tb, sizeof tb);
    size_t n = strlen(p);
    if (!reg_key(p)) { reg_end(1, false); return E_NOFILE; }
    for (RKey *k = g_reg; k && !tree; k = k->next) if (!strncasecmp(k->path, p, n) && k->path[n] == '\\') { reg_end(1, false); return E_ACCESS; }
    for (RKey **k = &g_reg; *k;) {
        if (!strncasecmp((*k)->path, p, n) && (!(*k)->path[n] || (*k)->path[n] == '\\')) { RKey *d = *k; *k = d->next; while (d->vals) { RVal *v = d->vals; d->vals = v->next; free(v->name); free(v->data); free(v); } free(d->path); free(d); }
        else k = &(*k)->next;
    }
    return reg_end(0, true);
}
AW(RegDeleteKey) { char *p = reg_path(c, A(0), str_in(c, W, A(1))); return p ? reg_remove(p, false) : E_HANDLE; }
AW(RegDeleteKeyEx) { char *p = reg_path(c, A(0), str_in(c, W, A(1))); return p ? reg_remove(p, false) : E_HANDLE; }
AW(RegDeleteTree) { char *p = reg_path(c, A(0), str_in(c, W, A(1))); return p ? reg_remove(p, true) : E_HANDLE; }
static const char *sub_key_single(const char *p, u32 *ix) {
    size_t n = strlen(p);
    for (RKey *k = g_reg; k; k = k->next)
        if (!strncasecmp(k->path, p, n) && k->path[n] == '\\' && !strchr(k->path + n + 1, '\\')) {
            if (!(*ix)--) return k->path + n + 1;
        }
    return NULL;
}
static const char *sub_key(const char *p, u32 ix) { /* the ix-th key directly below p */
    if (!is_hkcr(p)) return sub_key_single(p, &ix);
    char cu[1024], lm[1024];
    hkcr_paths(p, cu, sizeof cu, lm, sizeof lm);
    const char *s = sub_key_single(cu, &ix);
    if (s) return s;
    size_t nl = strlen(lm), nc = strlen(cu);
    for (RKey *k = g_reg; k; k = k->next) {
        if (strncasecmp(k->path, lm, nl) || k->path[nl] != '\\' || strchr(k->path + nl + 1, '\\')) continue;
        const char *name = k->path + nl + 1;
        bool dup = false;
        for (RKey *c2 = g_reg; c2; c2 = c2->next)
            if (!strncasecmp(c2->path, cu, nc) && c2->path[nc] == '\\' && !strcasecmp(c2->path + nc + 1, name)) { dup = true; break; }
        if (!dup && !ix--) return name;
    }
    return NULL;
}
static u32 name_out(bool w, u64 dst, u32 *cap, const char *s) { u32 n = str_units(w, s); if (n > *cap) return E_MORE; *cap = str_out(w, dst, *cap, s); return 0; }
AW(RegEnumKeyEx) { char *p = reg_path(c, A(0), NULL); if (!p) return E_HANDLE; reg_begin(false); const char *s = sub_key(p, U(1)); return reg_end(s ? name_out(W, A(2), P(u32, 3), s) : E_NOITEMS, false); }
AW(RegEnumKey) { char *p = reg_path(c, A(0), NULL); u32 cap = U(3); if (!p) return E_HANDLE; reg_begin(false); const char *s = sub_key(p, U(1)); return reg_end(s ? name_out(W, A(2), &cap, s) : E_NOITEMS, false); }
AW(RegEnumValue) {
    char *p = reg_path(c, A(0), NULL);
    u32 i = U(1);
    if (!p) return E_HANDLE;
    reg_begin(false);
    RKey *k = reg_key_view(p);
    RVal *v = k ? k->vals : NULL;
    while (v && i--) v = v->next;
    if (!v) return reg_end(E_NOITEMS, false);
    u32 r = name_out(W, A(2), P(u32, 3), v->name);
    return reg_end(r ? r : val_out(v, W, P(u32, 5), P(void, 6), P(u32, 7)), false);
}
AW(RegQueryInfoKey) {
    char *p = reg_path(c, A(0), NULL);
    if (!p) return E_HANDLE;
    reg_begin(false);
    u32 n = 0, mk = 0, nv = 0, mn = 0, md = 0;
    for (const char *s; (s = sub_key(p, n)); n++) { u32 l = str_units(W, s) - 1; if (l > mk) mk = l; }
    RKey *k = reg_key_view(p);
    for (RVal *v = k ? k->vals : NULL; v; v = v->next, nv++) { u32 l = str_units(W, v->name) - 1; if (l > mn) mn = l; if (v->n > md) md = v->n; }
    PUT(u32, 4, n); PUT(u32, 5, mk); PUT(u32, 6, 0); PUT(u32, 7, nv); PUT(u32, 8, mn); PUT(u32, 9, md); PUT(u32, 10, 0); PUT(u64, 11, now_ft());
    return reg_end(0, false);
}

/* Keep infrequently used UI and shell bridges compact without changing
 * the optimization level of the interpreter or the core I/O paths. */
#ifdef __clang__
#pragma clang attribute push (__attribute__((minsize)), apply_to=function)
#endif
/* ==== drawing ==== */
enum { G_FREE, G_PEN, G_BRUSH, G_FONT, G_BITMAP, G_DC, G_RGN, G_ICON, G_PALETTE };
typedef struct Wnd Wnd;
typedef struct Gdi {
    int type;
    bool stock, null, own;
    u32 color; int width, style;        /* pen and brush */
    PsFont font;
    PsBitmap bm; int bpp, pitch; u8 *bits; /* bits: memory the program writes itself */
    struct Gdi *pat;
    /* device context */
    Wnd *wnd; struct Gdi *sbm, *pen, *brush, *fnt;
    int ox, oy, cx, cy, bkmode, align, saved;
    PsClip clip;
    u32 text, back;
    struct DcSave *saves;
    int l, t, r, b;                     /* region */
} Gdi;
typedef struct DcSave {
    struct DcSave *prev;
    Gdi *pen, *brush, *fnt;
    int ox, oy, cx, cy, bkmode, align;
    PsClip clip;
    u32 text, back;
} DcSave;
static Gdi *g_gdi[16384];
static pthread_mutex_t g_gl = PTHREAD_MUTEX_INITIALIZER;
static u64 gdi_add(Gdi *g) { pthread_mutex_lock(&g_gl); u32 i = 1; while (i < 16384 && g_gdi[i]) i++; if (i < 16384) g_gdi[i] = g; pthread_mutex_unlock(&g_gl); if (i == 16384) { free(g); return 0; } return 0x01000000u + i * 4; }
static Gdi *gdi(u64 h, int type) {
    u32 i = ((u32)h - 0x01000000u) / 4;
    pthread_mutex_lock(&g_gl);
    Gdi *g = i < 16384 ? g_gdi[i] : NULL;
    if (g && type && g->type != type) g = NULL;
    pthread_mutex_unlock(&g_gl);
    return g;
}
static u64 gdi_handle(Gdi *g) {
    pthread_mutex_lock(&g_gl);
    u64 out = 0;
    for (u32 i = 1; i < 16384; i++) if (g_gdi[i] == g) { out = 0x01000000u + i * 4; break; }
    pthread_mutex_unlock(&g_gl);
    return out;
}
static Gdi *gnew(int type) { Gdi *g = need(calloc(1, sizeof *g)); g->type = type; return g; }
static u32 px_of(u32 cr) { return 0xFF000000u | (cr & 255) << 16 | (cr & 0xFF00) | (cr >> 16 & 255); }
static u32 cr_of(u32 px) { return (px & 255) << 16 | (px & 0xFF00) | (px >> 16 & 255); }
static u32 sys_color(u32 i) { static const u32 t[31] = {0xC8C8C8, 0, 0xD1B499, 0xDBCDBF, 0xF0F0F0, 0xFFFFFF, 0x646464, 0, 0, 0, 0xB4B4B4, 0xFCF7F4, 0xABABAB, 0xD77800, 0xFFFFFF, 0xF0F0F0, 0xA0A0A0, 0x6D6D6D, 0, 0, 0xFFFFFF, 0x696969, 0xE3E3E3, 0, 0xE1FFFF, 0, 0xCC6600, 0xEAD1B9, 0xF2E4D7, 0xD77800, 0xF0F0F0}; return i < 31 ? t[i] : 0; }
static u64 stock(u32 i) {
    static u64 h[64];
    if (i >= 64) return 0;
    if (h[i]) return h[i];
    Gdi *g;
    if (i <= 5) { static const u32 c[6] = {0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0, 0}; g = gnew(G_BRUSH); g->color = c[i]; g->null = i == 5; }
    else if (i <= 8) { g = gnew(G_PEN); g->color = i == 6 ? 0xFFFFFF : 0; g->width = 1; g->null = i == 8; }
    else if (i <= 17) { g = gnew(G_FONT); g->font.height = 15; g->font.weight = 400; g->font.fixed = i == 10 || i == 11 || i == 16; }
    else if (i == 18) { g = gnew(G_BRUSH); g->color = 0xFFFFFF; }
    else if (i == 19) { g = gnew(G_PEN); g->width = 1; }
    else if (i >= 32) { g = gnew(G_BRUSH); g->color = sys_color(i - 32); }
    else return 0;
    g->stock = true;
    return h[i] = gdi_add(g);
}
struct Wnd {
    u64 h, proc, user, parent_h, menu, cls_brush, icon, font;
    Wnd *parent;
    u32 style, ex;
    int x, y, w, hgt;               /* outer rectangle; children: in the parent's client area */
    char *text, *cls;
    u8 *extra; u32 extran;
    bool dirty, erase, dead, wide, unicode, shown;
    PsBitmap bm;                    /* client area of a top-level window */
    Cpu *owner; u32 owner_tid;
    int check, sel; char **items; int itemn;
    int state; bool was_max; i32 keep[4]; /* 1 minimized, 2 maximized; the place to go back to */
    u64 drop;                       /* IDropTarget */
};
#define MAXW 1024
static Wnd *g_wnd[MAXW];
static int g_shot_w, g_shot_h;
static u32 *g_shot;                 /* what the last closed window showed */
static Wnd *wnd(u64 h) { u32 i = ((u32)h - 0x10000) / 2; Wnd *w = i < MAXW ? g_wnd[i] : NULL; return w && !w->dead ? w : NULL; }
static void frame_of(u32 style, u32 ex, bool menu, int *l, int *t, int *r, int *b) {
    *l = *t = *r = *b = 0;
    if (style & 0x40000000) { if ((style & 0x00800000) || (ex & 0x200)) *l = *t = *r = *b = 1; return; }
    if ((style & 0x00C00000) == 0x00C00000) { *l = *r = *b = 8; *t = 31; } else if (style & 0x00840000) *l = *t = *r = *b = 1;
    if (menu) *t += 20;
}
static void client(const Wnd *w, int *cw, int *ch) { if (w->state == 1) { *cw = *ch = 0; return; } int l, t, r, b; frame_of(w->style, w->ex, w->menu && !w->parent, &l, &t, &r, &b); *cw = w->w - l - r > 0 ? w->w - l - r : 0; *ch = w->hgt - t - b > 0 ? w->hgt - t - b : 0; }
static Wnd *top_of(Wnd *w, int *ox, int *oy) { /* the window that owns the pixels, and where this client area lies in it */
    *ox = *oy = 0;
    while (w->parent) { int l, t, r, b; frame_of(w->style, w->ex, false, &l, &t, &r, &b); *ox += w->x + l; *oy += w->y + t; w = w->parent; }
    return w;
}
static void surface_fit(Wnd *w) {
    int cw, ch;
    client(w, &cw, &ch);
    if (w->bm.px && w->bm.w == cw && w->bm.h == ch) return;
    if (cw < 1) cw = 1;
    if (ch < 1) ch = 1;
    if (cw > 16384) cw = 16384;
    if (ch > 16384) ch = 16384;
    u32 *n = need(malloc((size_t)cw * (size_t)ch * 4));
    for (int i = 0; i < cw * ch; i++) n[i] = 0xFFFFFFFF;
    for (int y = 0; w->bm.px && y < ch && y < w->bm.h; y++) memcpy(n + y * cw, w->bm.px + y * w->bm.stride, (size_t)(cw < w->bm.w ? cw : w->bm.w) * 4);
    free(w->bm.px);
    w->bm = (PsBitmap){n, cw, ch, cw};
}
/* 24-bit images live in the program's own layout; a 32-bit copy is drawn on. */
static void bm_in(Gdi *b) { if (b->bits && b->bpp == 24) for (int y = 0; y < b->bm.h; y++) for (int x = 0; x < b->bm.w; x++) { u8 *p = b->bits + (i64)y * b->pitch + x * 3; b->bm.px[y * b->bm.stride + x] = 0xFF000000u | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0]; } }
static void bm_out(Gdi *b) { if (b->bits && b->bpp == 24) for (int y = 0; y < b->bm.h; y++) for (int x = 0; x < b->bm.w; x++) { u8 *p = b->bits + (i64)y * b->pitch + x * 3; u32 v = b->bm.px[y * b->bm.stride + x]; p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); } }
typedef struct Dst { PsBitmap *bm; int ox, oy; PsClip clip; Gdi *b; Wnd *top; } Dst;
static bool dst_open(Gdi *dc, Dst *d) {
    memset(d, 0, sizeof *d);
    if (dc->wnd) {
        if (dc->wnd->dead) return false;
        int ox, oy, cw, ch;
        d->top = top_of(dc->wnd, &ox, &oy);
        surface_fit(d->top);
        client(dc->wnd, &cw, &ch);
        d->bm = &d->top->bm;
        d->ox = ox + dc->ox; d->oy = oy + dc->oy;
        d->clip = (PsClip){ox, oy, ox + cw, oy + ch};
    } else if (dc->sbm) { d->b = dc->sbm; bm_in(d->b); d->bm = &d->b->bm; d->ox = dc->ox; d->oy = dc->oy; d->clip = (PsClip){0, 0, d->bm->w, d->bm->h}; }
    else return false;
    PsClip *k = &d->clip;
    if (dc->clip.r > dc->clip.l) { int bx = d->ox - dc->ox, by = d->oy - dc->oy; if (dc->clip.l + bx > k->l) k->l = dc->clip.l + bx; if (dc->clip.t + by > k->t) k->t = dc->clip.t + by; if (dc->clip.r + bx < k->r) k->r = dc->clip.r + bx; if (dc->clip.b + by < k->b) k->b = dc->clip.b + by; }
    if (k->l < 0) k->l = 0;
    if (k->t < 0) k->t = 0;
    if (k->r > d->bm->w) k->r = d->bm->w;
    if (k->b > d->bm->h) k->b = d->bm->h;
    return true;
}
static void present(Wnd *t) { if (ps_opt.gui && !t->parent && t->shown && t->bm.px) ps_gui_blit(t->h, t->bm.px, t->bm.w, t->bm.h); }
static void dst_close(Dst *d) { if (d->b) bm_out(d->b); }
static void put_px(Dst *d, int x, int y, u32 v) { x += d->ox; y += d->oy; if (x >= d->clip.l && x < d->clip.r && y >= d->clip.t && y < d->clip.b) d->bm->px[(i64)y * d->bm->stride + x] = v; }
static u32 brush_px(const Gdi *b, int x, int y) { if (b->pat && b->pat->bm.w && b->pat->bm.h) return b->pat->bm.px[(y % b->pat->bm.h + b->pat->bm.h) % b->pat->bm.h * b->pat->bm.stride + (x % b->pat->bm.w + b->pat->bm.w) % b->pat->bm.w]; return px_of(b->color); }
static void fill(Dst *d, int l, int t, int r, int b, const Gdi *br) {
    if (!br || br->null) return;
    for (int y = t + d->oy < d->clip.t ? d->clip.t - d->oy : t; y < b && y + d->oy < d->clip.b; y++)
        for (int x = l + d->ox < d->clip.l ? d->clip.l - d->ox : l; x < r && x + d->ox < d->clip.r; x++) d->bm->px[(i64)(y + d->oy) * d->bm->stride + x + d->ox] = brush_px(br, x, y);
}
static void fill_cr(Dst *d, int l, int t, int r, int b, u32 cr) { Gdi g = {.type = G_BRUSH, .color = cr}; fill(d, l, t, r, b, &g); }
static void dot(Dst *d, int x, int y, const Gdi *p) { int w = p->width > 1 ? p->width : 1, h = w / 2; for (int j = 0; j < w; j++) for (int i = 0; i < w; i++) put_px(d, x + i - h, y + j - h, px_of(p->color)); }
static void line(Dst *d, int x0, int y0, int x1, int y1, const Gdi *p) { /* the last point is left out, as Windows does */
    if (!p || p->null) return;
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    if (dx > 100000 || dy < -100000) return;
    while (x0 != x1 || y0 != y1) { dot(d, x0, y0, p); int e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } }
}
static void outline(Dst *d, int l, int t, int r, int b, const Gdi *p) { r--; b--; line(d, l, t, r, t, p); line(d, r, t, r, b, p); line(d, r, b, l, b, p); line(d, l, b, l, t, p); }
static void ellipse(Dst *d, int l, int t, int r, int b, const Gdi *br, const Gdi *p) {
    double cx = (l + r - 1) / 2.0, cy = (t + b - 1) / 2.0, rx = (r - l) / 2.0, ry = (b - t) / 2.0;
    if (rx <= 0 || ry <= 0) return;
    int pw = p && !p->null ? (p->width > 1 ? p->width : 1) : 0;
    for (int y = t; y < b; y++) for (int x = l; x < r; x++) {
        double dx = (x - cx), dy = (y - cy), o = dx * dx / (rx * rx) + dy * dy / (ry * ry), ix = rx - pw, iy = ry - pw;
        if (o > 1) continue;
        bool edge = pw && (ix <= 0 || iy <= 0 || dx * dx / (ix * ix) + dy * dy / (iy * iy) > 1);
        if (edge) put_px(d, x, y, px_of(p->color)); else if (br && !br->null) put_px(d, x, y, brush_px(br, x, y));
    }
}
static void polygon(Dst *d, const i32 *v, int n, const Gdi *br, const Gdi *p) {
    int lo = INT32_MAX, hi = INT32_MIN;
    for (int i = 0; i < n; i++) { if (v[2 * i + 1] < lo) lo = v[2 * i + 1]; if (v[2 * i + 1] > hi) hi = v[2 * i + 1]; }
    if (br && !br->null) for (int y = lo < -d->oy ? -d->oy : lo; y < hi && y + d->oy < d->clip.b; y++) {
        double xs[64];
        int k = 0;
        for (int i = 0; i < n && k < 64; i++) { const i32 *a = v + 2 * i, *b = v + 2 * ((i + 1) % n); if ((a[1] <= y) != (b[1] <= y)) xs[k++] = a[0] + (y + 0.5 - a[1]) * (b[0] - a[0]) / (double)(b[1] - a[1]); }
        for (int i = 1; i < k; i++) for (int j = i; j && xs[j] < xs[j - 1]; j--) { double t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t; }
        for (int i = 0; i + 1 < k; i += 2) fill(d, (int)ceil(xs[i] - 0.5), y, (int)ceil(xs[i + 1] - 0.5), y + 1, br);
    }
    for (int i = 0; i < n; i++) line(d, v[2 * i], v[2 * i + 1], v[2 * ((i + 1) % n)], v[2 * ((i + 1) % n) + 1], p);
}
static Gdi *dc_new(Wnd *w) { Gdi *g = gnew(G_DC); g->wnd = w; g->bkmode = 2; g->back = 0xFFFFFF; g->pen = gdi(stock(7), 0); g->brush = gdi(stock(0), 0); g->fnt = gdi(stock(13), 0); return g; }
#define DC(n) Gdi *dc = gdi(A(n), G_DC); Dst d; if (!dc || !dst_open(dc, &d)) return 0
API(GetDC) { Wnd *w = wnd(A(0)); return gdi_add(dc_new(w)); }
ALIAS(GetWindowDC, GetDC) ALIAS(GetDCEx, GetDC)
static u64 dc_free(u64 h) {
    u32 idx = ((u32)h - 0x01000000u) / 4;
    pthread_mutex_lock(&g_gl);
    Gdi *g = idx < 16384 ? g_gdi[idx] : NULL;
    if (!g || g->type != G_DC) { pthread_mutex_unlock(&g_gl); return 0; }
    g_gdi[idx] = NULL;
    pthread_mutex_unlock(&g_gl);
    int x, y;
    if (g->wnd && !g->wnd->dead) present(top_of(g->wnd, &x, &y));
    while (g->saves) { DcSave *s = g->saves; g->saves = s->prev; free(s); }
    if (g->own) { free(g->sbm->bm.px); free(g->sbm); }
    free(g);
    return 1;
}
API(ReleaseDC) { return dc_free(A(1)); }
API(DeleteDC) { return dc_free(A(0)); }
API(CreateCompatibleDC) { Gdi *g = dc_new(NULL); g->sbm = gnew(G_BITMAP); g->sbm->bm.px = need(calloc(1, 4)); g->sbm->bm.w = g->sbm->bm.h = g->sbm->bm.stride = 1; g->own = true; return gdi_add(g); }
AW(CreateDC) { return api_CreateCompatibleDC(c); }
API(CreateCompatibleBitmap) { int w = I(1), h = I(2); if (w <= 0 || h <= 0 || (i64)w * h > 1 << 28) return 0; Gdi *g = gnew(G_BITMAP); g->bpp = 32; g->bm = (PsBitmap){need(calloc((size_t)w * (size_t)h, 4)), w, h, w}; return gdi_add(g); }
API(CreateBitmap) { int w = I(0), h = I(1); u32 bpp = U(3); if (w <= 0 || h <= 0 || (i64)w * h > 1 << 28) return 0; Gdi *g = gnew(G_BITMAP); g->bpp = (int)bpp; g->bm = (PsBitmap){need(calloc((size_t)w * (size_t)h, 4)), w, h, w}; if (A(4) && bpp == 32) memcpy(g->bm.px, P(void, 4), (size_t)w * (size_t)h * 4); else if (A(4) && bpp == 1) { int p = ((w + 15) / 16) * 2; for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) g->bm.px[y * w + x] = P(u8, 4)[y * p + x / 8] >> (7 - x % 8) & 1 ? 0xFFFFFFFF : 0xFF000000; } return gdi_add(g); }
API(CreateDIBSection) {
    i32 *h = P(i32, 1);
    int w = h[1], ht = h[2], bpp = ((u16 *)(void *)h)[7], ah = abs(ht);
    if (w <= 0 || !ah || (i64)w * ah > 1 << 28 || (bpp != 32 && bpp != 24)) return fail(c, E_PARAM);
    Gdi *g = gnew(G_BITMAP);
    int pitch = (w * bpp / 8 + 3) & ~3;
    u8 *b = need(calloc((size_t)ah, (size_t)pitch));
    g->bpp = bpp;
    g->bits = b;
    if (bpp == 32) g->bm = ht > 0 ? (PsBitmap){(u32 *)(void *)b + (i64)(ah - 1) * w, w, ah, -w} : (PsBitmap){(u32 *)(void *)b, w, ah, w};
    else { g->bm = (PsBitmap){need(calloc((size_t)w * (size_t)ah, 4)), w, ah, w}; g->pitch = ht > 0 ? -pitch : pitch; if (ht > 0) g->bits = b + (i64)(ah - 1) * pitch; }
    PUT(u64, 3, b);
    return gdi_add(g);
}
static u64 dib_draw(Cpu *c, Gdi *dc, int x, int y, int w, int h, int sx, int sy, int sw, int sh, const u8 *bits, const i32 *bi) {
    Dst d;
    if (!dc || !bi || !bits || !dst_open(dc, &d) || !w || !h || sw <= 0 || sh <= 0) return 0;
    int bw = bi[1], bh = abs(bi[2]), bpp = ((const u16 *)(const void *)bi)[7], pitch = ((bw * bpp + 31) / 32) * 4;
    const u32 *pal = (const u32 *)(const void *)((const u8 *)bi + bi[0]);
    (void)c;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int px = sx + i * sw / w, py = sy + j * sh / h;
        if (px < 0 || py < 0 || px >= bw || py >= bh) continue;
        const u8 *row = bits + (i64)(bi[2] > 0 ? bh - 1 - py : py) * pitch;
        u32 v;
        switch (bpp) {
        case 32: memcpy(&v, row + px * 4, 4); break;
        case 24: v = (u32)row[px * 3 + 2] << 16 | (u32)row[px * 3 + 1] << 8 | row[px * 3]; break;
        case 8: v = pal[row[px]]; break;
        case 4: v = pal[row[px / 2] >> (px & 1 ? 0 : 4) & 15]; break;
        case 1: v = pal[row[px / 8] >> (7 - px % 8) & 1]; break;
        default: return 0;
        }
        put_px(&d, x + i, y + j, v | 0xFF000000u);
    }
    dst_close(&d);
    return (u64)sh;
}
API(StretchDIBits) { return dib_draw(c, gdi(A(0), G_DC), I(1), I(2), I(3), I(4), I(5), I(6), I(7), I(8), P(u8, 9), P(i32, 10)); }
API(SetDIBitsToDevice) { i32 *bi = P(i32, 10); int h = I(4); return bi ? dib_draw(c, gdi(A(0), G_DC), I(1), I(2), I(3), h, I(5), abs(bi[2]) - h - I(6), I(3), h, P(u8, 9), bi) : 0; }
API(GetDIBits) {
    Gdi *b = gdi(A(1), G_BITMAP);
    i32 *bi = P(i32, 5);
    if (!b || !bi) return 0;
    if (!A(4)) { bi[1] = b->bm.w; bi[2] = b->bm.h; ((u16 *)(void *)bi)[6] = 1; if (!((u16 *)(void *)bi)[7]) ((u16 *)(void *)bi)[7] = 32; bi[4] = 0; bi[5] = b->bm.w * b->bm.h * 4; return (u64)b->bm.h; }
    int bpp = ((u16 *)(void *)bi)[7], pitch = (b->bm.w * bpp / 8 + 3) & ~3;
    if (bpp != 32 && bpp != 24) return 0;
    bm_in(b);
    for (u32 k = 0; k < U(3) && (int)(U(2) + k) < b->bm.h; k++) { int y = (int)(U(2) + k); u8 *o = P(u8, 4) + (i64)k * pitch; const u32 *s = b->bm.px + (i64)(bi[2] > 0 ? b->bm.h - 1 - y : y) * b->bm.stride; for (int x = 0; x < b->bm.w; x++) memcpy(o + x * bpp / 8, s + x, (size_t)bpp / 8); }
    return U(3);
}
API(SelectObject) {
    Gdi *dc = gdi(A(0), G_DC), *g = gdi(A(1), 0), *o = NULL;
    if (!dc || !g) return 0;
    switch (g->type) {
    case G_PEN: o = dc->pen; dc->pen = g; break;
    case G_BRUSH: o = dc->brush; dc->brush = g; break;
    case G_FONT: o = dc->fnt; dc->fnt = g; break;
    case G_BITMAP: {
        if (dc->wnd) return 0;
        static Gdi *dflt;           /* stands for the 1x1 bitmap a new memory DC has */
        if (!dflt) { dflt = gnew(G_BITMAP); dflt->stock = true; dflt->bm.px = need(calloc(1, 4)); dflt->bm.w = dflt->bm.h = dflt->bm.stride = 1; gdi_add(dflt); }
        if (dc->own) { free(dc->sbm->bm.px); free(dc->sbm); dc->own = false; dc->sbm = dflt; }
        o = dc->sbm; dc->sbm = g; break;
    }
    case G_RGN: dc->clip = (PsClip){g->l, g->t, g->r, g->b}; return 2;
    }
    return o ? gdi_handle(o) : 0;
}
API(DeleteObject) {
    u64 h = A(0);
    u32 idx = ((u32)h - 0x01000000u) / 4;
    u64 sp7 = stock(7), sb0 = stock(0), sf13 = stock(13);
    pthread_mutex_lock(&g_gl);
    Gdi *g = idx < 16384 ? g_gdi[idx] : NULL;
    if (!g) { pthread_mutex_unlock(&g_gl); return 0; }
    if (g->stock) { pthread_mutex_unlock(&g_gl); return 1; }
    Gdi *dp = g_gdi[((u32)sp7 - 0x01000000u) / 4];
    Gdi *db = g_gdi[((u32)sb0 - 0x01000000u) / 4];
    Gdi *df = g_gdi[((u32)sf13 - 0x01000000u) / 4];
    g_gdi[idx] = NULL;
    for (u32 i = 1; i < 16384; i++) {
        Gdi *k = g_gdi[i];
        if (!k) continue;
        if (k->type == G_DC) {
            if (k->pen == g) k->pen = dp;
            if (k->brush == g) k->brush = db;
            if (k->fnt == g) k->fnt = df;
            if (k->sbm == g) k->sbm = NULL;
            for (DcSave *s = k->saves; s; s = s->prev) {
                if (s->pen == g) s->pen = dp;
                if (s->brush == g) s->brush = db;
                if (s->fnt == g) s->fnt = df;
            }
        }
        if (k->pat == g) k->pat = NULL;
    }
    pthread_mutex_unlock(&g_gl);
    if (g->type == G_BITMAP && !(g->bits && g->bpp == 32)) free(g->bm.px);
    if (g->bits) free(g->bpp == 32 ? (g->bm.stride < 0 ? (u8 *)(g->bm.px + (i64)(g->bm.h - 1) * g->bm.stride) : (u8 *)g->bm.px) : g->pitch < 0 ? g->bits + (i64)(g->bm.h - 1) * g->pitch : g->bits);
    free(g);
    return 1;
}
API(GetStockObject) { return U(0) < 20 ? stock(U(0)) : 0; }
API(GetSysColor) { return sys_color(U(0)); }
API(GetSysColorBrush) { return stock(32 + U(0)); }
API(CreateSolidBrush) { Gdi *g = gnew(G_BRUSH); g->color = U(0) & 0xFFFFFF; return gdi_add(g); }
API(CreateHatchBrush) { Gdi *g = gnew(G_BRUSH); g->color = U(1) & 0xFFFFFF; return gdi_add(g); }
API(CreatePatternBrush) { Gdi *b = gdi(A(0), G_BITMAP), *g = gnew(G_BRUSH); g->pat = b; return gdi_add(g); }
API(CreateBrushIndirect) { u32 *p = P(u32, 0); Gdi *g = gnew(G_BRUSH); g->color = p[1] & 0xFFFFFF; g->null = p[0] == 1; return gdi_add(g); }
API(CreatePen) { Gdi *g = gnew(G_PEN); g->style = I(0); g->null = I(0) == 5; g->width = I(1); g->color = U(2) & 0xFFFFFF; return gdi_add(g); }
static u64 font_new(Cpu *c, bool w, int h, int wt, bool it, bool ul, bool fixed, u64 face) { Gdi *g = gnew(G_FONT); char *f = str_in(c, w, face); g->font.height = h < 0 ? -h * 4 / 3 : h ? h : 16; g->font.weight = wt ? wt : 400; g->font.italic = it; g->font.underline = ul; if (f) snprintf(g->font.face, sizeof g->font.face, "%s", f); g->font.fixed = fixed || (f && (strcasestr(f, "courier") || strcasestr(f, "consol") || strcasestr(f, "mono"))); return gdi_add(g); }
AW(CreateFont) { return font_new(c, W, I(0), I(4), I(5), I(6), (U(12) & 3) == 1, A(13)); }
AW(CreateFontIndirect) { i32 *f = P(i32, 0); u8 *b = P(u8, 0); return font_new(c, W, f[0], f[4], b[20], b[21], (b[27] & 3) == 1, A(0) + 28); }
AW(GetObject) {
    Gdi *g = gdi(A(0), 0);
    u8 *o = P(u8, 2);
    if (!g) return 0;
    if (g->type == G_BITMAP) { if (!o) return 32; i32 v[4] = {0, g->bm.w, g->bm.h, ((g->bm.w * g->bpp + 15) / 16) * 2}; memset(o, 0, 32); memcpy(o, v, 16); u16 k[2] = {1, (u16)g->bpp}; memcpy(o + 16, k, 4); if (g->bits) { u64 b = g->bm.stride < 0 ? (u64)(g->bm.px + (i64)(g->bm.h - 1) * g->bm.stride) : (u64)g->bits; memcpy(o + 24, &b, 8); } return 32; }
    if (g->type == G_FONT) { u32 n = W ? 92 : 60; if (!o) return n; memset(o, 0, n); i32 v[5] = {-g->font.height * 3 / 4, 0, 0, 0, g->font.weight}; memcpy(o, v, 20); o[20] = g->font.italic; o[21] = g->font.underline; str_cut(W, (u64)(o + 28), 32, g->font.face); return n; }
    if (g->type == G_BRUSH) { if (o) { memset(o, 0, 16); memcpy(o + 4, &g->color, 4); } return 16; }
    if (g->type == G_PEN) { if (o) { i32 v[4] = {g->style, g->width, 0, (i32)g->color}; memcpy(o, v, 16); } return 16; }
    return 0;
}
API(FillRect) { DC(0); i32 *r = P(i32, 1); u64 b = A(2); Gdi *br = b && b <= 31 ? gdi(stock(32 + (u32)b - 1), 0) : gdi(b, G_BRUSH); fill(&d, r[0], r[1], r[2], r[3], br); dst_close(&d); return 1; }
API(FrameRect) { DC(0); i32 *r = P(i32, 1); Gdi *b = gdi(A(2), G_BRUSH); if (b) { Gdi p = {.type = G_PEN, .color = b->color, .width = 1}; outline(&d, r[0], r[1], r[2], r[3], &p); } dst_close(&d); return 1; }
API(InvertRect) { DC(0); i32 *r = P(i32, 1); for (int y = r[1] + d.oy; y < r[3] + d.oy; y++) for (int x = r[0] + d.ox; x < r[2] + d.ox; x++) if (x >= d.clip.l && x < d.clip.r && y >= d.clip.t && y < d.clip.b) d.bm->px[(i64)y * d.bm->stride + x] ^= 0xFFFFFF; dst_close(&d); return 1; }
API(Rectangle) { DC(0); fill(&d, I(1), I(2), I(3), I(4), dc->brush); outline(&d, I(1), I(2), I(3), I(4), dc->pen); dst_close(&d); return 1; }
API(RoundRect) {
    DC(0);
    int l = I(1), t = I(2), r = I(3), b = I(4), rw = I(5), rh = I(6);
    if (l > r) { int z = l; l = r; r = z; }
    if (t > b) { int z = t; t = b; b = z; }
    double rx = rw / 2.0, ry = rh / 2.0, hw = (r - l) / 2.0, hh = (b - t) / 2.0;
    if (rx <= 0 || ry <= 0) { fill(&d, l, t, r, b, dc->brush); outline(&d, l, t, r, b, dc->pen); dst_close(&d); return 1; }
    if (rx > hw) rx = hw;
    if (ry > hh) ry = hh;
    const Gdi *br = dc->brush, *p = dc->pen;
    int pw = p && !p->null ? (p->width > 1 ? p->width : 1) : 0;
    for (int y = t; y < b; y++) for (int x = l; x < r; x++) {
        double dx = 0, dy = 0;
        if (x < l + rx) dx = (l + rx) - (x + 0.5);
        else if (x >= r - rx) dx = (x + 0.5) - (r - rx);
        if (y < t + ry) dy = (t + ry) - (y + 0.5);
        else if (y >= b - ry) dy = (y + 0.5) - (b - ry);
        if (dx > 0 && dy > 0 && (dx * dx / (rx * rx) + dy * dy / (ry * ry) > 1.0)) continue;
        bool edge = false;
        if (pw) {
            if (dx > 0 && dy > 0) {
                double irx = rx - pw, iry = ry - pw;
                edge = irx <= 0 || iry <= 0 || (dx * dx / (irx * irx) + dy * dy / (iry * iry) > 1.0);
            } else {
                edge = (x < l + pw || x >= r - pw || y < t + pw || y >= b - pw);
            }
        }
        if (edge) put_px(&d, x, y, px_of(p->color));
        else if (br && !br->null) put_px(&d, x, y, brush_px(br, x, y));
    }
    dst_close(&d);
    return 1;
}
API(Ellipse) { DC(0); ellipse(&d, I(1), I(2), I(3), I(4), dc->brush, dc->pen); dst_close(&d); return 1; }
API(Polygon) { DC(0); polygon(&d, P(i32, 1), I(2), dc->brush, dc->pen); dst_close(&d); return 1; }
API(Polyline) { DC(0); i32 *v = P(i32, 1); for (int i = 0; i + 1 < I(2); i++) line(&d, v[2 * i], v[2 * i + 1], v[2 * i + 2], v[2 * i + 3], dc->pen); dst_close(&d); return 1; }
API(MoveToEx) { Gdi *g = gdi(A(0), G_DC); if (!g) return 0; i32 *p = P(i32, 3); if (p) { p[0] = g->cx; p[1] = g->cy; } g->cx = I(1); g->cy = I(2); return 1; }
API(LineTo) { DC(0); line(&d, dc->cx, dc->cy, I(1), I(2), dc->pen); dc->cx = I(1); dc->cy = I(2); dst_close(&d); return 1; }
API(SetPixel) { DC(0); put_px(&d, I(1), I(2), px_of(U(3))); dst_close(&d); return U(3) & 0xFFFFFF; }
API(SetPixelV) { return api_SetPixel(c) | 1; }
API(GetPixel) { Gdi *dc = gdi(A(0), G_DC); Dst d; if (!dc || !dst_open(dc, &d)) return 0xFFFFFFFF; int x = I(1) + d.ox, y = I(2) + d.oy; return x < d.clip.l || x >= d.clip.r || y < d.clip.t || y >= d.clip.b ? 0xFFFFFFFF : cr_of(d.bm->px[(i64)y * d.bm->stride + x]); }
static u64 blit(Gdi *dc, int x, int y, int w, int h, Gdi *sdc, int sx, int sy, int sw, int sh, u32 rop, int alpha, i64 key) {
    Dst d, s = {0};
    bool src = sdc && dst_open(sdc, &s);
    if (!dc || !dst_open(dc, &d) || !w || !h || (!src && (rop == 0x00CC0020))) return 0;
    bool flipx = (w < 0) != (sw < 0), flipy = (h < 0) != (sh < 0);
    if (w < 0) { x += w; w = -w; }
    if (h < 0) { y += h; h = -h; }
    if (sw < 0) { sx += sw; sw = -sw; }
    if (sh < 0) { sy += sh; sh = -sh; }
    if (!sw) sw = w;
    if (!sh) sh = h;
    u32 *row = need(malloc((size_t)w * (size_t)h * 4)); /* a copy first, so overlapping areas are right */
    for (int j = 0; j < h && src; j++) for (int i = 0; i < w; i++) {
        int si = flipx ? (w - 1 - i) : i, sj = flipy ? (h - 1 - j) : j;
        int px = sx + (int)((i64)si * sw / w) + s.ox, py = sy + (int)((i64)sj * sh / h) + s.oy;
        row[j * w + i] = px >= 0 && py >= 0 && px < s.bm->w && py < s.bm->h ? s.bm->px[(i64)py * s.bm->stride + px] : 0;
    }
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int tx = x + i + d.ox, ty = y + j + d.oy;
        if (tx < d.clip.l || tx >= d.clip.r || ty < d.clip.t || ty >= d.clip.b) continue;
        u32 *o = &d.bm->px[(i64)ty * d.bm->stride + tx], v = src ? row[j * w + i] : 0, k = *o;
        if (key >= 0 && cr_of(v) == (u32)key) continue;
        if (alpha >= 0) { /* bit 8: the source carries its own transparency */
            u32 a = (u32)(alpha & 255), pa = alpha & 256 ? v >> 24 : 255, r = 0;
            for (int n = 0; n < 24; n += 8) { u32 q = ((v >> n & 255) * a + (k >> n & 255) * (255 - pa * a / 255)) / 255; r |= (q > 255 ? 255 : q) << n; }
            *o = r | 0xFF000000u;
            continue;
        }
        switch (rop) {
        case 0x00CC0020: k = v; break; case 0x00EE0086: k |= v; break; case 0x008800C6: k &= v; break; case 0x00660046: k ^= v & 0xFFFFFF; break; case 0x00330008: k = ~v; break; case 0x00440328: k = v & ~k; break; case 0x00220326: k &= ~v; break;
        case 0x00550009: k = ~k; break; case 0x00000042: k = 0; break; case 0x00FF0062: k = 0xFFFFFF; break; case 0x00F00021: if (dc->brush && !dc->brush->null) k = brush_px(dc->brush, x + i, y + j); break; case 0x005A0049: k ^= dc->brush ? px_of(dc->brush->color) & 0xFFFFFF : 0; break;
        default: k = v;
        }
        *o = rop == 0x00CC0020 ? k : k | 0xFF000000u;
    }
    free(row);
    dst_close(&d);
    return 1;
}
API(BitBlt) { return blit(gdi(A(0), G_DC), I(1), I(2), I(3), I(4), gdi(A(5), G_DC), I(6), I(7), I(3), I(4), U(8), -1, -1); }
API(PatBlt) { return blit(gdi(A(0), G_DC), I(1), I(2), I(3), I(4), NULL, 0, 0, 1, 1, U(5), -1, -1); }
API(StretchBlt) { return blit(gdi(A(0), G_DC), I(1), I(2), I(3), I(4), gdi(A(5), G_DC), I(6), I(7), I(8), I(9), U(10), -1, -1); }
API(GdiAlphaBlend) { u32 f = U(10); return blit(gdi(A(0), G_DC), I(1), I(2), I(3), I(4), gdi(A(5), G_DC), I(6), I(7), I(8), I(9), 0x00CC0020, (int)((f >> 16 & 255) | (f >> 24 ? 256 : 0)), -1); }
ALIAS(AlphaBlend, GdiAlphaBlend)
API(GdiTransparentBlt) { return blit(gdi(A(0), G_DC), I(1), I(2), I(3), I(4), gdi(A(5), G_DC), I(6), I(7), I(8), I(9), 0x00CC0020, -1, U(10) & 0xFFFFFF); }
ALIAS(TransparentBlt, GdiTransparentBlt)
#define DCSET(N, F) API(N) { Gdi *g = gdi(A(0), G_DC); if (!g) return 0; u64 o = (u64)(u32)g->F; g->F = (__typeof__(g->F))U(1); return o; }
DCSET(SetBkMode, bkmode) DCSET(SetTextColor, text) DCSET(SetBkColor, back) DCSET(SetTextAlign, align)
#define DCGET(N, F) API(N) { Gdi *g = gdi(A(0), G_DC); return g ? (u64)(u32)g->F : 0; }
DCGET(GetBkMode, bkmode) DCGET(GetTextColor, text) DCGET(GetBkColor, back) DCGET(GetTextAlign, align)
CONST(SetMapMode, 1) CONST(SetStretchBltMode, 1) CONST(SetGraphicsMode, 1) CONST(SetBrushOrgEx, 1) CONST(GdiFlush, 1) CONST(SetPolyFillMode, 1) CONST(SetArcDirection, 1) CONST(GetLayout, 0) CONST(SetLayout, 0)
API(SaveDC) {
    Gdi *g = gdi(A(0), G_DC);
    if (!g) return 0;
    DcSave *s = need(calloc(1, sizeof *s));
    s->prev = g->saves; s->pen = g->pen; s->brush = g->brush; s->fnt = g->fnt;
    s->ox = g->ox; s->oy = g->oy; s->cx = g->cx; s->cy = g->cy;
    s->bkmode = g->bkmode; s->align = g->align; s->clip = g->clip; s->text = g->text; s->back = g->back;
    g->saves = s;
    return (u64)(++g->saved);
}
API(RestoreDC) {
    Gdi *g = gdi(A(0), G_DC);
    int n = I(1);
    if (!g || !n || !g->saved) return 0;
    int pops = n < 0 ? -n : (g->saved - n + 1);
    if (pops <= 0 || pops > g->saved) return 0;
    DcSave *last = NULL;
    for (int i = 0; i < pops && g->saves; i++) {
        free(last);
        last = g->saves;
        g->saves = last->prev;
        g->saved--;
    }
    if (last) {
        g->pen = last->pen; g->brush = last->brush; g->fnt = last->fnt;
        g->ox = last->ox; g->oy = last->oy; g->cx = last->cx; g->cy = last->cy;
        g->bkmode = last->bkmode; g->align = last->align; g->clip = last->clip; g->text = last->text; g->back = last->back;
        free(last);
    }
    return 1;
}
API(SetViewportOrgEx) { Gdi *g = gdi(A(0), G_DC); if (!g) return 0; i32 *p = P(i32, 3); if (p) { p[0] = g->ox; p[1] = g->oy; } g->ox = I(1); g->oy = I(2); return 1; }
API(OffsetViewportOrgEx) { Gdi *g = gdi(A(0), G_DC); if (!g) return 0; i32 *p = P(i32, 3); if (p) { p[0] = g->ox; p[1] = g->oy; } g->ox += I(1); g->oy += I(2); return 1; }
API(GetDeviceCaps) { switch (I(1)) { case 8: return 1920; case 10: return 1080; case 12: return 32; case 14: return 1; case 88: case 90: return 96; case 4: return 508; case 6: return 286; case 38: return 0x7E99; case 24: return (u64)-1; } return 0; }
API(CreateRectRgn) { Gdi *g = gnew(G_RGN); g->l = I(0); g->t = I(1); g->r = I(2); g->b = I(3); return gdi_add(g); }
API(CreateRectRgnIndirect) { i32 *p = P(i32, 0); Gdi *g = gnew(G_RGN); g->l = p[0]; g->t = p[1]; g->r = p[2]; g->b = p[3]; return gdi_add(g); }
API(SelectClipRgn) { Gdi *dc = gdi(A(0), G_DC), *g = gdi(A(1), G_RGN); if (!dc) return 0; dc->clip = g ? (PsClip){g->l, g->t, g->r, g->b} : (PsClip){0, 0, 0, 0}; return 2; }
API(IntersectClipRect) { Gdi *dc = gdi(A(0), G_DC); if (!dc) return 0; PsClip k = {I(1), I(2), I(3), I(4)}, *o = &dc->clip; if (o->r > o->l) { if (o->l > k.l) k.l = o->l; if (o->t > k.t) k.t = o->t; if (o->r < k.r) k.r = o->r; if (o->b < k.b) k.b = o->b; } *o = k; return 2; }
API(GetClipBox) { DC(0); i32 *r = P(i32, 1); r[0] = d.clip.l - d.ox; r[1] = d.clip.t - d.oy; r[2] = d.clip.r - d.ox; r[3] = d.clip.b - d.oy; return 2; }
static void text_at(Gdi *dc, Dst *d, const u16 *s, int n, int x, int y, const i32 *box, bool opaque) {
    int w, h, a;
    ps_text_size(&dc->fnt->font, s, n, &w, &h, &a);
    if (dc->align & 2) x -= (dc->align & 6) == 6 ? w / 2 : w;
    if ((dc->align & 24) == 24) y -= a; else if (dc->align & 8) y -= h;
    if (box && opaque) fill_cr(d, box[0], box[1], box[2], box[3], dc->back);
    else if (dc->bkmode == 2) fill_cr(d, x, y, x + w, y + h, dc->back);
    ps_text_draw(d->bm, &dc->fnt->font, s, n, x + d->ox, y + d->oy, px_of(dc->text), d->clip);
}
static const u16 *text_in(Cpu *c, bool w, u64 p, i64 *n) { if (w) { if (*n < 0) *n = p ? (i64)len16((u16 *)p) : 0; return (u16 *)p; } char *s = str_n(c, false, p, *n); u32 k = str_units(true, s); u16 *o = (u16 *)(void *)tmp(c, k * 2); ps_utf8_to_16(s, -1, o, k); *n = k - 1; return o; }
AW(TextOut) { DC(0); i64 n = I(4); const u16 *s = text_in(c, W, A(3), &n); text_at(dc, &d, s, (int)n, I(1), I(2), NULL, false); dst_close(&d); return 1; }
AW(ExtTextOut) { DC(0); i64 n = U(6); const u16 *s = n ? text_in(c, W, A(5), &n) : (const u16 *)u""; i32 *box = P(i32, 4); if ((U(3) & 4) && box) { int cl = box[0] + d.ox, ct = box[1] + d.oy, cr = box[2] + d.ox, cb = box[3] + d.oy; if (cl > d.clip.l) d.clip.l = cl; if (ct > d.clip.t) d.clip.t = ct; if (cr < d.clip.r) d.clip.r = cr; if (cb < d.clip.b) d.clip.b = cb; } if (U(3) & 2 && !n && box) fill_cr(&d, box[0], box[1], box[2], box[3], dc->back); else text_at(dc, &d, s, (int)n, I(1), I(2), box, U(3) & 2); dst_close(&d); return 1; }
static int draw_text(Gdi *dc, Dst *d, const u16 *s, i64 n, i32 *r, u32 f) {
    PsFont *fn = &dc->fnt->font;
    int lh, a, w, wide = 0, y = r[1], rows = 0;
    struct { int at, n, w; } ln[256];
    ps_text_size(fn, s, 0, &w, &lh, &a);
    for (int i = 0; i <= n && rows < 256;) {
        int e = i;
        while (e < n && s[e] != '\n' && s[e] != '\r') e++;
        if (f & 32) while (e < n) e++;                       /* DT_SINGLELINE */
        int end = e, start = i;
        ps_text_size(fn, s + start, end - start, &w, &a, &a);
        while ((f & 16) && w > r[2] - r[0] && rows < 255) {  /* DT_WORDBREAK */
            int k = end;
            while (k > start) { int p = k - 1; while (p > start && s[p] != ' ') p--; if (p == start) break; k = p; ps_text_size(fn, s + start, k - start, &w, &a, &a); if (w <= r[2] - r[0]) break; }
            if (k == start || k == end) break;
            ln[rows].at = start; ln[rows].n = k - start; ln[rows++].w = w;
            start = k + 1;
            ps_text_size(fn, s + start, end - start, &w, &a, &a);
        }
        ln[rows].at = start; ln[rows].n = end - start; ln[rows++].w = w;
        i = e;
        if (i >= n) break;
        if (s[i] == '\r') i++;
        if (i < n && s[i] == '\n') i++;
    }
    for (int i = 0; i < rows; i++) if (ln[i].w > wide) wide = ln[i].w;
    int tot = rows * lh;
    if (f & 0x400) { r[2] = r[0] + wide; r[3] = r[1] + tot; return tot; }
    if (f & 32) { if (f & 4) y = r[1] + (r[3] - r[1] - tot) / 2; else if (f & 8) y = r[3] - tot; }
    PsClip keep = d->clip, *k = &d->clip;
    if (!(f & 0x100)) { if (r[0] + d->ox > k->l) k->l = r[0] + d->ox; if (r[1] + d->oy > k->t) k->t = r[1] + d->oy; if (r[2] + d->ox < k->r) k->r = r[2] + d->ox; if (r[3] + d->oy < k->b) k->b = r[3] + d->oy; }
    int al = dc->align;
    dc->align = 0;
    for (int i = 0; i < rows; i++) {
        int x = f & 1 ? r[0] + (r[2] - r[0] - ln[i].w) / 2 : f & 2 ? r[2] - ln[i].w : r[0];
        u16 *t = need(malloc((size_t)ln[i].n * 2 + 2));
        int m = 0;
        for (int q = 0; q < ln[i].n; q++) { u16 ch = s[ln[i].at + q]; if (ch == '&' && !(f & 0x800)) { if (q + 1 < ln[i].n && s[ln[i].at + q + 1] == '&') q++; else continue; } t[m++] = ch; }
        text_at(dc, d, t, m, x, y + i * lh, NULL, false);
        free(t);
    }
    dc->align = al;
    *k = keep;
    return tot;
}
AW(DrawText) { DC(0); i64 n = I(2); const u16 *s = text_in(c, W, A(1), &n); int h = draw_text(dc, &d, s, n, P(i32, 3), U(4)); dst_close(&d); return (u32)h; }
AW(DrawTextEx) { DC(0); i64 n = I(2); const u16 *s = text_in(c, W, A(1), &n); int h = draw_text(dc, &d, s, n, P(i32, 3), U(4)); dst_close(&d); return (u32)h; }
AW(GetTextExtentPoint32) { Gdi *dc = gdi(A(0), G_DC); if (!dc) return 0; i64 n = I(2); const u16 *s = text_in(c, W, A(1), &n); int w, h, a; ps_text_size(&dc->fnt->font, s, (int)n, &w, &h, &a); P(i32, 3)[0] = w; P(i32, 3)[1] = h; return 1; }
ALIAS(GetTextExtentPointW, GetTextExtentPoint32W)
AW(GetTextMetrics) { Gdi *dc = gdi(A(0), G_DC); if (!dc) return 0; int w, h, a; u16 x[] = {'x'}; ps_text_size(&dc->fnt->font, x, 1, &w, &h, &a); u8 *o = P(u8, 1); memset(o, 0, W ? 60 : 56); i32 v[11] = {h, a, h - a, 0, 0, w, w * 2, dc->fnt->font.weight, 0, 96, 96}; memcpy(o, v, 44); return 1; }
CONST(AddFontResourceW, 1) CONST(AddFontMemResourceEx, 1) CONST(RemoveFontResourceW, 1) CONST(EnumFontFamiliesExW, 1)

/* ==== windows and messages ==== */
typedef struct Msg { u64 h; u32 m, pad; u64 w, l; u32 time; i32 x, y, pad2; } Msg;
typedef struct Sent { Msg m; u64 r; bool done; struct Sent *next; } Sent;
typedef struct Queue { Msg q[1024]; u32 at, n; bool quit; i32 code; Sent *sent; } Queue;
typedef struct Timer { u64 h, id, proc, due; u32 ms; Cpu *owner; bool used; } Timer;
static Timer g_timers[64];
static pthread_mutex_t g_ul = PTHREAD_MUTEX_INITIALIZER;
static PsCond g_uc = PS_COND_INIT;
static u64 g_focus, g_capture, g_active;
static bool g_closing, g_shot_done;
static i32 g_mouse[2];
typedef struct Class { char *name; u64 proc, brush, cursor, icon, inst, menu; u32 style, extra, atom, cextra; bool ctl; struct Class *next; } Class;
static Class *g_classes;
static Queue *queue(Cpu *c) { if (!c->user) c->user = need(calloc(1, sizeof(Queue))); return c->user; }
static bool post_held(Cpu *owner, Msg m) { Queue *q = queue(owner); bool ok = q->n < 1024; if (ok) { m.time = (u32)(now_ns() / 1000000); m.x = g_mouse[0]; m.y = g_mouse[1]; q->q[(q->at + q->n++) % 1024] = m; } ps_cond_broadcast(&g_uc); return ok; } /* under g_ul */
static void wake_gui_waiters(void) {
    pthread_mutex_lock(&g_lock);
    wake_waiters();
    pthread_mutex_unlock(&g_lock);
}
static bool post(Cpu *owner, Msg m) {
    pthread_mutex_lock(&g_ul);
    bool ok = post_held(owner,m);
    pthread_mutex_unlock(&g_ul);
    wake_gui_waiters();
    return ok;
}
static u64 call_proc(Cpu *c, u64 proc, u64 h, u32 m, u64 w, u64 l) {
    /* Built-in window procedures are host callbacks, not PE32 imports.
     * Supply the four arguments explicitly rather than reusing the active
     * import's unrelated (possibly shorter) array. */
    if (ps_bias && proc >= PS_THUNK_BASE) {
        u64 *saved = c->args32, args[] = {h, m, w, l};
        c->args32 = args;
        u64 result = PS_CALL(c, proc, h, m, w, l);
        c->args32 = saved;
        return result;
    }
    return PS_CALL(c, proc, h, m, w, l);
}
static u64 send_msg(Cpu *c, Wnd *w, u32 m, u64 wp, u64 lp) {
    if (!w) return 0;
    if (w->owner == c) return call_proc(c, w->proc, w->h, m, wp, lp);
    Sent s = {.m = {.h = w->h, .m = m, .w = wp, .l = lp}};
    pthread_mutex_lock(&g_ul);
    Queue *q = queue(w->owner);
    s.next = q->sent; q->sent = &s;
    ps_cond_broadcast(&g_uc);
    pthread_mutex_unlock(&g_ul);
    wake_gui_waiters();
    pthread_mutex_lock(&g_ul);
    while (!s.done && !w->dead) ps_cond_wait(&g_uc,&g_ul);
    for (Sent **p = &q->sent; *p; p = &(*p)->next) if (*p == &s) { *p = s.next; break; }
    pthread_mutex_unlock(&g_ul);
    return s.r;
}
static void run_sent(Cpu *c) { for (;;) { pthread_mutex_lock(&g_ul); Queue *q = queue(c); Sent *s = q->sent; if (s) q->sent = s->next; pthread_mutex_unlock(&g_ul); if (!s) return; Wnd *w = wnd(s->m.h); u64 r = w ? call_proc(c, w->proc, w->h, s->m.m, s->m.w, s->m.l) : 0; pthread_mutex_lock(&g_ul); s->r = r; s->done = true; ps_cond_broadcast(&g_uc); pthread_mutex_unlock(&g_ul); } }
static void write_png(const char *path, const u32 *px, int w, int h, int stride);
static void snapshot_with_menubar(Wnd *w);
static void headless_script_step(Cpu *c, u64 now_ns_val);
static void wext_clear(Wnd *w);
static bool ctl_ext_proc(Cpu *c, Wnd *w, u32 m, u64 wp, u64 lp, u64 *out_r);
static u64 load_menu_res(Module *m, u64 name, bool wide);
static u64 load_accel_impl(Cpu *c, bool W);
static u64 is_dialog_msg_impl(Cpu *c);
static u64 set_scroll_info_impl(Cpu *c);
static u64 get_scroll_info_impl(Cpu *c);
static u64 scroll_window_ex_impl(Cpu *c);
static u64 draw_edge_impl(Cpu *c);
static u64 draw_focus_rect_impl(Cpu *c);
static u64 draw_frame_control_impl(Cpu *c);
static u64 load_image_impl(Cpu *c, bool W);
static u64 load_bitmap_impl(Cpu *c, bool W);
static u64 draw_icon_impl(Cpu *c, Gdi *dc, int x, int y, Gdi *ico, int w, int h);
static u64 set_menu_item_info_impl(Cpu *c, bool W);
static u64 ux_open_theme(Cpu *c);
static u64 ux_close_theme(Cpu *c);
static void snapshot(void) { /* the frontmost visible window */
    for (int i = MAXW - 1; i >= 0; i--) { Wnd *w = g_wnd[i]; if (!w || w->dead || w->parent || !w->shown || w->state == 1 || !w->bm.px) continue; snapshot_with_menubar(w); return; }
}
static void shot_write(void) { if (ps_opt.screenshot && !g_shot_done) { g_shot_done = true; if (!g_shot) snapshot(); if (g_shot) write_png(ps_opt.screenshot, g_shot, g_shot_w, g_shot_h, g_shot_w); else fprintf(stderr, "picosoft: the program showed no window, so there is no screenshot\n"); } }
static bool msg_only(const Wnd *w) { return w->parent_h == (u64)-3; }
static bool visible(const Wnd *w) { for (; w; w = w->parent) if (!w->shown) return false; return true; }
/* Next message for this thread. Order: sent, posted, quit, paint, timers. */
static int next_msg(Cpu *c, Msg *o, Wnd *only, u32 lo, u32 hi, bool take, bool wait) {
    static _Thread_local u64 idle;
    for (;;) {
        run_sent(c);
        Queue *q = queue(c);
        u64 t = now_ns(), due = ~0ull;
        pthread_mutex_lock(&g_ul);
        for (u32 i = 0; i < q->n; i++) {
            Msg m = q->q[(q->at + i) % 1024];
            if ((only && m.h != only->h) || ((lo || hi) && (m.m < lo || m.m > hi))) continue;
            if (take) { for (u32 k = i; k + 1 < q->n; k++) q->q[(q->at + k) % 1024] = q->q[(q->at + k + 1) % 1024]; q->n--; }
            pthread_mutex_unlock(&g_ul);
            *o = m;
            return m.m != 0x12; /* WM_QUIT can be posted too */
        }
        if (q->quit) { if (take) q->quit = false; pthread_mutex_unlock(&g_ul); *o = (Msg){.m = 0x12, .w = (u64)(u32)q->code}; return 0; }
        pthread_mutex_unlock(&g_ul);
        for (int i = 0; i < MAXW; i++) { Wnd *w = g_wnd[i]; if (w && !w->dead && w->dirty && w->owner == c && visible(w) && (!only || only == w) && !(lo && (lo > 15 || hi < 15))) { *o = (Msg){.h = w->h, .m = 0x0F, .time = (u32)(t / 1000000)}; return 1; } }
        for (int i = 0; i < 64; i++) { Timer *k = &g_timers[i]; if (!k->used || k->owner != c) continue; if (t >= k->due) { if (take) k->due = t + (u64)(k->ms ? k->ms : 1) * 1000000; *o = (Msg){.h = k->h, .m = 0x113, .w = k->id, .l = k->proc, .time = (u32)(t / 1000000)}; return 1; } if (k->due < due) due = k->due; }
        if (!wait) return -1;
        if (ps_opt.headless && getenv("PICOSOFT_HEADLESS_SCRIPT")) { headless_script_step(c, t); if (due == ~0ull || t + 50000000ULL < due) due = t + 50000000ULL; }
        if (ps_opt.headless && ps_opt.screenshot && !getenv("PICOSOFT_HEADLESS_SCRIPT")) { /* nobody will click: take the picture once things are quiet, then close */
            if (!idle) idle = t;
            if (due == ~0ull || t - idle > 500000000) {
                if (!g_closing) { g_closing = true; snapshot(); shot_write(); for (int i = 0; i < MAXW; i++) if (g_wnd[i] && !g_wnd[i]->dead && !g_wnd[i]->parent) post(g_wnd[i]->owner, (Msg){.h = g_wnd[i]->h, .m = 0x10}); continue; }
                ps_exit(0);
            }
            if (idle + 500000000 < due) due = idle + 500000001;
        }
        pthread_mutex_lock(&g_ul);
        if (!q->n && !q->quit && !q->sent) cond_wait_ns(&g_uc, &g_ul, due == ~0ull ? due : due > t ? due - t : 1);
        pthread_mutex_unlock(&g_ul);
    }
}
API(GetMessageW) { Wnd *w = A(1) && A(1) < ~0ull - 1 ? wnd(A(1)) : NULL; if (A(1) && A(1) < ~0ull - 1 && !w) { set_err(c, 1400); return (u64)-1; } return (u32)next_msg(c, P(Msg, 0), w, U(2), U(3), true, true); }
ALIAS(GetMessageA, GetMessageW)
API(PeekMessageW) { int r = next_msg(c, P(Msg, 0), A(1) && A(1) < ~0ull - 1 ? wnd(A(1)) : NULL, U(2), U(3), U(4) & 1, false); if (r < 0 && (U(4) & 1)) sched_yield(); return r >= 0; }
ALIAS(PeekMessageA, PeekMessageW)
API(WaitMessage) { Msg m; next_msg(c, &m, NULL, 0, 0, false, true); return 1; }
/* Called under g_lock. Queue producers signal g_cond after releasing
 * g_ul, so a post cannot be lost between the test and the sleep. */
static bool message_ready(Cpu *c, u32 mask, u64 *due) {
    pthread_mutex_lock(&g_ul);
    Queue *q = queue(c);
    bool ok = q->quit || (q->sent && (mask & 0x40));
    for (u32 i=0; i<q->n && !ok; i++) {
        u32 id = q->q[(q->at+i)%1024].m;
        u32 kind = id>=0x100 && id<=0x109 ? 1 : id==0x200 ? 2 : id>=0x201 && id<=0x20e ? 4 : 0x108;
        ok = id==0x12 || (mask & kind);
    }
    if (mask & 16) for (int i=0; i<64 && !ok; i++) {
        Timer *t = g_timers+i;
        if (!t->used || t->owner != c) continue;
        if (t->due <= now_ns()) ok = true;
        else if (t->due < *due) *due = t->due;
    }
    if (mask & 32) for (int i=0; i<MAXW && !ok; i++) {
        Wnd *w = g_wnd[i];
        ok = w && !w->dead && w->owner == c && w->dirty && visible(w);
    }
    pthread_mutex_unlock(&g_ul);
    return ok;
}
static u64 wait_messages(Cpu *c, bool all, u32 ms, u32 mask, bool alertable) {
    u32 n = U(0), i = 0;
    if (n >= 64) { fail(c,E_PARAM); return 0xffffffff; }
    Obj msg = {.type=T_QUEUE,.id=mask,.refs=1}, *objs[64];
    for (; i<n; i++) if (!(objs[i] = h_get(c,P(u64,1)[i],0))) break;
    objs[i] = &msg;
    u32 result = i == n ? wait_objs_ex(c,objs,n+1,all,ms,alertable) : 0xffffffff;
    while (i) h_put(objs[--i]);
    return result;
}
API(MsgWaitForMultipleObjects) { return wait_messages(c,I(2)!=0,U(3),U(4),false); }
API(MsgWaitForMultipleObjectsEx) { return wait_messages(c,U(4)&1,U(2),U(3),U(4)&2); }
API(TranslateMessage) { return P(Msg, 0)->m == 0x100; }
static u64 dispatch(Cpu *c, const Msg *m) { if (m->m == 0x113 && m->l) { PS_CALL(c, m->l, m->h, 0x113, m->w, m->time); return 0; } Wnd *w = wnd(m->h); return w ? call_proc(c, w->proc, w->h, m->m, m->w, m->l) : 0; }
API(DispatchMessageW) { return dispatch(c, P(Msg, 0)); }
ALIAS(DispatchMessageA, DispatchMessageW)
AW(LoadAccelerators) { return load_accel_impl(c, W); }
API(IsDialogMessageW) { return is_dialog_msg_impl(c); }
ALIAS(IsDialogMessageA, IsDialogMessageW)
CONST(GetQueueStatus, 0) CONST(GetMessageTime, 0) CONST(GetMessagePos, 0) CONST(GetMessageExtraInfo, 0)
API(PostQuitMessage) { Queue *q = queue(c); pthread_mutex_lock(&g_ul); q->quit = true; q->code = I(0); ps_cond_broadcast(&g_uc); pthread_mutex_unlock(&g_ul); return 0; }
API(PostMessageW) { u64 h = A(0); if (!h) return post(c, (Msg){.m = U(1), .w = A(2), .l = A(3)}); if ((u32)h == 0xffff) { for (int i = 0; i < MAXW; i++) if (g_wnd[i] && !g_wnd[i]->dead && !g_wnd[i]->parent && !msg_only(g_wnd[i])) post(g_wnd[i]->owner, (Msg){.h = g_wnd[i]->h, .m = U(1), .w = A(2), .l = A(3)}); return 1; } Wnd *w = wnd(h); return w ? post(w->owner, (Msg){.h = h, .m = U(1), .w = A(2), .l = A(3)}) : fail(c, 1400); }
ALIAS(PostMessageA, PostMessageW)
API(PostThreadMessageW) { /* the thread cannot end while g_lock is held */
    u32 id = U(0);
    pthread_mutex_lock(&g_lock);
    Obj *o = g_running;
    while (o && o->id != id) o = o->next;
    pthread_mutex_lock(&g_ul);
    bool ok = o && post_held(o->cpu, (Msg){.m = U(1), .w = A(2), .l = A(3)});
    pthread_mutex_unlock(&g_ul);
    if (ok) wake_waiters();
    pthread_mutex_unlock(&g_lock);
    return o ? ok : fail(c, 1444);
}
API(SendMessageW) { Wnd *w = wnd(A(0)); return w ? send_msg(c, w, U(1), A(2), A(3)) : fail(c, 1400); }
ALIAS(SendMessageA, SendMessageW) ALIAS(SendNotifyMessageW, SendMessageW)
API(SendMessageTimeoutW) { Wnd *w = wnd(A(0)); if (!w) return 0; u64 r = send_msg(c, w, U(1), A(2), A(3)); PUT(u64, 6, r); return 1; }
API(CallWindowProcW) { return call_proc(c, A(0), A(1), U(2), A(3), A(4)); }
ALIAS(CallWindowProcA, CallWindowProcW)
static Class *cls_find(const char *n, u64 atom) { for (Class *k = g_classes; k; k = k->next) if (n ? !strcasecmp(k->name, n) : k->atom == atom) return k; return NULL; }
static u64 ctl_proc(Cpu *c);
static void cls_builtin(void) {
    static const char *const n[] = {"BUTTON", "STATIC", "EDIT", "LISTBOX", "COMBOBOX", "SCROLLBAR", "#32770", "msctls_statusbar32", "msctls_progress32", "SysListView32", "SysTreeView32", "SysTabControl32", "ToolbarWindow32", "tooltips_class32", "msctls_trackbar32", "RichEdit20W", "RichEdit50W", "RICHEDIT", "SysLink", "ReBarWindow32", "ComboBoxEx32", "SysHeader32", "msctls_updown32", "msctls_hotkey32"};
    static bool done;
    if (done) return;
    done = true;
    for (size_t i = 0; i < sizeof n / sizeof *n; i++) { Class *k = need(calloc(1, sizeof *k)); k->name = strdup(n[i]); k->proc = ps_thunk_fn(ctl_proc); k->atom = 0x8000 + (u32)i; k->ctl = true; k->brush = 16; if (!strcmp(n[i], "#32770")) k->extra = 48; k->next = g_classes; g_classes = k; }
}
static u64 cls_add(Cpu *c, bool w, const u8 *p, bool ex) { /* WNDCLASSEX has a size first and a small icon last */
    static u32 atom = 0xC000;
    if (!p) return fail(c, E_PARAM);
    u64 native[10] = {0};
    if (ps_bias) {
        /* WNDCLASS32 has ten DWORD fields. EX adds a size and small icon. */
        const u32 *fields = (const u32 *)p + ex;
        if (ex && ((const u32 *)p)[0] != 48) return fail(c, E_PARAM);
        native[0] = (u64)fields[0] << (ex ? 32 : 0);
        native[1] = ptr32(fields[1]);
        native[2] = fields[2] | ((u64)fields[3] << 32);
        native[3] = ptr32(fields[4]);
        native[4] = fields[5]; native[5] = fields[6]; native[6] = fields[7];
        native[7] = fields[8] > 65535 ? ptr32(fields[8]) : fields[8];
        native[8] = ptr32(fields[9]);
        p = (u8 *)native;
    }
    const u8 *b = ex ? p + 4 : p;
    u64 name, menu;
    cls_builtin();
    memcpy(&name, p + 64, 8);
    memcpy(&menu, p + 56, 8);
    char *n = name > 65535 ? str_in(c, w, name) : NULL;
    if (!n) return fail(c, E_PARAM);
    Class *old = cls_find(n, 0);
    if (old && !old->ctl) return fail(c, 1410);
    Class *k = need(calloc(1, sizeof *k));
    k->name = strdup(n);
    memcpy(&k->style, b, 4);
    memcpy(&k->proc, p + 8, 8); memcpy(&k->cextra, p + 16, 4); memcpy(&k->extra, p + 20, 4); memcpy(&k->inst, p + 24, 8); memcpy(&k->icon, p + 32, 8); memcpy(&k->cursor, p + 40, 8); memcpy(&k->brush, p + 48, 8);
    k->menu = menu;
    k->atom = atom++;
    k->next = g_classes;
    g_classes = k;
    return k->atom;
}
AW(RegisterClass) { return cls_add(c, W, P(u8, 0), false); }
AW(RegisterClassEx) { return cls_add(c, W, P(u8, 0), true); }
AW(UnregisterClass) { char *n = A(0) > 65535 ? str_in(c, W, A(0)) : NULL; for (Class **k = &g_classes; *k; k = &(*k)->next) if (!(*k)->ctl && (n ? !strcasecmp((*k)->name, n) : (*k)->atom == A(0))) { Class *d = *k; *k = d->next; free(d->name); free(d); return 1; } return fail(c, 1411); }
static u64 class_info(Cpu *c, bool wide, bool ex) {
    cls_builtin();
    u64 name = A(1);
    if (ps_bias && (u32)name <= 65535) name = (u32)name;
    Class *k = cls_find(name > 65535 ? str_in(c, wide, name) : NULL, name);
    u8 *out = P(u8, 2);
    if (!k) return fail(c, 1411);
    if (!out) return fail(c, E_PARAM);
    if (ps_bias) {
        u32 fields[] = {k->style, (u32)k->proc, k->cextra, k->extra, (u32)k->inst,
                        (u32)k->icon, (u32)k->cursor, (u32)k->brush, (u32)k->menu, (u32)name, 0};
        memcpy(out + (ex ? 4 : 0), fields, ex ? 44 : 40);
    } else {
        u64 fields[] = {(u64)k->style << (ex ? 32 : 0), k->proc, k->cextra | ((u64)k->extra << 32),
                        k->inst, k->icon, k->cursor, k->brush, k->menu, name, 0};
        u32 skip = ex ? 4 : 0;
        memcpy(out + skip, (u8 *)fields + skip, ex ? 76 : 72);
    }
    return k->atom;
}
AW(GetClassInfoEx) { return class_info(c, W, true); }
AW(GetClassInfo) { return class_info(c, W, false); }
static void mark(Wnd *w, bool erase) { w->dirty = true; w->erase |= erase; for (int i = 0; i < MAXW; i++) if (g_wnd[i] && !g_wnd[i]->dead && g_wnd[i]->parent == w) mark(g_wnd[i], true); }
static u64 xy(int x, int y) { return (u32)(u16)x | (u32)(u16)y << 16; }
static void size_msgs(Cpu *c, Wnd *w, bool moved, bool sized) { int cw, ch; client(w, &cw, &ch); if (!w->parent) surface_fit(w); if (sized) send_msg(c, w, 5, (u64)w->state, xy(cw, ch)); if (moved && !w->dead) send_msg(c, w, 3, 0, xy(w->x, w->y)); if (sized) mark(w, true); }
static void show(Cpu *c, Wnd *w, bool on) {
    if (on == w->shown) return;
    send_msg(c, w, 0x18, on, 0);
    w->shown = on;
    w->style = on ? w->style | 0x10000000 : w->style & ~0x10000000u;
    if (on) mark(w, true);
    if (!w->parent) { if (ps_opt.gui) ps_gui_show(w->h, on); if (on) { g_active = w->h; if (!g_focus) g_focus = w->h; send_msg(c, w, 6, 1, 0); if (!w->dead) send_msg(c, w, 7, 0, 0); } }
    else if (w->parent && !on) mark(w->parent, true);
}
/* What a window may be sized to, after it had its say (MINMAXINFO). */
static void minmax(Cpu *c, Wnd *w, i32 m[10]) {
    int l, t, r, b;
    frame_of(w->style, w->ex, false, &l, &t, &r, &b);
    bool cap = (w->style & 0x00C00000) == 0x00C00000;
    i32 v[10] = {0, 0, 1920 + l + r, (cap ? 1040 : 1080) + l + b, -l, -l, 136, 39, 1940, 1100};
    if (w->parent) { int cw, ch; client(w->parent, &cw, &ch); v[2] = cw + l + r; v[3] = ch + l + b; }
    i32 *arg = ps_bias ? need(ps_alloc32(sizeof v)) : m;
    memcpy(arg, v, sizeof v);
    send_msg(c, w, 0x24, 0, (u64)arg);
    if (ps_bias) { memcpy(m, arg, sizeof v); ps_free32(arg); }
}
static void set_state(Cpu *c, Wnd *w, int st) { /* 0 normal, 1 minimized, 2 maximized */
    i32 m[10];
    if (st == w->state) return;
    if (st == 2) { minmax(c, w, m); if (w->dead) return; }
    if (!w->state) { w->keep[0] = w->x; w->keep[1] = w->y; w->keep[2] = w->w; w->keep[3] = w->hgt; }
    if (st == 1) { w->was_max = w->state == 2; w->x = w->y = w->parent ? 0 : -32000; w->w = 160; w->hgt = 28; }
    else if (st == 2) { w->x = m[4]; w->y = m[5]; w->w = m[2]; w->hgt = m[3]; }
    else { w->x = w->keep[0]; w->y = w->keep[1]; w->w = w->keep[2]; w->hgt = w->keep[3]; }
    w->state = st;
    w->style = (w->style & ~0x21000000u) | (st == 1 ? 0x20000000u : st == 2 ? 0x01000000u : 0);
    if (ps_opt.gui && !w->parent && w->shown) ps_gui_show(w->h, st != 1);
    size_msgs(c, w, true, true);
}
static void show_cmd(Cpu *c, Wnd *w, u32 k) {
    int was = w->state;
    switch (k) {
    case 1: case 4: set_state(c, w, 0); break;
    case 2: case 6: case 7: case 11: set_state(c, w, 1); break;
    case 3: set_state(c, w, 2); break;
    case 9: set_state(c, w, w->state == 1 && w->was_max ? 2 : 0); break;
    }
    if (w->dead) return;
    bool seen = w->shown;
    show(c, w, k != 0);
    if (w->dead || w->parent || !seen || was == w->state) return;
    if (w->state == 1 && g_active == w->h) { g_active = 0; send_msg(c, w, 6, 1u << 16, 0); if (!w->dead && g_focus == w->h) { g_focus = 0; send_msg(c, w, 8, 0, 0); } }
    else if (was == 1 && k != 4) { g_active = w->h; send_msg(c, w, 6, 1, 0); if (!w->dead && !g_focus) { g_focus = w->h; send_msg(c, w, 7, 0, 0); } }
}
static u64 create(Cpu *c, bool wide, u32 ex, u64 cn, u64 name, u32 style, int x, int y, int cw, int ch, u64 parent, u64 menu, u64 inst, u64 param) {
    cls_builtin();
    if (ps_bias && (u32)cn <= 65535) cn = (u32)cn;
    Class *k = cls_find(cn > 65535 ? str_in(c, wide, cn) : NULL, cn);
    if (!k) return fail(c, 1407);
    Wnd *w = need(calloc(1, sizeof *w));
    w->style = style & ~0x31000000u; w->ex = ex; w->proc = k->proc; w->cls = strdup(k->name); w->cls_brush = k->brush; w->icon = k->icon;
    w->owner = c; w->owner_tid = tid(c); w->unicode = wide;
    w->parent = style & 0x40000000 && parent != (u64)-3 ? wnd(parent) : NULL;
    w->parent_h = parent; w->menu = menu ? menu : (!w->parent && k->menu ? load_menu_res(k->inst ? mod_of(k->inst) : ps_exe, k->menu, wide) : 0);
    w->extran = k->extra; w->extra = need(calloc(1, k->extra + 8));
    char *t = str_in(c, wide, name);
    w->text = strdup(t ? t : "");
    int i = 0;
    pthread_mutex_lock(&g_ul);
    while (i < MAXW && g_wnd[i] && !(g_wnd[i]->dead && !g_wnd[i]->owner)) i++;
    if (i < MAXW) { w->h = 0x10000 + (u64)i * 2; g_wnd[i] = w; }
    pthread_mutex_unlock(&g_ul);
    if (i == MAXW) { free(w->cls); free(w->text); free(w->extra); free(w); return fail(c, 1158); }
    int orig_x = x, orig_y = y;
    if (cw == INT32_MIN) { cw = 900; ch = 640; }
    if (x == INT32_MIN) { x = 60; y = 60; }
    w->x = x; w->y = y; w->w = cw < 0 ? 0 : cw; w->hgt = ch < 0 ? 0 : ch;
    if (!w->parent && parent != (u64)-3) { surface_fit(w); if (ps_opt.gui) { int a, b; client(w, &a, &b); ps_gui_open(w->h, orig_x, orig_y, a, b, style, w->text); } }
    u64 h = w->h, cs[10];
    i32 geo[4] = {w->hgt, w->w, w->y, w->x};
    cs[0] = param; cs[1] = inst; cs[2] = menu; cs[3] = parent;
    memcpy(cs + 4, geo, 16);
    cs[6] = style; cs[7] = name; cs[8] = cn; cs[9] = ex;
    /* CREATESTRUCT: param, instance, menu, parent, cy, cx, y, x, style, name, class, exstyle */
    i32 mm[10];
    minmax(c, w, mm);
    u32 *cs32 = NULL;
    if (ps_bias) {
        u32 fields[] = {(u32)param, (u32)inst, (u32)menu, (u32)parent,
                        (u32)geo[0], (u32)geo[1], (u32)geo[2], (u32)geo[3],
                        style, (u32)name, (u32)cn, ex};
        cs32 = memcpy(need(ps_alloc32(sizeof fields)), fields, sizeof fields);
    }
    u64 arg = cs32 ? (u64)cs32 : (u64)cs;
    bool created = send_msg(c, w, 0x81, 0, arg) && !w->dead;
    if (created) created = (i32)send_msg(c, w, 1, 0, arg) != -1;
    if (cs32) ps_free32(cs32);
    if (!created) { w->dead = true; if (ps_opt.gui && !w->parent) ps_gui_close(h); return 0; }
    if (w->dead) return 0;
    if (w->w || w->hgt) size_msgs(c, w, true, true);
    if (w->parent && !(ex & 4)) send_msg(c, w->parent, 0x210, 1 | (menu & 0xffff) << 16, h);
    if (style & 0x21000000) set_state(c, w, style & 0x20000000 ? 1 : 2);
    if (style & 0x10000000 && !w->dead) show(c, w, true);
    return h;
}
AW(CreateWindowEx) { return create(c, W, U(0), A(1), A(2), U(3), I(4), I(5), I(6), I(7), A(8), A(9), A(10), A(11)); }
static Wnd *owner_of(Wnd *w) { if (w->parent) return NULL; Wnd *o = wnd(w->parent_h); while (o && o->parent) o = o->parent; return o; }
static void unpost(Wnd *w) { /* its slot is used again, and the next window must not get what was meant for this one */
    pthread_mutex_lock(&g_ul);
    Queue *q = queue(w->owner);
    u32 n = 0;
    for (u32 i = 0; i < q->n; i++) { Msg m = q->q[(q->at + i) % 1024]; if (m.h != w->h) q->q[(q->at + n++) % 1024] = m; }
    q->n = n;
    pthread_mutex_unlock(&g_ul);
}
static void destroy(Cpu *c, Wnd *w) {
    if (w->dead) return;
    for (int i = 0; i < MAXW && !w->parent; i++) { Wnd *o = g_wnd[i]; if (!o || o->dead || o == w || owner_of(o) != w) continue; if (o->owner == c) destroy(c, o); } /* what it owns goes first */
    if (w->dead) return;
    if (!w->parent && w->shown && ps_opt.screenshot && !g_shot_done) { u64 v = w->h; (void)v; bool other = false; for (int i = 0; i < MAXW; i++) if (g_wnd[i] && g_wnd[i] != w && !g_wnd[i]->dead && !g_wnd[i]->parent && g_wnd[i]->shown) other = true; if (!other) snapshot(); }
    call_proc(c, w->proc, w->h, 2, 0, 0);
    for (int i = 0; i < MAXW; i++) if (g_wnd[i] && !g_wnd[i]->dead && g_wnd[i]->parent == w) destroy(c, g_wnd[i]);
    call_proc(c, w->proc, w->h, 0x82, 0, 0);
    wext_clear(w);
    pthread_mutex_lock(&g_ul); /* a dialog of another thread looks for itself, but only once its owner is gone; until its own end needs this lock, its thread is there */
    w->dead = true;
    ps_cond_broadcast(&g_uc);
    for (int i = 0; i < MAXW && !w->parent; i++) { Wnd *o = g_wnd[i]; if (o && !o->dead && !o->parent && o->parent_h == w->h && o->owner && o->owner != c) post_held(o->owner, (Msg){0}); }
    pthread_mutex_unlock(&g_ul);
    wake_gui_waiters();
    if (w->owner == c) unpost(w);
    for (int i = 0; i < 64; i++) if (g_timers[i].used && g_timers[i].h == w->h) g_timers[i].used = false;
    if (g_focus == w->h) g_focus = 0;
    if (g_capture == w->h) g_capture = 0;
    if (ps_opt.gui && !w->parent) ps_gui_close(w->h);
    if (w->parent && w->shown) mark(w->parent, true);
    free(w->bm.px); w->bm.px = NULL;
    free(w->text); w->text = strdup("");
    free(w->extra); w->extra = NULL; w->extran = 0;
    w->owner = NULL; /* the slot can be used again */
}
API(DestroyWindow) { Wnd *w = wnd(A(0)); if (!w) return fail(c, 1400); destroy(c, w); return 1; }
API(ShowWindow) { Wnd *w = wnd(A(0)); if (!w) return 0; bool was = w->shown; show_cmd(c, w, U(1)); return was; }
ALIAS(ShowWindowAsync, ShowWindow)
static void paint_now(Cpu *c, Wnd *w) { if (w->dirty && visible(w)) { send_msg(c, w, 0x0F, 0, 0); w->dirty = false; } for (int i = 0; i < MAXW; i++) if (g_wnd[i] && !g_wnd[i]->dead && g_wnd[i]->parent == w) paint_now(c, g_wnd[i]); }
API(UpdateWindow) { Wnd *w = wnd(A(0)); if (!w) return 0; paint_now(c, w); return 1; }
API(InvalidateRect) { Wnd *w = wnd(A(0)); if (w) mark(w, I(2)); return w != NULL; }
API(InvalidateRgn) { Wnd *w = wnd(A(0)); if (w) mark(w, I(2)); return w != NULL; }
API(ValidateRect) { Wnd *w = wnd(A(0)); if (w) w->dirty = false; return 1; }
API(RedrawWindow) { Wnd *w = wnd(A(0)); if (!w) return 0; if (U(3) & 1) mark(w, U(3) & 4); if (U(3) & 0x100) paint_now(c, w); return 1; }
API(GetUpdateRect) { Wnd *w = wnd(A(0)); i32 *r = P(i32, 1); int cw = 0, ch = 0; if (!w) return 0; if (w->dirty) client(w, &cw, &ch); if (r) { r[0] = r[1] = 0; r[2] = cw; r[3] = ch; } return w->dirty; }
API(BeginPaint) {
    Wnd *w = wnd(A(0));
    u8 *ps = P(u8, 1);
    if (!w) return 0;
    Gdi *dc = dc_new(w);
    u64 h = gdi_add(dc);
    int cw, ch;
    client(w, &cw, &ch);
    bool er = w->erase;
    w->dirty = w->erase = false;
    if (er) er = !call_proc(c, w->proc, w->h, 0x14, h, 0);
    memset(ps, 0, 72);
    memcpy(ps, &h, 8);
    i32 v[5] = {er, 0, 0, cw, ch};
    memcpy(ps + 8, v, 20);
    return h;
}
API(EndPaint) { u64 h; memcpy(&h, P(u8, 1), 8); dc_free(h); return 1; }
static u64 brush_draw(Wnd *w, Gdi *dc) { u64 b = w->cls_brush; Gdi *br = b && b <= 31 ? gdi(stock(32 + (u32)b - 1), 0) : gdi(b, G_BRUSH); Dst d; if (!br || !dc || !dst_open(dc, &d)) return 0; fill(&d, 0, 0, 30000, 30000, br); dst_close(&d); return 1; }
static u64 def_proc(Cpu *c, u64 h, u32 m, u64 wp, u64 lp, bool wide) {
    Wnd *w = wnd(h);
    if (!w) return 0;
    /* Text pointers passed back through DefWindowProc after a PE32
     * subclass round trip still contain an offset, not a host address. */
    if (ps_bias && (m == 0x0C || m == 0x0D) && (lp <= UINT32_MAX || (lp >> 32) == UINT32_MAX)) lp = ptr32((u32)lp);
    switch (m) {
    case 0x81: return 1;                                                   /* NCCREATE */
    case 0x10: destroy(c, w); return 0;                                    /* CLOSE */
    case 0x0F: { Gdi *dc = dc_new(w); u64 k = gdi_add(dc); bool er = w->erase; w->dirty = w->erase = false; if (er) call_proc(c, w->proc, h, 0x14, k, 0); dc_free(k); return 0; }
    case 0x14: return brush_draw(w, gdi(wp, G_DC));                        /* ERASEBKGND */
    case 0x0C: { char *t = str_in(c, wide, lp); free(w->text); w->text = strdup(t ? t : ""); if (!w->parent && ps_opt.gui) ps_gui_title(h, w->text); if (w->parent) mark(w, true); return 1; }
    case 0x0D: { u32 cap = (u32)wp; str_cut(wide, lp, cap, w->text); u32 n = str_units(wide, w->text) - 1; return !cap ? 0 : n < cap ? n : cap - 1; }
    case 0x0E: return str_units(wide, w->text) - 1;
    case 0x112: switch (wp & 0xfff0) { case 0xF060: send_msg(c, w, 0x10, 0, 0); break; case 0xF020: show_cmd(c, w, 6); break; case 0xF030: show_cmd(c, w, 3); break; case 0xF120: show_cmd(c, w, 9); break; } return 0; /* SYSCOMMAND */
    case 0x132: case 0x133: case 0x134: case 0x135: case 0x138: { Gdi *dc = gdi(wp, G_DC); u32 bk = m == 0x133 || m == 0x134 ? 0xFFFFFF : sys_color(15); if (dc) { dc->back = bk; dc->text = 0; } return stock(m == 0x133 || m == 0x134 ? 32 + 5 : 32 + 15); }
    case 0x46: case 0x83: return 0;
    case 0x11: return 1;
    case 0x84: return 1;
    case 0x20: return 1;
    case 0x31: return w->font;
    case 0x30: w->font = wp; return 0;
    }
    return 0;
}
API(DefWindowProcW) { return def_proc(c, A(0), U(1), A(2), A(3), true); }
API(DefWindowProcA) { return def_proc(c, A(0), U(1), A(2), A(3), false); }
ALIAS(DefDlgProcW, DefWindowProcW) ALIAS(DefDlgProcA, DefWindowProcA)
static void notify(Cpu *c, Wnd *w, u32 code) { if (w->parent) send_msg(c, w->parent, 0x111, (w->menu & 0xffff) | (u64)code << 16, w->h); }
/* The standard controls: buttons, labels, text fields and lists. */
static u64 ctl_proc(Cpu *c) {
    u64 h = A(0), wp = A(2), lp = A(3);
    u32 m = U(1), ty;
    Wnd *w = wnd(h);
    if (!w) return 0;
    u64 ext_r = 0;
    if (ctl_ext_proc(c, w, m, wp, lp, &ext_r)) return ext_r;
    bool btn = !strcasecmp(w->cls, "BUTTON"), edit = !strcasecmp(w->cls, "EDIT") || !strncasecmp(w->cls, "RichEdit", 8), list = !strcasecmp(w->cls, "LISTBOX") || !strcasecmp(w->cls, "COMBOBOX"), label = !strcasecmp(w->cls, "STATIC");
    ty = w->style & 15;
    switch (m) {
    case 0x0F: {
        Gdi *dc = dc_new(w);
        u64 k = gdi_add(dc);
        Dst d;
        int cw, ch, tw, th, ta;
        w->dirty = w->erase = false;
        client(w, &cw, &ch);
        if (gdi(w->font, G_FONT)) dc->fnt = gdi(w->font, G_FONT);
        if (!dst_open(dc, &d)) { dc_free(k); return 0; }
        u16 *t = wide_dup(w->text);
        i32 r[4] = {0, 0, cw, ch};
        Gdi pen = {.type = G_PEN, .color = 0x8A8A8A, .width = 1};
        dc->bkmode = 1;
        if (btn && (ty == 7)) { outline(&d, 0, 7, cw, ch, &pen); ps_text_size(&dc->fnt->font, t, (int)len16(t), &tw, &th, &ta); fill_cr(&d, 8, 0, 12 + tw, th, sys_color(15)); text_at(dc, &d, t, (int)len16(t), 10, 0, NULL, false); }
        else if (btn && ty >= 2) {
            bool radio = ty == 4 || ty == 9;
            int s = 13, y = (ch - s) / 2;
            Gdi white = {.type = G_BRUSH, .color = 0xFFFFFF}, mark_ = {.type = G_BRUSH, .color = 0xD77800}, none = {.null = true};
            fill_cr(&d, 0, 0, cw, ch, sys_color(15));
            if (radio) { ellipse(&d, 1, y, 1 + s, y + s, &white, &pen); if (w->check) ellipse(&d, 4, y + 3, 1 + s - 3, y + s - 3, &mark_, &none); }
            else { fill_cr(&d, 1, y, 1 + s, y + s, w->check ? 0xD77800 : 0xFFFFFF); outline(&d, 1, y, 1 + s, y + s, &pen); if (w->check) { Gdi p2 = {.type = G_PEN, .color = 0xFFFFFF, .width = 2}; line(&d, 4, y + 6, 6, y + 9, &p2); line(&d, 6, y + 9, 11, y + 3, &p2); } }
            r[0] = s + 6;
            draw_text(dc, &d, t, (i64)len16(t), r, 32 | 4);
        } else if (btn) { fill_cr(&d, 0, 0, cw, ch, w->sel ? 0xF7E4CC : 0xE1E1E1); pen.color = ty == 1 ? 0xD77800 : 0xADADAD; outline(&d, 0, 0, cw, ch, &pen); if (w->style & 0x08000000) dc->text = 0x838383; draw_text(dc, &d, t, (i64)len16(t), r, 1 | 4 | 32); }
        else if (label) {
            u64 b = w->parent ? send_msg(c, w->parent, 0x138, k, h) : 0;
            Gdi *br = gdi(b, G_BRUSH);
            if (br) fill(&d, 0, 0, cw, ch, br); else fill_cr(&d, 0, 0, cw, ch, sys_color(15));
            draw_text(dc, &d, t, (i64)len16(t), r, (ty == 1 ? 1 : ty == 2 ? 2 : 0) | 16);
        } else {
            fill_cr(&d, 0, 0, cw, ch, edit || list ? 0xFFFFFF : sys_color(15));
            if (edit) { r[0] = 3; r[1] = 2; draw_text(dc, &d, t, (i64)len16(t), r, (w->style & 4 ? 0 : 32) | 0x800); if (g_focus == h) { ps_text_size(&dc->fnt->font, t, (int)len16(t), &tw, &th, &ta); fill_cr(&d, 3 + tw, 2, 4 + tw, 2 + th, 0); } }
            else if (list) { ps_text_size(&dc->fnt->font, t, 0, &tw, &th, &ta); for (int i = 0; w->items && i < w->itemn; i++) { u16 *s = wide_dup(w->items[i] ? w->items[i] : ""); if (i == w->sel - 1) fill_cr(&d, 0, i * th, cw, (i + 1) * th, 0xD77800); dc->text = i == w->sel - 1 ? 0xFFFFFF : 0; text_at(dc, &d, s, (int)len16(s), 3, i * th, NULL, false); free(s); } }
            else draw_text(dc, &d, t, (i64)len16(t), r, 32 | 4);
        }
        free(t);
        dst_close(&d);
        dc_free(k);
        return 0;
    }
    case 0x14: return 1;
    case 0x201: if (btn) { w->sel = 1; g_capture = h; } if (edit || btn) { g_focus = h; mark(w, false); } if (list) { Gdi *f = gdi(w->font, G_FONT); int a, th; ps_text_size(f ? &f->font : &gdi(stock(13), 0)->font, NULL, 0, &a, &th, &a); int i = (i16)(lp >> 16) / (th ? th : 16); if (i < w->itemn) { w->sel = i + 1; mark(w, false); notify(c, w, 1); } } return 0;
    case 0x202: if (btn && w->sel) { int cw, ch, x = (i16)lp, y = (i16)(lp >> 16); client(w, &cw, &ch); w->sel = 0; if (g_capture == h) g_capture = 0; mark(w, false); if (x >= 0 && y >= 0 && x < cw && y < ch) send_msg(c, w, 0xF5, 0, 0); } return 0;
    case 0x102: if (edit) { size_t n = strlen(w->text); if (wp == 8) { while (n && (w->text[n - 1] & 0xC0) == 0x80) n--; if (n) w->text[n - 1] = 0; } else if (wp >= 32 || (wp == 13 && (w->style & 4))) { u16 u[2] = {wp == 13 ? '\n' : (u16)wp, 0}; char b[8]; ps_utf16_to_8(u, -1, b, 8); w->text = need(realloc(w->text, n + 8)); strcat(w->text, b); } mark(w, false); notify(c, w, 0x300); } else if (btn && wp == ' ') send_msg(c, w, 0xF5, 0, 0); return 0;
    case 0xF5: if (btn) { if (ty == 3) w->check = !w->check; if (ty == 9) { for (int i = 0; i < MAXW; i++) { Wnd *o = g_wnd[i]; if (o && !o->dead && o->parent == w->parent && !strcasecmp(o->cls, "BUTTON") && (o->style & 15) == 9 && o->check) { o->check = 0; mark(o, false); } } w->check = 1; } mark(w, false); notify(c, w, 0); } return 0;
    case 0xF0: return (u64)w->check;
    case 0xF1: w->check = (int)wp; mark(w, false); return 0;
    case 0x30: w->font = wp; mark(w, false); return 0;
    case 0x180: case 0x143: if (list) { bool has_str = !(w->style & 0x30) || (w->style & 0x40); char *t = (has_str && lp > 65535) ? str_in(c, w->unicode, lp) : ""; w->items = need(realloc(w->items, (size_t)(w->itemn + 1) * sizeof *w->items)); w->items[w->itemn++] = strdup(t ? t : ""); mark(w, false); return (u64)(w->itemn - 1); } break;
    case 0x1A7: if (list) { if (w->items) { for (int i = 0; i < w->itemn; i++) free(w->items[i]); free(w->items); w->items = NULL; } w->itemn = (int)wp; mark(w, false); return 0; } break;
    case 0x186: case 0x14E: if (list) { w->sel = (i32)wp + 1; mark(w, false); return wp; } break;
    case 0x188: case 0x147: if (list) return (u64)(i64)(w->sel - 1); break;
    case 0x18B: case 0x146: if (list) return (u64)w->itemn; break;
    case 0x184: case 0x14B: if (list) { if (w->items) { while (w->itemn) free(w->items[--w->itemn]); free(w->items); w->items = NULL; } w->itemn = 0; w->sel = 0; mark(w, false); return 0; } break;
    case 0x189: case 0x148: if (list && w->items && (i64)wp < w->itemn && w->items[wp]) { str_cut(w->unicode, lp, 0x7fffffff, w->items[wp]); return str_units(w->unicode, w->items[wp]) - 1; } break;
    case 0x18A: case 0x149: if (list && w->items && (i64)wp < w->itemn && w->items[wp]) return str_units(w->unicode, w->items[wp]) - 1; break;
    case 0x1A1: if (list) return 16; break;
    }
    return def_proc(c, h, m, wp, lp, w->unicode);
}
AW(SetWindowText) { Wnd *w = wnd(A(0)); if (!w) return fail(c, 1400); send_msg(c, w, 0x0C, 0, A(1)); return 1; }
AW(GetWindowText) { Wnd *w = wnd(A(0)); if (!w) return fail(c, 1400); str_cut(W, A(1), U(2), w->text); u32 n = str_units(W, w->text) - 1; return n < U(2) ? n : U(2) - 1; }
AW(GetWindowTextLength) { Wnd *w = wnd(A(0)); return w ? str_units(W, w->text) - 1 : fail(c, 1400); }
AW(GetClassName) { Wnd *w = wnd(A(0)); if (!w) return fail(c, 1400); str_cut(W, A(1), U(2), w->cls); return str_units(W, w->cls) - 1; }
API(GetClientRect) { Wnd *w = wnd(A(0)); i32 *r = P(i32, 1); int a = 1920, b = 1080; if (A(0) && !w && A(0) != 0x100) return fail(c, 1400); if (w) client(w, &a, &b); r[0] = r[1] = 0; r[2] = a; r[3] = b; return 1; }
static void origin(Wnd *w, int *x, int *y) { int l, t, r, b, ox, oy; Wnd *p = top_of(w, &ox, &oy); frame_of(p->style, p->ex, p->menu, &l, &t, &r, &b); *x = ox + p->x + l; *y = oy + p->y + t; }
API(GetWindowRect) { Wnd *w = wnd(A(0)); i32 *r = P(i32, 1); if (!w) { if (A(0) != 0x100) return fail(c, 1400); r[0] = r[1] = 0; r[2] = 1920; r[3] = 1080; return 1; } int x = 0, y = 0; if (w->parent) origin(w->parent, &x, &y); r[0] = w->x + x; r[1] = w->y + y; r[2] = r[0] + w->w; r[3] = r[1] + w->hgt; return 1; }
API(ClientToScreen) { Wnd *w = wnd(A(0)); if (!w) return 0; int x, y; origin(w, &x, &y); P(i32, 1)[0] += x; P(i32, 1)[1] += y; return 1; }
API(ScreenToClient) { Wnd *w = wnd(A(0)); if (!w) return 0; int x, y; origin(w, &x, &y); P(i32, 1)[0] -= x; P(i32, 1)[1] -= y; return 1; }
API(MapWindowPoints) { Wnd *a = wnd(A(0)), *b = wnd(A(1)); int x = 0, y = 0, p, q; if (a) origin(a, &x, &y); if (b) { origin(b, &p, &q); x -= p; y -= q; } for (u32 i = 0; i < U(3); i++) { P(i32, 2)[2 * i] += x; P(i32, 2)[2 * i + 1] += y; } return xy(x, y); }
API(AdjustWindowRectEx) { i32 *v = P(i32, 0); int l, t, r, b; frame_of(U(1), U(3), I(2), &l, &t, &r, &b); v[0] -= l; v[1] -= t; v[2] += r; v[3] += b; return 1; }
API(AdjustWindowRect) { i32 *v = P(i32, 0); int l, t, r, b; frame_of(U(1), 0, I(2), &l, &t, &r, &b); v[0] -= l; v[1] -= t; v[2] += r; v[3] += b; return 1; }
ALIAS(AdjustWindowRectExForDpi, AdjustWindowRectEx)
static void place(Cpu *c, Wnd *w, int x, int y, int cw, int ch, bool mv, bool sz) { bool m = mv && (x != w->x || y != w->y), s = sz && (cw != w->w || ch != w->hgt); if (m) { w->x = x; w->y = y; } if (s) { w->w = cw < 0 ? 0 : cw; w->hgt = ch < 0 ? 0 : ch; } if (m || s) { size_msgs(c, w, m, s); if (!w->dead && w->parent) mark(w->parent, true); } }
API(MoveWindow) { Wnd *w = wnd(A(0)); if (!w) return 0; place(c, w, I(1), I(2), I(3), I(4), true, true); return 1; }
API(SetWindowPos) { Wnd *w = wnd(A(0)); u32 f = U(6); if (!w) return fail(c, 1400); place(c, w, I(2), I(3), I(4), I(5), !(f & 2), !(f & 1)); if (f & 0x40) show(c, w, true); if (f & 0x80) show(c, w, false); return 1; }
API(BeginDeferWindowPos) { (void)c; return 1; }
API(DeferWindowPos) { Wnd *w = wnd(A(1)); u32 f = U(7); if (w) place(c, w, I(3), I(4), I(5), I(6), !(f & 2), !(f & 1)); return 1; }
CONST(EndDeferWindowPos, 1)
static u64 wlong(Cpu *c, Wnd *w, i32 i, bool set, u64 v, u32 sz) {
    u64 o = 0;
    if (!w) return fail(c, 1400);
    if (i >= 0) { if ((u32)i + sz > w->extran) return fail(c, 1413); memcpy(&o, w->extra + i, sz); if (set) memcpy(w->extra + i, &v, sz); return o; }
    switch (i) {
    case -4: o = w->proc; if (set) w->proc = v; break;
    case -16: o = w->style; if (set) { w->style = (u32)v; mark(w, true); } break;
    case -20: o = w->ex; if (set) w->ex = (u32)v; break;
    case -21: o = w->user; if (set) w->user = v; break;
    case -12: o = w->menu; if (set) w->menu = v; break;
    case -8: o = w->parent_h; if (set) w->parent_h = v; break;
    case -6: o = (u64)ps_exe->base; break;
    default: return fail(c, 1413);
    }
    return o;
}
API(GetWindowLongPtrW) { return wlong(c, wnd(A(0)), I(1), false, 0, 8); }
API(SetWindowLongPtrW) { return wlong(c, wnd(A(0)), I(1), true, A(2), 8); }
API(GetWindowLongW) { return (u32)wlong(c, wnd(A(0)), I(1), false, 0, 4); }
API(SetWindowLongW) { return (u32)wlong(c, wnd(A(0)), I(1), true, U(2), 4); }
ALIAS(GetWindowLongPtrA, GetWindowLongPtrW) ALIAS(SetWindowLongPtrA, SetWindowLongPtrW) ALIAS(GetWindowLongA, GetWindowLongW) ALIAS(SetWindowLongA, SetWindowLongW)
API(GetClassLongPtrW) { Wnd *w = wnd(A(0)); return !w ? 0 : I(1) == -10 ? w->cls_brush : I(1) == -14 ? w->icon : 0; }
API(SetClassLongPtrW) { Wnd *w = wnd(A(0)); if (w && I(1) == -10) { u64 o = w->cls_brush; w->cls_brush = A(2); return o; } return 0; }
API(IsWindow) { return wnd(A(0)) != NULL; }
API(IsWindowVisible) { Wnd *w = wnd(A(0)); return w && visible(w); }
API(IsWindowEnabled) { Wnd *w = wnd(A(0)); return w && !(w->style & 0x08000000); }
static bool enable(Cpu *c, Wnd *w, bool on) { bool was = w->style & 0x08000000; w->style = on ? w->style & ~0x08000000u : w->style | 0x08000000; if (!on && g_capture == w->h) g_capture = 0; mark(w, false); if (was == on) send_msg(c, w, 0x0A, on, 0); return was; }
API(EnableWindow) { Wnd *w = wnd(A(0)); return w && enable(c, w, I(1)); }
CONST(SetForegroundWindow, 1) CONST(BringWindowToTop, 1) CONST(FlashWindowEx, 1) CONST(SetLayeredWindowAttributes, 1) CONST(DragAcceptFiles, 0) API(ScrollWindowEx) { return scroll_window_ex_impl(c); } API(SetScrollInfo) { return set_scroll_info_impl(c); } API(GetScrollInfo) { return get_scroll_info_impl(c); } CONST(SetWindowRgn, 1) API(DrawEdge) { return draw_edge_impl(c); } API(DrawFocusRect) { return draw_focus_rect_impl(c); } API(DrawFrameControl) { return draw_frame_control_impl(c); }
API(GetParent) { Wnd *w = wnd(A(0)); return w ? w->parent ? w->parent->h : wnd(w->parent_h) ? w->parent_h : 0 : 0; }
API(IsIconic) { Wnd *w = wnd(A(0)); return w && w->state == 1; }
API(IsZoomed) { Wnd *w = wnd(A(0)); return w && w->state == 2; }
API(GetWindowPlacement) {
    Wnd *w = wnd(A(0));
    i32 *p = P(i32, 1);
    if (!w) return fail(c, 1400);
    bool k = w->state != 0;
    i32 v[10] = {w->was_max && w->state == 1 ? 2 : 0, w->state == 1 ? 2 : w->state == 2 ? 3 : 1, -1, -1, -1, -1, k ? w->keep[0] : w->x, k ? w->keep[1] : w->y, 0, 0};
    v[8] = v[6] + (k ? w->keep[2] : w->w); v[9] = v[7] + (k ? w->keep[3] : w->hgt);
    memcpy(p + 1, v, sizeof v);
    return 1;
}
API(SetWindowPlacement) {
    Wnd *w = wnd(A(0));
    i32 *p = P(i32, 1);
    if (!w) return fail(c, 1400);
    if (p[0] != 44) return fail(c, E_PARAM);
    i32 r[4] = {p[7], p[8], p[9] - p[7], p[10] - p[8]};
    if (w->state) memcpy(w->keep, r, 16); else place(c, w, r[0], r[1], r[2], r[3], true, true);
    if (!w->dead) show_cmd(c, w, (u32)p[2]);
    return 1;
}
API(GetWindow) { /* siblings in the order EnumWindows and EnumChildWindows give them */
    Wnd *w = wnd(A(0)), *o;
    u32 k = U(1);
    if (!w) return fail(c, 1400);
    if (k == 4) return (o = owner_of(w)) ? o->h : 0;
    if (k > 6) return fail(c, E_PARAM);
    u64 r = 0;
    bool past = false;
    for (int i = 0; i < MAXW; i++) {
        o = g_wnd[i];
        if (!o || o->dead) continue;
        if (k == 5) { if (o->parent == w) return o->h; continue; }
        if (k == 6) { if (owner_of(o) == w && o->shown && !(o->style & 0x08000000)) return o->h; continue; }
        if (o->parent != w->parent || msg_only(o) != msg_only(w)) continue;
        if (k == 0) return o->h;
        if (k == 1) { r = o->h; continue; }
        if (o == w) { if (k == 3) return r; past = true; } else if (past) return o->h; else if (k == 3) r = o->h;
    }
    return k == 6 ? w->h : k == 1 ? r : 0;
}
API(GetAncestor) { Wnd *w = wnd(A(0)); if (!w) return 0; if (U(1) == 1) return w->parent ? w->parent->h : 0x100; while (w->parent) w = w->parent; return w->h; }
API(SetParent) { Wnd *w = wnd(A(0)); if (!w) return 0; u64 o = w->parent ? w->parent->h : 0; w->parent = wnd(A(1)); return o; }
API(GetDlgItem) { Wnd *p = wnd(A(0)); for (int i = 0; i < MAXW; i++) if (g_wnd[i] && !g_wnd[i]->dead && g_wnd[i]->parent == p && p && (u32)g_wnd[i]->menu == U(1)) return g_wnd[i]->h; return fail(c, 1421); }
API(GetDlgCtrlID) { Wnd *w = wnd(A(0)); return w ? (u32)w->menu : 0; }
AW(SetDlgItemText) { u64 t = A(2); Wnd *w = wnd(api_GetDlgItem(c)); if (!w) return 0; send_msg(c, w, 0x0C, 0, t); return 1; }
AW(GetDlgItemText) { Wnd *w = wnd(api_GetDlgItem(c)); if (!w) return 0; str_cut(W, A(2), U(3), w->text); return str_units(W, w->text) - 1; }
API(SendDlgItemMessageW) { Wnd *w = wnd(api_GetDlgItem(c)); return w ? send_msg(c, w, U(2), A(3), A(4)) : 0; }
AW(FindWindow) { char *k = A(0) > 65535 ? str_in(c, W, A(0)) : NULL, *t = str_in(c, W, A(1)); for (int i = 0; i < MAXW; i++) { Wnd *w = g_wnd[i]; if (w && !w->dead && !w->parent && !msg_only(w) && (!k || (w->cls && !strcasecmp(k, w->cls))) && (!t || (w->text && !strcmp(t, w->text)))) return w->h; } return 0; }
API(EnumChildWindows) { Wnd *p = wnd(A(0)); u64 f = A(1), l = A(2); for (int i = 0; i < MAXW; i++) { Wnd *w = g_wnd[i]; if (w && !w->dead && w->parent && w->parent == p && !(u32)PS_CALL(c, f, w->h, l)) return 0; } return 1; }
API(EnumWindows) { u64 f = A(0), l = A(1); for (int i = 0; i < MAXW; i++) { Wnd *w = g_wnd[i]; if (w && !w->dead && !w->parent && !msg_only(w) && !(u32)PS_CALL(c, f, w->h, l)) return 0; } return 1; }
API(GetWindowThreadProcessId) { Wnd *w = wnd(A(0)); PUT(u32, 1, getpid()); return w ? w->owner_tid : 0; }
API(GetDesktopWindow) { (void)c; return 0x100; }
static void tell(Cpu *c, Wnd *w, u32 m, u64 wp, u64 lp) { if (w->owner == c) send_msg(c, w, m, wp, lp); else post(w->owner, (Msg){.h = w->h, .m = m, .w = wp, .l = lp}); } /* never waits for another thread */
static u64 focus_to(Cpu *c, u64 n) { u64 o = g_focus; Wnd *a = wnd(o), *b = wnd(n); if (o == n) return o; g_focus = n; if (a) { tell(c, a, 8, n, 0); mark(a, false); } if (b) { tell(c, b, 7, o, 0); mark(b, false); } return o; }
API(SetFocus) { return focus_to(c, A(0)); }
API(GetFocus) { (void)c; return g_focus; }
API(GetActiveWindow) { (void)c; return wnd(g_active) ? g_active : 0; }
ALIAS(GetForegroundWindow, GetActiveWindow)
API(SetActiveWindow) { u64 o = g_active; g_active = A(0); return o; }
API(SetCapture) { u64 o = g_capture; g_capture = A(0); return o; }
API(GetCapture) { (void)c; return g_capture; }
API(ReleaseCapture) { (void)c; g_capture = 0; return 1; }
CONST(TrackMouseEvent, 1) CONST(MapVirtualKeyW, 0) CONST(GetKeyboardLayout, 0x4090409) CONST(ShowCursor, 0) CONST(ClipCursor, 1) CONST(SetCursorPos, 1) CONST(GetDoubleClickTime, 500) CONST(GetCaretBlinkTime, 530) CONST(CreateCaret, 1) CONST(DestroyCaret, 1) CONST(SetCaretPos, 1) CONST(ShowCaret, 1) CONST(HideCaret, 1) CONST(RegisterHotKey, 1) CONST(UnregisterHotKey, 1)
static u8 g_keys[256]; /* bit 7: down; bit 0: toggled */
API(GetKeyState) { u32 k = g_keys[U(0) & 255]; return (k & 0x80 ? 0xFFFFFF80u : 0) | (k & 1); }
API(GetAsyncKeyState) { return g_keys[U(0) & 255] & 0x80 ? 0xFFFF8000u : 0; }
API(GetKeyboardState) { memcpy(P(void, 0), g_keys, 256); return 1; }
API(SetKeyboardState) { memcpy(g_keys, P(void, 0), 256); return 1; }
static u64 vk_scan(u32 ch) { /* US keyboard: the key, with 0x100 for shift and 0x200 for control */
    static const char lo[] = ";=,-./`[\\]'", hi[] = ":+<_>?~{|}\"", num[] = ")!@#$%^&*(";
    static const u8 vk[] = {0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xC0, 0xDB, 0xDC, 0xDD, 0xDE};
    const char *p;
    if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z')) return ch | (ch > '9' ? 0x100 : 0);
    if (ch >= 'a' && ch <= 'z') return ch - 32;
    if (ch == ' ' || ch == 8 || ch == 9 || ch == 13 || ch == 27) return ch;
    if (ch == 10) return 0x20D;
    if (ch == 127) return 0x208;
    if (ch >= 1 && ch <= 26) return 0x200 | (ch + 64);
    if (!ch || ch > 127) return 0xFFFF;
    if ((p = strchr(lo, (int)ch))) return vk[p - lo];
    if ((p = strchr(hi, (int)ch))) return 0x100 | vk[p - hi];
    if ((p = strchr(num, (int)ch))) return 0x100 | (u64)('0' + (p - num));
    return 0xFFFF;
}
API(VkKeyScanA) { return vk_scan(U(0) & 0xFF); }
API(VkKeyScanW) { return vk_scan(U(0) & 0xFFFF); }
ALIAS(VkKeyScanExA, VkKeyScanA) ALIAS(VkKeyScanExW, VkKeyScanW)
typedef struct Accel { u8 virt, pad; u16 key, cmd; } Accel;
static struct { Accel *a; int n; } g_accel[256];
static int accel_at(u64 h) { u64 i = h - 0x03000000u; return i < 256 && g_accel[i].a ? (int)i : -1; }
API(CreateAcceleratorTableW) {
    int n = I(1), i = 0;
    if (n <= 0 || n > 32767 || !A(0)) return fail(c, E_PARAM);
    Accel *a = need(malloc((size_t)n * sizeof *a));
    memcpy(a, P(void, 0), (size_t)n * sizeof *a);
    pthread_mutex_lock(&g_ul);
    while (i < 256 && g_accel[i].a) i++;
    if (i < 256) { g_accel[i].a = a; g_accel[i].n = n; }
    pthread_mutex_unlock(&g_ul);
    if (i == 256) { free(a); return fail(c, E_MEM); }
    return 0x03000000u + (u64)i;
}
ALIAS(CreateAcceleratorTableA, CreateAcceleratorTableW)
API(DestroyAcceleratorTable) { int i = accel_at(A(0)); if (i < 0) return 0; pthread_mutex_lock(&g_ul); free(g_accel[i].a); g_accel[i].a = NULL; pthread_mutex_unlock(&g_ul); return 1; }
API(CopyAcceleratorTableW) { int i = accel_at(A(0)), n = I(2); if (i < 0) return 0; if (!A(1)) return (u64)g_accel[i].n; if (n > g_accel[i].n) n = g_accel[i].n; if (n > 0) memcpy(P(void, 1), g_accel[i].a, (size_t)n * sizeof(Accel)); return n > 0 ? (u64)n : 0; }
API(TranslateAcceleratorW) {
    Wnd *w = wnd(A(0));
    int i = accel_at(A(1));
    Msg *m = P(Msg, 2);
    if (!w || i < 0 || !m) return 0;
    bool key = m->m == 0x100 || m->m == 0x104, chr = m->m == 0x102 || m->m == 0x106;
    if (!key && !chr) return 0;
    u32 mod = (g_keys[0x10] & 0x80 ? 4u : 0) | (g_keys[0x11] & 0x80 ? 8u : 0) | (g_keys[0x12] & 0x80 || m->m == 0x104 ? 16u : 0);
    for (int k = 0; k < g_accel[i].n; k++) {
        Accel a = g_accel[i].a[k];
        if (a.key != (u16)m->w || !(a.virt & 1) != chr) continue;
        if (chr ? !(a.virt & 16) != (m->m == 0x102) : (a.virt & 28u) != mod) continue;
        send_msg(c, w, 0x111, 0x10000u | a.cmd, 0);
        return 1;
    }
    return 0;
}
ALIAS(TranslateAcceleratorA, TranslateAcceleratorW)
API(GetCursorPos) { memcpy(P(void, 0), g_mouse, 8); return 1; }
API(SetTimer) { u64 id = A(1); pthread_mutex_lock(&g_ul); int f = -1; for (int i = 0; i < 64; i++) { if (g_timers[i].used && g_timers[i].h == A(0) && g_timers[i].id == id && id) { f = i; break; } if (!g_timers[i].used && f < 0) f = i; } if (f >= 0) { if (!id) id = 0x1000 + (u64)f; g_timers[f] = (Timer){A(0), id, A(3), now_ns() + U(2) * 1000000ull, U(2), c, true}; } pthread_mutex_unlock(&g_ul); return f < 0 ? 0 : id; }
API(KillTimer) { for (int i = 0; i < 64; i++) if (g_timers[i].used && g_timers[i].h == A(0) && g_timers[i].id == A(1)) { g_timers[i].used = false; return 1; } return 0; }
static char *g_clip;
static u16 *g_clip_w;
static pthread_mutex_t g_clip_mu = PTHREAD_MUTEX_INITIALIZER;
static atomic_uint g_clip_seq = 1;
CONST(OpenClipboard, 1) CONST(CloseClipboard, 1) CONST(EnumClipboardFormats, 0) CONST(AddClipboardFormatListener, 1) CONST(RemoveClipboardFormatListener, 1)
API(GetClipboardSequenceNumber) { (void)c; return atomic_load(&g_clip_seq); }
static void clip_refresh(void) {
    if (!ps_opt.gui || !ps_gui_available()) return;
    char *text = ps_gui_clip_get();
    pthread_mutex_lock(&g_clip_mu);
    if ((text && (!g_clip || strcmp(text,g_clip))) || (!text && g_clip)) {
        free(g_clip); free(g_clip_w); g_clip = text; g_clip_w = text ? wide_dup(text) : NULL;
        text = NULL; atomic_fetch_add(&g_clip_seq,1);
    }
    pthread_mutex_unlock(&g_clip_mu); free(text);
}
API(EmptyClipboard) {
    if (ps_opt.gui) ps_gui_clip_set(NULL);
    pthread_mutex_lock(&g_clip_mu);
    free(g_clip); free(g_clip_w); g_clip = NULL; g_clip_w = NULL;
    atomic_fetch_add(&g_clip_seq, 1);
    pthread_mutex_unlock(&g_clip_mu);
    return 1;
}
API(IsClipboardFormatAvailable) {
    clip_refresh();
    pthread_mutex_lock(&g_clip_mu);
    bool ok = g_clip && (U(0) == 13 || U(0) == 1);
    pthread_mutex_unlock(&g_clip_mu);
    return ok;
}
API(SetClipboardData) {
    if (U(0) == 13 || U(0) == 1) {
        char *t = str_in(c, U(0) == 13, A(1));
        char *na = strdup(t ? t : "");
        u16 *nw = wide_dup(na);
        if (ps_opt.gui) ps_gui_clip_set(na);
        pthread_mutex_lock(&g_clip_mu);
        free(g_clip); free(g_clip_w); g_clip = na; g_clip_w = nw;
        atomic_fetch_add(&g_clip_seq, 1);
        pthread_mutex_unlock(&g_clip_mu);
    }
    return A(1);
}
API(GetClipboardData) {
    clip_refresh();
    u32 fmt = U(0);
    if (fmt != 13 && fmt != 1) return 0;
    pthread_mutex_lock(&g_clip_mu);
    u64 r = !g_clip ? 0 : fmt == 13 ? (u64)g_clip_w : (u64)g_clip;
    pthread_mutex_unlock(&g_clip_mu);
    return r;
}
AW(RegisterClipboardFormat) { static char *n[256]; char *s = str_in(c, W, A(0)); for (u32 i = 0; i < 256; i++) { if (!n[i]) n[i] = strdup(s); if (!strcasecmp(n[i], s)) return 0xC100 + i; } return 0; }
ALIAS(RegisterWindowMessageW, RegisterClipboardFormatW) ALIAS(RegisterWindowMessageA, RegisterClipboardFormatA)
API(GetSystemMetrics) { switch (I(0)) { case 0: case 16: case 61: case 78: return 1920; case 1: case 17: case 62: case 79: return 1080; case 2: case 3: return 17; case 4: return 23; case 5: case 6: case 45: case 46: return 1; case 7: case 8: return 3; case 11: case 12: case 13: case 14: return 32; case 15: return 20; case 49: case 50: return 16; case 32: case 33: return 4; case 34: return 136; case 35: return 39; case 36: case 37: return 4; case 43: return 3; case 80: return 1; case 92: return 4; } return 0; }
API(GetSystemMetricsForDpi) { return api_GetSystemMetrics(c); }
CONST(GetDpiForWindow, 96) CONST(GetDpiForSystem, 96) CONST(SetProcessDpiAwarenessContext, 1) CONST(SetThreadDpiAwarenessContext, 1) CONST(SetProcessDPIAware, 1) CONST(SetProcessDpiAwareness, 0) CONST(IsProcessDPIAware, 1) CONST(EnableNonClientDpiScaling, 1)
API(GetDpiForMonitor) { PUT(u32, 2, 96); PUT(u32, 3, 96); return 0; }
AW(SystemParametersInfo) { u32 a = U(0); u8 *p = P(u8, 2); if (a == 0x30 && p) { i32 r[4] = {0, 0, 1920, 1040}; memcpy(p, r, 16); return 1; } if (a == 0x29 && p) { u32 n = *(u32 *)(void *)p; memset(p + 4, 0, n > 4 && n < 1024 ? n - 4 : 0); i32 v[9] = {1, 17, 17, 36, 22, 0, 0, 0, 0}; memcpy(p + 4, v, 20); i32 lf = -12, wt = 400; for (u32 o = 24; W && o + 92 <= n; o += 100) { memcpy(p + o, &lf, 4); memcpy(p + o + 16, &wt, 4); } return 1; } if (p && U(3) == 0 && a != 0x29) memset(p, 0, 4); return 1; }
API(EnumDisplayMonitors) { i32 r[4] = {0, 0, 1920, 1080}; return (u32)PS_CALL(c, A(2), 1, 0, (u64)r, A(3)) != 0; }
CONST(MonitorFromWindow, 1) CONST(MonitorFromPoint, 1) CONST(MonitorFromRect, 1)
API(GetMonitorInfoW) { i32 *m = P(i32, 1), v[9] = {0, 0, 1920, 1080, 0, 0, 1920, 1040, 1}; bool ex = m[0] >= 104; memcpy(m + 1, v, 36); if (ex) str_cut(true, (u64)(m + 10), 32, "\\\\.\\DISPLAY1"); return 1; }
API(GetMonitorInfoA) { i32 *m = P(i32, 1), v[9] = {0, 0, 1920, 1080, 0, 0, 1920, 1040, 1}; memcpy(m + 1, v, 36); return 1; }
AW(EnumDisplaySettings) { u8 *p = P(u8, 2); u32 v[5] = {32, 1920, 1080, 0, 60}; if (I(1) > 0) return 0; memcpy(p + (W ? 168 : 104), v, 20); return 1; }
static u64 icon_new(void) { Gdi *g = gnew(G_ICON); g->stock = true; return gdi_add(g); }
AW(LoadIcon) { static u64 h; return h ? h : (h = icon_new()); }
AW(LoadCursor) { static u64 h; return h ? h : (h = icon_new()); }
AW(LoadImage) { return load_image_impl(c, W); }
AW(LoadBitmap) { return load_bitmap_impl(c, W); }
CONST(SetCursor, 0) CONST(GetCursor, 0) CONST(DestroyIcon, 1) CONST(DestroyCursor, 1)
API(DrawIcon) { return draw_icon_impl(c, gdi(A(0), G_DC), I(1), I(2), gdi(A(3), G_ICON), 0, 0); }
API(DrawIconEx) { return draw_icon_impl(c, gdi(A(0), G_DC), I(1), I(2), gdi(A(3), G_ICON), I(4), I(5)); }
API(CreateIconIndirect) { (void)c; return icon_new(); }
/* The image is checked but not kept: icons are not drawn. */
API(CreateIconFromResourceEx) { u8 *p = P(u8, 0); u32 n = U(1), z = 0; if (p && n >= 4) memcpy(&z, p, 4); if (!(n >= 40 && z == 40) && !(n >= 33 && !memcmp(p, "\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16))) return fail(c, E_PARAM); return icon_new(); }
/* Menus keep their items so programs can read them back; the host's own menu bar shows no copy. */
typedef struct Menu { struct { u64 id, sub; u32 fl; char *t; } it[128]; int n; } Menu;
static Menu *g_menus[256];
static Menu *menu(u64 h) { u32 i = (u32)h - 0x02000000u; return i < 256 ? g_menus[i] : NULL; }
API(CreateMenu) { (void)c; for (u32 i = 0; i < 256; i++) if (!g_menus[i]) { g_menus[i] = need(calloc(1, sizeof(Menu))); return 0x02000000u + i; } return 0; }
ALIAS(CreatePopupMenu, CreateMenu)
static bool menu_free(u64 h) { Menu *m = menu(h); if (!m) return false; g_menus[(u32)h - 0x02000000u] = NULL; for (int i = 0; i < m->n; i++) { if (m->it[i].sub) menu_free(m->it[i].sub); free(m->it[i].t); } free(m); return true; }
API(DestroyMenu) { return menu_free(A(0)); }
AW(AppendMenu) { Menu *m = menu(A(0)); if (!m || m->n == 128) return 0; char *t = U(1) & 0x904 ? NULL : str_in(c, W, A(3)); m->it[m->n].fl = U(1); m->it[m->n].id = A(2); m->it[m->n].sub = U(1) & 0x10 ? A(2) : 0; m->it[m->n++].t = t ? strdup(t) : NULL; return 1; }
API(GetMenuItemCount) { Menu *m = menu(A(0)); return m ? (u32)m->n : (u32)-1; }
API(GetSubMenu) { Menu *m = menu(A(0)); return m && U(1) < (u32)m->n ? m->it[U(1)].sub : 0; }
API(SetMenu) { Wnd *w = wnd(A(0)); if (!w) return 0; w->menu = A(1); size_msgs(c, w, false, true); return 1; }
API(GetMenu) { Wnd *w = wnd(A(0)); return w && !w->parent ? w->menu : 0; }
API(GetSystemMenu) { static u64 sm; if (!sm) sm = api_CreateMenu(c); return sm; }
CONST(TrackPopupMenu, 0) CONST(TrackPopupMenuEx, 0) CONST(EnableMenuItem, 0) CONST(CheckMenuItem, 0) CONST(CheckMenuRadioItem, 1)
API(DrawMenuBar) { Wnd *w = wnd(A(0)); if (w) mark(w, false); return w != NULL; }
AW(LoadMenu) { return load_menu_res(A(0) ? mod_of(A(0)) : ps_exe, A(1), W); }
AW(SetMenuItemInfo) { return set_menu_item_info_impl(c, W); }
CONST(ModifyMenuW, 1) CONST(DeleteMenu, 1) CONST(InsertMenuW, 1)
/* A headless message box is still a window to the calling program. Give
 * other threads a chance to read and dismiss it; in unattended runs retain
 * the previous default response rather than hanging on a modal dialog. */
static const u8 box_ids[][3] = {{1},{1,2},{3,4,5},{6,7,2},{6,7},{4,2},{2,10,11}};
typedef struct Box { struct Box *prev; u64 h; u32 kind, reply; } Box;
static _Thread_local Box *t_box;
static u64 box_proc(Cpu *c) {
    u64 h = A(0);
    Box *box = t_box;
    while (box && box->h != h) box = box->prev;
    if (box && (U(1) == 0x111 || U(1) == 0x10)) {
        u32 id = U(1) == 0x10 ? (box->kind ? 2 : 1) : (u16)A(2);
        for (int i = 0; !box->reply && i < 3 && box_ids[box->kind][i]; i++) {
            if (box_ids[box->kind][i] == id) box->reply = id;
        }
        return 0;
    }
    return def_proc(c, h, U(1), A(2), A(3), true);
}
static u64 message_box(Cpu *c, u64 owner, const char *title, const char *text, u32 kind, u32 fallback) {
    static const u16 *const labels[] = {NULL, u"OK", u"Cancel", u"Abort", u"Retry", u"Ignore", u"Yes", u"No", NULL, NULL, u"Try Again", u"Continue"};
    if (kind >= sizeof box_ids / sizeof box_ids[0] || atomic_load(&g_threads) <= 1) return fallback;
    u64 active = g_active, focus = g_focus;
    u16 *cap = wide_dup(title), *body = wide_dup(text);
    u64 h = create(c, true, 1, (u64)u"#32770", (u64)cap, 0x80C80000, 80, 80, 440, 180, owner, 0, 0, 0);
    Wnd *d = wnd(h);
    if (d) {
        Box box = {.prev = t_box, .h = h, .kind = kind};
        t_box = &box;
        d->proc = ps_thunk_fn(box_proc);
        create(c, true, 0, (u64)u"STATIC", (u64)body, 0x50000000, 14, 12, 396, 82, h, 0xffff, 0, 0);
        for (int i = 0; i < 3 && box_ids[kind][i]; i++) {
            u32 id = box_ids[kind][i];
            create(c, true, 0, (u64)u"BUTTON", (u64)labels[id], 0x50010000, 132 + i * 94, 98, 88, 28, h, id, 0, 0);
        }
        show(c, d, true);
        u64 until = now_ns() + 1000000000ull;
        while (!box.reply && !d->dead && now_ns() < until) {
            Msg m;
            int r = next_msg(c, &m, NULL, 0, 0, true, false);
            if (r < 0) { usleep(1000); continue; }
            if (!r) { Queue *q = queue(c); pthread_mutex_lock(&g_ul); q->quit = true; q->code = (i32)m.w; pthread_mutex_unlock(&g_ul); break; }
            dispatch(c, &m);
        }
        if (box.reply) fallback = box.reply;
        t_box = box.prev;
        if (!d->dead) destroy(c, d);
        g_active = wnd(active) ? active : 0;
        g_focus = wnd(focus) ? focus : 0;
    }
    free(cap); free(body);
    return fallback;
}
AW(MessageBox) {
    char *t = str_in(c, W, A(1)), *k = str_in(c, W, A(2));
    if (ps_opt.gui) return (u64)ps_gui_message_box(t ? t : "", k ? k : "Error", U(3));
    fprintf(stderr, "[%s] %s\n", k ? k : "Error", t ? t : "");
    u32 b = U(3) & 15;
    return message_box(c, A(0), k ? k : "Error", t ? t : "", b, b == 3 || b == 4 ? 6 : b == 2 ? 3 : b == 5 || b == 6 ? 2 : 1);
}
ALIAS(MessageBoxExW, MessageBoxW)
API(IntersectRect) { i32 *o = P(i32, 0), *a = P(i32, 1), *b = P(i32, 2), r[4] = {a[0] > b[0] ? a[0] : b[0], a[1] > b[1] ? a[1] : b[1], a[2] < b[2] ? a[2] : b[2], a[3] < b[3] ? a[3] : b[3]}; bool k = r[0] < r[2] && r[1] < r[3]; if (!k) memset(r, 0, 16); memcpy(o, r, 16); return k; }
API(UnionRect) { i32 *o = P(i32, 0), *a = P(i32, 1), *b = P(i32, 2), r[4] = {a[0] < b[0] ? a[0] : b[0], a[1] < b[1] ? a[1] : b[1], a[2] > b[2] ? a[2] : b[2], a[3] > b[3] ? a[3] : b[3]}; memcpy(o, r, 16); return 1; }
API(SetRect) { i32 *r = P(i32, 0); i32 v[4] = {I(1), I(2), I(3), I(4)}; memcpy(r, v, 16); return 1; }
API(SetRectEmpty) { memset(P(void, 0), 0, 16); return 1; }
API(CopyRect) { memcpy(P(void, 0), P(void, 1), 16); return 1; }
API(OffsetRect) { i32 *r = P(i32, 0); r[0] += I(1); r[2] += I(1); r[1] += I(2); r[3] += I(2); return 1; }
API(InflateRect) { i32 *r = P(i32, 0); r[0] -= I(1); r[2] += I(1); r[1] -= I(2); r[3] += I(2); return 1; }
API(PtInRect) { i32 *r = P(i32, 0), x = (i32)A(1), y = (i32)(A(1) >> 32); return x >= r[0] && x < r[2] && y >= r[1] && y < r[3]; }
API(IsRectEmpty) { i32 *r = P(i32, 0); return r[0] >= r[2] || r[1] >= r[3]; }
API(EqualRect) { return !memcmp(P(void, 0), P(void, 1), 16); }
CONST(InitCommonControls, 0) CONST(InitCommonControlsEx, 1) CONST(DwmSetWindowAttribute, 0) CONST(DwmExtendFrameIntoClientArea, 0) CONST(SetWindowTheme, 0) CONST(Shell_NotifyIconW, 1) CONST(Shell_NotifyIconA, 1) CONST(SetCurrentProcessExplicitAppUserModelID, 0) CONST(SHAppBarMessage, 0) API(OpenThemeData) { return ux_open_theme(c); } API(CloseThemeData) { return ux_close_theme(c); } CONST(IsThemeActive, 1)
API(DwmIsCompositionEnabled) { PUT(u32, 0, 1); return 0; }
void ps_gui_event(u64 h, u32 m, u64 wp, u64 lp) { /* from the host's window: find the control it is meant for */
    Wnd *w = wnd(h);
    if (!w || !w->owner) return;
    if (w->style & 0x08000000 && (m == 0x10 || (m >= 0x100 && m <= 0x109) || (m >= 0x200 && m <= 0x20E))) return; /* a dialog of it is open */
    if (m == 0x100 || m == 0x101) { u8 *k = &g_keys[wp & 255]; *k = m == 0x101 ? *k & 1 : *k & 0x80 ? *k : (u8)(0x80 | (*k ^ 1)); }
    if (m >= 0x200 && m <= 0x20E) {
        int x = (i16)lp, y = (i16)(lp >> 16), ox, oy;
        origin(w, &ox, &oy);
        g_mouse[0] = x + ox; g_mouse[1] = y + oy;
        Wnd *cap = wnd(g_capture);
        if (cap) { int cx, cy; origin(cap, &cx, &cy); lp = xy(g_mouse[0] - cx, g_mouse[1] - cy); w = cap; }
        else for (bool more = true; more;) { more = false; for (int i = MAXW - 1; i >= 0; i--) { Wnd *k = g_wnd[i]; int cx, cy, cw, ch; if (!k || k->dead || k->parent != w || !k->shown || (k->style & 0x08000000)) continue; origin(k, &cx, &cy); client(k, &cw, &ch); if (g_mouse[0] >= cx && g_mouse[1] >= cy && g_mouse[0] < cx + cw && g_mouse[1] < cy + ch) { w = k; lp = xy(g_mouse[0] - cx, g_mouse[1] - cy); more = true; break; } } }
    } else if (m >= 0x100 && m <= 0x109) { Wnd *f = wnd(g_focus); if (f) w = f; }
    else if (m == 5) { int l, t, r, b; frame_of(w->style, w->ex, w->menu, &l, &t, &r, &b); w->w = (i16)lp + l + r; w->hgt = (i16)(lp >> 16) + t + b; mark(w, true); }
    if (w->owner) post(w->owner, (Msg){.h = w->h, .m = m, .w = wp, .l = lp});
}

/* ---- shell, COM basics ---- */
static const char *folder(u32 id) { switch (id & 0xff) { case 0x00: case 0x10: return "C:\\users\\user\\Desktop"; case 0x05: return "C:\\users\\user\\Documents"; case 0x1a: return "C:\\users\\user\\AppData\\Roaming"; case 0x1c: return "C:\\users\\user\\AppData\\Local"; case 0x23: return "C:\\ProgramData"; case 0x24: return "C:\\windows"; case 0x25: return "C:\\windows\\system32"; case 0x26: return "C:\\Program Files"; case 0x2a: return "C:\\Program Files (x86)"; case 0x28: return "C:\\users\\user"; } return NULL; }
static u64 folder_path(Cpu *c, bool w, u32 id, u64 out) { const char *f = folder(id); if (!f) return 0x80070057; char *h = host_path(c, f); for (char *p = h + strlen(g_c) + 1; (p = strchr(p, '/')); p++) { *p = 0; mkdir(h, 0755); *p = '/'; } mkdir(h, 0755); str_cut(w, out, 260, f); return 0; }
AW(SHGetFolderPath) { return folder_path(c, W, U(1), A(4)); }
AW(SHGetSpecialFolderPath) { return !folder_path(c, W, U(2), A(1)); }
API(SHGetKnownFolderPath) {
    static const struct { u32 g; u32 id; } t[] = {{0x3EB685DB, 0x1a}, {0xF1B32785, 0x1c}, {0x62AB5D82, 0x23}, {0x5E6C858F, 0x28}, {0xFDD39AD0, 0x05}, {0xB4BFCC3A, 0x10}, {0x905E63B6, 0x26}, {0xF38BF404, 0x24}, {0x1AC14E77, 0x25}, {0x7C5A40EF, 0x2a}};
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (t[i].g == *P(u32, 0)) { u16 b[260]; folder_path(c, true, t[i].id, (u64)b); size_t n = len16(b) * 2 + 2; void *p = need(malloc(n)); memcpy(p, b, n); *P(u64, 3) = (u64)p; return 0; }
    *P(u64, 3) = 0;
    return 0x80070002;
}
static u64 shell_open(Cpu *c, const char *f, const char *args, const char *dir, Obj **proc) { char *e = exe_search(c, f); if (!e) return fail(c, E_NOFILE); char *cmd = tmp(c, strlen(f) + (args ? strlen(args) : 0) + 8); sprintf(cmd, "\"%s\"%s%s", f, args ? " " : "", args ? args : ""); int fds[3] = {0, 1, 2}; Obj *o = spawn(c, e, cmd, NULL, dir && *dir ? host_path(c, dir) : NULL, fds, NULL); if (proc) *proc = o; else h_put(o); return o != NULL; }
AW(ShellExecuteEx) { u8 *p = P(u8, 0); u64 f, a, d; Obj *o = NULL; memcpy(&f, p + 24, 8); memcpy(&a, p + 32, 8); memcpy(&d, p + 40, 8); u64 r = f ? shell_open(c, str_in(c, W, f), str_in(c, W, a), str_in(c, W, d), &o) : 0; u64 h = o ? h_add(o) : 0; h_put(o); memcpy(p + 104, &h, 8); return r; }
AW(ShellExecute) { return shell_open(c, str_in(c, W, A(2)), str_in(c, W, A(3)), str_in(c, W, A(4)), NULL) ? 42 : 2; }
API(StrStrIW) { u16 *a = P(u16, 0); size_t n = len16(P(u16, 1)), m = len16(a); for (size_t i = 0; i + n <= m; i++) if (!cmp16(a + i, (i64)n, P(u16, 1), (i64)n, true)) return (u64)(a + i); return 0; }
AW(PathFileExists) { struct stat st; char *p = PATHARG(0); return p && !stat(p, &st); }
API(PathCombineW) { char *a = str_in(c, true, A(1)), *b = str_in(c, true, A(2)); char *t = tmp(c, strlen(a ? a : "") + strlen(b ? b : "") + 4); bool abs = b && (b[0] == '\\' || (b[0] && b[1] == ':')); sprintf(t, "%s%s%s", abs || !a ? "" : a, abs || !a || !b || !*a || a[strlen(a) - 1] == '\\' ? "" : "\\", b ? b : ""); str_cut(true, A(0), 260, t); return A(0); }
API(PathFindFileNameW) { u16 *s = P(u16, 0), *r = s; for (; *s; s++) if ((*s == '\\' || *s == '/' || *s == ':') && s[1] && s[1] != '\\') r = s + 1; return (u64)r; }
API(PathFindExtensionW) { u16 *s = P(u16, 0), *r = NULL; for (; *s; s++) { if (*s == '.') r = s; else if (*s == '\\' || *s == ' ') r = NULL; } return (u64)(r ? r : s); }
API(PathRemoveFileSpecW) { u16 *s = P(u16, 0); size_t n = len16(s); while (n && s[n - 1] != '\\' && s[n - 1] != '/') n--; if (!n) return 0; if (n > 1 && s[n - 2] != ':') n--; s[n] = 0; return 1; }
API(PathAppendW) { u16 *s = P(u16, 0), *a = P(u16, 1); size_t n = len16(s); if (n && s[n - 1] != '\\') s[n++] = '\\'; if (*a == '\\') a++; memcpy(s + n, a, len16(a) * 2 + 2); return 1; }
API(PathIsRelativeW) { u16 *s = P(u16, 0); return !(s[0] == '\\' || (s[0] && s[1] == ':')); }
/* Text helpers of shlwapi. */
static int cmp_n(const u16 *a, const u16 *b, i64 n, bool ic) { i64 x = 0, y = 0; while (x < n && a[x]) x++; while (y < n && b[y]) y++; return cmp16(a, x, b, y, ic); }
API(StrCmpNIW) { return (u64)(u32)cmp_n(P(u16, 0), P(u16, 1), I(2), true); }
API(StrCmpNW) { return (u64)(u32)cmp_n(P(u16, 0), P(u16, 1), I(2), false); }
API(PathStripPathW) { u16 *s = P(u16, 0), *f = (u16 *)api_PathFindFileNameW(c); if (f != s) memmove(s, f, (len16(f) + 1) * 2); return 0; }
API(PathRemoveExtensionW) { *(u16 *)api_PathFindExtensionW(c) = 0; return 0; }
/* Dropped files: a DROPFILES block (offset, point, flags) followed by a list of names. */
AW(DragQueryFile) {
    u8 *d = P(u8, 0);
    u32 want = U(1), cap = U(3), at, wide, i = 0;
    if (!d) return 0;
    memcpy(&at, d, 4); memcpy(&wide, d + 16, 4);
    for (u64 p = (u64)(d + at);; i++) {
        size_t n = wide ? len16((u16 *)p) : strlen((char *)p);
        if (!n) return want == 0xFFFFFFFF ? i : 0;
        if (i == want) { char *s = str_in(c, wide, p); u32 k = str_units(W, s) - 1; if (!A(2)) return k; if (!cap) return 0; str_cut(W, A(2), cap, s); return k < cap ? k : cap - 1; }
        p += (n + 1) * (wide ? 2 : 1);
    }
}
API(DragQueryPoint) { u8 *d = P(u8, 0); i32 nc; memcpy(P(void, 1), d + 4, 8); memcpy(&nc, d + 12, 4); return !nc; }
API(DragFinish) { return api_LocalFree(c) * 0; }
static u64 com_call(Cpu *c, u64 o, int slot) {
    /* PE32 interface pointers have been widened by the API thunk, but both
     * the vtable pointer and its entries are still guest DWORDs. */
    if (ps_bias) {
        u32 *vt = (u32 *)ptr32(*(u32 *)o);
        return PS_CALL(c, ptr32(vt[slot]), o);
    }
    return PS_CALL(c, (*(u64 **)o)[slot], o);
}
API(RegisterDragDrop) { Wnd *w = wnd(A(0)); u64 t = A(1); if (!w) return 0x80040102; if (!t) return 0x80070057; if (w->drop) return 0x80040101; w->drop = t; com_call(c, t, 1); return 0; }
API(RevokeDragDrop) { Wnd *w = wnd(A(0)); if (!w) return 0x80040102; u64 t = w->drop; if (!t) return 0x80040100; w->drop = 0; com_call(c, t, 2); return 0; }
API(ReleaseStgMedium) {
    u8 *m = P(u8, 0);
    u32 ty;
    u64 h, owner, z = 0;
    if (!m) return 0;
    memcpy(&ty, m, 4); memcpy(&h, m + 8, 8); memcpy(&owner, m + 16, 8);
    memcpy(m, &z, 4); memcpy(m + 16, &z, 8);
    if (h && (ty == 4 || ty == 8)) com_call(c, h, 2);
    else if (h && !owner) switch (ty) {
        case 1: case 32: c->r[RCX] = h; api_LocalFree(c); break;
        case 2: { char *p = host_path(c, str_in(c, true, h)); if (p) unlink(p); free((void *)h); break; }
        case 16: c->r[RCX] = h; api_DeleteObject(c); break;
    }
    if (owner) com_call(c, owner, 2);
    return 0;
}
/* IStream over memory. Clones share the bytes and keep their own position. */
typedef struct Bytes { pthread_mutex_t m; int refs; u8 *p; u64 n; } Bytes;
typedef struct Stream { const u64 *vt; atomic_int refs; Bytes *b; u64 at; } Stream;
enum { STG_FUNC = 0x80030001, STG_POINTER = 0x80030009, STG_FULL = 0x80030070 };
static u64 stream_new(Bytes *b, u64 at);
static bool bytes_size(Bytes *b, u64 n) { if (n > 0xFFFFFFFFu) return false; if (n > b->n) { u8 *p = realloc(b->p, n); if (!p) return false; memset(p + b->n, 0, n - b->n); b->p = p; } b->n = n; return true; }
static u64 st_query(Cpu *c) {
    static const u8 tail[8] = {0xC0, 0, 0, 0, 0, 0, 0, 0x46};
    u32 *g = P(u32, 1);
    if (!A(2)) return 0x80004003;
    if ((g[0] == 0 || g[0] == 0xC || g[0] == 0x0C733A30) && (g[0] == 0x0C733A30 ? g[1] == 0x11CE2A1C && g[2] == 0xAA00E5AD && g[3] == 0x3D774400 : !g[1] && !memcmp(g + 2, tail, 8))) { atomic_fetch_add(&P(Stream, 0)->refs, 1); *P(u64, 2) = A(0); return 0; }
    *P(u64, 2) = 0;
    return 0x80004002;
}
static u64 st_addref(Cpu *c) { return (u32)atomic_fetch_add(&P(Stream, 0)->refs, 1) + 1; }
static u64 st_release(Cpu *c) {
    Stream *s = P(Stream, 0);
    int r = atomic_fetch_sub(&s->refs, 1) - 1;
    if (r) return (u32)r;
    pthread_mutex_lock(&s->b->m);
    bool last = !--s->b->refs;
    pthread_mutex_unlock(&s->b->m);
    if (last) { pthread_mutex_destroy(&s->b->m); free(s->b->p); free(s->b); }
    free(s);
    return 0;
}
static u32 st_take(Stream *s, void *to, u32 n) { pthread_mutex_lock(&s->b->m); u64 left = s->at < s->b->n ? s->b->n - s->at : 0; if (n > left) n = (u32)left; if (n) memcpy(to, s->b->p + s->at, n); s->at += n; pthread_mutex_unlock(&s->b->m); return n; }
static u64 st_read(Cpu *c) { if (!A(1)) return STG_POINTER; u32 n = st_take(P(Stream, 0), P(void, 1), U(2)); PUT(u32, 3, n); return n < U(2); }
static u64 st_write(Cpu *c) {
    Stream *s = P(Stream, 0);
    u32 n = U(2);
    if (!A(1)) return STG_POINTER;
    pthread_mutex_lock(&s->b->m);
    bool ok = !n || s->at + n <= s->b->n || bytes_size(s->b, s->at + n);
    if (ok && n) { memcpy(s->b->p + s->at, P(void, 1), n); s->at += n; }
    pthread_mutex_unlock(&s->b->m);
    PUT(u32, 3, ok ? n : 0);
    return ok ? 0 : STG_FULL;
}
static u64 st_seek(Cpu *c) { Stream *s = P(Stream, 0); u32 o = U(2); if (o > 2) return STG_FUNC; i64 v = (i64)(o == 0 ? 0 : o == 1 ? s->at : s->b->n) + (i64)A(1); if (v < 0) return STG_FUNC; s->at = (u64)v; PUT(u64, 3, v); return 0; }
static u64 st_resize(Cpu *c) { Stream *s = P(Stream, 0); pthread_mutex_lock(&s->b->m); bool ok = bytes_size(s->b, A(1)); pthread_mutex_unlock(&s->b->m); return ok ? 0 : STG_FULL; }
static u64 st_copy(Cpu *c) {
    Stream *s = P(Stream, 0);
    u64 to = A(1), left = A(2), *rd = P(u64, 3), *wr = P(u64, 4), in = 0, out = 0, r = 0;
    u8 b[4096];
    if (!to) return STG_POINTER;
    while (left && !(r >> 31 & 1)) {
        u32 n = st_take(s, b, left < sizeof b ? (u32)left : (u32)sizeof b), k = 0;
        if (!n) break;
        r = (u32)PS_CALL(c, (*(u64 **)to)[4], to, (u64)b, n, (u64)&k);
        in += n; out += k; left -= n;
    }
    if (rd) *rd = in;
    if (wr) *wr = out;
    return r;
}
static u64 st_ok(Cpu *c) { (void)c; return 0; }
static u64 st_no(Cpu *c) { (void)c; return STG_FUNC; }
static u64 st_stat(Cpu *c) { u8 *o = P(u8, 1); u32 ty = 2, mode = 2; if (!o) return STG_POINTER; memset(o, 0, 80); memcpy(o + 8, &ty, 4); memcpy(o + 16, &P(Stream, 0)->b->n, 8); memcpy(o + 48, &mode, 4); return 0; }
static u64 st_clone(Cpu *c) { Stream *s = P(Stream, 0); if (!A(1)) return STG_POINTER; pthread_mutex_lock(&s->b->m); s->b->refs++; pthread_mutex_unlock(&s->b->m); *P(u64, 1) = stream_new(s->b, s->at); return 0; }
static u64 g_stream_vt[14];
static void stream_vt(void) { static const ApiFn f[14] = {st_query, st_addref, st_release, st_read, st_write, st_seek, st_resize, st_copy, st_ok, st_ok, st_no, st_no, st_stat, st_clone}; for (int i = 0; i < 14; i++) g_stream_vt[i] = ps_thunk_fn(f[i]); }
static u64 stream_new(Bytes *b, u64 at) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, stream_vt);
    Stream *s = need(calloc(1, sizeof *s));
    s->vt = g_stream_vt; s->b = b; s->at = at;
    atomic_init(&s->refs, 1);
    return (u64)s;
}
API(SHCreateMemStream) {
    Bytes *b = need(calloc(1, sizeof *b));
    pthread_mutex_init(&b->m, NULL);
    b->refs = 1;
    if (A(0) && U(1)) { if (!bytes_size(b, U(1))) { free(b); return 0; } memcpy(b->p, P(void, 0), U(1)); }
    return stream_new(b, 0);
}
CONST(CoInitializeEx, 0) CONST(CoInitialize, 0) CONST(OleInitialize, 0) CONST(CoUninitialize, 0) CONST(OleUninitialize, 0) CONST(CoInitializeSecurity, 0)
API(CoTaskMemAlloc) { return (u64)malloc(A(0) ? A(0) : 1); }
API(CoTaskMemRealloc) { return (u64)realloc(P(void, 0), A(1) ? A(1) : 1); }
API(CoTaskMemFree) { free(P(void, 0)); return 0; }
API(CoCreateGuid) { u8 *g = P(u8, 0); ps_random(g, 16); g[7] = (u8)((g[7] & 15) | 0x40); g[8] = (u8)((g[8] & 63) | 0x80); return 0; }
ALIAS(UuidCreate, CoCreateGuid)
API(StringFromGUID2) { u8 *g = P(u8, 0); u32 a; u16 b, d; char t[48]; memcpy(&a, g, 4); memcpy(&b, g + 4, 2); memcpy(&d, g + 6, 2); snprintf(t, sizeof t, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", a, b, d, g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]); if (I(2) < 39) return 0; str_cut(true, A(1), U(2), t); return 39; }
static u64 bstr(const u16 *s, u32 n) { u8 *p = need(malloc(n * 2 + 8)); u32 b = n * 2; memcpy(p + 2, &b, 4); p = (u8 *)need(realloc(p, n * 2 + 16)); memcpy(p + 4, &b, 4); if (s) memcpy(p + 8, s, b); memset(p + 8 + b, 0, 2); return (u64)(p + 8); }
API(SysAllocString) { return A(0) ? bstr(P(u16, 0), (u32)len16(P(u16, 0))) : 0; }
API(SysAllocStringLen) { return bstr(P(u16, 0), U(1)); }
API(SysFreeString) { if (A(0)) free(P(u8, 0) - 8); return 0; }
API(SysStringLen) { return A(0) ? P(u32, 0)[-1] / 2 : 0; }
API(VariantInit) { memset(P(void, 0), 0, 24); return 0; }
API(VariantClear) { u16 *v = P(u16, 0); if (v[0] == 8 && ((u64 *)(void *)v)[1]) free((u8 *)((u64 *)(void *)v)[1] - 8); memset(v, 0, 24); return 0; }
static _Thread_local u32 t_dlg_err;
CONST(ChooseColorW, (t_dlg_err = 0)) CONST(ChooseFontW, (t_dlg_err = 0)) CONST(CommDlgExtendedError, t_dlg_err)
/* The dialog that asks for a file to open: a window of the program like any other, with the control numbers of dlgs.h. It waits until
 * it is answered, chooses nothing by itself and lists only the folder it shows. */
enum { D_OK = 1, D_CANCEL = 2, D_NOTE = 0x440, D_FOLDER = 0x441, D_LIST = 0x460, D_KIND = 0x470, D_NAME = 0x480 };
enum { OFN_NOCHDIR = 8, OFN_HOOKS = 0x20 | 0x40 | 0x80, OFN_NOCHECK = 0x100, OFN_MULTI = 0x200, OFN_OTHEREXT = 0x400, OFN_PATHMUST = 0x800, OFN_FILEMUST = 0x1000, OFN_ASKNEW = 0x2000 };
typedef struct OpenFile { u32 size, p0; u64 owner, inst, filter, custom; u32 ncustom, index; u64 file; u32 nfile, p1; u64 title; u32 ntitle, p2; u64 dir, caption; u32 flags; u16 name_at, ext_at; u64 defext; } OpenFile;
typedef struct FileDlg { struct FileDlg *up; u64 h; OpenFile *o; u32 index; bool done, save, folders, wide; char *dir, *mask, *asked, *pick; char **many; size_t count; } FileDlg;
static _Thread_local FileDlg *t_dlg;
static void set_str(char **p, const char *s) { char *n = s ? need(strdup(s)) : NULL; free(*p); *p = n; }
static Wnd *dlg_item(FileDlg *f, u32 id) { for (int i = 0; i < MAXW; i++) { Wnd *w = g_wnd[i]; if (w && !w->dead && w->parent && w->parent->h == f->h && w->menu == id) return w; } return NULL; }
static void dlg_say(Cpu *c, FileDlg *f, u32 id, const char *s) { u16 *t = wide_dup(s); send_msg(c, dlg_item(f, id), 0x0C, 0, (u64)t); free(t); }
static void dlg_add(Cpu *c, Wnd *w, const char *s) { u16 *t = wide_dup(s); send_msg(c, w, 0x180, 0, (u64)t); free(t); }
static void dlg_end(Cpu *c, FileDlg *f) { f->done = true; post(c, (Msg){0}); } /* the empty message wakes the loop */
static bool is_folder(const char *host) { struct stat st; return host && !stat(host, &st) && S_ISDIR(st.st_mode); }
static bool mask_fits(const char *mask, const char *name) {
    for (const char *p = mask; *p;) {
        char one[256];
        size_t n = strcspn(p, ";"), k = n < sizeof one ? n : sizeof one - 1;
        memcpy(one, p, k);
        one[k] = 0;
        for (p += n; *p == ';' || *p == ' '; p++) {}
        if (!strcmp(one, "*.*") || glob(one, name)) return true;
    }
    return !*mask;
}
static int by_text(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void dlg_list(Cpu *c, FileDlg *f) { /* folders end with a backslash and come first */
    Wnd *l = dlg_item(f, D_LIST);
    char *host = need(strdup(host_path(c, f->dir))), **v[2] = {NULL, NULL};
    size_t n[2] = {0, 0};
    DIR *d = opendir(host);
    for (struct dirent *e; d && (e = readdir(d));) {
        char p[PATH_MAX], t[PATH_MAX];
        struct stat st;
        if (!strcmp(e->d_name, ".") || snprintf(p, sizeof p, "%s/%s", host, e->d_name) >= (int)sizeof p || stat(p, &st)) continue;
        int k = !S_ISDIR(st.st_mode);
        if (k && (!S_ISREG(st.st_mode) || !mask_fits(f->mask, e->d_name))) continue;
        snprintf(t, sizeof t, "%s%s", e->d_name, k ? "" : "\\");
        v[k] = need(realloc(v[k], (n[k] + 1) * sizeof *v[k]));
        v[k][n[k]++] = need(strdup(t));
    }
    send_msg(c, l, 0x184, 0, 0);
    for (int k = 0; k < 2; k++) { if (n[k]) qsort(v[k], n[k], sizeof *v[k], by_text); for (size_t i = 0; i < n[k]; i++) { dlg_add(c, l, v[k][i]); free(v[k][i]); } free(v[k]); }
    dlg_say(c, f, D_FOLDER, f->dir);
    dlg_say(c, f, D_NOTE, d ? "" : "This folder cannot be read.");
    if (d) closedir(d);
    free(host);
}
/* The nth pair (from 1) of a list of descriptions and patterns that an empty text ends. */
static const u16 *filter_at(u64 list, u32 nth, bool pattern) {
    const u16 *p = (const u16 *)list;
    while (p && *p) {
        const u16 *m = p + len16(p) + 1;
        if (!--nth) return pattern ? m : p;
        p = m + len16(m) + 1;
    }
    return NULL;
}
static bool name_ok(const char *s) { for (const char *p = s; *p; p++) if ((u8)*p < 32 || strchr("<>|\"", *p) || (*p == ':' && !(p == s + 1 && isalpha((u8)*s)))) return false; return true; }
static void dlg_accept(Cpu *c, FileDlg *f) {
    Wnd *edit = dlg_item(f, D_NAME);
    if (!edit) return;
    char *s = need(strdup(edit->text)), *t = s, *p;
    size_t n = strlen(t);
    struct stat st;
    while (n && t[n - 1] == ' ') t[--n] = 0;
    while (*t == ' ') { t++; n--; }
    if (!f->save && (f->o->flags & OFN_MULTI) && *t == '"' && strchr(t+1,'"') && strchr(strchr(t+1,'"')+1,'"')) {
        /* Explorer's edit control takes a list of quoted base names. */
        char **v = NULL; size_t count = 0;
        while (*t == '"' && (p = strchr(++t,'"'))) {
            *p = 0;
            if (!*t || !name_ok(t) || strpbrk(t,"\\/:*?")) break;
            char *path = need(malloc(strlen(f->dir) + strlen(t) + 2));
            sprintf(path, "%s\\%s", f->dir,t);
            if (stat(host_path(c,path),&st) || (bool)S_ISDIR(st.st_mode) != f->folders) { free(path); break; }
            v = need(realloc(v,(count+1)*sizeof *v)); v[count++] = path;
            t = p+1; while (*t == ' ') t++;
        }
        if (!*t && count > 1) { f->many = v; f->count = count; dlg_end(c,f); }
        else { for (size_t i=0;i<count;i++) free(v[i]); free(v); dlg_say(c,f,D_NOTE,"Check the selected names."); }
        free(s); return;
    }
    if (n > 1 && *t == '"' && t[n - 1] == '"') { t[n - 1] = 0; t++; }
    if (!*t) { free(s); return; }
    if (strpbrk(t, "*?") && !strpbrk(t, "\\/:")) { set_str(&f->mask, t); dlg_list(c, f); free(s); return; }
    if (strpbrk(t, "*?") || (!(f->o->flags & OFN_NOCHECK) && !name_ok(t))) { dlg_say(c, f, D_NOTE, "This file name is not valid."); free(s); return; }
    char *j = need(malloc(strlen(f->dir) + strlen(t) + 2));
    if (t[0] && t[1] == ':') strcpy(j, t);
    else if (*t == '\\' || *t == '/') sprintf(j, "%.*s%s", t[1] == '\\' || t[1] == '/' ? 0 : 2, f->dir, t);
    else sprintf(j, "%s\\%s", f->dir, t);
    free(s);
    char *path = need(strdup(full_path(c, j)));
    free(j);
    bool there = !stat(host_path(c, path), &st);
    if (f->folders) {
        if (there && S_ISDIR(st.st_mode)) { f->pick = path; dlg_end(c,f); }
        else { free(path); dlg_say(c,f,D_NOTE,"Choose a folder."); }
        return;
    }
    if (there && S_ISDIR(st.st_mode)) { set_str(&f->dir, path); free(path); dlg_say(c, f, D_NAME, ""); dlg_list(c, f); return; }
    char *ext = str_in(c, true, f->o->defext), *last = strrchr(path, '\\');
    if ((!there || f->save) && ext && *ext && last && !strchr(last, '.')) {
        path = need(realloc(path, strlen(path) + strlen(ext) + 2));
        strcat(strcat(path, "."), ext);
        there = !stat(host_path(c, path), &st);
    }
    const char *no = there && !S_ISREG(st.st_mode) ? "This is not a file." : NULL;
    if (!there && f->o->flags & (OFN_FILEMUST | OFN_PATHMUST)) {
        char *up = need(strdup(path));
        if ((p = strrchr(up, '\\'))) p[1] = 0;
        if (!is_folder(host_path(c, up))) no = "This folder does not exist.";
        else if (f->o->flags & OFN_FILEMUST) no = "This file does not exist.";
        free(up);
    }
    if (!no && !there && f->o->flags & OFN_ASKNEW && (!f->asked || strcmp(f->asked, path))) { set_str(&f->asked, path); no = "This file does not exist. Choose Open again to create it."; }
    if (!no && there && f->save && (f->o->flags & 2) && (!f->asked || strcmp(f->asked,path))) {
        set_str(&f->asked,path); no = "File exists. Choose Save again to replace it.";
    }
    if (no) { dlg_say(c, f, D_NOTE, no); free(path); return; }
    f->pick = path;
    dlg_end(c, f);
}
static u64 dlg_proc(Cpu *c) {
    u64 h = A(0), wp = A(2), lp = A(3);
    u32 m = U(1);
    FileDlg *f = t_dlg;
    while (f && f->h != h) f = f->up;
    if (f && !f->done) switch (m) {
    case 0x10: dlg_end(c, f); return 0;
    case 0x02: dlg_end(c, f); break;
    case 0x111:
        switch (wp & 0xffff) {
        case D_OK: dlg_accept(c, f); break;
        case D_CANCEL: dlg_end(c, f); break;
        case D_LIST: { Wnd *l = dlg_item(f, D_LIST); if (wp >> 16 == 1 && l && l->sel > 0 && l->sel <= l->itemn) dlg_say(c, f, D_NAME, l->items[l->sel - 1]); break; }
        case D_KIND: { Wnd *l = dlg_item(f, D_KIND); const u16 *k = wp >> 16 == 1 && l && l->sel > 0 ? filter_at(f->o->filter, (u32)l->sel, true) : NULL; if (k) { f->index = (u32)l->sel; set_str(&f->mask, str_in(c, true, (u64)k)); dlg_list(c, f); } break; }
        }
        return 0;
    }
    if (f && m == 0x02) { send_msg(c, dlg_item(f, D_LIST), 0x184, 0, 0); send_msg(c, dlg_item(f, D_KIND), 0x184, 0, 0); }
    return f && f->done && (m == 0x10 || m == 0x111) ? 0 : def_proc(c, h, m, wp, lp, true);
}
static bool dlg_key(Cpu *c, FileDlg *f, const Msg *m) { /* Enter, Escape and Tab belong to the dialog, not to the control */
    Wnd *w = wnd(m->h), *d = wnd(f->h), *at = wnd(g_focus);
    if (m->m != 0x100 || !w || !d || (w != d && w->parent != d)) return false;
    if (m->w == 27) send_msg(c, d, 0x111, D_CANCEL, 0);
    else if (m->w == 13) send_msg(c, d, 0x111, at && at->parent == d && at->menu == D_CANCEL ? D_CANCEL : D_OK, 0);
    else if (m->w == 9) {
        static const u32 order[] = {D_NAME, D_KIND, D_OK, D_CANCEL, D_LIST};
        int i = 0, step = g_keys[16] & 0x80 ? 4 : 1;
        while (i < 5 && !(at && at->parent == d && at->menu == order[i])) i++;
        Wnd *n = NULL;
        for (int k = 0; k < 5 && !n; k++) { i = i == 5 ? 0 : (i + step) % 5; n = dlg_item(f, order[i]); }
        if (n) focus_to(c, n->h);
    } else return false;
    return true;
}
static void activate(Cpu *c, Wnd *w, u64 focus) { /* moves activation, telling both windows */
    Wnd *a = wnd(g_active);
    if (a && a != w) { g_active = 0; tell(c, a, 6, 0, w ? w->h : 0); }
    if (!w || w->dead) { focus_to(c, 0); return; }
    if (g_active != w->h) { g_active = w->h; tell(c, w, 6, 1, a ? a->h : 0); }
    if (!w->dead) focus_to(c, wnd(focus) ? focus : w->h);
}
static u64 dlg_ctl(Cpu *c, FileDlg *f, const void *cls, const void *text, u32 style, int x, int y, int w, int h, u32 id) { return create(c, true, 0, (u64)cls, (u64)text, 0x50000000 | style, x, y, w, h, f->h, id, 0, 0); }
static bool dlg_open(Cpu *c, FileDlg *f, Wnd *owner, const char *name) {
    f->h = create(c, true, 1, (u64)u"#32770", f->o->caption ? f->o->caption : f->save ? (u64)u"Save As" : (u64)u"Open", 0x80C80000, owner ? owner->x + 40 : 60, owner ? owner->y + 40 : 60, 536, 429, owner ? owner->h : 0, 0, 0, 0);
    Wnd *d = wnd(f->h), *k;
    if (!d) return false;
    d->proc = ps_thunk_fn(dlg_proc);
    bool ok = dlg_ctl(c, f, u"STATIC", u"", 0, 12, 10, 496, 20, D_FOLDER) && dlg_ctl(c, f, u"LISTBOX", u"", 0x10001 | 0x00800000, 12, 34, 496, 222, D_LIST)
        && dlg_ctl(c, f, u"STATIC", u"File name:", 0, 12, 268, 76, 20, 0x442) && dlg_ctl(c, f, u"EDIT", u"", 0x10080 | 0x00800000, 92, 264, 416, 24, D_NAME)
        && dlg_ctl(c, f, u"STATIC", u"", 0, 12, 360, 300, 20, D_NOTE) && dlg_ctl(c, f, u"BUTTON", f->save ? u"Save" : u"Open", 0x10001, 324, 354, 88, 28, D_OK) && dlg_ctl(c, f, u"BUTTON", u"Cancel", 0x10000, 420, 354, 88, 28, D_CANCEL);
    if (ok && filter_at(f->o->filter, 1, true)) {
        ok = dlg_ctl(c, f, u"STATIC", u"File type:", 0, 12, 298, 76, 20, 0x443) && dlg_ctl(c, f, u"COMBOBOX", u"", 0x10003 | 0x00800000, 92, 296, 416, 50, D_KIND);
        if (ok) { k = dlg_item(f, D_KIND); const u16 *t; for (u32 i = 1; (t = filter_at(f->o->filter, i, false)); i++) send_msg(c, k, 0x143, 0, (u64)t); send_msg(c, k, 0x14E, f->index - 1, 0); }
    }
    if (!ok) return false;
    dlg_say(c, f, D_NAME, name);
    dlg_list(c, f);
    return true;
}
static bool dlg_start(Cpu *c, FileDlg *f, char **name) { /* the folder and the name to begin with */
    char *s = str_in(c, f->wide, f->o->file), *p, cwd[PATH_MAX];
    if (s && *s && !(f->o->flags & OFN_NOCHECK) && !name_ok(s)) return false;
    set_str(name, s ? s : "");
    if (**name && strpbrk(*name, "\\/:")) {
        char *full = need(strdup(full_path(c, *name)));
        if (is_folder(host_path(c, full))) { set_str(&f->dir, full); set_str(name, ""); }
        else if ((p = strrchr(full, '\\'))) { set_str(name, p + 1); p[1] = 0; if (is_folder(host_path(c, full))) set_str(&f->dir, full_path(c, full)); }
        free(full);
    }
    if (!f->dir && (s = str_in(c, true, f->o->dir)) && *s && (s = full_path(c, s)) && is_folder(host_path(c, s))) set_str(&f->dir, s);
    if (!f->dir) set_str(&f->dir, win_path(c, getcwd(cwd, sizeof cwd) ? cwd : "/"));
    for (size_t n = strlen(f->dir); n > 3 && f->dir[n - 1] == '\\';) f->dir[--n] = 0;
    f->index = filter_at(f->o->filter, f->o->index, true) && f->o->index ? f->o->index : 1;
    const u16 *m = filter_at(f->o->filter, f->index, true);
    set_str(&f->mask, m ? str_in(c, true, (u64)m) : "");
    return true;
}
static u64 dlg_result(Cpu *c, FileDlg *f) {
    OpenFile *o = f->o;
    bool W = f->wide;
    u32 step = W ? 2 : 1;
    if (f->count) {
        char *dir = strdup(f->many[0]), *slash = strrchr(dir,'\\');
        if (!slash) { free(dir); return 0; }
        if (slash == dir+2) ++slash;
        *slash = 0;
        u32 at = str_units(W,dir), n = at + 1;
        for (size_t i=0;i<f->count;i++) n += str_units(W,strrchr(f->many[i],'\\')+1);
        if (!o->file || n > o->nfile) {
            if (o->file && o->nfile*step >= 2) *(u16 *)o->file = n > 65535 ? 65535 : n;
            free(dir); t_dlg_err = 0x3003; return 0;
        }
        str_out(W,o->file,n,dir); o->name_at = at; o->ext_at = 0; o->index = f->index;
        for (size_t i=0;i<f->count;i++) at += str_out(W,o->file+step*at,n-at,strrchr(f->many[i],'\\')+1)+1;
        memset((void *)(o->file+step*at),0,step);
        if (!(o->flags & OFN_NOCHDIR)) chdir(host_path(c,dir));
        free(dir); return 1;
    }
    u32 room = str_units(W,f->pick) + !!(o->flags & OFN_MULTI);
    if (!o->file || room > o->nfile) {
        if (o->file && o->nfile*step >= 2) *(u16 *)o->file = room > 65535 ? 65535 : room;
        t_dlg_err = 0x3003; return 0;
    }
    str_out(W,o->file,room,f->pick);
    if (o->flags & OFN_MULTI) memset((void *)(o->file+step*(room-1)),0,step);
    char *name = strrchr(f->pick, '\\'), *ext = str_in(c, true, o->defext), *has;
    name = name ? name + 1 : f->pick;
    has = strrchr(name, '.');
    if (o->title && o->ntitle) str_cut(W, o->title, o->ntitle, name);
    o->name_at = str_units(W,f->pick) - str_units(W,name);
    o->ext_at = has && !has[1] ? 0 : str_units(W,f->pick) - (has ? str_units(W,has+1) : 1);
    o->index = f->index;
    o->flags &= ~(1u | OFN_OTHEREXT);
    if (ext && *ext && strcasecmp(has ? has + 1 : "", ext)) o->flags |= OFN_OTHEREXT;
    if (!(o->flags & OFN_NOCHDIR)) { char *d = tmp(c, strlen(f->pick)); memcpy(d, f->pick, (size_t)(name - f->pick)); if (chdir(host_path(c, d))) fprintf(stderr, "picosoft: the folder of the chosen file cannot become the current one: %s\n", strerror(errno)); }
    return 1;
}
static u64 file_dialog(Cpu *c, OpenFile *o, bool save, bool W, bool folders) {
    FileDlg f = {.up = t_dlg, .o = o, .save = save, .wide = W, .folders = folders};
    char *name = NULL;
    u64 r = 0;
    t_dlg_err = 0;
    if (!o) { t_dlg_err = 2; return 0; }
    if (o->size != 136 && o->size != 152) { t_dlg_err = 1; return 0; }
    if (o->flags & OFN_HOOKS) { fprintf(stderr, "picosoft: file dialogs with a hook or template of the program are not supported\n"); t_dlg_err = 0xffff; return 0; }
    Wnd *own = wnd(o->owner), *d;
    if (o->owner && !own) { t_dlg_err = 0xffff; return fail(c, 1400); }
    while (own && own->parent) own = own->parent;
    if (!dlg_start(c, &f, &name)) t_dlg_err = 0x3002;
    else if (ps_opt.gui && ps_gui_available()) {
        char *patterns = strdup(f.mask), *p = patterns, *one, **paths = NULL;
        const char *exts[64] = {0}; int n = 0;
        while (n < 63 && (one = strsep(&p,";"))) {
            if (!strcmp(one,"*.*") || !strcmp(one,"*")) { exts[0] = NULL; break; }
            if (!strncmp(one,"*.",2) && !strpbrk(one+2,"*?")) exts[n++] = one+2;
        }
        PsFileDlgReq req = {.save=save,.multi=!!(o->flags & OFN_MULTI),.pick_folders=folders,.name=name,
            .title=str_in(c,true,o->caption),.dir=host_path(c,f.dir),.defext=str_in(c,true,o->defext),.filter_exts=exts};
        size_t count = ps_gui_file_dialog(&req,&paths);
        for (size_t i=0;i<count;i++) {
            char *path = strdup(win_path(c,paths[i])); free(paths[i]); paths[i] = path;
        }
        if (count == 1) {
            f.pick = paths[0];
            char *last = strrchr(f.pick,'\\');
            if (save && last && !strchr(last,'.') && req.defext && *req.defext) {
                f.pick = need(realloc(f.pick,strlen(f.pick)+strlen(req.defext)+2)); strcat(strcat(f.pick,"."),req.defext);
            }
            free(paths);
        } else { f.many = paths; f.count = count; }
        if (count) r = dlg_result(c,&f);
        free(patterns);
    }
    else {
        u64 active = g_active, focus = g_focus;
        t_dlg = &f;
        bool ok = dlg_open(c, &f, own, name), off = false;
        d = wnd(f.h);
        if (!ok) t_dlg_err = 0xffff;
        else {
            if (own && !(own->style & 0x08000000)) { off = true; enable(c, own, false); }
            if (!ps_opt.gui) fprintf(stderr, "[%s] a file dialog is open and waits for the program to answer it\n", d->text);
            if (!d->dead) { activate(c, d, dlg_item(&f, D_NAME)->h); show(c, d, true); }
            while (!f.done && !d->dead && !(own && own->dead)) {
                Msg m;
                if (!next_msg(c, &m, NULL, 0, 0, true, true)) { Queue *q = queue(c); pthread_mutex_lock(&g_ul); q->quit = true; q->code = (i32)m.w; pthread_mutex_unlock(&g_ul); break; } /* the program's own loop has to see it too */
                if (!dlg_key(c, &f, &m)) dispatch(c, &m);
            }
            f.done = true;
            if (off && !own->dead) enable(c, own, true); /* first, or another program would come to the front */
        }
        if (d && !d->dead) {
            bool front = g_active == d->h;
            Wnd *to = own && !own->dead && visible(own) ? own : wnd(active), *k = wnd(focus);
            while (k && k->parent) k = k->parent;
            if (front) activate(c, to, k && k == to ? focus : 0);
            destroy(c, d);
        }
        t_dlg = f.up;
        if ((f.pick || f.count) && !(own && own->dead)) r = dlg_result(c, &f);
    }
    for (size_t i=0;i<f.count;i++) free(f.many[i]);
    free(f.many); free(name); free(f.dir); free(f.mask); free(f.asked); free(f.pick);
    return r;
}

static u64 file_ansi(Cpu *c, OpenFile *a, bool save) {
    if (!a || (a->size != 136 && a->size != 152)) { t_dlg_err = 1; return 0; }
    OpenFile w = *a;
    u16 *filter = NULL;
    if (a->filter) {
        const char *b = (const char *)a->filter, *end = b;
        while (*end) end += strlen(end)+1;
        size_t n = end-b+1;
        filter = need(calloc(n,2)); ps_utf8_to_16(b,n,filter,n);
    }
    w.filter = (u64)filter;
    w.caption = a->caption ? (u64)wide_dup((char *)a->caption) : 0;
    w.dir = a->dir ? (u64)wide_dup((char *)a->dir) : 0;
    w.defext = a->defext ? (u64)wide_dup((char *)a->defext) : 0;
    u64 ok = file_dialog(c,&w,save,false,false);
    free(filter); free((void *)w.caption); free((void *)w.dir); free((void *)w.defext);
    a->flags=w.flags; a->index=w.index; a->name_at=w.name_at; a->ext_at=w.ext_at;
    return ok;
}
AW(GetOpenFileName) { return W ? file_dialog(c,P(OpenFile,0),false,true,false) : file_ansi(c,P(OpenFile,0),false); }
AW(GetSaveFileName) { return W ? file_dialog(c,P(OpenFile,0),true,true,false) : file_ansi(c,P(OpenFile,0),true); }

/* Shell COM objects. The vtables contain guest-callable thunks, not host function pointers. */
typedef struct Guid { u32 a; u16 b,d; u8 e[8]; } Guid;
enum { CI_UNKNOWN, CI_FACTORY, CI_DIALOG, CI_OPEN, CI_SAVE, CI_ITEM, CI_ARRAY, CI_MODAL, CC_OPEN, CC_SAVE, CI_CUSTOM, CI_DIALOG2 };
static const Guid com_ids[] = {
    {0,0,0,{0xc0,0,0,0,0,0,0,0x46}}, {1,0,0,{0xc0,0,0,0,0,0,0,0x46}},
    {0x42f85136,0xdb7e,0x439c,{0x85,0xf1,0xe4,0x07,0x5d,0x13,0x5f,0xc8}},
    {0xd57c7288,0xd4ad,0x4768,{0xbe,2,0x9d,0x96,0x95,0x32,0xd9,0x60}},
    {0x84bccd23,0x5fde,0x4cdb,{0xae,0xa4,0xaf,0x64,0xb8,0x3d,0x78,0xab}},
    {0x43826d1e,0xe718,0x42ee,{0xbc,0x55,0xa1,0xe2,0x61,0xc3,0x7b,0xfe}},
    {0xb63ea76d,0x1f85,0x456f,{0xa1,0x9c,0x48,0x15,0x9e,0xfa,0x85,0x8b}},
    {0xb4db1657,0x70d7,0x485e,{0x8e,0x3e,0x6f,0xcb,0x5a,0x5c,0x18,2}},
    {0xdc1c5a9c,0xe88a,0x4dde,{0xa5,0xa1,0x60,0xf8,0x2a,0x20,0xae,0xf7}},
    {0xc0b4e2f3,0xba21,0x4773,{0x8d,0xba,0x33,0x5e,0xc9,0x46,0xeb,0x8b}},
    {0xe6fdd21a,0x163f,0x4975,{0x9c,0x8c,0xa6,0x9f,0x1b,0xa3,0x70,0x34}},
    {0x61744fc7,0x85b5,0x4791,{0xa9,0xb0,0x27,0x22,0x76,0x30,0x9b,0x13}}
};
static bool com_is(const Guid *g, int id) { return g && !memcmp(g,&com_ids[id],16); }
typedef struct ShellObj {
    u64 *vt; atomic_uint refs; int kind; bool save;
    u32 flags,index,count; u16 *name,*dir,*title,*ext,*filter;
    char **paths;
    struct ShellObj *parent_dlg;
    u32 ctl_ids[32], ctl_vals[32]; int ctl_n;
} ShellObj;
static ShellObj *shell_obj(int kind);
static void shell_clear(ShellObj *s) {
    for (u32 i=0;i<s->count;i++) free(s->paths[i]);
    free(s->paths); s->paths=NULL; s->count=0;
}
static u32 shell_release(ShellObj *s) {
    u32 n = atomic_fetch_sub(&s->refs,1)-1;
    if (!n) { if (s->parent_dlg) shell_release(s->parent_dlg); shell_clear(s); free(s->name); free(s->title); free(s->dir); free(s->ext); free(s->filter); if (ps_bias) ps_free32(s); else free(s); }
    return n;
}
static u64 sh_cust_vt[32];
static u64 shell_qi(ShellObj *s, Guid *iid, ShellObj **out) {
    if (!out) return 0x80004003;
    *out=NULL;
    ShellObj *base = s->parent_dlg ? s->parent_dlg : s;
    if ((base->kind==CI_OPEN || base->kind==CI_SAVE) && com_is(iid,CI_CUSTOM)) {
        ShellObj *cobj = shell_obj(CI_CUSTOM);
        cobj->parent_dlg = base;
        atomic_fetch_add(&base->refs, 1);
        *out = cobj; return 0;
    }
    if (!com_is(iid,CI_UNKNOWN) && !com_is(iid,base->kind) && !((base->kind==CI_OPEN || base->kind==CI_SAVE) && (com_is(iid,CI_DIALOG)||com_is(iid,CI_DIALOG2)||com_is(iid,CI_MODAL)))) return 0x80004002;
    atomic_fetch_add(&base->refs,1); *out=base; return 0;
}
#define SELF P(ShellObj,0)
static u64 sh_query(Cpu *c) { return shell_qi(SELF,P(Guid,1),P(ShellObj *,2)); }
static u64 sh_add(Cpu *c) { return atomic_fetch_add(&SELF->refs,1)+1; }
static u64 sh_release(Cpu *c) { return shell_release(SELF); }
static u64 sh_none(Cpu *c) { return 0x80004001; }
static u64 sh_ok(Cpu *c) { (void)c; return 0; }
static u64 sh_advise(Cpu *c) { PUT(u32, 2, 1); return 0; }
static u64 sh_create(Cpu *c) {
    if (A(1)) return 0x80040110;
    ShellObj *s=shell_obj(SELF->save ? CI_SAVE : CI_OPEN);
    s->save=SELF->save; s->flags=0x848 | (s->save ? 2 : 0x1000); s->index=1;
    u64 hr=shell_qi(s,P(Guid,2),P(ShellObj *,3)); shell_release(s); return hr;
}
static u64 sh_types(Cpu *c) {
    u16 **v=P(u16 *,2); size_t n=1;
    if (U(1)>4096 || !v) return 0x80070057;
    if (ps_bias) {
        u32 *src = P(u32, 2);
        v = (u16 **)tmp(c, U(1) * 2 * sizeof *v);
        for (u32 i = 0; i < U(1) * 2; i++) v[i] = (u16 *)ptr32(src[i]);
    }
    for (u32 i=0;i<U(1)*2;i++) {
        if (!v[i]) return 0x80070057;
        n+=len16(v[i])+1;
    }
    free(SELF->filter); u16 *at=SELF->filter=need(calloc(n,2));
    for (u32 i=0;i<U(1)*2;i++) { size_t k=len16(v[i])+1; memcpy(at,v[i],k*2); at+=k; }
    return 0;
}
static u64 sh_set_index(Cpu *c) { SELF->index=U(1); return 0; }
static u64 sh_index(Cpu *c) { PUT(u32,1,SELF->index); return 0; }
static u64 sh_flags(Cpu *c) { PUT(u32,1,SELF->flags); return 0; }
static u64 sh_set_flags(Cpu *c) { SELF->flags=U(1); return 0; }
static u64 sh_text(u16 **p,u16 *v) {
    if (!v) return 0x80070057;
    size_t n=(len16(v)+1)*2; u16 *copy=need(malloc(n)); memcpy(copy,v,n); free(*p); *p=copy; return 0;
}
static u64 sh_name(Cpu *c) { return sh_text(&SELF->name,P(u16,1)); }
static u64 sh_title(Cpu *c) { return sh_text(&SELF->title,P(u16,1)); }
static u64 sh_ext(Cpu *c) { return sh_text(&SELF->ext,P(u16,1)); }
static u64 sh_get_name(Cpu *c) { if (!A(1)) return 0x80004003; PUT(u64,1,0); return sh_text(P(u16 *,1),SELF->name); }
static u64 sh_folder(Cpu *c) {
    ShellObj *s=SELF; u16 *path=NULL; u64 item=A(1);
    if (!item) return 0x80070057;
    if (ps_bias) {
        u32 *vt = (u32 *)ptr32(*(u32 *)item), *out = need(ps_alloc32(4));
        u32 hr = (u32)PS_CALL(c, ptr32(vt[5]), item, 0x80058000, (u64)out);
        if (!hr && *out) {
            u16 *p = (u16 *)ptr32(*out);
            hr = (u32)sh_text(&s->dir, p);
            ps_free32(p);
        }
        ps_free32(out);
        return hr;
    }
    u64 hr=PS_CALL(c,(*(u64 **)item)[5],item,0x80058000,(u64)&path);
    if (!(u32)hr) { free(s->dir); s->dir=path; }
    return hr;
}
static void shell_path(ShellObj *s,const char *path) {
    s->paths=need(realloc(s->paths,(s->count+1)*sizeof(char *))); s->paths[s->count++]=strdup(path);
}
static u64 sh_show(Cpu *c) {
    ShellObj *s=SELF; shell_clear(s);
    u16 *buf=need(calloc(65536,2));
    if (s->name && len16(s->name)<65535) memcpy(buf,s->name,len16(s->name)*2);
    OpenFile o={.size=152,.owner=A(1),.filter=(u64)s->filter,.index=s->index,.file=(u64)buf,.nfile=65536,
        .dir=(u64)s->dir,.caption=(u64)s->title,.flags=(s->flags & (s->save ? 0x0b0au : 0x1b0au)) | 0x80000,.defext=(u64)s->ext};
    bool ok=file_dialog(c,&o,s->save,true,s->flags & 32);
    if (ok) {
        s->index=o.index;
        char *path=strdup(str_in(c,true,(u64)buf));
        if (o.name_at > len16(buf)) {
            for (u16 *p=buf+o.name_at; *p; p+=len16(p)+1) {
                char *base=str_in(c,true,(u64)p), *full=need(malloc(strlen(path)+strlen(base)+2));
                sprintf(full,"%s%s%s",path,path[strlen(path)-1]=='\\'?"":"\\",base);
                shell_path(s,full); free(full);
            }
        } else shell_path(s,path);
        free(path);
    }
    free(buf); return ok ? 0 : 0x800704c7;
}
static u64 shell_item(const char *name,ShellObj **out) {
    if (!out) return 0x80004003;
    *out=shell_obj(CI_ITEM); shell_path(*out,name); return 0;
}
static u64 sh_result(Cpu *c) { return SELF->count ? shell_item(SELF->paths[0],P(ShellObj *,1)) : 0x80004005; }
static u64 sh_results(Cpu *c) {
    if (!SELF->count) return 0x80004005;
    ShellObj *a=shell_obj(CI_ARRAY);
    for (u32 i=0;i<SELF->count;i++) shell_path(a,SELF->paths[i]);
    PUT(u64,1,a); return 0;
}
static u64 sh_count(Cpu *c) { PUT(u32,1,SELF->count); return 0; }
static u64 sh_at(Cpu *c) { return U(1)<SELF->count ? shell_item(SELF->paths[U(1)],P(ShellObj *,2)) : 0x80070057; }
static u64 sh_display(Cpu *c) {
    const char *s=SELF->paths[0], *last=strrchr(s,'\\');
    PUT(u64,2,wide_dup(!U(1) && last ? last+1 : s)); return 0;
}
static u64 sh_get_folder(Cpu *c) { return SELF->dir ? shell_item(str_in(c,true,(u64)SELF->dir),P(ShellObj *,1)) : 0x80004005; }
#undef SELF
static u64 shell_vt[7][32];
static u64 sh_cust_set_chk(Cpu *c) {
    ShellObj *s = P(ShellObj, 0); if (s->parent_dlg) s = s->parent_dlg;
    u32 id = U(1), val = U(2);
    for (int i = 0; i < s->ctl_n; i++) if (s->ctl_ids[i] == id) { s->ctl_vals[i] = val; return 0; }
    if (s->ctl_n < 32) { s->ctl_ids[s->ctl_n] = id; s->ctl_vals[s->ctl_n] = val; s->ctl_n++; }
    return 0;
}
static u64 sh_cust_get_chk(Cpu *c) {
    ShellObj *s = P(ShellObj, 0); if (s->parent_dlg) s = s->parent_dlg;
    u32 id = U(1), val = 0;
    for (int i = 0; i < s->ctl_n; i++) if (s->ctl_ids[i] == id) { val = s->ctl_vals[i]; break; }
    PUT(u32, 2, val); return 0;
}
static u64 sh_cust_add_chk(Cpu *c) {
    ShellObj *s = P(ShellObj, 0); if (s->parent_dlg) s = s->parent_dlg;
    u32 id = U(1), val = U(3);
    for (int i = 0; i < s->ctl_n; i++) if (s->ctl_ids[i] == id) { s->ctl_vals[i] = val; return 0; }
    if (s->ctl_n < 32) { s->ctl_ids[s->ctl_n] = id; s->ctl_vals[s->ctl_n] = val; s->ctl_n++; }
    return 0;
}
/* Internal shell vtables are arrays of guest DWORDs on i686. Methods use
 * stdcall, including the implicit interface argument. Each slot has its
 * own wrapper because even two unimplemented methods can pop different
 * argument counts. Keep the existing 64-bit implementation behind it. */
static u32 *shell_vt32[CI_CUSTOM + 1];
static ApiFn shell_methods32[CI_CUSTOM + 1][32];
static const char *shell_args32(int kind, int slot) {
    static const char *const dialog[] = {
        "h", "ip", "i", "p", "pp", "i", "i", "p", "p", "p", "P", "P", "p", "W",
        "p", "p", "p", "P", "pi", "p", "i", "p", "", "p", "P", "P", "pi", "P", "pphp"
    };
    static const char *const custom[] = {
        "i", "ip", "ip", "i", "i", "ipi", "ip", "i", "ip", "ip", "ip", "ii", "ip", "ip",
        "ip", "ii", "iip", "ii", "i", "iip", "iii", "ip", "ii", "ip", "", "i", "iip"
    };
    if (!slot) return "pP";
    if (slot < 3) return "";
    if (kind == CI_CUSTOM) return slot < 30 ? custom[slot - 3] : "";
    if (kind == CI_FACTORY) return slot == 3 ? "ppP" : "i";
    if (kind == CI_ITEM) {
        static const char *const item[] = {"pppp", "P", "iW", "ip", "pip"};
        return slot < 8 ? item[slot - 3] : "";
    }
    if (kind == CI_ARRAY) {
        static const char *const array[] = {"pppp", "ipp", "ppp", "iip", "p", "iP", "P"};
        return slot < 10 ? array[slot - 3] : "";
    }
    return dialog[slot - 3];
}
static __attribute__((noinline)) u64 shell_dispatch32(Cpu *c, unsigned slot) {
    const u32 *stack = (const u32 *)ptr32((u32)c->r[RSP] + 4);
    ShellObj *self = (ShellObj *)ptr32(stack[0]);
    if (!self || (unsigned)self->kind > CI_CUSTOM || !shell_methods32[self->kind][slot])
        return 0x80004003;
    const char *sig = shell_args32(self->kind, slot);
    u64 *saved = c->args32, args[5] = {(u64)self}, result = 0;
    u32 *out = NULL, count = 1;
    bool text = false;
    for (; *sig; sig++, count++) {
        u32 v = stack[count];
        if (*sig == 'P' || *sig == 'W') {
            out = (u32 *)ptr32(v);
            if (!out) { c->pop32 = 4 * (count + strlen(sig)); return 0x80004003; }
            args[count] = (u64)&result;
            text = *sig == 'W';
        } else args[count] = *sig == 'p' ? ptr32(v) : v;
    }
    c->args32 = args;
    u64 hr = shell_methods32[self->kind][slot](c);
    c->args32 = saved;
    if (out) {
        *out = text ? dup32((void *)result, true) : (u32)result;
        if (text) free((void *)result);
    }
    c->pop32 = 4 * count;
    return hr;
}
#define SHELL_SLOTS(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) \
                       X(16) X(17) X(18) X(19) X(20) X(21) X(22) X(23) X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31)
#define SLOT(i) static u64 shell_slot_##i(Cpu *c) { return shell_dispatch32(c, i); }
SHELL_SLOTS(SLOT)
#undef SLOT
#define SLOT(i) shell_slot_##i,
static const ApiFn shell_slots[] = { SHELL_SLOTS(SLOT) };
#undef SLOT
#undef SHELL_SLOTS
static void shell_vtables(void) {
    static const ApiFn dialog[]={sh_show,sh_types,sh_set_index,sh_index,sh_advise,sh_ok,sh_set_flags,sh_flags,sh_folder,sh_folder,sh_get_folder,sh_result,sh_name,sh_get_name,sh_title,sh_ok,sh_ok,sh_result,sh_none,sh_ext,sh_none,sh_ok,sh_ok,sh_none};
    for (int k=CI_FACTORY; k<=CI_CUSTOM; k++) {
        if (k > CI_ARRAY && k != CI_CUSTOM) continue;
        ApiFn methods[32] = {sh_query,sh_add,sh_release};
        for (int i=3;i<32;i++) methods[i]=sh_none;
        if (k==CI_CUSTOM) {
            for (int i=3;i<30;i++) methods[i]=sh_ok;
            methods[8]=sh_cust_add_chk;
            methods[17]=methods[24]=sh_cust_get_chk;
            methods[18]=methods[25]=sh_cust_set_chk;
        } else if (k==CI_FACTORY) { methods[3]=sh_create; methods[4]=sh_ok; }
        else if (k==CI_ITEM) methods[5]=sh_display;
        else if (k==CI_ARRAY) { methods[7]=sh_count; methods[8]=sh_at; }
        else {
            memcpy(methods+3, dialog, sizeof dialog);
            if (k==CI_OPEN) methods[27]=methods[28]=sh_results;
        }
        if (ps_bias) {
            memcpy(shell_methods32[k], methods, sizeof methods);
            shell_vt32[k] = need(ps_alloc32(32 * 4));
            for (int i=0;i<32;i++) shell_vt32[k][i]=(u32)ps_thunk_fn(shell_slots[i]);
        } else {
            u64 *v=k==CI_CUSTOM ? sh_cust_vt : shell_vt[k];
            for (int i=0;i<32;i++) v[i]=ps_thunk_fn(methods[i]);
        }
    }
}
static ShellObj *shell_obj(int kind) {
    static pthread_once_t once=PTHREAD_ONCE_INIT;
    pthread_once(&once,shell_vtables);
    ShellObj *s=need(ps_bias ? ps_alloc32(sizeof *s) : calloc(1,sizeof *s));
    s->vt=ps_bias ? (u64 *)shell_vt32[kind] : kind==CI_CUSTOM ? sh_cust_vt : shell_vt[kind];
    s->kind=kind; s->refs=1; return s;
}
API(SHCreateItemFromParsingName) {
    if (!A(0)) return 0x80070057;
    ShellObj *s; shell_item(full_path(c,str_in(c,true,A(0))),&s);
    u64 hr=shell_qi(s,P(Guid,2),P(ShellObj *,3)); shell_release(s); return hr;
}
static u64 com_class(Cpu *c,Guid *cls,u32 ctx,const Guid *iid,u64 *out) {
    if (!cls || !iid || !out) return 0x80004003;
    *out=0;
    if (!(ctx & 1)) return 0x80040154;
    if (com_is(cls,CC_OPEN) || com_is(cls,CC_SAVE)) {
        ShellObj *f=shell_obj(CI_FACTORY); f->save=com_is(cls,CC_SAVE);
        u64 hr=shell_qi(f,(Guid *)iid,(ShellObj **)out); shell_release(f); return hr;
    }
    if (ps_bias) return 0x80040154; /* no PE32 in-process class bridge */
    char key[128], dll[PATH_MAX]={0}; u8 *e=cls->e;
    snprintf(key,sizeof key,"HKCR\\CLSID\\{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}\\InprocServer32",cls->a,cls->b,cls->d,e[0],e[1],e[2],e[3],e[4],e[5],e[6],e[7]);
    reg_begin(false); RVal *v=reg_val_view(key,""); u32 n=sizeof dll-1;
    if (v && (v->type==1 || v->type==2)) val_out(v,false,NULL,dll,&n);
    reg_end(0,false);
    if (!*dll) return 0x80040154;
    char *path=dll;
    if (*path=='"') { path++; path[strcspn(path,"\"")]=0; }
    u64 base=load_dll(c,path);
    if (!base) return 0x8007007e;
    u64 fn=ps_proc(mod_of(base),"DllGetClassObject",0);
    return fn ? PS_CALL(c,fn,(u64)cls,(u64)iid,(u64)out) : 0x80040111;
}
API(CoGetClassObject) { return com_class(c,P(Guid,0),U(1),P(Guid,3),P(u64,4)); }
API(CoCreateInstance) {
    u64 outer=A(1), iid=A(3), out=A(4), factory=0;
    if (!out) return 0x80004003;
    *(u64 *)out=0;
    u64 hr=com_class(c,P(Guid,0),U(2),&com_ids[CI_FACTORY],&factory);
    if ((u32)hr || !factory) return hr ? hr : 0x80040111;
    if (ps_bias) {
        u64 *saved = c->args32, args[] = {factory, outer, iid, out};
        c->args32 = args;
        hr = sh_create(c);
        c->args32 = saved;
        shell_release((ShellObj *)factory);
        return hr;
    }
    u64 *vt=*(u64 **)factory;
    hr=PS_CALL(c,vt[3],factory,outer,iid,out);
    PS_CALL(c,vt[2],factory); return hr;
}

#include "picosoft_gui_ext.inc"
#include "picosoft_win32_ext.inc"

#ifdef __clang__
#pragma clang attribute pop
#endif
/* ==== HTTP through the host's libcurl, loaded when first used ====
 * A request is driven by whoever waits for it: the calling thread, or for an asynchronous session a thread of the request, which
 * then calls the program's callback. Nothing is read ahead of what was asked for, so a response arrives as the server sends it. */
enum { H_RECEIVE = 1, H_AVAILABLE, H_READ, H_WRITE, H_SEND };                      /* the API_ numbers of WINHTTP_ASYNC_RESULT */
enum { W_RESOLVE, W_CONNECT, W_SEND, W_RECEIVE, W_RESPONSE };
typedef struct Http {
    int kind, refs;                                         /* 1 session, 2 connection, 3 request; refs under g_lock */
    struct Http *up;
    u64 h, cb, ctx;
    u32 mask;
    bool async, worker, busy;                               /* worker, busy, the next operation and what a send uses under mu */
    atomic_bool closed;                                     /* set under mu: nothing begins after it */
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int op; u64 op_buf; u32 op_n;
    u32 wait[5], access, port, hops, tls_kinds;
    bool noredir, tls;
    char *agent, *via, *direct, *cred[4], *host, *place, *method, *path, *hdr;
    void *k, *list, *to;
    _Atomic(void *) m;
    Out opt, in, head;                                      /* what goes with the headers; what came and was not read; the response's headers */
    const u8 *wp; u32 wn;                                   /* what WinHttpWriteData still has to send */
    u64 total, pos;
    size_t at, moved;
    u32 status, early, outs, told, out_n;
    bool sent, got, final, ended;
    int err;
} Http;
static struct {
    int (*global)(long); void *(*init)(void); int (*set)(void *, int, ...); int (*info)(void *, int, ...); int (*pause)(void *, int); void (*end)(void *); void *(*add)(void *, const char *); void (*drop)(void *);
    void *(*minit)(void); int (*madd)(void *, void *); int (*mremove)(void *, void *); int (*mperform)(void *, int *); int (*mpoll)(void *, void *, unsigned, int, int *); int (*mwake)(void *); void *(*minfo)(void *, int *); int (*mend)(void *);
} g_curl;
static bool curl_load(void) {
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static int st_;
    pthread_mutex_lock(&m);
    if (!st_) {
        void *l = NULL;
        static const char *const n[] = {"/usr/lib/libcurl.4.dylib", "libcurl.so.4", "libcurl-gnutls.so.4"};
        for (int i = 0; i < 3 && !l; i++) l = dlopen(n[i], RTLD_NOW | RTLD_LOCAL);
        struct { void *to; const char *name; } f[] = {{&g_curl.global, "curl_global_init"}, {&g_curl.init, "curl_easy_init"}, {&g_curl.set, "curl_easy_setopt"}, {&g_curl.info, "curl_easy_getinfo"}, {&g_curl.pause, "curl_easy_pause"},
            {&g_curl.end, "curl_easy_cleanup"}, {&g_curl.add, "curl_slist_append"}, {&g_curl.drop, "curl_slist_free_all"}, {&g_curl.minit, "curl_multi_init"}, {&g_curl.madd, "curl_multi_add_handle"}, {&g_curl.mremove, "curl_multi_remove_handle"},
            {&g_curl.mperform, "curl_multi_perform"}, {&g_curl.mpoll, "curl_multi_poll"}, {&g_curl.mwake, "curl_multi_wakeup"}, {&g_curl.minfo, "curl_multi_info_read"}, {&g_curl.mend, "curl_multi_cleanup"}};
        st_ = l ? 1 : -1;
        for (size_t i = 0; l && i < sizeof f / sizeof *f; i++) { void *p = dlsym(l, f[i].name); if (!p) st_ = -1; memcpy(f[i].to, &p, sizeof p); }
        if (st_ > 0 && g_curl.global(3)) st_ = -1;
        if (st_ < 0) fprintf(stderr, "picosoft: libcurl 7.68 or newer was not found, so the program cannot use HTTP\n");
    }
    pthread_mutex_unlock(&m);
    return st_ > 0;
}

/* ---- handles ---- */
static Http *http(Cpu *c, u64 h, int kind) { /* held until http_drop */
    pthread_mutex_lock(&g_lock);
    Obj *o = h_raw(h);
    Http *t = o && o->type == T_HTTP ? o->data : NULL;
    if (t && atomic_load(&t->closed)) t = NULL;
    bool other = t && kind && t->kind != kind;
    if (t && !other) t->refs++;
    pthread_mutex_unlock(&g_lock);
    if (!t || other) { set_err(c, other ? 12018 : E_HANDLE); return NULL; }
    return t;
}
static void http_end(Http *t) { /* the transfer, but not what others may still wake */
    if (t->k) { g_curl.mremove(t->m, t->k); g_curl.end(t->k); g_curl.drop(t->list); g_curl.drop(t->to); }
    t->k = t->list = t->to = NULL;
}
static void http_drop(Http *t) {
    while (t) {
        pthread_mutex_lock(&g_lock);
        bool last = --t->refs == 0;
        pthread_mutex_unlock(&g_lock);
        if (!last) return;
        Http *up_ = t->up;
        http_end(t);
        if (t->m) g_curl.mend(t->m);
        char *s[] = {t->agent, t->via, t->direct, t->cred[0], t->cred[1], t->cred[2], t->cred[3], t->host, t->place, t->method, t->path, t->hdr, (char *)t->opt.p, (char *)t->in.p, (char *)t->head.p};
        for (size_t i = 0; i < sizeof s / sizeof *s; i++) free(s[i]);
        pthread_mutex_destroy(&t->mu);
        pthread_cond_destroy(&t->cv);
        free(t);
        t = up_;
    }
}
static void http_tell(Cpu *c, Http *t, u32 what, const void *info, u32 n) { if (t->cb && t->mask & what) PS_CALL(c, t->cb, t->h, t->ctx, what, (u64)info, n); }
static void http_tell_text(Cpu *c, Http *t, u32 what, const char *s) { if (!t->cb || !(t->mask & what)) return; u16 *w = wide_dup(s); http_tell(c, t, what, w, (u32)len16(w) + 1); free(w); }
static char *dup_or_null(const char *s) { return s ? need(strdup(s)) : NULL; }
static void http_put(char **to, const char *s) { free(*to); *to = dup_or_null(s); }
static Http *http_new(int kind, Http *up_) { /* takes over the caller's hold on `up_`; a handle starts with the settings of the one it is made from */
    Http *t = need(calloc(1, sizeof *t));
    t->kind = kind;
    t->refs = 1;
    t->up = up_;
    pthread_mutex_init(&t->mu, NULL);
    pthread_cond_init(&t->cv, NULL);
    if (up_) {
        t->cb = up_->cb; t->ctx = up_->ctx; t->mask = up_->mask; t->async = up_->async;
        memcpy(t->wait, up_->wait, sizeof t->wait);
        t->access = up_->access; t->port = up_->port; t->hops = up_->hops; t->tls_kinds = up_->tls_kinds; t->noredir = up_->noredir;
        t->agent = dup_or_null(up_->agent); t->via = dup_or_null(up_->via); t->direct = dup_or_null(up_->direct); t->host = dup_or_null(up_->host);
        for (int i = 0; i < 4; i++) t->cred[i] = dup_or_null(up_->cred[i]);
    }
    return t;
}
static u64 http_open(Cpu *c, Http *t) {
    Obj *o = obj_new(T_HTTP);
    o->data = t;
    Http *p = t->up;
    if (p) { pthread_mutex_lock(&g_lock); p->refs++; pthread_mutex_unlock(&g_lock); }
    u64 h = t->h = h_add(o);
    if (p) { http_tell(c, p, 0x400, &h, 8); http_drop(p); }
    return h;
}
static void http_bye(Cpu *c, Http *t) { u64 h = t->h; http_tell(c, t, 0x800, &h, 8); h_close(h); http_drop(t); }
static bool http_proxy(Http *t, u32 access, const char *via, const char *direct) {
    if (access != 0 && access != 1 && access != 3 && access != 4) return false;
    if (access == 3 && (!via || !*via)) return false;
    t->access = access;
    http_put(&t->via, access == 3 ? via : NULL);
    http_put(&t->direct, access == 3 ? direct : NULL);
    return true;
}
API(WinHttpOpen) {
    char *agent = str_in(c, true, A(0)), *via = str_in(c, true, A(2)), *direct = str_in(c, true, A(3));
    Http *t = http_new(1, NULL);
    t->agent = dup_or_null(agent);
    t->async = U(4) & 0x10000000;
    t->wait[W_CONNECT] = 60000; t->wait[W_SEND] = t->wait[W_RECEIVE] = 30000; t->wait[W_RESPONSE] = 90000;
    t->hops = 10;
    t->tls_kinds = 0x2800;
    if (!http_proxy(t, U(1), via, direct)) { http_drop(t); return fail(c, E_PARAM); }
    return http_open(c, t);
}
API(WinHttpConnect) {
    char *host = str_in(c, true, A(1));
    if (!host) return fail(c, E_PARAM);
    if (!*host || strpbrk(host, "/@?#\\ \t\r\n")) return fail(c, 12005);
    u16 port = (u16)A(2);
    Http *s = http(c, A(0), 1);
    if (!s) return 0;
    Http *t = http_new(2, s);
    t->host = need(strdup(host));
    t->port = port;
    return http_open(c, t);
}

/* ---- headers: lines that end in CR LF ---- */
static char *hdr_find(char *h, const char *name, size_t n) { for (char *p = h; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL) if (!strncasecmp(p, name, n) && p[n] == ':') return p; return NULL; }
static char *hdr_value(char *line, size_t *n) { char *v = strchr(line, ':') + 1; while (*v == ' ' || *v == '\t') v++; *n = strcspn(v, "\r\n"); while (*n && (v[*n - 1] == ' ' || v[*n - 1] == '\t')) --*n; return v; }
static u32 http_hdr(Http *t, const char *s, u32 how) {
    while (*(s += strspn(s, "\r\n"))) {
        size_t n = strcspn(s, "\r\n"), name = strcspn(s, ":");
        if (name >= n || !name) return 12153;
        const char *v = s + name + 1;
        size_t vn = n - name - 1;
        while (vn && (*v == ' ' || *v == '\t')) { v++; vn--; }
        char *old = hdr_find(t->hdr, s, name);
        if (old && how & 0x10000000) return 12155;
        if (!old && how & 0x80000000 && !(how & 0x20000000)) return 12150;
        size_t size = strlen(t->hdr);
        t->hdr = need(realloc(t->hdr, size + n + 5));
        old = hdr_find(t->hdr, s, name);
        if (old && how & 0x41000000 && !(how & 0x80000000)) {
            char *e = old + strcspn(old, "\r\n");
            memmove(e + 2 + vn, e, strlen(e) + 1);
            memcpy(e, how & 0x40000000 ? ", " : "; ", 2);
            memcpy(e + 2, v, vn);
        } else {
            for (; how & 0x80000000 && old; old = hdr_find(t->hdr, s, name)) { char *e = strchr(old, '\n') + 1; memmove(old, e, strlen(e) + 1); }
            if (vn || !(how & 0x80000000)) { size = strlen(t->hdr); memcpy(t->hdr + size, s, n); memcpy(t->hdr + size + n, "\r\n", 3); }
        }
        s += n;
    }
    return 0;
}
API(WinHttpOpenRequest) {
    char *m = str_in(c, true, A(1)), *p = str_in(c, true, A(2)), *version = str_in(c, true, A(3)), *from = str_in(c, true, A(4));
    u64 *kinds = P(u64, 5);
    u32 flags = U(6);
    if (version && *version && strcasecmp(version, "HTTP/1.1")) return fail(c, E_UNSUP);
    Http *s = http(c, A(0), 2);
    if (!s) return 0;
    Http *t = http_new(3, s);
    t->method = need(strdup(m && *m ? m : "GET"));
    Out o = {0};
    if (!p || *p != '/') out_ch(&o, '/');
    for (; p && *p; p++) { u8 b = (u8)*p; if (b > 32 && b < 127) out_ch(&o, b); else { char x[4]; snprintf(x, sizeof x, "%%%02X", b); out_text(&o, x, 3); } }
    out_ch(&o, 0);
    t->path = (char *)o.p;
    t->tls = flags & 0x800000;
    t->hdr = need(strdup(""));
    if (from && *from) { char *l = tmp(c, strlen(from) + 10); sprintf(l, "Referer: %s", from); http_hdr(t, l, 0x20000000); }
    for (; kinds && *kinds; kinds++) { char *k = str_in(c, true, *kinds), *l = tmp(c, strlen(k) + 9); sprintf(l, "Accept: %s", k); http_hdr(t, l, 0x60000000); }
    return http_open(c, t);
}
API(WinHttpAddRequestHeaders) {
    char *s = A(1) ? str_n(c, true, A(1), I(2) == -1 ? -1 : (i64)U(2)) : NULL;
    if (!s) return fail(c, E_PARAM);
    Http *t = http(c, A(0), 3);
    if (!t) return 0;
    pthread_mutex_lock(&t->mu);
    u32 e = atomic_load(&t->closed) ? E_HANDLE : t->busy ? 12019 : http_hdr(t, s, U(3)); /* a send reads them */
    pthread_mutex_unlock(&t->mu);
    http_drop(t);
    return e ? fail(c, e) : 1;
}

/* ---- the transfer ---- */
static size_t http_take(char *p, size_t s, size_t n, void *u) { Http *t = u; if (t->final) out_text(&t->in, p, s * n); t->moved++; return s * n; }
static size_t http_head(char *p, size_t s, size_t n, void *u) {
    Http *t = u;
    n *= s;
    t->moved++;
    if (t->final) return n;                                 /* trailers */
    if (n > 5 && !strncmp(p, "HTTP/", 5)) t->head.n = 0;
    out_text(&t->head, p, n);
    if (*p != '\r' && *p != '\n') return n;
    out_ch(&t->head, 0);
    t->head.n--;
    char *h = (char *)t->head.p, *v = strchr(h, ' '), *l = hdr_find(h, "Location", 8);
    size_t vn = 0;
    if (l) hdr_value(l, &vn);
    t->status = v ? (u32)strtoul(v, NULL, 10) : 0;
    if (t->status >= 100 && t->status < 200 && t->status != 101) t->early = t->status;
    else if (!t->noredir && t->status >= 300 && t->status < 400 && vn) { if (t->status == 303) g_curl.set(t->k, 10036, NULL); } /* followed, with GET after 303 */
    else t->final = true;
    return n;
}
static size_t http_give(char *p, size_t s, size_t n, void *u) {
    Http *t = u;
    n *= s;
    if (t->pos < t->opt.n) { if (n > t->opt.n - t->pos) n = t->opt.n - t->pos; memcpy(p, t->opt.p + t->pos, n); }
    else if (t->wn) { if (n > t->wn) n = t->wn; memcpy(p, t->wp, n); t->wp += n; t->wn -= (u32)n; }
    else return t->pos >= t->total ? 0 : 0x10000001;        /* wait for WinHttpWriteData */
    t->pos += n;
    t->moved++;
    return n;
}
static int http_seek(void *u, i64 to, int from) { Http *t = u; if (from || to < 0 || t->pos > t->opt.n || (u64)to > t->opt.n) return 1; t->pos = (u64)to; return 0; } /* what WinHttpWriteData sent is gone */
static int http_debug(__attribute__((unused)) void *k, int what, __attribute__((unused)) char *p, size_t n, void *u) { Http *t = u; if (what == 2) { t->outs++; t->out_n = (u32)n; t->moved++; } return 0; }
static u32 http_error(int r) {
    switch (r) {
    case 3: return 12005;
    case 5: case 6: return 12007;
    case 7: return 12029;
    case 27: return E_MEM;
    case 28: return 12002;
    case 4: case 35: return 12157;
    case 51: case 60: return 12175;
    case 1: case 47: return 12156;
    case 18: case 52: case 55: case 56: return 12030;
    case 65: return 12032;
    default: return 12152;
    }
}
static bool like(const char *m, const char *s) { for (; *m; m++, s++) { if (*m == '*') { while (*m == '*') m++; do if (like(m, s)) return true; while (*s++); return false; } if (tolower((u8)*m) != tolower((u8)*s)) return false; } return !*s; }
static char *http_via(Cpu *c, Http *t) { /* the named proxy for this request, or "" */
    const char *sep = "; \t\r\n";
    for (char *p = t->direct; p && *(p += strspn(p, sep)); p += strcspn(p, sep)) {
        size_t n = strcspn(p, sep);
        char *one = tmp(c, n);
        memcpy(one, p, n);
        if (!strcasecmp(one, "<local>") ? !strpbrk(t->host, ".:") : like(one, t->host)) return tmp(c, 0);
    }
    for (char *p = t->via; p && *(p += strspn(p, sep)); p += strcspn(p, sep)) {
        size_t n = strcspn(p, sep);
        char *one = tmp(c, n), *eq;
        memcpy(one, p, n);
        if (!(eq = strchr(one, '='))) return one;
        *eq = 0;
        if (!strcasecmp(one, t->tls ? "https" : "http")) return eq + 1;
    }
    return tmp(c, 0);
}
static u32 http_start(Cpu *c, Http *t) {
    if (!curl_load()) return 12157;
    if (!t->m) t->m = g_curl.minit();
    http_end(t);
    void *k = g_curl.init();
    if (!t->m || !k) { if (k) g_curl.end(k); return E_MEM; }
    t->k = k;
    t->pos = t->at = t->in.n = t->head.n = 0;
    t->status = t->early = t->outs = t->told = 0;
    t->wn = 0;
    t->err = 0;
    t->got = t->final = t->ended = false;
    bool v6 = strchr(t->host, ':') && t->host[0] != '[', head = !strcmp(t->method, "HEAD"), get = !strcmp(t->method, "GET"), type = false, accept = false, expect = false;
    u32 port = t->port ? t->port : t->tls ? 443 : 80;
    char *url = tmp(c, strlen(t->host) + strlen(t->path) + 40);
    sprintf(url, "%s://%s%s%s:%u%s", t->tls ? "https" : "http", v6 ? "[" : "", t->host, v6 ? "]" : "", port, t->path);
    for (char *p = t->hdr; *p;) {
        size_t n = strcspn(p, "\r\n"), vn;
        char *l = tmp(c, n);
        memcpy(l, p, n);
        hdr_value(l, &vn);
        type |= hdr_find(l, "Content-Type", 12) != NULL; accept |= hdr_find(l, "Accept", 6) != NULL; expect |= hdr_find(l, "Expect", 6) != NULL;
        if (hdr_find(l, "Content-Length", 14)) { if (!t->total) t->total = strtoull(hdr_value(l, &vn), NULL, 10); }
        else { if (!vn) strcpy(strchr(l, ':'), ";"); t->list = g_curl.add(t->list, l); }
        p += n;
        p += strspn(p, "\r\n");
    }
    if (t->total && head) return E_UNSUP;
    /* What libcurl would add by itself and WinHTTP does not. */
    if (!accept) t->list = g_curl.add(t->list, "Accept:");
    if (!type) t->list = g_curl.add(t->list, "Content-Type:");
    if (!expect) t->list = g_curl.add(t->list, "Expect:");
    g_curl.set(k, 10002, url);
    g_curl.set(k, 234, 1L);                                 /* PATH_AS_IS */
    g_curl.set(k, 99, 1L);                                  /* NOSIGNAL */
    g_curl.set(k, 84, 2L);                                  /* HTTP/1.1 */
    g_curl.set(k, 32, t->tls_kinds & 0x2000 ? t->tls_kinds & 0x800 ? 6L : 7L : 6L | 6L << 16); /* SSLVERSION: TLS 1.2 or newer; certificates are always checked */
    g_curl.set(k, 10318, "http,https");
    g_curl.set(k, 10319, t->tls ? "https" : "http,https"); /* a redirect never leaves TLS */
    g_curl.set(k, 52, t->noredir ? 0L : 1L);
    g_curl.set(k, 68, (long)t->hops);
    g_curl.set(k, 156, t->wait[W_CONNECT] ? (long)t->wait[W_CONNECT] + (long)t->wait[W_RESOLVE] > 0x7fffffffL ? 0x7fffffffL : (long)t->wait[W_CONNECT] + (long)t->wait[W_RESOLVE] : 0x7fffffffL);
    if (t->agent) g_curl.set(k, 10018, t->agent);
    if (t->access == 1) g_curl.set(k, 10004, "");
    if (t->access == 3) g_curl.set(k, 10004, http_via(c, t));
    g_curl.set(k, 265, 1L);                                 /* no headers of a proxy's CONNECT */
    if (t->cred[0]) { g_curl.set(k, 107, 1L); g_curl.set(k, 10173, t->cred[0]); g_curl.set(k, 10174, t->cred[1] ? t->cred[1] : ""); }
    if (t->cred[2]) { g_curl.set(k, 111, 1L); g_curl.set(k, 10175, t->cred[2]); g_curl.set(k, 10176, t->cred[3] ? t->cred[3] : ""); }
    if (t->place) {
        char *to = tmp(c, strlen(t->host) + strlen(t->place) + 40);
        bool six = strchr(t->place, ':') && t->place[0] != '[';
        sprintf(to, "%s%s%s:%u:%s%s%s:%u", v6 ? "[" : "", t->host, v6 ? "]" : "", port, six ? "[" : "", t->place, six ? "]" : "", port);
        t->to = g_curl.add(NULL, to);
        g_curl.set(k, 10243, t->to);
    }
    g_curl.set(k, 10023, t->list);
    if (head) g_curl.set(k, 44, 1L);
    else if (t->total || !get) { g_curl.set(k, 47, 1L); g_curl.set(k, 30120, (i64)t->total); g_curl.set(k, 20012, http_give); g_curl.set(k, 10009, t); g_curl.set(k, 20167, http_seek); g_curl.set(k, 10168, t); }
    if (!head && strcmp(t->method, "POST") && (t->total || !get)) g_curl.set(k, 10036, t->method);
    g_curl.set(k, 20011, http_take); g_curl.set(k, 10001, t);
    g_curl.set(k, 20079, http_head); g_curl.set(k, 10029, t);
    g_curl.set(k, 20094, http_debug); g_curl.set(k, 10095, t); g_curl.set(k, 41, 1L); /* only to know when a request went out */
    if (g_curl.madd(t->m, k)) { g_curl.end(k); g_curl.drop(t->list); g_curl.drop(t->to); t->k = t->list = t->to = NULL; return 12152; }
    http_tell_text(c, t, 1, t->host);
    return 0;
}
static void http_news(Cpu *c, Http *t) {
    if (t->early) { u32 v = t->early; t->early = 0; http_tell(c, t, 0x8000, &v, 4); }
    if (t->outs == t->told) return;
    bool again = t->told;
    t->told = t->outs;
    char *url = NULL, *ip = NULL;
    if (again && !g_curl.info(t->k, 0x100001, &url) && url) http_tell_text(c, t, 0x4000, url);
    if (!g_curl.info(t->k, 0x100020, &ip) && ip) { http_tell_text(c, t, 2, ip); http_tell_text(c, t, 4, ip); http_tell_text(c, t, 8, ip); }
    http_tell(c, t, 0x10, NULL, 0);
    http_tell(c, t, 0x20, &t->out_n, 4);
}
static bool http_reached(const Http *t, int op) {
    if (t->ended) return true;
    switch (op) {
    case H_SEND: return t->final || (t->outs && t->pos >= t->opt.n);
    case H_WRITE: return !t->wn;
    case H_RECEIVE: return t->final;
    default: return t->in.n > t->at;
    }
}
static u32 http_pump(Cpu *c, Http *t, int op) { /* until what `op` waits for is there */
    u64 start = now_ns() / 1000000, last = start;
    size_t moved = t->moved;
    for (;;) {
        if (atomic_load(&t->closed)) return 12017;
        int left = 0;
        if (g_curl.mperform(t->m, &left)) return 12152;
        for (struct { int msg; void *k; union { void *p; int r; } u; } *i; (i = g_curl.minfo(t->m, &left));) if (i->msg == 1) { t->ended = true; t->err = i->u.r; }
        http_news(c, t);
        if (http_reached(t, op)) return 0;
        u64 now = now_ns() / 1000000, end = ~0ull;
        if (t->moved != moved) { moved = t->moved; last = now; }
        u32 idle = t->wait[op == H_SEND || op == H_WRITE ? W_SEND : W_RECEIVE], whole = t->wait[W_RESPONSE];
        if (idle && t->outs) end = last + idle;             /* before that, libcurl has the time to connect */
        if (whole && op == H_RECEIVE && start + whole < end) end = start + whole;
        if (now >= end) return 12002;
        g_curl.mpoll(t->m, NULL, 0, end - now < 1000 ? (int)(end - now) : 1000, NULL);
    }
}
static u32 http_do(Cpu *c, Http *t, int op, u64 buf, u32 n, u32 *did) {
    u32 e = 0;
    if (atomic_load(&t->closed)) return 12017;
    if (op == H_SEND) {
        t->sent = false;
        if (!(e = http_start(c, t)) && !(e = http_pump(c, t, op)) && t->err && !t->final) {
            e = http_error(t->err);
            u32 why = 2;                                    /* the certificate is not valid */
            if (e == 12175) http_tell(c, t, 0x10000, &why, 4);
        }
        t->sent = !e;
    } else if (op == H_WRITE) {
        t->wp = (const u8 *)buf;
        t->wn = n;
        *did = n;
        if (n && !t->ended) { g_curl.pause(t->k, 0); e = http_pump(c, t, op); }
        t->wn = 0;
        if (!e && t->err && !t->final) e = http_error(t->err);
    } else if (op == H_RECEIVE) {
        http_tell(c, t, 0x40, NULL, 0);
        e = http_pump(c, t, op);
        if (!e && !t->final) e = t->err ? http_error(t->err) : 12152;
        t->got = !e;
        u32 size = (u32)t->head.n;
        if (!e) http_tell(c, t, 0x80, &size, 4);
    } else {
        if (t->at == t->in.n) {
            t->at = t->in.n = 0;
            if ((e = http_pump(c, t, op))) return e;
            /* A body that is shorter than its Content-Length just ends: the program can tell. */
            if (!t->in.n && t->err && !(t->err == 18 && hdr_find((char *)t->head.p, "Content-Length", 14))) return http_error(t->err);
        }
        size_t have = t->in.n - t->at, most = op == H_READ ? n : 65536;
        *did = (u32)(have < most ? have : most);
        if (op == H_READ && *did) { memcpy((void *)buf, t->in.p + t->at, *did); t->at += *did; }
    }
    return e;
}
static u64 http_worker(Cpu *c) { /* the thread of an asynchronous request */
    Http *t = P(Http, 0);
    pthread_mutex_lock(&t->mu);
    for (;;) {
        while (!t->op && !atomic_load(&t->closed)) pthread_cond_wait(&t->cv, &t->mu);
        if (!t->op) break;
        int op = t->op;
        u64 buf = t->op_buf;
        u32 n = t->op_n, did = 0;
        t->op = 0;
        pthread_mutex_unlock(&t->mu);
        u32 e = http_do(c, t, op, buf, n, &did);
        pthread_mutex_lock(&t->mu);
        t->busy = false;                                    /* the callback may start the next one */
        pthread_mutex_unlock(&t->mu);
        struct { u64 op; u32 e; } bad = {(u64)op, e};
        if (e) http_tell(c, t, 0x200000, &bad, sizeof bad);
        else if (op == H_SEND) http_tell(c, t, 0x400000, NULL, 0);
        else if (op == H_WRITE) http_tell(c, t, 0x100000, &did, 4);
        else if (op == H_RECEIVE) http_tell(c, t, 0x20000, NULL, 0);
        else if (op == H_AVAILABLE) http_tell(c, t, 0x40000, &did, 4);
        else http_tell(c, t, 0x80000, (void *)buf, did);
        pthread_mutex_lock(&t->mu);
    }
    pthread_mutex_unlock(&t->mu);
    http_bye(c, t);
    return 0;
}
static u64 http_begin(Cpu *c, Http *t, int op, u64 buf, u32 n, u64 out) { /* with mu held; lets go of it and of `t` */
    u32 e = 0, did = 0;
    if (atomic_load(&t->closed)) e = E_HANDLE;              /* since http() found it */
    else if (t->busy || (op == H_SEND ? false : op == H_WRITE || op == H_RECEIVE ? !t->sent : !t->got)) e = 12019;
    else if (op == H_WRITE && n > t->total - t->pos) e = E_PARAM;
    else if (t->async && !t->worker) {
        u64 h = thread_start(c, 0, ps_thunk_fn(http_worker), (u64)t, 0, NULL);
        if (h) { h_close(h); t->worker = true; } else e = E_MEM;
    }
    if (!e) {
        t->busy = true;
        if (t->async) { t->op = op; t->op_buf = buf; t->op_n = n; pthread_cond_signal(&t->cv); }
    }
    pthread_mutex_unlock(&t->mu);
    if (!e && !t->async) {
        e = http_do(c, t, op, buf, n, &did);
        pthread_mutex_lock(&t->mu);
        t->busy = false;
        bool closed = atomic_load(&t->closed);
        pthread_mutex_unlock(&t->mu);
        if (closed) http_bye(c, t);                         /* closed meanwhile, by a callback or another thread */
        if (!e && out) memcpy((void *)out, &did, 4);
    }
    http_drop(t);
    return e ? fail(c, e) : 1;
}
static u64 http_run(Cpu *c, Http *t, int op, u64 buf, u32 n, u64 out) { pthread_mutex_lock(&t->mu); return http_begin(c, t, op, buf, n, out); }
API(WinHttpSendRequest) {
    char *s = A(1) ? str_n(c, true, A(1), I(2) == -1 ? -1 : (i64)U(2)) : NULL;
    u64 data = A(3), ctx = A(6);
    u32 n = data ? U(4) : 0, total = U(5), e = 0;
    Http *t = http(c, A(0), 3);
    if (!t) return 0;
    pthread_mutex_lock(&t->mu);
    if (atomic_load(&t->closed)) e = E_HANDLE;
    else if (t->busy) e = 12019;
    else if (s) e = http_hdr(t, s, 0x20000000);
    if (!e && hdr_find(t->hdr, "Transfer-Encoding", 17)) e = E_UNSUP; /* chunks that the program frames itself */
    if (!e) {
        t->opt.n = 0;
        out_text(&t->opt, (char *)data, n);
        t->total = total > n ? total : n;
        if (ctx) t->ctx = ctx;
        return http_begin(c, t, H_SEND, 0, 0, 0);           /* still under mu, so that no other send or close comes between */
    }
    pthread_mutex_unlock(&t->mu);
    http_drop(t);
    return fail(c, e);
}
API(WinHttpWriteData) { Http *t = http(c, A(0), 3); return t ? http_run(c, t, H_WRITE, A(1), U(2), A(3)) : 0; }
API(WinHttpReceiveResponse) { Http *t = http(c, A(0), 3); return t ? http_run(c, t, H_RECEIVE, 0, 0, 0) : 0; }
API(WinHttpQueryDataAvailable) { Http *t = http(c, A(0), 3); return t ? http_run(c, t, H_AVAILABLE, 0, 0, A(1)) : 0; }
API(WinHttpReadData) { Http *t = http(c, A(0), 3); return t ? http_run(c, t, H_READ, A(1), U(2), A(3)) : 0; }
static u64 http_query(Cpu *c, Http *t) {
    static const char *const names[] = {"MIME-Version", "Content-Type", "Content-Transfer-Encoding", "Content-ID", "Content-Description", "Content-Length", "Content-Language", "Allow", "Public", "Date", "Expires", "Last-Modified", "Message-ID", "URI",
        "Derived-From", "Cost", "Link", "Pragma", NULL, NULL, NULL, NULL, NULL, "Connection", "Accept", "Accept-Charset", "Accept-Encoding", "Accept-Language", "Authorization", "Content-Encoding", "Forwarded", "From", "If-Modified-Since", "Location",
        "Orig-URI", "Referer", "Retry-After", "Server", "Title", "User-Agent", "WWW-Authenticate", "Proxy-Authenticate", "Accept-Ranges", "Set-Cookie", "Cookie", NULL, "Refresh", "Content-Disposition", "Age", "Cache-Control", "Content-Base",
        "Content-Location", "Content-MD5", "Content-Range", "ETag", "Host", "If-Match", "If-None-Match", "If-Range", "If-Unmodified-Since", "Max-Forwards", "Proxy-Authorization", "Range", "Transfer-Encoding", "Upgrade", "Vary", "Via", "Warning", "Expect",
        "Proxy-Connection", "Unless-Modified-Since"};
    u32 q = U(1), id = q & 0xffff, *cb = P(u32, 4), *index = P(u32, 5), skip = index ? *index : 0;
    char *h = (char *)t->head.p, *v = NULL;
    size_t n = 0;
    if (!t->got) return fail(c, 12019);
    if (q & 0xD0000000) return fail(c, 12154);              /* the request's own headers, and dates as SYSTEMTIME */
    if (id == 21 || id == 22) { v = h; n = t->head.n; }
    else if (id >= 18 && id <= 20) {
        size_t line = strcspn(h, "\r\n"), a = strcspn(h, " \r\n"), b = a + strspn(h + a, " "), e = b + strcspn(h + b, " \r\n");
        if (id == 18) { v = h; n = a; } else if (id == 19) { v = h + b; n = e - b; } else { v = h + e + (h[e] == ' '); n = line - (size_t)(v - h); }
    } else {
        const char *name = id == 65535 ? str_in(c, true, A(2)) : id < sizeof names / sizeof *names ? names[id] : NULL;
        char *l = h;
        if (!name) return fail(c, id == 65535 ? E_PARAM : 12154);
        for (u32 i = 0; (l = hdr_find(l, name, strlen(name))) && i < skip; i++) l = strchr(l, '\n') + 1;
        if (l) v = hdr_value(l, &n);
    }
    if (!v || (id >= 18 && id <= 22 && skip)) return fail(c, 12150);
    if (!cb) return fail(c, E_PARAM);
    if (q & 0x28000000) {
        u32 size = q & 0x20000000 ? 4 : 8;
        u64 x = strtoull(v, NULL, 10);
        if (!A(3) || *cb < size) { *cb = size; return fail(c, E_BUF); }
        memcpy(P(void, 3), &x, size);
        *cb = size;
    } else {
        char *s = tmp(c, n);
        memcpy(s, v, n);
        u32 units = str_units(true, s), size = units * 2;
        u16 *w = need(calloc(units, 2));
        ps_utf8_to_16(s, -1, w, units);
        if (id == 21) { u32 o = 0; for (u32 i = 0; i < units; i++) if (w[i] != '\r') w[o++] = w[i] == '\n' ? 0 : w[i]; units = o; size = units * 2; } /* lines that end in NUL */
        bool fits = A(3) && *cb >= size;
        if (fits) memcpy(P(void, 3), w, size);
        free(w);
        *cb = fits ? size - 2 : size;
        if (!fits) return fail(c, E_BUF);
    }
    if (index) *index = skip + 1;
    return 1;
}
API(WinHttpQueryHeaders) { Http *t = http(c, A(0), 3); if (!t) return 0; u64 r = http_query(c, t); http_drop(t); return r; }
API(WinHttpSetStatusCallback) { Http *t = http(c, A(0), 0); if (!t) return ~0ull; pthread_mutex_lock(&t->mu); u64 old = t->cb; t->mask = U(2); t->cb = A(1); pthread_mutex_unlock(&t->mu); http_drop(t); return old; }
static u32 http_option(Cpu *c, Http *t, u32 o, u64 p, u32 n) { /* an option that would not do what it says is refused */
    u32 v = 0;
    if (o == 47) return p ? E_UNSUP : 0;                    /* a certificate of the client's: none */
    if (!p) return E_PARAM;
    if (o == 45) { if (n != 8) return E_BUF; memcpy(&t->ctx, (void *)p, 8); return 0; }
    if (o == 38) { u64 s[3]; if (n < 24) return E_BUF; memcpy(s, (void *)p, 24); return http_proxy(t, (u32)s[0], str_in(c, true, s[1]), str_in(c, true, s[2])) ? 0 : E_PARAM; }
    if (o == 41) { http_put(&t->agent, str_in(c, true, p)); return 0; }
    if (o == 203) { char *s = str_in(c, true, p); if (t->kind != 3) return 12018; if (strpbrk(s, "/@?# \t\r\n")) return E_PARAM; http_put(&t->place, *s ? s : NULL); return 0; }
    if (o >= 0x1000 && o <= 0x1003) { http_put(&t->cred[o - 0x1000], str_in(c, true, p)); return 0; }
    if (n < 4) return E_BUF;
    memcpy(&v, (void *)p, 4);
    switch (o) {
    case 2: case 3: case 5: case 6: case 7: t->wait[o == 2 ? W_RESOLVE : o == 3 ? W_CONNECT : o == 5 ? W_SEND : o == 6 ? W_RECEIVE : W_RESPONSE] = v == ~0u ? 0 : v; return 0;
    case 31: return v ? E_ACCESS : 0;                       /* certificate checks cannot be turned off */
    case 63: if (v & ~0xfu) return E_UNSUP; if (v & 2) t->noredir = true; return 0; /* no cookies are kept, nobody is logged on unasked and no connection is used again */
    case 84: if (!(v & 0x2800)) return E_UNSUP; t->tls_kinds = v & 0x2800; return 0;
    case 88: if (v > 2) return E_PARAM; t->noredir = v == 0; return 0;
    case 89: t->hops = v > 0x7fffffff ? 0x7fffffff : v; return 0;
    case 77: return v <= 2 ? 0 : E_PARAM;
    case 4: case 12: case 13: case 73: case 74: case 90: case 91: case 92: case 111: case 118: case 133: return 0; /* limits and permissions that need not be used */
    default: return 12009;
    }
}
API(WinHttpSetOption) { u32 o = U(1), n = U(3); u64 p = A(2); Http *t = http(c, A(0), 0); if (!t) return 0; u32 e = http_option(c, t, o, p, n); http_drop(t); return e ? fail(c, e) : 1; }
API(WinHttpSetTimeouts) {
    i32 v[4] = {I(1), I(2), I(3), I(4)};
    for (int i = 0; i < 4; i++) if (v[i] < -1) return fail(c, E_PARAM);
    Http *t = http(c, A(0), 0);
    if (!t) return 0;
    for (int i = 0; i < 4; i++) t->wait[i] = v[i] < 0 ? 0 : (u32)v[i];
    http_drop(t);
    return 1;
}
API(WinHttpSetCredentials) { /* Basic only */
    u32 whose = U(1), scheme = U(2);
    char *user = str_in(c, true, A(3)), *password = str_in(c, true, A(4));
    if (whose > 1 || !user) return fail(c, E_PARAM);
    if (scheme != 1) return fail(c, E_UNSUP);
    Http *t = http(c, A(0), 3);
    if (!t) return 0;
    http_put(&t->cred[whose * 2], user);
    http_put(&t->cred[whose * 2 + 1], password);
    http_drop(t);
    return 1;
}
API(WinHttpCloseHandle) {
    Http *t = http(c, A(0), 0);
    if (!t) return 0;
    pthread_mutex_lock(&t->mu);
    bool first = !atomic_exchange(&t->closed, true), later = t->worker || t->busy;
    pthread_cond_signal(&t->cv);
    pthread_mutex_unlock(&t->mu);
    if (t->m) g_curl.mwake(t->m);
    if (first && !later) http_bye(c, t);                    /* else the worker or the call under way does, after its last callback */
    http_drop(t);
    return first ? 1 : fail(c, E_HANDLE);
}
API(WinHttpCrackUrl) {
    u16 *u = P(u16, 0);
    u8 *o = P(u8, 3);
    if (!u || !o) return fail(c, E_PARAM);
    size_t ulen = U(1) ? (size_t)U(1) : len16(u);
    size_t sl = 0;
    while (sl + 3 <= ulen && !(u[sl] == ':' && u[sl + 1] == '/' && u[sl + 2] == '/')) sl++;
    if (sl + 3 > ulen) return fail(c, 12006);
    bool tls = sl == 5 && (u[0] | 32) == 'h' && (u[1] | 32) == 't' && (u[2] | 32) == 't' && (u[3] | 32) == 'p' && (u[4] | 32) == 's';
    size_t h = sl + 3, hl = 0;
    if (h < ulen && u[h] == '[') {
        hl = 1;
        while (h + hl < ulen && u[h + hl] != ']') hl++;
        if (h + hl < ulen && u[h + hl] == ']') hl++;
    } else {
        while (h + hl < ulen && u[h + hl] != '/' && u[h + hl] != ':' && u[h + hl] != '?' && u[h + hl] != '#') hl++;
    }
    u32 port = tls ? 443 : 80;
    size_t at = h + hl;
    if (at < ulen && u[at] == ':') {
        u32 pval = 0;
        size_t k = at + 1;
        while (k < ulen && u[k] >= '0' && u[k] <= '9') { pval = pval * 10 + (u32)(u[k] - '0'); k++; }
        if (k > at + 1) port = pval;
        while (at < ulen && u[at] != '/' && u[at] != '?' && u[at] != '#') at++;
    }
    size_t pl = 0;
    while (at + pl < ulen && u[at + pl] != '?' && u[at + pl] != '#') pl++;
    size_t xl = ulen - (at + pl);
    struct { int off; size_t a, n; } f[4] = {{8, 0, sl}, {24, h, hl}, {72, at, pl}, {88, at + pl, xl}};
    for (int i = 0; i < 4; i++) {
        u64 q; u32 n;
        memcpy(&q, o + f[i].off, 8);
        memcpy(&n, o + f[i].off + 8, 4);
        if (q && n) {
            if (n <= f[i].n) return fail(c, E_BUF);
            memcpy((void *)q, u + f[i].a, f[i].n * 2);
            ((u16 *)q)[f[i].n] = 0;
        } else if (n) {
            q = (u64)(u + f[i].a);
            memcpy(o + f[i].off, &q, 8);
        }
        n = (u32)f[i].n;
        memcpy(o + f[i].off + 8, &n, 4);
    }
    i32 sch = tls ? 2 : 1;
    memcpy(o + 20, &sch, 4);
    u16 pt = (u16)port;
    memcpy(o + 36, &pt, 2);
    return 1;
}

/* ==== PNG ==== */
static u32 crc(u32 v, const u8 *p, size_t n) { static u32 t[256]; if (!t[1]) for (u32 i = 0; i < 256; i++) { u32 k = i; for (int j = 0; j < 8; j++) k = k >> 1 ^ (k & 1 ? 0xEDB88320u : 0); t[i] = k; } v = ~v; for (size_t i = 0; i < n; i++) v = t[(v ^ p[i]) & 255] ^ v >> 8; return ~v; }
static void chunk(FILE *f, const char *ty, const u8 *d, u32 n) { u32 l = htonl(n), v = crc(crc(0, (const u8 *)ty, 4), d, n); v = htonl(v); fwrite(&l, 4, 1, f); fwrite(ty, 4, 1, f); fwrite(d, 1, n, f); fwrite(&v, 4, 1, f); }
typedef struct Bits { u8 *p; size_t n; u32 acc; int k; } Bits;
static void bits(Bits *b, u32 v, int n) { b->acc |= v << b->k; b->k += n; while (b->k >= 8) { b->p[b->n++] = (u8)b->acc; b->acc >>= 8; b->k -= 8; } }
static void huff(Bits *b, u32 s) { u32 v, n; if (s < 144) { v = 0x30 + s; n = 8; } else if (s < 256) { v = 0x190 + s - 144; n = 9; } else if (s < 280) { v = s - 256; n = 7; } else { v = 0xC0 + s - 280; n = 8; } u32 r = 0; for (u32 i = 0; i < n; i++) r |= (v >> i & 1) << (n - 1 - i); bits(b, r, (int)n); }
static void write_png(const char *path, const u32 *px, int w, int h, int stride) { /* runs of repeated bytes are folded; enough for window pictures */
    size_t row = (size_t)w * 3 + 1, raw = row * (size_t)h;
    u8 *d = need(malloc(raw)), *z = need(malloc(raw * 9 / 8 + 64));
    for (int y = 0; y < h; y++) { u8 *o = d + row * (size_t)y; *o++ = 0; for (int x = 0; x < w; x++) { u32 v = px[(i64)y * stride + x]; *o++ = (u8)(v >> 16); *o++ = (u8)(v >> 8); *o++ = (u8)v; } }
    Bits b = {.p = z};
    z[b.n++] = 0x78; z[b.n++] = 0x01;
    bits(&b, 1, 1); bits(&b, 1, 2);
    size_t dist[2] = {3, row};
    for (size_t i = 0; i < raw;) {
        size_t best = 0, bd = 0;
        for (int k = 0; k < 2; k++) if (i >= dist[k]) { size_t n = 0; while (n < 258 && i + n < raw && d[i + n] == d[i + n - dist[k]]) n++; if (n > best) { best = n; bd = dist[k]; } }
        if (best < 4 || bd > 32768) { huff(&b, d[i++]); continue; }
        static const u16 lb[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258}; static const u8 le[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        int s = 28;
        while (lb[s] > best) s--;
        huff(&b, 257 + (u32)s); bits(&b, (u32)(best - lb[s]), le[s]);
        u32 q = (u32)bd - 1, e = q < 4 ? 0 : (u32)(31 - __builtin_clz(q)) - 1, sym = q < 4 ? q : 2 * (e + 1) + (q >> e & 1), r = 0;
        for (int k = 0; k < 5; k++) r |= (sym >> k & 1) << (4 - k);
        bits(&b, r, 5); if (e) bits(&b, q & ((1u << e) - 1), (int)e);
        i += best;
    }
    huff(&b, 256); bits(&b, 0, 7);
    u32 a1 = 1, a2 = 0;
    for (size_t i = 0; i < raw; i++) { a1 = (a1 + d[i]) % 65521; a2 = (a2 + a1) % 65521; }
    u32 ad = htonl(a2 << 16 | a1);
    memcpy(z + b.n, &ad, 4);
    b.n += 4;
    FILE *f = fopen(path, "wb");
    if (!f) ps_fatal(1, "cannot write %s: %s", path, strerror(errno));
    u8 hd[13] = {0};
    u32 sw = htonl((u32)w), sh = htonl((u32)h);
    memcpy(hd, &sw, 4); memcpy(hd + 4, &sh, 4); hd[8] = 8; hd[9] = 2;
    fwrite("\x89PNG\r\n\x1a\n", 8, 1, f);
    chunk(f, "IHDR", hd, 13); chunk(f, "IDAT", z, (u32)b.n); chunk(f, "IEND", NULL, 0);
    if (fclose(f)) ps_fatal(1, "cannot write %s: %s", path, strerror(errno));
    free(d); free(z);
}

/* ==== start and end ==== */
static atomic_int g_ending;
static pthread_t g_ender;
#include "picosoft_runtimes.inc"
_Noreturn void ps_exit(u32 code) {
    int was = atomic_exchange(&g_ending, 1);
    if (was && !pthread_equal(g_ender, pthread_self())) for (;;) pause();
    if (!was) { g_ender = pthread_self(); Cpu *c = ps_cpu; if (c && !c->native) { fls_run(c); ps_attach(c, 0); } }
    flush_all();
    reg_flush();
    shot_write();
    if (g_tio_set) tcsetattr(0, TCSANOW, &g_tio);
    fflush(stderr);
    if (!pthread_mutex_trylock(&g_lock)) {
        job_end(NULL,0xC000013A);
        pthread_mutex_unlock(&g_lock);
    }
    ipc_end();
    exit_tell(code);
    _exit(code & 255 ? (int)(code & 255) : code ? 1 : 0);
}
static void *last_output(void *a) {
    flush_all();
    reg_flush();
    shot_write();
    atomic_store((atomic_int *)a, 1);
    return NULL;
}
static void *watchdog(void *a) {
    static atomic_int wrote;
    for (u64 now; (now = clock_ms()) < g_deadline;) {
        struct timespec t = {(time_t)((g_deadline - now) / 1000), (long)((g_deadline - now) % 1000) * 1000000};
        nanosleep(&t, NULL);
    }
    if (!atomic_exchange(&g_ending, 1)) g_ender = pthread_self(); /* an exit of the program itself waits from here on */
    pthread_t w;
    if (pthread_create(&w, NULL, last_output, &wrote)) atomic_store(&wrote, 1); else pthread_detach(w);
    /* A second for the output of this program and of those that it started. Whatever is left then ends by force. */
    for (u64 end = clock_ms() + 1000; clock_ms() < end; usleep(2000)) {
        pthread_mutex_lock(&g_kid_lock);
        int n = g_kidn;
        pthread_mutex_unlock(&g_kid_lock);
        if (!n && atomic_load(&wrote)) break;
    }
    pthread_mutex_lock(&g_kid_lock);
    for (int i = 0; i < g_kidn; i++) kill_tree(g_kids[i]);
    if (a) ps_fatal(124, "stopped after %d ms (--timeout)", ps_opt.timeout_ms);
    _exit(124); /* only the program that got --timeout reports it */
}
static void watch(bool first) {
    pthread_t t;
    if (pthread_create(&t, NULL, watchdog, first ? &g_deadline : NULL)) ps_fatal(1, "cannot start the timer for --timeout");
    pthread_detach(t);
}
__attribute__((constructor)) static void deadline_init(void) { /* also in the command shell, which runs no program itself */
    if (getenv("PICOSOFT_RESUME") && getenv("PICOSOFT_GUEST_ENV")) {
        char b; ssize_t n;
        do n = read(4, &b, 1); while (n < 0 && errno == EINTR);
        close(4); unsetenv("PICOSOFT_RESUME");
        if (n != 1 || b != 'R') _exit(1);
    }
    const char *v = getenv("PICOSOFT_DEADLINE");
    if (!v) return;
    if (getenv("PICOSOFT_GUEST_ENV") && (g_deadline = strtoull(v, NULL, 10))) watch(false);
    unsetenv("PICOSOFT_DEADLINE");
}
static void quote_arg(Out *o, const char *a) {
    if (*a && !strpbrk(a, " \t\"")) { out_text(o, a, strlen(a)); return; }
    out_ch(o, '"');
    for (size_t b = 0;; a++) {
        if (*a == '\\') { b++; continue; }
        out_pad(o, (i64)(*a == '"' ? b * 2 + 1 : !*a ? b * 2 : b), '\\');
        b = 0;
        if (!*a) break;
        out_ch(o, (u8)*a);
    }
    out_ch(o, '"');
}
static void env_init(void) {
    static const char *const skip[] = {"PATH", "HOME", "TMPDIR", "TMP", "TEMP", "SHELL", "PWD", "OLDPWD", "_", "LOGNAME", "USER", "SHLVL", "MANPATH", "INFOPATH", NULL};
    static const char *const dflt[][2] = {{"SystemDrive", "C:"}, {"SystemRoot", "C:\\windows"}, {"windir", "C:\\windows"}, {"ComSpec", "C:\\windows\\system32\\cmd.exe"}, {"PATH", "C:\\windows\\system32;C:\\windows"}, {"PATHEXT", ".COM;.EXE;.BAT;.CMD"}, {"TEMP", "C:\\users\\user\\Temp"},
        {"TMP", "C:\\users\\user\\Temp"}, {"USERNAME", "user"}, {"USERPROFILE", "C:\\users\\user"}, {"HOMEDRIVE", "C:"}, {"HOMEPATH", "\\users\\user"}, {"APPDATA", "C:\\users\\user\\AppData\\Roaming"}, {"LOCALAPPDATA", "C:\\users\\user\\AppData\\Local"}, {"ProgramData", "C:\\ProgramData"},
        {"ProgramFiles", "C:\\Program Files"}, {"COMPUTERNAME", "PICOSOFT"}, {"OS", "Windows_NT"}, {"PROCESSOR_ARCHITECTURE", "AMD64"}, {NULL, NULL}};
    if (!ps_opt.guest_env) for (int i = 0; dflt[i][0]; i++) env_set(dflt[i][0], dflt[i][1]);
    for (char **e = environ; *e; e++) {
        char *q = strchr(*e, '=');
        if (!q || q == *e || !strncmp(*e, "PICOSOFT_", 9) || !strncmp(*e, "DYLD_", 5) || !strncmp(*e, "LD_", 3)) continue;
        char *k = need(strndup(*e, (size_t)(q - *e)));
        bool no = false;
        for (int i = 0; skip[i] && !ps_opt.guest_env; i++) if (!strcmp(k, skip[i])) { no = true; break; }
        if (!no) env_set(k, q + 1);
        free(k);
    }
    for (int i = 0; i < ps_opt.envc; i++) { char *q = strchr(ps_opt.env[i], '='); if (q) { *q = 0; env_set(ps_opt.env[i], q + 1); *q = '='; } }
    char n[16];
    snprintf(n, sizeof n, "%ld", sysconf(_SC_NPROCESSORS_ONLN));
    env_set("NUMBER_OF_PROCESSORS", n);
}
static void *guest_main(void *a) {
    Cpu *c = a;
    ps_cpu = c;
    ps_run_exe(c);
    return NULL;
}
static _Noreturn void start(void) {
    char err[PATH_MAX + 300] = "";
    g_pg = (u64)sysconf(_SC_PAGESIZE);
    for (int i = 0; i < 64; i++) { pthread_mutex_init(&g_park[i].m, NULL); ps_cond_init(&g_park[i].cv); }
    snprintf(g_c, sizeof g_c, "%s/drive_c", ps_opt.bottle);
    g_tid = (u32)getpid() * 4 + 4;
    stdio_init();
    if (getenv("PICOSOFT_INHERIT")) {
        char *s = strdup(getenv("PICOSOFT_INHERIT"));
        unsetenv("PICOSOFT_INHERIT");
        for (char *p = s, *q; p && *p; p = q) {
            q = strchr(p, ','); if (q) *q++ = 0;
            unsigned long long h = 0, sz = 0; int ty = 0, fd = -1; unsigned fl = 0, mx = 0;
            if (sscanf(p, "%llx:%d:%d:%llx:%x:%x", &h, &ty, &fd, &sz, &fl, &mx) == 6 && fd >= 5 && (h >> 32) == 0) {
                fcntl(fd, F_SETFD, FD_CLOEXEC);
                u32 idx = (u32)(h / 4);
                if (idx >= g_hn) { u32 nn = g_hn ? g_hn * 2 : 256; while (nn <= idx) nn *= 2; g_h = need(realloc(g_h, nn * sizeof *g_h)); memset(g_h + g_hn, 0, (nn - g_hn) * sizeof *g_h); g_hn = nn; }
                if (!g_h[idx]) {
                    Obj *o = obj_new(ty); o->fd = fd; o->size = sz; o->inherit = true; o->max = (i32)mx;
                    o->anon_pipe = !!(fl & 1); o->dir = !!(fl & 2); o->append = !!(fl & 4); o->refs = 1;
                    g_h[idx] = o;
                }
            }
        }
        free(s);
    }
    if (getenv("PICOSOFT_CRT_FDS")) {
        char *s = strdup(getenv("PICOSOFT_CRT_FDS"));
        unsetenv("PICOSOFT_CRT_FDS");
        for (char *p = s, *q; p && *p; p = q) {
            q = strchr(p, ','); if (q) *q++ = 0;
            int fd = -1; unsigned long long h = 0; unsigned flb = 0;
            if (sscanf(p, "%d:%llx:%x", &fd, &h, &flb) == 3 && fd >= 3 && fd < 2048 && h_raw(h)) {
                g_fd[fd] = (Fd){h, !!(flb & 0x80), true, !!(flb & 0x20), false, 0};
            }
        }
        free(s);
    }
    env_init();
    Module *m = ps_load(ps_opt.exe, true, err, sizeof err);
    if (!m) ps_fatal(126, "%s", err);
    Cpu *c = ps_cpu_new(m->stack_reserve > 8u << 20 ? (m->stack_reserve > 512u << 20 ? 512u << 20 : m->stack_reserve) : 8u << 20);
    if (!c) ps_fatal(1, "out of memory");
    thread_new(c, g_tid);
    atomic_fetch_add(&g_tid, 4);
    ((Obj *)c->thread)->refs = 1 << 20;
    char *exe = win_path(c, ps_opt.exe); /* locate() has already resolved this absolute path. */
    g_pgmptr = strdup(exe); g_wpgmptr = wide_dup(exe);
    if (ps_opt.cmdline) g_cmd = ps_opt.cmdline;
    else { Out o = {0}; if (strchr(exe, ' ')) quote_arg(&o, exe); else out_text(&o, exe, strlen(exe)); for (int i = 0; i < ps_opt.argc; i++) { out_ch(&o, ' '); quote_arg(&o, ps_opt.argv[i]); } out_ch(&o, 0); g_cmd = (char *)o.p; }
    ps_opt.cmdline = g_cmd; /* PEB and GetCommandLine must agree. */
    g_cmdw = wide_dup(g_cmd);
    g_argv = split_args(g_cmd, &g_argc);
    g_wargv = need(calloc((size_t)g_argc + 1, sizeof *g_wargv));
    for (int i = 0; i < g_argc; i++) g_wargv[i] = wide_dup(g_argv[i]);
    if (ps_bias) init32();
    bool win = m->subsystem == 2;
    if (win && !ps_opt.headless && !ps_opt.screenshot && ps_gui_available()) ps_opt.gui = true;
    if (!ps_opt.gui) ps_opt.headless = true;
    if (ps_opt.gui && !ps_gui_available()) ps_fatal(1, "this build has no window support here; use --headless");
    if (ps_opt.timeout_ms > 0 && !g_deadline) { g_deadline = clock_ms() + (u64)ps_opt.timeout_ms; watch(true); }
    pthread_t t;
    if (ps_opt.gui) { /* the host wants its window work on the main thread */
        pthread_attr_t at;
        pthread_attr_init(&at);
        pthread_attr_setstacksize(&at, 16u << 20);
        if (pthread_create(&t, &at, guest_main, c)) ps_fatal(1, "out of memory");
        _exit(ps_gui_loop());
    }
    guest_main(c);
    ps_exit(0);
}

#include "picosoft_console.inc"
#ifndef PICOSOFT_NO_CLACK
#include "clack_rt.h"
/* Called from Clack. Runs the program described by a JSON object and ends the process with its exit code. */
int64_t ps_run_json(ClackString cfg) {
    ClackCStr cs;
    if (!clack_cstr_open(&cs, cfg)) ps_fatal(2, "an argument contains a NUL byte");
    J *j = j_parse(cs.p);
    clack_cstr_free(cs.heap);
    if (!j) ps_fatal(2, "the run settings are not valid JSON");
#define FLAG(k) (j_at(j, k) && j_at(j, k)->b)
    ps_opt.exe = j_dup(j, "exe"); ps_opt.bottle = j_dup(j, "bottle"); ps_opt.bottle_name = j_dup(j, "bottle_name"); ps_opt.self = j_dup(j, "self"); ps_opt.screenshot = j_dup(j, "screenshot"); ps_opt.cmdline = j_dup(j, "cmdline"); ps_opt.backend = j_dup(j, "backend");
    ps_opt.gui = FLAG("gui"); ps_opt.headless = FLAG("headless"); ps_opt.lf = FLAG("lf"); ps_opt.guest_env = FLAG("guest_env");
    J *t = j_at(j, "timeout_ms");
    ps_opt.timeout_ms = t ? (int)t->n : 0;
    for (int k = 0; k < 2; k++) {
        J *l = j_at(j, k ? "env" : "args");
        int n = 0;
        char **v = need(calloc(1, sizeof *v));
        for (J *i = l ? l->kid : NULL; i; i = i->next) { v = need(realloc(v, (size_t)(n + 2) * sizeof *v)); v[n++] = strdup(i->s ? i->s : ""); v[n] = NULL; }
        if (k) { ps_opt.env = v; ps_opt.envc = n; } else { ps_opt.argv = v; ps_opt.argc = n; }
    }
    j_free(j);
    if (!ps_opt.exe || !ps_opt.bottle || !ps_opt.self) ps_fatal(2, "the run settings are incomplete");
    start();
}
/* 1 when PicoSoft has this function, 2 when the library is known but the function is missing, 0 for a library it does not provide. */
int64_t ps_api_status(ClackString dll, ClackString name) {
    ClackCStr a, b;
    int64_t r = 0;
    if (!clack_cstr_open(&a, dll)) return 0;
    if (clack_cstr_open(&b, name)) {
        if (ps_system_dll(a.p)) {
            r = 2;
            for (const ApiDef *d = api_begin; d < api_end; d++) if (!strcmp(d->name, b.p)) { r = 1; break; }
            if (r == 2 && b.p[0] == '_' && (ps_data_export(b.p) || !strcmp(b.p, "_environ"))) r = 1;
        }
        clack_cstr_free(b.heap);
    }
    clack_cstr_free(a.heap);
    return r;
}
int64_t ps_api_total(void) { return api_end - api_begin; }
int64_t ps_can_run_arm64(void) {
#if defined(__aarch64__)
    return 1;
#else
    return 0;
#endif
}
/* For the built-in command shell: runs a program to its end, and tells whoever started the shell its exit code. */
int64_t ps_shell_start(ClackString exe, ClackString line, ClackString bottle, ClackString self, int64_t in, int64_t out, int64_t err) {
    ClackString s[4] = {exe, line, bottle, self};
    ClackCStr t[4];
    int n = 0, from, r = EINVAL, fds[3] = {(int)in, (int)out, (int)err};
    pid_t pid;
    while (n < 4 && clack_cstr_open(&t[n], s[n])) n++;
    if (n == 4) { ps_opt.bottle = (char *)t[2].p; ps_opt.self = (char *)t[3].p; r = start_self(*(char *)t[0].p ? t[0].p : NULL, t[1].p, environ, ".", fds, &pid, &from, -1); }
    i32 code = r ? 0 : (i32)proc_end(pid, from);
    while (n) clack_cstr_free(t[--n].heap);
    return r ? (int64_t)r + (1ll << 32) : code;
}
int64_t ps_tell_exit(int64_t code) { exit_tell((u32)code); return 0; }
int64_t ps_gui_present(void) { return ps_gui_available(); }
/* Takes the lock that running programs use, for `picosoft reg`. */
int64_t ps_lock_file(ClackString path) { ClackCStr p; if (!clack_cstr_open(&p, path)) return -1; int fd = open(p.p, O_RDWR | O_CREAT | O_CLOEXEC, 0600); clack_cstr_free(p.heap); if (fd >= 0) flock(fd, LOCK_EX); return fd; }
int64_t ps_unlock_file(int64_t fd) { return fd >= 0 ? close((int)fd) : 0; }
#endif

/* Pipeline stages are isolated shells connected by real pipes. Start every
 * reader before waiting for a writer (outputs can exceed a pipe buffer). */
int64_t ps_shell_pipe(ClackString stages, ClackString bottle, ClackString self, int64_t delayed) {
    ClackCStr text, dir, me;
    if (!clack_cstr_open(&text,stages)) return 1;
    if (!clack_cstr_open(&dir,bottle)) { clack_cstr_free(text.heap); return 1; }
    if (!clack_cstr_open(&me,self)) { clack_cstr_free(text.heap); clack_cstr_free(dir.heap); return 1; }
    ps_opt.bottle=(char *)dir.p; ps_opt.self=(char *)me.p;
    pid_t pids[64]; int from[64], n=0, input=0, code=1;
    char *copy=strdup(text.p), *rest=copy, *stage;
    bool ok=true;
    while ((stage=strsep(&rest,"\n"))) {
        int pair[2]={-1,1};
        if (n==64 || !*stage || (rest && pipe(pair))) { ok=false; break; }
        if (rest) for (int i=0;i<2;i++) fcntl(pair[i],F_SETFD,FD_CLOEXEC);
        char *line=need(malloc(strlen(stage)+32));
        sprintf(line,"/pipe %s/c %s",delayed?"/v:on ":"",stage);
        int fds[3]={input,pair[1],2};
        int err=start_self(NULL,line,environ,".",fds,&pids[n],&from[n],-1);
        free(line);
        if (input>0) close(input);
        if (rest) close(pair[1]);
        input=pair[0];
        if (err) { ok=false; break; }
        n++;
    }
    if (input>0) close(input);
    for (int i=0;i<n;i++) code=(int)proc_end(pids[i],from[i]);
    free(copy); clack_cstr_free(text.heap); clack_cstr_free(dir.heap); clack_cstr_free(me.heap);
    return ok ? code : 1;
}
