/* Copies of sockets, times that are up, and what would block. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int failed;
#define CHECK(x) do { SetLastError(0); if (!(x)) { failed++; printf("line %d: %s (error %lu)\n", __LINE__, #x, GetLastError()); } } while (0)

static SOCKET copy(SOCKET s) {
    WSAPROTOCOL_INFOW w;
    memset(&w, 0xff, sizeof w);
    CHECK(!WSADuplicateSocketW(s, GetCurrentProcessId(), &w));
    CHECK(w.iAddressFamily == AF_INET && w.iSocketType == SOCK_STREAM && w.iProtocol == IPPROTO_TCP && w.iMaxSockAddr == 16 && !w.szProtocol[255]);
    SOCKET d = WSASocketW(FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, FROM_PROTOCOL_INFO, &w, 0, WSA_FLAG_OVERLAPPED);
    CHECK(d != INVALID_SOCKET && d != s);
    CHECK(WSASocketW(AF_INET, SOCK_STREAM, 0, &w, 0, 0) == INVALID_SOCKET && WSAGetLastError() == WSAEINVAL); /* one time only */
    return d;
}
static DWORD WINAPI late(void *p) { Sleep(50); send((SOCKET)p, "late", 4, 0); return 0; }

static void scatter(void) {
    SOCKET s = socket(AF_INET,SOCK_DGRAM,0);
    struct sockaddr_in addr = {.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    int len = sizeof addr;
    CHECK(!bind(s,(struct sockaddr *)&addr,len) && !getsockname(s,(struct sockaddr *)&addr,&len));
    char src[40], dst[40] = {0};
    WSABUF out[40], in[40];
    for (int i=0;i<40;i++) {
        src[i] = 'A'+i;
        out[i] = (WSABUF){1,src+i};
        in[i] = (WSABUF){1,dst+i};
    }
    DWORD n = 0, flags = 0;
    CHECK(!WSASendTo(s,out,40,&n,0,(struct sockaddr *)&addr,len,NULL,NULL) && n==40);
    CHECK(!WSARecvFrom(s,in,40,&n,&flags,NULL,NULL,NULL,NULL) && n==40 && !memcmp(src,dst,40));
    CHECK(sendto(s,src,40,0,(struct sockaddr *)&addr,len)==40);
    CHECK(WSARecv(s,in,39,&n,&flags,NULL,NULL)==SOCKET_ERROR && WSAGetLastError()==WSAEMSGSIZE);
    closesocket(s);
}
int main(void) {
    WSADATA d;
    CHECK(!WSAStartup(MAKEWORD(2, 2), &d));
    scatter();
    SOCKET l = socket(AF_INET, SOCK_STREAM, 0), s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int n = sizeof a;
    CHECK(!bind(l, (struct sockaddr *)&a, n) && !listen(l, 4) && !getsockname(l, (struct sockaddr *)&a, &n));
    /* Programs keep tables by handle: a socket's is a multiple of four, and small. */
    CHECK(!(l & 3) && l < 0x400000 && !(s & 3) && s < 0x400000);

    u_long on = 1, off = 0;
    CHECK(!ioctlsocket(l, FIONBIO, &on));
    CHECK(accept(l, NULL, NULL) == INVALID_SOCKET && WSAGetLastError() == WSAEWOULDBLOCK);
    CHECK(!ioctlsocket(l, FIONBIO, &off));
    CHECK(!connect(s, (struct sockaddr *)&a, sizeof a));
    SOCKET t = accept(l, NULL, NULL);
    CHECK(t != INVALID_SOCKET && !ioctlsocket(t, FIONBIO, &off));

    /* The copy goes on after the first is closed. */
    SOCKET u = copy(t);
    char b[16];
    CHECK(!closesocket(t) && send(u, "copy", 4, 0) == 4 && recv(s, b, 16, 0) == 4 && !memcmp(b, "copy", 4));
    CHECK(recv(t, b, 16, 0) == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK);

    DWORD ms = 60, got = 0;
    n = sizeof got;
    CHECK(!setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof ms) && !getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&got, &n) && got == 60);
    ULONGLONG at = GetTickCount64();
    CHECK(recv(s, b, 16, 0) == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT);
    CHECK(recvfrom(s, b, 16, 0, NULL, NULL) == SOCKET_ERROR && WSAGetLastError() == WSAETIMEDOUT);
    CHECK(GetTickCount64() - at >= 100);
    CHECK(!ioctlsocket(s, FIONBIO, &on) && recv(s, b, 16, 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK);
    ms = 0;
    CHECK(!ioctlsocket(s, FIONBIO, &off) && !setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char *)&ms, sizeof ms));
    HANDLE h = CreateThread(NULL, 0, late, (void *)u, 0, NULL);
    CHECK(recv(s, b, 16, 0) == 4 && !memcmp(b, "late", 4));
    WaitForSingleObject(h, INFINITE);

    WSAPROTOCOL_INFOW w;
    CHECK(WSADuplicateSocketW(INVALID_SOCKET, GetCurrentProcessId(), &w) == WSAENOTSOCK && WSAGetLastError() == WSAENOTSOCK);
    CHECK(CloseHandle((HANDLE)u) && recv(s, b, 16, 0) == 0);
    CHECK(!closesocket(s) && !closesocket(l) && closesocket(l) == SOCKET_ERROR && WSAGetLastError() == WSAENOTSOCK);
    WSACleanup();
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
