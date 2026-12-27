/* Programs started with CreateProcess: whole exit codes, wrong files and folders, batch files, cmd.exe, and jobs that end everything in them. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (error %lu) got [%s]\n", __LINE__, #x, GetLastError(), got); return 1; } } while (0)
static char got[8192], me[MAX_PATH];
static HANDLE job;
/* The exit code, or minus the error with which it did not start. What it prints is in got. */
static long long start(const char *app, const char *line, const char *cwd, DWORD wait) {
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE r, w;
    char l[2048];
    DWORD n, at = 0, code = 0;
    got[0] = 0;
    CreatePipe(&r, &w, &sa, 0);
    SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = GetStdHandle(STD_INPUT_HANDLE), .hStdOutput = w, .hStdError = w};
    PROCESS_INFORMATION pi;
    if (line) strcpy(l, line);
    if (!CreateProcessA(app, line ? l : NULL, NULL, NULL, TRUE, 0, NULL, cwd, &si, &pi)) { n = GetLastError(); CloseHandle(r); CloseHandle(w); return -(long long)n; }
    CloseHandle(w);
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    if (wait) { Sleep(wait); TerminateJobObject(job, 1); }
    while (at < sizeof got - 1 && ReadFile(r, got + at, sizeof got - 1 - at, &n, NULL) && n) at += n;
    got[at] = 0;
    CloseHandle(r);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return code;
}
static void put(const char *name, const char *text) { FILE *f = fopen(name, "wb"); fputs(text, f); fclose(f); }
int main(int argc, char **argv) {
    char l[2048], at[MAX_PATH];
    if (argc == 3 && !strcmp(argv[1], "-c"))
        return strcmp(argv[0], "alias") || strcmp(argv[2], "one two") || wcscmp(GetCommandLineW(), L"alias -c \"one two\"");
    if (argc > 1 && !strcmp(argv[1], "code")) ExitProcess(strtoul(argv[2], NULL, 0));
    if (argc > 1 && !strcmp(argv[1], "wait")) { puts("waits"); fflush(stdout); Sleep(30000); return 0; }
    if (argc > 1) { for (int i = 1; i < argc; i++) printf("[%s]", argv[i]); return 0; }
    GetModuleFileNameA(NULL, me, sizeof me);

    /* Multi-call executables dispatch on the command line's argv[0]. */
    WCHAR module[MAX_PATH], args[] = L"alias -c \"one two\"";
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    DWORD result;
    CHECK(GetModuleFileNameW(NULL, module, MAX_PATH));
    CHECK(CreateProcessW(module, args, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi));
    CHECK(WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeProcess(pi.hProcess, &result) && result == 0);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    CHECK(CopyFileA(me, "ps_explicit.exe", FALSE));
    CHECK(start("ps_explicit", "alias -c \"one two\"", NULL, 0) == -ERROR_FILE_NOT_FOUND);
    CHECK(DeleteFileA("ps_explicit.exe"));

    static const DWORD codes[] = {0, 1, 255, 256, 259, 0x12345678, 0xffffffff};
    for (int i = 0; i < 7; i++) {
        sprintf(l, "\"%s\" code %lu", me, codes[i]);
        CHECK(start(me, l, NULL, 0) == codes[i]);
        sprintf(l, "cmd.exe /d /c \"\"%s\" code %lu\"", me, codes[i]);
        CHECK(start(NULL, l, NULL, 0) == codes[i]);
    }
    CHECK(start(NULL, "cmd /c cmd /c exit 7", NULL, 0) == 7);
    put("nested.cmd", "@echo off\r\necho inner\r\nexit /b 7\r\n");
    CHECK(start(NULL, "cmd /c call nested.cmd > nested.out", NULL, 0) == 7);
    CHECK(start(NULL, "cmd /c type nested.out", NULL, 0) == 0 && !strcmp(got, "inner\r\n"));
    remove("nested.cmd"); remove("nested.out");
    CHECK(start(NULL, "cmd /c exit 70000", NULL, 0) == 70000);
    sprintf(l, "\"%s\" x", me);
    CHECK(start(me, l, "C:\\no\\such", 0) == -ERROR_DIRECTORY);
    CHECK(start("C:\\no_such.exe", NULL, NULL, 0) == -ERROR_FILE_NOT_FOUND);
    put("ps_text.exe", "#!/bin/sh\n");
    CHECK(start("ps_text.exe", NULL, NULL, 0) == -ERROR_BAD_EXE_FORMAT);
    remove("ps_text.exe");

    CHECK(start(NULL, "cmd /d /s /c \"echo a & echo \"b c\"\"", NULL, 0) == 0 && !strcmp(got, "a \r\n\"b c\"\r\n"));
    CHECK(start(NULL, "cmd /c \"echo a^&b 1>&2&& exit 3\"", NULL, 0) == 3 && !strcmp(got, "a&b \r\n"));
    CHECK(start(NULL, "cmd.exe /c cd", "C:\\windows", 0) == 0 && !_stricmp(got, "C:\\windows\r\n"));
    CHECK(start(NULL, "cmd /c no_such_program", NULL, 0) == 1 && strstr(got, "not recognized"));

    put("ps a.bat", "@echo off\r\necho first %1\r\necho second \"%~2\" 100%%\r\nif \"%3\"==\"go\" goto there\r\necho not here\r\n:there\r\n"
        "call :sub \"x y\" z\r\necho back %errorlevel% %~n0\r\nshift\r\necho %1\r\nif not exist no_such echo gone\r\ncall ps_b.cmd in\r\necho %errorlevel%\r\n"
        "if errorlevel 9 exit /b 300\r\necho never\r\n:sub\r\necho sub %*\r\nexit /b 4\r\n");
    CHECK(GetFileAttributesA("C:\\windows\\system32\\cmd.exe") != INVALID_FILE_ATTRIBUTES);
    WIN32_FILE_ATTRIBUTE_DATA file;
    WIN32_FIND_DATAA found;
    char shell[MAX_PATH];
    CHECK(SearchPathA(NULL, "cmd", ".exe", MAX_PATH, shell, NULL) > 0);
    CHECK(GetFileAttributesExA(shell, GetFileExInfoStandard, &file));
    HANDLE search = FindFirstFileA(shell, &found);
    CHECK(search != INVALID_HANDLE_VALUE && FindClose(search));
    HANDLE f = CreateFileA(shell, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(f != INVALID_HANDLE_VALUE && CloseHandle(f));
    CHECK(CreateDirectoryA("ps_target", NULL));
    CHECK(start(NULL, "cmd.exe /c mklink /J ps_link ps_target", NULL, 0) == 0);
    CHECK(GetFileAttributesA("ps_link") & FILE_ATTRIBUTE_REPARSE_POINT);
    CHECK(RemoveDirectoryA("ps_link") && RemoveDirectoryA("ps_target"));
    put("ps_b.cmd", "@echo b %1& exit /b 9\r\n");
    static const char want[] = "first one\r\nsecond \"two & three\" 100%\r\nsub \"x y\" z\r\nback 4 ps a\r\n\"two & three\"\r\ngone\r\nb in\r\n9\r\n";
    CHECK(start("ps a.bat", "\"ps a.bat\" one \"two & three\" go", NULL, 0) == 300 && !strcmp(got, want));
    CHECK(start(NULL, "\"ps a.bat\" one \"two & three\" go", NULL, 0) == 300 && !strcmp(got, want));
    CHECK(start(NULL, "cmd.exe /e:ON /v:OFF /d /c \"\"ps a.bat\" one \"two & three\" go\"", NULL, 0) == 300 && !strcmp(got, want));
    put("ps_b.cmd", "@echo off\r\nfor %%i in (1 2) do echo %%i\r\necho done\r\n");
    CHECK(start("ps_b.cmd", NULL, NULL, 0) == 0 && !strcmp(got, "1\r\n2\r\ndone\r\n"));
    remove("ps a.bat"); remove("ps_b.cmd");

    /* A path that begins with a slash is on the current drive. */
    GetCurrentDirectoryA(sizeof at, at);
    CHECK(CopyFileA(me, "C:\\ps_rooted.exe", FALSE) && SetCurrentDirectoryA("C:\\windows"));
    CHECK(start(NULL, "/ps_rooted \"a b\" c", NULL, 0) == 0 && !strcmp(got, "[a b][c]"));
    CHECK(SetCurrentDirectoryA(at) && DeleteFileA("C:\\ps_rooted.exe"));

    /* The program that cmd.exe started has our pipe too, so reading ends only when both are gone. */
    job = CreateJobObjectA(NULL, NULL);
    ULONGLONG t = GetTickCount64();
    sprintf(l, "cmd /c \"\"%s\" wait\"", me);
    CHECK(start(NULL, l, NULL, 1500) == 1 && !strcmp(got, "waits\r\n") && GetTickCount64() - t < 15000);
    DWORD bytes = 0;
    struct { DWORD assigned, active; ULONG_PTR ids[2]; } members;
    CHECK(QueryInformationJobObject(job, JobObjectBasicProcessIdList, &members, sizeof members, &bytes));
    CHECK(!members.assigned && !members.active);
    puts("all checks passed");
    return 0;
}
