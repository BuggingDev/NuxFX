// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Checks scripts/tools/vk_startup.c against a driver that this file plays. Needs no graphics card and no display:
// a small libX11.so.6 (built from this file with -DX11) stands in for the X server.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef X11
#define API __attribute__((visibility("default")))
API void *XOpenDisplay(const char *name) { static int d; (void)name; return getenv("TEST_NO_DISPLAY") ? NULL : &d; }
API int XCloseDisplay(void *d) { (void)d; return 0; }
API unsigned long XDefaultRootWindow(void *d) { (void)d; return 1; }
API unsigned long XCreateSimpleWindow(void *d, unsigned long p, int x, int y, unsigned w, unsigned h, unsigned b, unsigned long c, unsigned long e)
{ (void)d; (void)p; (void)x; (void)y; (void)w; (void)h; (void)b; (void)c; (void)e; return 2; }
API int XDestroyWindow(void *d, unsigned long w) { (void)d; (void)w; return 0; }
API int XSync(void *d, int discard) { (void)d; (void)discard; return 0; }
#else
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

typedef void (*function)(void);
typedef function (*get_proc)(void *, const char *);
struct link { struct link *next; get_proc a, b; };
struct loader { uint32_t type; void *next; uint32_t function; struct link *link; };
struct application { uint32_t type; const void *next; const char *name; uint32_t version; const char *engine; uint32_t engine_version, api; };
struct instance_info { uint32_t type; const void *next; uint32_t flags; const struct application *app; uint32_t rest[8]; };
struct device_info { uint32_t type; const void *next; uint32_t rest[16]; };
struct feature { uint32_t type; void *next; uint32_t on; };
struct swapchain_info { uint32_t type; const void *next; uint32_t flags; uint64_t surface; uint32_t values[24]; };
struct negotiate { uint32_t type; void *next; uint32_t version; get_proc instance, device, physical; };

static int failures;
static void check(int ok, const char *what) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); failures += !ok; }

// The driver. A handle points to a pointer that instance, physical device or device share with their children.
static void *instance_table[8], *device_table[8];
static int instances, devices, live_swapchains, live_surfaces, most_swapchains, live_devices, orphans, refuse;
static uint32_t last_flags;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int count(int *n, int by) { pthread_mutex_lock(&lock); int v = *n += by; if (live_swapchains > most_swapchains) most_swapchains = live_swapchains; pthread_mutex_unlock(&lock); return v; }

static int drv_create_instance(const void *i, const void *a, void **out) { (void)i; (void)a; instance_table[instances] = &instance_table[instances]; *out = &instance_table[instances++]; return 0; }
static void drv_destroy_instance(void *i, const void *a) { (void)i; (void)a; if (live_surfaces) orphans = 1; }
static int drv_create_device(void *p, const void *i, const void *a, void **out) { (void)p; (void)i; (void)a; device_table[devices] = &device_table[devices]; *out = &device_table[devices++]; ++live_devices; return 0; }
static void drv_destroy_device(void *d, const void *a) { (void)d; (void)a; --live_devices; if (live_swapchains) orphans = 1; }
static int drv_create_swapchain(void *d, const struct swapchain_info *i, const void *a, uint64_t *out)
{ (void)d; (void)a; if (refuse) return -3; last_flags = i->flags; *out = 7; count(&live_swapchains, 1); return 0; }
static void drv_destroy_swapchain(void *d, uint64_t s, const void *a) { (void)d; (void)s; (void)a; count(&live_swapchains, -1); }
static int drv_create_surface(void *i, const void *c, const void *a, uint64_t *out) { (void)i; (void)c; (void)a; *out = 5; count(&live_surfaces, 1); return 0; }
static void drv_destroy_surface(void *i, uint64_t s, const void *a) { (void)i; (void)s; (void)a; count(&live_surfaces, -1); }
static int drv_support(void *p, uint32_t f, uint64_t s, uint32_t *ok) { (void)p; (void)f; (void)s; *ok = 1; return 0; }
static int drv_capabilities(void *p, uint64_t s, uint32_t *c) { (void)p; (void)s; memset(c, 0, 52); c[0] = 3; return 0; }

static function driver(void *handle, const char *name)
{
    (void)handle;
    static const struct { const char *name; function f; } list[] = {
        {"vkCreateInstance", (function)drv_create_instance}, {"vkDestroyInstance", (function)drv_destroy_instance},
        {"vkCreateDevice", (function)drv_create_device}, {"vkDestroyDevice", (function)drv_destroy_device},
        {"vkCreateSwapchainKHR", (function)drv_create_swapchain}, {"vkDestroySwapchainKHR", (function)drv_destroy_swapchain},
        {"vkCreateXlibSurfaceKHR", (function)drv_create_surface}, {"vkDestroySurfaceKHR", (function)drv_destroy_surface},
        {"vkGetPhysicalDeviceSurfaceSupportKHR", (function)drv_support},
        {"vkGetPhysicalDeviceSurfaceCapabilitiesKHR", (function)drv_capabilities}, {"vkQueueSubmit", (function)driver},
    };
    for (size_t i = 0; i < sizeof(list) / sizeof(*list); ++i) if (!strcmp(name, list[i].name)) return list[i].f;
    return NULL;
}

static struct negotiate layer;
static void *new_instance(const char *engine)
{
    struct link link = {NULL, driver, NULL};
    struct loader loader = {47, NULL, 0, &link};
    struct application app = {.engine = engine};
    struct instance_info info = {.type = 1, .next = &loader, .app = engine ? &app : NULL};
    void *instance = NULL;
    int (*create)(const void *, const void *, void **) = (void *)layer.instance(NULL, "vkCreateInstance");
    return create && !create(&info, NULL, &instance) ? instance : NULL;
}
static void *new_device(void *instance, int maintenance)
{
    struct feature feature = {1000275000, NULL, 1};
    struct link link = {NULL, driver, driver};
    struct loader loader = {48, maintenance ? &feature : NULL, 0, &link};
    struct device_info info = {.type = 3, .next = &loader};
    void *device = NULL;
    int (*create)(void *, const void *, const void *, void **) = (void *)layer.instance(instance, "vkCreateDevice");
    return create && !create(instance, &info, NULL, &device) ? device : NULL;
}
static uint32_t flags_for(void *device)
{
    struct swapchain_info info = {.type = 1000001000, .flags = 4};
    uint64_t swapchain = 0;
    int (*create)(void *, void *, const void *, uint64_t *) = (void *)layer.device(device, "vkCreateSwapchainKHR");
    void (*destroy)(void *, uint64_t, const void *) = (void *)layer.device(device, "vkDestroySwapchainKHR");
    last_flags = 0;
    if (!create || create(device, &info, NULL, &swapchain) || info.flags != 4) return 0xffff;
    uint32_t flags = last_flags;
    destroy(device, swapchain, NULL);
    return flags;
}
static int settle(int *value, int wanted) { for (int i = 0; i < 300; ++i) { if (count(value, 0) == wanted) return 1; usleep(10000); } return 0; }
static void end_device(void *d) { ((void (*)(void *, const void *))layer.device(d, "vkDestroyDevice"))(d, NULL); }
static void end_instance(void *i) { ((void (*)(void *, const void *))layer.instance(i, "vkDestroyInstance"))(i, NULL); }

int main(int argc, char **argv)
{
    void *lib = argc > 1 ? dlopen(argv[1], RTLD_NOW) : NULL;
    int (*negotiate)(struct negotiate *) = lib ? (void *)dlsym(lib, "vkNegotiateLoaderLayerInterfaceVersion") : NULL;
    if (!negotiate) { fprintf(stderr, "usage: %s LAYER\n", argv[0]); return 2; }
    int threads = argc > 2 && !strcmp(argv[2], "display");
    layer.version = 2;
    check(!negotiate(&layer) && layer.instance && layer.device, "the loader interface is agreed");
    void *dxvk = new_instance("DXVK"), *other = new_instance("vkd3d"), *none = new_instance(NULL);
    check(dxvk && other && none, "instances are created");
    void *probe = new_device(dxvk, 1), *plain = new_device(dxvk, 0), *foreign = new_device(other, 1);
    check(flags_for(probe) == 12, "DXVK: deferred allocation is added and the caller's structure is unchanged");
    check(flags_for(plain) == 4, "DXVK without swapchain maintenance: the call is unchanged");
    check(flags_for(foreign) == 4, "another client: the call is unchanged");
    check(layer.device(probe, "vkQueueSubmit") == (function)driver && !layer.device(probe, "vkNotThere") &&
          !layer.instance(dxvk, "vkNotThere"), "other functions go to the driver, unknown ones stay unknown");
    check(!live_swapchains, "no spare swapchains for the first device");
    most_swapchains = 0;
    void *drawing = new_device(dxvk, 1);
    if (threads) {
        check(settle(&live_swapchains, 25), "the second device gets spare swapchains, and three of them are released at once");
        flags_for(drawing);
        check(settle(&live_swapchains, 24) && settle(&live_surfaces, 24), "opening a swapchain releases one spare");
        for (int i = 0; i < 40; ++i) flags_for(drawing);
        check(settle(&live_swapchains, 0) && settle(&live_surfaces, 0), "more swapchains than spares");
    } else {
        for (int i = 0; i < 40; ++i) flags_for(drawing);
        usleep(100000);
        check(!live_swapchains && !live_surfaces, "without a display there are no spares");
    }
    end_device(drawing);
    end_device(foreign); end_device(plain); end_device(probe);
    end_instance(none); end_instance(other); end_instance(dxvk);
    check(!live_devices && !live_swapchains && !live_surfaces && !orphans, "nothing outlives its device or instance");
    check(!layer.device(drawing, "vkQueueSubmit"), "a device that is gone is forgotten");
    puts(failures ? "FAILED" : "PASSED");
    return failures != 0;
}
#endif
