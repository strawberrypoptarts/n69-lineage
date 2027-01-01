// SPDX-License-Identifier: MIT
// Test-only Vulkan HAL redirect. LD_PRELOAD scoped to a single smoke process;
// never installed in Android's system or vendor partitions.
#include <android/dlext.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void *android_dlopen_ext(const char *name, int flags, const android_dlextinfo *info) {
    const char *path = getenv("N69_TEST_VULKAN_HAL");
    if (path && name && strcmp(name, "vulkan.pastel.so") == 0) {
        fprintf(stderr, "n69: selecting test HAL %s\n", path);
        return dlopen(path, RTLD_NOW | RTLD_LOCAL);
    }
    void *(*next)(const char *, int, const android_dlextinfo *) =
        (void *(*)(const char *, int, const android_dlextinfo *))dlsym(RTLD_NEXT, "android_dlopen_ext");
    return next ? next(name, flags, info) : NULL;
}
