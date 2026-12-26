/* A second thread can read a message box and choose a non-default reply. */
#include <windows.h>
static int mode;
static BOOL CALLBACK answer(HWND h, LPARAM unused) {
    (void)unused;
    WCHAR cls[32], text[64];
    if (!IsWindowVisible(h) || !GetClassNameW(h, cls, 32) || wcscmp(cls, L"#32770")) return TRUE;
    if (!GetWindowTextW(GetDlgItem(h, 0xffff), text, 64) || wcscmp(text, L"Continue?")) return TRUE;
    if (mode == 0) return !PostMessageW(h, WM_COMMAND, IDNO, 0);
    if (mode == 1) SendMessageW(h, WM_COMMAND, IDNO, 0);
    if (mode == 2) SendMessageW(GetDlgItem(h, IDNO), BM_CLICK, 0, 0);
    if (mode == 3) return !PostMessageW(GetDlgItem(h, IDNO), BM_CLICK, 0, 0);
    if (mode == 4) SendMessageW(h, WM_CLOSE, 0, 0);
    return FALSE;
}
static DWORD WINAPI watch(void *arg) {
    (void)arg;
    for (int i = 0; i < 100; i++) { Sleep(5); if (!EnumWindows(answer, 0)) return 0; }
    return 1;
}
static int ask(void) {
    HANDLE t = CreateThread(NULL, 0, watch, NULL, 0, NULL);
    if (!t) return 1;
    int result = MessageBoxW(NULL, L"Continue?", L"Question", mode == 4 ? MB_OKCANCEL : MB_YESNO);
    DWORD status;
    if (WaitForSingleObject(t, 2000) || !GetExitCodeThread(t, &status)) return 2;
    CloseHandle(t);
    return status || result != (mode == 4 ? IDCANCEL : IDNO);
}

int main(void) {
    for (mode = 0; mode < 5; mode++) if (ask()) return mode + 1;
    return 0;
}
