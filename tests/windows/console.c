/* Regressions for console program APIs: file/time/drive/streams, NT native calls,
 * APCs and ReadFileEx/WriteFileEx, handle/mapping inheritance, Toolhelp32,
 * security/AccessCheck, normaliz IDN, WSAEventSelect, InitSecurityInterface, and CRT. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winternl.h>
#include <tlhelp32.h>
#include <aclapi.h>
#include <oleauto.h>
#include <wincrypt.h>
#define SECURITY_WIN32
#include <security.h>
#include <io.h>
#include <fcntl.h>
#include <errno.h>
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "console.c:%d FAILED: %s (gle=%lu errno=%d)\n", __LINE__, #x, GetLastError(), errno); return 1; } } while (0)

typedef NTSTATUS (NTAPI *FnNtQueryVolumeInformationFile)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, ULONG);
typedef NTSTATUS (NTAPI *FnNtReadFile)(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, PLARGE_INTEGER, PULONG);
typedef NTSTATUS (NTAPI *FnNtWriteFile)(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, PLARGE_INTEGER, PULONG);
typedef NTSTATUS (NTAPI *FnNtQueryDirectoryFile)(HANDLE, HANDLE, PVOID, PVOID, PIO_STATUS_BLOCK, PVOID, ULONG, ULONG, BOOLEAN, PUNICODE_STRING, BOOLEAN);
typedef NTSTATUS (NTAPI *FnNtQueryObject)(HANDLE, ULONG, PVOID, ULONG, PULONG);
typedef NTSTATUS (NTAPI *FnNtCreateEvent)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, ULONG, BOOLEAN);
typedef NTSTATUS (NTAPI *FnNtSetEvent)(HANDLE, PLONG);
typedef NTSTATUS (NTAPI *FnNtWaitForSingleObject)(HANDLE, BOOLEAN, PLARGE_INTEGER);
typedef NTSTATUS (NTAPI *FnNtClose)(HANDLE);
typedef int (WINAPI *FnIdn)(DWORD, LPCWSTR, int, LPWSTR, int);
typedef wchar_t **(__cdecl *FnWpgmptr)(void);

static volatile int g_apc_hits = 0;
static volatile DWORD g_io_bytes = 0, g_io_err = 999;

static VOID CALLBACK my_apc(ULONG_PTR p) { g_apc_hits += (int)p; }
static VOID CALLBACK my_io_cb(DWORD err, DWORD bytes, LPOVERLAPPED ov) {
    (void)ov;
    g_io_err = err;
    g_io_bytes = bytes;
}

static int child_mode(const char *arg) {
    HANDLE hmap = (HANDLE)(uintptr_t)strtoull(arg, NULL, 16);
    char *p = (char *)MapViewOfFile(hmap, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
    if (!p) return 21;
    if (strcmp(p, "parent-payload") != 0) return 22;
    strcpy(p, "child-ack");
    UnmapViewOfFile(p);
    CloseHandle(hmap);
    return 0;
}

static int native_helpers(HMODULE nt) {
    typedef NTSTATUS (NTAPI *AddAce)(PACL, ULONG, ACCESS_MASK, PSID);
    typedef BOOLEAN (NTAPI *FreeAce)(PACL, void **);
    typedef NTSTATUS (NTAPI *SidText)(PUNICODE_STRING, PSID, BOOLEAN);
    typedef NTSTATUS (NTAPI *OpenKey)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);
    typedef NTSTATUS (NTAPI *CreateKey)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, ULONG, PUNICODE_STRING, ULONG, PULONG);
    typedef NTSTATUS (NTAPI *QueryKey)(HANDLE, PUNICODE_STRING, ULONG, void *, ULONG, PULONG);
    AddAce add = (AddAce)(void *)GetProcAddress(nt, "RtlAddAccessAllowedAce");
    FreeAce first = (FreeAce)(void *)GetProcAddress(nt, "RtlFirstFreeAce");
    SidText text = (SidText)(void *)GetProcAddress(nt, "RtlConvertSidToUnicodeString");
    OpenKey open_key = (OpenKey)(void *)GetProcAddress(nt, "NtOpenKey");
    CreateKey create = (CreateKey)(void *)GetProcAddress(nt, "NtCreateKey");
    QueryKey query = (QueryKey)(void *)GetProcAddress(nt, "NtQueryValueKey");
    CHECK(add && first && text && open_key && create && query);
    SID sid = {.Revision=1, .SubAuthorityCount=1, .IdentifierAuthority={{0,0,0,0,0,1}}};
    WCHAR buf[20]; UNICODE_STRING u = {0, sizeof buf, buf};
    CHECK(!text(&u, &sid, FALSE) && u.Length == 14 && !wcscmp(buf, L"S-1-1-0"));
    BYTE space[32] = {2,0,28}; ACL *acl = (ACL *)space; void *end = NULL;
    CHECK(first(acl,&end) && end == space + 8);
    CHECK(!add(acl,2,GENERIC_READ,&sid) && acl->AceCount == 1 && first(acl,&end) && !end);
    CHECK(add(acl,2,GENERIC_WRITE,&sid) != 0 && acl->AceCount == 1 && !space[28]);
    space[10] = 0xff;
    CHECK(!first(acl,&end));
    WCHAR machine[] = L"\\Registry\\Machine", path[] = L"Software\\PicoSoftTest", name[] = L"number";
    u = (UNICODE_STRING){sizeof machine-2,sizeof machine,machine};
    OBJECT_ATTRIBUTES oa = {.Length = sizeof oa, .ObjectName = &u, .Attributes = OBJ_CASE_INSENSITIVE};
    HANDLE root, key; ULONG n, out[4] = {0}; DWORD value = 71;
    CHECK(!open_key(&root, KEY_READ, &oa));
    oa.RootDirectory = root; u = (UNICODE_STRING){sizeof path-2,sizeof path,path};
    CHECK(!create(&key, KEY_ALL_ACCESS, &oa, 0, NULL, 0, &n));
    CHECK(!RegSetValueExW((HKEY)key, name, 0, REG_DWORD, (BYTE *)&value, sizeof value));
    u = (UNICODE_STRING){sizeof name-2,sizeof name,name};
    CHECK(query(key,&u,2,NULL,0,&n) != 0 && n == 16);
    CHECK(!query(key,&u,2,out,sizeof out,&n) && out[1]==REG_DWORD && out[2]==4 && out[3]==71);
    CloseHandle(key); CloseHandle(root);
    HANDLE r,w;
    CHECK(CreatePipe(&r,&w,NULL,0));
    CHECK(!GetNumberOfConsoleInputEvents(r,&value) && GetLastError() == ERROR_INVALID_HANDLE);
    CHECK(!DuplicateHandle(GetCurrentProcess(), w, GetCurrentProcess(), NULL, 0, FALSE, DUPLICATE_SAME_ACCESS));
    CloseHandle(w); CHECK(!ReadFile(r,buf,1,&value,NULL) && GetLastError()==ERROR_BROKEN_PIPE); CloseHandle(r);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--child-map")) return child_mode(argv[2]);

    /* 1. File API ANSI/OEM toggle */
    CHECK(AreFileApisANSI() == TRUE);
    SetFileApisToOEM();
    CHECK(AreFileApisANSI() == FALSE);
    SetFileApisToANSI();
    CHECK(AreFileApisANSI() == TRUE);

    /* 2. CompareFileTime + FileTimeToDosDateTime / DosDateTimeToFileTime */
    FILETIME ft1 = {0, 0}, ft2 = {0, 0};
    SYSTEMTIME st = {2026, 12, 0, 27, 14, 30, 22, 0};
    CHECK(SystemTimeToFileTime(&st, &ft1));
    WORD ddate = 0, dtime = 0;
    CHECK(FileTimeToDosDateTime(&ft1, &ddate, &dtime));
    CHECK(DosDateTimeToFileTime(ddate, dtime, &ft2));
    CHECK(CompareFileTime(&ft1, &ft2) == 0);
    ft2.dwLowDateTime += 1000;
    CHECK(CompareFileTime(&ft1, &ft2) == -1);
    CHECK(CompareFileTime(&ft2, &ft1) == 1);
    FILETIME early = {0, 0};
    CHECK(!FileTimeToDosDateTime(&early, &ddate, &dtime));

    /* 3. Disk / Drives / QueryDosDevice / CharUpper / CharPrevExA */
    DWORD spc = 0, bps = 0, fcl = 0, tcl = 0;
    CHECK(GetDiskFreeSpaceW(L"C:\\", &spc, &bps, &fcl, &tcl));
    CHECK(spc > 0 && bps == 512 && tcl > 0);
    WCHAR drives[32] = {0};
    DWORD dlen = GetLogicalDriveStringsW(32, drives);
    CHECK(dlen == 8 && !wcscmp(drives, L"C:\\") && !wcscmp(drives + 4, L"Z:\\"));
    WCHAR dosdev[128] = {0};
    CHECK(QueryDosDeviceW(L"C:", dosdev, 128) > 0 && wcsstr(dosdev, L"HarddiskVolume") != NULL);
    CHECK(GetLargePageMinimum() == 0);

    WCHAR ubuf[16] = L"abC1";
    CHECK(CharUpperW(ubuf) == ubuf && !wcscmp(ubuf, L"ABC1"));
    CHECK((uintptr_t)CharUpperW((LPWSTR)(uintptr_t)'z') == 'Z');
    const char *utf8 = "a\xC3\xBC""b";
    CHECK(CharPrevExA(65001, utf8, utf8 + 3, 0) == utf8 + 1);

    /* 4. VariantCopy + SysAllocStringByteLen */
    VARIANT v1, v2;
    VariantInit(&v1); VariantInit(&v2);
    v1.vt = VT_BSTR;
    v1.bstrVal = SysAllocString(L"hello-bstr");
    CHECK(v1.bstrVal != NULL);
    CHECK(VariantCopy(&v2, &v1) == S_OK);
    CHECK(v2.vt == VT_BSTR && v2.bstrVal != v1.bstrVal && !wcscmp(v2.bstrVal, L"hello-bstr"));
    VariantClear(&v1);
    CHECK(!wcscmp(v2.bstrVal, L"hello-bstr"));
    VariantClear(&v2);
    BSTR bb = SysAllocStringByteLen("12345", 5);
    CHECK(bb && SysStringByteLen(bb) == 5);
    SysFreeString(bb);

    /* 5. NT native calls: NtWriteFile, NtReadFile, NtQueryVolumeInformationFile, NtQueryDirectoryFile, NtQueryObject, NtCreateEvent */
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    CHECK(ntdll != NULL && !native_helpers(ntdll));
    FnNtQueryVolumeInformationFile pNtQVol = (FnNtQueryVolumeInformationFile)(void *)GetProcAddress(ntdll, "NtQueryVolumeInformationFile");
    FnNtReadFile pNtRead = (FnNtReadFile)(void *)GetProcAddress(ntdll, "NtReadFile");
    FnNtWriteFile pNtWrite = (FnNtWriteFile)(void *)GetProcAddress(ntdll, "NtWriteFile");
    FnNtQueryDirectoryFile pNtQDir = (FnNtQueryDirectoryFile)(void *)GetProcAddress(ntdll, "NtQueryDirectoryFile");
    FnNtQueryObject pNtQObj = (FnNtQueryObject)(void *)GetProcAddress(ntdll, "NtQueryObject");
    FnNtCreateEvent pNtCrEv = (FnNtCreateEvent)(void *)GetProcAddress(ntdll, "NtCreateEvent");
    FnNtSetEvent pNtSetEv = (FnNtSetEvent)(void *)GetProcAddress(ntdll, "NtSetEvent");
    FnNtWaitForSingleObject pNtWait = (FnNtWaitForSingleObject)(void *)GetProcAddress(ntdll, "NtWaitForSingleObject");
    FnNtClose pNtClose = (FnNtClose)(void *)GetProcAddress(ntdll, "NtClose");
    CHECK(pNtQVol && pNtRead && pNtWrite && pNtQDir && pNtQObj && pNtCrEv && pNtSetEv && pNtWait && pNtClose);

    HANDLE hf = CreateFileW(L"console_nt.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(hf != INVALID_HANDLE_VALUE);
    IO_STATUS_BLOCK iosb = {0};
    LARGE_INTEGER off0 = {.QuadPart = 0};
    const char *msg = "nt-io-payload";
    CHECK(pNtWrite(hf, NULL, NULL, NULL, &iosb, (PVOID)msg, (ULONG)strlen(msg), &off0, NULL) == 0);
    CHECK(iosb.Information == strlen(msg));
    char rbuf[32] = {0};
    CHECK(pNtRead(hf, NULL, NULL, NULL, &iosb, rbuf, sizeof rbuf, &off0, NULL) == 0);
    CHECK(iosb.Information == strlen(msg) && !strcmp(rbuf, msg));
    LARGE_INTEGER off_eof = {.QuadPart = 100};
    CHECK((ULONG)pNtRead(hf, NULL, NULL, NULL, &iosb, rbuf, sizeof rbuf, &off_eof, NULL) == 0xC0000011u);

    DWORD devinfo[2] = {0, 0};
    CHECK(pNtQVol(hf, &iosb, devinfo, sizeof devinfo, 4) == 0);
    CHECK(devinfo[0] == 7); /* FILE_DEVICE_DISK */

    BYTE objbuf[512] = {0};
    ULONG retlen = 0;
    CHECK(pNtQObj(hf, 2, objbuf, sizeof objbuf, &retlen) == 0);
    UNICODE_STRING *tname = (UNICODE_STRING *)objbuf;
    CHECK(tname->Length == 8 && !wcsncmp(tname->Buffer, L"File", 4));

    /* FindFirstStreamW / MoveFileWithProgressW / GetCompressedFileSizeW */
    WIN32_FIND_STREAM_DATA sdata;
    HANDLE hs = FindFirstStreamW(L"console_nt.tmp", FindStreamInfoStandard, &sdata, 0);
    CHECK(hs != INVALID_HANDLE_VALUE && sdata.StreamSize.QuadPart == (LONGLONG)strlen(msg));
    CHECK(!FindNextStreamW(hs, &sdata) && GetLastError() == ERROR_HANDLE_EOF);
    FindClose(hs);
    CHECK(GetCompressedFileSizeW(L"console_nt.tmp", NULL) == strlen(msg));

    /* ReadFileEx / WriteFileEx + QueueUserAPC + alertable SleepEx */
    OVERLAPPED ov = {0};
    ov.Offset = 0;
    g_io_err = 999; g_io_bytes = 0;
    char exbuf[32] = {0};
    CHECK(ReadFileEx(hf, exbuf, (DWORD)strlen(msg), &ov, my_io_cb));
    CHECK(QueueUserAPC(my_apc, GetCurrentThread(), 7));
    CHECK(SleepEx(10, TRUE) == WAIT_IO_COMPLETION);
    CHECK(g_io_err == 0 && g_io_bytes == strlen(msg) && !memcmp(exbuf, msg, strlen(msg)));
    CHECK(g_apc_hits == 7);
    CloseHandle(hf);

    CHECK(MoveFileWithProgressW(L"console_nt.tmp", L"console_nt2.tmp", NULL, NULL, MOVEFILE_REPLACE_EXISTING));
    DeleteFileW(L"console_nt2.tmp");

    /* NtCreateEvent + NtSetEvent + NtWaitForSingleObject + NtClose */
    HANDLE ntev = NULL;
    CHECK(pNtCrEv(&ntev, EVENT_ALL_ACCESS, NULL, 0, FALSE) == 0 && ntev != NULL);
    LARGE_INTEGER zto = {.QuadPart = 0};
    CHECK((ULONG)pNtWait(ntev, FALSE, &zto) == 258u); /* STATUS_TIMEOUT */
    CHECK(pNtSetEv(ntev, NULL) == 0);
    CHECK(pNtWait(ntev, FALSE, &zto) == 0);
    CHECK(pNtClose(ntev) == 0);

    /* NtQueryDirectoryFile */
    HANDLE hdir = CreateFileW(L".", FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    CHECK(hdir != INVALID_HANDLE_VALUE);
    BYTE dirbuf[1024];
    CHECK(pNtQDir(hdir, NULL, NULL, NULL, &iosb, dirbuf, sizeof dirbuf, 12 /* FileNamesInformation */, TRUE, NULL, TRUE) == 0);
    CHECK(iosb.Information > 12);
    CloseHandle(hdir);

    /* 6. Toolhelp32 Process32First/Next + Module32FirstW/NextW + GetLogicalProcessorInformationEx */
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS | TH32CS_SNAPMODULE, 0);
    CHECK(snap != INVALID_HANDLE_VALUE);
    PROCESSENTRY32 pe = {.dwSize = sizeof pe};
    CHECK(Process32First(snap, &pe) && pe.th32ProcessID == GetCurrentProcessId());
    MODULEENTRY32W me = {.dwSize = sizeof me};
    CHECK(Module32FirstW(snap, &me) && me.hModule != NULL);
    CloseHandle(snap);

    DWORD lpilen = 0;
    CHECK(!GetLogicalProcessorInformationEx(RelationGroup, NULL, &lpilen) && GetLastError() == ERROR_INSUFFICIENT_BUFFER && lpilen >= 80);
    BYTE *lpibuf = (BYTE *)malloc(lpilen);
    CHECK(GetLogicalProcessorInformationEx(RelationGroup, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)lpibuf, &lpilen));
    free(lpibuf);

    /* 7. Inherited FileMapping handle across CreateProcess */
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE hmap = CreateFileMappingA(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, 4096, NULL);
    CHECK(hmap != NULL);
    char *mp = (char *)MapViewOfFile(hmap, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    CHECK(mp != NULL);
    strcpy(mp, "parent-payload");
    char exe[MAX_PATH], cmd[MAX_PATH + 64];
    GetModuleFileNameA(NULL, exe, sizeof exe);
    snprintf(cmd, sizeof cmd, "\"%s\" --child-map %llx", exe, (unsigned long long)(uintptr_t)hmap);
    STARTUPINFOA si = {.cb = sizeof si};
    PROCESS_INFORMATION pi = {0};
    CHECK(CreateProcessA(exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi));
    CHECK(WaitForSingleObject(pi.hProcess, 10000) == WAIT_OBJECT_0);
    DWORD ecode = 99;
    CHECK(GetExitCodeProcess(pi.hProcess, &ecode) && ecode == 0);
    CHECK(strcmp(mp, "child-ack") == 0);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    UnmapViewOfFile(mp); CloseHandle(hmap);

    /* 8. Security: GetFileSecurityW + DuplicateToken + AccessCheck + GetNamedSecurityInfoW */
    HANDLE hsec = CreateFileW(L"console_sec.tmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(hsec != INVALID_HANDLE_VALUE);
    CloseHandle(hsec);
    DWORD sdneed = 0;
    CHECK(!GetFileSecurityW(L"console_sec.tmp", OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, NULL, 0, &sdneed) && sdneed > 0);
    BYTE *sdbuf = (BYTE *)malloc(sdneed);
    CHECK(GetFileSecurityW(L"console_sec.tmp", OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, sdbuf, sdneed, &sdneed));
    HANDLE tok = NULL, itok = NULL;
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &tok));
    CHECK(DuplicateToken(tok, SecurityImpersonation, &itok));
    GENERIC_MAPPING gm = {FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    PRIVILEGE_SET ps = {0};
    DWORD pslen = sizeof ps, granted = 0;
    BOOL allowed = FALSE;
    CHECK(AccessCheck(sdbuf, itok, FILE_GENERIC_READ, &gm, &ps, &pslen, &granted, &allowed));
    CHECK(allowed == TRUE);
    CloseHandle(itok); CloseHandle(tok); free(sdbuf);
    PSID own_sid = NULL; PSECURITY_DESCRIPTOR nsd = NULL;
    CHECK(GetNamedSecurityInfoW(L"console_sec.tmp", SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &own_sid, NULL, NULL, NULL, &nsd) == ERROR_SUCCESS);
    CHECK(own_sid != NULL && nsd != NULL);
    LocalFree(nsd);
    DeleteFileW(L"console_sec.tmp");

    /* 9. normaliz.dll IdnToAscii / IdnToUnicode */
    HMODULE hnorm = LoadLibraryW(L"normaliz.dll");
    CHECK(hnorm != NULL);
    FnIdn pToAscii = (FnIdn)(void *)GetProcAddress(hnorm, "IdnToAscii");
    FnIdn pToUni = (FnIdn)(void *)GetProcAddress(hnorm, "IdnToUnicode");
    CHECK(pToAscii && pToUni);
    WCHAR uni_in[] = { 'm', 0x00FC, 'n', 'c', 'h', 'e', 'n', '.', 'd', 'e', 0 };
    WCHAR asc_out[64] = {0}, uni_out[64] = {0};
    int alen = pToAscii(0, uni_in, -1, asc_out, 64);
    CHECK(alen > 0 && !wcscmp(asc_out, L"xn--mnchen-3ya.de"));
    int ulen = pToUni(0, asc_out, -1, uni_out, 64);
    CHECK(ulen > 0 && !wcscmp(uni_out, uni_in));

    /* 10. WSAEventSelect + WSAEnumNetworkEvents + InitSecurityInterfaceA */
    WSADATA wd;
    CHECK(WSAStartup(MAKEWORD(2, 2), &wd) == 0);
    SOCKET ls = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sin = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    CHECK(bind(ls, (struct sockaddr *)&sin, sizeof sin) == 0 && listen(ls, 1) == 0);
    int slen = sizeof sin;
    getsockname(ls, (struct sockaddr *)&sin, &slen);
    WSAEVENT ev = WSACreateEvent();
    CHECK(WSAEventSelect(ls, ev, FD_ACCEPT) == 0);
    SOCKET cs = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(connect(cs, (struct sockaddr *)&sin, sizeof sin) == 0);
    CHECK(QueueUserAPC(my_apc, GetCurrentThread(), 3));
    CHECK(WSAWaitForMultipleEvents(1, &ev, FALSE, 5000, TRUE) == WSA_WAIT_IO_COMPLETION);
    CHECK(g_apc_hits == 10);
    CHECK(WSAWaitForMultipleEvents(1, &ev, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0);
    WSANETWORKEVENTS ne = {0};
    CHECK(WSAEnumNetworkEvents(ls, ev, &ne) == 0 && (ne.lNetworkEvents & FD_ACCEPT));
    SOCKET as = accept(ls, NULL, NULL);
    CHECK(as != INVALID_SOCKET);
    closesocket(as); closesocket(cs); closesocket(ls); WSACloseEvent(ev);
    WSACleanup();

    PSecurityFunctionTableA sft = InitSecurityInterfaceA();
    CHECK(sft != NULL && sft->AcquireCredentialsHandleA != NULL && sft->InitializeSecurityContextA != NULL);

    /* 11. CRT: _fmode binary, live _environ sync, _wrmdir -> GetLastError != 0, _findfirst64i32, _mktemp, _byteswap_ushort */
    _fmode = _O_BINARY;
    int bfd = _open("console_bin.tmp", _O_WRONLY | _O_CREAT | _O_TRUNC, 0600);
    CHECK(bfd >= 0 && _write(bfd, "a\nb\n", 4) == 4 && _close(bfd) == 0);
    FILE *bf = fopen("console_bin.tmp", "rb");
    CHECK(bf != NULL);
    char bbuf[8] = {0};
    CHECK(fread(bbuf, 1, 8, bf) == 4 && !memcmp(bbuf, "a\nb\n", 4));
    fclose(bf);
    struct _finddata64i32_t fdta;
    intptr_t fh = _findfirst64i32("console_bin.*", &fdta);
    CHECK(fh != -1 && !strcmp(fdta.name, "console_bin.tmp") && fdta.size == 4);
    CHECK(_findclose(fh) == 0);
    DeleteFileW(L"console_bin.tmp");

    CHECK(_putenv("PS_TEST_LIVE_ENV=hello123") == 0);
    int found_env = 0;
    for (char **e = _environ; e && *e; e++) if (!strcmp(*e, "PS_TEST_LIVE_ENV=hello123")) found_env = 1;
    CHECK(found_env);
    CHECK(_putenv("PS_TEST_LIVE_ENV=") == 0);
    found_env = 0;
    for (char **e = _environ; e && *e; e++) if (!strncmp(*e, "PS_TEST_LIVE_ENV=", 17)) found_env = 1;
    CHECK(!found_env);

    SetLastError(0);
    CHECK(_wrmdir(L"console_nonexistent_dir_xyz") == -1);
    CHECK(GetLastError() != 0);

    char tmpl[32] = "pstmp_XXXXXX";
    CHECK(_mktemp(tmpl) == tmpl && strcmp(tmpl, "pstmp_XXXXXX") != 0);
    CHECK(_byteswap_ushort(0x1234) == 0x3412);

    HMODULE hucrt = GetModuleHandleW(L"msvcrt.dll");
    if (!hucrt) hucrt = LoadLibraryW(L"api-ms-win-crt-runtime-l1-1-0.dll");
    FnWpgmptr pWpgm = (FnWpgmptr)(void *)GetProcAddress(hucrt, "__p__wpgmptr");
    if (pWpgm) {
        wchar_t **wp = pWpgm();
        CHECK(wp && *wp && ((*wp)[1] == L':'));
    }

    puts("console ok");
    return 0;
}
