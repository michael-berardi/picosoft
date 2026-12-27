#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (error %lu)\n",__LINE__,#x,GetLastError()); ExitProcess(1); } } while (0)
static const WCHAR name[]=L"\\\\.\\pipe\\MessageTest";
static const WCHAR map[]=L"Local\\MappingTest";
static DWORD WINAPI client(void *unused) {
    (void)unused;
    HANDLE h=CreateFileW(name,GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
    CHECK(h!=INVALID_HANDLE_VALUE);
    DWORD mode=PIPE_READMODE_MESSAGE, n;
    CHECK(SetNamedPipeHandleState(h,&mode,NULL,NULL));
    char b[16];
    CHECK(TransactNamedPipe(h,"request",7,b,sizeof b,&n,NULL));
    CHECK(n==5 && !memcmp(b,"reply",5));
    CloseHandle(h); return 0;
}
int main(int argc,char **argv) {
    if (argc>1) {
        HANDLE m=OpenFileMappingW(FILE_MAP_WRITE,FALSE,map);
        CHECK(m);
        volatile LONG *v=MapViewOfFile(m,FILE_MAP_WRITE,0,0,0);
        CHECK(v && *v==41); *v=42;
        Sleep(INFINITE); return 1;
    }
    HANDLE h=CreateNamedPipeW(name,PIPE_ACCESS_DUPLEX,PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE,1,4096,4096,0,NULL);
    CHECK(h!=INVALID_HANDLE_VALUE);
    DWORD flags, mode=0;
    CHECK(GetNamedPipeInfo(h,&flags,NULL,NULL,NULL) && (flags&PIPE_TYPE_MESSAGE));
    CHECK(GetNamedPipeHandleStateW(h,&mode,NULL,NULL,NULL,NULL,0) && mode==PIPE_READMODE_MESSAGE);
    HANDLE t=CreateThread(NULL,0,client,NULL,0,NULL);
    CHECK(t && (ConnectNamedPipe(h,NULL) || GetLastError()==ERROR_PIPE_CONNECTED));
    DWORD n=0,all=0,left=0; char b[16];
    for (int i=0;i<500 && !all;i++) { CHECK(PeekNamedPipe(h,b,2,&n,&all,&left)); if (!all) Sleep(5); }
    CHECK(n==2 && all==7 && left==5 && !memcmp(b,"re",2));
    CHECK(!ReadFile(h,b,3,&n,NULL) && GetLastError()==ERROR_MORE_DATA && n==3);
    CHECK(ReadFile(h,b,sizeof b,&n,NULL) && n==4 && !memcmp(b,"uest",4));
    mode|=PIPE_NOWAIT; CHECK(SetNamedPipeHandleState(h,&mode,NULL,NULL));
    CHECK(!ReadFile(h,b,1,&n,NULL) && GetLastError()==ERROR_NO_DATA);
    CHECK(WriteFile(h,"reply",5,&n,NULL) && n==5);
    CHECK(WaitForSingleObject(t,5000)==0); CloseHandle(t); CloseHandle(h);
    HANDLE m=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,map);
    CHECK(m);
    volatile LONG *v=MapViewOfFile(m,FILE_MAP_WRITE,0,0,0);
    CHECK(v); *v=41; CloseHandle(m);
    HANDLE job=CreateJobObjectW(NULL,NULL), dup;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info={0}; info.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    CHECK(job && SetInformationJobObject(job,JobObjectExtendedLimitInformation,&info,sizeof info));
    CHECK(DuplicateHandle(GetCurrentProcess(),job,GetCurrentProcess(),&dup,0,FALSE,DUPLICATE_SAME_ACCESS));
    STARTUPINFOA si={.cb=sizeof si}; PROCESS_INFORMATION pi;
    char cmd[640]; snprintf(cmd,sizeof cmd,"\"%s\" child",argv[0]);
    CHECK(CreateProcessA(NULL,cmd,NULL,NULL,FALSE,CREATE_SUSPENDED,NULL,NULL,&si,&pi));
    BOOL member=TRUE;
    CHECK(IsProcessInJob(pi.hProcess,job,&member) && !member);
    CHECK(AssignProcessToJobObject(job,pi.hProcess) && IsProcessInJob(pi.hProcess,NULL,&member) && member);
    CloseHandle(job);
    CHECK(WaitForSingleObject(pi.hProcess,100)==WAIT_TIMEOUT && *v==41);
    CHECK(ResumeThread(pi.hThread)==1);
    for (int i=0;i<500 && *v==41;i++) Sleep(5);
    CHECK(*v==42 && WaitForSingleObject(pi.hThread,10)==WAIT_TIMEOUT);
    CloseHandle(dup); CHECK(WaitForSingleObject(pi.hProcess,5000)==0 && WaitForSingleObject(pi.hThread,5000)==0);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); UnmapViewOfFile((void *)v);
    CHECK(!OpenFileMappingW(FILE_MAP_READ,FALSE,map));
    puts("all checks passed"); return 0;
}
