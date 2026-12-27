/* Regular files are not readiness sources on epoll. Use a single blocking
 * worker, separate from the pipe/socket reactor. Serialize completion and
 * cancellation, never expose a recycled descriptor to the worker. */
static pthread_mutex_t disk_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t disk_cv = PTHREAD_COND_INITIALIZER;
static Pend *disk_queue, *disk_active;
static bool disk_started;
static void *disk_worker(void *arg) {
    (void)arg;
    pthread_mutex_lock(&disk_mu);
    for (;;) {
        while (!disk_queue)
            pthread_cond_wait(&disk_cv, &disk_mu);
        Pend *p = disk_active = disk_queue;
        disk_queue = p->next;
        pthread_mutex_unlock(&disk_mu);
        ssize_t n;
        do {
            if (!p->flags)
                n = pread(p->other, (void *)p->addr, p->bn, (off_t)p->addrn);
            else if (p->addrn == ~0ull)
                n = write(p->other, (void *)p->addr, p->bn);
            else
                n = pwrite(p->other, (void *)p->addr, p->bn, (off_t)p->addrn);
        } while (n < 0 && errno == EINTR);
        u32 err = n < 0 ? err_of(errno) : !n && !p->flags && p->bn ? E_EOF : 0;
        close(p->other);
        pthread_mutex_lock(&disk_mu);
        ov_done(p->fd, p->ov, p->kind ? CANCELLED : nt_of(err), p->kind || n < 0 ? 0 : (u64)n, false);
        disk_active = NULL;
        free(p);
        pthread_cond_broadcast(&disk_cv);
    }
}
static u32 disk_cancel(int fd, u64 ov, bool closing) {
    u32 n = 0;
    pthread_mutex_lock(&disk_mu);
    for (Pend **q = &disk_queue; *q;) {
        Pend *p = *q;
        if (p->fd != fd || (ov && p->ov != ov)) {
            q = &p->next;
            continue;
        }
        *q = p->next;
        close(p->other);
        ov_done(fd, p->ov, CANCELLED, 0, false);
        free(p);
        n++;
    }
    if (disk_active && disk_active->fd == fd && (!ov || disk_active->ov == ov)) {
        disk_active->kind = 1;
        n++;
        while (closing && disk_active && disk_active->fd == fd)
            pthread_cond_wait(&disk_cv, &disk_mu);
    }
    pthread_mutex_unlock(&disk_mu);
    return n;
}
static void file_detach(Obj *o) {
    if (o->async)
        disk_cancel(o->fd, 0, true);
    if (o->anon_pipe)
        pend_cancel(o->fd, 0);
    if (o->fd >= 0 && o->fd < 65536) {
        pthread_mutex_lock(&g_ties_mu);
        memset(g_ties + o->fd, 0, sizeof(Tie));
        pthread_mutex_unlock(&g_ties_mu);
    }
}
static u64 file_async(Cpu *c, Obj *o, bool write_op) {
    u64 *ov = P(u64, 4), ev = ov[3] & ~1ull;
    if (ev) {
        HOBJ e = h_get(c, ev, T_EVENT);
        if (!e)
            return 0;
        signal_obj(e, false);
    }
    Pend *p = pend_new(0, o->fd, (u64)ov);
    if (o->anon_pipe) {
        p->kind = write_op ? OV_ANON_WRITE : OV_ANON_READ;
        p->addr = A(1);
        p->bn = U(2);
        return !pend_start(c, p, A(3));
    }
    p->other = fcntl(o->fd, F_DUPFD_CLOEXEC, 3);
    if (p->other < 0) {
        free(p);
        return fail_errno(c);
    }
    p->addr = A(1);
    p->bn = U(2);
    p->addrn = ov[2];
    p->flags = write_op;
    ov[1] = 0;
    __atomic_store_n(ov, PENDING, __ATOMIC_RELEASE);
    pthread_mutex_lock(&disk_mu);
    if (!disk_started) {
        pthread_t t;
        if (pthread_create(&t, NULL, disk_worker, NULL)) {
            pthread_mutex_unlock(&disk_mu);
            close(p->other);
            free(p);
            ov[0] = nt_of(E_MEM);
            return fail(c, E_MEM);
        }
        pthread_detach(t);
        disk_started = true;
    }
    Pend **q = &disk_queue;
    while (*q)
        q = &(*q)->next;
    *q = p;
    pthread_cond_signal(&disk_cv);
    pthread_mutex_unlock(&disk_mu);
    return fail(c, 997);
}
