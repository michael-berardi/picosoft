/* WinHTTP against a server in this program: status callbacks, streaming, uploads, cancelling, time limits and refusals. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed;
#define CHECK(e) do { if (!(e)) { printf("FAIL %s:%d %s (error %lu)\n", __FILE__, __LINE__, #e, GetLastError()); failed++; } } while (0)
#define FAILS(e, code) do { SetLastError(0); CHECK(!(e)); CHECK(GetLastError() == (code)); } while (0)

/* ---- the server ---- */
static HANDLE go_on, over;                                  /* go_on: the client has what was sent so far; over: the test ends */
static INTERNET_PORT port;
static void say(SOCKET s, const char *t) { send(s, t, (int)strlen(t), 0); }
static DWORD WINAPI answer(void *p) {
    SOCKET s = (SOCKET)p;
    static const char end[] = "\r\n\r\n";
    char *b = calloc(1, 400000), *body = NULL, method[16] = "", path[256] = "", out[2048], sent[64];
    int n = 0, k, want = 0;
    while (!body && (k = recv(s, b + n, 300000 - n, 0)) > 0) { n += k; body = strstr(b, end); }
    if (!body) goto done;
    *body = 0;
    body += 4;
    char *l = strstr(b, "Content-Length: ");
    if (l) want = atoi(l + 16);
    sscanf(b, "%15s %255s", method, path);
    if (!strcmp(path, "/early")) { say(s, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok"); goto done; }
    while (n - (body - b) < want && (k = recv(s, b + n, 390000 - n, 0)) > 0) n += k;
    if (!strcmp(path, "/seen")) { /* the request's head as the body */
        snprintf(out, sizeof out, "HTTP/1.1 200 Fine\r\nContent-Length: %d\r\nContent-Type: text/plain\r\nSet-Cookie: a=1\r\nSet-Cookie: b=2\r\n\r\n", (int)strlen(b));
        say(s, out);
        say(s, b);
    } else if (!strcmp(path, "/sum")) {
        unsigned sum = 0;
        for (int i = 0; i < want; i++) sum = sum * 31 + (unsigned char)body[i];
        snprintf(sent, sizeof sent, "%s %d %u", method, want, sum);
        snprintf(out, sizeof out, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n%s", (int)strlen(sent), sent);
        say(s, out);
    } else if (!strcmp(path, "/drip")) {
        say(s, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");
        WaitForSingleObject(go_on, 10000);
        say(s, "3\r\none\r\n");
        WaitForSingleObject(go_on, 10000);
        say(s, "3\r\ntwo\r\n0\r\n\r\n");
    } else if (!strcmp(path, "/silent")) WaitForSingleObject(over, 60000);
    else if (!strcmp(path, "/short")) say(s, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n12345");
    else if (!strcmp(path, "/cut")) say(s, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\n12345\r\n");
    else if (!strcmp(path, "/see")) say(s, "HTTP/1.1 303 See Other\r\nLocation: /seen\r\nContent-Length: 0\r\n\r\n");
    else say(s, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
done:
    shutdown(s, SD_SEND);
    while (recv(s, b, 1000, 0) > 0) {}
    closesocket(s);
    free(b);
    return 0;
}
static DWORD WINAPI serve(void *p) { for (SOCKET s; (s = accept((SOCKET)p, NULL, NULL)) != INVALID_SOCKET;) CloseHandle(CreateThread(NULL, 0, answer, (void *)s, 0, NULL)); return 0; }

/* ---- without callbacks ---- */
static int slurp(HINTERNET r, char *out, int room) { /* the whole body, or -1 */
    int n = 0;
    for (DWORD k;; n += (int)k) { if (!WinHttpReadData(r, out + n, (DWORD)(room - n - 1), &k)) return -1; if (!k) break; }
    out[n] = 0;
    return n;
}
static HINTERNET ask(HINTERNET c, const wchar_t *verb, const wchar_t *path) { HINTERNET r = WinHttpOpenRequest(c, verb, path, NULL, NULL, NULL, 0); CHECK(r); return r; }
static BOOL go(HINTERNET r) { return WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL); }
static void waiting(HINTERNET s, HINTERNET c) {
    static char b[4096];
    wchar_t w[512];
    DWORD n, v, i;
    HINTERNET r = ask(c, L"GET", L"/seen");
    FAILS(WinHttpReceiveResponse(r, NULL), ERROR_WINHTTP_INCORRECT_HANDLE_STATE);
    FAILS(WinHttpReadData(r, b, 1, &n), ERROR_WINHTTP_INCORRECT_HANDLE_STATE);
    FAILS(WinHttpReceiveResponse(c, NULL), ERROR_WINHTTP_INCORRECT_HANDLE_TYPE);
    CHECK(WinHttpAddRequestHeaders(r, L"X-One: 1\r\nX-Two: 2", (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD));
    CHECK(WinHttpAddRequestHeaders(r, L"X-One: 3", (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE));
    CHECK(WinHttpAddRequestHeaders(r, L"X-Two: 4", (DWORD)-1, WINHTTP_ADDREQ_FLAG_COALESCE_WITH_COMMA));
    FAILS(WinHttpAddRequestHeaders(r, L"X-One: 5", (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD_IF_NEW), ERROR_WINHTTP_HEADER_ALREADY_EXISTS);
    CHECK(WinHttpSetCredentials(r, WINHTTP_AUTH_TARGET_SERVER, WINHTTP_AUTH_SCHEME_BASIC, L"me", L"pw", NULL));
    CHECK(go(r));
    n = sizeof v;
    CHECK(WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &v, &n, NULL) && v == 200);
    n = sizeof w;
    CHECK(WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_TEXT, NULL, w, &n, NULL) && !wcscmp(w, L"Fine") && n == 8);
    n = 2;
    FAILS(WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_TYPE, NULL, w, &n, NULL), ERROR_INSUFFICIENT_BUFFER);
    CHECK(n == 22);
    i = 0; n = sizeof w;
    CHECK(WinHttpQueryHeaders(r, WINHTTP_QUERY_SET_COOKIE, NULL, w, &n, &i) && !wcscmp(w, L"a=1") && i == 1);
    n = sizeof w;
    CHECK(WinHttpQueryHeaders(r, WINHTTP_QUERY_SET_COOKIE, NULL, w, &n, &i) && !wcscmp(w, L"b=2") && i == 2);
    n = sizeof w;
    FAILS(WinHttpQueryHeaders(r, WINHTTP_QUERY_SET_COOKIE, NULL, w, &n, &i), ERROR_WINHTTP_HEADER_NOT_FOUND);
    n = sizeof w;
    CHECK(WinHttpQueryHeaders(r, WINHTTP_QUERY_RAW_HEADERS, NULL, w, &n, NULL) && !wcscmp(w, L"HTTP/1.1 200 Fine") && !wcsncmp(w + 18, L"Content-Length: ", 16) && w[n / 2 - 1] == 0);
    CHECK(slurp(r, b, sizeof b) > 0);
    CHECK(!strncmp(b, "GET /seen HTTP/1.1\r\n", 20) && strstr(b, "User-Agent: http test"));
    CHECK(strstr(b, "X-One: 3") && !strstr(b, "X-One: 1") && strstr(b, "X-Two: 2, 4") && strstr(b, "Authorization: Basic bWU6cHc="));
    CHECK(!strstr(b, "Accept:") && !strstr(b, "Content-Type:") && !strstr(b, "Expect:"));
    CHECK(WinHttpCloseHandle(r));
    FAILS(WinHttpCloseHandle(r), ERROR_INVALID_HANDLE);

    r = ask(c, L"PUT", L"/see"); /* 303: GET from there on */
    CHECK(WinHttpSendRequest(r, NULL, 0, "body", 4, 4, 0) && WinHttpReceiveResponse(r, NULL) && slurp(r, b, sizeof b) > 0 && !strncmp(b, "GET /seen ", 10));
    WinHttpCloseHandle(r);
    r = ask(c, L"GET", L"/see");
    v = WINHTTP_DISABLE_REDIRECTS;
    CHECK(WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &v, sizeof v) && go(r));
    n = sizeof w;
    CHECK(WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, NULL, w, &n, NULL) && !wcscmp(w, L"/seen"));
    WinHttpCloseHandle(r);

    r = ask(c, L"GET", L"/short"); /* ends early, which its length tells */
    CHECK(go(r) && slurp(r, b, sizeof b) == 5);
    WinHttpCloseHandle(r);
    r = ask(c, L"GET", L"/cut"); /* and here nothing else would */
    CHECK(go(r) && slurp(r, b, sizeof b) == -1 && GetLastError() == ERROR_WINHTTP_CONNECTION_ERROR);
    WinHttpCloseHandle(r);

    r = ask(c, L"GET", L"/silent");
    CHECK(WinHttpSetTimeouts(r, 0, 5000, 5000, 300));
    ULONGLONG t = GetTickCount64();
    CHECK(WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0));
    FAILS(WinHttpReceiveResponse(r, NULL), ERROR_WINHTTP_TIMEOUT);
    t = GetTickCount64() - t;
    CHECK(t >= 250 && t < 5000);
    v = 1;
    FAILS(WinHttpSetOption(r, 9999, &v, sizeof v), ERROR_WINHTTP_INVALID_OPTION);
    v = SECURITY_FLAG_IGNORE_UNKNOWN_CA;
    FAILS(WinHttpSetOption(r, WINHTTP_OPTION_SECURITY_FLAGS, &v, sizeof v), ERROR_ACCESS_DENIED); /* PicoSoft always checks certificates */
    WinHttpCloseHandle(r);

    r = ask(c, L"POST", L"/sum");
    CHECK(WinHttpSendRequest(r, NULL, 0, "ab", 2, 4, 0));
    FAILS(WinHttpWriteData(r, "cde", 3, &n), ERROR_INVALID_PARAMETER); /* more than was announced */
    CHECK(WinHttpWriteData(r, "cd", 2, &n) && n == 2 && WinHttpReceiveResponse(r, NULL) && slurp(r, b, sizeof b) > 0 && !strcmp(b, "POST 4 2987074"));
    WinHttpCloseHandle(r);

    wchar_t via[64]; /* this server as a proxy: it is asked for a whole address, but not for what is left out */
    swprintf(via, 64, L"http=127.0.0.1:%d", port);
    WINHTTP_PROXY_INFO px = {WINHTTP_ACCESS_TYPE_NAMED_PROXY, via, (wchar_t *)L"*.direct.invalid;127.*"};
    CHECK(WinHttpSetOption(s, WINHTTP_OPTION_PROXY, &px, sizeof px));
    HINTERNET far_ = WinHttpConnect(s, L"some.invalid", 80, 0), near_ = WinHttpConnect(s, L"127.0.0.1", port, 0);
    r = ask(far_, L"GET", L"/x");
    n = sizeof v;
    CHECK(go(r) && WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &v, &n, NULL) && v == 404);
    WinHttpCloseHandle(r);
    r = ask(near_, L"GET", L"/seen");
    CHECK(go(r) && slurp(r, b, sizeof b) > 0 && !strncmp(b, "GET /seen ", 10));
    WinHttpCloseHandle(r);
    WinHttpCloseHandle(near_);
    WinHttpCloseHandle(far_);
}

/* ---- with callbacks ---- */
typedef struct { HANDLE ready, closed; DWORD seen, got, error, thread; DWORD_PTR which; int after; } Told;
static volatile LONG made, gone;
static void CALLBACK told(HINTERNET h, DWORD_PTR of, DWORD what, void *info, DWORD n) {
    Told *t = (Told *)of;
    if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CREATED) { CHECK(n == sizeof(HINTERNET) && *(HINTERNET *)info); InterlockedIncrement(&made); return; }
    if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) { CHECK(*(HINTERNET *)info == h); InterlockedIncrement(&gone); if (t) SetEvent(t->closed); return; }
    if (!t) return;
    if (WaitForSingleObject(t->closed, 0) == WAIT_OBJECT_0) t->after++;
    t->seen |= what;
    switch (what) {
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: t->error = ((WINHTTP_ASYNC_RESULT *)info)->dwError; t->which = ((WINHTTP_ASYNC_RESULT *)info)->dwResult; break;
    case WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE: case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE: CHECK(n == 4); t->got = *(DWORD *)info; break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: t->got = n; break;
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: break;
    default: return;
    }
    t->thread = GetCurrentThreadId();
    SetEvent(t->ready);
}
static Told *told_new(void) { Told *t = calloc(1, sizeof *t); t->ready = CreateEventW(NULL, FALSE, FALSE, NULL); t->closed = CreateEventW(NULL, TRUE, FALSE, NULL); return t; }
static BOOL done(BOOL begun, Told *t, DWORD what) { return begun && WaitForSingleObject(t->ready, 10000) == WAIT_OBJECT_0 && !t->error && t->seen & what; }
static HINTERNET ask_told(HINTERNET c, const wchar_t *verb, const wchar_t *path, Told *t) {
    HINTERNET r = ask(c, verb, path);
    CHECK(WinHttpSetOption(r, WINHTTP_OPTION_CONTEXT_VALUE, &t, sizeof t));
    return r;
}
static void close_told(HINTERNET r, Told *t) { CHECK(WinHttpCloseHandle(r)); CHECK(WaitForSingleObject(t->closed, 5000) == WAIT_OBJECT_0); CHECK(!t->after); CloseHandle(t->ready); CloseHandle(t->closed); free(t); }
static void called_back(HINTERNET c) {
    static char part[100000], b[256];
    Told *t = told_new();
    HINTERNET r = ask_told(c, L"POST", L"/sum", t);
    unsigned sum = 0;
    for (int i = 0; i < 300000; i++) sum = sum * 31 + (unsigned char)(i % 100000 % 251);
    for (int i = 0; i < 100000; i++) part[i] = (char)(i % 251);
    CHECK(done(WinHttpSendRequest(r, NULL, 0, NULL, 0, 300000, (DWORD_PTR)t), t, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE));
    CHECK(t->thread != GetCurrentThreadId());
    CHECK(t->seen & WINHTTP_CALLBACK_STATUS_CONNECTED_TO_SERVER && t->seen & WINHTTP_CALLBACK_STATUS_SENDING_REQUEST);
    for (int i = 0; i < 3; i++) { CHECK(done(WinHttpWriteData(r, part, sizeof part, NULL), t, WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE)); CHECK(t->got == sizeof part); }
    CHECK(done(WinHttpReceiveResponse(r, NULL), t, WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE));
    CHECK(done(WinHttpReadData(r, b, sizeof b - 1, NULL), t, WINHTTP_CALLBACK_STATUS_READ_COMPLETE));
    char want[64];
    sprintf(want, "POST 300000 %u", sum);
    CHECK(t->got == strlen(want) && !memcmp(b, want, t->got));
    CHECK(done(WinHttpReadData(r, b, sizeof b - 1, NULL), t, WINHTTP_CALLBACK_STATUS_READ_COMPLETE) && t->got == 0);
    close_told(r, t);

    t = told_new(); /* the head, and then each part, before the server goes on */
    r = ask_told(c, L"GET", L"/drip", t);
    CHECK(done(WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0), t, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE));
    CHECK(done(WinHttpReceiveResponse(r, NULL), t, WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE));
    CHECK(WinHttpQueryDataAvailable(r, NULL));
    CHECK(WaitForSingleObject(t->ready, 100) == WAIT_TIMEOUT);
    FAILS(WinHttpQueryDataAvailable(r, NULL), ERROR_WINHTTP_INCORRECT_HANDLE_STATE); /* one at a time */
    for (int i = 0; i < 2; i++) {
        SetEvent(go_on);
        if (i) CHECK(WinHttpQueryDataAvailable(r, NULL));
        CHECK(done(TRUE, t, WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE) && t->got == 3);
        CHECK(done(WinHttpReadData(r, b, 3, NULL), t, WINHTTP_CALLBACK_STATUS_READ_COMPLETE) && t->got == 3 && !memcmp(b, i ? "two" : "one", 3));
    }
    CHECK(done(WinHttpQueryDataAvailable(r, NULL), t, WINHTTP_CALLBACK_STATUS_DATA_AVAILABLE) && t->got == 0);
    close_told(r, t);

    t = told_new(); /* closed while it waits */
    r = ask_told(c, L"GET", L"/silent", t);
    CHECK(done(WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0), t, WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE));
    CHECK(WinHttpReceiveResponse(r, NULL));
    CHECK(WaitForSingleObject(t->ready, 100) == WAIT_TIMEOUT);
    ULONGLONG at = GetTickCount64();
    CHECK(WinHttpCloseHandle(r));
    CHECK(WaitForSingleObject(t->closed, 5000) == WAIT_OBJECT_0 && GetTickCount64() - at < 900);
    CHECK(t->error == ERROR_WINHTTP_OPERATION_CANCELLED && t->which == API_RECEIVE_RESPONSE && !t->after);

    SOCKET s = socket(AF_INET, SOCK_STREAM, 0); /* a port that is free again */
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int n = sizeof a;
    CHECK(!bind(s, (void *)&a, n) && !getsockname(s, (void *)&a, &n) && !closesocket(s));
    HINTERNET session = WinHttpOpen(L"x", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC), nobody = WinHttpConnect(session, L"127.0.0.1", ntohs(a.sin_port), 0);
    t = told_new();
    r = ask_told(nobody, L"GET", L"/", t);
    CHECK(WinHttpSetStatusCallback(r, told, WINHTTP_CALLBACK_FLAG_REQUEST_ERROR | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == NULL);
    CHECK(WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0));
    CHECK(WaitForSingleObject(t->ready, 10000) == WAIT_OBJECT_0 && t->error == ERROR_WINHTTP_CANNOT_CONNECT && t->which == API_SEND_REQUEST);
    CHECK(t->seen == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR); /* and nothing that was not asked for */
    close_told(r, t);
    WinHttpCloseHandle(nobody);
    WinHttpCloseHandle(session);
}
/* Everything from inside the callback, with the end too. */
typedef struct { HANDLE closed; char b[64]; DWORD n; } Chain;
static void CALLBACK chain(HINTERNET h, DWORD_PTR of, DWORD what, void *info, DWORD n) {
    Chain *t = (Chain *)of;
    (void)info;
    switch (what) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: CHECK(WinHttpReceiveResponse(h, NULL)); break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: CHECK(WinHttpReadData(h, t->b, 1, NULL)); break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: t->n += n; CHECK(n ? WinHttpReadData(h, t->b + t->n, 1, NULL) : WinHttpCloseHandle(h)); break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: CHECK(!"no error"); WinHttpCloseHandle(h); break;
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(t->closed); break;
    }
}
static void chained(HINTERNET c) {
    static Chain t[8];
    HANDLE all[8];
    for (int i = 0; i < 8; i++) {
        all[i] = t[i].closed = CreateEventW(NULL, TRUE, FALSE, NULL);
        HINTERNET r = ask(c, L"GET", L"/early");
        CHECK(WinHttpSetStatusCallback(r, chain, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == told);
        CHECK(WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, (DWORD_PTR)&t[i]));
    }
    CHECK(WaitForMultipleObjects(8, all, TRUE, 20000) == WAIT_OBJECT_0);
    for (int i = 0; i < 8; i++) CHECK(t[i].n == 2 && !memcmp(t[i].b, "ok", 2));
}

/* ---- closed by one thread or callback while another call begins or runs ---- */
enum { ROUNDS = 400 };
typedef struct { HANDLE closed; volatile LONG closing, after, ends; HINTERNET shut; } Race;
static void CALLBACK racing(HINTERNET h, DWORD_PTR of, DWORD what, void *info, DWORD n) {
    Race *t = (Race *)of;
    (void)info; (void)n;
    if (!t) return;
    if (what == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) { InterlockedIncrement(&t->closing); SetEvent(t->closed); return; }
    if (t->closing) InterlockedIncrement(&t->after);
    if (what == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR || what == WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) InterlockedIncrement(&t->ends);
    if (what == WINHTTP_CALLBACK_STATUS_SENDING_REQUEST && t->shut == h) { t->shut = NULL; CHECK(WinHttpCloseHandle(h)); }
}
static HINTERNET volatile target;
static volatile LONG round_, shut_;
static DWORD WINAPI closer(void *p) {
    (void)p;
    for (LONG i = 1; i <= ROUNDS; i++) {
        while (round_ < i) YieldProcessor();
        for (volatile int k = 0; k < i % 50 * 40; k++) {}
        CHECK(WinHttpCloseHandle(target));
        InterlockedExchange(&shut_, i);
    }
    return 0;
}
static HINTERNET ask_race(HINTERNET c, Race *t) {
    HINTERNET r = ask(c, L"GET", L"/early");
    t->closed = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(WinHttpSetOption(r, WINHTTP_OPTION_CONTEXT_VALUE, &t, sizeof t));
    return r;
}
static void raced(void) {
    static Race t[ROUNDS], one;
    static BOOL sent[ROUNDS];
    HINTERNET s = WinHttpOpen(L"x", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0);
    CHECK(WinHttpSetStatusCallback(s, racing, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0) == NULL);
    HINTERNET c = WinHttpConnect(s, L"127.0.0.1", port, 0), r = ask_race(c, &one);
    one.shut = r; /* a call that waits, closed from its own callback */
    WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0);
    CHECK(WaitForSingleObject(one.closed, 5000) == WAIT_OBJECT_0 && one.closing == 1 && !one.after);
    FAILS(WinHttpCloseHandle(r), ERROR_INVALID_HANDLE);
    WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);

    s = WinHttpOpen(L"x", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC);
    CHECK(WinHttpSetStatusCallback(s, racing, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0) == NULL);
    c = WinHttpConnect(s, L"127.0.0.1", port, 0);
    HANDLE other = CreateThread(NULL, 0, closer, NULL, 0, NULL);
    int bad = 0, begun = 0;
    for (LONG i = 0; i < ROUNDS; i++) {
        target = ask_race(c, &t[i]);
        HINTERNET mine = target;
        InterlockedExchange(&round_, i + 1);
        SetLastError(0);
        sent[i] = WinHttpSendRequest(mine, L"X-One: 1\r\nX-Two: 2\r\nX-Three: 3", (DWORD)-1, NULL, 0, 0, 0);
        if (!sent[i] && GetLastError() != ERROR_INVALID_HANDLE) bad++;
        while (shut_ <= i) YieldProcessor();
        if (WaitForSingleObject(t[i].closed, 5000) != WAIT_OBJECT_0) bad++;
    }
    CHECK(WaitForSingleObject(other, 5000) == WAIT_OBJECT_0);
    CloseHandle(other);
    Sleep(200);
    for (int i = 0; i < ROUNDS; i++) { /* one end for each send that began, then the closing, then nothing */
        begun += sent[i];
        if (t[i].closing != 1 || t[i].after || t[i].ends != (sent[i] ? 1 : 0)) bad++;
        CloseHandle(t[i].closed);
    }
    CHECK(!bad);
    printf("raced: %d of %d sends began before the close, %d bad\n", begun, ROUNDS, bad);
    WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
}

int main(void) {
    WSADATA w;
    CHECK(!WSAStartup(MAKEWORD(2, 2), &w));
    go_on = CreateEventW(NULL, FALSE, FALSE, NULL);
    over = CreateEventW(NULL, TRUE, FALSE, NULL);
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int n = sizeof a;
    CHECK(!bind(s, (void *)&a, n) && !listen(s, 16) && !getsockname(s, (void *)&a, &n));
    port = ntohs(a.sin_port);
    CloseHandle(CreateThread(NULL, 0, serve, (void *)s, 0, NULL));

    HINTERNET h = WinHttpOpen(L"http test", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0), c = WinHttpConnect(h, L"127.0.0.1", port, 0);
    CHECK(h && c);
    waiting(h, c);
    WinHttpCloseHandle(c);
    WinHttpCloseHandle(h);

    h = WinHttpOpen(L"http test", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, WINHTTP_FLAG_ASYNC);
    CHECK(WinHttpSetStatusCallback(h, told, WINHTTP_CALLBACK_FLAG_ALL_NOTIFICATIONS, 0) == NULL);
    c = WinHttpConnect(h, L"127.0.0.1", port, 0);
    CHECK(made == 1);
    called_back(c);
    chained(c);
    CHECK(made == 12 && gone == 3 + 1);
    WinHttpCloseHandle(c);
    WinHttpCloseHandle(h);
    CHECK(gone == 6);
    CHECK(WinHttpSetStatusCallback(h, told, 0, 0) == WINHTTP_INVALID_STATUS_CALLBACK);
    raced();
    SetEvent(over);
    puts(failed ? "http: FAILED" : "http: ok");
    return failed != 0;
}
