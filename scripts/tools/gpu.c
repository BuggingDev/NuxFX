// SPDX-License-Identifier: GPL-3.0-or-later
// Read the NVIDIA driver inventory without starting a CUDA context in Wine.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int nvidia_devices(int report)
{
    glob_t cards = {0};
    int usable = 0;
    if (!glob("/proc/driver/nvidia/gpus/*/information", 0, NULL, &cards)) {
        for (size_t i = 0; i < cards.gl_pathc; ++i) {
            FILE *f = fopen(cards.gl_pathv[i], "re");
            if (!f) continue;
            char line[512], name[256] = "NVIDIA", path[64];
            int minor = -1;
            while (fgets(line, sizeof line, f)) {
                if (sscanf(line, "Model: %255[^\r\n]", name) == 1) continue;
                if (sscanf(line, "Device Minor: %d", &minor) == 1) continue;
            }
            fclose(f);
            snprintf(path, sizeof path, "/dev/nvidia%d", minor);
            int ready = minor >= 0 && !access(path, R_OK | W_OK) &&
                        !access("/dev/nvidiactl", R_OK | W_OK);
            usable += ready;
            if (report)
                printf("%s (%s %s)\n", name, path, ready ? "accessible" : "unavailable");
        }
    }
    globfree(&cards);
    return usable;
}

void configure_gpu(void)
{
    const char *disabled = getenv("AEGNUX_DISABLE_CUDA");
    if ((disabled && !strcmp(disabled, "1")) || !access("/dev/dxg", F_OK) ||
        !nvidia_devices(0)) return;
    // Keep the real NVIDIA vendor ID visible to GPUSniffer. Limit queued
    // frames without overriding the user's sync or driver configuration.
    setenv("DXVK_CONFIG", "dxgi.hideNvidiaGpu = False; dxgi.maxFrameLatency = 1", 0);
    setenv("__GL_MaxFramesAllowed", "1", 0);
}

// Doctor only. A library on disk does not imply a working CUDA device.
int probe_gpu(void)
{
    nvidia_devices(1);
    fflush(stdout);
    void *lib = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        puts("CUDA driver library unavailable");
        return 1;
    }
    int (*init)(unsigned) = dlsym(lib, "cuInit");
    int (*count)(int *) = dlsym(lib, "cuDeviceGetCount");
    int (*device)(int *, int) = dlsym(lib, "cuDeviceGet");
    int (*name)(char *, int, int) = dlsym(lib, "cuDeviceGetName");
    int n = 0, status = 1;
    if (init && count && device && name) {
        int rc = init(0);
        if (!rc) rc = count(&n);
        if (rc || n < 1) printf("CUDA unavailable (driver result %d, devices %d)\n", rc, n);
        for (int i = 0; !rc && i < n; ++i) {
            int id;
            char model[256] = {0};
            if (device(&id, i) || name(model, sizeof model, id)) continue;
            printf("CUDA device %d: %s\n", i, model);
            status = 0;
        }
    } else {
        puts("Incomplete CUDA driver interface");
    }
    dlclose(lib);
    return status;
}
