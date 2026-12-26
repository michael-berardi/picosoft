/* Window states, owners, accelerators, menus, dropped files and memory streams, without a screen. */
#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <stdio.h>
static int bad, sizes[3], command, refs = 1;
static LPARAM last_size;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_SIZE && w < 3) { sizes[w]++; last_size = l; }
    if (m == WM_COMMAND) command = (int)w;
    return DefWindowProcW(h, m, w, l);
}
static HRESULT STDMETHODCALLTYPE t_qi(IDropTarget *t, REFIID r, void **o) { (void)t; (void)r; *o = NULL; return E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE t_add(IDropTarget *t) { (void)t; return (ULONG)++refs; }
static ULONG STDMETHODCALLTYPE t_rel(IDropTarget *t) { (void)t; return (ULONG)--refs; }
static HWND make(DWORD style, HWND parent) { return CreateWindowExW(0, L"Gui", L"w", style, 100, 120, 400, 300, parent, NULL, NULL, NULL); }
static BOOL CALLBACK find(HWND h, LPARAM l) { if (h == *(HWND *)l) *(HWND *)l = NULL; return TRUE; }

static void windows_(void) {
    RECT a, b;
    WINDOWPLACEMENT p = {.length = sizeof p};
    HWND h = make(WS_OVERLAPPEDWINDOW, NULL), own, c1, c2, only, seen;
    GetWindowRect(h, &a);
    ShowWindow(h, SW_SHOW);
    CHECK(!IsZoomed(h) && !IsIconic(h));
    ShowWindow(h, SW_MAXIMIZE);
    CHECK(IsZoomed(h) && !IsIconic(h) && sizes[SIZE_MAXIMIZED] == 1 && LOWORD(last_size) == 1920);
    CHECK(GetWindowLongW(h, GWL_STYLE) & WS_MAXIMIZE);
    CHECK(GetWindowPlacement(h, &p) && p.showCmd == SW_SHOWMAXIMIZED && EqualRect(&p.rcNormalPosition, &a));
    ShowWindow(h, SW_MINIMIZE);
    CHECK(IsIconic(h) && !IsZoomed(h) && IsWindowVisible(h) && sizes[SIZE_MINIMIZED] == 1 && !last_size && GetActiveWindow() != h);
    ShowWindow(h, SW_RESTORE);
    CHECK(IsZoomed(h) && GetActiveWindow() == h);
    SendMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0);
    GetWindowRect(h, &b);
    CHECK(!IsZoomed(h) && EqualRect(&a, &b) && !(GetWindowLongW(h, GWL_STYLE) & (WS_MAXIMIZE | WS_MINIMIZE)));
    own = make(WS_POPUP, h);
    c1 = make(WS_CHILD, h); c2 = make(WS_CHILD, h);
    CHECK(GetWindow(own, GW_OWNER) == h && !GetWindow(h, GW_OWNER) && !GetWindow(c1, GW_OWNER));
    CHECK(GetWindow(h, GW_CHILD) == c1 && GetWindow(c1, GW_HWNDNEXT) == c2 && GetWindow(c2, GW_HWNDPREV) == c1);
    CHECK(GetWindow(c2, GW_HWNDFIRST) == c1 && GetWindow(c1, GW_HWNDLAST) == c2 && !GetWindow(c2, GW_HWNDNEXT) && !GetWindow(c1, GW_HWNDPREV));
    only = seen = make(0, HWND_MESSAGE);
    EnumWindows(find, (LPARAM)&seen);
    CHECK(only && seen == only);
    own = make(WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_MAXIMIZE, NULL);
    CHECK(IsZoomed(own));
}
static void keys(void) {
    HWND h = make(WS_OVERLAPPEDWINDOW, NULL);
    BYTE k[256] = {0}, got[256];
    ACCEL a[3] = {{FVIRTKEY | FCONTROL, 'T', 41}, {FVIRTKEY | FCONTROL | FSHIFT, 'T', 42}, {0, 'x', 43}}, out[3];
    HACCEL t = CreateAcceleratorTableW(a, 3);
    MSG m = {.hwnd = h, .message = WM_KEYDOWN, .wParam = 'T'};
    CHECK(t && CopyAcceleratorTableW(t, NULL, 0) == 3 && CopyAcceleratorTableW(t, out, 3) == 3 && out[1].cmd == 42);
    CHECK(!TranslateAcceleratorW(h, t, &m) && !command);
    k[VK_CONTROL] = 0x80; k[VK_CAPITAL] = 1;
    CHECK(SetKeyboardState(k) && GetKeyboardState(got) && !memcmp(k, got, 256));
    CHECK(GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_CAPITAL) == 1 && !GetKeyState('T'));
    CHECK(TranslateAcceleratorW(h, t, &m) && command == MAKELONG(41, 1));
    k[VK_SHIFT] = 0x80; SetKeyboardState(k);
    CHECK(TranslateAcceleratorW(h, t, &m) && LOWORD(command) == 42);
    m.message = WM_CHAR; m.wParam = 'x';
    CHECK(TranslateAcceleratorW(h, t, &m) && LOWORD(command) == 43);
    m.wParam = 'y';
    CHECK(!TranslateAcceleratorW(h, t, &m));
    CHECK(DestroyAcceleratorTable(t) && !DestroyAcceleratorTable(t) && !TranslateAcceleratorW(h, t, &m));
    CHECK(VkKeyScanA('a') == 'A' && VkKeyScanW(L'A') == (0x100 | 'A') && VkKeyScanA('?') == (0x100 | VK_OEM_2) && VkKeyScanA(';') == VK_OEM_1 && VkKeyScanW(0x4E2D) == -1);
}
static void drops(void) {
    static const WCHAR list[] = L"C:\\a b.txt\0C:\\caf\x00e9.png\0";
    static const IDropTargetVtbl v = {.QueryInterface = t_qi, .AddRef = t_add, .Release = t_rel};
    IDropTarget t = {(IDropTargetVtbl *)&v};
    HWND h = make(WS_OVERLAPPEDWINDOW, NULL);
    HGLOBAL g = GlobalAlloc(GHND, sizeof(DROPFILES) + sizeof list);
    DROPFILES *d = GlobalLock(g);
    STGMEDIUM s = {.tymed = TYMED_HGLOBAL, .hGlobal = g};
    WCHAR w[32];
    char n[32];
    POINT p;
    d->pFiles = sizeof *d; d->fWide = TRUE; d->pt.x = 7; d->pt.y = 9;
    memcpy(d + 1, list, sizeof list);
    CHECK(DragQueryFileW((HDROP)d, 0xFFFFFFFF, NULL, 0) == 2 && DragQueryFileW((HDROP)d, 1, NULL, 0) == 11);
    CHECK(DragQueryFileW((HDROP)d, 0, w, 32) == 10 && !lstrcmpW(w, L"C:\\a b.txt") && !DragQueryFileW((HDROP)d, 2, w, 32));
    CHECK(DragQueryFileW((HDROP)d, 0, w, 5) == 4 && !lstrcmpW(w, L"C:\\a"));
    CHECK(DragQueryFileA((HDROP)d, 0, n, 32) == 10 && !strcmp(n, "C:\\a b.txt"));
    CHECK(DragQueryPoint((HDROP)d, &p) && p.x == 7 && p.y == 9);
    ReleaseStgMedium(&s);
    CHECK(s.tymed == TYMED_NULL);
    CHECK(RevokeDragDrop(h) == DRAGDROP_E_NOTREGISTERED && RegisterDragDrop(NULL, &t) == DRAGDROP_E_INVALIDHWND);
    CHECK(RegisterDragDrop(h, &t) == S_OK && refs == 2 && RegisterDragDrop(h, &t) == DRAGDROP_E_ALREADYREGISTERED);
    CHECK(RevokeDragDrop(h) == S_OK && refs == 1);
}
static void streams(void) {
    IStream *a = SHCreateMemStream((const BYTE *)"hello", 5), *b = NULL, *o = SHCreateMemStream(NULL, 0);
    IUnknown *u = NULL;
    char t[16] = "";
    ULONG n = 0;
    LARGE_INTEGER z = {.QuadPart = 0}, back = {.QuadPart = -1};
    ULARGE_INTEGER at, all = {.QuadPart = 100}, rd, wr;
    STATSTG s;
    CHECK(a && o && IStream_Read(a, t, 2, &n) == S_OK && n == 2 && !memcmp(t, "he", 2));
    CHECK(IStream_Clone(a, &b) == S_OK && IStream_Read(b, t, 9, &n) == S_FALSE && n == 3 && !memcmp(t, "llo", 3));
    CHECK(IStream_CopyTo(a, o, all, &rd, &wr) == S_OK && rd.QuadPart == 3 && wr.QuadPart == 3);
    CHECK(IStream_Write(o, "!!", 2, &n) == S_OK && n == 2 && IStream_Stat(o, &s, STATFLAG_NONAME) == S_OK && s.cbSize.QuadPart == 5);
    CHECK(IStream_Seek(o, z, STREAM_SEEK_SET, &at) == S_OK && !at.QuadPart && IStream_Read(o, t, 5, &n) == S_OK && !memcmp(t, "llo!!", 5));
    CHECK(IStream_Seek(o, back, STREAM_SEEK_SET, NULL) == STG_E_INVALIDFUNCTION);
    CHECK(IStream_QueryInterface(a, &IID_IUnknown, (void **)&u) == S_OK && u && IUnknown_Release(u) == 1);
    CHECK(IStream_QueryInterface(a, &IID_IDropTarget, (void **)&u) == E_NOINTERFACE && !u);
    CHECK(!IStream_Release(a) && !IStream_Release(b) && !IStream_Release(o));
}
int main(void) {
    static const BYTE junk[64] = {1, 2, 3};
    WNDCLASSEXW k = {.cbSize = sizeof k, .lpfnWndProc = proc, .lpszClassName = L"Gui"};
    WCHAR p[32] = L"C:\\dir.d\\file.tar.gz", s[5];
    CHECK(RegisterClassExW(&k) && OleInitialize(NULL) == S_OK);
    windows_();
    keys();
    drops();
    streams();
    for (int i = 0; i < 600; i++) { HMENU m = CreatePopupMenu(), q = CreatePopupMenu(); if (!m || !q || !AppendMenuW(m, MF_POPUP, (UINT_PTR)q, L"More") || !DestroyMenu(m)) { CHECK(!"a menu frees its submenus"); break; } }
    CHECK(!CreateIconFromResourceEx((BYTE *)junk, sizeof junk, TRUE, 0x30000, 16, 16, 0));
    PathStripPathW(p); PathRemoveExtensionW(p);
    CHECK(!lstrcmpW(p, L"file.tar"));
    CHECK(!StrCmpNIW(L"HTTPS://x", L"https://y", 8) && StrCmpNIW(L"http://", L"https://", 8) && StrCmpNW(L"A", L"a", 1));
    CHECK(lstrcpynW(s, L"abcdefg", 5) == s && !lstrcmpW(s, L"abcd"));
    if (!bad) puts("all checks passed");
    return bad;
}
