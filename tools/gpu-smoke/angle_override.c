// SPDX-License-Identifier: MIT
// Test-only Vulkan HAL redirect. LD_PRELOAD scoped to a single smoke process;
// never installed in Android's system or vendor partitions.
#include <android/dlext.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int selected;
int n69_test_hal_selected(void) { return selected; }
void *android_dlopen_ext(const char *name, int flags, const android_dlextinfo *info) {
    const char *path = getenv("N69_TEST_VULKAN_HAL");
    const char *base = name ? strrchr(name, '/') : NULL;
    base = base ? base + 1 : name;
    if (path && base && (!strcmp(base, "vulkan.pastel.so") ||
                         !strcmp(base, "vulkan.powervr_mesa.so"))) {
        fprintf(stderr, "n69: selecting test HAL %s\n", path);
        void *handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (handle) selected = 1;
        else fprintf(stderr, "test HAL dlopen failed: %s\n", dlerror());
        return handle;
    }
    void *(*next)(const char *, int, const android_dlextinfo *) =
        (void *(*)(const char *, int, const android_dlextinfo *))dlsym(RTLD_NEXT, "android_dlopen_ext");
    return next ? next(name, flags, info) : NULL;
}
