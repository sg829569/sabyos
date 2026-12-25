/*
 * sabyOS Meta Agent (Hotfix 33)
 *
 * Small Windows helper that runs inside the same Wine profile as a game.
 * FNF "fourth wall" mods (for example Myths of Yamaha) call Windows API
 * functions to change the wallpaper, hide the taskbar, hide the desktop
 * icons and hide other windows.  Under Wine those calls have no effect on
 * the Linux desktop.  This helper gives them something to talk to:
 *
 *   - It owns fake top-level windows named "Shell_TrayWnd" (taskbar),
 *     "Progman" with the "SHELLDLL_DefView" / "SysListView32" children
 *     (desktop icons) and a small invisible canary window.  When the game
 *     hides or shows one of them with ShowWindow, the Linux bridge
 *     (sabyos-game-meta) hides or shows the LXDE panel, desktop icons and
 *     the other open windows.
 *   - It watches HKCU\Control Panel\Desktop\WallPaper (the value that
 *     SystemParametersInfoW(SPI_SETDESKWALLPAPER) writes) and reports it.
 *
 * The state is written to a small text file shared with Linux:
 *
 *   wallpaper=<Windows path or empty>
 *   taskbar=0|1
 *   icons=0|1
 *   windows=0|1
 *   seq=<number>
 *
 * Build (Debian bookworm i686 mingw-w64):
 *   i686-w64-mingw32-gcc-win32 -Os -s -mwindows -o sabyos-meta-agent.exe \
 *       sabyos-meta-agent.c -luser32 -ladvapi32
 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

static HWND g_shell, g_progman, g_defview, g_listview, g_canary;
static wchar_t g_dir[MAX_PATH];
static char g_wall[2048];
static int g_taskbar = -1, g_icons = -1, g_windows = -1;
static unsigned int g_seq;

static FILE *open_state(const wchar_t *name)
{
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%s\\%s", g_dir, name);
    path[MAX_PATH - 1] = 0;
    return _wfopen(path, L"wb");
}

static void touch_file(const wchar_t *name)
{
    FILE *f = open_state(name);
    if (f) fclose(f);
}

static void log_line(const char *text)
{
    FILE *f = open_state(L"agent.log");
    if (f) {
        fprintf(f, "%s\n", text);
        fclose(f);
    }
}

static LRESULT CALLBACK quiet_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CLOSE)
        return 0;
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void register_class(const wchar_t *name)
{
    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = quiet_proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = name;
    RegisterClassExW(&wc);
}

/* 1x1 fully transparent popup at the top left: EnumWindows and FindWindow
 * see it, the player does not.  IsWindowVisible still reports its real
 * shown/hidden state. */
static HWND make_popup(const wchar_t *cls, const wchar_t *title)
{
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED |
                                WS_EX_TRANSPARENT,
                                cls, title, WS_POPUP | WS_VISIBLE,
                                0, 0, 1, 1, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (hwnd)
        SetLayeredWindowAttributes(hwnd, 0, 0, LWA_ALPHA);
    return hwnd;
}

static void create_fake_windows(void)
{
    register_class(L"Shell_TrayWnd");
    register_class(L"Progman");
    register_class(L"SHELLDLL_DefView");
    register_class(L"SysListView32");
    register_class(L"SabyOSMetaWindow");

    g_shell = make_popup(L"Shell_TrayWnd", L"sabyOS taskbar");
    g_progman = make_popup(L"Progman", L"Program Manager");
    if (g_progman) {
        g_defview = CreateWindowExW(0, L"SHELLDLL_DefView", L"",
                                    WS_CHILD | WS_VISIBLE, 0, 0, 1, 1,
                                    g_progman, NULL, GetModuleHandleW(NULL), NULL);
        if (g_defview)
            g_listview = CreateWindowExW(0, L"SysListView32", L"FolderView",
                                         WS_CHILD | WS_VISIBLE, 0, 0, 1, 1,
                                         g_defview, NULL, GetModuleHandleW(NULL), NULL);
    }
    g_canary = make_popup(L"SabyOSMetaWindow", L"sabyOS Meta Window");
    if (g_shell) ShowWindow(g_shell, SW_SHOWNOACTIVATE);
    if (g_progman) ShowWindow(g_progman, SW_SHOWNOACTIVATE);
    if (g_canary) ShowWindow(g_canary, SW_SHOWNOACTIVATE);
}

static int shown(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return 0;
    return IsWindowVisible(hwnd) && !IsIconic(hwnd);
}

static void read_wallpaper(char *out, size_t outsz)
{
    HKEY key;
    wchar_t buf[1024];
    DWORD type = 0, size = sizeof(buf);
    out[0] = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0,
                      KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(key, L"WallPaper", NULL, &type, (LPBYTE)buf, &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && size >= sizeof(wchar_t)) {
        int n = (int)(size / sizeof(wchar_t));
        if (n > 0 && buf[n - 1] == 0) n--;
        buf[n < 1023 ? n : 1023] = 0;
        WideCharToMultiByte(CP_UTF8, 0, buf, -1, out, (int)outsz, NULL, NULL);
        out[outsz - 1] = 0;
    }
    RegCloseKey(key);
}

static void write_state_if_changed(void)
{
    char wall[2048];
    int taskbar, icons, windows;
    wchar_t tmp[MAX_PATH], dst[MAX_PATH];
    FILE *f;

    read_wallpaper(wall, sizeof(wall));
    taskbar = shown(g_shell);
    icons = shown(g_progman) && shown(g_defview) && shown(g_listview);
    windows = shown(g_canary);

    if (strcmp(wall, g_wall) == 0 && taskbar == g_taskbar &&
        icons == g_icons && windows == g_windows)
        return;
    strncpy(g_wall, wall, sizeof(g_wall) - 1);
    g_wall[sizeof(g_wall) - 1] = 0;
    g_taskbar = taskbar;
    g_icons = icons;
    g_windows = windows;
    g_seq++;

    _snwprintf(tmp, MAX_PATH, L"%s\\state.tmp", g_dir);
    _snwprintf(dst, MAX_PATH, L"%s\\state.txt", g_dir);
    tmp[MAX_PATH - 1] = dst[MAX_PATH - 1] = 0;
    f = _wfopen(tmp, L"wb");
    if (!f) {
        log_line("could not write state.tmp");
        return;
    }
    /* The wallpaper path cannot contain a newline in practice; strip CR/LF. */
    for (char *p = g_wall; *p; p++) {
        if (*p == '\r' || *p == '\n') *p = ' ';
    }
    fprintf(f, "wallpaper=%s\ntaskbar=%d\nicons=%d\nwindows=%d\nseq=%u\n",
            g_wall[0] ? g_wall : "", g_taskbar, g_icons, g_windows, g_seq);
    fclose(f);
    MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    {
        char line[256];
        _snprintf(line, sizeof(line), "state seq=%u wallpaper=%s taskbar=%d icons=%d windows=%d",
                  g_seq, g_wall[0] ? g_wall : "(none)", g_taskbar, g_icons, g_windows);
        log_line(line);
    }
}

static int quit_requested(void)
{
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%s\\quit", g_dir);
    path[MAX_PATH - 1] = 0;
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

/* First run: report all visible and the current Wine wallpaper so Linux can
 * record the baseline without applying the old value. */
static void write_initial_state(void)
{
    wchar_t tmp[MAX_PATH], dst[MAX_PATH];
    FILE *f;
    char wall[2048];
    read_wallpaper(wall, sizeof(wall));
    strncpy(g_wall, wall, sizeof(g_wall) - 1);
    g_wall[sizeof(g_wall) - 1] = 0;
    for (char *p = g_wall; *p; p++) {
        if (*p == '\r' || *p == '\n') *p = ' ';
    }
    g_taskbar = shown(g_shell);
    g_icons = shown(g_progman) && shown(g_defview) && shown(g_listview);
    g_windows = shown(g_canary);
    g_seq++;
    _snwprintf(tmp, MAX_PATH, L"%s\\state.tmp", g_dir);
    _snwprintf(dst, MAX_PATH, L"%s\\state.txt", g_dir);
    tmp[MAX_PATH - 1] = dst[MAX_PATH - 1] = 0;
    f = _wfopen(tmp, L"wb");
    if (!f) return;
    /* wallpaper= (empty) means "no change requested yet". */
    fprintf(f, "wallpaper=\ntaskbar=%d\nicons=%d\nwindows=%d\nseq=%u\n",
            g_taskbar, g_icons, g_windows, g_seq);
    fclose(f);
    MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static void write_status(const char *line)
{
    FILE *f = open_state(L"agent.status");
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t base[MAX_PATH];
    MSG msg;
    int loops = 0;

    (void)inst; (void)prev; (void)cmd; (void)show;
    if (!argv || argc < 2) {
        if (argv) LocalFree(argv);
        return 2;
    }
    wcsncpy(base, argv[1], MAX_PATH - 1);
    base[MAX_PATH - 1] = 0;
    LocalFree(argv);
    {
        size_t n = wcslen(base);
        while (n > 1 && (base[n - 1] == L'\\' || base[n - 1] == L'/')) base[--n] = 0;
    }
    wcsncpy(g_dir, base, MAX_PATH - 1);
    g_dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(g_dir, NULL);
    /* Make sure user32 is initialized and a message queue exists. */
    PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE);
    create_fake_windows();
    if (!g_shell || !g_progman || !g_canary) {
        log_line("window creation failed");
        write_status("failed: window creation");
        touch_file(L"agent.ready");
        return 3;
    }
    write_initial_state();
    write_status("running");
    touch_file(L"agent.ready");
    log_line("agent started");

    for (;;) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        write_state_if_changed();
        if ((++loops % 25) == 0) {
            if (quit_requested()) break;
            if (GetFileAttributesW(g_dir) == INVALID_FILE_ATTRIBUTES) break;
        }
        Sleep(80);
    }
    log_line("agent stopped");
    return 0;
}
