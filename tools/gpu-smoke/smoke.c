// SPDX-License-Identifier: MIT
// Direct Android Vulkan HAL smoke test. No changes to device Vulkan properties
// or to the installed system renderer. ABI layout from AOSP hardware.h and
// hwvulkan.h (64-bit). Vulkan calls go directly to the selected HAL.
#include <vulkan/vulkan.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>

struct hw_module;
struct hw_device;
struct hw_methods {
    int (*open)(const struct hw_module *, const char *, struct hw_device **);
};
struct hw_module {
    uint32_t tag;
    uint16_t module_api_version, hal_api_version;
    const char *id, *name, *author;
    struct hw_methods *methods;
    void *dso;
    uint64_t reserved[25];
};
struct hw_device {
    uint32_t tag, version;
    struct hw_module *module;
    uint64_t reserved[12];
    int (*close)(struct hw_device *);
};
struct vk_hal {
    struct hw_device common;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
    PFN_vkCreateInstance CreateInstance;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
};
_Static_assert(sizeof(struct hw_module) == 248, "HAL module ABI");
_Static_assert(sizeof(struct hw_device) == 120, "HAL device ABI");
_Static_assert(offsetof(struct vk_hal, GetInstanceProcAddr) == 136, "Vulkan HAL ABI");

#define CHECK(call) do { VkResult r = (call); if (r != VK_SUCCESS) { \
    fprintf(stderr, "%s => VkResult %d\n", #call, (int)r); return 1; } } while (0)
#define LOAD_I(name) PFN_vk##name name = (PFN_vk##name)hal->GetInstanceProcAddr(instance, "vk" #name); \
    if (!name) { fprintf(stderr, "Missing vk%s\n", #name); return 1; }
#define LOAD_D(name) PFN_vk##name name = (PFN_vk##name)GetDeviceProcAddr(device, "vk" #name); \
    if (!name) { fprintf(stderr, "Missing vk%s\n", #name); return 1; }

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2 || argc > 3) { fprintf(stderr, "Usage: %s /path/to/vulkan.hal.so [shader.spv]\n", argv[0]); return 2; }
    void *so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!so) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
    struct hw_module *module = dlsym(so, "HMI");
    if (!module || !module->id || strcmp(module->id, "vulkan") || !module->methods) {
        fprintf(stderr, "Invalid Vulkan HAL\n"); return 1;
    }
    module->dso = so;
    printf("HAL loaded: %s\n", module->name);
    struct hw_device *raw = NULL;
    if (module->methods->open(module, "vk0", &raw) || !raw) { fprintf(stderr, "HAL open failed\n"); return 1; }
    struct vk_hal *hal = (struct vk_hal *)raw;
    VkInstance instance = VK_NULL_HANDLE;
    VkApplicationInfo app = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "n69-direct-pvr-smoke",
        .apiVersion = VK_API_VERSION_1_0,
    };
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    CHECK(hal->CreateInstance(&ici, NULL, &instance));
    printf("Vulkan instance created\n");
    LOAD_I(EnumeratePhysicalDevices);
    LOAD_I(GetPhysicalDeviceProperties);
    LOAD_I(GetPhysicalDeviceImageFormatProperties);
    LOAD_I(GetPhysicalDeviceQueueFamilyProperties);
    LOAD_I(GetPhysicalDeviceMemoryProperties);
    LOAD_I(CreateDevice);
    LOAD_I(GetDeviceProcAddr);
    LOAD_I(DestroyInstance);
    uint32_t count = 0;
    CHECK(EnumeratePhysicalDevices(instance, &count, NULL));
    printf("Physical devices: %u\n", count);
    if (!count) return 1;
    VkPhysicalDevice *phys = calloc(count, sizeof(*phys));
    if (!phys) return 1;
    CHECK(EnumeratePhysicalDevices(instance, &count, phys));
    VkPhysicalDevice gpu = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < count; i++) {
        VkPhysicalDeviceProperties props;
        GetPhysicalDeviceProperties(phys[i], &props);
        printf("GPU: %s vendor=%04x device=%04x type=%u API=%u.%u.%u\n",
            props.deviceName, props.vendorID, props.deviceID, props.deviceType,
            VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));
        if (!gpu && props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) gpu = phys[i];
    }
    free(phys);
    if (!gpu) { fprintf(stderr, "No hardware GPU\n"); return 1; }
    VkPhysicalDeviceProperties selected_props;
    GetPhysicalDeviceProperties(gpu, &selected_props);
    VkImageFormatProperties stencil_props;
    CHECK(GetPhysicalDeviceImageFormatProperties(gpu, VK_FORMAT_S8_UINT,
        VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0, &stencil_props));
    printf("Sample counts: color=0x%x depth=0x%x stencil=0x%x S8 format=0x%x\n",
           selected_props.limits.framebufferColorSampleCounts,
           selected_props.limits.framebufferDepthSampleCounts,
           selected_props.limits.framebufferStencilSampleCounts, stencil_props.sampleCounts);
    if (getenv("N69_TEST_SINGLE_SAMPLE_STENCIL") &&
        (selected_props.limits.framebufferDepthSampleCounts != VK_SAMPLE_COUNT_1_BIT ||
         selected_props.limits.framebufferStencilSampleCounts != VK_SAMPLE_COUNT_1_BIT ||
         stencil_props.sampleCounts != VK_SAMPLE_COUNT_1_BIT)) {
        fprintf(stderr, "Unsupported multisampled depth/stencil transfer still advertised\n"); return 1;
    }
    uint32_t nq = 0;
    GetPhysicalDeviceQueueFamilyProperties(gpu, &nq, NULL);
    VkQueueFamilyProperties *qprops = calloc(nq, sizeof(*qprops));
    if (!qprops) return 1;
    GetPhysicalDeviceQueueFamilyProperties(gpu, &nq, qprops);
    uint32_t family = UINT32_MAX;
    for (uint32_t i = 0; i < nq; i++)
        if (qprops[i].queueCount && ((qprops[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))) { family = i; break; }
    free(qprops);
    if (family == UINT32_MAX) { fprintf(stderr, "No graphics/compute queue\n"); return 1; }
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &priority};
    VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
    VkDevice device = VK_NULL_HANDLE;
    CHECK(CreateDevice(gpu, &dci, NULL, &device));
    printf("Logical device created\n");
    LOAD_D(GetDeviceQueue); LOAD_D(CreateBuffer); LOAD_D(GetBufferMemoryRequirements);
    LOAD_D(AllocateMemory); LOAD_D(BindBufferMemory); LOAD_D(MapMemory);
    LOAD_D(FlushMappedMemoryRanges); LOAD_D(InvalidateMappedMemoryRanges);
    LOAD_D(CreateCommandPool); LOAD_D(AllocateCommandBuffers); LOAD_D(BeginCommandBuffer);
    LOAD_D(CmdFillBuffer); LOAD_D(CmdPipelineBarrier); LOAD_D(EndCommandBuffer); LOAD_D(CreateFence);
    LOAD_D(QueueSubmit); LOAD_D(WaitForFences); LOAD_D(DestroyFence);
    LOAD_D(DestroyCommandPool); LOAD_D(UnmapMemory); LOAD_D(DestroyBuffer);
    LOAD_D(FreeMemory); LOAD_D(DestroyDevice);
    VkQueue queue;
    GetDeviceQueue(device, family, 0, &queue);
    VkBuffer buffer;
    VkBufferCreateInfo bci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 16384,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
    CHECK(CreateBuffer(device, &bci, NULL, &buffer));
    VkMemoryRequirements req;
    GetBufferMemoryRequirements(device, buffer, &req);
    VkPhysicalDeviceMemoryProperties mp;
    GetPhysicalDeviceMemoryProperties(gpu, &mp);
    uint32_t type = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) { type = i; break; }
    if (type == UINT32_MAX) { fprintf(stderr, "No host-visible memory\n"); return 1; }
    VkMemoryAllocateInfo mai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = req.size, .memoryTypeIndex = type};
    VkDeviceMemory memory;
    CHECK(AllocateMemory(device, &mai, NULL, &memory));
    CHECK(BindBufferMemory(device, buffer, memory, 0));
    uint32_t *map = NULL;
    CHECK(MapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&map));
    memset(map, 0, 16384);
    VkMappedMemoryRange range = {.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = memory, .offset = 0, .size = VK_WHOLE_SIZE};
    CHECK(FlushMappedMemoryRanges(device, 1, &range));
    VkCommandPool pool;
    VkCommandPoolCreateInfo pci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = family};
    CHECK(CreateCommandPool(device, &pci, NULL, &pool));
    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo cai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    CHECK(AllocateCommandBuffers(device, &cai, &cmd));
    VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    CHECK(BeginCommandBuffer(cmd, &bi));
    const uint32_t pattern = 0xa9c0ffee;
    CmdFillBuffer(cmd, buffer, 0, 16384, pattern);
    VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
        0, 1, &barrier, 0, NULL, 0, NULL);
    CHECK(EndCommandBuffer(cmd));
    VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence;
    CHECK(CreateFence(device, &fci, NULL, &fence));
    VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
    printf("Submitting transfer to hardware queue\n");
    CHECK(QueueSubmit(queue, 1, &submit, fence));
    CHECK(WaitForFences(device, 1, &fence, VK_TRUE, UINT64_C(5000000000)));
    CHECK(InvalidateMappedMemoryRanges(device, 1, &range));
    for (uint32_t i = 0; i < 4096; i++)
        if (map[i] != pattern) { fprintf(stderr, "GPU data mismatch at %u: %08x\n", i, map[i]); return 1; }
    printf("PASS: hardware queue fill, 4096 verified words\n");
    if (argc == 3) {
        LOAD_D(CreateShaderModule); LOAD_D(CreateDescriptorSetLayout);
        LOAD_D(CreatePipelineLayout); LOAD_D(CreateComputePipelines);
        LOAD_D(CreateDescriptorPool); LOAD_D(AllocateDescriptorSets);
        LOAD_D(UpdateDescriptorSets); LOAD_D(ResetCommandPool); LOAD_D(ResetFences);
        LOAD_D(CmdBindPipeline); LOAD_D(CmdBindDescriptorSets); LOAD_D(CmdDispatch);
        LOAD_D(DestroyDescriptorPool); LOAD_D(DestroyPipeline); LOAD_D(DestroyPipelineLayout);
        LOAD_D(DestroyDescriptorSetLayout); LOAD_D(DestroyShaderModule);
        FILE *shader_file = fopen(argv[2], "rb");
        if (!shader_file || fseek(shader_file, 0, SEEK_END)) return 1;
        long shader_len = ftell(shader_file);
        if (shader_len <= 0 || shader_len > 65536 || shader_len % 4 || fseek(shader_file, 0, SEEK_SET)) return 1;
        uint32_t *shader_code = malloc((size_t)shader_len);
        if (!shader_code || fread(shader_code, 1, (size_t)shader_len, shader_file) != (size_t)shader_len) return 1;
        fclose(shader_file);
        VkShaderModuleCreateInfo sci = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = (size_t)shader_len, .pCode = shader_code};
        VkShaderModule shader;
        CHECK(CreateShaderModule(device, &sci, NULL, &shader));
        free(shader_code);
        VkDescriptorSetLayoutBinding binding = {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT};
        VkDescriptorSetLayoutCreateInfo dlci = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 1, .pBindings = &binding};
        VkDescriptorSetLayout layout;
        CHECK(CreateDescriptorSetLayout(device, &dlci, NULL, &layout));
        VkPipelineLayoutCreateInfo plci = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount = 1, .pSetLayouts = &layout};
        VkPipelineLayout pipeline_layout;
        CHECK(CreatePipelineLayout(device, &plci, NULL, &pipeline_layout));
        VkComputePipelineCreateInfo cpci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
            .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
            .module = shader, .pName = "main"}, .layout = pipeline_layout};
        VkPipeline pipeline;
        printf("Compiling actual A9 compute shader\n");
        CHECK(CreateComputePipelines(device, VK_NULL_HANDLE, 1, &cpci, NULL, &pipeline));
        VkDescriptorPoolSize pool_size = {.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 1};
        VkDescriptorPoolCreateInfo dpci = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &pool_size};
        VkDescriptorPool dpool;
        CHECK(CreateDescriptorPool(device, &dpci, NULL, &dpool));
        VkDescriptorSetAllocateInfo dsai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = dpool, .descriptorSetCount = 1, .pSetLayouts = &layout};
        VkDescriptorSet set;
        CHECK(AllocateDescriptorSets(device, &dsai, &set));
        VkDescriptorBufferInfo dbi = {.buffer = buffer, .offset = 0, .range = 16384};
        VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set,
            .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
            .pBufferInfo = &dbi};
        UpdateDescriptorSets(device, 1, &write, 0, NULL);
        memset(map, 0, 16384);
        CHECK(FlushMappedMemoryRanges(device, 1, &range));
        CHECK(ResetFences(device, 1, &fence));
        CHECK(ResetCommandPool(device, pool, 0));
        CHECK(BeginCommandBuffer(cmd, &bi));
        CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout, 0, 1, &set, 0, NULL);
        CmdDispatch(cmd, 64, 1, 1);
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
            0, 1, &barrier, 0, NULL, 0, NULL);
        CHECK(EndCommandBuffer(cmd));
        printf("Dispatching 4096 shader invocations\n");
        CHECK(QueueSubmit(queue, 1, &submit, fence));
        CHECK(WaitForFences(device, 1, &fence, VK_TRUE, UINT64_C(5000000000)));
        CHECK(InvalidateMappedMemoryRanges(device, 1, &range));
        for (uint32_t i = 0; i < 4096; i++)
            if (map[i] != (pattern ^ i)) { fprintf(stderr, "Shader data mismatch at %u: %08x\n", i, map[i]); return 1; }
        printf("PASS: A9 compute shader, all 4096 outputs verified\n");
        DestroyDescriptorPool(device, dpool, NULL);
        DestroyPipeline(device, pipeline, NULL);
        DestroyPipelineLayout(device, pipeline_layout, NULL);
        DestroyDescriptorSetLayout(device, layout, NULL);
        DestroyShaderModule(device, shader, NULL);
    }
    DestroyFence(device, fence, NULL);
    DestroyCommandPool(device, pool, NULL);
    UnmapMemory(device, memory);
    DestroyBuffer(device, buffer, NULL);
    FreeMemory(device, memory, NULL);
    DestroyDevice(device, NULL);
    DestroyInstance(instance, NULL);
    raw->close(raw);
    dlclose(so);
    return 0;
}
