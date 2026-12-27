/* One blocking child reaper per running emulator. Each registration holds
 * the existing waiter reference until proc_wait has collected the exit code.
 * On old kernels or resource exhaustion, fall back to blocking waitpid. */
static int children_queue = -1;
static void *reap_children(void *arg) {
    (void)arg;
    for (;;) {
#ifdef __APPLE__
        struct kevent event;
        int n = kevent(children_queue, NULL, 0, &event, 1, NULL);
        if (n > 0)
            proc_wait(event.udata);
#else
        struct epoll_event event;
        int n = epoll_wait(children_queue, &event, 1, -1);
        if (n > 0) {
            Obj *o = event.data.ptr;
            close(o->pidfd);
            proc_wait(o);
        }
#endif
        if (n < 0 && errno != EINTR)
            ps_fatal(1, "child wait failed: %s", strerror(errno));
    }
}
static bool watch_child(Obj *o) { /* under g_lock */
    pthread_t t;
    if (children_queue < 0) {
#ifdef __APPLE__
        children_queue = kqueue();
        if (children_queue >= 0)
            fcntl(children_queue, F_SETFD, FD_CLOEXEC);
#else
        children_queue = epoll_create1(EPOLL_CLOEXEC);
#endif
        if (children_queue >= 0) {
            if (!pthread_create(&t, NULL, reap_children, NULL))
                pthread_detach(t);
            else {
                close(children_queue);
                children_queue = -1;
            }
        }
    }
    if (children_queue >= 0) {
#ifdef __APPLE__
        struct kevent ev;
        EV_SET(&ev, o->pid, EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, o);
        if (!kevent(children_queue, &ev, 1, NULL, 0, NULL))
            return true;
#elif defined(SYS_pidfd_open)
        o->pidfd = (int)syscall(SYS_pidfd_open, o->pid, 0);
        if (o->pidfd >= 0) {
            struct epoll_event ev = {.events = EPOLLIN | EPOLLONESHOT, .data.ptr = o};
            if (!epoll_ctl(children_queue, EPOLL_CTL_ADD, o->pidfd, &ev))
                return true;
            close(o->pidfd);
        }
#endif
    }
    if (pthread_create(&t, NULL, proc_wait, o))
        return false;
    pthread_detach(t);
    return true;
}
