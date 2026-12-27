#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
#include <windows.h>
#include <wincrypt.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL %s (line %d, err=%lu)\n", msg, __LINE__, (unsigned long)GetLastError()); return 1; } } while (0)

typedef LONG (*attach_count_fn)(void);
typedef LONG (NTAPI *rtl_get_ver_fn)(OSVERSIONINFOW *);
typedef LONG (NTAPI *nt_qif_fn)(HANDLE, void *, void *, ULONG, ULONG);
typedef LONG (NTAPI *nt_qvif_fn)(HANDLE, void *, void *, ULONG, ULONG);
typedef LONG (NTAPI *nt_qdf_fn)(HANDLE, HANDLE, void *, void *, void *, void *, ULONG, ULONG, BOOLEAN, void *, BOOLEAN);
typedef LONG (NTAPI *nt_qsi_fn)(ULONG, void *, ULONG, ULONG *);
typedef LONG (NTAPI *nt_qip_fn)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef LONG (NTAPI *rtl_add_grow_fn)(void **, PRUNTIME_FUNCTION, DWORD, DWORD, ULONG_PTR, ULONG_PTR);
typedef void (NTAPI *rtl_grow_fn)(void *, DWORD);
typedef void (NTAPI *rtl_del_grow_fn)(void *);
typedef PVOID (WINAPI *va2_fn)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, void *, ULONG);
typedef HRESULT (WINAPI *path_skip_fn)(PCWSTR, PCWSTR *);
typedef HRESULT (WINAPI *path_comb_fn)(PWSTR, size_t, PCWSTR, PCWSTR, ULONG);

static volatile LONG g_guard_hits = 0;
static volatile ULONG_PTR g_guard_addr = 0;
static volatile LONG g_veh300_hits = 0;
static volatile LONG g_apc_sum = 0;
static volatile LONG g_work_done = 0;
static volatile LONG g_wait_cb_hits = 0;
static HANDLE g_wait_done_ev = NULL;

static LONG CALLBACK guard_veh(PEXCEPTION_POINTERS ep) {
    if (ep->ExceptionRecord->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION &&
        ep->ExceptionRecord->NumberParameters >= 2 &&
        ep->ExceptionRecord->ExceptionInformation[1] == g_guard_addr) {
        InterlockedIncrement(&g_guard_hits);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG CALLBACK noop_veh(PEXCEPTION_POINTERS ep) {
    (void)ep;
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG CALLBACK last_veh(PEXCEPTION_POINTERS ep) {
    if (ep->ExceptionRecord->ExceptionCode == 0xE0000300u) {
        InterlockedIncrement(&g_veh300_hits);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static VOID CALLBACK apc_proc(ULONG_PTR param) {
    InterlockedAdd(&g_apc_sum, (LONG)param);
}

static DWORD WINAPI work_item_proc(LPVOID param) {
    HANDLE ev = (HANDLE)param;
    InterlockedIncrement(&g_work_done);
    SetEvent(ev);
    return 0;
}

static VOID CALLBACK reg_wait_cb(PVOID param, BOOLEAN timed_out) {
    (void)param;
    if (!timed_out) InterlockedIncrement(&g_wait_cb_hits);
    SetEvent(g_wait_done_ev);
}

typedef struct { HANDLE th; HANDLE ready; } ApcTarget;
static DWORD WINAPI apc_sender(LPVOID p) {
    ApcTarget *t = (ApcTarget *)p;
    WaitForSingleObject(t->ready, 5000);
    Sleep(10);
    QueueUserAPC(apc_proc, t->th, 30);
    return 0;
}

typedef struct { SOCKET srv; HANDLE ready; } TcpSrv;
static DWORD WINAPI tcp_peer_thread(LPVOID p) {
    TcpSrv *s = (TcpSrv *)p;
    SetEvent(s->ready);
    SOCKET c = accept(s->srv, NULL, NULL);
    if (c != INVALID_SOCKET) {
        Sleep(15);
        send(c, "hello", 5, 0);
        closesocket(c);
    }
    return 0;
}

/* Exercise the startup contracts used by programs that replace their stack. */
static volatile LONG startup_apc;
static VOID CALLBACK init_apc(ULONG_PTR n) { startup_apc = (LONG)n; }
static DWORD WINAPI after_apc(void *unused) { (void)unused; return startup_apc; }
static int startup(void) {
    BYTE *teb = (BYTE *)NtCurrentTeb();
    BYTE *pp = *(BYTE **)(*(BYTE **)(teb + 0x60) + 0x20);
    CHECK(*(HANDLE *)(pp + 0x28) == GetStdHandle(STD_OUTPUT_HANDLE), "PEB stdout");
    WCHAR *dir = *(WCHAR **)(pp + 0x40);
    WORD bytes = *(WORD *)(pp + 0x38);
    CHECK(dir && bytes >= 6 && dir[bytes/2 - 1] == L'\\', "PEB current directory");
    HANDLE th = CreateThread(NULL, 0, after_apc, NULL, CREATE_SUSPENDED, NULL);
    DWORD code;
    CHECK(th && QueueUserAPC(init_apc, th, 73) && ResumeThread(th) == 1, "early APC");
    CHECK(WaitForSingleObject(th, 2000) == 0 && GetExitCodeThread(th, &code) && code == 73, "APC before entry");
    CloseHandle(th);
    BYTE *base = VirtualAlloc(NULL, 65536, MEM_RESERVE, PAGE_NOACCESS), *hi = base + 65536;
    CHECK(base && VirtualAlloc(hi - 16384, 12288, MEM_COMMIT, PAGE_READWRITE|PAGE_GUARD), "stack guards");
    CHECK(VirtualAlloc(hi - 4096, 4096, MEM_COMMIT, PAGE_READWRITE), "stack commit");
    BYTE *volatile *dealloc = (BYTE **)(teb + 0x1478), *volatile *top = (BYTE **)(teb + 8), *volatile *limit = (BYTE **)(teb + 16);
    BYTE *old = *dealloc, *old_top = *top, *old_limit = *limit;
    *dealloc = base; *top = hi; *limit = hi - 4096;
    for (int i = 2; i <= 10; i++) ((volatile BYTE *)hi)[-4096*i] = (BYTE)i;
    *dealloc = old; *top = old_top; *limit = old_limit;
    CHECK(hi[-40960] == 10 && VirtualFree(base, 0, MEM_RELEASE), "stack growth");
    return 0;
}

int main(void) {
    if (startup()) return 1;
    /* 1. Re-entrant LoadLibrary inside DllMain must attach DLL exactly once. */
    HMODULE dll = LoadLibraryW(L"runtimes_dll.dll");
    CHECK(dll != NULL, "LoadLibrary runtimes_dll.dll");
    attach_count_fn ac = (attach_count_fn)(void *)GetProcAddress(dll, "runtimes_dll_attach_count");
    CHECK(ac && ac() == 1, "DllMain attached exactly once");
    FreeLibrary(dll);

    /* 2. RtlGetVersion with uninitialized stack struct must not smash stack. */
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    CHECK(ntdll != NULL, "GetModuleHandle ntdll");
    rtl_get_ver_fn pRtlGetVersion = (rtl_get_ver_fn)(void *)GetProcAddress(ntdll, "RtlGetVersion");
    CHECK(pRtlGetVersion != NULL, "RtlGetVersion");
    {
        struct { OSVERSIONINFOW v; DWORD canary; } box;
        box.v.dwOSVersionInfoSize = 0x12345678u; /* intentionally garbage like libuv */
        box.canary = 0xDEADBEEFu;
        CHECK(pRtlGetVersion(&box.v) == 0, "RtlGetVersion status");
        CHECK(box.v.dwMajorVersion >= 10, "RtlGetVersion major");
        CHECK(box.canary == 0xDEADBEEFu, "RtlGetVersion no stack overflow");
    }

    /* 3. Growable function tables (V8 JIT unwind registration). */
    rtl_add_grow_fn pAddGrow = (rtl_add_grow_fn)(void *)GetProcAddress(ntdll, "RtlAddGrowableFunctionTable");
    rtl_grow_fn pGrow = (rtl_grow_fn)(void *)GetProcAddress(ntdll, "RtlGrowFunctionTable");
    rtl_del_grow_fn pDelGrow = (rtl_del_grow_fn)(void *)GetProcAddress(ntdll, "RtlDeleteGrowableFunctionTable");
    CHECK(pAddGrow && pGrow && pDelGrow, "GrowableFunctionTable procs");
    {
        RUNTIME_FUNCTION rf[2] = {{0x100, 0x200, 0x300}, {0x200, 0x300, 0x320}};
        void *gt = NULL;
        ULONG_PTR base = 0x7000000000ULL;
        CHECK(pAddGrow(&gt, rf, 0, 2, base, base + 0x1000) == 0 && gt != NULL, "RtlAddGrowableFunctionTable");
        DWORD64 out_base = 0;
        CHECK(RtlLookupFunctionEntry(base + 0x120, &out_base, NULL) == NULL, "growable empty before grow");
        pGrow(gt, 2);
        PRUNTIME_FUNCTION found = RtlLookupFunctionEntry(base + 0x250, &out_base, NULL);
        CHECK(found == &rf[1] && out_base == base, "growable lookup after grow");
        pDelGrow(gt);
        CHECK(RtlLookupFunctionEntry(base + 0x250, &out_base, NULL) == NULL, "growable gone after delete");
    }

    /* 4. Dynamic VEH (> 256 handlers). */
    {
        PVOID hs[300];
        for (int i = 0; i < 299; i++) {
            hs[i] = AddVectoredExceptionHandler(0, noop_veh);
            CHECK(hs[i] != NULL, "VEH add > 256");
        }
        hs[299] = AddVectoredExceptionHandler(0, last_veh);
        CHECK(hs[299] != NULL, "VEH add 300th");
        RaiseException(0xE0000300u, 0, 0, NULL);
        CHECK(g_veh300_hits == 1, "300th VEH ran");
        for (int i = 0; i < 300; i++) CHECK(RemoveVectoredExceptionHandler(hs[i]) != 0, "VEH remove");
    }

    /* 5. PAGE_GUARD one-shot guard page + exact-address VirtualAlloc + VirtualAlloc2 alignment. */
    {
        PVOID vh = AddVectoredExceptionHandler(1, guard_veh);
        CHECK(vh != NULL, "guard VEH");
        unsigned char *pg = (unsigned char *)VirtualAlloc(NULL, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD);
        CHECK(pg != NULL, "VirtualAlloc PAGE_GUARD");
        MEMORY_BASIC_INFORMATION mbi;
        CHECK(VirtualQuery(pg, &mbi, sizeof mbi) == sizeof mbi, "VirtualQuery guard before");
        CHECK((mbi.Protect & PAGE_GUARD) != 0, "PAGE_GUARD reported before fault");
        g_guard_addr = (ULONG_PTR)pg;
        pg[0] = 0x5A;
        CHECK(g_guard_hits == 1 && pg[0] == 0x5A, "PAGE_GUARD fired once and completed write");
        pg[1] = 0xA5;
        CHECK(g_guard_hits == 1 && pg[1] == 0xA5, "PAGE_GUARD cleared after first fault");
        CHECK(VirtualQuery(pg, &mbi, sizeof mbi) == sizeof mbi && (mbi.Protect & PAGE_GUARD) == 0, "PAGE_GUARD cleared in VirtualQuery");
        CHECK(VirtualFree(pg, 0, MEM_RELEASE), "VirtualFree guard");
        RemoveVectoredExceptionHandler(vh);

        /* V8 probe-free-reserve aligned exact address pattern */
        for (int iter = 0; iter < 5; iter++) {
            void *probe = VirtualAlloc(NULL, 0x70000, MEM_RESERVE, PAGE_NOACCESS);
            CHECK(probe != NULL, "probe VirtualAlloc");
            ULONG_PTR aligned = ((ULONG_PTR)probe + 0x3ffffULL) & ~0x3ffffULL;
            CHECK(VirtualFree(probe, 0, MEM_RELEASE), "probe VirtualFree");
            void *exact = VirtualAlloc((void *)aligned, 0x40000, MEM_RESERVE, PAGE_NOACCESS);
            CHECK(exact == (void *)aligned, "exact aligned VirtualAlloc after VirtualFree");
            CHECK(VirtualFree(exact, 0, MEM_RELEASE), "exact VirtualFree");
        }

        /* VirtualAlloc2 with 256 KB alignment requirement */
        HMODULE kb = GetModuleHandleA("kernelbase.dll");
        va2_fn pVA2 = kb ? (va2_fn)(void *)GetProcAddress(kb, "VirtualAlloc2") : NULL;
        CHECK(pVA2 != NULL, "VirtualAlloc2 proc");
        struct { PVOID lo, hi; SIZE_T align; } req = {NULL, NULL, 0x40000};
        struct { DWORD64 type; PVOID ptr; } ext = {1, &req};
        void *a2 = pVA2(GetCurrentProcess(), NULL, 0x40000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE, &ext, 1);
        CHECK(a2 != NULL && (((ULONG_PTR)a2) & 0x3ffffULL) == 0, "VirtualAlloc2 256KB aligned");
        CHECK(VirtualFree(a2, 0, MEM_RELEASE), "VirtualAlloc2 free");
    }

    /* 6. APCs (QueueUserAPC + alertable SleepEx + WaitForSingleObjectEx), QueueUserWorkItem, RegisterWaitForSingleObject, timer precision. */
    {
        CHECK(QueueUserAPC(apc_proc, GetCurrentThread(), 12) != 0, "QueueUserAPC self");
        CHECK(SleepEx(5000, TRUE) == WAIT_IO_COMPLETION, "SleepEx alertable returns WAIT_IO_COMPLETION");
        CHECK(g_apc_sum == 12, "APC self ran");

        HANDLE self_dup = NULL;
        CHECK(DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &self_dup, 0, FALSE, DUPLICATE_SAME_ACCESS), "dup self thread");
        HANDLE ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        ApcTarget at = {self_dup, ready};
        HANDLE sender = CreateThread(NULL, 0, apc_sender, &at, 0, NULL);
        SetEvent(ready);
        CHECK(WaitForSingleObjectEx(ev, 5000, TRUE) == WAIT_IO_COMPLETION, "WaitForSingleObjectEx alertable");
        CHECK(g_apc_sum == 42, "cross-thread APC ran");
        WaitForSingleObject(sender, 5000);
        CloseHandle(sender);
        HANDLE rd, wr;
        CHECK(CreatePipe(&rd, &wr, NULL, 0), "create APC pipe");
        sender = CreateThread(NULL, 0, apc_sender, &at, 0, NULL);
        CHECK(WaitForSingleObjectEx(rd, 2000, TRUE) == WAIT_IO_COMPLETION, "APC interrupts file poll");
        WaitForSingleObject(sender, 5000);
        CloseHandle(sender); CloseHandle(rd); CloseHandle(wr);
        HANDLE named = CreateEventW(NULL, TRUE, FALSE, L"Local\\PicoSoftApcTest");
        sender = CreateThread(NULL, 0, apc_sender, &at, 0, NULL);
        CHECK(WaitForMultipleObjectsEx(1, &named, TRUE, 2000, TRUE) == WAIT_IO_COMPLETION, "APC interrupts named wait-all");
        WaitForSingleObject(sender, 5000);
        CloseHandle(sender); CloseHandle(named); CloseHandle(ready); CloseHandle(self_dup);
        CHECK(QueueUserAPC(apc_proc, GetCurrentThread(), 1), "message APC");
        CHECK(MsgWaitForMultipleObjectsEx(0, NULL, 0, 0, MWMO_ALERTABLE) == WAIT_IO_COMPLETION, "message APC ran");
        CHECK(g_apc_sum == 103, "multiple APCs ran");

        /* QueueUserWorkItem */
        ResetEvent(ev);
        CHECK(QueueUserWorkItem(work_item_proc, ev, 0), "QueueUserWorkItem");
        CHECK(WaitForSingleObject(ev, 5000) == WAIT_OBJECT_0 && g_work_done == 1, "work item ran");

        /* RegisterWaitForSingleObject + UnregisterWaitEx */
        ResetEvent(ev);
        g_wait_done_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        HANDLE rw = NULL;
        CHECK(RegisterWaitForSingleObject(&rw, ev, reg_wait_cb, NULL, 5000, WT_EXECUTEONLYONCE) && rw, "RegisterWaitForSingleObject");
        SetEvent(ev);
        CHECK(WaitForSingleObject(g_wait_done_ev, 5000) == WAIT_OBJECT_0 && g_wait_cb_hits == 1, "registered wait fired");
        CHECK(UnregisterWaitEx(rw, INVALID_HANDLE_VALUE), "UnregisterWaitEx");
        CloseHandle(g_wait_done_ev);
        CloseHandle(ev);

        /* Timer precision (no ~75ms macOS coalescing stall) */
        ULONGLONG t0 = GetTickCount64();
        Sleep(30);
        ULONGLONG dt = GetTickCount64() - t0;
        CHECK(dt >= 25 && dt < 90, "Sleep(30) precision");
    }

    /* 7. Sockets: SetHandleInformation, WSAID_TRANSMITFILE, WSAStringToAddressW, 0-byte WSARecv, shutdown after peer close. */
    {
        WSADATA wd;
        CHECK(WSAStartup(MAKEWORD(2, 2), &wd) == 0, "WSAStartup");
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(s != INVALID_SOCKET, "socket");
        DWORD hf = 0;
        CHECK(SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0), "SetHandleInformation on socket");
        CHECK(GetHandleInformation((HANDLE)s, &hf) && hf == 0, "GetHandleInformation on socket");
        GUID guid_tf = WSAID_TRANSMITFILE;
        void *pTF = NULL;
        DWORD br = 0;
        CHECK(WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &guid_tf, sizeof guid_tf, &pTF, sizeof pTF, &br, NULL, NULL) == 0 && pTF != NULL, "WSAID_TRANSMITFILE");
        /* shutdown on never-connected socket must still fail with WSAENOTCONN */
        SOCKET s_unconn = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        CHECK(s_unconn != INVALID_SOCKET, "socket unconnected");
        CHECK(shutdown(s_unconn, SD_BOTH) == SOCKET_ERROR && WSAGetLastError() == WSAENOTCONN, "shutdown unconnected -> WSAENOTCONN");
        closesocket(s_unconn);

        /* WSAStringToAddressW + WSAAddressToStringW */
        struct sockaddr_in sa;
        int salen = sizeof sa;
        CHECK(WSAStringToAddressW(L"127.0.0.1:8080", AF_INET, NULL, (struct sockaddr *)&sa, &salen) == 0, "WSAStringToAddressW");
        CHECK(ntohs(sa.sin_port) == 8080, "WSAStringToAddressW port");
        WCHAR sbuf[64];
        DWORD sbuflen = 64;
        CHECK(WSAAddressToStringW((struct sockaddr *)&sa, sizeof sa, NULL, sbuf, &sbuflen) == 0, "WSAAddressToStringW");
        CHECK(wcscmp(sbuf, L"127.0.0.1:8080") == 0, "WSAAddressToStringW match");

        struct sockaddr_in6 v6 = {0};
        int v6len = sizeof v6;
        CHECK(WSAStringToAddressW(L"[fe80::1%3]:99", AF_INET6, NULL, (struct sockaddr *)&v6, &v6len) == 0, "scoped IPv6 parse");
        sbuflen = sizeof sbuf / sizeof *sbuf;
        CHECK(WSAAddressToStringW((struct sockaddr *)&v6, v6len, NULL, sbuf, &sbuflen) == 0 &&
              !wcscmp(sbuf, L"[fe80::1%3]:99"), "scoped IPv6 format");
        CHECK(WSAAddressToStringW(NULL, 16, NULL, sbuf, &sbuflen) == SOCKET_ERROR && WSAGetLastError() == WSAEFAULT, "null address");

        /* 0-byte overlapped TCP WSARecv + shutdown after peer close */
        struct sockaddr_in bind_sa = {0};
        bind_sa.sin_family = AF_INET;
        bind_sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        CHECK(bind(s, (struct sockaddr *)&bind_sa, sizeof bind_sa) == 0, "bind");
        CHECK(listen(s, 4) == 0, "listen");
        int blen = sizeof bind_sa;
        CHECK(getsockname(s, (struct sockaddr *)&bind_sa, &blen) == 0, "getsockname");

        HANDLE srv_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        TcpSrv ts = {s, srv_ready};
        HANDLE st = CreateThread(NULL, 0, tcp_peer_thread, &ts, 0, NULL);
        WaitForSingleObject(srv_ready, 5000);

        SOCKET cli = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
        CHECK(connect(cli, (struct sockaddr *)&bind_sa, sizeof bind_sa) == 0, "connect");
        WSAOVERLAPPED ov = {0};
        ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        WSABUF zb = {0, NULL};
        DWORD flags = 0, got = 0;
        int rc = WSARecv(cli, &zb, 1, &got, &flags, &ov, NULL);
        CHECK(rc == 0 || WSAGetLastError() == WSA_IO_PENDING, "0-byte WSARecv pending");
        CHECK(WSAGetOverlappedResult(cli, &ov, &got, TRUE, &flags) && got == 0, "0-byte WSARecv completed cleanly");
        char rbuf[16] = {0};
        int rn = recv(cli, rbuf, sizeof rbuf, 0);
        CHECK(rn == 5 && memcmp(rbuf, "hello", 5) == 0, "recv after 0-byte WSARecv");
        /* Read EOF so peer is closed, then shutdown(SD_BOTH) must succeed (0, not WSAENOTCONN) */
        CHECK(recv(cli, rbuf, sizeof rbuf, 0) == 0, "recv EOF");
        CHECK(shutdown(cli, SD_BOTH) == 0, "shutdown after peer close returns 0");
        CloseHandle(ov.hEvent);
        closesocket(cli);
        WaitForSingleObject(st, 5000);
        CloseHandle(st); CloseHandle(srv_ready);
        closesocket(s);
        WSACleanup();
    }

    /* 8. Anonymous pipe NamedPipeHandleState + NTDLL file/dir/volume/system/process queries. */
    {
        HANDLE pr = NULL, pw = NULL;
        CHECK(CreatePipe(&pr, &pw, NULL, 0), "CreatePipe");
        DWORD mode = PIPE_READMODE_BYTE | PIPE_WAIT;
        CHECK(SetNamedPipeHandleState(pw, &mode, NULL, NULL), "SetNamedPipeHandleState on anon pipe");
        DWORD st_mode = 99, inst = 0;
        CHECK(GetNamedPipeHandleStateA(pw, &st_mode, &inst, NULL, NULL, NULL, 0) && inst == 1, "GetNamedPipeHandleStateA on anon pipe");
        CloseHandle(pr); CloseHandle(pw);

        nt_qif_fn pQIF = (nt_qif_fn)(void *)GetProcAddress(ntdll, "NtQueryInformationFile");
        nt_qvif_fn pQVIF = (nt_qvif_fn)(void *)GetProcAddress(ntdll, "NtQueryVolumeInformationFile");
        nt_qdf_fn pQDF = (nt_qdf_fn)(void *)GetProcAddress(ntdll, "NtQueryDirectoryFile");
        nt_qsi_fn pQSI = (nt_qsi_fn)(void *)GetProcAddress(ntdll, "NtQuerySystemInformation");
        nt_qip_fn pQIP = (nt_qip_fn)(void *)GetProcAddress(ntdll, "NtQueryInformationProcess");
        CHECK(pQIF && pQVIF && pQDF && pQSI && pQIP, "NTDLL query procs");

        HANDLE dh = CreateFileW(L".", FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        CHECK(dh != INVALID_HANDLE_VALUE, "open current dir");
        ULONG_PTR iosb[2] = {0};
        unsigned char allbuf[256] = {0};
        LONG nts = pQIF(dh, iosb, allbuf, sizeof allbuf, 18); /* FileAllInformation */
        CHECK(nts == 0 || nts == (LONG)0x80000005u, "NtQueryInformationFile FileAllInformation");
        DWORD acc = 0;
        CHECK(pQIF(dh, iosb, &acc, sizeof acc, 8) == 0 && (acc & 1) != 0, "NtQueryInformationFile FileAccessInformation");
        unsigned char volbuf[64] = {0};
        CHECK(pQVIF(dh, iosb, volbuf, sizeof volbuf, 4) == 0, "NtQueryVolumeInformationFile device");
        unsigned char dirbuf[4096] = {0};
        CHECK(pQDF(dh, NULL, NULL, NULL, iosb, dirbuf, sizeof dirbuf, 3, FALSE, NULL, TRUE) == 0 && iosb[1] > 0, "NtQueryDirectoryFile");
        CloseHandle(dh);

        unsigned char sysbuf[64] = {0};
        ULONG retl = 0;
        CHECK(pQSI(0, sysbuf, sizeof sysbuf, &retl) == 0 && retl == 64, "NtQuerySystemInformation basic");
        unsigned char pbi[48] = {0};
        CHECK(pQIP(GetCurrentProcess(), 0, pbi, sizeof pbi, &retl) == 0 && retl == 48, "NtQueryInformationProcess basic");
    }

    /* 9. CertOpenStore(COLLECTION), CertAddStoreToCollection, CertGetEnhancedKeyUsage, PathCch, SList, _set_fmode. */
    {
        HCERTSTORE col = CertOpenStore(CERT_STORE_PROV_COLLECTION, 0, 0, 0, NULL);
        HCERTSTORE root = CertOpenSystemStoreW(0, L"ROOT");
        CHECK(col && root, "CertOpenStore COLLECTION + ROOT");
        CHECK(CertAddStoreToCollection(col, root, 0, 0), "CertAddStoreToCollection");
        PCCERT_CONTEXT cc = CertEnumCertificatesInStore(col, NULL);
        if (cc) {
            DWORD sz = 0;
            BOOL ok = CertGetEnhancedKeyUsage(cc, 0, NULL, &sz);
            CHECK(ok && sz == sizeof(CERT_ENHKEY_USAGE) && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND, "CertGetEnhancedKeyUsage flags=0 size");
            CERT_ENHKEY_USAGE eku = {0};
            ok = CertGetEnhancedKeyUsage(cc, 0, &eku, &sz);
            CHECK(ok && eku.cUsageIdentifier == 0 && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND, "CertGetEnhancedKeyUsage flags=0 empty");
            sz = 99;
            ok = CertGetEnhancedKeyUsage(cc, CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG, NULL, &sz);
            CHECK(!ok && sz == 0 && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND, "CertGetEnhancedKeyUsage EXT_ONLY CRYPT_E_NOT_FOUND");
            CertFreeCertificateContext(cc);
        }
        CHECK(CertEnumCRLsInStore(col, NULL) == NULL && GetLastError() == (DWORD)CRYPT_E_NOT_FOUND, "CertEnumCRLsInStore");
        CertCloseStore(root, 0);
        CertCloseStore(col, 0);

        HMODULE kp = LoadLibraryW(L"api-ms-win-core-path-l1-1-0.dll");
        CHECK(kp != NULL, "load core-path");
        path_skip_fn pSkip = (path_skip_fn)(void *)GetProcAddress(kp, "PathCchSkipRoot");
        path_comb_fn pComb = (path_comb_fn)(void *)GetProcAddress(kp, "PathCchCombineEx");
        CHECK(pSkip && pComb, "PathCch procs");
        PCWSTR end = NULL;
        CHECK(pSkip(L"C:\\foo\\bar", &end) == S_OK && wcscmp(end, L"foo\\bar") == 0, "PathCchSkipRoot");
        WCHAR pbuf[128] = L"C:\\dir\\sub";
        CHECK(pComb(pbuf, 128, pbuf, L"..\\file.txt", 0) == S_OK && wcscmp(pbuf, L"C:\\dir\\file.txt") == 0, "PathCchCombineEx in-place");
        FreeLibrary(kp);

        SLIST_HEADER hdr;
        InitializeSListHead(&hdr);
        SLIST_ENTRY e1 = {0}, e2 = {0};
        InterlockedPushEntrySList(&hdr, &e1);
        InterlockedPushEntrySList(&hdr, &e2);
        CHECK(QueryDepthSList(&hdr) == 2, "QueryDepthSList");
        CHECK(InterlockedPopEntrySList(&hdr) == &e2, "InterlockedPopEntrySList");
        CHECK(InterlockedFlushSList(&hdr) == &e1 && QueryDepthSList(&hdr) == 0, "InterlockedFlushSList");

        CHECK(_set_fmode(_O_BINARY) == 0, "_set_fmode");
        int fm = 0;
        CHECK(_get_fmode(&fm) == 0 && fm == _O_BINARY, "_get_fmode");
    }

    puts("runtimes ok");
    return 0;
}
