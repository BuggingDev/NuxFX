// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// VK_LAYER_NUXFX_startup, a Vulkan layer for DXVK.
//
// After Effects draws every panel through a swapchain of its own, about 30 in one start. The NVIDIA driver
// allocates all images of a swapchain when it is made and shares each with the X server: 10 to 50 ms on After
// Effects' main thread for every panel that opens or changes size. Two things make this cheap:
//
// 1. Deferred allocation: the driver makes an image when it is acquired for the first time, and most panels present
//    only once or twice. The flag forbids using an image before that. DXVK creates its views after acquiring, so it
//    may have the flag. Other clients (vkd3d-proton makes a view of every image at once) keep the call as it is.
// 2. Spare swapchains: what is left is an object that the driver keeps per swapchain (about 220 driver calls). When a
//    swapchain is destroyed the driver keeps two or three of these for the next one. A thread makes swapchains for
//    windows that are never shown while After Effects still loads, and destroys one for each panel that opens.
//    The driver holds a lock of the device meanwhile, so the thread pauses when After Effects uses the device.
//
// The declarations below are the parts of vulkan_core.h and vk_layer.h that the layer needs: the Vulkan headers
// are not required to build it.
#include <dlfcn.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef TRACE
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

typedef int32_t result;
typedef void (*function)(void);
typedef function (*get_proc)(void *handle, const char *name);
struct chain { uint32_t type; struct chain *next; };
struct application { uint32_t type; const void *next; const char *name; uint32_t version; const char *engine; uint32_t engine_version, api; };
struct instance_info { uint32_t type; const void *next; uint32_t flags; const struct application *application; };
struct instance_link { struct instance_link *next; get_proc instance_proc, physical_proc; };
struct device_link { struct device_link *next; get_proc instance_proc, device_proc; };
struct loader_info { uint32_t type; const void *next; uint32_t function; union { struct instance_link *instance; struct device_link *device; } link; };
struct maintenance { uint32_t type; const void *next; uint32_t enabled; };
struct swapchain_info {
    uint32_t type; const void *next; uint32_t flags; uint64_t surface; uint32_t images, format, color_space, width, height,
    layers, usage, sharing, families; const uint32_t *family; uint32_t transform, alpha, mode, clipped; uint64_t old;
};
struct xlib_surface_info { uint32_t type; const void *next; uint32_t flags; void *display; unsigned long window; };
struct surface_capabilities { uint32_t images, max_images, width, height, rest[9]; };
struct negotiate { uint32_t type; void *next; uint32_t version; get_proc instance_proc, device_proc, physical_proc; };

enum {
    ERROR_INITIALIZATION_FAILED = -3,
    LOADER_INSTANCE_INFO = 47, LOADER_DEVICE_INFO = 48,         // VK_STRUCTURE_TYPE_LOADER_*_CREATE_INFO
    SWAPCHAIN_MAINTENANCE_1_FEATURES = 1000275000,              // the KHR structure has the value of the EXT one
    DEFERRED_ALLOCATION = 8,                                    // VK_SWAPCHAIN_CREATE_DEFERRED_MEMORY_ALLOCATION_BIT_KHR
    XLIB_SURFACE_INFO = 1000004000, SWAPCHAIN_INFO = 1000001000,
    B8G8R8A8_UNORM = 44, COLOR_ATTACHMENT = 0x10, IDENTITY = 1, OPAQUE = 1,
    SPARES = 28, READY = 3, IDLE_SECONDS = 20, QUIET_MS = 6, PATIENCE_MS = 300,
};

// Dispatchable handles of one instance or device start with the same pointer.
struct entry { void *key, *handle; get_proc proc; function destroy, create; int use; };
#define ENTRIES 64
static struct entry instances[ENTRIES], devices[ENTRIES];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static void *key_of(const void *handle) { return *(void *const *)handle; }

static int find(struct entry *table, const void *handle, struct entry *out)
{
    int found = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < ENTRIES && !found; ++i)
        if (table[i].key == key_of(handle)) { *out = table[i]; found = 1; }
    pthread_mutex_unlock(&lock);
    return found;
}

static int store(struct entry *table, struct entry value)
{
    int stored = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < ENTRIES && !stored; ++i)
        if (!table[i].key || table[i].key == value.key) { table[i] = value; stored = 1; }
    pthread_mutex_unlock(&lock);
    return stored;
}

static void forget(struct entry *table, const void *handle)
{
    pthread_mutex_lock(&lock);
    for (int i = 0; i < ENTRIES; ++i) if (table[i].key == key_of(handle)) table[i].key = NULL;
    pthread_mutex_unlock(&lock);
}
#ifdef TRACE
static double now(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void trace(const char *what, double from, const char *detail)
{
    const char *path = getenv("NUXFX_VK_TRACE");
    FILE *f = path ? fopen(path, "ae") : NULL;
    if (!f) return;
    fprintf(f, "%.4f %7.2f ms pid %d tid %ld %s %s\n", from, (now() - from) * 1e3, getpid(), syscall(SYS_gettid), what, detail ? detail : "");
    fclose(f);
}
#define TIMED(what, detail, call) double t0_ = now(); result r_ = call; trace(what, t0_, detail); 
#else
#define TIMED(what, detail, call) result r_ = call;
#endif

static struct loader_info *loader(const void *next, uint32_t type)
{
    for (struct chain *p = (struct chain *)next; p; p = p->next)
        if (p->type == type && !((struct loader_info *)p)->function) return (struct loader_info *)p;
    return NULL;
}

// The spare swapchains of one device. It has its own X connection, so Wine's is never used from this thread.
static struct {
    void *instance, *physical, *device;
    get_proc instance_proc, device_proc;
    pthread_t thread;
    sem_t opened;
    int drawing_devices, running, stop;
} spares;

// Calls that After Effects makes in groups and that wait for the driver's lock. They are followed only on the device
// that has spares.
static struct {
    result (*allocate)(void *, const void *, const void *, uint64_t *);
    result (*bind_image)(void *, uint64_t, uint64_t, uint64_t);
    result (*pipelines)(void *, uint64_t, uint32_t, const void *, const void *, uint64_t *);
} next;
static int calls;
static int64_t last_call;

static int64_t milliseconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void begin_call(void) { __atomic_add_fetch(&calls, 1, __ATOMIC_ACQ_REL); }
static result end_call(result r)
{
    __atomic_store_n(&last_call, milliseconds(), __ATOMIC_RELEASE);
    __atomic_sub_fetch(&calls, 1, __ATOMIC_ACQ_REL);
    return r;
}
static result allocate_memory(void *device, const void *info, const void *allocator, uint64_t *memory)
{
    begin_call();
    return end_call(next.allocate(device, info, allocator, memory));
}
static result bind_image(void *device, uint64_t image, uint64_t memory, uint64_t offset)
{
    begin_call();
    return end_call(next.bind_image(device, image, memory, offset));
}
static result create_pipelines(void *device, uint64_t cache, uint32_t count, const void *info, const void *allocator, uint64_t *pipelines)
{
    begin_call();
    return end_call(next.pipelines(device, cache, count, info, allocator, pipelines));
}

// Wait until the device was left alone for a moment. All pauses together have a limit: the panels come soon.
static void give_way(int *patience)
{
    while (*patience > 0 && !__atomic_load_n(&spares.stop, __ATOMIC_ACQUIRE) &&
           (__atomic_load_n(&calls, __ATOMIC_ACQUIRE) ||
            milliseconds() - __atomic_load_n(&last_call, __ATOMIC_ACQUIRE) < QUIET_MS)) {
        nanosleep(&(struct timespec){0, 2000000}, NULL);
        *patience -= 2;
    }
}

struct spare { uint64_t swapchain, surface; unsigned long window; };

static void *keep_spares(void *unused)
{
    (void)unused;
    void *x11 = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL), *display = NULL;
    if (!x11) return NULL;
    void *(*open_display)(const char *) = (void *)dlsym(x11, "XOpenDisplay");
    int (*close_display)(void *) = (void *)dlsym(x11, "XCloseDisplay");
    unsigned long (*root)(void *) = (void *)dlsym(x11, "XDefaultRootWindow");
    unsigned long (*window)(void *, unsigned long, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long) =
        (void *)dlsym(x11, "XCreateSimpleWindow");
    int (*destroy_window)(void *, unsigned long) = (void *)dlsym(x11, "XDestroyWindow");
    int (*sync)(void *, int) = (void *)dlsym(x11, "XSync");
#define INSTANCE(result, name, ...) result (*name)(__VA_ARGS__) = (void *)spares.instance_proc(spares.instance, #name)
#define DEVICE(result, name, ...) result (*name)(__VA_ARGS__) = (void *)spares.device_proc(spares.device, #name)
    INSTANCE(result, vkCreateXlibSurfaceKHR, void *, const struct xlib_surface_info *, const void *, uint64_t *);
    INSTANCE(void, vkDestroySurfaceKHR, void *, uint64_t, const void *);
    INSTANCE(result, vkGetPhysicalDeviceSurfaceSupportKHR, void *, uint32_t, uint64_t, uint32_t *);
    INSTANCE(result, vkGetPhysicalDeviceSurfaceCapabilitiesKHR, void *, uint64_t, struct surface_capabilities *);
    DEVICE(result, vkCreateSwapchainKHR, void *, const struct swapchain_info *, const void *, uint64_t *);
    DEVICE(void, vkDestroySwapchainKHR, void *, uint64_t, const void *);
    if (!open_display || !close_display || !root || !window || !destroy_window || !sync || !vkCreateXlibSurfaceKHR ||
        !vkDestroySurfaceKHR || !vkGetPhysicalDeviceSurfaceSupportKHR || !vkGetPhysicalDeviceSurfaceCapabilitiesKHR ||
        !vkCreateSwapchainKHR || !vkDestroySwapchainKHR || !(display = open_display(NULL))) goto out;

    struct spare list[SPARES];
    int count = 0, left = READY, patience = PATIENCE_MS;
    while (count < SPARES && !__atomic_load_n(&spares.stop, __ATOMIC_ACQUIRE)) {
        struct spare s = {0};
        struct surface_capabilities can;
        uint32_t supported = 0;
        give_way(&patience);
        s.window = window(display, root(display), 0, 0, 64, 64, 0, 0, 0);
        sync(display, 0);
        struct xlib_surface_info si = {.type = XLIB_SURFACE_INFO, .display = display, .window = s.window};
        int made = !vkCreateXlibSurfaceKHR(spares.instance, &si, NULL, &s.surface);
        int ok = made && !vkGetPhysicalDeviceSurfaceSupportKHR(spares.physical, 0, s.surface, &supported) && supported &&
                 !vkGetPhysicalDeviceSurfaceCapabilitiesKHR(spares.physical, s.surface, &can);
        if (ok) {
            struct swapchain_info ci = {.type = SWAPCHAIN_INFO, .flags = DEFERRED_ALLOCATION, .surface = s.surface,
                .images = can.images, .format = B8G8R8A8_UNORM, .width = 64, .height = 64, .layers = 1,
                .usage = COLOR_ATTACHMENT, .transform = IDENTITY, .alpha = OPAQUE, .clipped = 1};
            ok = !vkCreateSwapchainKHR(spares.device, &ci, NULL, &s.swapchain);
        }
        if (!ok) {
            if (made) vkDestroySurfaceKHR(spares.instance, s.surface, NULL);
            destroy_window(display, s.window);
            break;
        }
        list[count++] = s;
    }
#ifdef TRACE
    trace("spares ready", now(), "");
#endif
    // The first ones go at once, so that the driver has some at hand. Then one for each swapchain that is opened.
    while (count) {
        if (left) --left;
        else if (!__atomic_load_n(&spares.stop, __ATOMIC_ACQUIRE)) {
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_sec += IDLE_SECONDS;
            if (sem_timedwait(&spares.opened, &until)) __atomic_store_n(&spares.stop, 1, __ATOMIC_RELEASE);
        }
        struct spare *s = &list[--count];
        vkDestroySwapchainKHR(spares.device, s->swapchain, NULL);
        vkDestroySurfaceKHR(spares.instance, s->surface, NULL);
        destroy_window(display, s->window);
        sync(display, 0);
    }
out:
    if (display) close_display(display);
    dlclose(x11);
    return NULL;
}

// After Effects tests the graphics card with its first DXVK device and draws with the second.
static void start_spares(const struct entry *owner, void *physical, void *device, get_proc device_proc)
{
    const char *off = getenv("NUXFX_VK_SPARES");
    pthread_mutex_lock(&lock);
    if (++spares.drawing_devices == 2 && !(off && !strcmp(off, "0"))) {
        spares.instance = owner->handle;
        spares.physical = physical;
        spares.device = device;
        spares.instance_proc = owner->proc;
        spares.device_proc = device_proc;
        next.allocate = (void *)device_proc(device, "vkAllocateMemory");
        next.bind_image = (void *)device_proc(device, "vkBindImageMemory");
        next.pipelines = (void *)device_proc(device, "vkCreateGraphicsPipelines");
        sem_init(&spares.opened, 0, 0);
        // Wine's signal handlers expect a Windows thread.
        sigset_t all, old;
        sigfillset(&all);
        pthread_sigmask(SIG_SETMASK, &all, &old);
        spares.running = !pthread_create(&spares.thread, NULL, keep_spares, NULL);
        pthread_sigmask(SIG_SETMASK, &old, NULL);
    }
    pthread_mutex_unlock(&lock);
}

// The thread uses the device and its instance: both must outlive it.
static void stop_spares(const void *handle)
{
    pthread_mutex_lock(&lock);
    int mine = spares.running && (handle == spares.device || handle == spares.instance);
    if (mine) spares.running = 0;
    pthread_mutex_unlock(&lock);
    if (!mine) return;
    __atomic_store_n(&spares.stop, 1, __ATOMIC_RELEASE);
    sem_post(&spares.opened);
    pthread_join(spares.thread, NULL);
}

static result create_instance(const struct instance_info *info, const void *allocator, void **instance)
{
    struct loader_info *link = loader(info->next, LOADER_INSTANCE_INFO);
    if (!link || !link->link.instance) return ERROR_INITIALIZATION_FAILED;
    get_proc proc = link->link.instance->instance_proc;
    result (*create)(const struct instance_info *, const void *, void **) = (void *)proc(NULL, "vkCreateInstance");
    if (!create) return ERROR_INITIALIZATION_FAILED;
    link->link.instance = link->link.instance->next;
    const struct application *app = info->application;
    int dxvk = app && app->engine && !strcmp(app->engine, "DXVK");
    TIMED("instance", app ? app->engine : "", create(info, allocator, instance))
    if (!r_) store(instances, (struct entry){key_of(*instance), *instance, proc, proc(*instance, "vkDestroyInstance"),
                                             proc(*instance, "vkCreateDevice"), dxvk});
    return r_;
}

static void destroy_instance(void *instance, const void *allocator)
{
    struct entry e;
    if (!instance || !find(instances, instance, &e)) return;
    stop_spares(instance);
    forget(instances, instance);
    ((void (*)(void *, const void *))e.destroy)(instance, allocator);
}

static result create_device(void *physical, const struct chain *info, const void *allocator, void **device)
{
    struct loader_info *link = loader(info->next, LOADER_DEVICE_INFO);
    struct entry owner;
    if (!link || !link->link.device || !find(instances, physical, &owner)) return ERROR_INITIALIZATION_FAILED;
    get_proc next_instance = link->link.device->instance_proc, proc = link->link.device->device_proc;
    result (*create)(void *, const void *, const void *, void **) = (void *)next_instance(NULL, "vkCreateDevice");
    if (!create) create = (void *)owner.create;
    if (!create) return ERROR_INITIALIZATION_FAILED;
    link->link.device = link->link.device->next;
    int deferred = 0;
    for (const struct chain *p = info->next; p && owner.use; p = p->next)
        if (p->type == SWAPCHAIN_MAINTENANCE_1_FEATURES) deferred = ((const struct maintenance *)p)->enabled != 0;
    TIMED("device", owner.use ? "DXVK" : "other", create(physical, info, allocator, device))
    if (!r_) store(devices, (struct entry){key_of(*device), *device, proc, proc(*device, "vkDestroyDevice"),
                                           proc(*device, "vkCreateSwapchainKHR"), deferred});
    if (!r_ && deferred) start_spares(&owner, physical, *device, proc);
    return r_;
}

static void destroy_device(void *device, const void *allocator)
{
    struct entry e;
    if (!device || !find(devices, device, &e)) return;
    stop_spares(device);
    forget(devices, device);
    ((void (*)(void *, const void *))e.destroy)(device, allocator);
#ifdef TRACE
    trace("destroy device", now(), "");
#endif
}

static result create_swapchain(void *device, struct swapchain_info *info, const void *allocator, uint64_t *swapchain)
{
    struct entry e;
    if (!find(devices, device, &e)) return ERROR_INITIALIZATION_FAILED;
    result (*create)(void *, const struct swapchain_info *, const void *, uint64_t *) = (void *)e.create;
    // Changed for the call only.
    uint32_t flags = info->flags;
    if (e.use) info->flags |= DEFERRED_ALLOCATION;
    TIMED("swapchain", e.use ? "deferred" : "", create(device, info, allocator, swapchain))
    info->flags = flags;
    if (e.use && __atomic_load_n(&spares.running, __ATOMIC_ACQUIRE) && device == spares.device) sem_post(&spares.opened);
    return r_;
}

static function device_proc(void *device, const char *name);
static function instance_proc(void *instance, const char *name);

static function own(const char *name)
{
    static const struct { const char *name; function f; } list[] = {
        {"vkGetInstanceProcAddr", (function)instance_proc}, {"vkGetDeviceProcAddr", (function)device_proc},
        {"vkCreateInstance", (function)create_instance}, {"vkDestroyInstance", (function)destroy_instance},
        {"vkCreateDevice", (function)create_device}, {"vkDestroyDevice", (function)destroy_device},
        {"vkCreateSwapchainKHR", (function)create_swapchain},
    };
    for (size_t i = 0; i < sizeof(list) / sizeof(*list); ++i) if (!strcmp(name, list[i].name)) return list[i].f;
    return NULL;
}

static function device_proc(void *device, const char *name)
{
    struct entry e;
    if (!device || !name || !find(devices, device, &e)) return NULL;
    function f = e.proc(device, name);
    if (f && __atomic_load_n(&spares.running, __ATOMIC_ACQUIRE) && device == spares.device) {
        if (!strcmp(name, "vkAllocateMemory")) return (function)allocate_memory;
        if (!strcmp(name, "vkBindImageMemory")) return (function)bind_image;
        if (!strcmp(name, "vkCreateGraphicsPipelines")) return (function)create_pipelines;
    }
    // Only what the device has: a function of an extension that is off stays NULL.
    return f && own(name) ? own(name) : f;
}

static function instance_proc(void *instance, const char *name)
{
    struct entry e;
    function f = name ? own(name) : NULL;
    if (f && (!instance || strcmp(name, "vkCreateSwapchainKHR"))) return f;
    if (!name || !instance || !find(instances, instance, &e)) return NULL;
    function next = e.proc(instance, name);
    return next && f ? f : next;
}

__attribute__((visibility("default"))) result vkNegotiateLoaderLayerInterfaceVersion(struct negotiate *v)
{
    if (!v || v->version < 2) return ERROR_INITIALIZATION_FAILED;
    v->version = 2;
    v->instance_proc = instance_proc;
    v->device_proc = device_proc;
    v->physical_proc = NULL;
    return 0;
}
