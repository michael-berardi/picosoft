/* Condition variables and sleeps with critical-precision timers on macOS
 * (avoids ~75-150 ms background timer coalescing on pthread_cond_timedwait / nanosleep). */

#ifdef __APPLE__
#include <sys/event.h>

typedef struct PsWaiter {
    int kq;
    bool woken;
    struct PsWaiter *next;
} PsWaiter;

typedef struct PsCond {
    PsWaiter *head, *tail;
    pthread_cond_t indefinite;
    unsigned blocked;
} PsCond;

#define PS_COND_INIT {NULL, NULL, PTHREAD_COND_INITIALIZER, 0}

static pthread_key_t g_kq_key;
static pthread_once_t g_kq_once = PTHREAD_ONCE_INIT;

static void ps_kq_dtor(void *v) {
    int fd = (int)(intptr_t)v - 1;
    if (fd >= 0) close(fd);
}
static void ps_kq_init(void) { pthread_key_create(&g_kq_key, ps_kq_dtor); }

static int ps_thread_kq(void) {
    pthread_once(&g_kq_once, ps_kq_init);
    int fd = (int)(intptr_t)pthread_getspecific(g_kq_key) - 1;
    if (fd >= 0) return fd;
    fd = kqueue();
    if (fd < 0) return -1;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    struct kevent64_s ev;
    EV_SET64(&ev, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, 0, 0, 0);
    kevent64(fd, &ev, 1, NULL, 0, 0, NULL);
    pthread_setspecific(g_kq_key, (void *)(intptr_t)(fd + 1));
    return fd;
}

static inline void ps_cond_init(PsCond *cv) {
    cv->head = cv->tail = NULL;
    cv->blocked = 0;
    pthread_cond_init(&cv->indefinite, NULL);
}
static inline void ps_cond_destroy(PsCond *cv) { pthread_cond_destroy(&cv->indefinite); }

static inline void ps_kq_wake(int kq) {
    struct kevent64_s ev;
    EV_SET64(&ev, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0, 0, 0, 0);
    kevent64(kq, &ev, 1, NULL, 0, 0, NULL);
}

static void ps_cond_signal(PsCond *cv) {
    PsWaiter *w = cv->head;
    if (!w) {
        if (cv->blocked) pthread_cond_signal(&cv->indefinite);
        return;
    }
    cv->head = w->next;
    if (!cv->head) cv->tail = NULL;
    w->next = NULL;
    w->woken = true;
    ps_kq_wake(w->kq);
}

static void ps_cond_broadcast(PsCond *cv) {
    if (cv->blocked) pthread_cond_broadcast(&cv->indefinite);
    PsWaiter *w = cv->head;
    cv->head = cv->tail = NULL;
    while (w) {
        PsWaiter *nx = w->next;
        w->next = NULL;
        w->woken = true;
        ps_kq_wake(w->kq);
        w = nx;
    }
}

static void ps_cond_wait_ns(PsCond *cv, pthread_mutex_t *m, u64 ns) {
    if (ns == 0) return;
    /* There is no timer to coalesce for infinite waits. Avoid allocating
     * a kernel queue and a descriptor for each new idle worker. */
    if (ns == ~0ull) {
        cv->blocked++;
        pthread_cond_wait(&cv->indefinite, m);
        cv->blocked--;
        return;
    }
    int kq = ps_thread_kq();
    if (kq < 0) return;
    PsWaiter w = {.kq = kq, .woken = false, .next = NULL};
    if (cv->tail) cv->tail->next = &w; else cv->head = &w;
    cv->tail = &w;
    pthread_mutex_unlock(m);

    struct kevent64_s ch, out;
    memset(&out, 0, sizeof out);
    int r;
    int64_t tns = ns > 86400000000000ull ? 86400000000000ll : (int64_t)ns;
    EV_SET64(&ch, 2, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_NSECONDS | NOTE_CRITICAL, tns, 0, 0, 0);
    do r = kevent64(kq, &ch, 1, &out, 1, 0, NULL); while (r < 0 && errno == EINTR);
    if (r <= 0 || out.filter != EVFILT_TIMER) {
        EV_SET64(&ch, 2, EVFILT_TIMER, EV_DELETE, 0, 0, 0, 0, 0);
        kevent64(kq, &ch, 1, NULL, 0, 0, NULL);
    }

    pthread_mutex_lock(m);
    if (!w.woken) {
        PsWaiter *prev = NULL, *cur = cv->head;
        while (cur && cur != &w) { prev = cur; cur = cur->next; }
        if (cur) {
            if (prev) prev->next = cur->next; else cv->head = cur->next;
            if (cv->tail == cur) cv->tail = prev;
        }
    } else if (r <= 0 || out.filter != EVFILT_USER) {
        /* Woken right as timer fired: drain the pending EVFILT_USER trigger. */
        struct timespec zero = {0, 0};
        struct kevent64_s drain;
        kevent64(kq, NULL, 0, &drain, 1, 0, &zero);
    }
}

static inline void ps_cond_wait(PsCond *cv, pthread_mutex_t *m) { ps_cond_wait_ns(cv, m, ~0ull); }

static void ps_sleep_ns(u64 ns) {
    if (!ns) return;
    int kq = ps_thread_kq();
    if (kq < 0) {
        struct timespec t = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
        while (nanosleep(&t, &t) && errno == EINTR) {}
        return;
    }
    struct kevent64_s ch, out;
    int64_t tns = ns > 86400000000000ull ? 86400000000000ll : (int64_t)ns;
    EV_SET64(&ch, 3, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_NSECONDS | NOTE_CRITICAL, tns, 0, 0, 0);
    int r;
    do r = kevent64(kq, &ch, 1, &out, 1, 0, NULL); while (r < 0 && errno == EINTR);
}

#else

typedef pthread_cond_t PsCond;
#define PS_COND_INIT PTHREAD_COND_INITIALIZER
static inline void ps_cond_init(PsCond *cv) { pthread_cond_init(cv, NULL); }
static inline void ps_cond_destroy(PsCond *cv) { pthread_cond_destroy(cv); }
static inline void ps_cond_signal(PsCond *cv) { pthread_cond_signal(cv); }
static inline void ps_cond_broadcast(PsCond *cv) { pthread_cond_broadcast(cv); }
static inline void ps_cond_wait(PsCond *cv, pthread_mutex_t *m) { pthread_cond_wait(cv, m); }
static void ps_cond_wait_ns(PsCond *cv, pthread_mutex_t *m, u64 ns) {
    if (ns == ~0ull) { pthread_cond_wait(cv, m); return; }
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    ns += (u64)t.tv_nsec;
    t.tv_sec += (time_t)(ns / 1000000000); t.tv_nsec = (long)(ns % 1000000000);
    pthread_cond_timedwait(cv, m, &t);
}
static void ps_sleep_ns(u64 ns) {
    struct timespec t = {(time_t)(ns / 1000000000), (long)(ns % 1000000000)};
    while (nanosleep(&t, &t) && errno == EINTR) {}
}

#endif
