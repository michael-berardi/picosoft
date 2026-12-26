/* The dialog that asks for a file to open, answered by a second thread the way a person or a test tool would.
 * x86_64-w64-mingw32-gcc -O2 -Wall tests/windows/dialog.c -o dialog.exe -lcomdlg32
 * picosoft run --headless dialog.exe          every check
 * picosoft run --screenshot d.png dialog.exe show   leaves one open for the picture */
#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <cderr.h>
#include <stdio.h>
#include <wchar.h>
static int bad, enabled = -1, moved, before, commands;
static WCHAR root[MAX_PATH], file[600], title[64], place[MAX_PATH];
static OPENFILENAMEW o;
static HWND top, other, far_top;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (h == top && m == WM_ENABLE) { enabled = (int)w; moved++; }
    if (h == other && (m == WM_COMMAND || m == WM_CLOSE)) commands++;
    if (h == far_top && m == WM_DESTROY) { Sleep(300); PostQuitMessage(0); }
    return DefWindowProcW(h, m, w, l);
}
static HWND make(HWND owner) { return CreateWindowExW(0, L"Dlg", L"w", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 10, 10, 300, 200, owner, NULL, NULL, NULL); }

static BOOL CALLBACK find(HWND h, LPARAM l) {
    WCHAR k[32];
    if (!IsWindowVisible(h) || !GetClassNameW(h, k, 32) || wcscmp(k, L"#32770")) return TRUE;
    *(HWND *)l = h;
    return FALSE;
}
static HWND shown(void) { HWND h = NULL; for (int i = 0; i < 500 && !h; i++) { EnumWindows(find, (LPARAM)&h); if (!h) Sleep(10); } return h; }
static void type(HWND d, const WCHAR *s) { SendMessageW(GetDlgItem(d, edt1), WM_SETTEXT, 0, (LPARAM)s); }
static void press(HWND d, int id) { SendMessageW(GetDlgItem(d, id), BM_CLICK, 0, 0); }
static BOOL says(HWND d, int id, const WCHAR *s) { WCHAR t[400]; GetDlgItemTextW(d, id, t, 400); return !wcscmp(t, s); }
static int row(HWND d, const WCHAR *s) {
    HWND l = GetDlgItem(d, lst1);
    WCHAR t[300];
    for (int i = 0, n = (int)SendMessageW(l, LB_GETCOUNT, 0, 0); i < n; i++) { SendMessageW(l, LB_GETTEXT, i, (LPARAM)t); if (!wcscmp(t, s)) return i; }
    return -1;
}
static void choose(HWND d, int id, int i, int code) { SendMessageW(GetDlgItem(d, id), id == lst1 ? LB_SETCURSEL : CB_SETCURSEL, i, 0); SendMessageW(d, WM_COMMAND, MAKEWPARAM(id, code), (LPARAM)GetDlgItem(d, id)); }

typedef void (*Answer)(HWND);
static DWORD WINAPI answer(LPVOID p) { HWND d = shown(); if (d) ((Answer)p)(d); else { printf("no dialog\n"); ExitProcess(3); } return 0; }
static BOOL ask(Answer a) {
    HANDLE t = CreateThread(NULL, 0, answer, (LPVOID)a, 0, NULL);
    BOOL r = GetOpenFileNameW(&o);
    CHECK(WaitForSingleObject(t, 10000) == WAIT_OBJECT_0);
    CloseHandle(t);
    return r;
}
static void fresh(void) {
    memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o;
    o.hwndOwner = top;
    o.lpstrFile = file;
    o.nMaxFile = 600;
    o.lpstrFilter = L"Text\0*.txt;*.md\0Pictures\0*.png\0All\0*.*\0";
    o.nFilterIndex = 1;
    o.lpstrInitialDir = root;
    o.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    file[0] = 0;
}
static BOOL is(const WCHAR *name) { WCHAR t[600]; swprintf(t, 600, L"%ls\\%ls", root, name); return !_wcsicmp(t, file); }

static void a_cancel(HWND d) {
    DWORD pid = 0;
    CHECK(GetWindow(d, GW_OWNER) == top && GetWindowThreadProcessId(d, &pid) && pid == GetCurrentProcessId());
    CHECK(!IsWindowEnabled(top) && enabled == 0 && GetActiveWindow() == d && GetFocus() == GetDlgItem(d, edt1));
    WCHAR t[32];
    GetWindowTextW(d, t, 32);
    CHECK(!wcscmp(t, L"Choose"));
    before = 1;
    PostMessageW(d, WM_COMMAND, IDCANCEL, 0);
    PostMessageW(d, WM_CLOSE, 0, 0);
}
static void a_close(HWND d) { PostMessageW(d, WM_CLOSE, 0, 0); }
static void a_send_close(HWND d) { SendMessageW(d, WM_CLOSE, 0, 0); }
static void a_button(HWND d) { press(d, IDCANCEL); }
static void a_escape(HWND d) { PostMessageW(GetDlgItem(d, edt1), WM_KEYDOWN, VK_ESCAPE, 0); }
static void a_wait(HWND d) { /* a name to begin with is only an offer */
    Sleep(700);
    CHECK(IsWindowVisible(d) && says(d, edt1, L"one.txt"));
    press(d, IDCANCEL);
}
static void a_empty(HWND d) { CHECK(says(d, edt1, L"")); press(d, IDOK); Sleep(50); CHECK(IsWindowVisible(d)); press(d, IDCANCEL); }
static void a_type(HWND d) {
    for (const WCHAR *s = L"ONE.txt"; *s; s++) PostMessageW(GetDlgItem(d, edt1), WM_CHAR, *s, 1);
    PostMessageW(GetDlgItem(d, edt1), WM_KEYDOWN, VK_RETURN, 1);
}
static void a_missing(HWND d) {
    type(d, L"none.txt"); press(d, IDOK);
    CHECK(IsWindowVisible(d) && !says(d, stc1, L""));
    type(d, L"no\\none.txt"); press(d, IDOK);
    CHECK(IsWindowVisible(d));
    type(d, L"a<b.txt"); press(d, IDOK);
    CHECK(IsWindowVisible(d));
    type(d, L"NUL"); press(d, IDOK);
    CHECK(IsWindowVisible(d));
    type(d, L"\"one.txt\""); press(d, IDOK);
}
static void a_list(HWND d) {
    CHECK(row(d, L"..\\") == 0 && row(d, L"sub\\") == 1 && row(d, L"one.txt") > 1 && row(d, L"two.md") > 1 && row(d, L"pic.png") < 0);
    choose(d, cmb1, 1, CBN_SELCHANGE);
    CHECK(row(d, L"pic.png") > 1 && row(d, L"one.txt") < 0 && says(d, edt1, L""));
    type(d, L"*.md"); press(d, IDOK);
    CHECK(row(d, L"two.md") > 1 && row(d, L"pic.png") < 0);
    choose(d, cmb1, 0, CBN_SELCHANGE);
    choose(d, lst1, row(d, L"sub\\"), LBN_SELCHANGE);
    CHECK(says(d, edt1, L"sub\\"));
    press(d, IDOK);
    CHECK(IsWindowVisible(d) && says(d, edt1, L"") && row(d, L"deep.txt") == 1);
    choose(d, lst1, 0, LBN_SELCHANGE); press(d, IDOK);
    CHECK(row(d, L"one.txt") > 1);
    choose(d, lst1, 1, LBN_SELCHANGE); press(d, IDOK);
    choose(d, cmb1, 2, CBN_SELCHANGE);
    choose(d, lst1, row(d, L"deep.txt"), LBN_SELCHANGE); press(d, IDOK);
}
static void a_one(HWND d) { type(d, L"one"); press(d, IDOK); }
static void a_new(HWND d) { type(d, L"fresh"); press(d, IDOK); CHECK(IsWindowVisible(d)); press(d, IDOK); }
static void a_full(HWND d) { WCHAR t[400]; swprintf(t, 400, L"%ls\\sub\\deep.txt", root); type(d, t); press(d, IDOK); }
static void a_gone(HWND d) { (void)d; SendMessageW(top, WM_CLOSE, 0, 0); }
static void a_quit(HWND d) { PostThreadMessageW(GetWindowThreadProcessId(d, NULL), WM_QUIT, 77, 0); }
static DWORD WINAPI on_thread(LPVOID p) { (void)p; return GetOpenFileNameW(&o); }

static DWORD WINAPI far_owner(LPVOID ready) { MSG m; far_top = make(NULL); SetEvent(ready); while (GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m); return 0; }
static DWORD WINAPI tell(LPVOID id) { return PostThreadMessageW((DWORD)(ULONG_PTR)id, WM_APP + 1, 5, 6) ? 1 : 100 + GetLastError(); }
static DWORD WINAPI echo(LPVOID ready) { MSG m; PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE); SetEvent(ready); GetMessageW(&m, NULL, 0, 0); if (m.message == WM_APP + 2) SetEvent(ready); return 0; }
/* Messages for threads without a window: the first one, and one whose handle is closed. */
static void threads(void) {
    MSG m;
    DWORD r = 0, id;
    PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE); /* makes the queue */
    HANDLE t = CreateThread(NULL, 0, tell, (LPVOID)(ULONG_PTR)GetCurrentThreadId(), 0, NULL), ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(WaitForSingleObject(t, 10000) == WAIT_OBJECT_0 && GetExitCodeThread(t, &r) && r == 1);
    CHECK(PeekMessageW(&m, NULL, 0, 0, PM_REMOVE) && !m.hwnd && m.message == WM_APP + 1 && m.wParam == 5 && m.lParam == 6);
    CloseHandle(t);
    CloseHandle(CreateThread(NULL, 0, echo, ready, 0, &id));
    CHECK(WaitForSingleObject(ready, 10000) == WAIT_OBJECT_0);
    CHECK(PostThreadMessageW(id, WM_APP + 2, 0, 0) && WaitForSingleObject(ready, 10000) == WAIT_OBJECT_0);
    CloseHandle(ready);
    SetLastError(0);
    CHECK(!PostThreadMessageW(3, WM_APP, 0, 0) && GetLastError() == ERROR_INVALID_THREAD_ID);
}

static void put(const WCHAR *name) { WCHAR t[600]; swprintf(t, 600, L"%ls\\%ls", root, name); HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CHECK(f != INVALID_HANDLE_VALUE); CloseHandle(f); }
static void rid(const WCHAR *name) { WCHAR t[600]; swprintf(t, 600, L"%ls\\%ls", root, name); if (!DeleteFileW(t)) RemoveDirectoryW(t); }
static void start(void) {
    WCHAR t[MAX_PATH];
    GetTempPathW(MAX_PATH, t);
    swprintf(root, MAX_PATH, L"%lspsdlg%lu", t, GetCurrentProcessId());
    CreateDirectoryW(root, NULL);
    swprintf(t, MAX_PATH, L"%ls\\sub", root);
    CreateDirectoryW(t, NULL);
    put(L"one.txt"); put(L"two.md"); put(L"pic.png"); put(L"sub\\deep.txt");
    WNDCLASSW k = {.lpfnWndProc = proc, .lpszClassName = L"Dlg"};
    RegisterClassW(&k);
    top = make(NULL);
}
static void finish(void) { rid(L"sub\\deep.txt"); rid(L"sub"); rid(L"one.txt"); rid(L"two.md"); rid(L"pic.png"); CHECK(RemoveDirectoryW(root)); }

int main(int argc, char **argv) {
    MSG m;
    threads();
    start();
    GetCurrentDirectoryW(MAX_PATH, place);
    fresh();
    if (argc > 1 && !strcmp(argv[1], "show")) { wcscpy(file, L"one.txt"); BOOL r = GetOpenFileNameW(&o); finish(); return r || bad; }

    /* Cancelled in each way there is: no file, no error, and the owner is usable again. */
    o.lpstrTitle = L"Choose";
    CHECK(!ask(a_cancel) && before && !CommDlgExtendedError() && !file[0]);
    CHECK(IsWindowEnabled(top) && enabled == 1 && moved == 2 && GetActiveWindow() == top);
    other = make(NULL); /* takes the place of the dialog, but not its messages */
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    CHECK(IsWindow(other) && !commands);
    DestroyWindow(other);
    static const Answer no[] = {a_close, a_send_close, a_button, a_escape, a_empty};
    for (int i = 0; i < 5; i++) { fresh(); CHECK(!ask(no[i]) && !CommDlgExtendedError() && !file[0] && IsWindowEnabled(top)); }
    fresh();
    wcscpy(file, L"one.txt");
    CHECK(!ask(a_wait) && !wcscmp(file, L"one.txt"));
    EnableWindow(top, FALSE); /* it was not the dialog that disabled it */
    fresh();
    CHECK(!ask(a_close) && !IsWindowEnabled(top));
    EnableWindow(top, TRUE);

    /* A file that is typed. */
    WCHAR now[MAX_PATH];
    fresh();
    o.lpstrFileTitle = title; o.nMaxFileTitle = 64;
    CHECK(ask(a_type) && is(L"one.txt") && !_wcsicmp(title, L"one.txt"));
    CHECK(!_wcsicmp(file + o.nFileOffset, L"one.txt") && !_wcsicmp(file + o.nFileExtension, L"txt") && o.nFilterIndex == 1);
    GetCurrentDirectoryW(MAX_PATH, now);
    CHECK(!wcscmp(now, place));
    fresh();
    CHECK(ask(a_missing) && is(L"one.txt"));
    fresh();
    CHECK(ask(a_full) && is(L"sub\\deep.txt"));
    fresh();
    o.lpstrDefExt = L"txt";
    CHECK(ask(a_one) && is(L"one.txt") && !(o.Flags & OFN_EXTENSIONDIFFERENT));
    fresh();
    o.lpstrDefExt = L"dat"; o.Flags = OFN_CREATEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    CHECK(ask(a_new) && is(L"fresh.dat"));

    /* A file from the list, by way of folders and file types. */
    fresh();
    CHECK(ask(a_list) && is(L"sub\\deep.txt") && o.nFilterIndex == 3);

    /* The current directory follows unless it must not. */
    fresh();
    o.Flags &= ~OFN_NOCHANGEDIR;
    CHECK(ask(a_full));
    GetCurrentDirectoryW(MAX_PATH, now);
    CHECK(wcslen(now) > 4 && !_wcsicmp(now + wcslen(now) - 4, L"\\sub"));
    SetCurrentDirectoryW(place);

    /* What cannot work says so. */
    fresh();
    o.nMaxFile = 5;
    CHECK(!ask(a_full) && CommDlgExtendedError() == FNERR_BUFFERTOOSMALL && file[0] == wcslen(root) + 14);
    fresh();
    o.lStructSize = 7;
    CHECK(!GetOpenFileNameW(&o) && CommDlgExtendedError() == CDERR_STRUCTSIZE);
    fresh();
    wcscpy(file, L"a|b");
    CHECK(!GetOpenFileNameW(&o) && CommDlgExtendedError() == FNERR_INVALIDFILENAME);
    fresh();
    o.hwndOwner = (HWND)(ULONG_PTR)0x7770;
    CHECK(!GetOpenFileNameW(&o) && CommDlgExtendedError() == CDERR_DIALOGFAILURE);

    /* On a thread with no window, which nothing owns. */
    fresh();
    o.hwndOwner = NULL;
    HANDLE t = CreateThread(NULL, 0, on_thread, NULL, 0, NULL);
    DWORD r = 0;
    HWND d = shown();
    CHECK(d && !GetWindow(d, GW_OWNER) && IsWindowEnabled(top));
    if (d) a_full(d);
    CHECK(WaitForSingleObject(t, 10000) == WAIT_OBJECT_0 && GetExitCodeThread(t, &r) && r == 1 && is(L"sub\\deep.txt"));

    /* The end of the program is not swallowed. */
    fresh();
    CHECK(!ask(a_quit) && IsWindowEnabled(top));
    CHECK(!GetMessageW(&m, NULL, 0, 0) && m.message == WM_QUIT && m.wParam == 77);

    /* The dialog goes with its owner. */
    fresh();
    d = NULL;
    CHECK(!ask(a_gone) && !IsWindow(top) && EnumWindows(find, (LPARAM)&d) && !d);

    /* Also when the owner belongs to another thread and takes its time to go. */
    HANDLE ready = CreateEventW(NULL, FALSE, FALSE, NULL), a = CreateThread(NULL, 0, far_owner, ready, 0, NULL);
    CHECK(WaitForSingleObject(ready, 10000) == WAIT_OBJECT_0);
    fresh();
    o.hwndOwner = far_top;
    t = CreateThread(NULL, 0, on_thread, NULL, 0, NULL);
    d = shown();
    CHECK(d && GetWindow(d, GW_OWNER) == far_top);
    Sleep(50); /* it waits now */
    PostMessageW(far_top, WM_CLOSE, 0, 0);
    r = 1;
    CHECK(WaitForSingleObject(t, 5000) == WAIT_OBJECT_0 && GetExitCodeThread(t, &r) && !r && !IsWindow(d) && !IsWindow(far_top));
    CHECK(WaitForSingleObject(a, 5000) == WAIT_OBJECT_0);
    finish();
    if (!bad) printf("file dialogs work\n");
    return bad;
}
