/*
 * FNF-style meta test program for sabyOS (not shipped in the ISO).
 *
 * Mimics what the Myths of Yamaha NDLLs do under Wine:
 *   SystemParametersInfoW(SPI_SETDESKWALLPAPER), ShowWindow on
 *   Shell_TrayWnd / Progman / SHELLDLL_DefView / SysListView32,
 *   EnumWindows + ShowWindow(SW_MINIMIZE) and a game window title.
 *
 * Usage: FNF-metatest.exe <script-file>
 * Script lines (one command per line):
 *   sleep <ms>
 *   title <text>            set the test window title
 *   move <x> <y> <w> <h>    move/resize the test window
 *   wallpaper <path>        call SystemParametersInfoW (empty path clears)
 *   hide_taskbar / show_taskbar
 *   hide_icons / show_icons
 *   hide_windows / show_windows
 *   quit                    stop pumping messages and exit
 *   (a bare "exit" at end of file also ends the script)
 *
 * Build with i686-w64-mingw32-gcc-win32 -Os -s -mwindows ... -luser32 -lgdi32
 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>

static HWND g_main;
static wchar_t g_title[256] = L"FNF Meta Test";

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while (GetTickCount() < end || ms == 0) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (ms == 0) break;
        Sleep(20);
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r;
        GetClientRect(h, &r);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(240, 240, 240));
        FillRect(dc, &r, (HBRUSH)GetStockObject(DKGRAY_BRUSH));
        DrawTextW(dc, g_title, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int is_shell_window(HWND h)
{
    wchar_t cls[64];
    GetClassNameW(h, cls, 64);
    return !wcscmp(cls, L"Shell_TrayWnd") || !wcscmp(cls, L"Progman") ||
           !wcscmp(cls, L"SHELLDLL_DefView") || !wcscmp(cls, L"SysListView32") ||
           !wcscmp(cls, L"SabyOSMetaWindow");
}

static BOOL CALLBACK hide_cb(HWND h, LPARAM lp)
{
    DWORD pid = 0;
    (void)lp;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() || is_shell_window(h))
        return TRUE;
    if (!IsWindowVisible(h) || IsIconic(h))
        return TRUE;
    ShowWindow(h, SW_MINIMIZE);
    return TRUE;
}

static void do_hide_windows(void)
{
    EnumWindows(hide_cb, 0);
}

static BOOL CALLBACK show_cb(HWND h, LPARAM lp)
{
    (void)lp;
    if (IsIconic(h))
        ShowWindow(h, SW_RESTORE);
    return TRUE;
}

static void do_show_windows(void)
{
    /* Restore every window that is minimized (including our own if hidden). */
    EnumWindows(show_cb, 0);
}

static void do_icons(int show)
{
    HWND progman = FindWindowA("Progman", NULL);
    HWND defview = FindWindowExA(progman, NULL, "SHELLDLL_DefView", NULL);
    HWND listview = FindWindowExA(defview, NULL, "SysListView32", NULL);
    if (progman) ShowWindow(progman, show ? SW_SHOW : SW_HIDE);
    if (defview) ShowWindow(defview, show ? SW_SHOW : SW_HIDE);
    if (listview) ShowWindow(listview, show ? SW_SHOW : SW_HIDE);
}

static void do_taskbar(int show)
{
    HWND t = FindWindowW(L"Shell_TrayWnd", NULL);
    if (t) ShowWindow(t, show ? SW_SHOW : SW_HIDE);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    WNDCLASSEXW wc;
    FILE *f;
    char script[MAX_PATH] = "";
    wchar_t wscript[MAX_PATH];
    char line[1024];
    int quit = 0;
    (void)prev; (void)cmd; (void)show;

    if (!argv || argc < 2) return 2;
    WideCharToMultiByte(CP_UTF8, 0, argv[1], -1, script, sizeof(script), NULL, NULL);
    LocalFree(argv);
    MultiByteToWideChar(CP_UTF8, 0, script, -1, wscript, MAX_PATH);

    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.lpszClassName = L"FNFMetaTest";
    RegisterClassExW(&wc);
    g_main = CreateWindowExW(0, L"FNFMetaTest", g_title, WS_OVERLAPPEDWINDOW,
                             100, 100, 360, 140, NULL, NULL, inst, NULL);
    ShowWindow(g_main, SW_SHOW);
    UpdateWindow(g_main);
    pump(200);

    f = fopen(script, "rb");
    if (!f) return 3;
    while (!quit && fgets(line, sizeof(line), f)) {
        char *nl = strpbrk(line, "\r\n");
        if (nl) *nl = 0;
        if (!line[0] || line[0] == '#') continue;
        if (!strncmp(line, "sleep ", 6)) {
            pump((DWORD)atoi(line + 6));
        } else if (!strncmp(line, "title ", 6)) {
            MultiByteToWideChar(CP_UTF8, 0, line + 6, -1, g_title, 256);
            SetWindowTextW(g_main, g_title);
            InvalidateRect(g_main, NULL, TRUE);
        } else if (!strncmp(line, "move ", 5)) {
            int x = 0, y = 0, w = 360, h = 140;
            if (sscanf(line + 5, "%d %d %d %d", &x, &y, &w, &h) == 4)
                SetWindowPos(g_main, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        } else if (!strncmp(line, "wallpaper ", 10) || !strcmp(line, "wallpaper")) {
            wchar_t wp[1024];
            MultiByteToWideChar(CP_UTF8, 0, line + 9, -1, wp, 1024);
            SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, wp,
                                  SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        } else if (!strcmp(line, "hide_taskbar")) {
            do_taskbar(0);
        } else if (!strcmp(line, "show_taskbar")) {
            do_taskbar(1);
        } else if (!strcmp(line, "hide_icons")) {
            do_icons(0);
        } else if (!strcmp(line, "show_icons")) {
            do_icons(1);
        } else if (!strcmp(line, "hide_windows")) {
            do_hide_windows();
        } else if (!strcmp(line, "show_windows")) {
            do_show_windows();
        } else if (!strcmp(line, "quit")) {
            quit = 1;
        }
        pump(60);
    }
    fclose(f);
    if (!quit)
        pump(1200);
    DestroyWindow(g_main);
    return 0;
}
