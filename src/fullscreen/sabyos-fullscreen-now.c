/*
 * sabyos-fullscreen-now - make matching X11 windows fullscreen right now.
 *
 * Usage: sabyos-fullscreen-now [--remove] [--list] PATTERN...
 *
 * Matches PATTERN (case-insensitive substring) against WM_CLASS and the
 * window title, then sends the EWMH _NET_WM_STATE message (add or remove
 * _NET_WM_STATE_FULLSCREEN) to the window manager. Works on KWin and Openbox.
 * Exit code 0 when at least one window matched, 1 otherwise.
 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return 0;
    size_t n = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        size_t i = 0;
        while (i < n && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return 1;
    }
    return 0;
}

static char *prop_string(Display *d, Window w, Atom prop, Atom req_type) {
    Atom type = 0;
    int fmt = 0;
    unsigned long n = 0, after = 0;
    unsigned char *data = NULL;
    if (XGetWindowProperty(d, w, prop, 0, 2048, False, req_type, &type, &fmt, &n, &after, &data) != Success || !data)
        return NULL;
    char *out = strdup((const char *)data);
    XFree(data);
    return out;
}

static void send_state(Display *d, Window root, Window w, Atom state_atom, Atom fs_atom, int add) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = state_atom;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = add ? 1 : 0; /* _NET_WM_STATE_ADD / _NET_WM_STATE_REMOVE */
    ev.xclient.data.l[1] = (long)fs_atom;
    ev.xclient.data.l[2] = 0;
    ev.xclient.data.l[3] = 2; /* source: pager */
    XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

int main(int argc, char **argv) {
    int remove = 0, list = 0, first = 1;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            printf("Usage: sabyos-fullscreen-now [--remove] [--list] PATTERN...\n");
            return 0;
        }
        if (!strcmp(argv[i], "--remove")) { remove = 1; continue; }
        if (!strcmp(argv[i], "--list")) { list = 1; continue; }
        break;
    }
    first = 1;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--remove") || !strcmp(argv[i], "--list")) continue;
        first = i;
        break;
    }
    if (first == 1 && argc < 2) {
        fprintf(stderr, "Usage: sabyos-fullscreen-now [--remove] [--list] PATTERN...\n");
        return 2;
    }
    Display *d = XOpenDisplay(NULL);
    if (!d) {
        fprintf(stderr, "sabyos-fullscreen-now: cannot open the X display\n");
        return 2;
    }
    Window root = DefaultRootWindow(d);
    Atom client_list = XInternAtom(d, "_NET_CLIENT_LIST", True);
    Atom state_atom = XInternAtom(d, "_NET_WM_STATE", False);
    Atom fs_atom = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", False);
    Atom net_name = XInternAtom(d, "_NET_WM_NAME", False);
    Atom utf8 = XInternAtom(d, "UTF8_STRING", False);
    Atom xa_window = XInternAtom(d, "WINDOW", False);
    Atom xa_wm_name = XInternAtom(d, "WM_NAME", False);

    Window *wins = NULL;
    unsigned long count = 0;
    if (client_list != None) {
        Atom type = 0;
        int fmt = 0;
        unsigned long after = 0;
        unsigned char *data = NULL;
        if (XGetWindowProperty(d, root, client_list, 0, 4096, False, xa_window, &type, &fmt,
                               &count, &after, &data) == Success && data) {
            wins = (Window *)malloc(sizeof(Window) * (count ? count : 1));
            memcpy(wins, data, sizeof(Window) * count);
            XFree(data);
        }
    }
    int matched = 0;
    for (unsigned long wi = 0; wi < count; ++wi) {
        Window w = wins[wi];
        char *res_name = NULL, *res_class = NULL, *title = NULL;
        XClassHint ch;
        memset(&ch, 0, sizeof(ch));
        if (XGetClassHint(d, w, &ch)) {
            res_name = ch.res_name ? strdup(ch.res_name) : NULL;
            res_class = ch.res_class ? strdup(ch.res_class) : NULL;
            if (ch.res_name) XFree(ch.res_name);
            if (ch.res_class) XFree(ch.res_class);
        }
        title = prop_string(d, w, net_name, utf8);
        if (!title) title = prop_string(d, w, xa_wm_name, AnyPropertyType);
        int hit = 0;
        for (int i = 1; i < argc; ++i) {
            const char *pat = argv[i];
            if (pat[0] == '-') continue;
            if (contains_ci(res_class, pat) || contains_ci(res_name, pat) || contains_ci(title, pat)) {
                hit = 1;
                break;
            }
        }
        if (hit) {
            matched++;
            if (list) {
                printf("%s | %s | %s\n", res_class ? res_class : "-", title ? title : "-",
                       remove ? "remove fullscreen" : "fullscreen");
            } else {
                send_state(d, root, w, state_atom, fs_atom, !remove);
            }
        }
        free(res_name);
        free(res_class);
        free(title);
    }
    XSync(d, False);
    XCloseDisplay(d);
    free(wins);
    if (!list && matched > 0)
        printf("%d window(s) %s.\n", matched, remove ? "left fullscreen" : "set to fullscreen");
    else if (matched == 0)
        printf("No matching window is open right now. The saved rule applies the next time the app starts.\n");
    return matched > 0 ? 0 : 1;
}
