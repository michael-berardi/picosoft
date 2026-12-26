/* Who runs the program: its token, SIDs, security descriptors, and the owner of what it makes. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <shlobj.h>
static int failed;
#define CHECK(x) do { SetLastError(0); if (!(x)) { printf("line %d: %s (error %lu)\n", __LINE__, #x, GetLastError()); failed++; } } while (0)
#define FAILS(x, e) do { SetLastError(0); if ((x) || GetLastError() != (e)) { printf("line %d: %s gave error %lu, not %lu\n", __LINE__, #x, GetLastError(), (DWORD)(e)); failed++; } } while (0)
static union { TOKEN_USER u; TOKEN_GROUPS g; TOKEN_OWNER o; TOKEN_PRIMARY_GROUP p; TOKEN_MANDATORY_LABEL l; TOKEN_PRIVILEGES v; BYTE b[1024]; } t, me;
static WCHAR *mine;

static DWORD number(HANDLE h, TOKEN_INFORMATION_CLASS k) { DWORD v = 99, n = 0; return GetTokenInformation(h, k, &v, sizeof v, &n) && n == 4 ? v : 99; }
static void token(void) {
    HANDLE h, no;
    DWORD n = 0, s = 0;
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &h));
    FAILS(GetTokenInformation(h, TokenUser, NULL, 0, &n), ERROR_INSUFFICIENT_BUFFER);
    CHECK(n > sizeof(TOKEN_USER) && n <= sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE);
    me.b[0] = 77;
    FAILS(GetTokenInformation(h, TokenUser, &me, n - 1, &n), ERROR_INSUFFICIENT_BUFFER);
    CHECK(me.b[0] == 77);
    CHECK(GetTokenInformation(h, TokenUser, &me, n, &n));
    CHECK(IsValidSid(me.u.User.Sid) && me.u.User.Attributes == 0 && n == sizeof(TOKEN_USER) + GetLengthSid(me.u.User.Sid));
    CHECK(ConvertSidToStringSidW(me.u.User.Sid, &mine) && !wcsncmp(mine, L"S-1-", 4));
    CHECK(GetTokenInformation(GetCurrentProcessToken(), TokenUser, &t, sizeof t, &n) && EqualSid(t.u.User.Sid, me.u.User.Sid));
    CHECK(GetTokenInformation(h, TokenOwner, &t, sizeof t, &n) && EqualSid(t.o.Owner, me.u.User.Sid));
    CHECK(GetTokenInformation(h, TokenPrimaryGroup, &t, sizeof t, &n) && IsValidSid(t.p.PrimaryGroup) && !EqualSid(t.p.PrimaryGroup, me.u.User.Sid));
    BYTE all[SECURITY_MAX_SID_SIZE], admins[SECURITY_MAX_SID_SIZE];
    BOOL in = FALSE, admin = TRUE, listed = FALSE;
    n = sizeof all; CHECK(CreateWellKnownSid(WinWorldSid, NULL, all, &n) && n == 12);
    n = sizeof admins; CHECK(CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, admins, &n) && n == 16);
    n = 4; FAILS(CreateWellKnownSid(WinWorldSid, NULL, all, &n), ERROR_INSUFFICIENT_BUFFER);
    CHECK(GetTokenInformation(h, TokenGroups, &t, sizeof t, &n) && t.g.GroupCount >= 3);
    for (DWORD i = 0; i < t.g.GroupCount; i++) { CHECK(IsValidSid(t.g.Groups[i].Sid)); in |= EqualSid(t.g.Groups[i].Sid, all); listed |= EqualSid(t.g.Groups[i].Sid, admins); }
    CHECK(in);
    CHECK(CheckTokenMembership(NULL, all, &in) && in);
    CHECK(CheckTokenMembership(NULL, admins, &admin) && admin == listed);
    CHECK(number(h, TokenElevation) == (DWORD)admin && IsUserAnAdmin() == admin); /* one answer everywhere */
    FAILS(CheckTokenMembership(h, all, &in), ERROR_NO_IMPERSONATION_TOKEN);
    CHECK(GetTokenInformation(h, TokenIntegrityLevel, &t, sizeof t, &n) && *GetSidSubAuthority(t.l.Label.Sid, 0) == (admin ? SECURITY_MANDATORY_HIGH_RID : SECURITY_MANDATORY_MEDIUM_RID));
    CHECK(number(h, TokenType) == TokenPrimary);
    CHECK(ProcessIdToSessionId(GetCurrentProcessId(), &s) && s == number(h, TokenSessionId));
    FAILS(ProcessIdToSessionId(0x7ffffff0, &s), ERROR_INVALID_PARAMETER);
    FAILS(GetTokenInformation(h, TokenSource, &t, sizeof t, &n), ERROR_NOT_SUPPORTED);
    FAILS(GetTokenInformation(h, 0, &t, sizeof t, &n), ERROR_INVALID_PARAMETER);
    FAILS(OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &no), ERROR_NO_TOKEN);
    CHECK(LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &t.v.Privileges[0].Luid) && t.v.Privileges[0].Luid.LowPart == 20);
    t.v.PrivilegeCount = 1; t.v.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    FAILS(AdjustTokenPrivileges(h, FALSE, &t.v, 0, NULL, NULL), ERROR_ACCESS_DENIED);
    CloseHandle(h);
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &h));
    SetLastError(0);
    if (!AdjustTokenPrivileges(h, FALSE, &t.v, 0, NULL, NULL) || GetLastError() != ERROR_NOT_ALL_ASSIGNED) { puts("a privilege was given"); failed++; }
    FAILS(GetTokenInformation(h, TokenUser, &t, sizeof t, &n), ERROR_ACCESS_DENIED);
    CloseHandle(h);
    FAILS(GetTokenInformation(h, TokenUser, &t, sizeof t, &n), ERROR_INVALID_HANDLE);
    HANDLE e = CreateEventW(NULL, 0, 0, NULL);
    FAILS(OpenProcessToken(e, TOKEN_QUERY, &no), ERROR_INVALID_HANDLE);
    FAILS(GetTokenInformation(e, TokenUser, &t, sizeof t, &n), ERROR_INVALID_HANDLE);
    CloseHandle(e);
    WCHAR name[64], dom[64], user[64];
    DWORD a = 64, b = 64, u = 64;
    SID_NAME_USE use;
    CHECK(LookupAccountSidW(NULL, me.u.User.Sid, name, &a, dom, &b, &use) && use == SidTypeUser && GetUserNameW(user, &u) && !wcscmp(name, user) && a == wcslen(name));
    PSID other;
    CHECK(ConvertStringSidToSidW(L"S-1-5-21-1-2-3-1001", &other));
    a = b = 64; FAILS(LookupAccountSidW(NULL, other, name, &a, dom, &b, &use), ERROR_NONE_MAPPED);
    LocalFree(other);
}
static void sids(void) {
    static const char *const good[] = {"S-1-1-0", "S-1-5-21-1-2-3-4294967295", "S-1-5-1-2-3-4-5-6-7-8-9-10-11-12-13-14-15", "S-1-0xffffffffffff-1"};
    static const char *const bad[] = {"", "S-1-5", "S-1-5-", "S-1-5-x", "S-1-5-4294967296", "S-2-5-1", "S-1-5-18 ", "S-1-5-1-2-3-4-5-6-7-8-9-10-11-12-13-14-15-16", "ZZ", "B", "S-1-0x1000000000000-1"};
    PSID s, q;
    char *text;
    for (int i = 0; i < 4; i++) { CHECK(ConvertStringSidToSidA(good[i], &s)); CHECK(ConvertSidToStringSidA(s, &text) && !strcmp(text, good[i])); LocalFree(text); LocalFree(s); }
    for (int i = 0; i < 11; i++) FAILS(ConvertStringSidToSidA(bad[i], &s), ERROR_INVALID_SID);
    SID_IDENTIFIER_AUTHORITY nt = {SECURITY_NT_AUTHORITY};
    BYTE copy[SECURITY_MAX_SID_SIZE];
    CHECK(AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &s));
    CHECK(ConvertStringSidToSidW(L"BA", &q) && EqualSid(s, q));
    CHECK(*GetSidSubAuthorityCount(s) == 2 && *GetSidSubAuthority(s, 1) == 544 && GetSidIdentifierAuthority(s)->Value[5] == 5 && GetLengthSid(s) == GetSidLengthRequired(2));
    FAILS(CopySid(GetLengthSid(s) - 1, copy, s), ERROR_INSUFFICIENT_BUFFER);
    CHECK(CopySid(sizeof copy, copy, s) && EqualSid(copy, s));
    *GetSidSubAuthority(copy, 1) = 545;
    CHECK(!EqualSid(copy, s));
    copy[0] = 2;
    CHECK(!IsValidSid(copy));
    FAILS(ConvertSidToStringSidA(copy, &text), ERROR_INVALID_SID);
    FreeSid(s); LocalFree(q);
}
static void descriptors(void) {
    static const struct { const WCHAR *s; DWORD e; } bad[] = {{L"X:BA", ERROR_INVALID_PARAMETER}, {L"O:ZZ", ERROR_INVALID_SID}, {L"O:BAO:BA", ERROR_INVALID_PARAMETER}, {L"D:(A;;GA;;;WD", ERROR_INVALID_ACL}, {L"D:(A;;QQ;;;WD)", ERROR_INVALID_ACL},
        {L"D:(A;;GA;;;ZZ)", ERROR_INVALID_SID}, {L"D:(XA;;GA;;;WD;(a==1))", ERROR_INVALID_ACL}, {L"D:(OA;;GA;bf967aba-0de6-11d0-a285-00aa003049e2;;WD)", ERROR_INVALID_ACL}, {L"D:(A;ZZ;GA;;;WD)", ERROR_INVALID_ACL}, {L"D:(A;;GA;;;WD)x", ERROR_INVALID_PARAMETER}};
    WCHAR text[400];
    PSECURITY_DESCRIPTOR sd;
    PSID who = NULL;
    BOOL dflt = TRUE, have = FALSE;
    ACL *acl = NULL;
    ULONG n = 0;
    SECURITY_DESCRIPTOR_CONTROL ctl;
    DWORD rev;
    _snwprintf(text, 400, L"O:%lsD:P(A;;GA;;;%ls)", mine, mine);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(text, SDDL_REVISION_1, &sd, &n) && IsValidSecurityDescriptor(sd) && n == GetSecurityDescriptorLength(sd));
    CHECK(GetSecurityDescriptorOwner(sd, &who, &dflt) && who && EqualSid(who, me.u.User.Sid) && !dflt);
    CHECK(GetSecurityDescriptorGroup(sd, &who, &dflt) && !who);
    CHECK(GetSecurityDescriptorControl(sd, &ctl, &rev) && ctl == (SE_SELF_RELATIVE | SE_DACL_PRESENT | SE_DACL_PROTECTED) && rev == 1);
    CHECK(GetSecurityDescriptorDacl(sd, &have, &acl, &dflt) && have && acl && acl->AceCount == 1);
    ACCESS_ALLOWED_ACE *ace = (ACCESS_ALLOWED_ACE *)(acl + 1);
    CHECK(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && ace->Mask == GENERIC_ALL && EqualSid(&ace->SidStart, me.u.User.Sid) && sizeof *acl + ace->Header.AceSize == acl->AclSize);
    FAILS(SetSecurityDescriptorOwner(sd, me.u.User.Sid, FALSE), ERROR_INVALID_SECURITY_DESCR);
    LocalFree(sd);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorA("O:BAG:SYD:AI(D;OICI;FA;;;AN)(A;;0x12019f;;;AU)(A;ID;GRGW;;;WD)S:(ML;;NW;;;LW)", 1, &sd, NULL));
    CHECK(GetSecurityDescriptorDacl(sd, &have, &acl, &dflt) && have && acl->AceCount == 3);
    ace = (ACCESS_ALLOWED_ACE *)(acl + 1);
    CHECK(ace->Header.AceType == ACCESS_DENIED_ACE_TYPE && ace->Header.AceFlags == 3 && ace->Mask == FILE_ALL_ACCESS);
    ace = (ACCESS_ALLOWED_ACE *)((BYTE *)ace + ace->Header.AceSize);
    CHECK(ace->Mask == 0x12019f);
    ace = (ACCESS_ALLOWED_ACE *)((BYTE *)ace + ace->Header.AceSize);
    CHECK(ace->Header.AceFlags == INHERITED_ACE && ace->Mask == (GENERIC_READ | GENERIC_WRITE));
    LocalFree(sd);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorA("D:", 1, &sd, NULL) && GetSecurityDescriptorDacl(sd, &have, &acl, &dflt) && have && acl && !acl->AceCount); /* nobody */
    LocalFree(sd);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorA("D:NO_ACCESS_CONTROL", 1, &sd, NULL) && GetSecurityDescriptorDacl(sd, &have, &acl, &dflt) && have && !acl); /* everybody */
    LocalFree(sd);
    for (int i = 0; i < 10; i++) FAILS(ConvertStringSecurityDescriptorToSecurityDescriptorW(bad[i].s, 1, &sd, NULL), bad[i].e);
    FAILS(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BA", 2, &sd, NULL), ERROR_UNKNOWN_REVISION);
    SECURITY_DESCRIPTOR abs;
    CHECK(InitializeSecurityDescriptor(&abs, SECURITY_DESCRIPTOR_REVISION) && GetSecurityDescriptorDacl(&abs, &have, &acl, &dflt) && !have);
    CHECK(SetSecurityDescriptorOwner(&abs, me.u.User.Sid, FALSE) && GetSecurityDescriptorOwner(&abs, &who, &dflt) && who == me.u.User.Sid);
    CHECK(SetSecurityDescriptorDacl(&abs, TRUE, NULL, FALSE) && GetSecurityDescriptorDacl(&abs, &have, &acl, &dflt) && have && !acl);
}
static DWORD owner(HANDLE h, SE_OBJECT_TYPE k, PSID *who, PSECURITY_DESCRIPTOR *sd) { *who = NULL; *sd = NULL; return GetSecurityInfo(h, k, OWNER_SECURITY_INFORMATION, who, NULL, NULL, NULL, sd); }
static void objects(void) {
    WCHAR text[400];
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, FALSE};
    PSECURITY_DESCRIPTOR sd;
    PSID who, admins;
    ACL *acl = NULL;
    HANDLE r, w, h = CreateMutexW(NULL, FALSE, NULL);
    CHECK(!owner(h, SE_KERNEL_OBJECT, &who, &sd) && EqualSid(who, me.u.User.Sid));
    LocalFree(sd);
    CHECK(GetSecurityInfo(h, SE_KERNEL_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL, &sd) == ERROR_NOT_SUPPORTED);
    CloseHandle(h);
    CHECK(owner(h, SE_KERNEL_OBJECT, &who, &sd) == ERROR_INVALID_HANDLE);
    _snwprintf(text, 400, L"D:P(A;;GA;;;%ls)", mine);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(text, 1, &sa.lpSecurityDescriptor, NULL));
    CHECK((h = CreateMutexW(&sa, FALSE, L"Local\\identity")) != NULL);
    LocalFree(sa.lpSecurityDescriptor);
    CHECK(!GetSecurityInfo(h, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &who, NULL, &acl, NULL, &sd) && EqualSid(who, me.u.User.Sid) && acl && acl->AceCount == 1);
    LocalFree(sd); CloseHandle(h);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:(A;;GA;;;WD)", 1, &sa.lpSecurityDescriptor, NULL) && ConvertStringSidToSidW(L"BA", &admins));
    CHECK((h = CreateEventW(&sa, FALSE, FALSE, NULL)) != NULL);
    CHECK(!owner(h, SE_KERNEL_OBJECT, &who, &sd) && EqualSid(who, admins) && !EqualSid(who, me.u.User.Sid)); /* not told to be the user's */
    LocalFree(sd); LocalFree(sa.lpSecurityDescriptor); CloseHandle(h);
    CHECK(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:S-1-22-1-4294967290", 1, &sa.lpSecurityDescriptor, NULL));
    FAILS(CreateEventW(&sa, FALSE, FALSE, NULL), ERROR_INVALID_OWNER);
    LocalFree(sa.lpSecurityDescriptor);
    h = CreateFileW(L"identity.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    CHECK(!owner(h, SE_FILE_OBJECT, &who, &sd) && EqualSid(who, me.u.User.Sid));
    LocalFree(sd); CloseHandle(h);
    CHECK(CreatePipe(&r, &w, NULL, 0) && owner(r, SE_KERNEL_OBJECT, &who, &sd) == ERROR_NOT_SUPPORTED && !who && !sd);
    CloseHandle(r); CloseHandle(w);
}
int main(int argc, char **argv) {
    char exe[MAX_PATH], line[MAX_PATH + 300];
    PROCESS_INFORMATION pi;
    STARTUPINFOA si = {.cb = sizeof si};
    DWORD code = 99, s = 0;
    token();
    if (argc > 1) return !mine || strtoul(strrchr(argv[1], '-') + 1, NULL, 10) != *GetSidSubAuthority(me.u.User.Sid, *GetSidSubAuthorityCount(me.u.User.Sid) - 1);
    sids(); descriptors(); objects();
    GetModuleFileNameA(NULL, exe, sizeof exe);
    snprintf(line, sizeof line, "\"%s\" %ls", exe, mine);
    CHECK(CreateProcessA(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)); /* the same user in another process */
    CHECK(ProcessIdToSessionId(pi.dwProcessId, &s) && s == 1);
    WaitForSingleObject(pi.hProcess, 10000);
    CHECK(GetExitCodeProcess(pi.hProcess, &code) && code == 0);
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
