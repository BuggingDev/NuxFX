// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// A d3dcompiler_47.dll for After Effects' own folder that remembers results.
//
// Wine's Direct2D compiles the same six shaders again for every drawing surface,
// on the thread that draws the windows: about 1200 times in one start of After
// Effects 27. This library passes each shader to the real
// compiler (CEPHtmlEngine\d3dcompiler_47.dll) once and keeps the bytecode in
// AEGNUX_SHADER_CACHE_FILE. An entry holds the complete input, and a hit needs all
// of it to be equal: a hash collision cannot return the wrong shader.
//
// Built without a C runtime or Windows headers (scripts/build_shader_cache.sh).
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>

#define API __declspec(dllimport)
#define EXPORT __declspec(dllexport)
typedef void *HANDLE;
typedef int32_t HRESULT;
typedef uint16_t WCHAR;
typedef struct { void *ptr; } SRWLOCK;
typedef struct { uintptr_t internal, high; uint32_t offset, offset_high; HANDLE event; } OVERLAPPED;
typedef struct { uint32_t attributes, times[6], size_high, size_low; } FILE_DATA;

API HANDLE LoadLibraryW(const WCHAR *);
API void *GetProcAddress(HANDLE, const char *);
API uint32_t GetModuleFileNameW(HANDLE, WCHAR *, uint32_t);
API uint32_t GetEnvironmentVariableW(const WCHAR *, WCHAR *, uint32_t);
API int GetFileAttributesExW(const WCHAR *, int, void *);
API HANDLE CreateFileW(const WCHAR *, uint32_t, uint32_t, void *, uint32_t, uint32_t, HANDLE);
API int ReadFile(HANDLE, void *, uint32_t, uint32_t *, OVERLAPPED *);
API int WriteFile(HANDLE, const void *, uint32_t, uint32_t *, OVERLAPPED *);
API int GetFileSizeEx(HANDLE, int64_t *);
API int SetFilePointerEx(HANDLE, int64_t, int64_t *, uint32_t);
API int SetEndOfFile(HANDLE);
API int LockFileEx(HANDLE, uint32_t, uint32_t, uint32_t, uint32_t, OVERLAPPED *);
API int UnlockFileEx(HANDLE, uint32_t, uint32_t, uint32_t, OVERLAPPED *);
API int CloseHandle(HANDLE);
API HANDLE GetProcessHeap(void);
API void *HeapAlloc(HANDLE, uint32_t, size_t);
API int HeapFree(HANDLE, uint32_t, void *);
API void AcquireSRWLockExclusive(SRWLOCK *);
API void ReleaseSRWLockExclusive(SRWLOCK *);
API int DisableThreadLibraryCalls(HANDLE);

// The compiler may turn loops into calls to these.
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
static int same_bytes(const unsigned char *a, const unsigned char *b, size_t n)
{
    for (; n >= 8; a += 8, b += 8, n -= 8) {
        uint64_t x, y;
        __builtin_memcpy(&x, a, 8);
        __builtin_memcpy(&y, b, 8);
        if (x != y) return 0;
    }
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}
static size_t text_length(const char *s) { size_t n = 0; while (s[n]) ++n; return n; }
static void *allocate(size_t n) { return HeapAlloc(GetProcessHeap(), 0, n); }
static void release(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }

typedef struct Blob Blob;
struct Blob {
    const struct {
        HRESULT (*query)(Blob *, const void *, void **);
        uint32_t (*add)(Blob *);
        uint32_t (*release)(Blob *);
        void *(*data)(Blob *);
        size_t (*size)(Blob *);
    } *fn;
};
typedef struct { const char *name, *value; } Macro;
typedef HRESULT (*Compile)(const void *, size_t, const char *, const Macro *, void *, const char *,
                           const char *, uint32_t, uint32_t, Blob **, Blob **);
typedef HRESULT (*Compile2)(const void *, size_t, const char *, const Macro *, void *, const char *,
                            const char *, uint32_t, uint32_t, uint32_t, const void *, size_t, Blob **, Blob **);
typedef HRESULT (*CreateBlob)(size_t, Blob **);

// The functions of the real library, in the order of the thunks below.
#define FORWARDED(X) \
    X(D3DAssemble) X(DebugSetMute) X(D3DCompileFromFile) X(D3DCompressShaders) X(D3DCreateBlob) \
    X(D3DCreateFunctionLinkingGraph) X(D3DCreateLinker) X(D3DDecompressShaders) X(D3DDisassemble) \
    X(D3DDisassemble10Effect) X(D3DDisassemble11Trace) X(D3DDisassembleRegion) X(D3DGetBlobPart) \
    X(D3DGetDebugInfo) X(D3DGetInputAndOutputSignatureBlob) X(D3DGetInputSignatureBlob) \
    X(D3DGetOutputSignatureBlob) X(D3DGetTraceInstructionOffsets) X(D3DLoadModule) X(D3DPreprocess) \
    X(D3DReadFileToBlob) X(D3DReflect) X(D3DReflectLibrary) X(D3DReturnFailure1) X(D3DSetBlobPart) \
    X(D3DStripShader) X(D3DWriteBlobToFile)
#define NUMBER(name) F_##name,
enum { FORWARDED(NUMBER) F_D3DCompile, F_D3DCompile2, F_COUNT };
#define NAME(name) #name,
static const char *const names[F_COUNT] = { FORWARDED(NAME) "D3DCompile", "D3DCompile2" };
static _Atomic(void *) real[F_COUNT];

// scripts/build_shader_cache.sh and doctor.sh recognise the library by this text.
EXPORT const char nuxfx_shader_cache[] = "NuxFX shader cache 1";

static HANDLE self;
static WCHAR real_path[1024];

static HRESULT missing(void) { return (HRESULT)0x80004001; } // E_NOTIMPL

// Next to the editor the real compiler is in CEPHtmlEngine.
static int find_real(void)
{
    if (real_path[0]) return 1;
    WCHAR path[1024];
    uint32_t n = GetModuleFileNameW(self, path, 1024);
    static const WCHAR tail[] = u"CEPHtmlEngine\\d3dcompiler_47.dll";
    while (n && path[n - 1] != '\\') --n;
    if (!n || n + sizeof tail / sizeof *tail > 1024) return 0;
    memcpy(path + n, tail, sizeof tail);
    // The first character goes last: other threads test it.
    memcpy(real_path + 1, path + 1, sizeof path - sizeof *path);
    atomic_signal_fence(memory_order_seq_cst);
    real_path[0] = path[0];
    return 1;
}

__attribute__((used)) void *resolve(uint32_t which)
{
    void *found = atomic_load_explicit(&real[which], memory_order_acquire);
    if (found) return found;
    // LoadLibrary hands out the same module to threads that get here together.
    HANDLE module = find_real() ? LoadLibraryW(real_path) : NULL;
    if (module && module != self) found = GetProcAddress(module, names[which]);
    if (!found) found = (void *)missing;
    atomic_store_explicit(&real[which], found, memory_order_release);
    return found;
}

// Jump to the real function with every argument register as the caller set it.
#define THUNK(name) \
    EXPORT __attribute__((naked)) void name(void) \
    { \
        __asm__("pushq %%rcx\n pushq %%rdx\n pushq %%r8\n pushq %%r9\n subq $104, %%rsp\n" \
                "movups %%xmm0, 32(%%rsp)\n movups %%xmm1, 48(%%rsp)\n" \
                "movups %%xmm2, 64(%%rsp)\n movups %%xmm3, 80(%%rsp)\n" \
                "movl %0, %%ecx\n call resolve\n" \
                "movups 32(%%rsp), %%xmm0\n movups 48(%%rsp), %%xmm1\n" \
                "movups 64(%%rsp), %%xmm2\n movups 80(%%rsp), %%xmm3\n" \
                "addq $104, %%rsp\n popq %%r9\n popq %%r8\n popq %%rdx\n popq %%rcx\n jmpq *%%rax\n" \
                :: "i"(F_##name)); \
    }
FORWARDED(THUNK)

// The cache is one file of records that only grows. It is read once.
#define RECORD_MAGIC 0x31435846u // "FXC1"
#define FILE_LIMIT (192u << 20)
#define TABLE_SIZE 8192u
typedef struct {
    uint32_t magic, key_size, code_size, note_size;
    uint64_t hash, sum;
} Record;
typedef struct Entry { struct Entry *next; const Record *record; } Entry;

static SRWLOCK cache_lock;
static int cache_state; // 0 not read, 1 in use, -1 off
static WCHAR cache_path[1024];
static Entry *table[TABLE_SIZE];

static uint64_t hash_bytes(const unsigned char *p, size_t n, uint64_t h)
{
    for (; n >= 8; p += 8, n -= 8) {
        uint64_t x;
        __builtin_memcpy(&x, p, 8);
        h = (h ^ x) * 0x9e3779b97f4a7c15u;
        h ^= h >> 29;
    }
    while (n--) h = (h ^ *p++) * 0x100000001b3u;
    h ^= h >> 32;
    h *= 0xd6e8feb86659fd93u;
    return h ^ h >> 32;
}
static size_t body_size(const Record *r) { return (size_t)r->key_size + r->code_size + r->note_size; }
static const unsigned char *body(const Record *r) { return (const unsigned char *)(r + 1); }
static size_t record_size(const Record *r) { return (sizeof *r + body_size(r) + 15) & ~(size_t)15; }

static void remember(const Record *r)
{
    Entry *e = allocate(sizeof *e);
    if (!e) return;
    e->record = r;
    e->next = table[r->hash % TABLE_SIZE];
    table[r->hash % TABLE_SIZE] = e;
}

// Bytes of complete records at the start of a buffer.
static size_t scan(const unsigned char *data, size_t size, int add)
{
    size_t at = 0;
    while (size - at >= sizeof(Record)) {
        const Record *r = (const Record *)(data + at);
        if (r->magic != RECORD_MAGIC || !r->code_size || r->key_size > FILE_LIMIT ||
            r->code_size > FILE_LIMIT || r->note_size > FILE_LIMIT || record_size(r) > size - at) break;
        if (add) remember(r);
        at += record_size(r);
    }
    return at;
}

static HANDLE open_cache(void)
{
    // GENERIC_READ | GENERIC_WRITE, share everything, OPEN_ALWAYS
    HANDLE f = CreateFileW(cache_path, 0xc0000000u, 7, NULL, 4, 0x80, NULL);
    return f == (HANDLE)-1 ? NULL : f;
}
static int lock_cache(HANDLE f)
{
    OVERLAPPED at = { .offset = 0xfffffff0u, .offset_high = 0x7fffffff };
    return LockFileEx(f, 2, 0, 1, 0, &at); // exclusive
}
static void unlock_cache(HANDLE f)
{
    OVERLAPPED at = { .offset = 0xfffffff0u, .offset_high = 0x7fffffff };
    UnlockFileEx(f, 0, 1, 0, &at);
}
static unsigned char *read_cache(HANDLE f, size_t *size)
{
    int64_t length;
    *size = 0;
    if (!GetFileSizeEx(f, &length) || length <= 0 || length > FILE_LIMIT) return NULL;
    unsigned char *data = allocate((size_t)length);
    if (!data) return NULL;
    uint32_t got = 0;
    if (!SetFilePointerEx(f, 0, NULL, 0) || !ReadFile(f, data, (uint32_t)length, &got, NULL)) {
        release(data);
        return NULL;
    }
    *size = got;
    return data;
}

static int cache_ready(void) // with cache_lock held
{
    if (cache_state) return cache_state > 0;
    cache_state = -1;
    uint32_t n = GetEnvironmentVariableW(u"AEGNUX_SHADER_CACHE_FILE", cache_path, 1024);
    if (!n || n >= 1024 || !find_real()) return 0;
    HANDLE f = open_cache();
    if (!f) return 0;
    if (lock_cache(f)) {
        size_t size;
        unsigned char *data = read_cache(f, &size);
        size_t good = data ? scan(data, size, 1) : 0;
        int64_t length;
        // Drop the torn end of an interrupted write, or a file over the limit.
        if (GetFileSizeEx(f, &length) && (uint64_t)length != good && (data || length > FILE_LIMIT) &&
            SetFilePointerEx(f, (int64_t)good, NULL, 0)) SetEndOfFile(f);
        cache_state = 1;
        unlock_cache(f);
    }
    CloseHandle(f);
    return cache_state > 0;
}

static void store(const Record *r) // with cache_lock held
{
    HANDLE f = open_cache();
    if (!f) return;
    if (lock_cache(f)) {
        int64_t end;
        uint32_t size = (uint32_t)record_size(r), put = 0;
        if (GetFileSizeEx(f, &end) && end + size <= FILE_LIMIT && SetFilePointerEx(f, end, NULL, 0) &&
            (!WriteFile(f, r, size, &put, NULL) || put != size)) {
            if (SetFilePointerEx(f, end, NULL, 0)) SetEndOfFile(f);
        }
        unlock_cache(f);
    }
    CloseHandle(f);
}

// Append a field with its length, so that neighbouring fields cannot merge.
typedef struct { unsigned char *data; size_t size; } Key;
static void put(Key *k, const void *data, size_t n)
{
    uint64_t length = data ? n : ~(uint64_t)0;
    if (k->data) memcpy(k->data + k->size, &length, sizeof length);
    k->size += sizeof length;
    if (!data) return;
    if (k->data) memcpy(k->data + k->size, data, n);
    k->size += n;
}
static void put_text(Key *k, const char *s) { put(k, s, s ? text_length(s) : 0); }

typedef struct {
    const void *source; size_t source_size; const char *source_name; const Macro *macros; void *include;
    const char *entry, *target; uint32_t flags[3]; const void *extra; size_t extra_size;
} Input;

static void make_key(Key *k, const Input *in, const FILE_DATA *compiler)
{
    put(k, compiler->times + 4, 2 * sizeof(uint32_t)); // last write
    put(k, &compiler->size_low, sizeof compiler->size_low);
    put(k, in->flags, sizeof in->flags);
    put(k, in->source, in->source_size);
    put_text(k, in->source_name);
    put_text(k, in->entry);
    put_text(k, in->target);
    put(k, in->extra, in->extra_size);
    for (const Macro *m = in->macros; m && m->name; ++m) {
        put_text(k, m->name);
        put_text(k, m->value);
    }
}

// An included file is not part of the input, so a shader that can include one
// always goes to the real compiler. The test is deliberately broad: the word
// anywhere, or with an include handler a line continuation that could split it.
static int may_include(const Input *in)
{
    static const char word[] = "include";
    const char *s = in->source;
    for (size_t i = 0; i < in->source_size; ++i) {
        size_t j = 0;
        while (j < 7 && i + j < in->source_size && s[i + j] == word[j]) ++j;
        if (j == 7) return 1;
        if (in->include && s[i] == '\\' && i + 1 < in->source_size && (s[i + 1] == '\n' || s[i + 1] == '\r')) return 1;
    }
    return 0;
}

static Blob *make_blob(const void *data, size_t n)
{
    Blob *b = NULL;
    if (((CreateBlob)resolve(F_D3DCreateBlob))(n, &b) < 0 || !b) return NULL;
    memcpy(b->fn->data(b), data, n);
    return b;
}

static HRESULT call_real(const Input *in, int second, Blob **code, Blob **note)
{
    if (second) return ((Compile2)resolve(F_D3DCompile2))(in->source, in->source_size, in->source_name, in->macros,
        in->include, in->entry, in->target, in->flags[0], in->flags[1], in->flags[2], in->extra, in->extra_size,
        code, note);
    return ((Compile)resolve(F_D3DCompile))(in->source, in->source_size, in->source_name, in->macros,
        in->include, in->entry, in->target, in->flags[0], in->flags[1], code, note);
}

static HRESULT compile(const Input *in, int second, Blob **code, Blob **note)
{
    static FILE_DATA compiler;
    if (!in->source || !in->source_size || in->source_size > (16u << 20) || in->extra_size > (16u << 20) || !code ||
        may_include(in)) return call_real(in, second, code, note);

    AcquireSRWLockExclusive(&cache_lock);
    int ready = cache_ready();
    if (ready && !compiler.size_low && !GetFileAttributesExW(real_path, 0, &compiler)) ready = 0;
    ReleaseSRWLockExclusive(&cache_lock);
    if (!ready) return call_real(in, second, code, note);

    Key key = {0};
    make_key(&key, in, &compiler);
    size_t key_size = key.size;
    Record *found = allocate(sizeof *found + key_size);
    if (!found) return call_real(in, second, code, note);
    key = (Key){ (unsigned char *)(found + 1), 0 };
    make_key(&key, in, &compiler);
    uint64_t hash = hash_bytes(key.data, key_size, 0x6e7578667821u);

    const Record *hit = NULL;
    AcquireSRWLockExclusive(&cache_lock);
    for (Entry *e = table[hash % TABLE_SIZE]; e && !hit; e = e->next)
        if (e->record->hash == hash && e->record->key_size == key_size &&
            same_bytes(body(e->record), key.data, key_size)) hit = e->record;
    ReleaseSRWLockExclusive(&cache_lock); // records are never freed or changed

    if (hit && hash_bytes(body(hit), body_size(hit), hit->hash) == hit->sum) {
        Blob *made = make_blob(body(hit) + key_size, hit->code_size);
        Blob *text = made && note && hit->note_size
            ? make_blob(body(hit) + key_size + hit->code_size, hit->note_size) : NULL;
        if (made && (text || !note || !hit->note_size)) {
            release(found);
            *code = made;
            if (note) *note = text;
            return 0;
        }
        if (made) made->fn->release(made);
    }

    Blob *text = NULL;
    *code = NULL;
    HRESULT hr = call_real(in, second, code, &text);
    if (hr == 0 && *code) {
        size_t code_size = (*code)->fn->size(*code), note_size = text ? text->fn->size(text) : 0;
        size_t size = (sizeof(Record) + key_size + code_size + note_size + 15) & ~(size_t)15;
        Record *r = code_size && code_size < (16u << 20) && note_size < (1u << 20) ? allocate(size) : NULL;
        if (r) {
            unsigned char *at = (unsigned char *)(r + 1);
            memset((unsigned char *)r + size - 16, 0, 16);
            *r = (Record){ RECORD_MAGIC, (uint32_t)key_size, (uint32_t)code_size, (uint32_t)note_size, hash, 0 };
            memcpy(at, key.data, key_size);
            memcpy(at + key_size, (*code)->fn->data(*code), code_size);
            if (note_size) memcpy(at + key_size + code_size, text->fn->data(text), note_size);
            r->sum = hash_bytes(at, body_size(r), hash);
            AcquireSRWLockExclusive(&cache_lock);
            remember(r);
            store(r);
            ReleaseSRWLockExclusive(&cache_lock);
        }
    }
    release(found);
    if (note) *note = text;
    else if (text) text->fn->release(text);
    return hr;
}

EXPORT HRESULT D3DCompile(const void *source, size_t size, const char *name, const Macro *macros, void *include,
                          const char *entry, const char *target, uint32_t flags1, uint32_t flags2,
                          Blob **code, Blob **note)
{
    Input in = { source, size, name, macros, include, entry, target, { flags1, flags2, 0 }, NULL, 0 };
    return compile(&in, 0, code, note);
}

EXPORT HRESULT D3DCompile2(const void *source, size_t size, const char *name, const Macro *macros, void *include,
                           const char *entry, const char *target, uint32_t flags1, uint32_t flags2, uint32_t flags3,
                           const void *extra, size_t extra_size, Blob **code, Blob **note)
{
    Input in = { source, size, name, macros, include, entry, target, { flags1, flags2, flags3 }, extra, extra_size };
    return compile(&in, 1, code, note);
}

int DllMain(HANDLE module, uint32_t reason, void *reserved)
{
    (void)reserved;
    if (reason == 1) {
        self = module;
        DisableThreadLibraryCalls(module);
    }
    return 1;
}
