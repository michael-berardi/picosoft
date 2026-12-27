/* PicoSoft platform interface: guest CPU, PE loader, Win32 layer and host surface. */
#ifndef PICOSOFT_PLATFORM_H
#define PICOSOFT_PLATFORM_H
#include <setjmp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

/* PE32 addresses are offsets in a sparse, 4 GiB aligned host mapping. */
struct Cpu;
extern u64 ps_bias;
#define PS_THUNK_BASE (ps_bias ? ps_bias + 0xfff00000 : 0x7FFE00000000ULL)
static inline u64 ptr32(u32 v) { return v ? ps_bias + v : 0; }
void *ps_alloc32(u64 n);
void *ps_realloc32(void *p, u64 n);
u64 ps_size32(void *p);
void ps_free32(void *p);
void *ps_arena_map32(u64 hint, u64 n, int prot);
u32 ps_call32_ebp(struct Cpu *c, u32 fn, u32 ebp, int n, const u32 *args);
_Noreturn void ps_jump32(struct Cpu *c, u32 eip, u32 esp, u32 ebp, u32 eax);
void ps_unwind32(struct Cpu *c, u32 target_frame, u32 target_ip, u32 rec_addr, u32 ret_val);
u64 ps_api32(struct Cpu *c, const char *name, u64 (*fn)(struct Cpu *), u32 *pop);
_Noreturn void ps_except32(struct Cpu *c, u32 code, u32 flags, u32 n, const u32 *args);
#define PS_LIKELY(x) __builtin_expect(!!(x), 1)
#define PS_UNLIKELY(x) __builtin_expect(!!(x), 0)

/* ---- guest CPU ---- */
typedef union Xmm {
    u8 b[16]; u16 w[8]; u32 d[4]; u64 q[2];
    i8 sb[16]; i16 sw[8]; i32 sd[4]; i64 sq[2];
    float s[4]; double f[2];
} __attribute__((aligned(16))) Xmm;

/* An x87 register: binary64 approximation plus extended significand and sign/exponent when raw. */
typedef struct X87 { double v; u64 m; u16 e; u8 raw; } X87;

struct Op;
struct Block;
/* Where a walk up the stack goes on when it reaches the start of a callback: the registers of the calling code. */
typedef struct Link { u64 r[16]; Xmm x[10]; const u8 *ctx; } Link;
typedef struct Frame { jmp_buf jb; u32 lock_floor; void *temp_floor; u64 top; struct Frame *prev; const Link *link; void *pool; } Frame;

enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15, RZERO, RGS, RFS, REA };

typedef struct Cpu {
    u64 r[20];              /* 0-15 general, then zero, GS base, FS base, scratch address */
    Xmm x[16], y[16];
    u64 cca, ccb, ccr;      /* operands and result of the last flag-setting operation */
    u32 cck, fl;            /* its kind and size; flags once worked out */
    u32 mxcsr;
    u16 fcw, fsw;
    X87 st[8];
    u8 top, ftag;
    u64 *args32;
    u32 pop32; /* stdcall cleanup for internal PE32 methods */
    bool multi, native;     /* native: ARM64 guest code runs directly */
    u64 rip;
    const struct Op *volatile cur;
    struct Block **tab;
    void *pool;
    u32 gen, pool_id;
    u8 guard_off;
    struct Cpu *next_cpu, *prev_cpu;
    Frame *frame;
    const Link *link;       /* for the next frame */
    const u8 *walk;         /* context being unwound while its handler runs */
    volatile int live;      /* a memory fault now belongs to the guest */
    u32 fcode; u64 faddr; int fwrite;
    u8 *teb;
    u64 stack_lo, stack_hi, stack_map, stack_len;
    u64 failed_reserve, reserve_size;  /* diagnostic only; never relocate a fixed reservation */
    struct Module *reserve_caller;
    void *altstack;
    void *thread;           /* the Win32 thread object */
    void *user;             /* per-thread window state */
    struct Temp *temps;
    void *crt;              /* per-thread C library state */
} Cpu;

typedef u64 (*ApiFn)(Cpu *);
typedef struct ApiDef { const char *name; ApiFn fn; } ApiDef;

extern _Thread_local Cpu *ps_cpu;
u32 ps_lock_depth(void);
void ps_drop_locks(u32 floor);
void ps_drop_temps(Cpu *c, void *floor);

Cpu *ps_cpu_new(u64 stack_size);
void ps_cpu_free(Cpu *c);
u64 ps_call(Cpu *c, u64 fn, int n, const u64 *args);
#define PS_CALL(c, fn, ...) ps_call((c), (fn), sizeof((u64[]){__VA_ARGS__}) / 8, (u64[]){__VA_ARGS__})
void ps_code_changed(void);
void ps_random(void *p, size_t n);
_Noreturn void ps_throw(Cpu *c, u32 code, u64 addr, int write);
void ps_signals(void);
u32 ps_flags(Cpu *c);
u64 ps_arm_pf_mask(void);
/* Argument n of the running API call (Win64 convention). */
static inline u64 ps_arg(const Cpu *c, int n) {
    if (ps_bias) return c->args32[n];
    static const u8 regs[4] = {RCX, RDX, R8, R9};
    return n < 4 ? c->r[regs[n]] : *(const u64 *)(c->r[RSP] + 8 + 8 * (u64)n);
}

/* Integer argument n that follows f floating-point arguments (ARM64 counts them apart). */
static inline u64 ps_iarg(const Cpu *c, int n, int f) { return ps_arg(c, c->native ? n - f : n); }

/* ---- modules ---- */
typedef struct Module {
    struct Module *next;
    char *path;             /* host path; NULL for a built-in module */
    char name[64];          /* lower-case file name */
    u8 *base;
    u32 map_shift;
    u64 size, entry, pref;
    u32 exec_n;
    struct { u32 lo, hi; } exec[96];
    u32 tls_index, exp_rva, exp_size, pdata_rva, pdata_n, rsrc_rva, rsrc_size;
    u64 tls_dir;
    u16 machine, subsystem;
    bool builtin, attached, is_exe;
    int refs;
    u64 stack_reserve;
} Module;

extern Module *ps_modules, *ps_exe;
Module *ps_load(const char *path, bool exe, char *err, size_t errn);
Module *ps_load_name(const char *name, char *err, size_t errn);  /* a DLL by Windows name */
Module *ps_module_at(u64 addr);
Module *ps_module_named(const char *name);
void ps_unload(Module *m);
u64 ps_proc(Module *m, const char *name, u32 ordinal);
void ps_attach(Cpu *c, u32 reason);
Module *ps_load_and_attach(Cpu *c, const char *name, char *err, size_t errn);
void ps_tls_thread(Cpu *c);
void ps_tls_free(Cpu *c);
bool ps_system_dll(const char *name);
u64 ps_thunk(const char *name);
u64 ps_thunk_fn(ApiFn fn);
u64 ps_data_export(const char *name);   /* variables exported by the C library, or 0 */
u64 ps_missing_name(const Cpu *c);       /* name of the unimplemented function being called */
const char *ps_thunk_name(u64 addr);
extern char ps_not_found[128];        /* the last function that GetProcAddress did not find */
void ps_run_exe(Cpu *c);
void ps_native_enter(Cpu *c);

/* ---- exceptions ---- */
u64 ps_lookup_entry(u64 pc, u64 *base);
bool ps_add_func_table(u64 table, u32 count, u64 base);
bool ps_del_func_table(u64 table);
u64 ps_add_growable_func_table(u64 table, u32 count, u32 max_count, u64 base, u64 end);
void ps_grow_func_table(u64 handle, u32 new_count);
void ps_del_growable_func_table(u64 handle);
u64 ps_virtual_unwind(u32 type, u64 base, u64 pc, u64 fe, u8 *ctx, u64 *data, u64 *frame);
void ps_capture(Cpu *c, u8 *ctx);
_Noreturn void ps_restore(Cpu *c, const u8 *ctx);
_Noreturn void ps_dispatch(Cpu *c, u8 *rec, u8 *ctx);
_Noreturn void ps_unwind_ex(Cpu *c, u64 frame, u64 ip, u8 *rec, u64 val);
extern u64 ps_unhandled_filter;
u64 ps_veh_add(u32 first, u64 fn);
u32 ps_veh_remove(u64 fn);
void ps_tls_zero_slot(u32 slot);

/* ---- Win32 layer ---- */
typedef struct Options {
    char *exe, *bottle, *self;     /* host paths */
    char *bottle_name;
    char *screenshot;
    char *cmdline;                 /* exact command line given by a parent program */
    char *backend;
    bool guest_env;                /* env is already a complete Windows environment */
    char **argv; int argc;
    char **env; int envc;
    int timeout_ms;
    bool gui, headless, lf, quiet;
} Options;
extern Options ps_opt;

int ps_win32_init(void);
_Noreturn void ps_exit(u32 code);
_Noreturn void ps_fatal(u32 code, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
u64 ps_code_end(u64 addr);
void ps_std_handles(void *dest);
bool ps_drain_apcs(Cpu *c);
bool ps_grow_stack(Cpu *c, u64 addr);
bool ps_check_guard(u64 addr);
void ps_api_table(const ApiDef **begin, const ApiDef **end);
bool ps_dll_path(const char *name, char *out, size_t n);
bool ps_host_to_win(const char *host, char *out, size_t cap);
u32 ps_utf16_to_8(const u16 *s, i64 n, char *out, u32 cap);
u32 ps_utf8_to_16(const char *s, i64 n, u16 *out, u32 cap);

/* ---- host surface (macOS: Cocoa and Core Text; Linux: built-in font) ---- */
typedef struct PsFont { int height; int weight; bool italic, underline, fixed; char face[64]; } PsFont;
typedef struct PsBitmap { u32 *px; int w, h, stride; } PsBitmap; /* 0xAARRGGBB; px is the top row, stride in pixels may be negative */
typedef struct PsClip { int l, t, r, b; } PsClip;
void ps_text_size(const PsFont *f, const u16 *s, int n, int *w, int *h, int *ascent);
void ps_text_draw(PsBitmap *bm, const PsFont *f, const u16 *s, int n, int x, int y, u32 color, PsClip clip);
bool ps_gui_available(void);
int ps_gui_loop(void);                 /* runs on the host's main thread */
void ps_gui_open(u64 hwnd, int x, int y, int w, int h, u32 style, const char *title);
void ps_gui_close(u64 hwnd);
void ps_gui_title(u64 hwnd, const char *title);
void ps_gui_show(u64 hwnd, bool on);
void ps_gui_blit(u64 hwnd, const u32 *px, int w, int h);
int ps_gui_message_box(const char *text, const char *title, u32 type);
/* Called by the surface with user input. */
void ps_gui_event(u64 hwnd, u32 msg, u64 wp, u64 lp);

/* ---- host clipboard, file dialogs & certificate trust ---- */
char *ps_gui_clip_get(void);
void ps_gui_clip_set(const char *utf8);
typedef struct PsFileDlgReq {
    bool save, multi, pick_folders;
    const char *title, *dir, *name, *defext;
    const char *const *filter_exts;
} PsFileDlgReq;
size_t ps_gui_file_dialog(const PsFileDlgReq *req, char ***out_paths);
typedef void (*PsCertCb)(const u8 *der, size_t len, void *ctx);
#ifdef __linux__
void *ps_host_crypto(void);
#endif
size_t ps_host_root_certs(PsCertCb cb, void *ctx);
typedef struct PsChainOut { u8 **ders; size_t *lens; size_t n; u32 win_err; } PsChainOut;
bool ps_host_verify_chain(const u8 *leaf_der, size_t leaf_len,
                          const u8 *const *extra_ders, const size_t *extra_lens, size_t extra_n,
                          const u8 *const *anchor_ders, const size_t *anchor_lens, size_t anchor_n,
                          const char *hostname, i64 verify_time_unix, PsChainOut *out);
void ps_host_chain_free(PsChainOut *out);
bool ps_host_verify_sig(const u8 *cert_der, size_t cert_len, int hash_len, const u8 *data, size_t data_len, const u8 *sig, size_t sig_len);

/* A client TLS session driven entirely by SSPI buffers, never a host socket. */
typedef struct PsTLS {
    void *ssl, *in, *out;
    const u8 *input; size_t avail;
    u8 *wire; size_t used, capacity;
    PsChainOut peer;
} PsTLS;
enum { PS_TLS_HANDSHAKE, PS_TLS_WRITE, PS_TLS_READ, PS_TLS_CLOSE };
bool ps_tls_open(PsTLS *t, const char *host);
/* 0: complete, 1: needs more network bytes, 2: closed, -1: error */
int ps_tls_step(PsTLS *t, int op, u8 *data, size_t *n);
void ps_tls_close(PsTLS *t);
#endif
