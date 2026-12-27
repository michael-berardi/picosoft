/* Regression tests for GDI charset/regions/text, dialogs, menus, common controls,
 * window subclassing, IFileDialog/IFileDialogCustomize, INI files, threadpool, and shlwapi. */
#define COBJMACROS
#define _WIN32_IE 0x0600
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <wininet.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("gui_ext line %d: %s (err=%lu)\n", __LINE__, #x, GetLastError()); ExitProcess(1); } } while (0)

static volatile LONG g_sub_hits = 0;
static LRESULT CALLBACK my_subclass(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR ref) {
    if (m == WM_USER + 77 && id == 42 && ref == 0x1234) {
        InterlockedIncrement(&g_sub_hits);
        return 0xBEEF;
    }
    return DefSubclassProc(h, m, w, l);
}

static volatile LONG g_tp_ran = 0;
static VOID CALLBACK tp_cb(PTP_CALLBACK_INSTANCE inst, PVOID ctx, PTP_WORK work) {
    (void)inst; (void)work;
    if ((ULONG_PTR)ctx == 0xCAFE && GetCurrentThreadId() && GetThreadId(GetCurrentThread()) == GetCurrentThreadId()) InterlockedIncrement(&g_tp_ran);
}

static INT_PTR CALLBACK test_dlg_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    (void)w; (void)l;
    if (m == WM_INITDIALOG) {
        SetDlgItemInt(h, 201, 1337, FALSE);
        CheckDlgButton(h, 202, BST_CHECKED);
        return TRUE;
    }
    return FALSE;
}

int main(void) {
    /* 1. TranslateCharsetInfo */
    CHARSETINFO ci = {0};
    CHECK(TranslateCharsetInfo((DWORD *)(UINT_PTR)ANSI_CHARSET, &ci, TCI_SRCCHARSET));
    CHECK(ci.ciCharset == ANSI_CHARSET && ci.ciACP == 1252);
    memset(&ci, 0, sizeof ci);
    CHECK(TranslateCharsetInfo((DWORD *)(UINT_PTR)932, &ci, TCI_SRCCODEPAGE));
    CHECK(ci.ciCharset == SHIFTJIS_CHARSET && ci.ciACP == 932);

    /* 2. GDI: ExtCreatePen, GetTextExtentExPointW, GetCurrentObject, CombineRgn, ExcludeClipRect, SetWindowOrgEx, GetROP2, SetDCBrushColor */
    HDC hdc = CreateCompatibleDC(NULL);
    CHECK(hdc != NULL);
    HBITMAP hbm = CreateCompatibleBitmap(hdc, 64, 64);
    HGDIOBJ old_bm = SelectObject(hdc, hbm);
    CHECK(GetCurrentObject(hdc, OBJ_BITMAP) == hbm);
    LOGBRUSH lb = {BS_SOLID, RGB(10, 20, 30), 0};
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID, 2, &lb, 0, NULL);
    CHECK(pen != NULL);
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    CHECK(GetCurrentObject(hdc, OBJ_PEN) == pen);
    SelectObject(hdc, old_pen);
    DeleteObject(pen);

    INT fit = 0, dx[16] = {0};
    SIZE sz = {0};
    CHECK(GetTextExtentExPointW(hdc, L"Hello", 5, 1000, &fit, dx, &sz));
    CHECK(fit == 5 && sz.cx > 0 && sz.cy > 0 && dx[4] >= dx[0]);
    INT widths[4] = {0};
    CHECK(GetCharWidth32W(hdc, 'A', 'D', widths) && widths[0] > 0);

    HRGN r1 = CreateRectRgn(0, 0, 40, 40), r2 = CreateRectRgn(20, 20, 60, 60), r3 = CreateRectRgn(0, 0, 0, 0);
    CHECK(CombineRgn(r3, r1, r2, RGN_AND) == SIMPLEREGION);
    SelectClipRgn(hdc, r3);
    HRGN r4 = CreateRectRgn(0, 0, 0, 0);
    CHECK(GetClipRgn(hdc, r4) == 1);
    RECT test_rc = {25, 25, 35, 35};
    CHECK(RectVisible(hdc, &test_rc));
    CHECK(ExcludeClipRect(hdc, 20, 20, 40, 30) != ERROR);
    POINT pt = {10, 20}, old_org = {0};
    CHECK(SetWindowOrgEx(hdc, 5, 7, &old_org));
    CHECK(DPtoLP(hdc, &pt, 1) && pt.x == 15 && pt.y == 27);
    CHECK(SetROP2(hdc, R2_NOT) == R2_COPYPEN && GetROP2(hdc) == R2_NOT);
    CHECK(SetDCBrushColor(hdc, RGB(1, 2, 3)) != CLR_INVALID);
    DeleteObject(r1); DeleteObject(r2); DeleteObject(r3); DeleteObject(r4);
    SelectObject(hdc, old_bm);
    DeleteObject(hbm);
    DeleteDC(hdc);

    /* 3. Window Properties, Subclassing & Scrollbars */
    HWND hw = CreateWindowExW(0, L"STATIC", L"Main", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    CHECK(hw != NULL);
    CHECK(SetPropW(hw, L"MyKey", (HANDLE)(UINT_PTR)0x55AA));
    CHECK(GetPropW(hw, L"MyKey") == (HANDLE)(UINT_PTR)0x55AA);
    CHECK(RemovePropW(hw, L"MyKey") == (HANDLE)(UINT_PTR)0x55AA);
    CHECK(GetPropW(hw, L"MyKey") == NULL);

    CHECK(SetWindowSubclass(hw, my_subclass, 42, 0x1234));
    DWORD_PTR out_ref = 0;
    CHECK(GetWindowSubclass(hw, my_subclass, 42, &out_ref) && out_ref == 0x1234);
    CHECK(SendMessageW(hw, WM_USER + 77, 0, 0) == 0xBEEF && g_sub_hits == 1);
    CHECK(RemoveWindowSubclass(hw, my_subclass, 42));
    CHECK(SendMessageW(hw, WM_USER + 77, 0, 0) == 0);

    SCROLLINFO si = {.cbSize = sizeof si, .fMask = SIF_ALL, .nMin = 0, .nMax = 100, .nPage = 20, .nPos = 15};
    SetScrollInfo(hw, SB_VERT, &si, FALSE);
    SCROLLINFO si2 = {.cbSize = sizeof si2, .fMask = SIF_ALL};
    CHECK(GetScrollInfo(hw, SB_VERT, &si2) && si2.nMax == 100 && si2.nPage == 20 && si2.nPos == 15);

    /* 4. Common Controls: ImageList, StatusBar, Toolbar, Tab, TreeView, ListView, ReBar */
    HIMAGELIST il = ImageList_Create(16, 16, ILC_COLOR32 | ILC_MASK, 4, 4);
    CHECK(il != NULL);
    HDC sdc = CreateCompatibleDC(NULL);
    HBITMAP ib = CreateCompatibleBitmap(sdc, 32, 16);
    CHECK(ImageList_AddMasked(il, ib, RGB(255, 0, 255)) == 0);
    CHECK(ImageList_GetImageCount(il) == 2);
    int cx = 0, cy = 0;
    CHECK(ImageList_GetIconSize(il, &cx, &cy) && cx == 16 && cy == 16);
    DeleteObject(ib); DeleteDC(sdc);

    HWND sb = CreateStatusWindowW(WS_CHILD | WS_VISIBLE, L"Ready", hw, 500);
    CHECK(sb != NULL);
    INT parts[2] = {150, -1};
    SendMessageW(sb, SB_SETPARTS, 2, (LPARAM)parts);
    SendMessageW(sb, SB_SETTEXTW, 1, (LPARAM)L"UTF-8");
    WCHAR sb_txt[32] = {0};
    SendMessageW(sb, SB_GETTEXTW, 1, (LPARAM)sb_txt);
    CHECK(wcscmp(sb_txt, L"UTF-8") == 0);

    HWND tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 300, 200, hw, (HMENU)501, NULL, NULL);
    TCITEMW tci = {.mask = TCIF_TEXT | TCIF_PARAM, .pszText = L"TabOne", .lParam = 0x7777};
    CHECK(SendMessageW(tab, TCM_INSERTITEMW, 0, (LPARAM)&tci) == 0);
    WCHAR tab_buf[32] = {0};
    TCITEMW tci2 = {.mask = TCIF_TEXT | TCIF_PARAM, .pszText = tab_buf, .cchTextMax = 32};
    CHECK(SendMessageW(tab, TCM_GETITEMW, 0, (LPARAM)&tci2) && tci2.lParam == 0x7777 && wcscmp(tab_buf, L"TabOne") == 0);

    HWND tv = CreateWindowExW(0, WC_TREEVIEWW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 150, 200, hw, (HMENU)502, NULL, NULL);
    TVINSERTSTRUCTW tvis = {.hParent = TVI_ROOT, .item = {.mask = TVIF_TEXT | TVIF_PARAM, .pszText = L"Session", .lParam = 99}};
    HTREEITEM ti = (HTREEITEM)SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&tvis);
    CHECK(ti != NULL && SendMessageW(tv, TVM_GETCOUNT, 0, 0) == 1);

    HWND lv = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | LVS_REPORT, 0, 0, 200, 200, hw, (HMENU)503, NULL, NULL);
    LVCOLUMNW lvc = {.mask = LVCF_TEXT | LVCF_WIDTH, .cx = 120, .pszText = L"Name"};
    CHECK(SendMessageW(lv, LVM_INSERTCOLUMNW, 0, (LPARAM)&lvc) == 0);
    LVCOLUMNW lvc2 = {.mask = LVCF_WIDTH | LVCF_ORDER};
    CHECK(SendMessageW(lv, LVM_GETCOLUMNW, 0, (LPARAM)&lvc2) && lvc2.cx == 120 && lvc2.iOrder == 0);
    LVITEMW lvi = {.mask = LVIF_TEXT, .iItem = 0, .pszText = L"readme.txt"};
    CHECK(SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&lvi) == 0);
    CHECK(SendMessageW(lv, LVM_GETITEMCOUNT, 0, 0) == 1);

    ImageList_Destroy(il);

    /* 5. Menus: InsertMenuItemW, GetMenuItemInfoW, GetMenuStringW, RemoveMenu */
    HMENU hm = CreateMenu();
    MENUITEMINFOW mii = {.cbSize = sizeof mii, .fMask = MIIM_ID | MIIM_STRING, .wID = 1001, .dwTypeData = L"&File"};
    CHECK(InsertMenuItemW(hm, 0, TRUE, &mii));
    CHECK(GetMenuItemID(hm, 0) == 1001);
    WCHAR mtxt[32] = {0};
    CHECK(GetMenuStringW(hm, 1001, mtxt, 32, MF_BYCOMMAND) == 5 && wcscmp(mtxt, L"&File") == 0);
    CHECK(RemoveMenu(hm, 0, MF_BYPOSITION) && GetMenuItemCount(hm) == 0);
    DestroyMenu(hm);

    /* 6. In-memory Dialog (CreateDialogIndirectParamW) */
    #pragma pack(push, 2)
    struct {
        DLGTEMPLATE dt;
        WORD menu, cls, title;
        DLGITEMTEMPLATE it1;
        WORD c1a, c1b, t1, d1;
        WORD pad2;
        DLGITEMTEMPLATE it2;
        WORD c2a, c2b, t2, d2;
    } tpl;
    #pragma pack(pop)
    memset(&tpl, 0, sizeof tpl);
    tpl.dt.style = WS_POPUP | WS_CAPTION;
    tpl.dt.cdit = 2;
    tpl.dt.cx = 120; tpl.dt.cy = 80;
    tpl.it1.style = WS_CHILD | WS_VISIBLE;
    tpl.it1.x = 10; tpl.it1.y = 10; tpl.it1.cx = 60; tpl.it1.cy = 14; tpl.it1.id = 201;
    tpl.c1a = 0xFFFF; tpl.c1b = 0x0081; /* EDIT */
    tpl.it2.style = WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX;
    tpl.it2.x = 10; tpl.it2.y = 30; tpl.it2.cx = 60; tpl.it2.cy = 14; tpl.it2.id = 202;
    tpl.c2a = 0xFFFF; tpl.c2b = 0x0080; /* BUTTON */
    HWND hdlg = CreateDialogIndirectParamW(NULL, &tpl.dt, hw, test_dlg_proc, 0);
    CHECK(hdlg != NULL);
    BOOL ok = FALSE;
    CHECK(GetDlgItemInt(hdlg, 201, &ok, FALSE) == 1337 && ok);
    CHECK(IsDlgButtonChecked(hdlg, 202) == BST_CHECKED);
    RECT dr = {0, 0, 40, 20};
    CHECK(MapDialogRect(hdlg, &dr) && dr.right > 40 && dr.bottom > 20);
    CHECK(GetDialogBaseUnits() != 0);
    DestroyWindow(hdlg);
    DestroyWindow(hw);

    /* 7. COM IFileDialog via IID_IFileDialog + IFileDialogCustomize + Advise */
    CHECK(SUCCEEDED(CoInitialize(NULL)));
    IFileDialog *pfd = NULL;
    CHECK(SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&pfd)));
    IFileDialogCustomize *cust = NULL;
    CHECK(SUCCEEDED(IFileDialog_QueryInterface(pfd, &IID_IFileDialogCustomize, (void **)&cust)));
    CHECK(SUCCEEDED(IFileDialogCustomize_AddCheckButton(cust, 10, L"Read only", TRUE)));
    BOOL chk = FALSE;
    CHECK(SUCCEEDED(IFileDialogCustomize_GetCheckButtonState(cust, 10, &chk)) && chk == TRUE);
    CHECK(SUCCEEDED(IFileDialogCustomize_SetCheckButtonState(cust, 10, FALSE)));
    CHECK(SUCCEEDED(IFileDialogCustomize_GetCheckButtonState(cust, 10, &chk)) && chk == FALSE);
    IFileDialogCustomize_Release(cust);
    IFileDialog_Release(pfd);
    CoUninitialize();

    /* 8. INI files */
    CHECK(WritePrivateProfileStringW(L"Editor", L"Font", L"Consolas", L".\\gui_ext_test.ini"));
    CHECK(WritePrivateProfileStringW(L"Editor", L"TabSize", L"4", L".\\gui_ext_test.ini"));
    WCHAR ini_val[64] = {0};
    CHECK(GetPrivateProfileStringW(L"Editor", L"Font", L"Arial", ini_val, 64, L".\\gui_ext_test.ini") == 8);
    CHECK(wcscmp(ini_val, L"Consolas") == 0);
    CHECK(GetPrivateProfileIntW(L"Editor", L"TabSize", 8, L".\\gui_ext_test.ini") == 4);
    DeleteFileW(L".\\gui_ext_test.ini");

    /* 9. Threadpool Work */
    PTP_WORK work = CreateThreadpoolWork(tp_cb, (PVOID)(ULONG_PTR)0xCAFE, NULL);
    CHECK(work != NULL);
    SubmitThreadpoolWork(work);
    WaitForThreadpoolWorkCallbacks(work, FALSE);
    CloseThreadpoolWork(work);
    CHECK(g_tp_ran == 1);

    /* 10. shlwapi, IsTextUnicode, Date/Time, InternetCrackUrlW */
    CHECK(StrCmpLogicalW(L"file2.txt", L"file10.txt") < 0);
    WCHAR canon[MAX_PATH] = {0};
    CHECK(PathCanonicalizeW(canon, L"C:\\foo\\bar\\..\\baz.txt") && wcscmp(canon, L"C:\\foo\\baz.txt") == 0);
    CHECK(PathMatchSpecW(L"notes.txt", L"*.c;*.txt"));
    CHECK(!PathMatchSpecW(L"notes.md", L"*.c;*.txt"));
    WORD h = 0, l = 0, s = 0;
    ColorRGBToHLS(RGB(255, 0, 0), &h, &l, &s);
    CHECK(ColorHLSToRGB(h, l, s) == RGB(255, 0, 0));
    WCHAR date_buf[64] = {0}, time_buf[64] = {0};
    CHECK(GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, NULL, L"yyyy-MM-dd", date_buf, 64, NULL) > 0);
    CHECK(GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, NULL, L"HH:mm:ss", time_buf, 64) > 0);
    WCHAR host[64] = {0}, path[64] = {0};
    URL_COMPONENTSW uc = {.dwStructSize = sizeof uc, .lpszHostName = host, .dwHostNameLength = 64, .lpszUrlPath = path, .dwUrlPathLength = 64};
    CHECK(InternetCrackUrlW(L"https://example.com:8443/hello", 0, 0, &uc));
    CHECK(wcscmp(host, L"example.com") == 0 && uc.nPort == 8443 && wcscmp(path, L"/hello") == 0);

    puts("gui_ext ok");
    return 0;
}
