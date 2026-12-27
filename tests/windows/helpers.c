#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <dbghelp.h>
#include <commctrl.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void) {
    ULONG n=0;
    CHECK(GetAdaptersAddresses(AF_UNSPEC,0,NULL,NULL,&n)==ERROR_BUFFER_OVERFLOW && n);
    IP_ADAPTER_ADDRESSES *a=malloc(n);
    CHECK(!GetAdaptersAddresses(AF_UNSPEC,0,NULL,a,&n));
    CHECK(a->Length==sizeof *a && a->IfIndex && a->FriendlyName && a->FirstUnicastAddress && a->FirstUnicastAddress->Address.lpSockaddr);
    free(a); n=0;
    CHECK(GetAdaptersInfo(NULL,&n)==ERROR_BUFFER_OVERFLOW);
    IP_ADAPTER_INFO *info=malloc(n); CHECK(!GetAdaptersInfo(info,&n) && info->IpAddressList.IpAddress.String[0]); free(info);
    FIXED_INFO net; n=sizeof net;
    CHECK(!GetNetworkParams(&net,&n) && net.HostName[0]);
    HANDLE p=GetCurrentProcess();
    CHECK(SymInitialize(p,NULL,TRUE)); SymSetOptions(SYMOPT_UNDNAME);
    char storage[sizeof(SYMBOL_INFO)+256]; SYMBOL_INFO *s=(SYMBOL_INFO *)storage;
    s->SizeOfStruct=sizeof *s; s->MaxNameLen=256;
    CHECK(SymFromAddr(p,(DWORD64)main,NULL,s) && s->NameLen);
    void *frames[4]; CHECK(CaptureStackBackTrace(0,4,frames,NULL)>0);
    CHECK(SymCleanup(p));
    INITCOMMONCONTROLSEX cc={sizeof cc,ICC_STANDARD_CLASSES}; CHECK(InitCommonControlsEx(&cc));
    CHECK(!timeBeginPeriod(1)); timeGetTime(); CHECK(!timeEndPeriod(1));
    CHECK(OpenClipboard(NULL) && EmptyClipboard());
    HGLOBAL text=GlobalAlloc(GMEM_MOVEABLE,32); strcpy(GlobalLock(text),"clipboard"); GlobalUnlock(text);
    CHECK(SetClipboardData(CF_TEXT,text) && IsClipboardFormatAvailable(CF_UNICODETEXT));
    CHECK(!wcscmp(GlobalLock(GetClipboardData(CF_UNICODETEXT)),L"clipboard"));
    CHECK(EmptyClipboard() && !IsClipboardFormatAvailable(CF_TEXT) && CloseClipboard());
    puts("all checks passed"); return 0;
}
