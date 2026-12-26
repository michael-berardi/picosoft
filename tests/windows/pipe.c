/* Named pipes, mutexes, events and semaphores between two programs, and overlapped calls on pipes. Starts itself as the other program. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#define CHECK(x) do { if (!(x)) { printf("%s line %d: %s (error %lu)\n", who, __LINE__, #x, GetLastError()); fflush(stdout); ExitProcess(1); } } while (0)
#define FAILS(x, e) do { SetLastError(0); CHECK(!(x) && GetLastError() == (e)); } while (0)
#define NO_PIPE(x, e) do { SetLastError(0); CHECK((x) == INVALID_HANDLE_VALUE && GetLastError() == (e)); } while (0)
#define BIG 1000000
static const char *who = "parent";
static char name[128], big[BIG], back[BIG];
static HANDLE serve(const char *n, DWORD mode, DWORD max) { return CreateNamedPipeA(n, mode, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, max, 4096, 4096, 0, NULL); }
static HANDLE join(const char *n, DWORD access, DWORD flags) { return CreateFileA(n, access, 0, NULL, OPEN_EXISTING, flags, NULL); }
static HANDLE start(const char *role) {
    char me[MAX_PATH], line[600];
    STARTUPINFOA si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    GetModuleFileNameA(NULL, me, sizeof me);
    sprintf(line, "\"%s\" %s %s", me, role, name + 9);
    CHECK(CreateProcessA(me, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi));
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
static void ended(HANDLE p, DWORD want) {
    DWORD code = 99;
    CHECK(WaitForSingleObject(p, 20000) == WAIT_OBJECT_0 && GetExitCodeProcess(p, &code));
    if (code != want) { printf("the other program ended with %lu\n", code); ExitProcess(1); }
    CloseHandle(p);
}
static void all(HANDLE p, char *b, DWORD n, BOOL wr) {
    for (DWORD at = 0, k; at < n; at += k) CHECK((wr ? WriteFile(p, b + at, n - at, &k, NULL) : ReadFile(p, b + at, n - at, &k, NULL)) && k);
}
static void named(char *out, const char *kind) { sprintf(out, "Local\\%s_%s", kind, name + 9); }
static DWORD WINAPI listener(void *p) { return ConnectNamedPipe(p, NULL); }
static DWORD WINAPI closer(void *p) { Sleep(100); CloseHandle(p); return 0; }

static int other(const char *role) {
    char n[160];
    DWORD k, pid;
    who = role;
    if (!strcmp(role, "echo")) { /* waits its turn, says who it is, sends everything back changed */
        CHECK(WaitNamedPipeA(name, 10000));
        HANDLE p = join(name, GENERIC_READ | GENERIC_WRITE, 0);
        CHECK(p != INVALID_HANDLE_VALUE && GetFileType(p) == FILE_TYPE_PIPE);
        CHECK(GetNamedPipeServerProcessId(p, &pid) && pid != GetCurrentProcessId());
        pid = GetCurrentProcessId();
        all(p, (char *)&pid, 4, TRUE);
        all(p, big, BIG, FALSE);
        for (int i = 0; i < BIG; i++) big[i] ^= 0x5a;
        all(p, big, BIG, TRUE);
        CHECK(FlushFileBuffers(p) && CloseHandle(p));
        return 7;
    }
    if (!strcmp(role, "die")) { /* ends with a pipe, a mutex and a half sent message */
        HANDLE p = join(name, GENERIC_WRITE, 0);
        named(n, "m");
        HANDLE m = OpenMutexA(SYNCHRONIZE, FALSE, n);
        CHECK(p != INVALID_HANDLE_VALUE && m && WaitForSingleObject(m, 5000) == WAIT_OBJECT_0);
        CHECK(WriteFile(p, "half", 4, &k, NULL) && k == 4);
        TerminateProcess(GetCurrentProcess(), 8);
    }
    if (!strcmp(role, "server")) {
        HANDLE p = serve(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, 1);
        CHECK(p != INVALID_HANDLE_VALUE);
        named(n, "e");
        HANDLE e = OpenEventA(EVENT_MODIFY_STATE, FALSE, n);
        CHECK(e && SetEvent(e));
        Sleep(30000);
    }
    if (!strcmp(role, "sync")) { /* finds what the parent made */
        named(n, "m");
        SetLastError(0);
        HANDLE m = CreateMutexA(NULL, TRUE, n);
        CHECK(m && GetLastError() == ERROR_ALREADY_EXISTS && WaitForSingleObject(m, 50) == WAIT_TIMEOUT);
        FAILS(ReleaseMutex(m), ERROR_NOT_OWNER);
        FAILS(OpenEventA(SYNCHRONIZE, FALSE, n), ERROR_INVALID_HANDLE);
        named(n, "s");
        HANDLE s = OpenSemaphoreA(SEMAPHORE_ALL_ACCESS, FALSE, n);
        CHECK(s && WaitForSingleObject(s, 0) == WAIT_OBJECT_0 && WaitForSingleObject(s, 0) == WAIT_TIMEOUT);
        named(n, "e");
        HANDLE e = OpenEventA(EVENT_ALL_ACCESS, FALSE, n);
        CHECK(e && SetEvent(e));                      /* 1: the parent gives the mutex back */
        CHECK(WaitForSingleObject(m, 10000) == WAIT_OBJECT_0);
        LONG was = -1;
        CHECK(ReleaseSemaphore(s, 2, &was) && was == 0 && ReleaseMutex(m));
        FAILS(ReleaseSemaphore(s, 2, &was), ERROR_TOO_MANY_POSTS);
        return 9;
    }
    return 1;
}

/* A connect that waits ends well, whichever call is the first to notice the client. */
static void noticed(void) {
    HANDLE s = serve(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE, 1), port = CreateIoCompletionPort(s, NULL, 42, 0);
    CHECK(s != INVALID_HANDLE_VALUE && port);
    for (int i = 0; i < 400; i++) {
        /* The last bit keeps the reads and writes out of the port. */
        OVERLAPPED o = {.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL)}, o2 = {.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL)}, x = {.hEvent = (HANDLE)((ULONG_PTR)o2.hEvent | 1)}, *done;
        char b[4] = "";
        DWORD n = 0, k;
        ULONG_PTR key;
        FAILS(ConnectNamedPipe(s, &o), ERROR_IO_PENDING);
        HANDLE p = join(name, GENERIC_READ | GENERIC_WRITE, 0);
        CHECK(p != INVALID_HANDLE_VALUE);
        if (i % 4 == 0) CHECK(PeekNamedPipe(s, NULL, 0, NULL, &n, NULL) && n == 0);
        if (i % 4 == 1) FAILS(ReadFile(s, b, 4, NULL, &x), ERROR_IO_PENDING);
        if (i % 4 == 2) CHECK(WriteFile(s, "out", 3, NULL, &x));
        if (i % 4 == 3) FAILS(ConnectNamedPipe(s, &x), ERROR_PIPE_CONNECTED);
        CHECK(GetOverlappedResult(s, &o, &n, FALSE) && n == 0 && WaitForSingleObject(o.hEvent, 0) == WAIT_OBJECT_0);
        CHECK(GetQueuedCompletionStatus(port, &n, &key, &done, 5000) && n == 0 && key == 42 && done == &o);
        if (i % 4 == 1) CHECK(WriteFile(p, "in", 2, &k, NULL) && GetOverlappedResult(s, &x, &n, TRUE) && n == 2 && !memcmp(b, "in", 2));
        if (i % 4 == 2) CHECK(ReadFile(p, b, 4, &k, NULL) && k == 3 && !memcmp(b, "out", 3));
        CHECK(!GetQueuedCompletionStatus(port, &n, &key, &done, 0) && !done); /* one packet for one connect */
        CHECK(DisconnectNamedPipe(s) && CloseHandle(p) && CloseHandle(o.hEvent) && CloseHandle(o2.hEvent));
    }
    CHECK(CloseHandle(s) && CloseHandle(port));
    /* The same for a connect that blocks its thread. */
    CHECK((s = serve(name, PIPE_ACCESS_DUPLEX, 1)) != INVALID_HANDLE_VALUE);
    for (int i = 0; i < 50; i++) {
        DWORD n, ok = 0;
        HANDLE t = CreateThread(NULL, 0, listener, s, 0, NULL);
        do Sleep(1); while (!WaitNamedPipeA(name, 1000));
        HANDLE p = join(name, GENERIC_READ | GENERIC_WRITE, 0);
        CHECK(p != INVALID_HANDLE_VALUE && PeekNamedPipe(s, NULL, 0, NULL, &n, NULL));
        CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(t, &ok) && ok);
        CHECK(DisconnectNamedPipe(s) && CloseHandle(p) && CloseHandle(t));
    }
    CHECK(CloseHandle(s));
}
static void overlapped(void) {
    char b[8] = "", c[8] = "";
    DWORD n = 9;
    HANDLE stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    OVERLAPPED o = {.hEvent = CreateEventA(NULL, TRUE, TRUE, NULL)}, o2 = {.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL)};
    HANDLE wait[2] = {o.hEvent, stop};
    HANDLE s = serve(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE, 1);
    CHECK(s != INVALID_HANDLE_VALUE);
    FAILS(ConnectNamedPipe(s, &o), ERROR_IO_PENDING);
    CHECK(WaitForMultipleObjects(2, wait, FALSE, 30) == WAIT_TIMEOUT); /* starting the call reset its event */
    FAILS(GetOverlappedResult(s, &o, &n, FALSE), ERROR_IO_INCOMPLETE);
    SetEvent(stop);
    CHECK(WaitForMultipleObjects(2, wait, FALSE, 5000) == WAIT_OBJECT_0 + 1);
    CHECK(ResetEvent(stop) && CancelIoEx(s, &o));
    FAILS(GetOverlappedResult(s, &o, &n, TRUE), ERROR_OPERATION_ABORTED);
    FAILS(CancelIoEx(s, &o), ERROR_NOT_FOUND);

    FAILS(ConnectNamedPipe(s, &o), ERROR_IO_PENDING);
    HANDLE p = join(name, GENERIC_READ | GENERIC_WRITE, 0);
    CHECK(p != INVALID_HANDLE_VALUE);
    CHECK(WaitForMultipleObjects(2, wait, FALSE, 5000) == WAIT_OBJECT_0 && GetOverlappedResult(s, &o, &n, TRUE));
    FAILS(ConnectNamedPipe(s, &o), ERROR_PIPE_CONNECTED);
    NO_PIPE(join(name, GENERIC_READ, 0), ERROR_PIPE_BUSY);
    FAILS(WaitNamedPipeA(name, 30), ERROR_SEM_TIMEOUT);

    /* Two reads are answered in the order they were made. */
    FAILS(ReadFile(s, b, 3, NULL, &o), ERROR_IO_PENDING);
    FAILS(ReadFile(s, c, 8, NULL, &o2), ERROR_IO_PENDING);
    CHECK(WriteFile(p, "abcde", 5, &n, NULL) && n == 5);
    CHECK(GetOverlappedResult(s, &o, &n, TRUE) && n == 3 && !memcmp(b, "abc", 3));
    CHECK(GetOverlappedResult(s, &o2, &n, TRUE) && n == 2 && !memcmp(c, "de", 2));
    /* A write that does not fit waits until it is read, and can be given up. */
    FAILS(WriteFile(s, big, BIG, NULL, &o), ERROR_IO_PENDING);
    all(p, back, BIG, FALSE);
    CHECK(GetOverlappedResult(s, &o, &n, TRUE) && n == BIG && !memcmp(big, back, BIG));
    FAILS(WriteFile(s, big, BIG, NULL, &o), ERROR_IO_PENDING);
    CHECK(CancelIoEx(s, NULL));
    FAILS(GetOverlappedResult(s, &o, &n, TRUE), ERROR_OPERATION_ABORTED);
    CHECK(n > 0 && n < BIG);

    /* Disconnecting ends a read on either side; the instance can then be used again. */
    FAILS(ReadFile(s, b, 8, NULL, &o), ERROR_IO_PENDING);
    CHECK(DisconnectNamedPipe(s));
    FAILS(GetOverlappedResult(s, &o, &n, TRUE), ERROR_PIPE_NOT_CONNECTED);
    FAILS(DisconnectNamedPipe(s), ERROR_PIPE_NOT_CONNECTED);
    FAILS(ReadFile(s, b, 8, NULL, &o), ERROR_PIPE_NOT_CONNECTED);
    NO_PIPE(join(name, GENERIC_READ, 0), ERROR_PIPE_BUSY);
    CloseHandle(p);
    FAILS(ConnectNamedPipe(s, &o), ERROR_IO_PENDING);
    p = join(name, GENERIC_WRITE, 0);
    CHECK(p != INVALID_HANDLE_VALUE && GetOverlappedResult(s, &o, &n, TRUE));
    FAILS(ReadFile(p, b, 1, &n, NULL), ERROR_ACCESS_DENIED);
    CHECK(WriteFile(p, "xyz", 3, &n, NULL) && CloseHandle(p));
    DWORD have = 0;
    CHECK(PeekNamedPipe(s, b, 2, &n, &have, NULL) && n == 2 && have == 3 && !memcmp(b, "xy", 2));
    CHECK((ReadFile(s, b, 8, NULL, &o) || GetLastError() == ERROR_IO_PENDING) && GetOverlappedResult(s, &o, &n, TRUE) && n == 3 && !memcmp(b, "xyz", 3));
    FAILS(ReadFile(s, b, 8, NULL, &o), ERROR_BROKEN_PIPE);
    FAILS(WriteFile(s, b, 1, NULL, &o), ERROR_NO_DATA);
    CHECK(CloseHandle(s));
    NO_PIPE(join(name, GENERIC_READ, 0), ERROR_FILE_NOT_FOUND);
    CloseHandle(o.hEvent); CloseHandle(o2.hEvent); CloseHandle(stop);
}

int main(int argc, char **argv) {
    char n[160], b[8];
    DWORD k, pid = 0, flags, max;
    if (argc > 2) { sprintf(name, "\\\\.\\pipe\\%s", argv[2]); return other(argv[1]); }
    sprintf(name, "\\\\.\\pipe\\ps_%lu", GetCurrentProcessId());
    for (int i = 0; i < BIG; i++) big[i] = (char)(i * 7 + (i >> 8));

    NO_PIPE(join(name, GENERIC_READ, 0), ERROR_FILE_NOT_FOUND);
    FAILS(WaitNamedPipeA(name, 100), ERROR_FILE_NOT_FOUND);
    NO_PIPE(serve("no pipe", PIPE_ACCESS_DUPLEX, 1), ERROR_INVALID_NAME);
    NO_PIPE(serve(name, PIPE_ACCESS_DUPLEX, 0), ERROR_INVALID_PARAMETER);

    /* Instances, and names in any case. */
    HANDLE s = serve(name, PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE, 2), s2, p, p2;
    CHECK(s != INVALID_HANDLE_VALUE);
    NO_PIPE(serve(name, PIPE_ACCESS_INBOUND | FILE_FLAG_FIRST_PIPE_INSTANCE, 2), ERROR_ACCESS_DENIED);
    NO_PIPE(serve(name, PIPE_ACCESS_DUPLEX, 2), ERROR_ACCESS_DENIED);
    strcpy(n, name); _strupr(n + 9);
    CHECK((s2 = serve(n, PIPE_ACCESS_INBOUND, 2)) != INVALID_HANDLE_VALUE);
    NO_PIPE(serve(name, PIPE_ACCESS_INBOUND, 2), ERROR_PIPE_BUSY);
    CHECK(GetNamedPipeInfo(s, &flags, NULL, NULL, &max) && flags == PIPE_SERVER_END && max == 2);
    NO_PIPE(join(name, GENERIC_READ, 0), ERROR_ACCESS_DENIED);
    CHECK((p = join(name, GENERIC_WRITE, 0)) != INVALID_HANDLE_VALUE && (p2 = join(n, GENERIC_WRITE, 0)) != INVALID_HANDLE_VALUE);
    NO_PIPE(join(name, GENERIC_WRITE, 0), ERROR_PIPE_BUSY);
    FAILS(DisconnectNamedPipe(p), ERROR_INVALID_FUNCTION);
    CHECK(WriteFile(p, "one", 3, &k, NULL) && WriteFile(p2, "two", 3, &k, NULL));
    FAILS(ConnectNamedPipe(s, NULL), ERROR_PIPE_CONNECTED);
    CHECK(ReadFile(s, b, 8, &k, NULL) && k == 3 && !memcmp(b, "one", 3) && ReadFile(s2, b, 8, &k, NULL) && k == 3 && !memcmp(b, "two", 3));
    HANDLE dup;
    CHECK(DuplicateHandle(GetCurrentProcess(), p, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS) && CloseHandle(p));
    CHECK(WriteFile(dup, "dup", 3, &k, NULL) && ReadFile(s, b, 8, &k, NULL) && k == 3 && !memcmp(b, "dup", 3));
    CloseHandle(CreateThread(NULL, 0, closer, dup, 0, NULL));
    FAILS(ReadFile(s, b, 8, &k, NULL), ERROR_BROKEN_PIPE); /* a read that waits ends when the other side closes */
    CloseHandle(s); CloseHandle(s2); CloseHandle(p2);

    overlapped();
    noticed();

    /* Another program, one after the other over the same instance. */
    CHECK((s = serve(name, PIPE_ACCESS_DUPLEX, 1)) != INVALID_HANDLE_VALUE);
    for (int i = 0; i < 2; i++) {
        HANDLE q = start("echo");
        CHECK(ConnectNamedPipe(s, NULL) || GetLastError() == ERROR_PIPE_CONNECTED);
        all(s, (char *)&pid, 4, FALSE);
        CHECK(GetNamedPipeClientProcessId(s, &k) && k == pid && pid == GetProcessId(q));
        all(s, big, BIG, TRUE);
        all(s, back, BIG, FALSE);
        for (int j = 0; j < BIG; j++) if ((back[j] ^ 0x5a) != big[j]) { printf("byte %d is wrong\n", j); return 1; }
        FAILS(ReadFile(s, b, 1, &k, NULL), ERROR_BROKEN_PIPE);
        ended(q, 7);
        CHECK(DisconnectNamedPipe(s));
    }

    /* Named objects across programs. */
    named(n, "m");
    FAILS(OpenMutexA(SYNCHRONIZE, FALSE, n), ERROR_FILE_NOT_FOUND);
    SetLastError(1);
    HANDLE m = CreateMutexA(NULL, TRUE, n);
    CHECK(m && GetLastError() == 0);
    named(n, "e");
    HANDLE e = CreateEventA(NULL, FALSE, FALSE, n);
    named(n, "s");
    HANDLE c = CreateSemaphoreA(NULL, 1, 2, n);
    CHECK(e && c);
    HANDLE q = start("sync");
    CHECK(WaitForSingleObject(e, 20000) == WAIT_OBJECT_0 && WaitForSingleObject(e, 0) == WAIT_TIMEOUT);
    CHECK(ReleaseMutex(m));
    HANDLE both[2] = {m, c};
    CHECK(WaitForMultipleObjects(2, both, TRUE, 20000) == WAIT_OBJECT_0); /* only when it has given back both */
    ended(q, 9);
    CHECK(ReleaseMutex(m) && WaitForSingleObject(c, 0) == WAIT_OBJECT_0 && WaitForSingleObject(c, 0) == WAIT_TIMEOUT);

    /* What a program had when it was killed. */
    HANDLE t = CreateThread(NULL, 0, listener, s, 0, NULL);
    CHECK(WaitNamedPipeA(name, 5000));
    q = start("die");
    CHECK(WaitForSingleObject(t, 20000) == WAIT_OBJECT_0);
    CHECK(ReadFile(s, b, 8, &k, NULL) && k == 4 && !memcmp(b, "half", 4));
    FAILS(ReadFile(s, b, 8, &k, NULL), ERROR_BROKEN_PIPE);
    ended(q, 8);
    CHECK(WaitForSingleObject(m, 5000) == WAIT_ABANDONED && ReleaseMutex(m) && WaitForSingleObject(m, 0) == WAIT_OBJECT_0);
    CHECK(CloseHandle(s) && CloseHandle(t));
    q = start("server");
    CHECK(WaitForSingleObject(e, 20000) == WAIT_OBJECT_0);
    NO_PIPE(serve(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, 1), ERROR_ACCESS_DENIED);
    CHECK(TerminateProcess(q, 5) && WaitForSingleObject(q, 5000) == WAIT_OBJECT_0);
    CHECK((s = serve(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE, 1)) != INVALID_HANDLE_VALUE);
    puts("all checks passed");
    return 0;
}
