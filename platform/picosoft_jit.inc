/* A leaf translator for register-only loops. No guest loads/stores, calls,
 * trapping instructions or flag consumers before the final CMP+Jcc. Thus
 * only CMP flags survive. The existing linked dispatcher owns both exits. */
#if defined(__aarch64__)
static bool jit_enabled;
static pthread_mutex_t jit_mu = PTHREAD_MUTEX_INITIALIZER;
static u32 *jit_mem;
static size_t jit_used;
#define JIT_CAP (2u << 20)
/* Caller holds jit_mu. Never recycle code while another thread can run it. */
static LoopFn publish_loop(const u32 *src, size_t bytes) {
    if (jit_used + bytes > JIT_CAP)
        return NULL;
    if (!jit_mem) {
#ifdef __APPLE__
        if (!pthread_jit_write_protect_supported_np())
            return NULL;
        jit_mem = mmap(NULL, JIT_CAP, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
#else
        jit_mem = mmap(NULL, JIT_CAP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
#endif
    }
    if (jit_mem == MAP_FAILED)
        return NULL;
    u32 *dst = jit_mem + jit_used / 4;
#ifdef __APPLE__
    pthread_jit_write_protect_np(0);
    memcpy(dst, src, bytes);
    pthread_jit_write_protect_np(1);
    sys_icache_invalidate(dst, bytes);
    jit_used += bytes;
#else
    size_t pg = sysconf(_SC_PAGESIZE);
    if (bytes > pg)
        return NULL;
    memcpy(dst, src, bytes);
    __builtin___clear_cache((char *)dst, (char *)dst + bytes);
    if (mprotect(dst, pg, PROT_READ | PROT_EXEC))
        return NULL;
    jit_used += pg;
#endif
    return (LoopFn)dst;
}
/* x0=Cpu*, x1=&generation, w2=expected, x3..x15 mapped registers,
 * x16=constant, x17=generation scratch. No use of the platform's x18. */
static LoopFn compile_loop(Block *block, const Op *last) {
    const Op *first = block->ops;
    if (last - first > 48 || last - first < 1 || last->tgt != block->rip || last->id < OP_CJRR4_0 || last->id > OP_CJRI8_15)
        return NULL;
    int code = last->id - OP_CJRR4_0, cc = code & 15;
    static const int armcc[16] = {6, 7, 3, 2, 0, 1, 9, 8, 4, 5, -1, -1, 11, 10, 13, 12};
    if (armcc[cc] < 0)
        return NULL;
    u32 reg[16] = {0}, n = 3, buf[512], *p = buf;
    for (const Op *o = first; o <= last; o++) {
        if (o->reg >= 16 || o->rm >= 16)
            return NULL;
        if (!reg[o->reg])
            reg[o->reg] = n++;
        if (!reg[o->rm])
            reg[o->rm] = n++;
    }
    if (n > 16)
        return NULL;
    for (u32 i = 0; i < 16; i++)
        if (reg[i])
            *p++ = 0xf9400000 | (i << 10) | reg[i];
    u32 *start = p;
    for (const Op *o = first; o < last; o++) {
        u32 d = reg[o->reg], r = reg[o->rm];
        if (o->id == OP_NOP)
            continue;
        if (o->id == OP_IMUL_RR4 || o->id == OP_IMUL_RR8) {
            *p++ = (o->id == OP_IMUL_RR4 ? 0x1b007c00 : 0x9b007c00) | (r << 16) | (d << 5) | d;
            continue;
        }
        if (o->id >= OP_MOV_MI1)
            return NULL;
        unsigned pos = o->id - OP_ADD_RR1, k = pos / 20, form = pos % 20;
        if (form != 2 && form != 3 && form != 14 && form != 15)
            return NULL;
        u32 w = form & 1 ? 0x80000000 : 0;
        static const u32 ins[] = {0x0b000000, 0x2a000000, 0, 0, 0x0a000000, 0x4b000000, 0x4a000000, 0, 0, 0x2a000000};
        if (k >= 10 || !ins[k])
            return NULL;
        if (form >= 14) {
            if (o->imm > 65535)
                return NULL;
            if ((k == 0 || k == 5) && o->imm < 4096) {
                *p++ = w | (k ? 0x51000000 : 0x11000000) | ((u32)o->imm << 10) | (d << 5) | d;
                continue;
            }
            r = 16;
            *p++ = 0x52800000 | ((u32)o->imm << 5) | r;
        }
        *p++ = w | ins[k] | (r << 16) | ((k == 9 ? 31 : d) << 5) | d;
    }
    bool wide = code & 16;
    u32 left = reg[last->reg], right = reg[last->rm];
    if (code & 32) {
        if (last->imm > 65535)
            return NULL;
        right = 16;
        *p++ = 0x52800010 | ((u32)last->imm << 5);
    }
    *p++ = (wide ? 0xeb00001f : 0x6b00001f) | (right << 16) | (left << 5);
    *p++ = 0x54000000 | (5 << 5) | (armcc[cc] ^ 1); /* not taken: spill */
    *p++ = 0x88dffc31;                              /* ldar w17,[x1] */
    *p++ = 0x6b02023f;                              /* cmp w17,w2 */
    *p++ = 0x54000041;                              /* b.ne spill */
    u32 back = (u32)(start - p) & 0x3ffffff;
    *p++ = 0x14000000 | back;
    for (u32 i = 0; i < 16; i++)
        if (reg[i])
            *p++ = 0xf9000000 | (i << 10) | reg[i];
    *p++ = 0xd65f03c0;
    return publish_loop(buf, (p - buf) * 4);
}
static const Op *hot_loop(Cpu *c, Block *b) {
    LoopFn f = atomic_load_explicit(&b->loop, memory_order_acquire);
    if (!f && atomic_fetch_add_explicit(&b->hits, 1, memory_order_relaxed) == 63) {
        pthread_mutex_lock(&jit_mu);
        f = compile_loop(b, b->last);
        if (f)
            atomic_store_explicit(&b->loop, f, memory_order_release);

        pthread_mutex_unlock(&jit_mu);
    }
    if (!f)
        return b->ops;
    f(c, &g_gen, c->gen);
    return b->last; /* materialize the same lazy flags, then use GO */
}
#endif
