#define _GNU_SOURCE
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>

static Display *d;
static Window root;
static int match_name(Window w, const char *want) {
    char *name = NULL;
    if (XFetchName(d, w, &name) && name) {
        int ok = strcasestr(name, want) != NULL;
        XFree(name);
        if (ok) return 1;
    }
    Atom net = XInternAtom(d, "_NET_WM_NAME", False);
    Atom utf8 = XInternAtom(d, "UTF8_STRING", False);
    Atom type; int fmt; unsigned long n, after; unsigned char *prop = NULL;
    if (XGetWindowProperty(d, w, net, 0, 1024, False, utf8, &type, &fmt, &n, &after, &prop) == Success && prop) {
        int ok = strcasestr((char *)prop, want) != NULL;
        XFree(prop);
        if (ok) return 1;
    }
    XClassHint ch = {0};
    if (XGetClassHint(d, w, &ch)) {
        int ok = (ch.res_name && strcasestr(ch.res_name, want)) || (ch.res_class && strcasestr(ch.res_class, want));
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
        if (ok) return 1;
    }
    return 0;
}
static int find_named(Window w, const char *want, Window *out, int *count) {
    if (match_name(w, want)) { out[(*count)++] = w; return 1; }
    Window r, p, *kids = NULL; unsigned n = 0;
    if (XQueryTree(d, w, &r, &p, &kids, &n)) {
        for (unsigned i = 0; i < n; i++) find_named(kids[i], want, out, count);
        if (kids) XFree(kids);
    }
    return 0;
}
int main(int argc, char **argv) {
    d = XOpenDisplay(NULL);
    if (!d) { fprintf(stderr, "no display\n"); return 1; }
    root = DefaultRootWindow(d);
    if (argc >= 2 && !strcmp(argv[1], "list")) {
        Window *out = calloc(4096, sizeof *out); int n = 0;
        find_named(root, "", out, &n);
        for (int i = 0; i < n; i++) {
            XWindowAttributes wa;
            if (!XGetWindowAttributes(d, out[i], &wa) || !wa.map_state) continue;
            char *name = NULL; XFetchName(d, out[i], &name);
            printf("0x%lx %dx%d+%d+%d [%s]\n", out[i], wa.width, wa.height, wa.x, wa.y, name ? name : "");
            if (name) XFree(name);
        }
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "search")) {
        Window *out = calloc(4096, sizeof *out); int n = 0;
        find_named(root, argv[2], out, &n);
        for (int i = 0; i < n; i++) printf("0x%lx\n", out[i]);
        return n > 0 ? 0 : 1;
    }
    if (argc >= 3 && !strcmp(argv[1], "key")) {
        Window *out = calloc(4096, sizeof *out); int n = 0;
        const char *want = argc >= 4 ? argv[3] : "After Effects";
        find_named(root, want, out, &n);
        if (n == 0 && argc < 4) {
            n = 0; find_named(root, "", out, &n);
        }
        // last mapped match is usually the top dialog
        Window target = 0;
        for (int i = 0; i < n; i++) {
            XWindowAttributes wa;
            if (XGetWindowAttributes(d, out[i], &wa) && wa.map_state && wa.width > 100) target = out[i];
        }
        if (target) {
            XRaiseWindow(d, target);
            XSetInputFocus(d, target, RevertToParent, CurrentTime);
            XSync(d, False);
        }
        KeySym ks = XStringToKeysym(argv[2]);
        if (ks == NoSymbol) { fprintf(stderr, "bad key\n"); return 1; }
        KeyCode kc = XKeysymToKeycode(d, ks);
        sleep(1);
        XTestFakeKeyEvent(d, kc, True, CurrentTime);
        XTestFakeKeyEvent(d, kc, False, CurrentTime);
        XSync(d, False);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "dialogkey")) {
        Window *out = calloc(4096, sizeof *out); int n = 0;
        find_named(root, "", out, &n);
        for (int i = n - 1; i >= 0; i--) {
            XWindowAttributes wa;
            if (!XGetWindowAttributes(d, out[i], &wa) || !wa.map_state) continue;
            if (wa.width >= 180 && wa.width < 950 && wa.height >= 80 && wa.height < 750) {
                XRaiseWindow(d, out[i]);
                XSetInputFocus(d, out[i], RevertToParent, CurrentTime);
                XSync(d, False);
                KeySym ks = XStringToKeysym(argv[2]);
                KeyCode kc = XKeysymToKeycode(d, ks);
                usleep(300000);
                XTestFakeKeyEvent(d, kc, True, CurrentTime);
                XTestFakeKeyEvent(d, kc, False, CurrentTime);
                XSync(d, False);
                printf("dialog 0x%lx %dx%d\n", out[i], wa.width, wa.height);
                return 0;
            }
        }
        return 1;
    }
    if (argc >= 4 && !strcmp(argv[1], "click")) {
        int x = atoi(argv[2]), y = atoi(argv[3]);
        XTestFakeMotionEvent(d, -1, x, y, CurrentTime);
        XTestFakeButtonEvent(d, 1, True, CurrentTime);
        XTestFakeButtonEvent(d, 1, False, CurrentTime);
        XSync(d, False);
        return 0;
    }
    return 2;
}
