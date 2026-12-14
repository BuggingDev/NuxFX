/* SPDX-License-Identifier: GPL-3.0-or-later */
/* OpenCL.dll proxy for After Effects under Wine on AMD.
 * Forwards every OpenCL entry point to Wine's builtin opencl.dll (loaded from
 * system32 by absolute path, so this proxy in the application directory does
 * not recurse), and implements the D3D11 interop device queries
 * (clGetDeviceIDsFromD3D11KHR/NV) that neither Wine's thunk nor ROCm's ICD
 * exports. GPUFoundation looks those up by name; without them its OpenCL
 * device has no D3D11 interop adapter, BEE_IsCalderHardwareSupported fails,
 * and the Advanced 3D renderer falls back to Classic 3D. Sharing actual
 * D3D11 resources with OpenCL (clCreateFromD3D11KhrMemory etc.) is not
 * attempted: those entry points report CL_INVALID_OPERATION.
 *
 * Two more things the proxy fixes, both measured on an RX 6700 XT:
 * clCreateProgramWithSource prepends a diagnostic pragma to a copy of the
 * source - ROCm's LLVM frontend promotes -Wincompatible-pointer-types to an
 * error in GPUFoundation's embedded Memory.cl transfer kernels (the Windows
 * AMD driver warns), and without those kernels no OPENCL frame is produced
 * at all; the -Wno-* spellings cannot be used because ROCm's option parser
 * rejects them outright (instant CL_INVALID_PROGRAM_EXECUTABLE). And
 * clCreateContext/clBuildProgram substitute this process's own AMD device
 * for single-device lists: the DisplaySurface preload manager builds with
 * device handles read from the GPUSniffer shared-memory struct, handles
 * minted in the sniffer subprocess, which ROCm rejects instantly here.
 * Failures of the build/enqueue/context calls are logged (with the compiler
 * build log) to aegnux_opencl_shim.log next to this DLL; diagnostics only.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CL_TARGET_OPENCL_VERSION 220
#include <CL/cl.h>
#include <CL/cl_gl.h>

static HMODULE g_real = NULL;
static HINSTANCE g_inst = NULL;
static int g_tried = 0;
static void shim_log(const char *msg) {
    OutputDebugStringA("NUXFX-OPENCL-SHIM: ");
    OutputDebugStringA(msg);
    OutputDebugStringA("\n");
    char path[MAX_PATH];
    HMODULE self = g_inst ? (HMODULE)g_inst : GetModuleHandleA("opencl.dll");
    DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    if (n && n < MAX_PATH) {
        char *slash = strrchr(path, '\\');
        if (slash) strcpy(slash + 1, "aegnux_opencl_shim.log");
        HANDLE hf = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (hf != INVALID_HANDLE_VALUE) {
            DWORD wr = 0;
            char tick[32]; int tn = lstrlenA(msg);
            wsprintfA(tick, "[%lu] ", (unsigned long)GetTickCount());
            WriteFile(hf, tick, lstrlenA(tick), &wr, NULL);
            WriteFile(hf, msg, (DWORD)tn, &wr, NULL);
            WriteFile(hf, "\n", 1, &wr, NULL);
            CloseHandle(hf);
        }
    }
}
static FARPROC resolve_real(const char *name) {
    if (!g_tried) {
        g_tried = 1;
        char path[MAX_PATH];
        UINT n = GetSystemDirectoryA(path, MAX_PATH);
        if (n && n < MAX_PATH - 16) {
            lstrcatA(path, "\\opencl.dll");
            g_real = LoadLibraryA(path);
            if (g_real) shim_log("forwarding to system32 opencl.dll");
            else shim_log("system32 opencl.dll not loaded");
        }
    }
    if (!g_real) return NULL;
    FARPROC p = GetProcAddress(g_real, name);
    if (!p) {
        char buf[256];
        lstrcpyA(buf, "unresolved: ");
        lstrcatA(buf, name);
        shim_log(buf);
    }
    return p;
}
typedef cl_int (CL_API_CALL *pfn_generic)(void);

static cl_int (CL_API_CALL *real_clGetPlatformIDs)(cl_uint n, cl_platform_id *p, cl_uint *np) = NULL;
cl_int CL_API_CALL clGetPlatformIDs(cl_uint n, cl_platform_id *p, cl_uint *np) {
    if (!real_clGetPlatformIDs) real_clGetPlatformIDs = (cl_int (CL_API_CALL *)(cl_uint n, cl_platform_id *p, cl_uint *np))resolve_real("clGetPlatformIDs");
    if (!real_clGetPlatformIDs) return CL_INVALID_OPERATION;
    return real_clGetPlatformIDs(n, p, np);
}
static cl_int (CL_API_CALL *real_clGetDeviceIDs)(cl_platform_id p, cl_device_type t, cl_uint n, cl_device_id *d, cl_uint *nd) = NULL;
cl_int CL_API_CALL clGetDeviceIDs(cl_platform_id p, cl_device_type t, cl_uint n, cl_device_id *d, cl_uint *nd) {
    if (!real_clGetDeviceIDs) real_clGetDeviceIDs = (cl_int (CL_API_CALL *)(cl_platform_id p, cl_device_type t, cl_uint n, cl_device_id *d, cl_uint *nd))resolve_real("clGetDeviceIDs");
    if (!real_clGetDeviceIDs) return CL_INVALID_OPERATION;
    return real_clGetDeviceIDs(p, t, n, d, nd);
}
static cl_context (CL_API_CALL *real_clCreateContextFromType)(const cl_context_properties *props, cl_device_type t, void (CL_CALLBACK *cb)(const char *, const void *, size_t, void *), void *ud, cl_int *err) = NULL;
cl_context CL_API_CALL clCreateContextFromType(const cl_context_properties *props, cl_device_type t, void (CL_CALLBACK *cb)(const char *, const void *, size_t, void *), void *ud, cl_int *err) {
    if (!real_clCreateContextFromType) real_clCreateContextFromType = (cl_context (CL_API_CALL *)(const cl_context_properties *props, cl_device_type t, void (CL_CALLBACK *cb)(const char *, const void *, size_t, void *), void *ud, cl_int *err))resolve_real("clCreateContextFromType");
    if (!real_clCreateContextFromType) return NULL;
    return real_clCreateContextFromType(props, t, cb, ud, err);
}
static cl_int (CL_API_CALL *real_clRetainContext)(cl_context c) = NULL;
cl_int CL_API_CALL clRetainContext(cl_context c) {
    if (!real_clRetainContext) real_clRetainContext = (cl_int (CL_API_CALL *)(cl_context c))resolve_real("clRetainContext");
    if (!real_clRetainContext) return CL_INVALID_OPERATION;
    return real_clRetainContext(c);
}
static cl_int (CL_API_CALL *real_clReleaseContext)(cl_context c) = NULL;
cl_int CL_API_CALL clReleaseContext(cl_context c) {
    if (!real_clReleaseContext) real_clReleaseContext = (cl_int (CL_API_CALL *)(cl_context c))resolve_real("clReleaseContext");
    if (!real_clReleaseContext) return CL_INVALID_OPERATION;
    return real_clReleaseContext(c);
}
static cl_int (CL_API_CALL *real_clGetContextInfo)(cl_context c, cl_context_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetContextInfo(cl_context c, cl_context_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetContextInfo) real_clGetContextInfo = (cl_int (CL_API_CALL *)(cl_context c, cl_context_info q, size_t sz, void *v, size_t *r))resolve_real("clGetContextInfo");
    if (!real_clGetContextInfo) return CL_INVALID_OPERATION;
    return real_clGetContextInfo(c, q, sz, v, r);
}
static cl_command_queue (CL_API_CALL *real_clCreateCommandQueue)(cl_context c, cl_device_id d, cl_command_queue_properties p, cl_int *err) = NULL;
cl_command_queue CL_API_CALL clCreateCommandQueue(cl_context c, cl_device_id d, cl_command_queue_properties p, cl_int *err) {
    if (!real_clCreateCommandQueue) real_clCreateCommandQueue = (cl_command_queue (CL_API_CALL *)(cl_context c, cl_device_id d, cl_command_queue_properties p, cl_int *err))resolve_real("clCreateCommandQueue");
    if (!real_clCreateCommandQueue) return NULL;
    return real_clCreateCommandQueue(c, d, p, err);
}
static cl_command_queue (CL_API_CALL *real_clCreateCommandQueueWithProperties)(cl_context c, cl_device_id d, const cl_queue_properties *p, cl_int *err) = NULL;
cl_command_queue CL_API_CALL clCreateCommandQueueWithProperties(cl_context c, cl_device_id d, const cl_queue_properties *p, cl_int *err) {
    if (!real_clCreateCommandQueueWithProperties) real_clCreateCommandQueueWithProperties = (cl_command_queue (CL_API_CALL *)(cl_context c, cl_device_id d, const cl_queue_properties *p, cl_int *err))resolve_real("clCreateCommandQueueWithProperties");
    if (!real_clCreateCommandQueueWithProperties) return NULL;
    return real_clCreateCommandQueueWithProperties(c, d, p, err);
}
static cl_int (CL_API_CALL *real_clRetainCommandQueue)(cl_command_queue q) = NULL;
cl_int CL_API_CALL clRetainCommandQueue(cl_command_queue q) {
    if (!real_clRetainCommandQueue) real_clRetainCommandQueue = (cl_int (CL_API_CALL *)(cl_command_queue q))resolve_real("clRetainCommandQueue");
    if (!real_clRetainCommandQueue) return CL_INVALID_OPERATION;
    return real_clRetainCommandQueue(q);
}
static cl_int (CL_API_CALL *real_clReleaseCommandQueue)(cl_command_queue q) = NULL;
cl_int CL_API_CALL clReleaseCommandQueue(cl_command_queue q) {
    if (!real_clReleaseCommandQueue) real_clReleaseCommandQueue = (cl_int (CL_API_CALL *)(cl_command_queue q))resolve_real("clReleaseCommandQueue");
    if (!real_clReleaseCommandQueue) return CL_INVALID_OPERATION;
    return real_clReleaseCommandQueue(q);
}
static cl_int (CL_API_CALL *real_clGetCommandQueueInfo)(cl_command_queue q, cl_command_queue_info i, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetCommandQueueInfo(cl_command_queue q, cl_command_queue_info i, size_t sz, void *v, size_t *r) {
    if (!real_clGetCommandQueueInfo) real_clGetCommandQueueInfo = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_command_queue_info i, size_t sz, void *v, size_t *r))resolve_real("clGetCommandQueueInfo");
    if (!real_clGetCommandQueueInfo) return CL_INVALID_OPERATION;
    return real_clGetCommandQueueInfo(q, i, sz, v, r);
}
static cl_int (CL_API_CALL *real_clSetEventCallback)(cl_event e, cl_int t, void (CL_CALLBACK *cb)(cl_event, cl_int, void *), void *ud) = NULL;
cl_int CL_API_CALL clSetEventCallback(cl_event e, cl_int t, void (CL_CALLBACK *cb)(cl_event, cl_int, void *), void *ud) {
    if (!real_clSetEventCallback) real_clSetEventCallback = (cl_int (CL_API_CALL *)(cl_event e, cl_int t, void (CL_CALLBACK *cb)(cl_event, cl_int, void *), void *ud))resolve_real("clSetEventCallback");
    if (!real_clSetEventCallback) return CL_INVALID_OPERATION;
    return real_clSetEventCallback(e, t, cb, ud);
}
static cl_mem (CL_API_CALL *real_clCreateBuffer)(cl_context c, cl_mem_flags f, size_t sz, void *h, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateBuffer(cl_context c, cl_mem_flags f, size_t sz, void *h, cl_int *err) {
    if (!real_clCreateBuffer) real_clCreateBuffer = (cl_mem (CL_API_CALL *)(cl_context c, cl_mem_flags f, size_t sz, void *h, cl_int *err))resolve_real("clCreateBuffer");
    if (!real_clCreateBuffer) return NULL;
    return real_clCreateBuffer(c, f, sz, h, err);
}
static cl_mem (CL_API_CALL *real_clCreateSubBuffer)(cl_mem b, cl_mem_flags f, cl_buffer_create_type t, const void *info, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateSubBuffer(cl_mem b, cl_mem_flags f, cl_buffer_create_type t, const void *info, cl_int *err) {
    if (!real_clCreateSubBuffer) real_clCreateSubBuffer = (cl_mem (CL_API_CALL *)(cl_mem b, cl_mem_flags f, cl_buffer_create_type t, const void *info, cl_int *err))resolve_real("clCreateSubBuffer");
    if (!real_clCreateSubBuffer) return NULL;
    return real_clCreateSubBuffer(b, f, t, info, err);
}
static cl_mem (CL_API_CALL *real_clCreateImage)(cl_context c, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *h, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateImage(cl_context c, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *h, cl_int *err) {
    if (!real_clCreateImage) real_clCreateImage = (cl_mem (CL_API_CALL *)(cl_context c, cl_mem_flags f, const cl_image_format *fmt, const cl_image_desc *desc, void *h, cl_int *err))resolve_real("clCreateImage");
    if (!real_clCreateImage) return NULL;
    return real_clCreateImage(c, f, fmt, desc, h, err);
}
static cl_mem (CL_API_CALL *real_clCreateImage2D)(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t pitch, void *hp, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateImage2D(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t pitch, void *hp, cl_int *err) {
    if (!real_clCreateImage2D) real_clCreateImage2D = (cl_mem (CL_API_CALL *)(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t pitch, void *hp, cl_int *err))resolve_real("clCreateImage2D");
    if (!real_clCreateImage2D) return NULL;
    return real_clCreateImage2D(c, f, fmt, w, h, pitch, hp, err);
}
static cl_mem (CL_API_CALL *real_clCreateImage3D)(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t d, size_t rp, size_t sp, void *ptr, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateImage3D(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t d, size_t rp, size_t sp, void *ptr, cl_int *err) {
    if (!real_clCreateImage3D) real_clCreateImage3D = (cl_mem (CL_API_CALL *)(cl_context c, cl_mem_flags f, const cl_image_format *fmt, size_t w, size_t h, size_t d, size_t rp, size_t sp, void *ptr, cl_int *err))resolve_real("clCreateImage3D");
    if (!real_clCreateImage3D) return NULL;
    return real_clCreateImage3D(c, f, fmt, w, h, d, rp, sp, ptr, err);
}
static cl_mem (CL_API_CALL *real_clCreateFromGLTexture)(cl_context c, cl_mem_flags f, cl_GLenum t, cl_GLint mip, cl_GLuint tex, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateFromGLTexture(cl_context c, cl_mem_flags f, cl_GLenum t, cl_GLint mip, cl_GLuint tex, cl_int *err) {
    if (!real_clCreateFromGLTexture) real_clCreateFromGLTexture = (cl_mem (CL_API_CALL *)(cl_context c, cl_mem_flags f, cl_GLenum t, cl_GLint mip, cl_GLuint tex, cl_int *err))resolve_real("clCreateFromGLTexture");
    if (!real_clCreateFromGLTexture) return NULL;
    return real_clCreateFromGLTexture(c, f, t, mip, tex, err);
}
static cl_mem (CL_API_CALL *real_clCreateFromGLTexture2D)(cl_context c, cl_mem_flags f, cl_GLenum t, cl_GLint mip, cl_GLuint tex, cl_int *err) = NULL;
cl_mem CL_API_CALL clCreateFromGLTexture2D(cl_context c, cl_mem_flags f, cl_GLenum t, cl_GLint mip, cl_GLuint tex, cl_int *err) {
    if (!real_clCreateFromGLTexture2D) real_clCreateFromGLTexture2D = (cl_mem (CL_API_CALL *)(cl_context c, cl_mem_flags f, cl_GLenum t, cl_GLint mip, cl_GLuint tex, cl_int *err))resolve_real("clCreateFromGLTexture2D");
    if (!real_clCreateFromGLTexture2D) return NULL;
    return real_clCreateFromGLTexture2D(c, f, t, mip, tex, err);
}
static cl_int (CL_API_CALL *real_clRetainMemObject)(cl_mem m) = NULL;
cl_int CL_API_CALL clRetainMemObject(cl_mem m) {
    if (!real_clRetainMemObject) real_clRetainMemObject = (cl_int (CL_API_CALL *)(cl_mem m))resolve_real("clRetainMemObject");
    if (!real_clRetainMemObject) return CL_INVALID_OPERATION;
    return real_clRetainMemObject(m);
}
static cl_int (CL_API_CALL *real_clReleaseMemObject)(cl_mem m) = NULL;
cl_int CL_API_CALL clReleaseMemObject(cl_mem m) {
    if (!real_clReleaseMemObject) real_clReleaseMemObject = (cl_int (CL_API_CALL *)(cl_mem m))resolve_real("clReleaseMemObject");
    if (!real_clReleaseMemObject) return CL_INVALID_OPERATION;
    return real_clReleaseMemObject(m);
}
static cl_int (CL_API_CALL *real_clGetMemObjectInfo)(cl_mem m, cl_mem_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetMemObjectInfo(cl_mem m, cl_mem_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetMemObjectInfo) real_clGetMemObjectInfo = (cl_int (CL_API_CALL *)(cl_mem m, cl_mem_info q, size_t sz, void *v, size_t *r))resolve_real("clGetMemObjectInfo");
    if (!real_clGetMemObjectInfo) return CL_INVALID_OPERATION;
    return real_clGetMemObjectInfo(m, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clGetImageInfo)(cl_mem m, cl_image_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetImageInfo(cl_mem m, cl_image_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetImageInfo) real_clGetImageInfo = (cl_int (CL_API_CALL *)(cl_mem m, cl_image_info q, size_t sz, void *v, size_t *r))resolve_real("clGetImageInfo");
    if (!real_clGetImageInfo) return CL_INVALID_OPERATION;
    return real_clGetImageInfo(m, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clSetMemObjectDestructorCallback)(cl_mem m, void (CL_CALLBACK *cb)(cl_mem, void *), void *ud) = NULL;
cl_int CL_API_CALL clSetMemObjectDestructorCallback(cl_mem m, void (CL_CALLBACK *cb)(cl_mem, void *), void *ud) {
    if (!real_clSetMemObjectDestructorCallback) real_clSetMemObjectDestructorCallback = (cl_int (CL_API_CALL *)(cl_mem m, void (CL_CALLBACK *cb)(cl_mem, void *), void *ud))resolve_real("clSetMemObjectDestructorCallback");
    if (!real_clSetMemObjectDestructorCallback) return CL_INVALID_OPERATION;
    return real_clSetMemObjectDestructorCallback(m, cb, ud);
}
static cl_sampler (CL_API_CALL *real_clCreateSampler)(cl_context c, cl_bool norm, cl_addressing_mode a, cl_filter_mode f, cl_int *err) = NULL;
cl_sampler CL_API_CALL clCreateSampler(cl_context c, cl_bool norm, cl_addressing_mode a, cl_filter_mode f, cl_int *err) {
    if (!real_clCreateSampler) real_clCreateSampler = (cl_sampler (CL_API_CALL *)(cl_context c, cl_bool norm, cl_addressing_mode a, cl_filter_mode f, cl_int *err))resolve_real("clCreateSampler");
    if (!real_clCreateSampler) return NULL;
    return real_clCreateSampler(c, norm, a, f, err);
}
static cl_int (CL_API_CALL *real_clRetainSampler)(cl_sampler s) = NULL;
cl_int CL_API_CALL clRetainSampler(cl_sampler s) {
    if (!real_clRetainSampler) real_clRetainSampler = (cl_int (CL_API_CALL *)(cl_sampler s))resolve_real("clRetainSampler");
    if (!real_clRetainSampler) return CL_INVALID_OPERATION;
    return real_clRetainSampler(s);
}
static cl_int (CL_API_CALL *real_clReleaseSampler)(cl_sampler s) = NULL;
cl_int CL_API_CALL clReleaseSampler(cl_sampler s) {
    if (!real_clReleaseSampler) real_clReleaseSampler = (cl_int (CL_API_CALL *)(cl_sampler s))resolve_real("clReleaseSampler");
    if (!real_clReleaseSampler) return CL_INVALID_OPERATION;
    return real_clReleaseSampler(s);
}
static cl_int (CL_API_CALL *real_clEnqueueReadBuffer)(cl_command_queue q, cl_mem m, cl_bool blk, size_t off, size_t sz, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueReadBuffer(cl_command_queue q, cl_mem m, cl_bool blk, size_t off, size_t sz, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueReadBuffer) real_clEnqueueReadBuffer = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, size_t off, size_t sz, void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueReadBuffer");
    if (!real_clEnqueueReadBuffer) return CL_INVALID_OPERATION;
    return real_clEnqueueReadBuffer(q, m, blk, off, sz, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueReadBufferRect)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *bo, const size_t *ho, const size_t *reg, size_t brp, size_t bsp, size_t hrp, size_t hsp, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueReadBufferRect(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *bo, const size_t *ho, const size_t *reg, size_t brp, size_t bsp, size_t hrp, size_t hsp, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueReadBufferRect) real_clEnqueueReadBufferRect = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *bo, const size_t *ho, const size_t *reg, size_t brp, size_t bsp, size_t hrp, size_t hsp, void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueReadBufferRect");
    if (!real_clEnqueueReadBufferRect) return CL_INVALID_OPERATION;
    return real_clEnqueueReadBufferRect(q, m, blk, bo, ho, reg, brp, bsp, hrp, hsp, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueWriteBuffer)(cl_command_queue q, cl_mem m, cl_bool blk, size_t off, size_t sz, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueWriteBuffer(cl_command_queue q, cl_mem m, cl_bool blk, size_t off, size_t sz, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueWriteBuffer) real_clEnqueueWriteBuffer = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, size_t off, size_t sz, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueWriteBuffer");
    if (!real_clEnqueueWriteBuffer) return CL_INVALID_OPERATION;
    return real_clEnqueueWriteBuffer(q, m, blk, off, sz, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueWriteBufferRect)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *bo, const size_t *ho, const size_t *reg, size_t brp, size_t bsp, size_t hrp, size_t hsp, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueWriteBufferRect(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *bo, const size_t *ho, const size_t *reg, size_t brp, size_t bsp, size_t hrp, size_t hsp, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueWriteBufferRect) real_clEnqueueWriteBufferRect = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *bo, const size_t *ho, const size_t *reg, size_t brp, size_t bsp, size_t hrp, size_t hsp, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueWriteBufferRect");
    if (!real_clEnqueueWriteBufferRect) return CL_INVALID_OPERATION;
    return real_clEnqueueWriteBufferRect(q, m, blk, bo, ho, reg, brp, bsp, hrp, hsp, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueReadImage)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *org, const size_t *reg, size_t rp, size_t hp, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueReadImage(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *org, const size_t *reg, size_t rp, size_t hp, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueReadImage) real_clEnqueueReadImage = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *org, const size_t *reg, size_t rp, size_t hp, void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueReadImage");
    if (!real_clEnqueueReadImage) return CL_INVALID_OPERATION;
    return real_clEnqueueReadImage(q, m, blk, org, reg, rp, hp, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueWriteImage)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *org, const size_t *reg, size_t rp, size_t hp, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueWriteImage(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *org, const size_t *reg, size_t rp, size_t hp, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueWriteImage) real_clEnqueueWriteImage = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, const size_t *org, const size_t *reg, size_t rp, size_t hp, const void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueWriteImage");
    if (!real_clEnqueueWriteImage) return CL_INVALID_OPERATION;
    return real_clEnqueueWriteImage(q, m, blk, org, reg, rp, hp, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueCopyImage)(cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *doff, const size_t *reg, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueCopyImage(cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *doff, const size_t *reg, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueCopyImage) real_clEnqueueCopyImage = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *doff, const size_t *reg, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueCopyImage");
    if (!real_clEnqueueCopyImage) return CL_INVALID_OPERATION;
    return real_clEnqueueCopyImage(q, s, d, so, doff, reg, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueCopyImageToBuffer)(cl_command_queue q, cl_mem im, cl_mem bf, const size_t *org, const size_t *reg, size_t off, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueCopyImageToBuffer(cl_command_queue q, cl_mem im, cl_mem bf, const size_t *org, const size_t *reg, size_t off, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueCopyImageToBuffer) real_clEnqueueCopyImageToBuffer = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem im, cl_mem bf, const size_t *org, const size_t *reg, size_t off, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueCopyImageToBuffer");
    if (!real_clEnqueueCopyImageToBuffer) return CL_INVALID_OPERATION;
    return real_clEnqueueCopyImageToBuffer(q, im, bf, org, reg, off, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueCopyBufferToImage)(cl_command_queue q, cl_mem bf, cl_mem im, size_t off, const size_t *org, const size_t *reg, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueCopyBufferToImage(cl_command_queue q, cl_mem bf, cl_mem im, size_t off, const size_t *org, const size_t *reg, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueCopyBufferToImage) real_clEnqueueCopyBufferToImage = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem bf, cl_mem im, size_t off, const size_t *org, const size_t *reg, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueCopyBufferToImage");
    if (!real_clEnqueueCopyBufferToImage) return CL_INVALID_OPERATION;
    return real_clEnqueueCopyBufferToImage(q, bf, im, off, org, reg, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueCopyBuffer)(cl_command_queue q, cl_mem s, cl_mem d, size_t soff, size_t doff, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueCopyBuffer(cl_command_queue q, cl_mem s, cl_mem d, size_t soff, size_t doff, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueCopyBuffer) real_clEnqueueCopyBuffer = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem s, cl_mem d, size_t soff, size_t doff, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueCopyBuffer");
    if (!real_clEnqueueCopyBuffer) return CL_INVALID_OPERATION;
    return real_clEnqueueCopyBuffer(q, s, d, soff, doff, sz, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueCopyBufferRect)(cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *doff, const size_t *reg, size_t srp, size_t ssp, size_t drp, size_t dsp, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueCopyBufferRect(cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *doff, const size_t *reg, size_t srp, size_t ssp, size_t drp, size_t dsp, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueCopyBufferRect) real_clEnqueueCopyBufferRect = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem s, cl_mem d, const size_t *so, const size_t *doff, const size_t *reg, size_t srp, size_t ssp, size_t drp, size_t dsp, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueCopyBufferRect");
    if (!real_clEnqueueCopyBufferRect) return CL_INVALID_OPERATION;
    return real_clEnqueueCopyBufferRect(q, s, d, so, doff, reg, srp, ssp, drp, dsp, nw, wait, ev);
}
static void * (CL_API_CALL *real_clEnqueueMapBuffer)(cl_command_queue q, cl_mem m, cl_bool blk, cl_map_flags f, size_t off, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *err) = NULL;
void * CL_API_CALL clEnqueueMapBuffer(cl_command_queue q, cl_mem m, cl_bool blk, cl_map_flags f, size_t off, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *err) {
    if (!real_clEnqueueMapBuffer) real_clEnqueueMapBuffer = (void * (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, cl_map_flags f, size_t off, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *err))resolve_real("clEnqueueMapBuffer");
    if (!real_clEnqueueMapBuffer) return NULL;
    return real_clEnqueueMapBuffer(q, m, blk, f, off, sz, nw, wait, ev, err);
}
static void * (CL_API_CALL *real_clEnqueueMapImage)(cl_command_queue q, cl_mem m, cl_bool blk, cl_map_flags f, const size_t *org, const size_t *reg, size_t *rp, size_t *hp, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *err) = NULL;
void * CL_API_CALL clEnqueueMapImage(cl_command_queue q, cl_mem m, cl_bool blk, cl_map_flags f, const size_t *org, const size_t *reg, size_t *rp, size_t *hp, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *err) {
    if (!real_clEnqueueMapImage) real_clEnqueueMapImage = (void * (CL_API_CALL *)(cl_command_queue q, cl_mem m, cl_bool blk, cl_map_flags f, const size_t *org, const size_t *reg, size_t *rp, size_t *hp, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *err))resolve_real("clEnqueueMapImage");
    if (!real_clEnqueueMapImage) return NULL;
    return real_clEnqueueMapImage(q, m, blk, f, org, reg, rp, hp, nw, wait, ev, err);
}
static cl_int (CL_API_CALL *real_clEnqueueUnmapMemObject)(cl_command_queue q, cl_mem m, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueUnmapMemObject(cl_command_queue q, cl_mem m, void *p, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueUnmapMemObject) real_clEnqueueUnmapMemObject = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, void *p, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueUnmapMemObject");
    if (!real_clEnqueueUnmapMemObject) return CL_INVALID_OPERATION;
    return real_clEnqueueUnmapMemObject(q, m, p, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueNDRangeKernel)(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *go, const size_t *gl, const size_t *lo, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueNDRangeKernel(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *go, const size_t *gl, const size_t *lo, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueNDRangeKernel) real_clEnqueueNDRangeKernel = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *go, const size_t *gl, const size_t *lo, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueNDRangeKernel");
    if (!real_clEnqueueNDRangeKernel) return CL_INVALID_OPERATION;
    { cl_int _e = real_clEnqueueNDRangeKernel(q, k, dim, go, gl, lo, nw, wait, ev);
      if (_e != CL_SUCCESS) { char _b[160]; wsprintfA(_b, "clEnqueueNDRangeKernel FAILED err=%d", _e); shim_log(_b); }
      return _e; }
}
static cl_int (CL_API_CALL *real_clEnqueueTask)(cl_command_queue q, cl_kernel k, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueTask(cl_command_queue q, cl_kernel k, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueTask) real_clEnqueueTask = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_kernel k, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueTask");
    if (!real_clEnqueueTask) return CL_INVALID_OPERATION;
    return real_clEnqueueTask(q, k, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueMarker)(cl_command_queue q, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueMarker(cl_command_queue q, cl_event *ev) {
    if (!real_clEnqueueMarker) real_clEnqueueMarker = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_event *ev))resolve_real("clEnqueueMarker");
    if (!real_clEnqueueMarker) return CL_INVALID_OPERATION;
    return real_clEnqueueMarker(q, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueMarkerWithWaitList)(cl_command_queue q, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueMarkerWithWaitList(cl_command_queue q, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueMarkerWithWaitList) real_clEnqueueMarkerWithWaitList = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueMarkerWithWaitList");
    if (!real_clEnqueueMarkerWithWaitList) return CL_INVALID_OPERATION;
    return real_clEnqueueMarkerWithWaitList(q, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueWaitForEvents)(cl_command_queue q, cl_uint nw, const cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueWaitForEvents(cl_command_queue q, cl_uint nw, const cl_event *ev) {
    if (!real_clEnqueueWaitForEvents) real_clEnqueueWaitForEvents = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_uint nw, const cl_event *ev))resolve_real("clEnqueueWaitForEvents");
    if (!real_clEnqueueWaitForEvents) return CL_INVALID_OPERATION;
    return real_clEnqueueWaitForEvents(q, nw, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueBarrier)(cl_command_queue q) = NULL;
cl_int CL_API_CALL clEnqueueBarrier(cl_command_queue q) {
    if (!real_clEnqueueBarrier) real_clEnqueueBarrier = (cl_int (CL_API_CALL *)(cl_command_queue q))resolve_real("clEnqueueBarrier");
    if (!real_clEnqueueBarrier) return CL_INVALID_OPERATION;
    return real_clEnqueueBarrier(q);
}
static cl_int (CL_API_CALL *real_clEnqueueAcquireGLObjects)(cl_command_queue q, cl_uint n, const cl_mem *m, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueAcquireGLObjects(cl_command_queue q, cl_uint n, const cl_mem *m, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueAcquireGLObjects) real_clEnqueueAcquireGLObjects = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_uint n, const cl_mem *m, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueAcquireGLObjects");
    if (!real_clEnqueueAcquireGLObjects) return CL_INVALID_OPERATION;
    return real_clEnqueueAcquireGLObjects(q, n, m, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clEnqueueReleaseGLObjects)(cl_command_queue q, cl_uint n, const cl_mem *m, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueReleaseGLObjects(cl_command_queue q, cl_uint n, const cl_mem *m, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueReleaseGLObjects) real_clEnqueueReleaseGLObjects = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_uint n, const cl_mem *m, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueReleaseGLObjects");
    if (!real_clEnqueueReleaseGLObjects) return CL_INVALID_OPERATION;
    return real_clEnqueueReleaseGLObjects(q, n, m, nw, wait, ev);
}
static cl_int (CL_API_CALL *real_clGetSupportedImageFormats)(cl_context c, cl_mem_flags f, cl_mem_object_type t, cl_uint n, cl_image_format *fmt, cl_uint *nf) = NULL;
cl_int CL_API_CALL clGetSupportedImageFormats(cl_context c, cl_mem_flags f, cl_mem_object_type t, cl_uint n, cl_image_format *fmt, cl_uint *nf) {
    if (!real_clGetSupportedImageFormats) real_clGetSupportedImageFormats = (cl_int (CL_API_CALL *)(cl_context c, cl_mem_flags f, cl_mem_object_type t, cl_uint n, cl_image_format *fmt, cl_uint *nf))resolve_real("clGetSupportedImageFormats");
    if (!real_clGetSupportedImageFormats) return CL_INVALID_OPERATION;
    return real_clGetSupportedImageFormats(c, f, t, n, fmt, nf);
}
static cl_int (CL_API_CALL *real_clEnqueueFillBuffer)(cl_command_queue q, cl_mem m, const void *pat, size_t psz, size_t off, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev) = NULL;
cl_int CL_API_CALL clEnqueueFillBuffer(cl_command_queue q, cl_mem m, const void *pat, size_t psz, size_t off, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev) {
    if (!real_clEnqueueFillBuffer) real_clEnqueueFillBuffer = (cl_int (CL_API_CALL *)(cl_command_queue q, cl_mem m, const void *pat, size_t psz, size_t off, size_t sz, cl_uint nw, const cl_event *wait, cl_event *ev))resolve_real("clEnqueueFillBuffer");
    if (!real_clEnqueueFillBuffer) return CL_INVALID_OPERATION;
    return real_clEnqueueFillBuffer(q, m, pat, psz, off, sz, nw, wait, ev);
}
static cl_program (CL_API_CALL *real_clCreateProgramWithSource)(cl_context c, cl_uint n, const char **src, const size_t *len, cl_int *err) = NULL;
cl_program CL_API_CALL clCreateProgramWithSource(cl_context c, cl_uint n, const char **src, const size_t *len, cl_int *err) {
    if (!real_clCreateProgramWithSource) real_clCreateProgramWithSource = (cl_program (CL_API_CALL *)(cl_context c, cl_uint n, const char **src, const size_t *len, cl_int *err))resolve_real("clCreateProgramWithSource");
    if (!real_clCreateProgramWithSource) return NULL;
    { /* ROCm's frontend promotes -Wincompatible-pointer-types to an error in
       * GPUFoundation's embedded kernel sources (Memory.cl casts its generic
       * inSrc buffer to a typed buffer per reader); the Windows AMD driver warns.
       * The -Wno-* spellings are rejected by ROCm's option parser outright
       * (instant CL_INVALID_PROGRAM_EXECUTABLE), but the diagnostic pragma is
       * accepted. Prepend it to a private copy of the first source string. */
      const char **use_src = src;
      const size_t *use_len = len;
      char **patched = NULL;
      size_t *patched_len = NULL;
      static const char PRAGMA[] = "#pragma clang diagnostic ignored \"-Wincompatible-pointer-types\"\n";
      if (src && n > 0 && src[0] && !strstr(src[0], "Wincompatible-pointer-types")) {
          patched = (char **)calloc(n, sizeof(char *));
          patched_len = (size_t *)calloc(n, sizeof(size_t));
          if (patched && patched_len) {
              int ok = 1;
              for (cl_uint i = 0; i < n && ok; i++) {
                  const char *one = src[i] ? src[i] : "";
                  size_t one_len = len ? len[i] : strlen(one);
                  size_t add = (i == 0) ? sizeof(PRAGMA) - 1 : 0;
                  patched[i] = (char *)malloc(one_len + add + 1);
                  if (!patched[i]) { ok = 0; break; }
                  char *dst = patched[i];
                  if (add) { memcpy(dst, PRAGMA, add); dst += add; }
                  memcpy(dst, one, one_len); dst += one_len; *dst = 0;
                  patched_len[i] = (size_t)(dst - patched[i]);
              }
              if (ok) { use_src = (const char **)patched; use_len = patched_len; }
              else { for (cl_uint i = 0; i < n; i++) free(patched[i]); }
          }
      }
      cl_program _pr = real_clCreateProgramWithSource(c, n, use_src, use_len, err);
      if (patched) { for (cl_uint i = 0; i < n; i++) free(patched[i]); free(patched); free(patched_len); }
      return _pr; }
}
static cl_program (CL_API_CALL *real_clCreateProgramWithBinary)(cl_context c, cl_uint n, const cl_device_id *devs, const size_t *len, const unsigned char **bin, cl_int *status, cl_int *err) = NULL;
cl_program CL_API_CALL clCreateProgramWithBinary(cl_context c, cl_uint n, const cl_device_id *devs, const size_t *len, const unsigned char **bin, cl_int *status, cl_int *err) {
    if (!real_clCreateProgramWithBinary) real_clCreateProgramWithBinary = (cl_program (CL_API_CALL *)(cl_context c, cl_uint n, const cl_device_id *devs, const size_t *len, const unsigned char **bin, cl_int *status, cl_int *err))resolve_real("clCreateProgramWithBinary");
    if (!real_clCreateProgramWithBinary) return NULL;
    { cl_program _pr = real_clCreateProgramWithBinary(c, n, devs, len, bin, status, err);
      if (!_pr || (err && *err != CL_SUCCESS) || (status && n && status[0] != CL_SUCCESS)) {
          char _b[256]; wsprintfA(_b, "clCreateProgramWithBinary FAILED err=%d status0=%d ndev=%u len0=%u", err ? *err : 9999, status ? status[0] : 9999, n, (len && n) ? (unsigned)len[0] : 0); shim_log(_b);
      }
      return _pr; }
}
static cl_int (CL_API_CALL *real_clRetainProgram)(cl_program p) = NULL;
cl_int CL_API_CALL clRetainProgram(cl_program p) {
    if (!real_clRetainProgram) real_clRetainProgram = (cl_int (CL_API_CALL *)(cl_program p))resolve_real("clRetainProgram");
    if (!real_clRetainProgram) return CL_INVALID_OPERATION;
    return real_clRetainProgram(p);
}
static cl_int (CL_API_CALL *real_clReleaseProgram)(cl_program p) = NULL;
cl_int CL_API_CALL clReleaseProgram(cl_program p) {
    if (!real_clReleaseProgram) real_clReleaseProgram = (cl_int (CL_API_CALL *)(cl_program p))resolve_real("clReleaseProgram");
    if (!real_clReleaseProgram) return CL_INVALID_OPERATION;
    return real_clReleaseProgram(p);
}

/* The DisplaySurface preload manager builds programs in the AfterFX process using device
 * handles it read from the GPUSniffer shared-memory struct - handles minted in the
 * sniffer subprocess, meaningless here, and ROCm rejects every such build instantly
 * (CL_INVALID_PROGRAM_EXECUTABLE). Substitute this process's own AMD GPU device for
 * single-device build lists so preload builds (and their source fallback) really run. */
static cl_int (CL_API_CALL *real_clGetPlatformInfo)(cl_platform_id, cl_platform_info, size_t, void *, size_t *);
static cl_int (CL_API_CALL *real_clGetDeviceInfo)(cl_device_id, cl_device_info, size_t, void *, size_t *);
typedef cl_int (CL_API_CALL *shim_pfn_GetPlatformIDs)(cl_uint, cl_platform_id *, cl_uint *);
typedef cl_int (CL_API_CALL *shim_pfn_GetDeviceIDs)(cl_platform_id, cl_device_type, cl_uint, cl_device_id *, cl_uint *);
typedef cl_int (CL_API_CALL *shim_pfn_GetPlatformInfo)(cl_platform_id, cl_platform_info, size_t, void *, size_t *);
typedef cl_int (CL_API_CALL *shim_pfn_GetDeviceInfo)(cl_device_id, cl_device_info, size_t, void *, size_t *);
static cl_device_id g_local_dev = NULL;
static int g_local_dev_tried = 0;
static cl_device_id local_amd_device(void) {
    if (g_local_dev_tried) return g_local_dev;
    g_local_dev_tried = 1;
    if (!real_clGetPlatformIDs) real_clGetPlatformIDs = (shim_pfn_GetPlatformIDs)resolve_real("clGetPlatformIDs");
    if (!real_clGetDeviceIDs) real_clGetDeviceIDs = (shim_pfn_GetDeviceIDs)resolve_real("clGetDeviceIDs");
    if (!real_clGetPlatformInfo) real_clGetPlatformInfo = (shim_pfn_GetPlatformInfo)resolve_real("clGetPlatformInfo");
    if (!real_clGetDeviceInfo) real_clGetDeviceInfo = (shim_pfn_GetDeviceInfo)resolve_real("clGetDeviceInfo");
    if (!real_clGetPlatformIDs || !real_clGetDeviceIDs) return NULL;
    cl_uint np = 0;
    if (real_clGetPlatformIDs(0, NULL, &np) != CL_SUCCESS || np == 0) return NULL;
    cl_platform_id *plats = (cl_platform_id *)malloc(np * sizeof(cl_platform_id));
    if (!plats) return NULL;
    real_clGetPlatformIDs(np, plats, NULL);
    for (cl_uint i = 0; i < np && !g_local_dev; i++) {
        char pname[256] = "";
        if (real_clGetPlatformInfo) real_clGetPlatformInfo(plats[i], CL_PLATFORM_NAME, sizeof(pname), pname, NULL);
        cl_uint nd = 0;
        if (real_clGetDeviceIDs(plats[i], CL_DEVICE_TYPE_GPU, 0, NULL, &nd) != CL_SUCCESS || nd == 0) continue;
        cl_device_id *all = (cl_device_id *)malloc(nd * sizeof(cl_device_id));
        if (!all) continue;
        real_clGetDeviceIDs(plats[i], CL_DEVICE_TYPE_GPU, nd, all, NULL);
        for (cl_uint j = 0; j < nd; j++) {
            char vendor[256] = "";
            if (real_clGetDeviceInfo) real_clGetDeviceInfo(all[j], CL_DEVICE_VENDOR, sizeof(vendor), vendor, NULL);
            if (strstr(vendor, "Advanced Micro Devices") || strstr(pname, "AMD")) { g_local_dev = all[j]; break; }
        }
        free(all);
    }
    free(plats);
    if (g_local_dev) shim_log("local AMD device substituted into build device lists");
    return g_local_dev;
}
static cl_int (CL_API_CALL *real_clBuildProgram)(cl_program p, cl_uint n, const cl_device_id *devs, const char *opts, void (CL_CALLBACK *cb)(cl_program, void *), void *ud) = NULL;
cl_int CL_API_CALL clBuildProgram(cl_program p, cl_uint n, const cl_device_id *devs, const char *opts, void (CL_CALLBACK *cb)(cl_program, void *), void *ud) {
    if (!real_clBuildProgram) real_clBuildProgram = (cl_int (CL_API_CALL *)(cl_program p, cl_uint n, const cl_device_id *devs, const char *opts, void (CL_CALLBACK *cb)(cl_program, void *), void *ud))resolve_real("clBuildProgram");
    if (!real_clBuildProgram) return CL_INVALID_OPERATION;
    { cl_int _e;
      { static __thread cl_device_id _one[1];
        if (n >= 1 && devs) { cl_device_id _local = local_amd_device(); if (_local) { _one[0] = _local; devs = _one; if (n != 1) { char _b[128]; wsprintfA(_b, "build devs substituted n=%u->1", n); shim_log(_b); } n = 1; } } }
      /* No build-option changes: ROCm rejects -Wno-* tokens instantly
       * (CL_INVALID_PROGRAM_EXECUTABLE on every build), which is exactly the
       * failure the token-appending version of this shim caused. AE's own
       * options build fine on ROCm for both its binaries and its sources. */
      _e = real_clBuildProgram(p, n, devs, opts, cb, ud);
      if (_e != CL_SUCCESS) {
          char _b[256]; wsprintfA(_b, "clBuildProgram FAILED err=%d opts=%.80s", _e, opts ? opts : "(null)"); shim_log(_b);
          static cl_int (CL_API_CALL *real_gbi)(cl_program, cl_device_id, cl_program_build_info, size_t, void *, size_t *) = NULL;
          if (!real_gbi) { static int _tried = 0; if (!_tried) { _tried = 1; real_gbi = (cl_int (CL_API_CALL *)(cl_program, cl_device_id, cl_program_build_info, size_t, void *, size_t *))resolve_real("clGetProgramBuildInfo"); } }
          if (real_gbi) {
              cl_uint _nd = n ? n : 1;
              for (cl_uint _i = 0; _i < _nd; _i++) {
                  cl_device_id _d = (devs && n) ? devs[_i] : NULL;
                  size_t _len = 0;
                  if (_d && real_gbi(p, _d, CL_PROGRAM_BUILD_LOG, 0, NULL, &_len) == CL_SUCCESS && _len > 0 && _len < 30000) {
                      char *_log = (char *)malloc(_len + 1);
                      if (_log) { if (real_gbi(p, _d, CL_PROGRAM_BUILD_LOG, _len, _log, NULL) == CL_SUCCESS) { _log[_len] = 0; shim_log(_log); } free(_log); }
                  }
              }
          }
      }
      return _e; }
}
static cl_int (CL_API_CALL *real_clUnloadCompiler)(void) = NULL;
cl_int CL_API_CALL clUnloadCompiler(void) {
    if (!real_clUnloadCompiler) real_clUnloadCompiler = (cl_int (CL_API_CALL *)(void))resolve_real("clUnloadCompiler");
    if (!real_clUnloadCompiler) return CL_INVALID_OPERATION;
    return real_clUnloadCompiler();
}
static cl_int (CL_API_CALL *real_clGetProgramInfo)(cl_program p, cl_program_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetProgramInfo(cl_program p, cl_program_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetProgramInfo) real_clGetProgramInfo = (cl_int (CL_API_CALL *)(cl_program p, cl_program_info q, size_t sz, void *v, size_t *r))resolve_real("clGetProgramInfo");
    if (!real_clGetProgramInfo) return CL_INVALID_OPERATION;
    return real_clGetProgramInfo(p, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clGetProgramBuildInfo)(cl_program p, cl_device_id d, cl_program_build_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetProgramBuildInfo(cl_program p, cl_device_id d, cl_program_build_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetProgramBuildInfo) real_clGetProgramBuildInfo = (cl_int (CL_API_CALL *)(cl_program p, cl_device_id d, cl_program_build_info q, size_t sz, void *v, size_t *r))resolve_real("clGetProgramBuildInfo");
    if (!real_clGetProgramBuildInfo) return CL_INVALID_OPERATION;
    return real_clGetProgramBuildInfo(p, d, q, sz, v, r);
}
static cl_kernel (CL_API_CALL *real_clCreateKernel)(cl_program p, const char *name, cl_int *err) = NULL;
cl_kernel CL_API_CALL clCreateKernel(cl_program p, const char *name, cl_int *err) {
    if (!real_clCreateKernel) real_clCreateKernel = (cl_kernel (CL_API_CALL *)(cl_program p, const char *name, cl_int *err))resolve_real("clCreateKernel");
    if (!real_clCreateKernel) return NULL;
    return real_clCreateKernel(p, name, err);
}
static cl_int (CL_API_CALL *real_clCreateKernelsInProgram)(cl_program p, cl_uint n, cl_kernel *ks, cl_uint *nk) = NULL;
cl_int CL_API_CALL clCreateKernelsInProgram(cl_program p, cl_uint n, cl_kernel *ks, cl_uint *nk) {
    if (!real_clCreateKernelsInProgram) real_clCreateKernelsInProgram = (cl_int (CL_API_CALL *)(cl_program p, cl_uint n, cl_kernel *ks, cl_uint *nk))resolve_real("clCreateKernelsInProgram");
    if (!real_clCreateKernelsInProgram) return CL_INVALID_OPERATION;
    return real_clCreateKernelsInProgram(p, n, ks, nk);
}
static cl_int (CL_API_CALL *real_clRetainKernel)(cl_kernel k) = NULL;
cl_int CL_API_CALL clRetainKernel(cl_kernel k) {
    if (!real_clRetainKernel) real_clRetainKernel = (cl_int (CL_API_CALL *)(cl_kernel k))resolve_real("clRetainKernel");
    if (!real_clRetainKernel) return CL_INVALID_OPERATION;
    return real_clRetainKernel(k);
}
static cl_int (CL_API_CALL *real_clReleaseKernel)(cl_kernel k) = NULL;
cl_int CL_API_CALL clReleaseKernel(cl_kernel k) {
    if (!real_clReleaseKernel) real_clReleaseKernel = (cl_int (CL_API_CALL *)(cl_kernel k))resolve_real("clReleaseKernel");
    if (!real_clReleaseKernel) return CL_INVALID_OPERATION;
    return real_clReleaseKernel(k);
}
static cl_int (CL_API_CALL *real_clSetKernelArg)(cl_kernel k, cl_uint i, size_t sz, const void *v) = NULL;
cl_int CL_API_CALL clSetKernelArg(cl_kernel k, cl_uint i, size_t sz, const void *v) {
    if (!real_clSetKernelArg) real_clSetKernelArg = (cl_int (CL_API_CALL *)(cl_kernel k, cl_uint i, size_t sz, const void *v))resolve_real("clSetKernelArg");
    if (!real_clSetKernelArg) return CL_INVALID_OPERATION;
    return real_clSetKernelArg(k, i, sz, v);
}
static cl_int (CL_API_CALL *real_clGetKernelInfo)(cl_kernel k, cl_kernel_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetKernelInfo(cl_kernel k, cl_kernel_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetKernelInfo) real_clGetKernelInfo = (cl_int (CL_API_CALL *)(cl_kernel k, cl_kernel_info q, size_t sz, void *v, size_t *r))resolve_real("clGetKernelInfo");
    if (!real_clGetKernelInfo) return CL_INVALID_OPERATION;
    return real_clGetKernelInfo(k, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clGetKernelWorkGroupInfo)(cl_kernel k, cl_device_id d, cl_kernel_work_group_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetKernelWorkGroupInfo(cl_kernel k, cl_device_id d, cl_kernel_work_group_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetKernelWorkGroupInfo) real_clGetKernelWorkGroupInfo = (cl_int (CL_API_CALL *)(cl_kernel k, cl_device_id d, cl_kernel_work_group_info q, size_t sz, void *v, size_t *r))resolve_real("clGetKernelWorkGroupInfo");
    if (!real_clGetKernelWorkGroupInfo) return CL_INVALID_OPERATION;
    return real_clGetKernelWorkGroupInfo(k, d, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clRetainEvent)(cl_event e) = NULL;
cl_int CL_API_CALL clRetainEvent(cl_event e) {
    if (!real_clRetainEvent) real_clRetainEvent = (cl_int (CL_API_CALL *)(cl_event e))resolve_real("clRetainEvent");
    if (!real_clRetainEvent) return CL_INVALID_OPERATION;
    return real_clRetainEvent(e);
}
static cl_int (CL_API_CALL *real_clReleaseEvent)(cl_event e) = NULL;
cl_int CL_API_CALL clReleaseEvent(cl_event e) {
    if (!real_clReleaseEvent) real_clReleaseEvent = (cl_int (CL_API_CALL *)(cl_event e))resolve_real("clReleaseEvent");
    if (!real_clReleaseEvent) return CL_INVALID_OPERATION;
    return real_clReleaseEvent(e);
}
static cl_int (CL_API_CALL *real_clGetEventInfo)(cl_event e, cl_event_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetEventInfo(cl_event e, cl_event_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetEventInfo) real_clGetEventInfo = (cl_int (CL_API_CALL *)(cl_event e, cl_event_info q, size_t sz, void *v, size_t *r))resolve_real("clGetEventInfo");
    if (!real_clGetEventInfo) return CL_INVALID_OPERATION;
    return real_clGetEventInfo(e, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clWaitForEvents)(cl_uint n, const cl_event *evs) = NULL;
cl_int CL_API_CALL clWaitForEvents(cl_uint n, const cl_event *evs) {
    if (!real_clWaitForEvents) real_clWaitForEvents = (cl_int (CL_API_CALL *)(cl_uint n, const cl_event *evs))resolve_real("clWaitForEvents");
    if (!real_clWaitForEvents) return CL_INVALID_OPERATION;
    { cl_int _e = real_clWaitForEvents(n, evs);
      if (_e != CL_SUCCESS) { char _b[160]; wsprintfA(_b, "clWaitForEvents FAILED err=%d", _e); shim_log(_b); }
      return _e; }
}
static cl_int (CL_API_CALL *real_clGetEventProfilingInfo)(cl_event e, cl_profiling_info q, size_t sz, void *v, size_t *r) = NULL;
cl_int CL_API_CALL clGetEventProfilingInfo(cl_event e, cl_profiling_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetEventProfilingInfo) real_clGetEventProfilingInfo = (cl_int (CL_API_CALL *)(cl_event e, cl_profiling_info q, size_t sz, void *v, size_t *r))resolve_real("clGetEventProfilingInfo");
    if (!real_clGetEventProfilingInfo) return CL_INVALID_OPERATION;
    return real_clGetEventProfilingInfo(e, q, sz, v, r);
}
static cl_int (CL_API_CALL *real_clFlush)(cl_command_queue q) = NULL;
cl_int CL_API_CALL clFlush(cl_command_queue q) {
    if (!real_clFlush) real_clFlush = (cl_int (CL_API_CALL *)(cl_command_queue q))resolve_real("clFlush");
    if (!real_clFlush) return CL_INVALID_OPERATION;
    return real_clFlush(q);
}
static cl_int (CL_API_CALL *real_clFinish)(cl_command_queue q) = NULL;
cl_int CL_API_CALL clFinish(cl_command_queue q) {
    if (!real_clFinish) real_clFinish = (cl_int (CL_API_CALL *)(cl_command_queue q))resolve_real("clFinish");
    if (!real_clFinish) return CL_INVALID_OPERATION;
    { cl_int _e = real_clFinish(q);
      if (_e != CL_SUCCESS) { char _b[160]; wsprintfA(_b, "clFinish FAILED err=%d", _e); shim_log(_b); }
      return _e; }
}
static cl_int (CL_API_CALL *real_clReleaseDevice)(cl_device_id d) = NULL;
cl_int CL_API_CALL clReleaseDevice(cl_device_id d) {
    if (!real_clReleaseDevice) real_clReleaseDevice = (cl_int (CL_API_CALL *)(cl_device_id d))resolve_real("clReleaseDevice");
    if (!real_clReleaseDevice) return CL_INVALID_OPERATION;
    return real_clReleaseDevice(d);
}
static cl_int (CL_API_CALL *real_clRetainDevice)(cl_device_id d) = NULL;
cl_int CL_API_CALL clRetainDevice(cl_device_id d) {
    if (!real_clRetainDevice) real_clRetainDevice = (cl_int (CL_API_CALL *)(cl_device_id d))resolve_real("clRetainDevice");
    if (!real_clRetainDevice) return CL_INVALID_OPERATION;
    return real_clRetainDevice(d);
}


/* Extension-string spoof: AE checks cl_khr_d3d11_sharing in the platform/device extension
 * lists before it ever queries clGetDeviceIDsFromD3D11KHR. ROCm's lists lack it, so without
 * this the interop field that gates Advanced 3D stays null. */
static cl_int (CL_API_CALL *real_clGetPlatformInfo)(cl_platform_id, cl_platform_info, size_t, void *, size_t *);
static cl_int (CL_API_CALL *real_clGetDeviceInfo)(cl_device_id, cl_device_info, size_t, void *, size_t *);
static cl_int append_ext(cl_int (*real)(void *, cl_uint, size_t, void *, size_t *), void *obj, cl_uint what, size_t sz, void *val, size_t *ret) {
    char buf[8192];
    size_t need = 0;
    cl_int e = real(obj, what, 0, NULL, &need);
    if (e != CL_SUCCESS) return e;
    if (!val) { if (ret) *ret = need + 19; return CL_SUCCESS; }
    if (need > sizeof(buf)) { if (ret) *ret = need + 19; return CL_SUCCESS; }
    e = real(obj, what, need, buf, NULL);
    if (e != CL_SUCCESS) return e;
    const char *add = " cl_khr_d3d11_sharing";
    size_t have = strlen(buf);
    if (strstr(buf, "cl_khr_d3d11_sharing")) {
        if (sz >= have + 1) { memcpy(val, buf, have + 1); if (ret) *ret = have + 1; }
        else if (ret) *ret = have + 1;
        return CL_SUCCESS;
    }
    size_t total = have + strlen(add) + 1;
    if (ret) *ret = total;
    if (sz >= total) { memcpy(val, buf, have); memcpy((char *)val + have, add, strlen(add) + 1); }
    return CL_SUCCESS;
}
cl_int CL_API_CALL clGetPlatformInfo(cl_platform_id p, cl_platform_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetPlatformInfo) real_clGetPlatformInfo = (cl_int (CL_API_CALL *)(cl_platform_id, cl_platform_info, size_t, void *, size_t *))resolve_real("clGetPlatformInfo");
    if (!real_clGetPlatformInfo) return CL_INVALID_OPERATION;
    if (q == CL_PLATFORM_EXTENSIONS) {
        shim_log("clGetPlatformInfo(CL_PLATFORM_EXTENSIONS): appending cl_khr_d3d11_sharing");
        return append_ext((cl_int (*)(void *, cl_uint, size_t, void *, size_t *))real_clGetPlatformInfo, p, q, sz, v, r);
    }
    return real_clGetPlatformInfo(p, q, sz, v, r);
}
cl_int CL_API_CALL clGetDeviceInfo(cl_device_id d, cl_device_info q, size_t sz, void *v, size_t *r) {
    if (!real_clGetDeviceInfo) real_clGetDeviceInfo = (cl_int (CL_API_CALL *)(cl_device_id, cl_device_info, size_t, void *, size_t *))resolve_real("clGetDeviceInfo");
    if (!real_clGetDeviceInfo) return CL_INVALID_OPERATION;
    if (q == CL_DEVICE_EXTENSIONS) {
        shim_log("clGetDeviceInfo(CL_DEVICE_EXTENSIONS): appending cl_khr_d3d11_sharing");
        return append_ext((cl_int (*)(void *, cl_uint, size_t, void *, size_t *))real_clGetDeviceInfo, d, q, sz, v, r);
    }
    return real_clGetDeviceInfo(d, q, sz, v, r);
}


typedef void (CL_CALLBACK *ctx_cb)(const char *, const void *, size_t, void *);
static cl_context (CL_API_CALL *real_clCreateContext)(const cl_context_properties *, cl_uint, const cl_device_id *, ctx_cb, void *, cl_int *);
cl_context CL_API_CALL clCreateContext(const cl_context_properties *props, cl_uint ndev, const cl_device_id *devs, ctx_cb cb, void *ud, cl_int *err) {
    if (!real_clCreateContext)
        real_clCreateContext = (cl_context (CL_API_CALL *)(const cl_context_properties *, cl_uint, const cl_device_id *, ctx_cb, void *, cl_int *))resolve_real("clCreateContext");
    if (!real_clCreateContext) { if (err) *err = CL_INVALID_OPERATION; return NULL; }
    { static __thread cl_device_id _one_ctx[1];
      if (ndev >= 1 && devs) { cl_device_id _local = local_amd_device(); if (_local) { _one_ctx[0] = _local; devs = _one_ctx; if (ndev != 1) { char _b[128]; wsprintfA(_b, "clCreateContext devs substituted n=%u->1", ndev); shim_log(_b); } ndev = 1; } } }
    if (props) {
        cl_context_properties clean[64];
        cl_uint out = 0, dropped = 0;
        for (cl_uint i = 0; props[i] != 0 && out + 2 < 64; i += 2) {
            if (props[i] == 0x401D /* CL_CONTEXT_D3D11_DEVICE_KHR */) { dropped++; continue; }
            clean[out++] = props[i];
            clean[out++] = props[i + 1];
        }
        clean[out] = 0;
        if (dropped) shim_log("clCreateContext: stripped CL_CONTEXT_D3D11_DEVICE_KHR");
        { cl_context _ctx = real_clCreateContext(dropped ? clean : props, ndev, devs, cb, ud, err);
          { char _b[160]; wsprintfA(_b, "clCreateContext result err=%d ndev=%u", err ? *err : 9999, ndev); shim_log(_b); }
          return _ctx; }
    }
    return real_clCreateContext(props, ndev, devs, cb, ud, err);
}

/* --- D3D11 interop device queries (custom) --- */
static int device_is_amd_gpu(cl_device_id dev) {
    char vendor[256] = "";
    char pname[256] = "";
    cl_platform_id plat = NULL;
    if (real_clGetDeviceInfo) real_clGetDeviceInfo(dev, CL_DEVICE_VENDOR, sizeof(vendor), vendor, NULL);
    if (real_clGetDeviceInfo) real_clGetDeviceInfo(dev, CL_DEVICE_PLATFORM, sizeof(plat), &plat, NULL);
    if (plat && real_clGetPlatformInfo) real_clGetPlatformInfo(plat, CL_PLATFORM_NAME, sizeof(pname), pname, NULL);
    if (strstr(vendor, "Advanced Micro Devices") || strstr(pname, "AMD")) return 1;
    if (strstr(vendor, "AMD") || strstr(vendor, "Radeon")) return 1;
    return 0;
}
static cl_int amd_devices(cl_platform_id want_platform, cl_uint num_entries, cl_device_id *devices, cl_uint *num_devices) {
    cl_uint np = 0, total_found = 0;
    if (!real_clGetPlatformIDs || !real_clGetDeviceIDs) return CL_INVALID_OPERATION;
    if (real_clGetPlatformIDs(0, NULL, &np) != CL_SUCCESS || np == 0) return CL_DEVICE_NOT_FOUND;
    cl_platform_id *plats = (cl_platform_id *)malloc(np * sizeof(cl_platform_id));
    if (!plats) return CL_OUT_OF_RESOURCES;
    real_clGetPlatformIDs(np, plats, NULL);
    for (cl_uint i = 0; i < np; i++) {
        if (want_platform && plats[i] != want_platform) continue;
        cl_uint nd = 0;
        if (real_clGetDeviceIDs(plats[i], CL_DEVICE_TYPE_GPU, 0, NULL, &nd) != CL_SUCCESS || nd == 0) continue;
        cl_device_id *all = (cl_device_id *)malloc(nd * sizeof(cl_device_id));
        if (!all) continue;
        real_clGetDeviceIDs(plats[i], CL_DEVICE_TYPE_GPU, nd, all, NULL);
        for (cl_uint j = 0; j < nd; j++) {
            if (!device_is_amd_gpu(all[j])) continue;
            if (devices && total_found < num_entries) devices[total_found] = all[j];
            total_found++;
        }
        free(all);
    }
    free(plats);
    if (num_devices) *num_devices = total_found;
    shim_log("clGetDeviceIDsFromD3D11*: returning AMD GPU device(s)");
    return total_found ? CL_SUCCESS : CL_DEVICE_NOT_FOUND;
}
cl_int CL_API_CALL clGetDeviceIDsFromD3D11KHR(cl_platform_id platform, cl_uint src_a, void *adapter, cl_uint src_b, cl_uint num_entries, cl_device_id *devices, cl_uint *num_devices) {
    shim_log("clGetDeviceIDsFromD3D11KHR called (7-arg AE convention)");
    (void)src_a; (void)adapter; (void)src_b;
    if (!real_clGetPlatformIDs) (void)resolve_real("clGetPlatformIDs");
    if (!real_clGetDeviceIDs) (void)resolve_real("clGetDeviceIDs");
    if (!real_clGetDeviceInfo) (void)resolve_real("clGetDeviceInfo");
    if (!real_clGetPlatformInfo) (void)resolve_real("clGetPlatformInfo");
    return amd_devices(platform, num_entries, devices, num_devices);
}
cl_int CL_API_CALL clGetDeviceIDsFromD3D11NV(cl_uint source, cl_uint num_entries, cl_device_id *devices, cl_uint *num_devices) {
    shim_log("clGetDeviceIDsFromD3D11NV called");
    (void)source;
    if (!real_clGetPlatformIDs) (void)resolve_real("clGetPlatformIDs");
    if (!real_clGetDeviceIDs) (void)resolve_real("clGetDeviceIDs");
    if (!real_clGetDeviceInfo) (void)resolve_real("clGetDeviceInfo");
    if (!real_clGetPlatformInfo) (void)resolve_real("clGetPlatformInfo");
    return amd_devices(NULL, num_entries, devices, num_devices);
}
cl_mem CL_API_CALL clCreateFromD3D11KhrMemory(cl_context context, cl_mem_flags flags, void *resource, cl_uint source, cl_int *err) {
    (void)context; (void)flags; (void)resource; (void)source;
    shim_log("clCreateFromD3D11KhrMemory: not supported by the shim");
    if (err) *err = CL_INVALID_OPERATION;
    return NULL;
}
cl_int CL_API_CALL clEnqueueAcquireD3D11ObjectsKHR(cl_command_queue q, cl_uint n, const cl_mem *mems, cl_uint nw, const cl_event *wait, cl_event *ev) {
    (void)q; (void)n; (void)mems; (void)nw; (void)wait; (void)ev;
    shim_log("clEnqueueAcquireD3D11ObjectsKHR: not supported by the shim");
    return CL_INVALID_OPERATION;
}
cl_int CL_API_CALL clEnqueueReleaseD3D11ObjectsKHR(cl_command_queue q, cl_uint n, const cl_mem *mems, cl_uint nw, const cl_event *wait, cl_event *ev) {
    (void)q; (void)n; (void)mems; (void)nw; (void)wait; (void)ev;
    shim_log("clEnqueueReleaseD3D11ObjectsKHR: not supported by the shim");
    return CL_INVALID_OPERATION;
}
static void * (CL_API_CALL *real_clGetExtensionFunctionAddress)(const char *);
static void * (CL_API_CALL *real_clGetExtensionFunctionAddressForPlatform)(cl_platform_id, const char *);
void * CL_API_CALL clGetExtensionFunctionAddress(const char *name) {
    if (name) { shim_log(name);
        if (!strcmp(name, "clGetDeviceIDsFromD3D11KHR")) return (void *)clGetDeviceIDsFromD3D11KHR;
        if (!strcmp(name, "clGetDeviceIDsFromD3D11NV")) return (void *)clGetDeviceIDsFromD3D11NV;
        if (!strcmp(name, "clCreateFromD3D11KhrMemory")) return (void *)clCreateFromD3D11KhrMemory;
        if (!strcmp(name, "clEnqueueAcquireD3D11ObjectsKHR")) return (void *)clEnqueueAcquireD3D11ObjectsKHR;
        if (!strcmp(name, "clEnqueueReleaseD3D11ObjectsKHR")) return (void *)clEnqueueReleaseD3D11ObjectsKHR;
    }
    if (!real_clGetExtensionFunctionAddress)
        real_clGetExtensionFunctionAddress = (void * (CL_API_CALL *)(const char *))resolve_real("clGetExtensionFunctionAddress");
    return real_clGetExtensionFunctionAddress ? real_clGetExtensionFunctionAddress(name) : NULL;
}
void * CL_API_CALL clGetExtensionFunctionAddressForPlatform(cl_platform_id platform, const char *name) {
    if (name) { shim_log(name);
        if (!strcmp(name, "clGetDeviceIDsFromD3D11KHR")) return (void *)clGetDeviceIDsFromD3D11KHR;
        if (!strcmp(name, "clGetDeviceIDsFromD3D11NV")) return (void *)clGetDeviceIDsFromD3D11NV;
        if (!strcmp(name, "clCreateFromD3D11KhrMemory")) return (void *)clCreateFromD3D11KhrMemory;
        if (!strcmp(name, "clEnqueueAcquireD3D11ObjectsKHR")) return (void *)clEnqueueAcquireD3D11ObjectsKHR;
        if (!strcmp(name, "clEnqueueReleaseD3D11ObjectsKHR")) return (void *)clEnqueueReleaseD3D11ObjectsKHR;
    }
    if (!real_clGetExtensionFunctionAddressForPlatform)
        real_clGetExtensionFunctionAddressForPlatform = (void * (CL_API_CALL *)(cl_platform_id, const char *))resolve_real("clGetExtensionFunctionAddressForPlatform");
    if (real_clGetExtensionFunctionAddressForPlatform) return real_clGetExtensionFunctionAddressForPlatform(platform, name);
    return NULL;
}
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_inst = inst;
    }
    return TRUE;
}
