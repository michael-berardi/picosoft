/* A fault can skip the normal unlock path of a Win32 implementation.
 * Record only host implementation locks, not locks owned by guest code.
 * Nested guest callbacks start with their caller's lock depth as a floor.
 * Release after signal return, before the exception handler calls any API. */
typedef struct ApiLock { void *ptr; bool rw; } ApiLock;
static _Thread_local ApiLock held[128];
static _Thread_local u32 depth;
u32 ps_lock_depth(void) { return depth; }
void ps_drop_locks(u32 floor) {
    while (depth > floor) {
        ApiLock l = held[--depth];
        if (l.rw) pthread_rwlock_unlock(l.ptr);
        else pthread_mutex_unlock(l.ptr);
    }
}
static inline int record_lock(void *ptr, bool rw, int rc) {
    if (!rc && ps_cpu && ps_cpu->frame) {
        if (depth == sizeof held / sizeof *held) ps_fatal(0xC00000FD, "too many nested API locks");
        held[depth++] = (ApiLock){ptr, rw};
    }
    return rc;
}
static inline int forget_lock(void *ptr, int rc) {
    if (!rc) for (u32 i = depth; i; i--) if (held[i-1].ptr == ptr) {
        --depth;
        if (depth >= i) memmove(held+i-1, held+i, (depth-i+1)*sizeof *held);
        break;
    }
    return rc;
}
static inline int api_lock(pthread_mutex_t *p) { return record_lock(p, false, pthread_mutex_lock(p)); }
static inline int api_trylock(pthread_mutex_t *p) { return record_lock(p, false, pthread_mutex_trylock(p)); }
static inline int api_unlock(pthread_mutex_t *p) { return forget_lock(p, pthread_mutex_unlock(p)); }
static inline int api_rdlock(pthread_rwlock_t *p) { return record_lock(p, true, pthread_rwlock_rdlock(p)); }
static inline int api_wrlock(pthread_rwlock_t *p) { return record_lock(p, true, pthread_rwlock_wrlock(p)); }
static inline int api_rwunlock(pthread_rwlock_t *p) { return forget_lock(p, pthread_rwlock_unlock(p)); }
#define pthread_mutex_lock(p) api_lock(p)
#define pthread_mutex_trylock(p) api_trylock(p)
#define pthread_mutex_unlock(p) api_unlock(p)
#define pthread_rwlock_rdlock(p) api_rdlock(p)
#define pthread_rwlock_wrlock(p) api_wrlock(p)
#define pthread_rwlock_unlock(p) api_rwunlock(p)
