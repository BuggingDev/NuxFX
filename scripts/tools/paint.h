// SPDX-License-Identifier: GPL-3.0-or-later
// Optional Direct2D solid paints. Leave bitmap samples, gradients and brush opacity alone.
API uint32_t GetEnvironmentVariableA(const char *, char *, uint32_t);
API uint32_t GetModuleFileNameW(HANDLE, WCHAR *, uint32_t);

typedef struct { float r, g, b, a; } paint_color;
static struct { uint32_t rgb; paint_color value; } paints[128];
static uint32_t paint_count;
static _Atomic(void *) native_solid, native_color, native_clear;
static atomic_int solid_ready;

static int paint_hex(const char *p, unsigned n, uint32_t *out)
{
    unsigned result = 0;
    for (unsigned i = 0; i < n; i++) {
        unsigned c = p[i];
        if (c >= '0' && c <= '9') c -= '0';
        else if (c >= 'a' && c <= 'f') c -= 'a' - 10;
        else return 0;
        result = result * 16 + c;
    }
    *out = result;
    return 1;
}

static void read_paints(void)
{
    // Child programs inherit the launcher's environment too.
    const WCHAR *editor = u"AfterFX.exe";
    WCHAR path[512];
    uint32_t n = GetModuleFileNameW(NULL, path, 512);
    if (!n || n >= 512) return;
    while (n && path[n-1] != '\\' && path[n-1] != '/') n--;
    for (unsigned i = 0; ; i++) {
        if (path[n+i] != editor[i]) return;
        if (!editor[i]) break;
    }
    char text[128 * 14 + 1];
    n = GetEnvironmentVariableA("NUX_AE_PAINTS", text, sizeof(text));
    if (!n || n >= sizeof(text) || n % 14) return;
    for (unsigned i = 0; i < n / 14; i++) {
        uint32_t v;
        if (!paint_hex(text + i*14, 6, &paints[i].rgb) || !paint_hex(text + i*14+6, 8, &v)) return;
        paints[i].value = (paint_color){(v >> 24) / 255.f, ((v >> 16) & 255) / 255.f,
                                       ((v >> 8) & 255) / 255.f, (v & 255) / 255.f};
    }
    paint_count = n / 14;
}

static const paint_color *recolor(const paint_color *input, paint_color *out)
{
    if (!input || !(input->r >= 0 && input->r <= 1 && input->g >= 0 && input->g <= 1 &&
                    input->b >= 0 && input->b <= 1 && input->a > 0)) return input;
    unsigned rgb = ((unsigned)(input->r*255 + .5f) << 16) | ((unsigned)(input->g*255 + .5f) << 8)
                   | (unsigned)(input->b*255 + .5f);
    for (unsigned i = 0; i < paint_count; i++) {
        if (paints[i].rgb != rgb) continue;
        *out = paints[i].value;
        out->a *= input->a;
        return out;
    }
    return input;
}

static void set_paint(void *brush, const paint_color *color)
{
    paint_color temp;
    ((void (*)(void *, const paint_color *))atomic_load(&native_color))(brush, recolor(color, &temp));
}

static HRESULT solid_paint(void *c, const paint_color *color, const void *props, void **out)
{
    paint_color temp;
    HRESULT (*create)(void *, const paint_color *, const void *, void **) = atomic_load(&native_solid);
    HRESULT hr = create(c, recolor(color, &temp), props, out);
    if (hr >= 0 && out && *out && !atomic_load(&solid_ready)) {
        AcquireSRWLockExclusive(&lock);
        void **table = *(void ***)*out;
        if (!atomic_load(&solid_ready)) {
            hook(table, 8, set_paint, &native_color);
            if (atomic_load(&native_color)) atomic_store(&solid_ready, 1);
        }
        ReleaseSRWLockExclusive(&lock);
    }
    return hr;
}

static void clear_paint(void *c, const paint_color *color)
{
    paint_color temp;
    ((void (*)(void *, const paint_color *))atomic_load(&native_clear))(c, recolor(color, &temp));
}

static void hook_paints(void **table)
{
    static void **context;
    if (!paint_count || (context && context != table)) return;
    context = table;
    hook(table, 8, solid_paint, &native_solid);
    hook(table, CTX_CLEAR, clear_paint, &native_clear);
}
