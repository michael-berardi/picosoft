/* Private heaps use opaque monotonically allocated IDs, not guest pointers.
 * Host allocations are ordinary aligned malloc blocks. Track the requested
 * size separately so zero-extension never exposes malloc padding. */
typedef struct HeapBlock { struct HeapBlock *next; void *ptr; u64 size; } HeapBlock;
typedef struct Heap {
    struct Heap *next;
    u64 id, limit, used;
    bool exceptions;
    HeapBlock *blocks;
} Heap;
static Heap *heaps;
static u64 heap_id = 0x20000;
static pthread_mutex_t heap_mu = PTHREAD_MUTEX_INITIALIZER;
static Heap **heap_slot(u64 id) {
    Heap **p = &heaps;
    while (*p && (*p)->id != id) p = &(*p)->next;
    return p;
}
API(HeapCreate) {
    if (U(0) & ~5u) return fail(c, E_UNSUP);
    if (A(2) && (A(1) > A(2) || A(2) > (1ull<<46))) return fail(c, E_PARAM);
    Heap *h = calloc(1,sizeof *h);
    if (!h) return fail(c, E_MEM);
    h->exceptions = (U(0) & 4) != 0;
    h->limit = A(2) ? (A(2)+4095)&~4095ull : 1ull<<46;
    pthread_mutex_lock(&heap_mu);
    u64 id = h->id = heap_id++;
    h->next = heaps;
    heaps = h;
    pthread_mutex_unlock(&heap_mu);
    return id;
}
API(HeapDestroy) {
    pthread_mutex_lock(&heap_mu);
    Heap **slot = heap_slot(A(0)), *h = *slot;
    if (h) *slot = h->next;
    pthread_mutex_unlock(&heap_mu);
    if (!h) return fail(c, E_HANDLE);
    while (h->blocks) {
        HeapBlock *b = h->blocks;
        h->blocks = b->next;
        free(b->ptr);
        free(b);
    }
    free(h);
    return 1;
}
enum HeapOp { HEAP_NEW, HEAP_RESIZE, HEAP_DELETE, HEAP_SIZE, HEAP_VALID };
static u64 heap_op(Cpu *c, enum HeapOp op) {
    u64 id = A(0), n = op == HEAP_RESIZE ? A(3) : A(2), ret = 0;
    void *ptr = P(void,2);
    u32 err = 0, flags = U(1);
    pthread_mutex_lock(&heap_mu);
    Heap *h = *heap_slot(id);
    if (!h) err = E_HANDLE;
    else {
        HeapBlock **link = &h->blocks;
        if (op != HEAP_NEW) while (*link && (*link)->ptr != ptr) link = &(*link)->next;
        HeapBlock *b = *link;
        if (op == HEAP_VALID) ret = !ptr || b;
        else if (op != HEAP_NEW && !b) err = E_PARAM;
        else if (op == HEAP_SIZE) ret = b->size;
        else if (op == HEAP_DELETE) {
            *link = b->next;
            h->used -= b->size;
            free(b->ptr);
            free(b);
            ret = 1;
        } else {
            u64 old = op == HEAP_NEW ? 0 : b->size;
            if (n > h->limit - (h->used-old)) err = E_MEM;
            else if (op == HEAP_NEW && !(b = calloc(1,sizeof *b))) err = E_MEM;
            else {
                void *v = op == HEAP_RESIZE && (flags & 16) ? (n <= block_size(ptr) ? ptr : NULL)
                                                               : realloc(b->ptr, n ? n : 1);
                if (!v) { if (op == HEAP_NEW) free(b); err = E_MEM; }
                else {
                    if ((flags & 8) && n > old) memset((u8 *)v+old, 0, n-old);
                    if (op == HEAP_NEW) { b->next = *link; *link = b; }
                    h->used = h->used-old+n;
                    b->ptr = v; b->size = n;
                    ret = (u64)v;
                }
            }
        }
    }
    bool raise = err == E_MEM && h && (h->exceptions || (flags & 4));
    pthread_mutex_unlock(&heap_mu);
    if (raise) {
        c->r[RCX] = 0xc0000017u; /* STATUS_NO_MEMORY */
        c->r[RDX] = c->r[R8] = c->r[R9] = 0;
        return api_RaiseException(c);
    }
    if (err) { fail(c,err); return op == HEAP_SIZE ? ~0ull : 0; }
    return ret;
}
API(HeapValidate) {
    if (A(0) == 0x10000) return fail(c,E_UNSUP);
    return heap_op(c,HEAP_VALID);
}
