/* For --timeout: a program that starts others in every way they can outlive it. Each one that runs keeps writing to its own file. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
static char me[MAX_PATH];
static HANDLE start(const char *line) {
    char l[1024];
    STARTUPINFOA si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    strcpy(l, line);
    if (!CreateProcessA(NULL, l, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { printf("cannot start %s: %lu\n", line, GetLastError()); ExitProcess(1); }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
static void beat(const char *name, int times) {
    for (int i = 0; i < times; i++) { FILE *f = fopen(name, "ab"); if (f) { fputc('.', f); fclose(f); } Sleep(20); }
}
int main(int argc, char **argv) {
    char l[1024];
    GetModuleFileNameA(NULL, me, sizeof me);
    if (argc > 2 && !strcmp(argv[1], "beat")) { printf("%s ", argv[2]); beat(argv[2], 1000); return 0; }
    if (argc > 2 && !strcmp(argv[1], "once")) { beat(argv[2], 1); return 0; }
    if (argc > 1 && !strcmp(argv[1], "leave")) { sprintf(l, "\"%s\" beat orphan", me); start(l); return 0; }
    FILE *f = fopen("again.bat", "wb");
    fprintf(f, "@echo off\r\n:again\r\n\"%s\" once batch\r\ngoto again\r\n", me);
    fclose(f);
    sprintf(l, "\"%s\" beat child", me);
    HANDLE child = start(l);
    sprintf(l, "cmd /c \"\"%s\" beat shell\"", me);
    start(l);
    sprintf(l, "\"%s\" leave", me);
    WaitForSingleObject(start(l), INFINITE);
    start("again.bat");
    printf("root ");
    WaitForSingleObject(child, INFINITE);
    printf("went on ");
    return 0;
}
