// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Compares the shader cache (d3dcompiler_47.dll next to this program) with the compiler it wraps.
#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <d3dcompiler.h>

typedef HRESULT (WINAPI *Compile2)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR,
                                   UINT, UINT, UINT, LPCVOID, SIZE_T, ID3DBlob **, ID3DBlob **);
static pD3DCompile compile[2];
static int failed;
static void check(int ok, const char *what)
{
    if (!ok) failed++;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}
static int equal(ID3DBlob *a, ID3DBlob *b)
{
    if (!a || !b) return a == b;
    return ID3D10Blob_GetBufferSize(a) == ID3D10Blob_GetBufferSize(b) &&
           !memcmp(ID3D10Blob_GetBufferPointer(a), ID3D10Blob_GetBufferPointer(b), ID3D10Blob_GetBufferSize(a));
}
// The compiler and the cache must agree the first time and again from the cache.
static void same(const char *what, const char *src, const D3D_SHADER_MACRO *m, const char *target, UINT flags)
{
    ID3DBlob *code[3] = {0}, *note[3] = {0};
    HRESULT hr[3];
    for (int i = 0; i < 3; ++i)
        hr[i] = compile[i > 0](src, strlen(src), "test", m, NULL, "main", target, flags, 0, &code[i], &note[i]);
    int ok = hr[0] == hr[1] && hr[0] == hr[2];
    for (int i = 1; i < 3; ++i) ok = ok && equal(code[0], code[i]) && equal(note[0], note[i]);
    check(ok, what);
}
static const char *included = "#define VALUE 1\n";
static HRESULT STDMETHODCALLTYPE open_file(ID3DInclude *self, D3D_INCLUDE_TYPE type, LPCSTR name, LPCVOID parent,
                                           LPCVOID *data, UINT *size)
{
    (void)self; (void)type; (void)name; (void)parent;
    *data = included; *size = (UINT)strlen(included);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE close_file(ID3DInclude *self, LPCVOID data) { (void)self; (void)data; return S_OK; }

static const char *big =
    "Texture2D t : register(t0); SamplerState s : register(s0); cbuffer c : register(b0) { float4 k[8]; };\n"
    "float4 main(float4 p : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET { float4 r = 0;\n"
    "[unroll] for (int i = 0; i < 24; ++i) r += t.Sample(s, uv + k[i % 8].xy * i) * k[(i + 3) % 8]; return r; }\n";
static DWORD WINAPI worker(void *arg)
{
    ID3DBlob *want = arg;
    for (int i = 0; i < 200; ++i) {
        ID3DBlob *code = NULL;
        if (compile[1](big, strlen(big), NULL, NULL, NULL, "main", "ps_4_0", 0, 0, &code, NULL) || !equal(want, code))
            return 1;
        ID3D10Blob_Release(code);
    }
    return 0;
}

int main(void)
{
    // In this order, as in After Effects: a name without a folder finds a module that is already loaded.
    HMODULE cache = LoadLibraryW(L"d3dcompiler_47.dll"), real = LoadLibraryW(L"CEPHtmlEngine\\d3dcompiler_47.dll");
    check(cache && GetProcAddress(cache, "nuxfx_shader_cache"), "the cache is loaded");
    check(real && real != cache && !GetProcAddress(real, "nuxfx_shader_cache"), "the compiler is a separate module");
    if (failed) return 1;
    compile[0] = (pD3DCompile)GetProcAddress(real, "D3DCompile");
    compile[1] = (pD3DCompile)GetProcAddress(cache, "D3DCompile");

    LARGE_INTEGER hz, a, b;
    QueryPerformanceFrequency(&hz);
    ID3DBlob *want = NULL, *code = NULL, *note = NULL, *text = NULL;
    compile[0](big, strlen(big), NULL, NULL, NULL, "main", "ps_4_0", 0, 0, &want, NULL);
    for (int i = 0; i < 2; ++i) {
        QueryPerformanceCounter(&a);
        compile[1](big, strlen(big), NULL, NULL, NULL, "main", "ps_4_0", 0, 0, &code, NULL);
        QueryPerformanceCounter(&b);
        printf("call %d: %.3f ms\n", i + 1, 1e3 * (b.QuadPart - a.QuadPart) / hz.QuadPart);
        check(equal(want, code), "same bytecode");
    }
    const char *ps = "float4 main() : SV_TARGET { return X; }";
    D3D_SHADER_MACRO one[] = {{"X", "1"}, {0}}, two[] = {{"X", "2"}, {0}}, split[] = {{"X1", ""}, {"X", "1"}, {0}};
    same("macro X=1", ps, one, "ps_4_0", 0);
    same("macro X=2", ps, two, "ps_4_0", 0);
    same("another macro list", ps, split, "ps_4_0", 0);
    same("other target", ps, one, "ps_5_0", 0);
    same("other flags", ps, one, "ps_4_0", D3DCOMPILE_SKIP_OPTIMIZATION | D3DCOMPILE_PACK_MATRIX_ROW_MAJOR);
    // With debug information the compiler itself gives other bytes each time.
    ID3DBlob *dbg[4] = {0};
    for (int i = 0; i < 4; ++i)
        compile[i > 1](ps, strlen(ps), "test", one, NULL, "main", "ps_4_0", D3DCOMPILE_DEBUG, 0, &dbg[i], NULL);
    printf("debug information: the compiler %s itself\n", equal(dbg[0], dbg[1]) ? "repeats" : "does not repeat");
    int cached = GetEnvironmentVariableW(L"AEGNUX_SHADER_CACHE_FILE", NULL, 0) != 0;
    check((!cached || equal(dbg[2], dbg[3])) && ID3D10Blob_GetBufferSize(dbg[0]) == ID3D10Blob_GetBufferSize(dbg[2]),
          "debug information");
    same("missing macro is an error each time", ps, NULL, "ps_4_0", 0);
    same("warnings are kept", "float4 main(float4 p : SV_POSITION) : SV_TARGET { float3 v = p; return v.xyzz; }", NULL, "ps_4_0", 0);

    ID3DIncludeVtbl table = { open_file, close_file };
    ID3DInclude handler = { &table };
    const char *inc = "#include \"x\"\nfloat4 main() : SV_TARGET { return VALUE; }";
    ID3DBlob *first = NULL, *second = NULL;
    HRESULT h1 = compile[1](inc, strlen(inc), NULL, NULL, &handler, "main", "ps_4_0", 0, 0, &first, NULL);
    included = "#define VALUE 2\n";
    HRESULT h2 = compile[1](inc, strlen(inc), NULL, NULL, &handler, "main", "ps_4_0", 0, 0, &second, NULL);
    check(!h1 && !h2 && !equal(first, second), "a changed include file is read again");

    pD3DDisassemble dis = (pD3DDisassemble)GetProcAddress(cache, "D3DDisassemble");
    check(!dis(ID3D10Blob_GetBufferPointer(want), ID3D10Blob_GetBufferSize(want), 0, NULL, &text) && text,
          "other functions reach the compiler");
    Compile2 c2[2] = { (Compile2)GetProcAddress(real, "D3DCompile2"), (Compile2)GetProcAddress(cache, "D3DCompile2") };
    ID3DBlob *x[3] = {0};
    for (int i = 0; i < 3; ++i) c2[i > 0](ps, strlen(ps), NULL, one, NULL, "main", "ps_5_0", 0, 0, 0, NULL, 0, &x[i], &note);
    check(x[0] && equal(x[0], x[1]) && equal(x[0], x[2]), "D3DCompile2");

    HANDLE t[8];
    int bad = 0;
    for (int i = 0; i < 8; ++i) t[i] = CreateThread(NULL, 0, worker, want, 0, NULL);
    for (int i = 0; i < 8; ++i) {
        DWORD rc = 1;
        WaitForSingleObject(t[i], INFINITE);
        GetExitCodeThread(t[i], &rc);
        bad += rc != 0;
    }
    check(!bad, "eight threads");
    printf("%s\n", failed ? "FAILED" : "PASSED");
    return failed != 0;
}

// Entry point for a build without the MinGW-w64 startup files.
void start(void) { ExitProcess(main()); }
