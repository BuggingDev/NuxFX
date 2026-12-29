/* SPDX-License-Identifier: LGPL-2.1-or-later */
/*
 * nuxfx_present.so: a Vulkan layer that brings a frame shown in a child window to the screen with its own present.
 *
 * Wine 11's X11 driver draws the Vulkan images of a child window (each of After Effects' panels, which DXVK presents)
 * into an X window kept off the screen, and copies that window into the top-level window as soon as vkQueuePresentKHR
 * returns.
 * The X server draws the image into that window when the GPU has finished it, and Wine's copy sometimes comes first:
 * then a frame shows only with the next present, or not at all when no present follows (a dialog that stays black, a
 * panel that keeps its old picture). The same layer is in PremiereNux (vk-present/).
 * For such a window this layer returns from vkQueuePresentKHR once the X server has drawn the image into the window
 * (it watches the window with the DAMAGE extension), and Wine's copy takes the new frame. Presents to windows on the
 * screen go through as before. VK_KHR_present_wait is no help here: on Xwayland its wait ends before that drawing.
 *
 * The layer works with NUXFX_PRESENT=1 in the environment (the launcher sets it), and then:
 *   NUXFX_PRESENT_WAIT=all      waits for every present (default: for those to windows off the screen)
 *   NUXFX_PRESENT_WAIT=off      waits for none
 *   NUXFX_PRESENT_TIMEOUT_MS=N  one budget per present call, default 100. On timeout the layer skips
 *                               this swap chain for a second, doubling each time up to one minute,
 *                               unless the X server draws into the window after all (a GPU that was busy)
 *   NUXFX_PRESENT_DEBUG=1       writes each wait to stderr
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/uio.h>
#include <unistd.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))
#define MAX_SWAPCHAINS 16
#define MAX_WATCHES 64

/* The parts of the Vulkan API and of its loader-layer interface that this layer uses, so that it builds without the
 * Vulkan headers (64-bit Linux, where VKAPI_CALL is the default calling convention). */
typedef int32_t VkResult;
typedef uint64_t VkHandle; /* a non-dispatchable handle: surface, swap chain */
typedef void (*PFN_void)(void);
typedef PFN_void (*PFN_gipa)(void *instance, const char *name);
typedef PFN_void (*PFN_gdpa)(void *device, const char *name);

enum
{
    VK_SUCCESS = 0,
    VK_ERROR_OUT_OF_HOST_MEMORY = -1,
    VK_ERROR_INITIALIZATION_FAILED = -3,
};

enum
{
    ST_LOADER_INSTANCE_CREATE_INFO = 47,
    ST_LOADER_DEVICE_CREATE_INFO = 48,
};

#define VK_LAYER_LINK_INFO 0
#define LAYER_NEGOTIATE_INTERFACE_STRUCT 1

struct vk_create_info /* VkInstanceCreateInfo, VkDeviceCreateInfo: only their chains are read */
{
    int32_t sType;
    const void *pNext;
};

struct layer_instance_link
{
    struct layer_instance_link *pNext;
    PFN_gipa next_gipa;
    PFN_void next_gpdpa;
};

struct layer_instance_ci
{
    int32_t sType;
    const void *pNext;
    int32_t function;
    union
    {
        struct layer_instance_link *link;
        void *other[2];
    } u;
};

struct layer_device_link
{
    struct layer_device_link *pNext;
    PFN_gipa next_gipa;
    PFN_gdpa next_gdpa;
};

struct layer_device_ci
{
    int32_t sType;
    const void *pNext;
    int32_t function;
    union
    {
        struct layer_device_link *link;
        void *other;
    } u;
};

struct layer_negotiate
{
    int32_t sType;
    void *pNext;
    uint32_t version;
    PFN_gipa gipa;
    PFN_gdpa gdpa;
    PFN_void gpdpa;
};

struct vk_present_info
{
    int32_t sType;
    const void *pNext;
    uint32_t wait_count;
    const VkHandle *waits;
    uint32_t count;
    const VkHandle *swapchains;
    const uint32_t *indices;
    VkResult *results;
};

struct vk_swapchain_ci
{
    int32_t sType;
    const void *pNext;
    uint32_t flags;
    VkHandle surface;
};

struct vk_xlib_surface_ci
{
    int32_t sType;
    const void *pNext;
    uint32_t flags;
    void *dpy;
    unsigned long window;
};

struct vk_xcb_surface_ci
{
    int32_t sType;
    const void *pNext;
    uint32_t flags;
    void *connection;
    uint32_t window;
};

typedef VkResult (*PFN_create_instance)(const struct vk_create_info *, const void *, void **);
typedef void (*PFN_destroy_instance)(void *, const void *);
typedef VkResult (*PFN_create_device)(void *, const struct vk_create_info *, const void *, void **);
typedef void (*PFN_destroy_device)(void *, const void *);
typedef VkResult (*PFN_create_xlib_surface)(void *, const struct vk_xlib_surface_ci *, const void *, VkHandle *);
typedef VkResult (*PFN_create_xcb_surface)(void *, const struct vk_xcb_surface_ci *, const void *, VkHandle *);
typedef void (*PFN_destroy_surface)(void *, VkHandle, const void *);
typedef VkResult (*PFN_create_swapchain)(void *, const struct vk_swapchain_ci *, const void *, VkHandle *);
typedef void (*PFN_destroy_swapchain)(void *, VkHandle, const void *);
typedef VkResult (*PFN_queue_present)(void *, const struct vk_present_info *);

struct instance
{
    struct instance *next;
    void *key, *handle;
    PFN_gipa gipa;
    PFN_destroy_instance destroy;
    PFN_create_xlib_surface create_xlib_surface;
    PFN_create_xcb_surface create_xcb_surface;
    PFN_destroy_surface destroy_surface;
};

struct device
{
    struct device *next;
    void *key;
    PFN_gdpa gdpa;
    PFN_destroy_device destroy;
    PFN_queue_present present;
    PFN_create_swapchain create_swapchain;
    PFN_destroy_swapchain destroy_swapchain;
};

struct surface
{
    struct surface *next;
    void *instance_key;
    VkHandle handle;
    uint32_t window;
};

/* The fields after "window" belong to vkQueuePresentKHR and vkDestroySwapchainKHR, which have the swap chain to
 * themselves (the application synchronizes them). */
struct swapchain
{
    struct swapchain *next;
    void *device_key;
    VkHandle handle;
    uint32_t window;
    long long checked; /* when the window was last looked at */
    long long quiet_until, quiet; /* no waits until then; how long the next pause is */
    int offscreen, watching, late;
    struct swapchain *wait_next; /* only linked under x_lock while polling */
    int wake_fd, notified;
    unsigned int late_drawn; /* the count of drawings when a wait ran out */
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct instance *instances;
static struct device *devices;
static struct surface *surfaces;
static struct swapchain *swapchains;

static int opt_mode = 1; /* 0: wait for no present, 1: for those to windows off the screen, 2: for all */
static long long opt_timeout = 100000000ll;
static int opt_debug;

__attribute__((constructor)) static void read_options(void)
{
    const char *s = getenv("NUXFX_PRESENT_WAIT");
    if (s && !strcmp(s, "all")) opt_mode = 2;
    else if (s && !strcmp(s, "off")) opt_mode = 0;
    if ((s = getenv("NUXFX_PRESENT_TIMEOUT_MS")) && atoi(s) > 0) opt_timeout = atoi(s) * 1000000ll;
    opt_debug = (s = getenv("NUXFX_PRESENT_DEBUG")) && *s && strcmp(s, "0");
}

static long long now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000000ll + ts.tv_nsec;
}

/* objects of one instance or device share the loader's dispatch table: its address is their key */
static void *dispatch_key(const void *handle)
{
    return *(void *const *)handle;
}

static struct instance *instance_get(void *key)
{
    struct instance *in;
    pthread_mutex_lock(&lock);
    for (in = instances; in && in->key != key; in = in->next) ;
    pthread_mutex_unlock(&lock);
    return in;
}

static struct device *device_get(void *key)
{
    struct device *d;
    pthread_mutex_lock(&lock);
    for (d = devices; d && d->key != key; d = d->next) ;
    pthread_mutex_unlock(&lock);
    return d;
}

static struct swapchain *swapchain_get(VkHandle handle)
{
    struct swapchain *sc;
    pthread_mutex_lock(&lock);
    for (sc = swapchains; sc && sc->handle != handle; sc = sc->next) ;
    pthread_mutex_unlock(&lock);
    return sc;
}

/*
 * The X server, asked over a connection of the layer's own (libxcb, taken at run time; the DAMAGE requests are built
 * here, so libxcb-damage is not needed). XCB calls and watch state are protected by x_lock. Each present
 * releases the lock while sleeping so an unrelated window can still draw and collect its own events.
 *
 * Where Wine keeps a client window: one that Wine copies from sits in Wine's 1x1 "dummy parent" (and is redirected),
 * one on the screen in its top-level window. A DAMAGE object on such a window reports each drawing into it, and the
 * X server draws a present there when it runs it.
 */
typedef struct { unsigned int sequence; } xcb_cookie;
typedef struct { const char *name; int global_id; } xcb_extension;
typedef struct { size_t count; xcb_extension *ext; uint8_t opcode; uint8_t isvoid; } xcb_protocol_request;
struct xcb_ext_reply { uint8_t type, pad; uint16_t sequence; uint32_t length; uint8_t present, major, first_event, first_error; };

static pthread_mutex_t x_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t x_once = PTHREAD_ONCE_INIT;
static xcb_extension damage_ext = {"DAMAGE", 0};
static struct
{
    void *c;
    int fd, damage_event;
    int (*has_error)(void *);
    int (*get_fd)(void *);
    uint32_t (*generate_id)(void *);
    int (*flush)(void *);
    void *(*poll_for_event)(void *);
    unsigned int (*send_request)(void *, int, struct iovec *, const xcb_protocol_request *);
    void *(*wait_for_reply)(void *, unsigned int, void **);
    const struct xcb_ext_reply *(*get_extension_data)(void *, xcb_extension *);
    xcb_cookie (*query_tree)(void *, uint32_t);
    void *(*query_tree_reply)(void *, xcb_cookie, void **);
    xcb_cookie (*get_geometry)(void *, uint32_t);
    void *(*get_geometry_reply)(void *, xcb_cookie, void **);
    xcb_cookie (*get_attributes)(void *, uint32_t);
    void *(*get_attributes_reply)(void *, xcb_cookie, void **);
} X;
static uint32_t dummy_parent;

/* a window watched with DAMAGE by "users" swap chains; "drawn" counts the drawings into it */
static struct watch
{
    uint32_t window, damage;
    unsigned int drawn;
    int users;
    struct swapchain *waiting;
} watches[MAX_WATCHES];

static void x_open(void)
{
    void *lib = dlopen("libxcb.so.1", RTLD_NOW | RTLD_LOCAL), *(*connect)(const char *, int *), *reply, *error = NULL;
    void (*disconnect)(void *);
    const struct xcb_ext_reply *ext;
    xcb_protocol_request req = {2, &damage_ext, 0, 0};
    uint32_t version[3] = {0, 1, 1}; /* DamageQueryVersion 1.1, after the request's header */
    struct iovec parts[4];
    void *c;

    if (!lib) return;
#define GET(field, name) (*(void **)&X.field = dlsym(lib, name))
    *(void **)&connect = dlsym(lib, "xcb_connect");
    *(void **)&disconnect = dlsym(lib, "xcb_disconnect");
    if (!connect || !disconnect || !GET(has_error, "xcb_connection_has_error") ||
        !GET(get_fd, "xcb_get_file_descriptor") || !GET(generate_id, "xcb_generate_id") || !GET(flush, "xcb_flush") ||
        !GET(poll_for_event, "xcb_poll_for_event") || !GET(send_request, "xcb_send_request") ||
        !GET(wait_for_reply, "xcb_wait_for_reply") || !GET(get_extension_data, "xcb_get_extension_data") ||
        !GET(query_tree, "xcb_query_tree") || !GET(query_tree_reply, "xcb_query_tree_reply") ||
        !GET(get_geometry, "xcb_get_geometry") || !GET(get_geometry_reply, "xcb_get_geometry_reply") ||
        !GET(get_attributes, "xcb_get_window_attributes") ||
        !GET(get_attributes_reply, "xcb_get_window_attributes_reply"))
        return;
#undef GET
    if (!(c = connect(NULL, NULL))) return;
    if (X.has_error(c)) { disconnect(c); return; }
    ext = X.get_extension_data(c, &damage_ext);
    if (!ext || !ext->present)
    {
        if (opt_debug) fprintf(stderr, "nuxfx_present: the X server has no DAMAGE extension\n");
        disconnect(c);
        return;
    }
    parts[2].iov_base = version;
    parts[2].iov_len = sizeof(version);
    parts[3].iov_base = NULL;
    parts[3].iov_len = 0;
    reply = X.wait_for_reply(c, X.send_request(c, 1, parts + 2, &req), &error);
    free(error);
    if (!reply) { disconnect(c); return; }
    free(reply);
    X.damage_event = ext->first_event;
    X.fd = X.get_fd(c);
    X.c = c;
}

static int x_ready(void)
{
    static int told;
    pthread_once(&x_once, x_open);
    if (!X.c && opt_debug && !told++) fprintf(stderr, "nuxfx_present: no X connection: presents do not wait\n");
    return X.c && !X.has_error(X.c);
}

/* a DAMAGE request without a reply: Create (1) or Destroy (2) */
static void x_damage_request(uint8_t opcode, const uint32_t *body, size_t words)
{
    xcb_protocol_request req = {2, &damage_ext, opcode, 1};
    uint32_t out[4] = {0};
    struct iovec parts[4];
    memcpy(out + 1, body, words * 4);
    parts[2].iov_base = out;
    parts[2].iov_len = (words + 1) * 4;
    parts[3].iov_base = NULL;
    parts[3].iov_len = 0;
    X.send_request(X.c, 0, parts + 2, &req);
}

/* a round trip: the X server has handled every request before it */
static void x_sync(uint32_t window)
{
    void *error = NULL;
    free(X.query_tree_reply(X.c, X.query_tree(X.c, window), &error));
    free(error);
}

static void x_event(const uint8_t *ev)
{
    uint32_t drawable, damage;
    int i;
    if ((ev[0] & 0x7f) != X.damage_event) return;
    memcpy(&drawable, ev + 4, 4);
    memcpy(&damage, ev + 8, 4);
    for (i = 0; i < MAX_WATCHES; i++)
    {
        struct watch *w = &watches[i];
        struct swapchain *sc;
        if (!w->users || w->window != drawable || w->damage != damage) continue;
        w->drawn++;
        /* Another queue can drain the shared X socket just before this
         * window enters ppoll. Keep its wakeup readable across that gap. */
        for (sc = w->waiting; sc; sc = sc->wait_next)
        {
            if (sc->notified) continue;
            while (eventfd_write(sc->wake_fd, 1) < 0 && errno == EINTR) {}
            sc->notified = 1;
        }
        break;
    }
}

static void x_read_events(void)
{
    void *ev;
    while ((ev = X.poll_for_event(X.c)))
    {
        x_event(ev);
        free(ev);
    }
}

static struct watch *watch_find(uint32_t window)
{
    int i;
    for (i = 0; i < MAX_WATCHES; i++)
        if (watches[i].users && watches[i].window == window) return &watches[i];
    return NULL;
}

/* one more user of the window's watch, which is made with its DAMAGE object if there is none */
static struct watch *watch_add(uint32_t window)
{
    struct watch *w = watch_find(window);
    uint32_t body[3];
    int i;
    if (w) { w->users++; return w; }
    for (i = 0; i < MAX_WATCHES && watches[i].users; i++) ;
    if (i == MAX_WATCHES) return NULL;
    w = &watches[i];
    w->window = window;
    w->damage = X.generate_id(X.c);
    w->drawn = 0;
    w->users = 1;
    body[0] = w->damage;
    body[1] = window;
    body[2] = 0; /* DamageReportRawRectangles: an event for each drawing */
    x_damage_request(1, body, 3);
    x_sync(window); /* the next present is drawn with the DAMAGE object there */
    return w;
}

static void watch_release(uint32_t window)
{
    struct watch *w;
    pthread_mutex_lock(&x_lock);
    if (X.c && (w = watch_find(window)) && !--w->users)
    {
        x_damage_request(2, &w->damage, 1);
        X.flush(X.c);
    }
    pthread_mutex_unlock(&x_lock);
}

/* whether Wine copies from the window: it is mapped (the X server draws presents into it) and kept off the screen */
static int window_offscreen(uint32_t window)
{
    struct { uint8_t type, pad; uint16_t sequence; uint32_t length; uint32_t root, parent; } *tree;
    struct { uint8_t type, depth; uint16_t sequence; uint32_t length; uint32_t root; int16_t x, y; uint16_t w, h; } *geo;
    uint8_t *attr;
    uint32_t parent, root;
    void *error = NULL;
    int one, viewable;

    /* Issue both queries before blocking on either reply. */
    xcb_cookie attrs = X.get_attributes(X.c, window);
    xcb_cookie ancestry = X.query_tree(X.c, window);
    attr = X.get_attributes_reply(X.c, attrs, &error);
    free(error);
    viewable = attr && attr[26] == 2; /* map_state IsViewable */
    free(attr);
    error = NULL;
    tree = X.query_tree_reply(X.c, ancestry, &error);
    free(error);
    if (!tree || !viewable) { free(tree); return 0; }
    parent = tree->parent;
    root = tree->root;
    free(tree);
    if (!parent || parent == root) return 0;
    if (parent == dummy_parent) return 1;
    error = NULL;
    geo = X.get_geometry_reply(X.c, X.get_geometry(X.c, parent), &error);
    free(error);
    if (!geo) return 0;
    one = geo->w == 1 && geo->h == 1;
    free(geo);
    if (one) dummy_parent = parent;
    return one;
}

/* whether a present to the swap chain waits; if so, the count of drawings into its window before the present */
static int before_present(struct swapchain *sc, unsigned int *drawn)
{
    struct watch *w = NULL;
    long long t;
    int was;

    if (!sc->window) return 0;
    t = now_ns();
    if (sc->late && t < sc->quiet_until)
    {
        /* the X server drew into the window after the wait had run out: it only had to wait for the GPU */
        pthread_mutex_lock(&x_lock);
        if (X.c && (w = watch_find(sc->window)))
        {
            x_read_events();
            if (w->drawn != sc->late_drawn)
            {
                sc->late = 0;
                sc->quiet = sc->quiet_until = 0;
            }
        }
        pthread_mutex_unlock(&x_lock);
        w = NULL;
    }
    if (t < sc->quiet_until) return 0;
    pthread_mutex_lock(&x_lock);
    if (!x_ready()) { pthread_mutex_unlock(&x_lock); return 0; }
    if (!sc->checked || t - sc->checked >= 250000000ll)
    {
        was = sc->offscreen;
        sc->offscreen = opt_mode == 2 || window_offscreen(sc->window);
        /* A synchronous reply can pull another window's event into XCB. */
        if (!sc->offscreen) x_read_events();
        if (opt_debug && (!sc->checked || was != sc->offscreen))
            fprintf(stderr, "nuxfx_present: swap chain %#llx, window %#x %s\n", (unsigned long long)sc->handle,
                    sc->window, sc->offscreen ? "off the screen: presents wait" : "on the screen");
        sc->checked = t;
    }
    if (sc->offscreen)
    {
        if (sc->watching) w = watch_find(sc->window);
        else if ((w = watch_add(sc->window))) sc->watching = 1;
        if (w)
        {
            x_read_events();
            *drawn = w->drawn;
        }
    }
    pthread_mutex_unlock(&x_lock);
    return w != NULL;
}

/* after the present: until the X server has drawn into the window, or the time is out */
static int after_present(struct swapchain *sc, unsigned int drawn, long long deadline)
{
    struct watch *w;
    int done = 0;

    pthread_mutex_lock(&x_lock);
    while ((w = watch_find(sc->window)))
    {
        struct swapchain **link;
        struct timespec ts;
        struct pollfd fds[2];
        long long left;
        int ret, err;

        x_read_events();
        if (w->drawn != drawn) { done = 1; break; }
        if (X.has_error(X.c) || (left = deadline - now_ns()) <= 0) break;
        if (sc->wake_fd < 0)
        {
            sc->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
            if (sc->wake_fd < 0) break;
        }
        sc->wait_next = w->waiting;
        w->waiting = sc;
        fds[0] = (struct pollfd){ .fd = X.fd, .events = POLLIN };
        fds[1] = (struct pollfd){ .fd = sc->wake_fd, .events = POLLIN };
        ts.tv_sec = left / 1000000000ll;
        ts.tv_nsec = left % 1000000000ll;
        pthread_mutex_unlock(&x_lock);
        ret = ppoll(fds, 2, &ts, NULL);
        err = errno;
        pthread_mutex_lock(&x_lock);

        /* This swap chain keeps the watch alive until the present returns. */
        for (link = &w->waiting; *link != sc; link = &(*link)->wait_next) {}
        *link = sc->wait_next;
        sc->wait_next = NULL;
        if (sc->notified)
        {
            eventfd_t count;
            while (eventfd_read(sc->wake_fd, &count) < 0 && errno == EINTR) {}
            sc->notified = 0;
        }
        if ((ret < 0 && err != EINTR) || (ret > 0 && (fds[0].revents & POLLNVAL))) break;
    }
    pthread_mutex_unlock(&x_lock);
    return done;
}

static VkResult layer_QueuePresentKHR(void *queue, const struct vk_present_info *info)
{
    struct device *d = device_get(dispatch_key(queue));
    struct swapchain *sc[MAX_SWAPCHAINS];
    unsigned int drawn[MAX_SWAPCHAINS];
    int wait[MAX_SWAPCHAINS], any = 0;
    VkResult res, r;
    long long deadline;
    uint32_t i, n;

    if (!d) return VK_ERROR_INITIALIZATION_FAILED;
    n = info->count;
    if (!opt_mode || !n || n > MAX_SWAPCHAINS) return d->present(queue, info);
    for (i = 0; i < n; i++)
    {
        sc[i] = swapchain_get(info->swapchains[i]);
        wait[i] = sc[i] && before_present(sc[i], &drawn[i]);
        any |= wait[i];
    }
    res = d->present(queue, info);
    if (!any) return res;
    /* All images were submitted together. A stalled window must not
     * multiply the timeout by the number of swap chains in this call. */
    deadline = now_ns() + opt_timeout;
    for (i = 0; i < n; i++)
    {
        long long t0, t1;
        int done;
        if (!wait[i]) continue;
        r = info->results ? info->results[i] : res;
        if (r < 0) continue;
        t0 = now_ns();
        done = after_present(sc[i], drawn[i], deadline);
        t1 = now_ns();
        if (done)
        {
            sc[i]->quiet = 0;
            sc[i]->late = 0;
        }
        else
        {
            sc[i]->quiet = sc[i]->quiet ? sc[i]->quiet * 2 : 1000000000ll;
            if (sc[i]->quiet > 60000000000ll) sc[i]->quiet = 60000000000ll;
            sc[i]->quiet_until = t1 + sc[i]->quiet;
            sc[i]->late = 1;
            sc[i]->late_drawn = drawn[i];
        }
        if (opt_debug)
            fprintf(stderr, "nuxfx_present: swap chain %#llx, window %#x: %s after %.3f ms\n",
                    (unsigned long long)info->swapchains[i], sc[i]->window, done ? "drawn" : "not drawn, gave up",
                    (t1 - t0) / 1e6);
    }
    return res;
}

static VkResult layer_CreateSwapchainKHR(void *device, const struct vk_swapchain_ci *ci, const void *alloc,
                                         VkHandle *out)
{
    struct device *d = device_get(dispatch_key(device));
    struct swapchain *sc;
    struct surface *s;
    VkResult res;

    if (!d) return VK_ERROR_INITIALIZATION_FAILED;
    res = d->create_swapchain(device, ci, alloc, out);
    if (res != VK_SUCCESS || !(sc = calloc(1, sizeof(*sc)))) return res;
    sc->wake_fd = -1;
    sc->device_key = d->key;
    sc->handle = *out;
    pthread_mutex_lock(&lock);
    for (s = surfaces; s && s->handle != ci->surface; s = s->next) ;
    sc->window = s ? s->window : 0;
    sc->next = swapchains;
    swapchains = sc;
    pthread_mutex_unlock(&lock);
    return res;
}

static void swapchain_forget(struct swapchain *sc)
{
    if (sc->watching) watch_release(sc->window);
    if (sc->wake_fd >= 0) close(sc->wake_fd);
    free(sc);
}

static void layer_DestroySwapchainKHR(void *device, VkHandle handle, const void *alloc)
{
    struct device *d = device_get(dispatch_key(device));
    struct swapchain **p, *sc = NULL;

    if (!d) return;
    pthread_mutex_lock(&lock);
    for (p = &swapchains; *p; p = &(*p)->next)
        if ((*p)->handle == handle && (*p)->device_key == d->key)
        {
            sc = *p;
            *p = sc->next;
            break;
        }
    pthread_mutex_unlock(&lock);
    if (sc) swapchain_forget(sc);
    d->destroy_swapchain(device, handle, alloc);
}

static void layer_DestroyDevice(void *device, const void *alloc)
{
    struct device **p, *d = NULL;
    struct swapchain **q, *sc, *gone = NULL;
    void *key;

    if (!device) return;
    key = dispatch_key(device);
    pthread_mutex_lock(&lock);
    for (p = &devices; *p; p = &(*p)->next)
        if ((*p)->key == key)
        {
            d = *p;
            *p = d->next;
            break;
        }
    for (q = &swapchains; *q;)
        if ((*q)->device_key == key) { sc = *q; *q = sc->next; sc->next = gone; gone = sc; }
        else q = &(*q)->next;
    pthread_mutex_unlock(&lock);
    while ((sc = gone)) { gone = sc->next; swapchain_forget(sc); }
    if (!d) return;
    d->destroy(device, alloc);
    free(d);
}

static PFN_void layer_GetDeviceProcAddr(void *device, const char *name)
{
    struct device *d = device ? device_get(dispatch_key(device)) : NULL;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_void)layer_GetDeviceProcAddr;
    if (!d) return NULL;
    if (!strcmp(name, "vkDestroyDevice")) return (PFN_void)layer_DestroyDevice;
    if (!strcmp(name, "vkQueuePresentKHR")) return d->present ? (PFN_void)layer_QueuePresentKHR : NULL;
    if (!strcmp(name, "vkCreateSwapchainKHR")) return d->create_swapchain ? (PFN_void)layer_CreateSwapchainKHR : NULL;
    if (!strcmp(name, "vkDestroySwapchainKHR")) return d->destroy_swapchain ? (PFN_void)layer_DestroySwapchainKHR : NULL;
    return d->gdpa(device, name);
}

static VkResult layer_CreateDevice(void *pd, const struct vk_create_info *ci, const void *alloc, void **out)
{
    struct instance *in = instance_get(dispatch_key(pd));
    struct layer_device_ci *chain;
    PFN_create_device create;
    struct device *d;
    PFN_gipa gipa;
    PFN_gdpa gdpa;
    VkResult res;

    for (chain = (struct layer_device_ci *)ci->pNext; chain; chain = (struct layer_device_ci *)chain->pNext)
        if (chain->sType == ST_LOADER_DEVICE_CREATE_INFO && chain->function == VK_LAYER_LINK_INFO) break;
    if (!in || !chain || !chain->u.link) return VK_ERROR_INITIALIZATION_FAILED;
    gipa = chain->u.link->next_gipa;
    gdpa = chain->u.link->next_gdpa;
    chain->u.link = chain->u.link->pNext;
    if (!(create = (PFN_create_device)gipa(in->handle, "vkCreateDevice"))) return VK_ERROR_INITIALIZATION_FAILED;
    if ((res = create(pd, ci, alloc, out)) != VK_SUCCESS) return res;

    if (!(d = calloc(1, sizeof(*d))))
    {
        PFN_destroy_device destroy = (PFN_destroy_device)gdpa(*out, "vkDestroyDevice");
        if (destroy) destroy(*out, alloc);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    d->key = dispatch_key(*out);
    d->gdpa = gdpa;
    d->destroy = (PFN_destroy_device)gdpa(*out, "vkDestroyDevice");
    d->present = (PFN_queue_present)gdpa(*out, "vkQueuePresentKHR");
    d->create_swapchain = (PFN_create_swapchain)gdpa(*out, "vkCreateSwapchainKHR");
    d->destroy_swapchain = (PFN_destroy_swapchain)gdpa(*out, "vkDestroySwapchainKHR");
    pthread_mutex_lock(&lock);
    d->next = devices;
    devices = d;
    pthread_mutex_unlock(&lock);
    return VK_SUCCESS;
}

static void add_surface(struct instance *in, VkHandle handle, uint32_t window)
{
    struct surface *s = calloc(1, sizeof(*s));
    if (!s) return;
    s->instance_key = in->key;
    s->handle = handle;
    s->window = window;
    pthread_mutex_lock(&lock);
    s->next = surfaces;
    surfaces = s;
    pthread_mutex_unlock(&lock);
}

static VkResult layer_CreateXlibSurfaceKHR(void *instance, const struct vk_xlib_surface_ci *ci, const void *alloc,
                                           VkHandle *out)
{
    struct instance *in = instance_get(dispatch_key(instance));
    VkResult res;
    if (!in) return VK_ERROR_INITIALIZATION_FAILED;
    res = in->create_xlib_surface(instance, ci, alloc, out);
    if (res == VK_SUCCESS) add_surface(in, *out, (uint32_t)ci->window);
    return res;
}

static VkResult layer_CreateXcbSurfaceKHR(void *instance, const struct vk_xcb_surface_ci *ci, const void *alloc,
                                          VkHandle *out)
{
    struct instance *in = instance_get(dispatch_key(instance));
    VkResult res;
    if (!in) return VK_ERROR_INITIALIZATION_FAILED;
    res = in->create_xcb_surface(instance, ci, alloc, out);
    if (res == VK_SUCCESS) add_surface(in, *out, ci->window);
    return res;
}

static void layer_DestroySurfaceKHR(void *instance, VkHandle handle, const void *alloc)
{
    struct instance *in = instance_get(dispatch_key(instance));
    struct surface **p, *s;
    if (!in) return;
    pthread_mutex_lock(&lock);
    for (p = &surfaces; *p; p = &(*p)->next)
        if ((*p)->handle == handle && (*p)->instance_key == in->key)
        {
            s = *p;
            *p = s->next;
            free(s);
            break;
        }
    pthread_mutex_unlock(&lock);
    in->destroy_surface(instance, handle, alloc);
}

static VkResult layer_CreateInstance(const struct vk_create_info *ci, const void *alloc, void **out)
{
    struct layer_instance_ci *chain;
    PFN_create_instance create;
    struct instance *in;
    PFN_gipa gipa;
    VkResult res;

    for (chain = (struct layer_instance_ci *)ci->pNext; chain; chain = (struct layer_instance_ci *)chain->pNext)
        if (chain->sType == ST_LOADER_INSTANCE_CREATE_INFO && chain->function == VK_LAYER_LINK_INFO) break;
    if (!chain || !chain->u.link) return VK_ERROR_INITIALIZATION_FAILED;
    gipa = chain->u.link->next_gipa;
    chain->u.link = chain->u.link->pNext;
    if (!(create = (PFN_create_instance)gipa(NULL, "vkCreateInstance"))) return VK_ERROR_INITIALIZATION_FAILED;
    if ((res = create(ci, alloc, out)) != VK_SUCCESS) return res;

    if (!(in = calloc(1, sizeof(*in))))
    {
        PFN_destroy_instance destroy = (PFN_destroy_instance)gipa(*out, "vkDestroyInstance");
        if (destroy) destroy(*out, alloc);
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    in->key = dispatch_key(*out);
    in->handle = *out;
    in->gipa = gipa;
    in->destroy = (PFN_destroy_instance)gipa(*out, "vkDestroyInstance");
    in->create_xlib_surface = (PFN_create_xlib_surface)gipa(*out, "vkCreateXlibSurfaceKHR");
    in->create_xcb_surface = (PFN_create_xcb_surface)gipa(*out, "vkCreateXcbSurfaceKHR");
    in->destroy_surface = (PFN_destroy_surface)gipa(*out, "vkDestroySurfaceKHR");
    pthread_mutex_lock(&lock);
    in->next = instances;
    instances = in;
    pthread_mutex_unlock(&lock);
    return VK_SUCCESS;
}

static void layer_DestroyInstance(void *instance, const void *alloc)
{
    struct instance **p, *in = NULL;
    struct surface **q, *s;
    void *key;

    if (!instance) return;
    key = dispatch_key(instance);
    pthread_mutex_lock(&lock);
    for (p = &instances; *p; p = &(*p)->next)
        if ((*p)->key == key)
        {
            in = *p;
            *p = in->next;
            break;
        }
    for (q = &surfaces; *q;)
        if ((*q)->instance_key == key) { s = *q; *q = s->next; free(s); }
        else q = &(*q)->next;
    pthread_mutex_unlock(&lock);
    if (!in) return;
    in->destroy(instance, alloc);
    free(in);
}

EXPORT PFN_void nuxfx_GetDeviceProcAddr(void *device, const char *name)
{
    return layer_GetDeviceProcAddr(device, name);
}

EXPORT PFN_void nuxfx_GetInstanceProcAddr(void *instance, const char *name)
{
    struct instance *in;
    PFN_void next;

    if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_void)nuxfx_GetInstanceProcAddr;
    if (!strcmp(name, "vkCreateInstance")) return (PFN_void)layer_CreateInstance;
    if (!instance || !(in = instance_get(dispatch_key(instance)))) return NULL;
    if (!strcmp(name, "vkDestroyInstance")) return (PFN_void)layer_DestroyInstance;
    if (!strcmp(name, "vkCreateDevice")) return (PFN_void)layer_CreateDevice;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_void)nuxfx_GetDeviceProcAddr;
    if (!strcmp(name, "vkCreateXlibSurfaceKHR")) return in->create_xlib_surface ? (PFN_void)layer_CreateXlibSurfaceKHR : NULL;
    if (!strcmp(name, "vkCreateXcbSurfaceKHR")) return in->create_xcb_surface ? (PFN_void)layer_CreateXcbSurfaceKHR : NULL;
    if (!strcmp(name, "vkDestroySurfaceKHR")) return in->destroy_surface ? (PFN_void)layer_DestroySurfaceKHR : NULL;
    if (!(next = in->gipa(instance, name))) return NULL;
    if (!strcmp(name, "vkDestroyDevice")) return (PFN_void)layer_DestroyDevice;
    if (!strcmp(name, "vkQueuePresentKHR")) return (PFN_void)layer_QueuePresentKHR;
    if (!strcmp(name, "vkCreateSwapchainKHR")) return (PFN_void)layer_CreateSwapchainKHR;
    if (!strcmp(name, "vkDestroySwapchainKHR")) return (PFN_void)layer_DestroySwapchainKHR;
    return next;
}

EXPORT VkResult vkNegotiateLoaderLayerInterfaceVersion(struct layer_negotiate *v)
{
    if (!v || v->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT) return VK_ERROR_INITIALIZATION_FAILED;
    if (v->version > 2) v->version = 2;
    if (v->version >= 2)
    {
        v->gipa = nuxfx_GetInstanceProcAddr;
        v->gdpa = nuxfx_GetDeviceProcAddr;
        v->gpdpa = NULL;
    }
    return VK_SUCCESS;
}
