/* A window that paints shapes, text and a button. */
#include <windows.h>
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE:
        CreateWindowExW(0, L"BUTTON", L"Press", WS_CHILD | WS_VISIBLE, 20, 150, 90, 28, h, (HMENU)7, NULL, NULL);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT p;
        HDC d = BeginPaint(h, &p);
        RECT r;
        GetClientRect(h, &r);
        HBRUSH b = CreateSolidBrush(RGB(32, 64, 128));
        FillRect(d, &r, b);
        DeleteObject(b);
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 200, 0));
        HGDIOBJ old = SelectObject(d, pen);
        MoveToEx(d, 10, 10, NULL);
        LineTo(d, 290, 10);
        Rectangle(d, 200, 130, 280, 180);
        SelectObject(d, old);
        DeleteObject(pen);
        SetBkMode(d, TRANSPARENT);
        SetTextColor(d, RGB(255, 255, 255));
        HFONT f = CreateFontW(-24, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");
        old = SelectObject(d, f);
        DrawTextW(d, L"Hello, window", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(d, old);
        DeleteObject(f);
        HDC mem = CreateCompatibleDC(d);
        HBITMAP bm = CreateCompatibleBitmap(d, 20, 20);
        old = SelectObject(mem, bm);
        RECT q = {0, 0, 20, 20};
        FillRect(mem, &q, (HBRUSH)GetStockObject(WHITE_BRUSH));
        SetPixel(mem, 5, 5, RGB(255, 0, 0));
        BitBlt(d, 20, 30, 20, 20, mem, 0, 0, SRCCOPY);
        if (GetPixel(d, 25, 35) != RGB(255, 0, 0)) ExitProcess(9);
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        EndPaint(h, &p);
        SetTimer(h, 1, 30, NULL);
        return 0;
    }
    case WM_TIMER: DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(5); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE i, HINSTANCE p, PWSTR c, int s) {
    (void)p; (void)c;
    WNDCLASSEXW k = {.cbSize = sizeof k, .lpfnWndProc = proc, .hInstance = i, .lpszClassName = L"Sample", .hCursor = LoadCursorW(NULL, (PCWSTR)IDC_ARROW)};
    if (!RegisterClassExW(&k)) return 1;
    HWND h = CreateWindowExW(0, L"Sample", L"Sample window", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 320, 240, NULL, NULL, i, NULL);
    if (!h) return 2;
    ShowWindow(h, s);
    UpdateWindow(h);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return (int)m.wParam;
}
