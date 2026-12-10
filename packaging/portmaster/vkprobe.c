/* A device check for the PortMaster build: can Vulkan draw on this screen
 * with no window system, through VK_KHR_display?
 *
 *   vkprobe [seconds]
 *
 * Prints the GPU, its Vulkan version, the device features the renderer asks
 * for, the displays and planes the driver offers, then fills the screen red,
 * green and blue in turn for the given time (3 seconds by default).
 *
 * Built by scripts/build_portmaster.sh --probe; loads libvulkan.so.1 at run
 * time, so it needs nothing else. */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#define CHECK(call)                                                                    \
    do {                                                                               \
        VkResult r_ = (call);                                                          \
        if (r_ != VK_SUCCESS) { printf("FAIL %s -> %d\n", #call, (int)r_); return 1; } \
    } while (0)

static PFN_vkGetInstanceProcAddr gipa;
#define LOAD(inst, name) PFN_##name name = (PFN_##name)gipa(inst, #name)

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

int main(int argc, char **argv) {
    double seconds = argc > 1 ? atof(argv[1]) : 3.0;
    void *lib = dlopen("libvulkan.so.1", RTLD_NOW);
    if (!lib) { printf("FAIL dlopen libvulkan.so.1: %s\n", dlerror()); return 1; }
    gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    if (!gipa) { printf("FAIL no vkGetInstanceProcAddr\n"); return 1; }

    LOAD(NULL, vkEnumerateInstanceExtensionProperties);
    LOAD(NULL, vkCreateInstance);
    uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &count, NULL);
    VkExtensionProperties *exts = calloc(count, sizeof *exts);
    vkEnumerateInstanceExtensionProperties(NULL, &count, exts);
    printf("instance extensions:");
    for (uint32_t i = 0; i < count; i++) printf(" %s", exts[i].extensionName);
    printf("\n");

    const char *inst_exts[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_DISPLAY_EXTENSION_NAME};
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app,
                                .enabledExtensionCount = 2, .ppEnabledExtensionNames = inst_exts};
    VkInstance inst;
    CHECK(vkCreateInstance(&ici, NULL, &inst));

    LOAD(inst, vkEnumeratePhysicalDevices);
    LOAD(inst, vkGetPhysicalDeviceProperties);
    LOAD(inst, vkGetPhysicalDeviceFeatures);
    LOAD(inst, vkGetPhysicalDeviceQueueFamilyProperties);
    LOAD(inst, vkGetPhysicalDeviceDisplayPropertiesKHR);
    LOAD(inst, vkGetPhysicalDeviceDisplayPlanePropertiesKHR);
    LOAD(inst, vkGetDisplayPlaneSupportedDisplaysKHR);
    LOAD(inst, vkGetDisplayModePropertiesKHR);
    LOAD(inst, vkCreateDisplayPlaneSurfaceKHR);
    LOAD(inst, vkGetPhysicalDeviceSurfaceSupportKHR);
    LOAD(inst, vkGetPhysicalDeviceSurfaceCapabilitiesKHR);
    LOAD(inst, vkGetPhysicalDeviceSurfaceFormatsKHR);
    LOAD(inst, vkGetPhysicalDeviceSurfacePresentModesKHR);
    LOAD(inst, vkCreateDevice);
    LOAD(inst, vkGetDeviceProcAddr);

    VkPhysicalDevice gpu;
    count = 1;
    VkResult r = vkEnumeratePhysicalDevices(inst, &count, &gpu);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || count == 0) { printf("FAIL no GPU\n"); return 1; }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    printf("GPU: %s, Vulkan %u.%u.%u, driver 0x%x\n", props.deviceName, VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion), props.driverVersion);
    printf("limits: maxImageDimension2D %u, maxColorAttachments %u, maxBoundDescriptorSets %u, maxPushConstantsSize %u\n",
           props.limits.maxImageDimension2D, props.limits.maxColorAttachments, props.limits.maxBoundDescriptorSets,
           props.limits.maxPushConstantsSize);
    VkPhysicalDeviceFeatures feat;
    vkGetPhysicalDeviceFeatures(gpu, &feat);
    printf("features: robustBufferAccess %u, vertexPipelineStoresAndAtomics %u, fragmentStoresAndAtomics %u, "
           "dualSrcBlend %u, logicOp %u, depthClamp %u, shaderClipDistance %u, samplerAnisotropy %u\n",
           feat.robustBufferAccess, feat.vertexPipelineStoresAndAtomics, feat.fragmentStoresAndAtomics,
           feat.dualSrcBlend, feat.logicOp, feat.depthClamp, feat.shaderClipDistance, feat.samplerAnisotropy);

    VkDisplayPropertiesKHR disp[4];
    count = 4;
    CHECK(vkGetPhysicalDeviceDisplayPropertiesKHR(gpu, &count, disp));
    if (count == 0) { printf("FAIL the driver offers no display\n"); return 1; }
    for (uint32_t i = 0; i < count; i++)
        printf("display %u: '%s' %ux%u\n", i, disp[i].displayName ? disp[i].displayName : "(no name)",
               disp[i].physicalResolution.width, disp[i].physicalResolution.height);
    VkDisplayKHR display = disp[0].display;

    VkDisplayModePropertiesKHR modes[8];
    count = 8;
    CHECK(vkGetDisplayModePropertiesKHR(gpu, display, &count, modes));
    for (uint32_t i = 0; i < count; i++)
        printf("mode %u: %ux%u @ %.2f Hz\n", i, modes[i].parameters.visibleRegion.width,
               modes[i].parameters.visibleRegion.height, modes[i].parameters.refreshRate / 1000.0);
    VkDisplayModePropertiesKHR mode = modes[0];

    VkDisplayPlanePropertiesKHR planes[8];
    count = 8;
    CHECK(vkGetPhysicalDeviceDisplayPlanePropertiesKHR(gpu, &count, planes));
    uint32_t plane = UINT32_MAX;
    for (uint32_t p = 0; p < count && plane == UINT32_MAX; p++) {
        VkDisplayKHR supported[4];
        uint32_t n = 4;
        vkGetDisplayPlaneSupportedDisplaysKHR(gpu, p, &n, supported);
        printf("plane %u: stack index %u, %u displays\n", p, planes[p].currentStackIndex, n);
        for (uint32_t d = 0; d < n; d++)
            if (supported[d] == display) plane = p;
    }
    if (plane == UINT32_MAX) { printf("FAIL no plane shows display 0\n"); return 1; }

    VkExtent2D extent = mode.parameters.visibleRegion;
    VkDisplaySurfaceCreateInfoKHR sci = {.sType = VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR,
                                         .displayMode = mode.displayMode, .planeIndex = plane,
                                         .planeStackIndex = planes[plane].currentStackIndex,
                                         .transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, .globalAlpha = 1.0f,
                                         .alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR, .imageExtent = extent};
    VkSurfaceKHR surface;
    CHECK(vkCreateDisplayPlaneSurfaceKHR(inst, &sci, NULL, &surface));
    printf("surface on plane %u, %ux%u\n", plane, extent.width, extent.height);

    VkQueueFamilyProperties qf[8];
    count = 8;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, qf);
    uint32_t family = UINT32_MAX;
    for (uint32_t i = 0; i < count; i++) {
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &present);
        if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { family = i; break; }
    }
    if (family == UINT32_MAX) { printf("FAIL no queue presents to the surface\n"); return 1; }

    VkSurfaceCapabilitiesKHR caps;
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps));
    printf("surface: %u-%u images, current %ux%u, transforms 0x%x (current 0x%x)\n", caps.minImageCount,
           caps.maxImageCount, caps.currentExtent.width, caps.currentExtent.height, caps.supportedTransforms,
           caps.currentTransform);
    VkSurfaceFormatKHR formats[16];
    count = 16;
    CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &count, formats));
    printf("formats:");
    for (uint32_t i = 0; i < count; i++) printf(" %d", formats[i].format);
    printf("\n");
    VkPresentModeKHR pmodes[8];
    uint32_t pcount = 8;
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu, surface, &pcount, pmodes);
    printf("present modes:");
    for (uint32_t i = 0; i < pcount; i++) printf(" %d", pmodes[i]);
    printf("\n");

    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = family,
                                   .queueCount = 1, .pQueuePriorities = &priority};
    const char *dev_exts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1,
                              .pQueueCreateInfos = &qci, .enabledExtensionCount = 1, .ppEnabledExtensionNames = dev_exts};
    VkDevice dev;
    CHECK(vkCreateDevice(gpu, &dci, NULL, &dev));
#define DLOAD(name) PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(dev, #name)
    DLOAD(vkGetDeviceQueue);
    DLOAD(vkCreateSwapchainKHR);
    DLOAD(vkGetSwapchainImagesKHR);
    DLOAD(vkAcquireNextImageKHR);
    DLOAD(vkQueuePresentKHR);
    DLOAD(vkCreateCommandPool);
    DLOAD(vkAllocateCommandBuffers);
    DLOAD(vkBeginCommandBuffer);
    DLOAD(vkEndCommandBuffer);
    DLOAD(vkCmdPipelineBarrier);
    DLOAD(vkCmdClearColorImage);
    DLOAD(vkQueueSubmit);
    DLOAD(vkCreateSemaphore);
    DLOAD(vkCreateFence);
    DLOAD(vkWaitForFences);
    DLOAD(vkResetFences);
    DLOAD(vkResetCommandBuffer);
    DLOAD(vkDeviceWaitIdle);
    VkQueue queue;
    vkGetDeviceQueue(dev, family, 0, &queue);

    uint32_t images_wanted = caps.minImageCount + 1;
    if (caps.maxImageCount && images_wanted > caps.maxImageCount) images_wanted = caps.maxImageCount;
    VkSwapchainCreateInfoKHR swci = {.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = surface,
                                     .minImageCount = images_wanted, .imageFormat = formats[0].format,
                                     .imageColorSpace = formats[0].colorSpace, .imageExtent = extent,
                                     .imageArrayLayers = 1,
                                     .imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                     .preTransform = caps.currentTransform,
                                     .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                                     .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = VK_TRUE};
    VkSwapchainKHR swapchain;
    CHECK(vkCreateSwapchainKHR(dev, &swci, NULL, &swapchain));
    VkImage images[8];
    uint32_t image_count = 8;
    CHECK(vkGetSwapchainImagesKHR(dev, swapchain, &image_count, images));
    printf("swapchain: %u images, format %d\n", image_count, formats[0].format);

    VkCommandPoolCreateInfo pci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = family};
    VkCommandPool pool;
    CHECK(vkCreateCommandPool(dev, &pci, NULL, &pool));
    VkCommandBufferAllocateInfo cai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                       .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
    VkCommandBuffer cmd;
    CHECK(vkAllocateCommandBuffers(dev, &cai, &cmd));
    VkSemaphoreCreateInfo semci = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore acquired, rendered;
    CHECK(vkCreateSemaphore(dev, &semci, NULL, &acquired));
    CHECK(vkCreateSemaphore(dev, &semci, NULL, &rendered));
    VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
    VkFence fence;
    CHECK(vkCreateFence(dev, &fci, NULL, &fence));

    const VkClearColorValue colors[3] = {{{1, 0, 0, 1}}, {{0, 1, 0, 1}}, {{0, 0, 1, 1}}};
    double start = now(), last = start;
    unsigned frames = 0;
    while (now() - start < seconds) {
        CHECK(vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX));
        CHECK(vkResetFences(dev, 1, &fence));
        uint32_t index;
        CHECK(vkAcquireNextImageKHR(dev, swapchain, UINT64_MAX, acquired, VK_NULL_HANDLE, &index));
        vkResetCommandBuffer(cmd, 0);
        VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        vkBeginCommandBuffer(cmd, &bi);
        VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkImageMemoryBarrier to_clear = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                                         .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                         .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                         .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                         .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                         .image = images[index], .subresourceRange = range};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                             NULL, 1, &to_clear);
        unsigned which = (unsigned)((now() - start) * 3.0 / seconds) % 3;
        vkCmdClearColorImage(cmd, images[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &colors[which], 1, &range);
        VkImageMemoryBarrier to_present = to_clear;
        to_present.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        to_present.dstAccessMask = 0;
        to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0,
                             NULL, 1, &to_present);
        vkEndCommandBuffer(cmd);
        VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1,
                           .pWaitSemaphores = &acquired, .pWaitDstStageMask = &wait_stage, .commandBufferCount = 1,
                           .pCommandBuffers = &cmd, .signalSemaphoreCount = 1, .pSignalSemaphores = &rendered};
        CHECK(vkQueueSubmit(queue, 1, &si, fence));
        VkPresentInfoKHR pi = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1,
                               .pWaitSemaphores = &rendered, .swapchainCount = 1, .pSwapchains = &swapchain,
                               .pImageIndices = &index};
        CHECK(vkQueuePresentKHR(queue, &pi));
        frames++;
        if (now() - last >= 1.0) {
            printf("presented %u frames (%.1f fps)\n", frames, frames / (now() - start));
            last = now();
        }
    }
    vkDeviceWaitIdle(dev);
    printf("OK %u frames in %.2f s\n", frames, now() - start);
    return 0;
}
