// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// A d2d1.dll for After Effects' own folder that adds what Wine's Direct2D leaves out.
//
// After Effects redraws a panel in part: it pushes a layer whose mask is the area to redraw, paints the background
// and then only the controls that touch this area. Wine's PushLayer() and PopLayer() do nothing, so the background
// went over the whole panel and the other controls were gone until the next complete redraw. During playback that is
// every few frames. This library loads Wine's Direct2D (nuxfx_d2d1.dll, the copy that patch_wine_d2d1.sh fixes) and
// replaces these methods in its tables:
//
//   PushLayer, PopLayer   a rectangle becomes a clip; any other mask, an opacity or an opacity brush is drawn into a
//                         bitmap that PopLayer() paints through the mask
//   Flush                 Wine shows the unfinished frame of a window target here; Direct2D does not
//   AddArc                Wine up to 11.17 puts the centre of an arc in the wrong place when its ellipse is turned.
//                         After Effects turns the ones of its round corners by 90 degrees, so buttons looked like bones
//   AddLine and the others  a line of no length between two arcs is left out: Wine gives its corners no limit, which
//                         drew lines through the whole window at the ends of pill buttons
//   AddLines              After Effects gives a point for each third of a pixel of a motion path. The ones that lie on
//                         the way between others are left out; none is moved
//   (its outlines)        a line that goes straight on or back got a spike of 25 units, seen at the end of motion paths,
//                         and sharp corners had no limit; they now end like those of Direct2D
//   Close                 Wine divides the inside of a path into triangles here, which takes 12 ms for the 1000 points
//                         of a motion path. After Effects puts this path into groups, several for each step of the
//                         time ruler, and only draws their line. The work now waits until something needs the inside
//   BeginDraw, EndDraw    between them Direct3D keeps the state of Direct2D from one drawing to the next. Wine swaps the
//                         whole state in and out for each, hundreds of times for one picture. Whatever else uses the
//                         context in between gets its own state back first
//   (its texts)           what DirectWrite draws for a text is kept, because the same ones come with every picture
//   CreateGeometryGroup, CreateTransformedGeometry
//                         Wine up to 11.17 and later builds without the fix put the corners of a rounded rectangle
//                         outside of it (left - radius); it is passed on as a path
//
// It also wakes NuxLink. After Effects stops its script timer a second after another program gets the focus, so clips
// sent from Premiere would wait until its window is clicked. See nuxlink_wait().
//
// Built without a C runtime or Windows headers (scripts/build_d2d1.sh).
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>

#define API __declspec(dllimport)
#define EXPORT __declspec(dllexport)
typedef void *HANDLE;
typedef int32_t HRESULT;
typedef uint16_t WCHAR;
typedef struct { void *ptr; } SRWLOCK;
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } GUID;

API HANDLE LoadLibraryW(const WCHAR *);
API void *GetProcAddress(HANDLE, const char *);
API HANDLE GetProcessHeap(void);
API void *HeapAlloc(HANDLE, uint32_t, size_t);
API int HeapFree(HANDLE, uint32_t, void *);
API int VirtualProtect(void *, size_t, uint32_t, uint32_t *);
API void AcquireSRWLockExclusive(SRWLOCK *);
API void ReleaseSRWLockExclusive(SRWLOCK *);
API int DisableThreadLibraryCalls(HANDLE);
API uint32_t GetCurrentThreadId(void);
API uint32_t GetCurrentProcessId(void);
API uint32_t GetFileAttributesW(const WCHAR *);
API HANDLE CreateThread(void *, size_t, uint32_t (*)(void *), void *, uint32_t, uint32_t *);
API int CloseHandle(HANDLE);
API void Sleep(uint32_t);

__attribute__((used)) const char nuxfx_mark[] = "NuxFX Direct2D layers";

// The compiler may turn loops and assignments into calls to these.
void *memcpy(void *to, const void *from, size_t n)
{
    void *start = to;
    __asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(n) : : "memory");
    return start;
}
void *memset(void *to, int value, size_t n)
{
    void *start = to;
    __asm__ volatile("rep stosb" : "+D"(to), "+c"(n) : "a"(value) : "memory");
    return start;
}

typedef struct { float x, y; } point;
typedef struct { float left, top, right, bottom; } rect;
typedef struct { rect r; float rx, ry; } rounded;
typedef struct { float a, b, c, d, x, y; } matrix;      // [a b] [c d] [x y], row vectors
typedef struct { uint32_t width, height; } size;
typedef struct { uint32_t format, alpha; } pixel_format;
typedef struct { pixel_format format; float dpi_x, dpi_y; uint32_t options; void *colors; } bitmap_properties;
typedef struct { uint32_t extend_x, extend_y, interpolation; } bitmap_brush_properties;
typedef struct { float opacity; matrix transform; } brush_properties;
typedef struct { point p1, p2, p3; } bezier;
typedef struct { point p1, p2; } quadratic;
typedef struct { point end; float rx, ry, angle; uint32_t direction, large; } arc;
typedef struct {
    rect bounds;
    void *mask;
    uint32_t antialias;
    matrix transform;
    float opacity;
    void *brush;
    uint32_t options;                                   // only read when the call has it
} layer_parameters;

enum { PREMULTIPLIED = 1, BITMAP_TARGET = 1, CLAMP = 0, NEAREST = 0, ALIASED = 1 };

// Slots of the COM tables, in the order of d2d1.h, d2d1_1.h and d2d1_3.h.
enum {
    QUERY = 0, ADDREF = 1, RELEASE = 2,
    FACTORY_GROUP = 8, FACTORY_TRANSFORMED = 9, FACTORY_RECTANGLE = 5, FACTORY_PATH = 10, FACTORY_SURFACE = 15,
    DEVICE_CONTEXT = 4,
    CTX_FILL_RECT = 17, CTX_FILL_GEOMETRY = 23, CTX_SET_TRANSFORM = 30, CTX_GET_TRANSFORM = 31, CTX_PUSH = 40, CTX_POP = 41,
    CTX_FLUSH = 42, CTX_PUSH_CLIP = 45, CTX_POP_CLIP = 46, CTX_CLEAR = 47, CTX_BEGIN = 48, CTX_END = 49, CTX_PIXEL_FORMAT = 50, CTX_DPI = 52,
    CTX_PIXEL_SIZE = 54, CTX_CREATE_BITMAP = 57, CTX_CREATE_BITMAP_BRUSH = 66, CTX_SET_TARGET = 74, CTX_GET_TARGET = 75,
    CTX_SET_BLEND = 78, CTX_GET_BLEND = 79, CTX_PUSH1 = 86, CTX_REALIZE_FILL = 92,
    BRUSH_SET_TRANSFORM = 5, BRUSH_GET_TRANSFORM = 7,
    GEOMETRY_GET = 17, TRANSFORMED_MATRIX = 18, GROUP_MODE = 17, GROUP_COUNT = 18, GROUP_SOURCES = 19, PATH_SLOTS = 22,
    SINK_BEGIN = 5, SINK_LINES = 6, SINK_BEZIERS = 7, SINK_END = 8, SINK_CLOSE = 9, SINK_LINE = 10, SINK_BEZIER = 11,
    SINK_QUADRATIC = 12, SINK_QUADRATICS = 13, SINK_ARC = 14,
    SURFACE_DEVICE = 7, D3D_IMMEDIATE = 40, D3D_SWAP = 131, D3D_SLOTS1 = 134, D3D_SLOTS4 = 149,
    DWRITE_ANALYSIS = 30,
};
#define SLOT(o, n) ((*(void ***)(o))[n])

static const GUID iid_context = {0xe8f7fe7a, 0x191c, 0x466d, {0xad, 0x95, 0x97, 0x56, 0x78, 0xbd, 0xa9, 0x98}};
static const GUID iid_context1 = {0xd37f57e4, 0x6908, 0x459f, {0xa1, 0x99, 0xe7, 0x2f, 0x24, 0xf7, 0x99, 0x87}};
static const GUID iid_surface = {0xcafcb56c, 0x6ac3, 0x4889, {0xbf, 0x47, 0x9e, 0x23, 0xbb, 0xd2, 0x60, 0xec}};
static const GUID iid_d3d_device = {0xdb6f6ddb, 0xac77, 0x4e88, {0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40}};
static const GUID iid_d3d_context1 = {0xbb2c6faa, 0xb5fb, 0x4082, {0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1}};
static const GUID iid_d3d_context4 = {0x917600da, 0xf58c, 0x4c33, {0x98, 0xd8, 0x3d, 0x15, 0xb3, 0x90, 0xfa, 0x24}};
static const GUID iid_dwrite2 = {0x0439fc60, 0xca44, 0x4994, {0x8d, 0xee, 0x3a, 0x9a, 0xf7, 0xb7, 0x32, 0xec}};
static const GUID iid_factory = {0x06152247, 0x6f50, 0x465a, {0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07}};
static const GUID iid_commands = {0xb4f34a19, 0x2383, 0x4d76, {0x94, 0xf6, 0xec, 0x34, 0x36, 0x57, 0xc3, 0xdc}};
static const GUID iid_rectangle = {0x2cd906a2, 0x12e2, 0x11dc, {0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9}};
static const GUID iid_rounded = {0x2cd906a3, 0x12e2, 0x11dc, {0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9}};
static const GUID iid_transformed = {0x2cd906bb, 0x12e2, 0x11dc, {0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9}};

static void *query(void *o, const GUID *iid)
{
    void *out = NULL;
    return o && ((HRESULT (*)(void *, const GUID *, void **))SLOT(o, QUERY))(o, iid, &out) >= 0 ? out : NULL;
}
static void release(void *o)
{
    if (o) ((uint32_t (*)(void *))SLOT(o, RELEASE))(o);
}

#ifndef trace
#define trace(...) ((void)0)
#endif

// ---- The library behind this one ----

static _Atomic(HANDLE) library;

// Wine extends an outline by 25 units where two segments have exactly the same direction: meant for a line that goes back,
// but it does so for one that goes straight on as well, and Direct2D does neither. The factor is a constant that only
// d2d_geometry_outline_add_join() reads; it becomes 0. Nothing changes when the constant or its reader is not the only one.
static void no_spikes(char *base)
{
    const char *header = base + *(const int32_t *)(base + 0x3c);
    const char *section = header + 24 + *(const uint16_t *)(header + 20);
    int sections = *(const uint16_t *)(header + 6), values = 0, readers = 0;
    float *value = NULL;
    for (int i = 0; i < sections; i++) {
        const char *s = section + 40 * i;
        uint32_t size = *(const uint32_t *)(s + 8), flags = *(const uint32_t *)(s + 36);
        float *f = (float *)(base + *(const uint32_t *)(s + 12));
        if ((flags & 0xe0000040) != 0x40000040) continue;           // constants: data that can only be read
        for (uint32_t k = 0; k < size / 4; k++)
            if (f[k] == 25.0f) { value = &f[k]; values++; }
    }
    if (values != 1) return;
    for (int i = 0; i < sections; i++) {
        const char *s = section + 40 * i, *code = base + *(const uint32_t *)(s + 12);
        uint32_t size = *(const uint32_t *)(s + 8);
        if (!(*(const uint32_t *)(s + 36) & 0x20000000) || size < 8) continue;
        for (uint32_t k = 4; k + 4 <= size; k++) {
            if (code + k + 4 + *(const int32_t *)(code + k) != (const char *)value) continue;
            const uint8_t *load = (const uint8_t *)code + k - 4;    // movss xmm, [rip + ...]
            readers += load[0] == 0xf3 && load[1] == 0x0f && load[2] == 0x10 && (load[3] & 0xc7) == 5 ? 1 : 2;
        }
    }
    uint32_t old;
    if (readers != 1 || !VirtualProtect(value, sizeof(*value), 4 /* PAGE_READWRITE */, &old)) return;
    *value = 0;
    VirtualProtect(value, sizeof(*value), old, &old);
}

static void watch_imports(char *base);

static void *wine_function(const char *name)
{
    HANDLE l = atomic_load(&library);
    if (!l) {
        // Not the one of the prefix when this copy is missing: without its fixes After Effects 27 crashes.
        l = LoadLibraryW(u"nuxfx_d2d1.dll");
        if (l) {
            no_spikes(l);
            watch_imports(l);
        }
        atomic_store(&library, l);
    }
    return l ? GetProcAddress(l, name) : NULL;
}

// Whether this code belongs to it.
static int is_wine(const void *code)
{
    const char *base = atomic_load(&library);
    if (!base) return 0;
    const char *header = base + *(const int32_t *)(base + 0x3c);
    return (size_t)((const char *)code - base) < *(const uint32_t *)(header + 0x50);    // SizeOfImage
}

static SRWLOCK lock;

// Replaces one method. The tables are shared by all objects of a class.
static void hook(void **table, int slot, void *mine, _Atomic(void *) *original)
{
    uint32_t old;
    if (table[slot] == mine || !VirtualProtect(&table[slot], sizeof(void *), 4 /* PAGE_READWRITE */, &old)) return;
    atomic_store(original, table[slot]);
    atomic_store((_Atomic(void *) *)&table[slot], mine);
    VirtualProtect(&table[slot], sizeof(void *), old, &old);
}

// ---- Matrices ----

static matrix multiply(const matrix *m, const matrix *n)
{
    return (matrix){m->a * n->a + m->b * n->c, m->a * n->b + m->b * n->d, m->c * n->a + m->d * n->c, m->c * n->b + m->d * n->d,
                    m->x * n->a + m->y * n->c + n->x, m->x * n->b + m->y * n->d + n->y};
}
static int invert(const matrix *m, matrix *out)
{
    float d = m->a * m->d - m->b * m->c;
    if (!(d > 1e-12f || d < -1e-12f)) return 0;
    *out = (matrix){m->d / d, -m->b / d, -m->c / d, m->a / d, (m->c * m->y - m->d * m->x) / d, (m->b * m->x - m->a * m->y) / d};
    return 1;
}
static int keeps_rectangles(const matrix *m)
{
    return (m->b == 0 && m->c == 0) || (m->a == 0 && m->d == 0);
}
// "No limit" is an infinite rectangle in Direct2D. Infinity times zero is not a number, so it becomes a large one.
static float limit(float v, float other)
{
    return v > -1e6f && v < 1e6f ? v : v >= 1e6f ? 1e6f : v <= -1e6f ? -1e6f : other;
}
static rect finite(const rect *r)
{
    return (rect){limit(r->left, -1e6f), limit(r->top, -1e6f), limit(r->right, 1e6f), limit(r->bottom, 1e6f)};
}

// ---- Layers ----

struct frame {
    struct frame *next;
    void *context;
    int clips;                  // clips to take back; -1: the layer was passed on to Wine (command lists)
    void *target, *bitmap;      // the real target and the bitmap that stands in for it
    void *mask, *brush;
    matrix mask_transform, world;
    float opacity;
};
static struct frame *frames;    // of all contexts, the newest first

static _Atomic(void *) wine_push, wine_push1, wine_pop, wine_flush;

static void set_transform(void *c, const matrix *m) { ((void (*)(void *, const matrix *))SLOT(c, CTX_SET_TRANSFORM))(c, m); }
static void get_transform(void *c, matrix *m) { ((void (*)(void *, matrix *))SLOT(c, CTX_GET_TRANSFORM))(c, m); }
static void set_target(void *c, void *t) { ((void (*)(void *, void *))SLOT(c, CTX_SET_TARGET))(c, t); }
static void push_clip(void *c, const matrix *m, const rect *r)
{
    set_transform(c, m);
    ((void (*)(void *, const rect *, uint32_t))SLOT(c, CTX_PUSH_CLIP))(c, r, ALIASED);
}

// The mask as a rectangle, when it is one.
static int mask_rectangle(void *mask, rect *r, matrix *m)
{
    void *g = query(mask, &iid_rectangle);
    if (g) {
        ((void (*)(void *, rect *))SLOT(g, GEOMETRY_GET))(g, r);
        release(g);
        return keeps_rectangles(m);
    }
    if ((g = query(mask, &iid_transformed))) {
        void *source = NULL;
        matrix t, all;
        ((void (*)(void *, void **))SLOT(g, GEOMETRY_GET))(g, &source);
        ((void (*)(void *, matrix *))SLOT(g, TRANSFORMED_MATRIX))(g, &t);
        release(g);
        all = multiply(&t, m);
        int found = source && mask_rectangle(source, r, &all);
        release(source);
        if (found) *m = all;
        return found;
    }
    return 0;
}

static void *stand_in(void *c)
{
    bitmap_properties p = {.options = BITMAP_TARGET};
    size s = {0, 0};
    void *bitmap = NULL;
    ((void *(*)(void *, pixel_format *))SLOT(c, CTX_PIXEL_FORMAT))(c, &p.format);
    ((void *(*)(void *, size *))SLOT(c, CTX_PIXEL_SIZE))(c, &s);
    ((void (*)(void *, float *, float *))SLOT(c, CTX_DPI))(c, &p.dpi_x, &p.dpi_y);
    p.format.alpha = PREMULTIPLIED;
    HRESULT hr = ((HRESULT (*)(void *, size, const void *, uint32_t, const bitmap_properties *, void **))SLOT(c, CTX_CREATE_BITMAP))(
        c, s, NULL, 0, &p, &bitmap);
    return hr >= 0 ? bitmap : NULL;
}

static void *whole(void *geometry);
static int push(void *c, const layer_parameters *p)
{
    void *mask = whole(p->mask);
    struct frame *f = HeapAlloc(GetProcessHeap(), 8 /* zeroed */, sizeof(*f));
    void *target = NULL, *commands;
    if (!f) return 0;
    f->context = c;
    ((void (*)(void *, void **))SLOT(c, CTX_GET_TARGET))(c, &target);
    if (!target || (commands = query(target, &iid_commands))) {
        if (target) release(commands);
        release(target);
        f->clips = -1;
    } else {
        rect bounds = finite(&p->bounds), r;
        get_transform(c, &f->world);
        matrix m = multiply(&p->transform, &f->world);
        int plain = p->opacity >= 1.0f && !p->brush, rectangle = mask && mask_rectangle(mask, &r, &m);
        if (!(plain && (!mask || rectangle)) && (f->bitmap = stand_in(c))) {
            static const float nothing[4];
            f->target = target;
            f->opacity = p->opacity;
            f->mask_transform = p->transform;
            if ((f->mask = mask)) ((uint32_t (*)(void *))SLOT(f->mask, ADDREF))(f->mask);
            if ((f->brush = p->brush)) ((uint32_t (*)(void *))SLOT(f->brush, ADDREF))(f->brush);
            set_target(c, f->bitmap);
            ((void (*)(void *, const float *))SLOT(c, CTX_CLEAR))(c, nothing);
        } else {
            release(target);
            if (rectangle) {
                r = finite(&r);
                push_clip(c, &m, &r);
                f->clips++;
            }
        }
        push_clip(c, &f->world, &bounds);
        f->clips++;
        trace("push %p clips %d bitmap %d opacity %d", c, f->clips, f->bitmap != NULL, (int)(p->opacity * 100));
    }
    int own = f->clips >= 0;
    AcquireSRWLockExclusive(&lock);
    f->next = frames;
    frames = f;
    ReleaseSRWLockExclusive(&lock);
    return own;
}

static void push_layer(void *c, const layer_parameters *p, void *layer)
{
    if (!p || !push(c, p)) ((void (*)(void *, const void *, void *))atomic_load(&wine_push))(c, p, layer);
}
static void push_layer1(void *c, const layer_parameters *p, void *layer)
{
    if (!p || !push(c, p)) ((void (*)(void *, const void *, void *))atomic_load(&wine_push1))(c, p, layer);
}

// Paints what was drawn into the layer on the real target.
static void paint(void *c, struct frame *f)
{
    matrix now, m = f->mask ? multiply(&f->mask_transform, &f->world) : (matrix){1, 0, 0, 1, 0, 0};
    bitmap_brush_properties how = {CLAMP, CLAMP, NEAREST};
    brush_properties b = {.opacity = f->opacity};
    void *brush = NULL;
    if (!invert(&m, &b.transform)) return;                      // a mask without an area
    ((HRESULT (*)(void *, void *, const bitmap_brush_properties *, const brush_properties *, void **))SLOT(c, CTX_CREATE_BITMAP_BRUSH))(
        c, f->bitmap, &how, &b, &brush);
    if (!brush) return;
    uint32_t blend = ((uint32_t (*)(void *))SLOT(c, CTX_GET_BLEND))(c);
    if (blend) ((void (*)(void *, uint32_t))SLOT(c, CTX_SET_BLEND))(c, 0);
    get_transform(c, &now);
    set_transform(c, &m);
    if (f->mask || f->brush) {
        void *shape = f->mask;
        matrix old, t;
        if (f->brush) {
            // The opacity brush belongs to the coordinates of the layer, not to those of the mask.
            ((void (*)(void *, matrix *))SLOT(f->brush, BRUSH_GET_TRANSFORM))(f->brush, &old);
            t = multiply(&old, &f->world);
            t = multiply(&t, &b.transform);
            ((void (*)(void *, const matrix *))SLOT(f->brush, BRUSH_SET_TRANSFORM))(f->brush, &t);
        }
        if (!shape) {
            rect all = {-1e6f, -1e6f, 1e6f, 1e6f};
            void *factory = NULL;
            ((void (*)(void *, void **))SLOT(c, 3))(c, &factory);
            ((HRESULT (*)(void *, const rect *, void **))SLOT(factory, FACTORY_RECTANGLE))(factory, &all, &shape);
            release(factory);
        }
        if (shape) ((void (*)(void *, void *, void *, void *))SLOT(c, CTX_FILL_GEOMETRY))(c, shape, brush, f->brush);
        if (!f->mask) release(shape);
        if (f->brush) ((void (*)(void *, const matrix *))SLOT(f->brush, BRUSH_SET_TRANSFORM))(f->brush, &old);
    } else {
        rect all = {0, 0, 1e6f, 1e6f};
        ((void (*)(void *, const rect *, void *))SLOT(c, CTX_FILL_RECT))(c, &all, brush);
    }
    set_transform(c, &now);
    if (blend) ((void (*)(void *, uint32_t))SLOT(c, CTX_SET_BLEND))(c, blend);
    release(brush);
}

static void pop_layer(void *c)
{
    struct frame **p, *f;
    AcquireSRWLockExclusive(&lock);
    for (p = &frames; (f = *p) && f->context != c; p = &f->next) ;
    if (f) *p = f->next;
    ReleaseSRWLockExclusive(&lock);
    if (!f || f->clips < 0) {
        ((void (*)(void *))atomic_load(&wine_pop))(c);
    } else {
        while (f->clips--) ((void (*)(void *))SLOT(c, CTX_POP_CLIP))(c);
        if (f->bitmap) {
            set_target(c, f->target);
            paint(c, f);
            release(f->bitmap);
            release(f->target);
            release(f->mask);
            release(f->brush);
        }
    }
    if (f) HeapFree(GetProcessHeap(), 0, f);
}

static HRESULT flush(void *c, uint64_t *tag1, uint64_t *tag2)
{
    (void)c;
    if (tag1) *tag1 = 0;
    if (tag2) *tag2 = 0;
    return 0;
}

// ---- Round corners ----

static _Atomic(void *) wine_group, wine_transformed, wine_arc, wine_begin, wine_end, wine_line, wine_lines, wine_bezier,
    wine_beziers, wine_quadratic, wine_quadratics, wine_close, wine_fill, wine_realize,
    wine_group_release, wine_begin_draw, wine_end_draw, wine_analysis,
    wine_new_device, wine_compile;
__attribute__((used)) _Atomic(void *) wine_path[PATH_SLOTS];

// Turned by a multiple of 90 degrees, an ellipse is one that is not turned, with its radii exchanged or not.
// The paths that are being made, and those whose Close() Wine has not seen yet. Wine joins the outlines of two
// segments without a miter limit, so a line of rounding error between two arcs (the ends of a pill button) that points
// backwards gets a corner as long as the window: hence the start and the last point.
typedef struct { void *sink; point start, last; uint32_t segments; uint8_t open, wrong, waiting; point *lines; uint32_t count, room; } making;
enum { MAKING = 256, MANY = 32 };
static making paths[MAKING];
static int paths_end;                                   // no entry in use from here on
static atomic_int waiting_paths;
static SRWLOCK path_lock;
static _Atomic uint32_t grouping;                       // the thread that makes a group whose path may wait
static int group_waits;                                 // it does (under group_lock)
static ptrdiff_t sink_offset;                           // from a path to its sink: Wine keeps both in one object

static making *find(void *sink)
{
    for (int i = 0; i < paths_end; i++)
        if (paths[i].sink == sink) return &paths[i];
    return NULL;
}
static void forget(making *m)
{
    if (m->waiting) atomic_fetch_sub(&waiting_paths, 1);
    if (m->lines) HeapFree(GetProcessHeap(), 0, m->lines);
    *m = (making){0};
    while (paths_end && !paths[paths_end - 1].sink) paths_end--;
}

// Something needs the inside of this geometry: now Wine gets the Close() of a path that waits for it.
__attribute__((used)) void nuxfx_finish(void *geometry)
{
    if (!geometry || !atomic_load(&waiting_paths)) return;
    void *sink = (char *)geometry + sink_offset;
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    if (m && m->waiting) {
        forget(m);
        ((HRESULT (*)(void *))atomic_load(&wine_close))(sink);
    }
    ReleaseSRWLockExclusive(&path_lock);
}

static void send_lines(void *sink);
static HRESULT close_path(void *sink)
{
    HRESULT hr;
    send_lines(sink);
    // Wine makes paths of its own, for areas and groups, and looks into them right after this.
    int own = is_wine(__builtin_return_address(0)) && atomic_load(&grouping) != GetCurrentThreadId();
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    if (m && !own && !m->waiting && !m->open && !m->wrong && m->segments >= MANY) {
        m->waiting = 1;
        atomic_fetch_add(&waiting_paths, 1);
        if (atomic_load(&grouping) == GetCurrentThreadId()) group_waits = 1;
        hr = 0;
    } else {
        int twice = m && m->waiting;
        if (m) forget(m);
        hr = ((HRESULT (*)(void *))atomic_load(&wine_close))(sink);
        if (twice) hr = (HRESULT)0x88990001;            // D2DERR_WRONG_STATE
    }
    ReleaseSRWLockExclusive(&path_lock);
    return hr;
}
// Wine releases a sink through its path, so this sees the end of both.
static uint32_t release_path(void *path)
{
    AcquireSRWLockExclusive(&path_lock);
    uint32_t left = ((uint32_t (*)(void *))atomic_load(&wine_path[RELEASE]))(path);
    making *m = left ? NULL : find((char *)path + sink_offset);
    if (m) forget(m);
    ReleaseSRWLockExclusive(&path_lock);
    return left;
}

// The methods of a path that ask about the finished path, all with other parameters: finish it and go on to Wine's.
#define ASK(slot) \
    void nuxfx_ask_##slot(void); \
    __asm__(".globl nuxfx_ask_" #slot "\nnuxfx_ask_" #slot ":\n" \
            "subq $0x78, %rsp\nmovq %rcx, 0x20(%rsp)\nmovq %rdx, 0x28(%rsp)\nmovq %r8, 0x30(%rsp)\nmovq %r9, 0x38(%rsp)\n" \
            "movups %xmm1, 0x40(%rsp)\nmovups %xmm2, 0x50(%rsp)\nmovups %xmm3, 0x60(%rsp)\ncall nuxfx_finish\n" \
            "movq 0x20(%rsp), %rcx\nmovq 0x28(%rsp), %rdx\nmovq 0x30(%rsp), %r8\nmovq 0x38(%rsp), %r9\n" \
            "movups 0x40(%rsp), %xmm1\nmovups 0x50(%rsp), %xmm2\nmovups 0x60(%rsp), %xmm3\naddq $0x78, %rsp\n" \
            "jmpq *wine_path+8*" #slot "(%rip)\n");
ASK(4) ASK(5) ASK(6) ASK(7) ASK(8) ASK(9) ASK(10) ASK(11) ASK(12) ASK(13) ASK(14) ASK(15) ASK(16) ASK(18) ASK(19) ASK(20) ASK(21)
static void (*const asks[PATH_SLOTS])(void) = {
    [4] = nuxfx_ask_4, nuxfx_ask_5, nuxfx_ask_6, nuxfx_ask_7, nuxfx_ask_8, nuxfx_ask_9, nuxfx_ask_10, nuxfx_ask_11, nuxfx_ask_12,
    nuxfx_ask_13, nuxfx_ask_14, nuxfx_ask_15, nuxfx_ask_16, [18] = nuxfx_ask_18, nuxfx_ask_19, nuxfx_ask_20, nuxfx_ask_21,
};

static float size_of(float v) { return v < 0 ? -v : v; }
static int same(point a, point b)
{
    float most = size_of(a.x) > size_of(a.y) ? size_of(a.x) : size_of(a.y);
    return size_of(a.x - b.x) <= most * 4e-6f && size_of(a.y - b.y) <= most * 4e-6f;
}

// The next point of the figure of this sink: 0 when the figure is there already. A return to the start ends on it.
static int advance(void *sink, point *to)
{
    int moves = 1;
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    if (m && !m->open) m->wrong = 1;
    if (m && m->open) {
        if (same(m->start, *to)) *to = m->start;
        moves = !same(m->last, *to);
        if (moves) m->last = *to;
        m->segments++;
    }
    ReleaseSRWLockExclusive(&path_lock);
    return moves;
}

// Leaves out the points of a long line that lie on the way between others: After Effects gives one for each third of a
// pixel. No point moves; the line stays within 1/50000 of its size. from is the point before. Returns the new count.
static float root(float v)
{
    __asm__("sqrtss %0, %0" : "+x"(v));
    return v;
}
static uint32_t thin_out(point from, point *p, uint32_t count)
{
    float l = from.x, r = from.x, t = from.y, b = from.y;
    for (uint32_t i = 0; i < count; i++) {
        if (!(p[i].x - p[i].x == 0 && p[i].y - p[i].y == 0)) return count;      // not a number
        l = p[i].x < l ? p[i].x : l;
        r = p[i].x > r ? p[i].x : r;
        t = p[i].y < t ? p[i].y : t;
        b = p[i].y > b ? p[i].y : b;
    }
    float allowed = (r - l > b - t ? r - l : b - t) * 2e-5f, before = 0;
    point low = {0, 0}, high = {0, 0};                  // the directions that pass all points since from
    uint32_t kept = 0;
    int narrow = 0;
    for (uint32_t i = 0; i < count; i++) {
        point d = {p[i].x - from.x, p[i].y - from.y};
        float length = root(d.x * d.x + d.y * d.y);
        if (i && (length < before || (narrow && (low.x * d.y - low.y * d.x < 0 || d.x * high.y - d.y * high.x < 0)))) {
            from = p[i - 1];                            // kept <= i - 1, so nothing unread is overwritten
            p[kept++] = from;
            d = (point){p[i].x - from.x, p[i].y - from.y};
            length = root(d.x * d.x + d.y * d.y);
            narrow = 0;
        }
        before = length;
        if (length <= allowed) continue;
        float s = allowed / length;
        point one = {d.x + d.y * s, d.y - d.x * s}, two = {d.x - d.y * s, d.y + d.x * s};
        if (!narrow || low.x * one.y - low.y * one.x > 0) low = one;
        if (!narrow || high.x * two.y - high.y * two.x < 0) high = two;
        narrow = 1;
    }
    if (count) p[kept++] = p[count - 1];
    return kept;
}

// Lines are collected until the figure ends or goes on with a curve, and reach Wine together.
static void send_lines(void *sink)
{
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    point *p = m ? m->lines : NULL;
    uint32_t count = 0;
    if (p) {
        if (m->count >= 2 * MANY) m->count = thin_out(m->last, p, m->count);
        for (uint32_t i = 0; i < m->count; i++) {
            if (same(m->start, p[i])) p[i] = m->start;
            m->segments++;
            if (same(m->last, p[i])) continue;
            m->last = p[count++] = p[i];
        }
        m->lines = NULL;
        m->count = m->room = 0;
    }
    ReleaseSRWLockExclusive(&path_lock);
    if (count) ((void (*)(void *, const point *, uint32_t))atomic_load(&wine_lines))(sink, p, count);
    if (p) HeapFree(GetProcessHeap(), 0, p);
}
static int collect(void *sink, const point *p, uint32_t count)
{
    int done = 0;
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    if (m && m->open && count < 1u << 24) {
        if (m->count + count > m->room) {
            uint32_t room = (m->count + count) * 2 + 16;
            point *more = HeapAlloc(GetProcessHeap(), 0, room * sizeof(*more));
            if (more && m->count) memcpy(more, m->lines, m->count * sizeof(*more));
            if (more && m->lines) HeapFree(GetProcessHeap(), 0, m->lines);
            if (more) {
                m->lines = more;
                m->room = room;
            }
        }
        if (m->count + count <= m->room) {
            for (uint32_t i = 0; i < count; i++) m->lines[m->count++] = p[i];
            done = 1;
        }
    }
    ReleaseSRWLockExclusive(&path_lock);
    return done;
}

static void begin_figure(void *sink, point start, uint32_t kind)
{
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    if (m && m->waiting) {                              // after Close(), which Wine has to know to refuse this
        forget(m);
        ((HRESULT (*)(void *))atomic_load(&wine_close))(sink);
    } else {
        for (int i = 0; !m && i < MAKING; i++)
            if (!paths[i].sink) {
                m = &paths[i];
                m->sink = sink;
                if (i >= paths_end) paths_end = i + 1;
            }
        if (m) {                                        // with 256 others it goes to Wine as it is
            if (m->open) m->wrong = 1;
            m->open = 1;
            m->start = m->last = start;
        }
    }
    ReleaseSRWLockExclusive(&path_lock);
    ((void (*)(void *, point, uint32_t))atomic_load(&wine_begin))(sink, start, kind);
}
static void end_figure(void *sink, uint32_t end)
{
    send_lines(sink);
    AcquireSRWLockExclusive(&path_lock);
    making *m = find(sink);
    if (m) {
        if (!m->open) m->wrong = 1;
        m->open = 0;
    }
    ReleaseSRWLockExclusive(&path_lock);
    ((void (*)(void *, uint32_t))atomic_load(&wine_end))(sink, end);
}
static void add_lines(void *sink, const point *p, uint32_t count)
{
    if (collect(sink, p, count)) return;
    send_lines(sink);
    for (uint32_t i = 0; i < count; i++) {
        point to = p[i];
        if (advance(sink, &to)) ((void (*)(void *, const point *, uint32_t))atomic_load(&wine_lines))(sink, &to, 1);
    }
}
static void add_line(void *sink, point p) { add_lines(sink, &p, 1); }
static void add_beziers(void *sink, const bezier *b, uint32_t count)
{
    send_lines(sink);
    for (uint32_t i = 0; i < count; i++) {
        bezier one = b[i];
        advance(sink, &one.p3);
        ((void (*)(void *, const bezier *, uint32_t))atomic_load(&wine_beziers))(sink, &one, 1);
    }
}
static void add_bezier(void *sink, const bezier *b) { add_beziers(sink, b, 1); }
static void add_quadratics(void *sink, const quadratic *q, uint32_t count)
{
    send_lines(sink);
    for (uint32_t i = 0; i < count; i++) {
        quadratic one = q[i];
        advance(sink, &one.p2);
        ((void (*)(void *, const quadratic *, uint32_t))atomic_load(&wine_quadratics))(sink, &one, 1);
    }
}
static void add_quadratic(void *sink, const quadratic *q) { add_quadratics(sink, q, 1); }

static void add_arc(void *sink, const arc *given)
{
    send_lines(sink);
    arc a = *given;
    int quarters = a.angle > -1e4f && a.angle < 1e4f ? (int)(a.angle / 90) : 0;
    float rest = a.angle - (float)quarters * 90;
    if (a.rx == a.ry) {
        a.angle = 0;
    } else if (rest > -1e-3f && rest < 1e-3f) {
        a.angle = 0;
        if (quarters & 1) {
            a.rx = given->ry;
            a.ry = given->rx;
        }
    }
    int moves = advance(sink, &a.end);
    if (moves) ((void (*)(void *, const arc *))atomic_load(&wine_arc))(sink, &a);
}

// A path in place of a rounded rectangle, or the geometry itself. The result has its own reference.
static void *corrected(void *factory, void *geometry)
{
    void *g = query(geometry, &iid_rounded), *path = NULL, *sink = NULL;
    rounded q;
    if (g) {
        ((void (*)(void *, rounded *))SLOT(g, GEOMETRY_GET))(g, &q);
        release(g);
        float l = q.r.left < q.r.right ? q.r.left : q.r.right, r = q.r.left < q.r.right ? q.r.right : q.r.left;
        float t = q.r.top < q.r.bottom ? q.r.top : q.r.bottom, b = q.r.top < q.r.bottom ? q.r.bottom : q.r.top;
        float x = q.rx < (r - l) / 2 ? q.rx : (r - l) / 2, y = q.ry < (b - t) / 2 ? q.ry : (b - t) / 2;
        if (x > 0 && y > 0 && ((HRESULT (*)(void *, void **))SLOT(factory, FACTORY_PATH))(factory, &path) >= 0) {
            const float k = 0.44771525f;                        // 1 - the length of the handles of a quarter circle
            const struct { point line; bezier corner; } side[4] = {
                {{r - x, t}, {{r - x * k, t}, {r, t + y * k}, {r, t + y}}},
                {{r, b - y}, {{r, b - y * k}, {r - x * k, b}, {r - x, b}}},
                {{l + x, b}, {{l + x * k, b}, {l, b - y * k}, {l, b - y}}},
                {{l, t + y}, {{l, t + y * k}, {l + x * k, t}, {l + x, t}}},
            };
            HRESULT hr = ((HRESULT (*)(void *, void **))SLOT(path, GEOMETRY_GET))(path, &sink);
            if (hr >= 0) {
                ((void (*)(void *, point, uint32_t))SLOT(sink, SINK_BEGIN))(sink, (point){l + x, t}, 0);
                for (int i = 0; i < 4; i++) {
                    ((void (*)(void *, point))SLOT(sink, SINK_LINE))(sink, side[i].line);
                    ((void (*)(void *, const bezier *))SLOT(sink, SINK_BEZIER))(sink, &side[i].corner);
                }
                ((void (*)(void *, uint32_t))SLOT(sink, SINK_END))(sink, 1 /* closed */);
                hr = ((HRESULT (*)(void *))SLOT(sink, SINK_CLOSE))(sink);
                release(sink);
            }
            if (hr >= 0) return path;
            release(path);
        }
    }
    if (geometry) ((uint32_t (*)(void *))SLOT(geometry, ADDREF))(geometry);
    return geometry;
}

// Groups without their inside. Wine copies it from the path of the group when it makes the group, so a complete one is
// made when it is needed, and lives as long as the first.
static struct { void *group, *whole; } groups[256];
static int groups_end;
static atomic_int part_groups;
static SRWLOCK group_lock;

static uint32_t release_group(void *group)
{
    void *second = NULL;
    AcquireSRWLockExclusive(&group_lock);
    uint32_t left = ((uint32_t (*)(void *))atomic_load(&wine_group_release))(group);
    for (int i = 0; !left && i < groups_end; i++)
        if (groups[i].group == group) {
            second = groups[i].whole;
            groups[i].group = groups[i].whole = NULL;
            while (groups_end && !groups[groups_end - 1].group) groups_end--;
            atomic_fetch_sub(&part_groups, 1);
            break;
        }
    ReleaseSRWLockExclusive(&group_lock);
    release(second);
    return left;
}

static HRESULT make_group(void *factory, uint32_t mode, void **geometries, uint32_t count, void **out, int may_wait)
{
    HRESULT (*create)(void *, uint32_t, void **, uint32_t, void **) = atomic_load(&wine_group);
    int place = 0;
    while (place < 256 && groups[place].group) place++;
    group_waits = 0;
    if (may_wait && place < 256) atomic_store(&grouping, GetCurrentThreadId());
    HRESULT hr = create(factory, mode, geometries, count, out);
    atomic_store(&grouping, 0);
    if (hr >= 0 && group_waits) {
        hook(*(void ***)*out, RELEASE, release_group, &wine_group_release);
        groups[place].group = *out;
        if (place >= groups_end) groups_end = place + 1;
        atomic_fetch_add(&part_groups, 1);
    }
    return hr;
}

// The geometry to use where the inside matters. It belongs to the one given.
static void *whole(void *geometry)
{
    nuxfx_finish(geometry);
    if (!geometry || !atomic_load(&part_groups)) return geometry;
    AcquireSRWLockExclusive(&group_lock);
    for (int i = 0; i < groups_end; i++) {
        if (groups[i].group != geometry) continue;
        if (!groups[i].whole) {
            uint32_t mode = ((uint32_t (*)(void *))SLOT(geometry, GROUP_MODE))(geometry);
            uint32_t count = ((uint32_t (*)(void *))SLOT(geometry, GROUP_COUNT))(geometry);
            void *factory = NULL, **from = HeapAlloc(GetProcessHeap(), 8 /* zeroed */, count * sizeof(*from));
            ((void (*)(void *, void **))SLOT(geometry, 3))(geometry, &factory);
            if (from) {
                ((void (*)(void *, void **, uint32_t))SLOT(geometry, GROUP_SOURCES))(geometry, from, count);
                if (make_group(factory, mode, from, count, &groups[i].whole, 0) < 0) groups[i].whole = NULL;
                for (uint32_t k = 0; k < count; k++) release(from[k]);
                HeapFree(GetProcessHeap(), 0, from);
            }
            release(factory);
        }
        if (groups[i].whole) geometry = groups[i].whole;
        break;
    }
    ReleaseSRWLockExclusive(&group_lock);
    return geometry;
}

static void fill_geometry(void *c, void *geometry, void *brush, void *opacity)
{
    ((void (*)(void *, void *, void *, void *))atomic_load(&wine_fill))(c, whole(geometry), brush, opacity);
}
static HRESULT realize_fill(void *c, void *geometry, float tolerance, void **out)
{
    return ((HRESULT (*)(void *, void *, float, void **))atomic_load(&wine_realize))(c, whole(geometry), tolerance, out);
}

static HRESULT create_transformed(void *factory, void *geometry, const matrix *m, void **out)
{
    void *g = corrected(factory, whole(geometry));       // it copies the inside of its source
    HRESULT hr = ((HRESULT (*)(void *, void *, const matrix *, void **))atomic_load(&wine_transformed))(factory, g, m, out);
    release(g);
    return hr;
}

static HRESULT create_group(void *factory, uint32_t mode, void **geometries, uint32_t count, void **out)
{
    void **own = geometries && count ? HeapAlloc(GetProcessHeap(), 0, count * sizeof(*own)) : NULL;
    for (uint32_t i = 0; own && i < count; i++) own[i] = corrected(factory, geometries[i]);
    AcquireSRWLockExclusive(&group_lock);
    HRESULT hr = make_group(factory, mode, own ? own : geometries, count, out, 1);
    ReleaseSRWLockExclusive(&group_lock);
    for (uint32_t i = 0; own && i < count; i++) release(own[i]);
    if (own) HeapFree(GetProcessHeap(), 0, own);
    return hr;
}

// ---- Finding the tables ----

// ---- The state of Direct3D between two drawings of Direct2D ----
//
// Wine brackets each drawing with SwapDeviceContextState(): its own state in, the one before out again. DXVK copies
// some 24 KB and counts references for each of them. The way back now waits. When the next drawing of Direct2D comes,
// both are left out; when any other method comes that uses or changes the state, the way back happens first. EndDraw()
// leaves nothing waiting.
typedef struct { void *context, *active, *previous; uint32_t thread; } bracket;
static bracket brackets[16];
static SRWLOCK state_lock;
static atomic_int drawing, d3d_hooked;
__attribute__((used)) atomic_int nuxfx_held;            // brackets with a way back that waits
__attribute__((used)) _Atomic(void *) nuxfx_d3d[D3D_SLOTS4];

typedef void swap_function(void *, void *, void **);
static swap_function *d3d_swap(void) { return (swap_function *)atomic_load(&nuxfx_d3d[D3D_SWAP]); }

static bracket *bracket_of(void *context, int make)
{
    bracket *unused = NULL;
    for (int i = 0; i < 16; i++) {
        if (brackets[i].context == context) return &brackets[i];
        if (!unused && !brackets[i].previous) unused = &brackets[i];
    }
    if (!make || !unused) return NULL;
    *unused = (bracket){.context = context};
    return unused;
}
static void *take(bracket *b)
{
    void *previous = b->previous;
    b->previous = NULL;
    atomic_fetch_sub(&nuxfx_held, 1);
    return previous;
}
static void go_back(void *context, void *previous)
{
    d3d_swap()(context, previous, NULL);
    release(previous);
}
__attribute__((used)) void nuxfx_restore(void *context)
{
    AcquireSRWLockExclusive(&state_lock);
    bracket *b = bracket_of(context, 0);
    void *previous = b && b->previous ? take(b) : NULL;
    ReleaseSRWLockExclusive(&state_lock);
    if (previous) go_back(context, previous);
}
static void restore_thread(void)
{
    uint32_t thread = GetCurrentThreadId();
    for (int i = 0; i < 16 && atomic_load(&nuxfx_held); i++) {
        void *previous = NULL, *context = NULL;
        AcquireSRWLockExclusive(&state_lock);
        if (brackets[i].previous && brackets[i].thread == thread) {
            context = brackets[i].context;
            previous = take(&brackets[i]);
        }
        ReleaseSRWLockExclusive(&state_lock);
        if (previous) go_back(context, previous);
    }
}

static void swap_state(void *context, void *state, void **out)
{
    int wine = state && is_wine(__builtin_return_address(0));
    void *previous = NULL;
    AcquireSRWLockExclusive(&state_lock);
    bracket *b = bracket_of(context, wine && out);
    if (wine && !out && b && b->active && !b->previous && atomic_load(&drawing) > 0) {      // out: wait
        ((uint32_t (*)(void *))SLOT(state, ADDREF))(state);
        b->previous = state;
        b->thread = GetCurrentThreadId();
        atomic_fetch_add(&nuxfx_held, 1);
        ReleaseSRWLockExclusive(&state_lock);
        return;
    }
    if (b && b->previous) previous = take(b);
    int there = previous && wine && out && b->active == state;
    if (b) b->active = wine && out ? state : NULL;
    ReleaseSRWLockExclusive(&state_lock);
    if (there) {                                                                            // in again: nothing to do
        *out = previous;
    } else if (previous && wine && out) {                                                   // another Direct2D context
        void *last = NULL;
        d3d_swap()(context, state, &last);
        release(last);
        *out = previous;
    } else {
        if (previous) go_back(context, previous);
        d3d_swap()(context, state, out);
    }
}

// One entry of 32 bytes for each method of ID3D11DeviceContext4, all with other parameters.
extern const char nuxfx_d3d_entries[];
__asm__(".text\n.balign 32\n.globl nuxfx_d3d_entries\nnuxfx_d3d_entries:\n"
        ".set nuxfx_slot, 0\n.rept 149\n.balign 32\n"
        "cmpl $0, nuxfx_held(%rip)\njne 1f\njmpq *nuxfx_d3d+8*nuxfx_slot(%rip)\n"
        "1: movl $nuxfx_slot, %eax\njmp nuxfx_d3d_slow\n"
        ".set nuxfx_slot, nuxfx_slot+1\n.endr\n"
        "nuxfx_d3d_slow:\nsubq $0x88, %rsp\nmovq %rcx, 0x20(%rsp)\nmovq %rdx, 0x28(%rsp)\nmovq %r8, 0x30(%rsp)\nmovq %r9, 0x38(%rsp)\n"
        "movups %xmm1, 0x40(%rsp)\nmovups %xmm2, 0x50(%rsp)\nmovups %xmm3, 0x60(%rsp)\nmovq %rax, 0x70(%rsp)\ncall nuxfx_restore\n"
        "movq 0x20(%rsp), %rcx\nmovq 0x28(%rsp), %rdx\nmovq 0x30(%rsp), %r8\nmovq 0x38(%rsp), %r9\n"
        "movups 0x40(%rsp), %xmm1\nmovups 0x50(%rsp), %xmm2\nmovups 0x60(%rsp), %xmm3\nmovq 0x70(%rsp), %rax\naddq $0x88, %rsp\n"
        "leaq nuxfx_d3d(%rip), %r11\njmpq *(%r11,%rax,8)\n");

// object: the device or the surface that Direct2D is made for. All contexts of it and of others share one table.
static void hook_state(void *object)
{
    void *device, *surface, *context = NULL, *one = NULL, *four = NULL;
    if (!object || atomic_load(&d3d_hooked)) return;
    if (!(device = query(object, &iid_d3d_device)) && (surface = query(object, &iid_surface))) {
        ((HRESULT (*)(void *, const GUID *, void **))SLOT(surface, SURFACE_DEVICE))(surface, &iid_d3d_device, &device);
        release(surface);
    }
    if (!device) return;
    ((void (*)(void *, void **))SLOT(device, D3D_IMMEDIATE))(device, &context);
    if (context) one = query(context, &iid_d3d_context1);
    if (context) four = query(context, &iid_d3d_context4);
    AcquireSRWLockExclusive(&lock);
    if (one && !atomic_load(&d3d_hooked) && (!four || four == one)) {
        void **table = *(void ***)one;
        for (int i = 7; i < (four ? D3D_SLOTS4 : D3D_SLOTS1); i++) {
            // Map, Unmap, Begin, End, GetData, Flush, GetType and GetContextFlags do not look at the state.
            if (i == 14 || i == 15 || (i >= 27 && i <= 29) || (i >= 111 && i <= 113) || i == D3D_SWAP) continue;
            hook(table, i, (void *)(nuxfx_d3d_entries + 32 * i), &nuxfx_d3d[i]);
        }
        hook(table, D3D_SWAP, (void *)swap_state, &nuxfx_d3d[D3D_SWAP]);        // last: nothing waits without the others
        atomic_store(&d3d_hooked, 1);
    }
    ReleaseSRWLockExclusive(&lock);
    release(four);
    release(one);
    release(context);
    release(device);
}

// Wine makes the device for windows and WIC bitmaps itself, and does not give it away. Its call goes through here.
static HRESULT new_device(void *adapter, uint32_t type, HANDLE software, uint32_t flags, uint32_t level, uint32_t version, void **device)
{
    HRESULT hr = ((HRESULT (*)(void *, uint32_t, HANDLE, uint32_t, uint32_t, uint32_t, void **))atomic_load(&wine_new_device))(
        adapter, type, software, flags, level, version, device);
    if (hr >= 0 && device && *device) hook_state(*device);
    return hr;
}
// Wine puts no limit to the length of a sharp corner: two lines that nearly go back on each other end in a spike across the
// panel. Direct2D stops at 10 times half of the width. The corners are made in Wine's vertex shaders; their text gets the
// limit. The text stays as it is when the line is not in it.
static HRESULT compile(const char *text, size_t size, const char *name, void *defines, void *include, const char *entry,
        const char *target, uint32_t flags, uint32_t effects, void **code, void **errors)
{
    static const char corner[] = "l = -dot(v_p, q_next) / (1.0f + dot(q_prev, q_next));";
    static const char limited[] = "l = clamp(-dot(v_p, q_next) / (1.0f + dot(q_prev, q_next)), -9.95f, 9.95f);";
    HRESULT (*next)(const char *, size_t, const char *, void *, void *, const char *, const char *, uint32_t, uint32_t, void **, void **) =
        atomic_load(&wine_compile);
    const size_t length = sizeof(corner) - 1, more = sizeof(limited) - 1;
    for (size_t i = 0; text && i + length <= size; i++) {
        size_t k = 0;
        while (k < length && text[i + k] == corner[k]) k++;
        if (k < length) continue;
        char *copy = HeapAlloc(GetProcessHeap(), 0, size - length + more);
        if (!copy) break;
        memcpy(copy, text, i);
        memcpy(copy + i, limited, more);
        memcpy(copy + i + more, text + i + length, size - i - length);
        HRESULT hr = next(copy, size - length + more, name, defines, include, entry, target, flags, effects, code, errors);
        HeapFree(GetProcessHeap(), 0, copy);
        return hr;
    }
    return next(text, size, name, defines, include, entry, target, flags, effects, code, errors);
}
static int equal(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}
static void watch_imports(char *base)
{
    const char *header = base + *(const int32_t *)(base + 0x3c);
    uint32_t imports = *(const uint32_t *)(header + 24 + 112 + 8);
    if (!imports) return;
    for (const uint32_t *library = (const uint32_t *)(base + imports); library[3]; library += 5) {
        const uint64_t *names = (const uint64_t *)(base + (library[0] ? library[0] : library[4]));
        void **functions = (void **)(base + library[4]);
        for (int i = 0; library[0] && names[i]; i++) {
            if (names[i] >> 63) continue;                           // by number
            if (equal(base + names[i] + 2, "D3D10CreateDevice1")) hook(functions, i, (void *)new_device, &wine_new_device);
            if (equal(base + names[i] + 2, "D3DCompile")) hook(functions, i, (void *)compile, &wine_compile);
        }
    }
}

static void begin_draw(void *c)
{
    atomic_fetch_add(&drawing, 1);
    ((void (*)(void *))atomic_load(&wine_begin_draw))(c);
}
static HRESULT end_draw(void *c, uint64_t *tag1, uint64_t *tag2)
{
    if (atomic_fetch_sub(&drawing, 1) <= 0) atomic_store(&drawing, 0);
    restore_thread();
    HRESULT hr = ((HRESULT (*)(void *, uint64_t *, uint64_t *))atomic_load(&wine_end_draw))(c, tag1, tag2);
    restore_thread();
    return hr;
}

// ---- Texts that were drawn before ----
//
// Wine asks DirectWrite for each text of each picture anew, and FreeType draws all its letters again. An analysis never
// changes after its creation and keeps the drawn letters, so the same text at the same place gets the one from before.
typedef struct {
    void *face;
    float em;
    uint32_t count;
    const uint16_t *indices;
    const float *advances;
    const point *offsets;
    int32_t sideways;
    uint32_t level;
} glyph_run;
typedef HRESULT analysis_function(void *, const glyph_run *, const matrix *, uint32_t, uint32_t, uint32_t, uint32_t, float, float, void **);
enum { TEXTS = 512, LETTERS = 64 };
static struct { uint64_t hash; void *analysis; uint8_t *key; uint32_t size, used; } texts[TEXTS][2];
static uint32_t text_clock;
static SRWLOCK text_lock;

static uint32_t put(uint8_t *key, uint32_t at, const void *from, uint32_t size)
{
    memcpy(key + at, from, size);
    return at + size;
}
static HRESULT analysis(void *factory, const glyph_run *run, const matrix *m, uint32_t rendering, uint32_t measuring, uint32_t fit,
    uint32_t smoothing, float x, float y, void **out)
{
    analysis_function *create = (analysis_function *)atomic_load(&wine_analysis);
    if (!run || !out || !run->face || !run->indices || run->count > LETTERS || !is_wine(__builtin_return_address(0)))
        return create(factory, run, m, rendering, measuring, fit, smoothing, x, y, out);
    // The thread is part of the key: an analysis draws its letters when they are first needed, without a lock.
    uint32_t numbers[10] = {GetCurrentThreadId(), run->count, (uint32_t)run->sideways, run->level, rendering, measuring, fit, smoothing,
        (uint32_t)(m != NULL) | (uint32_t)(run->advances != NULL) << 1 | (uint32_t)(run->offsets != NULL) << 2, 0};
    float places[3] = {run->em, x, y};
    uint8_t key[8 + sizeof(numbers) + 8 + sizeof(*m) + LETTERS * (2 + 4 + 8)];
    uint32_t size = put(key, 0, &run->face, 8);
    memcpy(&numbers[9], &places[0], 4);
    size = put(key, size, numbers, sizeof(numbers));
    size = put(key, size, &places[1], 8);
    if (m) size = put(key, size, m, sizeof(*m));
    size = put(key, size, run->indices, run->count * 2);
    if (run->advances) size = put(key, size, run->advances, run->count * 4);
    if (run->offsets) size = put(key, size, run->offsets, run->count * 8);
    uint64_t hash = 14695981039346656037ull;
    for (uint32_t i = 0; i < size; i++) hash = (hash ^ key[i]) * 1099511628211ull;
    uint32_t set = (uint32_t)(hash >> 32) % TEXTS;
    AcquireSRWLockExclusive(&text_lock);
    for (int i = 0; i < 2; i++) {
        if (texts[set][i].hash != hash || texts[set][i].size != size || !texts[set][i].analysis) continue;
        uint32_t k = 0;
        while (k < size && texts[set][i].key[k] == key[k]) k++;
        if (k < size) continue;
        *out = texts[set][i].analysis;
        ((uint32_t (*)(void *))SLOT(*out, ADDREF))(*out);
        texts[set][i].used = ++text_clock;
        ReleaseSRWLockExclusive(&text_lock);
        return 0;
    }
    ReleaseSRWLockExclusive(&text_lock);
    HRESULT hr = create(factory, run, m, rendering, measuring, fit, smoothing, x, y, out);
    if (hr < 0 || !*out) return hr;
    uint8_t *own = HeapAlloc(GetProcessHeap(), 0, size);
    if (!own) return hr;
    memcpy(own, key, size);
    ((uint32_t (*)(void *))SLOT(*out, ADDREF))(*out);
    AcquireSRWLockExclusive(&text_lock);
    int i = texts[set][1].used < texts[set][0].used;
    void *old = texts[set][i].analysis, *old_key = texts[set][i].key;
    texts[set][i].hash = hash;
    texts[set][i].analysis = *out;                      // it keeps the font face, whose address is in the key
    texts[set][i].key = own;
    texts[set][i].size = size;
    texts[set][i].used = ++text_clock;
    ReleaseSRWLockExclusive(&text_lock);
    release(old);
    if (old_key) HeapFree(GetProcessHeap(), 0, old_key);
    return hr;
}
static void hook_texts(void)
{
    static atomic_int done;
    if (atomic_exchange(&done, 1)) return;
    HANDLE dwrite = LoadLibraryW(u"dwrite.dll");
    HRESULT (*create)(uint32_t, const GUID *, void **) = dwrite ? GetProcAddress(dwrite, "DWriteCreateFactory") : NULL;
    void *factory = NULL;                               // the shared one, which Wine's Direct2D uses as well
    if (create && create(0, &iid_dwrite2, &factory) >= 0 && factory) {
        AcquireSRWLockExclusive(&lock);
        hook(*(void ***)factory, DWRITE_ANALYSIS, (void *)analysis, &wine_analysis);
        ReleaseSRWLockExclusive(&lock);
    }
    release(factory);
}

#include "paint.h"

static void hook_context(void *object)
{
    void *c = query(object, &iid_context);
    if (!c) return;
    void **table = *(void ***)c;
    hook_texts();
    AcquireSRWLockExclusive(&lock);
    hook_paints(table);
    hook(table, CTX_BEGIN, begin_draw, &wine_begin_draw);
    hook(table, CTX_END, end_draw, &wine_end_draw);
    hook(table, CTX_PUSH, push_layer, &wine_push);
    hook(table, CTX_PUSH1, push_layer1, &wine_push1);
    hook(table, CTX_POP, pop_layer, &wine_pop);
    hook(table, CTX_FLUSH, flush, &wine_flush);
    hook(table, CTX_FILL_GEOMETRY, fill_geometry, &wine_fill);
    void *newer = query(object, &iid_context1);
    if (newer) hook(*(void ***)newer, CTX_REALIZE_FILL, realize_fill, &wine_realize);
    release(newer);
    ReleaseSRWLockExclusive(&lock);
    release(c);
}

// All contexts have the same table, so one that is thrown away again is enough.
static void hook_device(void *device)
{
    static atomic_int done;
    void *c = NULL;
    if (!device || atomic_load(&done)) return;
    if (((HRESULT (*)(void *, uint32_t, void **))SLOT(device, DEVICE_CONTEXT))(device, 0, &c) >= 0 && c) {
        hook_context(c);
        release(c);
        atomic_store(&done, 1);
    }
}

// The methods of the factory that make targets and devices: hwnd, wic, dxgi, dc and one CreateDevice per version.
enum { MAKERS = 11 };
static const struct { uint8_t slot, device; } makers[MAKERS] = {
    {13, 0}, {14, 0}, {15, 0}, {16, 0}, {17, 1}, {27, 1}, {28, 1}, {29, 1}, {30, 1}, {31, 1}, {32, 1},
};
static _Atomic(void *) wine_make[MAKERS];

static HRESULT made(int i, void *made_for, HRESULT hr, void **out)
{
    if (hr >= 0 && out && *out) {
        if (makers[i].device) {
            hook_device(*out);
            hook_state(made_for);
        } else {
            hook_context(*out);
            if (makers[i].slot == FACTORY_SURFACE) hook_state(made_for);
        }
    }
    return hr;
}
#define MAKE2(i) static HRESULT make##i(void *f, void *a, void **out) \
    { return made(i, a, ((HRESULT (*)(void *, void *, void **))atomic_load(&wine_make[i]))(f, a, out), out); }
#define MAKE3(i) static HRESULT make##i(void *f, void *a, void *b, void **out) \
    { return made(i, a, ((HRESULT (*)(void *, void *, void *, void **))atomic_load(&wine_make[i]))(f, a, b, out), out); }
MAKE3(0) MAKE3(1) MAKE3(2) MAKE2(3) MAKE2(4) MAKE2(5) MAKE2(6) MAKE2(7) MAKE2(8) MAKE2(9) MAKE2(10)

// The table of the sinks: from the one of a path that is thrown away again.
static void hook_sink(void *factory)
{
    static atomic_int done;
    void *path = NULL, *sink = NULL;
    if (atomic_load(&done) || ((HRESULT (*)(void *, void **))SLOT(factory, FACTORY_PATH))(factory, &path) < 0) return;
    if (((HRESULT (*)(void *, void **))SLOT(path, GEOMETRY_GET))(path, &sink) >= 0) {
        AcquireSRWLockExclusive(&lock);
        void **table = *(void ***)sink;
        hook(table, SINK_BEGIN, begin_figure, &wine_begin);
        hook(table, SINK_LINES, add_lines, &wine_lines);
        hook(table, SINK_BEZIERS, add_beziers, &wine_beziers);
        hook(table, SINK_END, end_figure, &wine_end);
        hook(table, SINK_LINE, add_line, &wine_line);
        hook(table, SINK_BEZIER, add_bezier, &wine_bezier);
        hook(table, SINK_QUADRATIC, add_quadratic, &wine_quadratic);
        hook(table, SINK_QUADRATICS, add_quadratics, &wine_quadratics);
        hook(table, SINK_ARC, add_arc, &wine_arc);
        hook(table, SINK_CLOSE, close_path, &wine_close);
        table = *(void ***)path;
        sink_offset = (char *)sink - (char *)path;
        hook(table, RELEASE, release_path, &wine_path[RELEASE]);
        for (int i = 0; i < PATH_SLOTS; i++)
            if (asks[i]) hook(table, i, (void *)asks[i], &wine_path[i]);
        ReleaseSRWLockExclusive(&lock);
        atomic_store(&done, 1);
        ((HRESULT (*)(void *))SLOT(sink, SINK_CLOSE))(sink);
        release(sink);
    }
    release(path);
}

static void hook_factory(void *object)
{
    static void *const mine[MAKERS] = {make0, make1, make2, make3, make4, make5, make6, make7, make8, make9, make10};
    void *f = query(object, &iid_factory);
    if (!f) return;
    void **table = *(void ***)f;
    AcquireSRWLockExclusive(&lock);
    hook(table, FACTORY_GROUP, create_group, &wine_group);
    hook(table, FACTORY_TRANSFORMED, create_transformed, &wine_transformed);
    for (int i = 0; i < MAKERS; i++) hook(table, makers[i].slot, mine[i], &wine_make[i]);
    ReleaseSRWLockExclusive(&lock);
    hook_sink(f);
    release(f);
}

// NuxLink's panel in Premiere writes C:\\NuxLink\\link.txt and its script in After Effects takes it away. While the file
// is there, the main window gets the message of its own timer, which lets After Effects run its scripts once.
static struct {
    int (*enumerate)(int (*)(HANDLE, intptr_t), intptr_t);
    int (*class_name)(HANDLE, WCHAR *, int);
    uint32_t (*process)(HANDLE, uint32_t *);
    int (*visible)(HANDLE);
    int (*post)(HANDLE, uint32_t, uintptr_t, intptr_t);
} user;
static int nuxlink_wake(HANDLE window, intptr_t self)
{
    static const WCHAR main_window[] = u"AE_CApplication";
    WCHAR name[32] = {0};
    uint32_t process = 0;
    user.process(window, &process);
    // Premiere keeps an After Effects without a window for its linked clips. That one stays asleep.
    if (process != (uint32_t)self || !user.visible(window)) return 1;
    user.class_name(window, name, 32);
    for (int i = 0; main_window[i]; ++i) if (name[i] != main_window[i]) return 1;
    user.post(window, 0x113, 1, 0);                      // WM_TIMER
    return 1;
}
static uint32_t nuxlink_wait(void *unused)
{
    (void)unused;
    HANDLE library = LoadLibraryW(u"user32.dll");
    if (!library) return 0;
    *(void **)&user.enumerate = GetProcAddress(library, "EnumWindows");
    *(void **)&user.class_name = GetProcAddress(library, "GetClassNameW");
    *(void **)&user.process = GetProcAddress(library, "GetWindowThreadProcessId");
    *(void **)&user.visible = GetProcAddress(library, "IsWindowVisible");
    *(void **)&user.post = GetProcAddress(library, "PostMessageW");
    if (!user.enumerate || !user.class_name || !user.process || !user.visible || !user.post) return 0;
    for (;; Sleep(300))
        if (GetFileAttributesW(u"C:\\NuxLink\\link.txt") != 0xffffffff)
            user.enumerate(nuxlink_wake, (intptr_t)GetCurrentProcessId());
}

EXPORT HRESULT D2D1CreateFactory(uint32_t type, const GUID *iid, const void *options, void **out)
{
    static atomic_flag started = ATOMIC_FLAG_INIT;
    if (!atomic_flag_test_and_set(&started)) {
        HANDLE thread = CreateThread(NULL, 0, nuxlink_wait, NULL, 0, NULL);
        if (thread) CloseHandle(thread);
    }
    HRESULT (*create)(uint32_t, const GUID *, const void *, void **) = wine_function("D2D1CreateFactory");
    if (!create) return (HRESULT)0x80004005;
    HRESULT hr = create(type, iid, options, out);
    if (hr >= 0 && out && *out) hook_factory(*out);
    return hr;
}
EXPORT HRESULT D2D1CreateDevice(void *dxgi, const void *properties, void **device)
{
    HRESULT (*create)(void *, const void *, void **) = wine_function("D2D1CreateDevice");
    if (!create) return (HRESULT)0x80004005;
    HRESULT hr = create(dxgi, properties, device);
    if (hr >= 0 && device && *device) {
        void *factory = NULL;
        ((void (*)(void *, void **))SLOT(*device, 3))(*device, &factory);
        if (factory) hook_factory(factory);
        release(factory);
        hook_device(*device);
        hook_state(dxgi);
    }
    return hr;
}
EXPORT HRESULT D2D1CreateDeviceContext(void *surface, const void *properties, void **context)
{
    HRESULT (*create)(void *, const void *, void **) = wine_function("D2D1CreateDeviceContext");
    if (!create) return (HRESULT)0x80004005;
    HRESULT hr = create(surface, properties, context);
    if (hr >= 0 && context && *context) {
        hook_state(surface);
        void *factory = NULL;
        ((void (*)(void *, void **))SLOT(*context, 3))(*context, &factory);
        if (factory) hook_factory(factory);
        release(factory);
        hook_context(*context);
    }
    return hr;
}

int DllMain(HANDLE self, uint32_t reason, void *reserved)
{
    (void)reserved;
    if (reason == 1) {
        DisableThreadLibraryCalls(self);
        read_paints();
    }
    return 1;
}
