#define COBJMACROS
#include <windows.h>
#include <shobjidl.h>
#include <dlgs.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (%lx)\n",__LINE__,#x,GetLastError()); ExitProcess(1); } } while (0)
static DWORD WINAPI answer(void *multi) {
    HWND d=NULL;
    for (int i=0;i<500 && !d;i++) { d=FindWindowW(L"#32770",L"Pick file"); if (!d || !IsWindowVisible(d)) { d=NULL; Sleep(5); } }
    CHECK(d);
    if (multi) SendMessageW(GetDlgItem(d,edt1),WM_SETTEXT,0,(LPARAM)L"\"one.txt\" \"two.txt\"");
    SendMessageW(GetDlgItem(d,IDOK),BM_CLICK,0,0);
    return 0;
}
static void ask(int multi) { CloseHandle(CreateThread(NULL,0,answer,(void *)(INT_PTR)multi,0,NULL)); }
int main(void) {
    WCHAR dir[512];
    GetCurrentDirectoryW(512,dir);
    HANDLE f=CreateFileW(L"one.txt",GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL); CHECK(f!=INVALID_HANDLE_VALUE); CloseHandle(f);
    f=CreateFileW(L"two.txt",GENERIC_WRITE,0,NULL,CREATE_ALWAYS,0,NULL); CHECK(f!=INVALID_HANDLE_VALUE); CloseHandle(f);
#ifdef _WIN64
    WCHAR file[1024]=L"report";
    OPENFILENAMEW o={.lStructSize=sizeof o,.lpstrFile=file,.nMaxFile=1024,.lpstrTitle=L"Pick file",.lpstrInitialDir=dir,
        .lpstrDefExt=L"txt",.lpstrFilter=L"Text\0*.txt\0",.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR};
    ask(0); CHECK(GetSaveFileNameW(&o) && !wcscmp(file+o.nFileOffset,L"report.txt"));
    *file=0; o.Flags|=OFN_ALLOWMULTISELECT|OFN_FILEMUSTEXIST;
    ask(1); CHECK(GetOpenFileNameW(&o) && !wcscmp(file,dir));
    CHECK(!memcmp(file+o.nFileOffset,L"one.txt\0two.txt\0",sizeof L"one.txt\0two.txt\0"));
#endif
    CHECK(SUCCEEDED(CoInitialize(NULL)));
    IShellItem *folder=NULL,*item=NULL; IFileOpenDialog *open=NULL; IFileSaveDialog *save=NULL;
    CHECK(!SHCreateItemFromParsingName(dir,NULL,&IID_IShellItem,(void **)&folder));
    CHECK(!CoCreateInstance(&CLSID_FileOpenDialog,NULL,CLSCTX_INPROC_SERVER,&IID_IFileOpenDialog,(void **)&open));
    COMDLG_FILTERSPEC filter={L"Text",L"*.txt"};
    CHECK(!IFileOpenDialog_SetFileTypes(open,1,&filter) && !IFileOpenDialog_SetFolder(open,folder));
    CHECK(!IFileOpenDialog_SetTitle(open,L"Pick file") && !IFileOpenDialog_SetOptions(open,FOS_ALLOWMULTISELECT|FOS_FILEMUSTEXIST));
    ask(1); CHECK(!IFileOpenDialog_Show(open,NULL));
    IShellItemArray *arr=NULL; DWORD count=0; LPWSTR path=NULL;
    CHECK(!IFileOpenDialog_GetResults(open,&arr) && !IShellItemArray_GetCount(arr,&count) && count==2);
    CHECK(!IShellItemArray_GetItemAt(arr,1,&item) && !IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&path));
    CHECK(wcsstr(path,L"\\two.txt")); CoTaskMemFree(path); IShellItem_Release(item); IShellItemArray_Release(arr); IFileOpenDialog_Release(open);
    CHECK(!CoCreateInstance(&CLSID_FileSaveDialog,NULL,CLSCTX_ALL,&IID_IFileSaveDialog,(void **)&save));
    CHECK(!IFileSaveDialog_SetTitle(save,L"Pick file") && !IFileSaveDialog_SetFileName(save,L"output"));
    CHECK(!IFileSaveDialog_SetDefaultExtension(save,L"txt"));
    ask(0); CHECK(!IFileSaveDialog_Show(save,NULL) && !IFileSaveDialog_GetResult(save,&item));
    CHECK(!IShellItem_GetDisplayName(item,SIGDN_FILESYSPATH,&path) && wcsstr(path,L"\\output.txt"));
    CoTaskMemFree(path); IShellItem_Release(item); IFileSaveDialog_Release(save); IShellItem_Release(folder); CoUninitialize();
    DeleteFileW(L"one.txt"); DeleteFileW(L"two.txt"); puts("all checks passed"); return 0;
}
