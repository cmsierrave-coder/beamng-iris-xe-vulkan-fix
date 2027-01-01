/*
 * VK_LAYER_INTEL_pcache_fix (Production Build v6.1)
 * Fixes nine Intel Gen12 Iris Xe (igvk64.dll) / BeamNG.drive v0.41+ Vulkan bugs & bottlenecks:
 *   1. Pipeline cache crash in igvk64.dll (vkGetPipelineCacheData / vkMergePipelineCaches):
 *      Synchronizes or skips cache serialization (INTEL_PCACHE_FIX_MODE=skip|sync|exclusive).
 *   2. Bindless descriptor heap overflow (VK_ERROR_FRAGMENTATION -> NULL pool crash at igvk64+0x708ac):
 *      Caps the oversized 65,536-element bindless SAMPLED_IMAGE binding to 16,384 slots, adjusts the
 *      matching pool size while keeping all 16 sets intact, and clamps out-of-range startup dummy writes.
 *   3. AMD FSR 3.1.4 Vulkan initialization failure (error 0x3 / VK_ERROR_OUT_OF_HOST_MEMORY):
 *      Preserves maxSets=2000 while capping per-type descriptor counts so FSR 3.1.4 runs cleanly on Vulkan.
 *   4. Forced synchronous vkDeviceWaitIdle() on every vkQueueSubmit() (~86% GPU ceiling):
 *      Rewrites VkApplicationInfo.pApplicationName from "BeamNG" -> "BeamNG_Async" to restore async
 *      Vulkan pipelining and ~98-100% GPU usage (disable with INTEL_ASYNC_SUBMIT=0).
 *   5. Redundant NV diagnostic checkpoint overhead (VK_NV_device_diagnostic_checkpoints):
 *      Hides VK_NV_device_diagnostic_checkpoints and VK_EXT_device_address_binding_report at enumeration
 *      time (disable with INTEL_NO_DIAG=0).
 *   6. Overly broad ALL_COMMANDS / MEMORY_READ / MEMORY_WRITE pipeline barriers (~105x/frame):
 *      Narrows them to their actual spec-required stages/accesses (+ lock-free primary-device dispatch)
 *      (INTEL_OPT_BARRIERS=2 default; 1=conservative, 0=off).
 *   7. Optional DX12 Bloom-parity mode (INTEL_NO_BLOOM=1, default 0 = Bloom ON):
 *      Clears VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT (0x02) on VK_FORMAT_B10G11R11_UFLOAT_PACK32 (122) so
 *      BeamNG skips PostFxBloom cleanly in C++ (+2-3% FPS, ~0.4% daylight RGB diff, matches DX12).
 *   8. CopyBuffer batching/coalescing + T2T barrier elision + acquire wait-stage narrowing:
 *      - INTEL_OPT_COPY_BATCH=1 (default): Multi-bucket vkCmdCopyBuffer coalescing & contiguous slice
 *        merging (cuts hundreds of tiny 112-byte buffer copy commands/frame with zero hazard risk).
 *      - INTEL_OPT_T2T=1 (default): Byte-range hazard-tracked deferral/elision of redundant
 *        TRANSFER->TRANSFER global memory barriers between disjoint staging/arena buffer writes.
 *      - INTEL_OPT_WAIT_STAGE=1 (default): Narrows swapchain vkAcquireNextImageKHR semaphore wait stage
 *        in vkQueueSubmit from ALL_COMMANDS (0x10000) to COLOR_ATTACHMENT_OUTPUT|TRANSFER (0x1400).
 *   9. Permanent Vulkan Fullscreen resolution-switch & Alt-Tab mode-recovery fix (INTEL_FIX_FS_RES=1):
 *      BeamNG v0.41 Vulkan drops exclusive fullscreen OS display mode ~1.5s after live resolution changes
 *      and fails to re-apply it after Alt-Tab, shrinking the game into a top-left corner box. This hook
 *      tracks sub-native fullscreen swapchains, restores the matching hardware display mode + full-screen
 *      window placement on live switch / focus regain, and cleanly restores native desktop on Alt-Tab out,
 *      switch to native/windowed, or exit.
 *
 * Zero-CRT freestanding Win64 DLL with zero per-frame profiling overhead.
 */

#include <stdint.h>
#include <stddef.h>

typedef struct { void* Ptr; } SRWLOCK;
#define SRWLOCK_INIT { (void*)0 }

#define FILE_APPEND_DATA      0x0004u
#define FILE_SHARE_READ       0x0001u
#define FILE_SHARE_WRITE      0x0002u
#define OPEN_ALWAYS           4u
#define FILE_ATTRIBUTE_NORMAL 0x00000080u
#define INVALID_HANDLE_VALUE  ((void*)(intptr_t)-1)
#define DLL_PROCESS_DETACH    0u
#define DLL_PROCESS_ATTACH    1u

/* Minimal Win32 display/window types (Windows x64 LLP64) */
typedef struct {
    int32_t left, top, right, bottom;
} RECT_Min;

typedef struct {
    uint32_t cbSize;
    RECT_Min rcMonitor;
    RECT_Min rcWork;
    uint32_t dwFlags;
    uint16_t szDevice[32];
} MONITORINFOEXW_Min;

typedef struct {
    uint16_t dmDeviceName[32];
    uint16_t dmSpecVersion;
    uint16_t dmDriverVersion;
    uint16_t dmSize;
    uint16_t dmDriverExtra;
    uint32_t dmFields;
    int32_t  dmPositionX;
    int32_t  dmPositionY;
    uint32_t dmDisplayOrientation;
    uint32_t dmDisplayFixedOutput;
    int16_t  dmColor;
    int16_t  dmDuplex;
    int16_t  dmYResolution;
    int16_t  dmTTOption;
    int16_t  dmCollate;
    uint16_t dmFormName[32];
    uint16_t dmLogPixels;
    uint32_t dmBitsPerPel;
    uint32_t dmPelsWidth;
    uint32_t dmPelsHeight;
    uint32_t dmDisplayFlags;
    uint32_t dmDisplayFrequency;
    uint32_t dmICMMethod;
    uint32_t dmICMIntent;
    uint32_t dmMediaType;
    uint32_t dmDitherType;
    uint32_t dmReserved1;
    uint32_t dmReserved2;
    uint32_t dmPanningWidth;
    uint32_t dmPanningHeight;
} DEVMODEW_Min;

_Static_assert(sizeof(MONITORINFOEXW_Min) == 104, "MONITORINFOEXW_Min size mismatch");
_Static_assert(offsetof(MONITORINFOEXW_Min, szDevice) == 40, "MONITORINFOEXW_Min szDevice offset mismatch");
_Static_assert(sizeof(DEVMODEW_Min) == 220, "DEVMODEW_Min size mismatch");
_Static_assert(offsetof(DEVMODEW_Min, dmSize) == 68, "DEVMODEW_Min dmSize offset mismatch");
_Static_assert(offsetof(DEVMODEW_Min, dmFields) == 72, "DEVMODEW_Min dmFields offset mismatch");
_Static_assert(offsetof(DEVMODEW_Min, dmDisplayFixedOutput) == 88, "DEVMODEW_Min dmDisplayFixedOutput offset mismatch");
_Static_assert(offsetof(DEVMODEW_Min, dmPelsWidth) == 172, "DEVMODEW_Min dmPelsWidth offset mismatch");
_Static_assert(offsetof(DEVMODEW_Min, dmPelsHeight) == 176, "DEVMODEW_Min dmPelsHeight offset mismatch");
_Static_assert(offsetof(DEVMODEW_Min, dmDisplayFrequency) == 184, "DEVMODEW_Min dmDisplayFrequency offset mismatch");

#define ENUM_CURRENT_SETTINGS_W   0xFFFFFFFFu
#define ENUM_REGISTRY_SETTINGS_W  0xFFFFFFFEu
#define DM_BITSPERPEL_W           0x00040000u
#define DM_PELSWIDTH_W            0x00080000u
#define DM_PELSHEIGHT_W           0x00100000u
#define DM_DISPLAYFREQUENCY_W     0x00400000u
#define GWL_STYLE_W               (-16)
#define WS_CAPTION_W              0x00C00000u
#define WS_THICKFRAME_W           0x00040000u
#define SWP_NOZORDER_W            0x0004u
#define SWP_NOACTIVATE_W          0x0010u
#define SWP_ASYNCWINDOWPOS_W      0x4000u
#define MONITOR_DEFAULTTONEAREST_W 2u

__declspec(dllimport) void     InitializeSRWLock(SRWLOCK* SRWLock);
__declspec(dllimport) void     AcquireSRWLockExclusive(SRWLOCK* SRWLock);
__declspec(dllimport) void     ReleaseSRWLockExclusive(SRWLOCK* SRWLock);
__declspec(dllimport) void     AcquireSRWLockShared(SRWLOCK* SRWLock);
__declspec(dllimport) void     ReleaseSRWLockShared(SRWLOCK* SRWLock);
__declspec(dllimport) uint32_t GetEnvironmentVariableA(const char* lpName, char* lpBuffer, uint32_t nSize);
__declspec(dllimport) uint32_t GetTickCount(void);
__declspec(dllimport) uint32_t GetCurrentProcessId(void);
__declspec(dllimport) void*    CreateFileA(const char* lpFileName, uint32_t dwDesiredAccess, uint32_t dwShareMode,
                                           void* lpSecurityAttributes, uint32_t dwCreationDisposition,
                                           uint32_t dwFlagsAndAttributes, void* hTemplateFile);
__declspec(dllimport) int      WriteFile(void* hFile, const void* lpBuffer, uint32_t nNumberOfBytesToWrite,
                                         uint32_t* lpNumberOfBytesWritten, void* lpOverlapped);
__declspec(dllimport) int      CloseHandle(void* hObject);
__declspec(dllimport) int      DisableThreadLibraryCalls(void* hLibModule);
__declspec(dllimport) void     Sleep(uint32_t dwMilliseconds);
__declspec(dllimport) void*    CreateThread(void* lpThreadAttributes, size_t dwStackSize,
                                            uint32_t (*lpStartAddress)(void*), void* lpParameter,
                                            uint32_t dwCreationFlags, uint32_t* lpThreadId);
__declspec(dllimport) uint32_t WaitForSingleObject(void* hHandle, uint32_t dwMilliseconds);
typedef int32_t (*PFN_UnhandledExceptionFilter)(void*);
__declspec(dllimport) PFN_UnhandledExceptionFilter SetUnhandledExceptionFilter(PFN_UnhandledExceptionFilter lpTopLevelExceptionFilter);

__declspec(dllimport) int32_t  GetWindowLongW(void* hWnd, int32_t nIndex);
__declspec(dllimport) void*    GetForegroundWindow(void);
__declspec(dllimport) uint32_t GetWindowThreadProcessId(void* hWnd, uint32_t* lpdwProcessId);
__declspec(dllimport) int32_t  GetClassNameW(void* hWnd, uint16_t* lpClassName, int32_t nMaxCount);
__declspec(dllimport) int      IsIconic(void* hWnd);
__declspec(dllimport) int      GetWindowRect(void* hWnd, RECT_Min* lpRect);
__declspec(dllimport) int      SetWindowPos(void* hWnd, void* hWndInsertAfter, int32_t X, int32_t Y,
                                            int32_t cx, int32_t cy, uint32_t uFlags);
__declspec(dllimport) void*    MonitorFromWindow(void* hwnd, uint32_t dwFlags);
__declspec(dllimport) int      GetMonitorInfoW(void* hMonitor, MONITORINFOEXW_Min* lpmi);
__declspec(dllimport) int      EnumDisplaySettingsW(const uint16_t* lpszDeviceName, uint32_t iModeNum, DEVMODEW_Min* lpDevMode);
__declspec(dllimport) int32_t  ChangeDisplaySettingsExW(const uint16_t* lpszDeviceName, DEVMODEW_Min* lpDevMode,
                                                        void* hwnd, uint32_t dwflags, void* lParam);

/* Freestanding memcpy/memset for -nostdlib GCC 15/16 struct copies */
__attribute__((used)) void* memcpy(void* dst, const void* src, size_t n) {
    volatile unsigned char* d = (volatile unsigned char*)dst;
    const unsigned char* s = (const unsigned char*)src;
    while (n--) *d++ = *s++;
    return dst;
}

__attribute__((used)) void* memset(void* dst, int c, size_t n) {
    volatile unsigned char* d = (volatile unsigned char*)dst;
    unsigned char v = (unsigned char)c;
    while (n--) *d++ = v;
    return dst;
}

static int my_strcmp(const char* a, const char* b) {
    while (*a && (*a == *b)) { a++; b++; }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static int my_stricmp(const char* a, const char* b) {
    while (*a && *b) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return (int)ca - (int)cb;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static size_t my_strlen(const char* s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static void my_memzero(void* dst, size_t n) {
    volatile unsigned char* p = (volatile unsigned char*)dst;
    while (n--) *p++ = 0;
}

/* Vulkan 1.3 types (Windows x64 LLP64) */
typedef int32_t  VkResult;
typedef void*    VkInstance;
typedef void*    VkPhysicalDevice;
typedef void*    VkDevice;
typedef void*    VkQueue;
typedef void*    VkCommandBuffer;
typedef uint64_t VkPipelineCache;
typedef uint64_t VkPipeline;
typedef uint64_t VkDescriptorPool;
typedef uint64_t VkDescriptorSetLayout;
typedef uint64_t VkDescriptorSet;
typedef uint64_t VkBuffer;
typedef uint64_t VkImage;
typedef uint64_t VkSurfaceKHR;
typedef uint64_t VkSwapchainKHR;
typedef uint64_t VkSemaphore;
typedef uint64_t VkFence;
typedef uint32_t VkDescriptorPoolCreateFlags;
typedef int32_t  VkDescriptorType;

#define VK_SUCCESS                      0
#define VK_ERROR_OUT_OF_HOST_MEMORY     (-1)
#define VK_ERROR_OUT_OF_DEVICE_MEMORY   (-2)
#define VK_ERROR_INITIALIZATION_FAILED  (-3)
#define VK_ERROR_FRAGMENTATION          (-1000161000)
#define VK_NULL_HANDLE                  0

#define VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE                 2
#define VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT  0x00000002u
#define INTEL_BINDLESS_IMG_CAP 16384u

#define VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO 47
#define VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO   48
#define VK_LAYER_LINK_INFO 0
#define VK_LAYER_EXPORT __declspec(dllexport)

typedef struct VkApplicationInfo {
    int32_t sType; const void* pNext; const char* pApplicationName; uint32_t applicationVersion;
    const char* pEngineName; uint32_t engineVersion; uint32_t apiVersion;
} VkApplicationInfo;

typedef struct VkInstanceCreateInfo {
    int32_t sType; const void* pNext; uint32_t flags; const VkApplicationInfo* pApplicationInfo;
    uint32_t enabledLayerCount; const char* const* ppEnabledLayerNames;
    uint32_t enabledExtensionCount; const char* const* ppEnabledExtensionNames;
} VkInstanceCreateInfo;

typedef struct VkDescriptorSetLayoutBinding {
    uint32_t binding; VkDescriptorType descriptorType; uint32_t descriptorCount;
    uint32_t stageFlags; const uint64_t* pImmutableSamplers;
} VkDescriptorSetLayoutBinding;

typedef struct VkDescriptorSetLayoutCreateInfo {
    int32_t sType; const void* pNext; uint32_t flags; uint32_t bindingCount;
    const VkDescriptorSetLayoutBinding* pBindings;
} VkDescriptorSetLayoutCreateInfo;

typedef struct VkDescriptorPoolSize {
    VkDescriptorType type; uint32_t descriptorCount;
} VkDescriptorPoolSize;

typedef struct VkDescriptorPoolCreateInfo {
    int32_t sType; const void* pNext; VkDescriptorPoolCreateFlags flags; uint32_t maxSets;
    uint32_t poolSizeCount; const VkDescriptorPoolSize* pPoolSizes;
} VkDescriptorPoolCreateInfo;

typedef struct VkWriteDescriptorSet {
    int32_t sType; const void* pNext; VkDescriptorSet dstSet; uint32_t dstBinding;
    uint32_t dstArrayElement; uint32_t descriptorCount; VkDescriptorType descriptorType;
    const void* pImageInfo; const void* pBufferInfo; const void* pTexelBufferView;
} VkWriteDescriptorSet;

typedef struct VkCopyDescriptorSet {
    int32_t sType; const void* pNext; VkDescriptorSet srcSet; uint32_t srcBinding; uint32_t srcArrayElement;
    VkDescriptorSet dstSet; uint32_t dstBinding; uint32_t dstArrayElement; uint32_t descriptorCount;
} VkCopyDescriptorSet;

typedef struct VkExtensionProperties {
    char extensionName[256]; uint32_t specVersion;
} VkExtensionProperties;

typedef struct VkFormatProperties {
    uint32_t linearTilingFeatures; uint32_t optimalTilingFeatures; uint32_t bufferFeatures;
} VkFormatProperties;

typedef struct VkFormatProperties2 {
    int32_t sType; void* pNext; VkFormatProperties formatProperties;
} VkFormatProperties2;

typedef struct VkMemoryBarrier {
    int32_t sType; const void* pNext; uint32_t srcAccessMask; uint32_t dstAccessMask;
} VkMemoryBarrier;

typedef struct VkBufferMemoryBarrier {
    int32_t sType; const void* pNext; uint32_t srcAccessMask; uint32_t dstAccessMask;
    uint32_t srcQueueFamilyIndex; uint32_t dstQueueFamilyIndex;
    uint64_t buffer; uint64_t offset; uint64_t size;
} VkBufferMemoryBarrier;

typedef struct VkImageMemoryBarrier {
    int32_t sType; const void* pNext; uint32_t srcAccessMask; uint32_t dstAccessMask;
    int32_t oldLayout; int32_t newLayout; uint32_t srcQueueFamilyIndex; uint32_t dstQueueFamilyIndex;
    uint64_t image; uint32_t aspectMask; uint32_t baseMipLevel; uint32_t levelCount;
    uint32_t baseArrayLayer; uint32_t layerCount;
} VkImageMemoryBarrier;

typedef struct VkBufferCopy {
    uint64_t srcOffset; uint64_t dstOffset; uint64_t size;
} VkBufferCopy;

typedef struct VkSubmitInfo {
    int32_t sType; const void* pNext;
    uint32_t waitSemaphoreCount; const VkSemaphore* pWaitSemaphores; const uint32_t* pWaitDstStageMask;
    uint32_t commandBufferCount; const VkCommandBuffer* pCommandBuffers;
    uint32_t signalSemaphoreCount; const VkSemaphore* pSignalSemaphores;
} VkSubmitInfo;

typedef struct VkExtent2D {
    uint32_t width; uint32_t height;
} VkExtent2D;

typedef struct VkWin32SurfaceCreateInfoKHR {
    int32_t sType; const void* pNext; uint32_t flags; void* hinstance; void* hwnd;
} VkWin32SurfaceCreateInfoKHR;

typedef struct VkSwapchainCreateInfoKHR {
    int32_t sType; const void* pNext; uint32_t flags;
    VkSurfaceKHR surface;
    uint32_t minImageCount; int32_t imageFormat; int32_t imageColorSpace;
    VkExtent2D imageExtent;
    uint32_t imageArrayLayers; uint32_t imageUsage; int32_t imageSharingMode;
    uint32_t queueFamilyIndexCount; const uint32_t* pQueueFamilyIndices;
    uint32_t preTransform; uint32_t compositeAlpha; int32_t presentMode; uint32_t clipped;
    VkSwapchainKHR oldSwapchain;
} VkSwapchainCreateInfoKHR;

typedef struct VkPresentInfoKHR {
    int32_t sType; const void* pNext;
    uint32_t waitSemaphoreCount; const VkSemaphore* pWaitSemaphores;
    uint32_t swapchainCount; const VkSwapchainKHR* pSwapchains;
    const uint32_t* pImageIndices; VkResult* pResults;
} VkPresentInfoKHR;

_Static_assert(sizeof(VkWin32SurfaceCreateInfoKHR) == 40, "VkWin32SurfaceCreateInfoKHR size mismatch");
_Static_assert(offsetof(VkWin32SurfaceCreateInfoKHR, hwnd) == 32, "VkWin32SurfaceCreateInfoKHR hwnd offset mismatch");
_Static_assert(sizeof(VkSwapchainCreateInfoKHR) == 104, "VkSwapchainCreateInfoKHR size mismatch");
_Static_assert(offsetof(VkSwapchainCreateInfoKHR, surface) == 24, "VkSwapchainCreateInfoKHR surface offset mismatch");
_Static_assert(offsetof(VkSwapchainCreateInfoKHR, imageExtent) == 44, "VkSwapchainCreateInfoKHR imageExtent offset mismatch");

typedef struct VkBaseInStructure { int32_t sType; const struct VkBaseInStructure* pNext; } VkBaseInStructure;
typedef void (*PFN_vkVoidFunction)(void);
typedef PFN_vkVoidFunction (*PFN_vkGetInstanceProcAddr)(VkInstance, const char*);
typedef PFN_vkVoidFunction (*PFN_vkGetDeviceProcAddr)(VkDevice, const char*);
typedef PFN_vkVoidFunction (*PFN_GetPhysicalDeviceProcAddr)(VkInstance, const char*);

typedef VkResult (*PFN_vkCreateInstance)(const void*, const void*, VkInstance*);
typedef void     (*PFN_vkDestroyInstance)(VkInstance, const void*);
typedef VkResult (*PFN_vkCreateDevice)(VkPhysicalDevice, const void*, const void*, VkDevice*);
typedef void     (*PFN_vkDestroyDevice)(VkDevice, const void*);
typedef void     (*PFN_vkGetPhysicalDeviceFormatProperties)(VkPhysicalDevice, int32_t, VkFormatProperties*);
typedef void     (*PFN_vkGetPhysicalDeviceFormatProperties2)(VkPhysicalDevice, int32_t, VkFormatProperties2*);
typedef VkResult (*PFN_vkEnumerateDeviceExtensionProperties)(VkPhysicalDevice, const char*, uint32_t*, VkExtensionProperties*);
typedef VkResult (*PFN_vkCreateGraphicsPipelines)(VkDevice, VkPipelineCache, uint32_t, const void*, const void*, VkPipeline*);
typedef VkResult (*PFN_vkCreateComputePipelines)(VkDevice, VkPipelineCache, uint32_t, const void*, const void*, VkPipeline*);
typedef VkResult (*PFN_vkCreatePipelineCache)(VkDevice, const void*, const void*, VkPipelineCache*);
typedef void     (*PFN_vkDestroyPipelineCache)(VkDevice, VkPipelineCache, const void*);
typedef VkResult (*PFN_vkMergePipelineCaches)(VkDevice, VkPipelineCache, uint32_t, const VkPipelineCache*);
typedef VkResult (*PFN_vkGetPipelineCacheData)(VkDevice, VkPipelineCache, size_t*, void*);
typedef VkResult (*PFN_vkCreateDescriptorSetLayout)(VkDevice, const VkDescriptorSetLayoutCreateInfo*, const void*, VkDescriptorSetLayout*);
typedef VkResult (*PFN_vkCreateDescriptorPool)(VkDevice, const VkDescriptorPoolCreateInfo*, const void*, VkDescriptorPool*);
typedef void     (*PFN_vkUpdateDescriptorSets)(VkDevice, uint32_t, const VkWriteDescriptorSet*, uint32_t, const VkCopyDescriptorSet*);
typedef void     (*PFN_vkCmdPipelineBarrier)(VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t, const VkMemoryBarrier*, uint32_t, const VkBufferMemoryBarrier*, uint32_t, const VkImageMemoryBarrier*);
typedef void     (*PFN_vkCmdPipelineBarrier2)(VkCommandBuffer, const void*);
typedef VkResult (*PFN_vkBeginCommandBuffer)(VkCommandBuffer, const void*);
typedef VkResult (*PFN_vkEndCommandBuffer)(VkCommandBuffer);
typedef VkResult (*PFN_vkResetCommandBuffer)(VkCommandBuffer, uint32_t);
typedef void     (*PFN_vkCmdCopyBuffer)(VkCommandBuffer, VkBuffer, VkBuffer, uint32_t, const VkBufferCopy*);
typedef void     (*PFN_vkCmdFillBuffer)(VkCommandBuffer, VkBuffer, uint64_t, uint64_t, uint32_t);
typedef void     (*PFN_vkCmdUpdateBuffer)(VkCommandBuffer, VkBuffer, uint64_t, uint64_t, const void*);
typedef void     (*PFN_vkCmdCopyBufferToImage)(VkCommandBuffer, VkBuffer, VkImage, int32_t, uint32_t, const void*);
typedef void     (*PFN_vkCmdCopyImageToBuffer)(VkCommandBuffer, VkImage, int32_t, VkBuffer, uint32_t, const void*);
typedef void     (*PFN_vkCmdCopyImage)(VkCommandBuffer, VkImage, int32_t, VkImage, int32_t, uint32_t, const void*);
typedef void     (*PFN_vkCmdBlitImage)(VkCommandBuffer, VkImage, int32_t, VkImage, int32_t, uint32_t, const void*, int32_t);
typedef void     (*PFN_vkCmdClearColorImage)(VkCommandBuffer, VkImage, int32_t, const void*, uint32_t, const void*);
typedef void     (*PFN_vkCmdClearDepthStencilImage)(VkCommandBuffer, VkImage, int32_t, const void*, uint32_t, const void*);
typedef void     (*PFN_vkCmdBeginRenderPass)(VkCommandBuffer, const void*, uint32_t);
typedef void     (*PFN_vkCmdDispatch)(VkCommandBuffer, uint32_t, uint32_t, uint32_t);
typedef void     (*PFN_vkCmdDispatchIndirect)(VkCommandBuffer, VkBuffer, uint64_t);
typedef void     (*PFN_vkCmdDraw)(VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t);
typedef void     (*PFN_vkCmdDrawIndexed)(VkCommandBuffer, uint32_t, uint32_t, uint32_t, int32_t, uint32_t);
typedef void     (*PFN_vkCmdDrawIndirect)(VkCommandBuffer, VkBuffer, uint64_t, uint32_t, uint32_t);
typedef void     (*PFN_vkCmdDrawIndexedIndirect)(VkCommandBuffer, VkBuffer, uint64_t, uint32_t, uint32_t);
typedef void     (*PFN_vkCmdExecuteCommands)(VkCommandBuffer, uint32_t, const VkCommandBuffer*);
typedef VkResult (*PFN_vkAcquireNextImageKHR)(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore, VkFence, uint32_t*);
typedef VkResult (*PFN_vkQueueSubmit)(VkQueue, uint32_t, const VkSubmitInfo*, VkFence);
typedef VkResult (*PFN_vkCreateWin32SurfaceKHR)(VkInstance, const VkWin32SurfaceCreateInfoKHR*, const void*, VkSurfaceKHR*);
typedef void     (*PFN_vkDestroySurfaceKHR)(VkInstance, VkSurfaceKHR, const void*);
typedef VkResult (*PFN_vkCreateSwapchainKHR)(VkDevice, const VkSwapchainCreateInfoKHR*, const void*, VkSwapchainKHR*);
typedef void     (*PFN_vkDestroySwapchainKHR)(VkDevice, VkSwapchainKHR, const void*);

typedef struct VkLayerInstanceLink {
    struct VkLayerInstanceLink* pNext;
    PFN_vkGetInstanceProcAddr pfnNextGetInstanceProcAddr;
    PFN_GetPhysicalDeviceProcAddr pfnNextGetPhysicalDeviceProcAddr;
} VkLayerInstanceLink;

typedef struct VkLayerInstanceCreateInfo {
    int32_t sType; const void* pNext; int32_t function;
    union { VkLayerInstanceLink* pLayerInfo; void* pfnSetInstanceLoaderData; } u;
} VkLayerInstanceCreateInfo;

typedef struct VkLayerDeviceLink {
    struct VkLayerDeviceLink* pNext;
    PFN_vkGetInstanceProcAddr pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr pfnNextGetDeviceProcAddr;
} VkLayerDeviceLink;

typedef struct VkLayerDeviceCreateInfo {
    int32_t sType; const void* pNext; int32_t function;
    union { VkLayerDeviceLink* pLayerInfo; void* pfnSetDeviceLoaderData; } u;
} VkLayerDeviceCreateInfo;

typedef struct VkNegotiateLayerInterface {
    int32_t sType; void* pNext; uint32_t loaderLayerInterfaceVersion;
    PFN_vkGetInstanceProcAddr pfnGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr pfnGetDeviceProcAddr;
    PFN_GetPhysicalDeviceProcAddr pfnGetPhysicalDeviceProcAddr;
} VkNegotiateLayerInterface;

static volatile int g_cfg_state = 0;
static int g_mode = 2;           /* 2=skip (default), 1=exclusive, 0=sync */
static int g_async_submit = 1;
static int g_no_diag = 1;
static int g_opt_barriers = 2;
static int g_no_bloom = 0;       /* opt-in DX12 Bloom-parity skip */
static int g_opt_copy_batch = 1; /* v6: multi-bucket vkCmdCopyBuffer coalescing & contiguous merge */
static int g_opt_t2t = 1;        /* v6: byte-range hazard-tracked T2T barrier elision */
static int g_opt_wait_stage = 1; /* v6: swapchain acquire wait-stage narrowing */
static int g_fix_fs_res = 1;     /* v6.1: fullscreen resolution-switch & Alt-Tab recovery */
static char g_log_path[260];

static int env_bool(const char* name, int def) {
    char buf[32]; my_memzero(buf, sizeof(buf));
    if (GetEnvironmentVariableA(name, buf, sizeof(buf)) == 0) return def;
    if (buf[0] == '0' || my_stricmp(buf, "false") == 0 || my_stricmp(buf, "off") == 0) return 0;
    if (buf[0] == '1' || my_stricmp(buf, "true") == 0 || my_stricmp(buf, "on") == 0) return 1;
    return def;
}

static void init_config(void) {
    if (__atomic_load_n(&g_cfg_state, __ATOMIC_ACQUIRE) == 2) return;
    int expected = 0;
    if (__atomic_compare_exchange_n(&g_cfg_state, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        char buf[64];
        my_memzero(buf, sizeof(buf));
        if (GetEnvironmentVariableA("INTEL_PCACHE_FIX_MODE", buf, sizeof(buf)) > 0) {
            if (my_stricmp(buf, "skip") == 0) g_mode = 2;
            else if (my_stricmp(buf, "exclusive") == 0) g_mode = 1;
            else if (my_stricmp(buf, "sync") == 0) g_mode = 0;
        }
        g_async_submit = env_bool("INTEL_ASYNC_SUBMIT", 1);
        g_no_diag      = env_bool("INTEL_NO_DIAG", 1);
        g_no_bloom     = env_bool("INTEL_NO_BLOOM", 0);
        g_opt_copy_batch = env_bool("INTEL_OPT_COPY_BATCH", 1);
        g_opt_t2t        = env_bool("INTEL_OPT_T2T", 1);
        g_opt_wait_stage = env_bool("INTEL_OPT_WAIT_STAGE", 1);
        g_fix_fs_res     = env_bool("INTEL_FIX_FS_RES", 1);
        my_memzero(buf, sizeof(buf));
        if (GetEnvironmentVariableA("INTEL_OPT_BARRIERS", buf, sizeof(buf)) > 0) {
            if (buf[0] == '0' || my_stricmp(buf, "false") == 0 || my_stricmp(buf, "off") == 0) g_opt_barriers = 0;
            else if (buf[0] == '1') g_opt_barriers = 1;
            else if (buf[0] == '2') g_opt_barriers = 2;
        }
        my_memzero(g_log_path, sizeof(g_log_path));
        GetEnvironmentVariableA("INTEL_PCACHE_FIX_LOG", g_log_path, sizeof(g_log_path));
        __atomic_store_n(&g_cfg_state, 2, __ATOMIC_RELEASE);
    } else {
        while (__atomic_load_n(&g_cfg_state, __ATOMIC_ACQUIRE) != 2) __asm__ __volatile__("pause");
    }
}

static void layer_log(const char* msg) {
    if (g_log_path[0] == '\0') return;
    void* h = CreateFileA(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          (void*)0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, (void*)0);
    if (h != INVALID_HANDLE_VALUE) {
        uint32_t written = 0;
        WriteFile(h, msg, (uint32_t)my_strlen(msg), &written, (void*)0);
        WriteFile(h, "\r\n", 2, &written, (void*)0);
        CloseHandle(h);
    }
}

static inline void* get_dispatch_key(const void* obj) { return *(void* const*)obj; }

#define MAX_SLOTS 32
typedef struct InstanceEntry {
    void* key; VkInstance instance;
    PFN_vkGetInstanceProcAddr next_gipa;
    PFN_vkDestroyInstance next_destroy_instance;
    PFN_vkEnumerateDeviceExtensionProperties next_enum_dev_ext;
    PFN_vkGetPhysicalDeviceFormatProperties next_get_fmt_props;
    PFN_vkGetPhysicalDeviceFormatProperties2 next_get_fmt_props2;
    PFN_vkCreateWin32SurfaceKHR next_create_win32_surface;
    PFN_vkDestroySurfaceKHR next_destroy_surface;
} InstanceEntry;

typedef struct DeviceEntry {
    void* key; VkDevice device;
    PFN_vkGetDeviceProcAddr next_gdpa;
    PFN_vkDestroyDevice next_destroy_device;
    PFN_vkCreateGraphicsPipelines next_create_graphics_pipelines;
    PFN_vkCreateComputePipelines next_create_compute_pipelines;
    PFN_vkCreatePipelineCache next_create_pipeline_cache;
    PFN_vkDestroyPipelineCache next_destroy_pipeline_cache;
    PFN_vkMergePipelineCaches next_merge_pipeline_caches;
    PFN_vkGetPipelineCacheData next_get_pipeline_cache_data;
    PFN_vkCreateDescriptorSetLayout next_create_descriptor_set_layout;
    PFN_vkCreateDescriptorPool next_create_descriptor_pool;
    PFN_vkUpdateDescriptorSets next_update_descriptor_sets;
    PFN_vkCmdPipelineBarrier next_cmd_pipeline_barrier;
    PFN_vkCmdPipelineBarrier2 next_cmd_pipeline_barrier2;
    PFN_vkBeginCommandBuffer next_bcb;
    PFN_vkEndCommandBuffer next_ecb;
    PFN_vkResetCommandBuffer next_rcb;
    PFN_vkCmdCopyBuffer next_cpyb;
    PFN_vkCmdFillBuffer next_fillb;
    PFN_vkCmdUpdateBuffer next_updb;
    PFN_vkCmdCopyBufferToImage next_b2i;
    PFN_vkCmdCopyImageToBuffer next_i2b;
    PFN_vkCmdCopyImage next_cimg;
    PFN_vkCmdBlitImage next_blit;
    PFN_vkCmdClearColorImage next_clrc;
    PFN_vkCmdClearDepthStencilImage next_clrds;
    PFN_vkCmdBeginRenderPass next_brp;
    PFN_vkCmdDispatch next_disp;
    PFN_vkCmdDispatchIndirect next_dispi;
    PFN_vkCmdDraw next_draw;
    PFN_vkCmdDrawIndexed next_drawi;
    PFN_vkCmdDrawIndirect next_drawind;
    PFN_vkCmdDrawIndexedIndirect next_drawiind;
    PFN_vkCmdExecuteCommands next_exec;
    PFN_vkAcquireNextImageKHR next_acq;
    PFN_vkQueueSubmit next_qsub;
    PFN_vkCreateSwapchainKHR next_create_swapchain;
    PFN_vkDestroySwapchainKHR next_destroy_swapchain;
    SRWLOCK pcache_lock;
} DeviceEntry;

static SRWLOCK g_table_lock = SRWLOCK_INIT;
static InstanceEntry g_instances[MAX_SLOTS];
static DeviceEntry   g_devices[MAX_SLOTS];
static DeviceEntry*  g_primary_dev = (DeviceEntry*)0;

static InstanceEntry* find_instance(void* key) {
    AcquireSRWLockShared(&g_table_lock);
    for (int i = 0; i < MAX_SLOTS; ++i) {
        if (g_instances[i].key == key) { ReleaseSRWLockShared(&g_table_lock); return &g_instances[i]; }
    }
    ReleaseSRWLockShared(&g_table_lock);
    return (InstanceEntry*)0;
}

static inline DeviceEntry* find_device(void* key) {
    DeviceEntry* p = __atomic_load_n(&g_primary_dev, __ATOMIC_ACQUIRE);
    if (p && p->key == key) return p;
    AcquireSRWLockShared(&g_table_lock);
    for (int i = 0; i < MAX_SLOTS; ++i) {
        if (g_devices[i].key == key) { ReleaseSRWLockShared(&g_table_lock); return &g_devices[i]; }
    }
    ReleaseSRWLockShared(&g_table_lock);
    return (DeviceEntry*)0;
}

/* --- Fix #8: Per-CommandBuffer CopyBuffer Batcher + Byte-Range T2T Hazard Tracker --- */
#define CB_SLOTS 128
#define MAX_BUCKETS 4
#define MAX_B_REGS 96
#define MAX_RANGES 192
typedef struct { VkBuffer buf; uint64_t s, e; } BufRange;
typedef struct { VkBuffer src, dst; uint32_t n; VkBufferCopy regs[MAX_B_REGS]; } CopyBucket;
typedef struct {
    VkCommandBuffer cb;
    uint32_t pending_t2t, pending_dep, dirty_non_cpyb;
    uint32_t n_writes, n_reads;
    BufRange writes[MAX_RANGES];
    BufRange reads[MAX_RANGES];
    uint32_t n_buckets;
    CopyBucket bkt[MAX_BUCKETS];
} CbTrack;

static SRWLOCK g_cb_lock = SRWLOCK_INIT;
static CbTrack g_cbs[CB_SLOTS];

static CbTrack* get_cb_slot(VkCommandBuffer cb, int create) {
    uint32_t h = (uint32_t)(((uintptr_t)cb >> 4) ^ ((uintptr_t)cb >> 12)) & (CB_SLOTS - 1);
    for (uint32_t k = 0; k < CB_SLOTS; ++k) {
        uint32_t i = (h + k) & (CB_SLOTS - 1);
        if (__atomic_load_n(&g_cbs[i].cb, __ATOMIC_ACQUIRE) == cb) return &g_cbs[i];
    }
    if (!create) return (CbTrack*)0;
    AcquireSRWLockExclusive(&g_cb_lock);
    for (uint32_t k = 0; k < CB_SLOTS; ++k) {
        uint32_t i = (h + k) & (CB_SLOTS - 1);
        if (g_cbs[i].cb == cb) { ReleaseSRWLockExclusive(&g_cb_lock); return &g_cbs[i]; }
    }
    for (uint32_t k = 0; k < CB_SLOTS; ++k) {
        uint32_t i = (h + k) & (CB_SLOTS - 1);
        if (!g_cbs[i].cb) {
            g_cbs[i].pending_t2t = 0; g_cbs[i].n_writes = 0; g_cbs[i].n_reads = 0;
            g_cbs[i].dirty_non_cpyb = 0; g_cbs[i].n_buckets = 0;
            __atomic_store_n(&g_cbs[i].cb, cb, __ATOMIC_RELEASE);
            ReleaseSRWLockExclusive(&g_cb_lock);
            return &g_cbs[i];
        }
    }
    ReleaseSRWLockExclusive(&g_cb_lock);
    return (CbTrack*)0;
}

static void flush_copy_buckets(DeviceEntry* e, CbTrack* t) {
    if (!t || !t->n_buckets) return;
    for (uint32_t i = 0; i < t->n_buckets; ++i) {
        if (t->bkt[i].n > 0) e->next_cpyb(t->cb, t->bkt[i].src, t->bkt[i].dst, t->bkt[i].n, t->bkt[i].regs);
    }
    t->n_buckets = 0;
}

static inline void emit_t2t_now(DeviceEntry* e, VkCommandBuffer cb, uint32_t dep) {
    VkMemoryBarrier mb = { 46, (const void*)0, 0x1000u, 0x1000u };
    e->next_cmd_pipeline_barrier(cb, 0x1000u, 0x1000u, dep, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
}

static inline void flush_cb_all(DeviceEntry* e, CbTrack* t) {
    if (!t) return;
    flush_copy_buckets(e, t);
    if (t->pending_t2t) {
        emit_t2t_now(e, t->cb, t->pending_dep);
        t->pending_t2t = 0;
    }
    t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
}

static void release_cb_slot(VkCommandBuffer cb) {
    CbTrack* t = get_cb_slot(cb, 0);
    if (!t) return;
    t->pending_t2t = 0; t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0; t->n_buckets = 0;
    __atomic_store_n(&t->cb, (VkCommandBuffer)0, __ATOMIC_RELEASE);
}

static inline int overlaps(VkBuffer b, uint64_t s, uint64_t en, const BufRange* a, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) if (a[i].buf == b && s < a[i].e && en > a[i].s) return 1;
    return 0;
}

#define ACQ_SEM_SLOTS 16
static VkSemaphore g_acq_sems[ACQ_SEM_SLOTS];
static volatile uint32_t g_acq_idx = 0;
static void record_acq_sem(VkSemaphore s) {
    if (!s) return;
    uint32_t i = __atomic_fetch_add(&g_acq_idx, 1, __ATOMIC_RELAXED) & (ACQ_SEM_SLOTS - 1);
    __atomic_store_n(&g_acq_sems[i], s, __ATOMIC_RELEASE);
}
static int consume_acq_sem(VkSemaphore s) {
    if (!s) return 0;
    for (uint32_t i = 0; i < ACQ_SEM_SLOTS; ++i) {
        if (__atomic_load_n(&g_acq_sems[i], __ATOMIC_ACQUIRE) == s) {
            __atomic_store_n(&g_acq_sems[i], (VkSemaphore)0, __ATOMIC_RELEASE);
            return 1;
        }
    }
    return 0;
}

/* --- Fix #9: Permanent Fullscreen Resolution-Switch & Alt-Tab Recovery --- */
#define MAX_SURFACES 16
typedef struct {
    VkSurfaceKHR surface;
    void* hwnd;
} SurfaceSlot;

typedef struct {
    volatile int active;
    int applied;
    int was_fg;
    int seen_fg;
    VkSwapchainKHR swapchain;
    VkSurfaceKHR surface;
    void* hwnd;
    uint32_t w, h, hz;
    uint32_t nat_w, nat_h, nat_hz;
    uint32_t mismatch_since;
    uint32_t last_apply_ms;
    uint32_t last_fg_regain_ms;
    uint32_t lost_fg_since;
    uint32_t auto_recoveries;
    uint16_t dev_name[32];
} FsState;

static SRWLOCK     g_fs_lock = SRWLOCK_INIT;
static SurfaceSlot g_surfaces[MAX_SURFACES];
static FsState     g_fs;
static void*       g_fs_thread = (void*)0;
static volatile int g_fs_stop = 0;
static PFN_UnhandledExceptionFilter g_prev_uef = (PFN_UnhandledExceptionFilter)0;
static volatile int g_uef_installed = 0;

static void wcs_copy32(uint16_t dst[32], const uint16_t src[32]) {
    for (int i = 0; i < 31; ++i) {
        dst[i] = src[i];
        if (src[i] == 0) { dst[31] = 0; return; }
    }
    dst[31] = 0;
}

static void fs_record_surface(VkSurfaceKHR surf, void* hwnd) {
    if (!surf || !hwnd) return;
    AcquireSRWLockExclusive(&g_fs_lock);
    for (int i = 0; i < MAX_SURFACES; ++i) {
        if (g_surfaces[i].surface == surf || g_surfaces[i].surface == 0) {
            g_surfaces[i].surface = surf;
            g_surfaces[i].hwnd = hwnd;
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_fs_lock);
}

static void* fs_lookup_surface_locked(VkSurfaceKHR surf) {
    for (int i = 0; i < MAX_SURFACES; ++i) {
        if (g_surfaces[i].surface == surf) return g_surfaces[i].hwnd;
    }
    return (void*)0;
}

static int fs_find_best_hz(const uint16_t* dev, uint32_t w, uint32_t h, uint32_t pref_hz, uint32_t* out_hz) {
    DEVMODEW_Min dm;
    uint32_t best = 0;
    for (uint32_t idx = 0; idx < 2048u; ++idx) {
        my_memzero(&dm, sizeof(dm));
        dm.dmSize = (uint16_t)sizeof(dm);
        if (!EnumDisplaySettingsW(dev, idx, &dm)) break;
        if (dm.dmBitsPerPel == 32 && dm.dmPelsWidth == w && dm.dmPelsHeight == h) {
            if (dm.dmDisplayFrequency == pref_hz) { *out_hz = pref_hz; return 1; }
            if (dm.dmDisplayFrequency > best) best = dm.dmDisplayFrequency;
        }
    }
    if (best > 0) { *out_hz = best; return 1; }
    return 0;
}

static int fs_get_monitor_dev(void* hwnd, uint16_t dev_out[32], RECT_Min* rc_out) {
    void* mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST_W);
    if (!mon) return 0;
    MONITORINFOEXW_Min mi;
    my_memzero(&mi, sizeof(mi));
    mi.cbSize = (uint32_t)sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return 0;
    wcs_copy32(dev_out, mi.szDevice);
    if (rc_out) *rc_out = mi.rcMonitor;
    return 1;
}

static void fs_apply_mode_locked(int force_promote) {
    const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
    DEVMODEW_Min cur;
    my_memzero(&cur, sizeof(cur));
    cur.dmSize = (uint16_t)sizeof(cur);
    int need_switch = 1;
    if (!force_promote && EnumDisplaySettingsW(dev, ENUM_CURRENT_SETTINGS_W, &cur)) {
        if (cur.dmPelsWidth == g_fs.w && cur.dmPelsHeight == g_fs.h) need_switch = 0;
    }
    if (need_switch) {
        DEVMODEW_Min dm;
        my_memzero(&dm, sizeof(dm));
        dm.dmSize = (uint16_t)sizeof(dm);
        dm.dmFields = DM_BITSPERPEL_W | DM_PELSWIDTH_W | DM_PELSHEIGHT_W | DM_DISPLAYFREQUENCY_W;
        dm.dmBitsPerPel = 32u;
        dm.dmPelsWidth = g_fs.w;
        dm.dmPelsHeight = g_fs.h;
        dm.dmDisplayFrequency = g_fs.hz;
        /* dwFlags=0: non-persistent dynamic mode (does NOT touch registry, does NOT randomly
         * revert under Windows 11 DWM like CDS_FULLSCREEN does; restored to registry native
         * on Alt-Tab out, switch to native/windowed, clean exit, or crash). */
        int32_t r = ChangeDisplaySettingsExW(dev, &dm, (void*)0, 0, (void*)0);
        if (r == 0) {
            g_fs.applied = 1;
            g_fs.last_apply_ms = GetTickCount();
            layer_log("fs_fix: applied dynamic display mode");
        }
    } else {
        g_fs.applied = 1;
    }
    /* Ensure borderless fullscreen window covers the switched display from its top-left origin */
    RECT_Min mon_rc = { 0, 0, (int32_t)g_fs.w, (int32_t)g_fs.h };
    uint16_t tmp_dev[32];
    fs_get_monitor_dev(g_fs.hwnd, tmp_dev, &mon_rc);
    RECT_Min win_rc;
    if (!GetWindowRect(g_fs.hwnd, &win_rc) ||
        win_rc.left != mon_rc.left || win_rc.top != mon_rc.top ||
        (win_rc.right - win_rc.left) != (int32_t)g_fs.w ||
        (win_rc.bottom - win_rc.top) != (int32_t)g_fs.h) {
        SetWindowPos(g_fs.hwnd, (void*)0, mon_rc.left, mon_rc.top,
                     (int32_t)g_fs.w, (int32_t)g_fs.h, SWP_NOZORDER_W | SWP_NOACTIVATE_W | SWP_ASYNCWINDOWPOS_W);
    }
}

static void fs_restore_desktop_locked(void) {
    if (!g_fs.applied && !g_fs.active) return;
    const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
    DEVMODEW_Min cur;
    my_memzero(&cur, sizeof(cur));
    cur.dmSize = (uint16_t)sizeof(cur);
    int need_restore = 1;
    if (g_fs.nat_w > 0 && EnumDisplaySettingsW(dev, ENUM_CURRENT_SETTINGS_W, &cur)) {
        if (cur.dmPelsWidth == g_fs.nat_w && cur.dmPelsHeight == g_fs.nat_h) need_restore = 0;
    }
    if (need_restore) {
        ChangeDisplaySettingsExW(dev, (DEVMODEW_Min*)0, (void*)0, 0, (void*)0);
        layer_log("fs_fix: restored native desktop display mode");
    }
    g_fs.applied = 0;
}

static int32_t fs_unhandled_exception(void* ep) {
    if (g_fs.applied || g_fs.active) {
        const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
        ChangeDisplaySettingsExW(dev, (DEVMODEW_Min*)0, (void*)0, 0, (void*)0);
        g_fs.applied = 0;
    }
    return g_prev_uef ? g_prev_uef(ep) : 0;
}

static void fs_ensure_crash_guard(void) {
    int exp = 0;
    if (__atomic_compare_exchange_n(&g_uef_installed, &exp, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        g_prev_uef = SetUnhandledExceptionFilter(fs_unhandled_exception);
    }
}

static int wcs_eq_ascii(const uint16_t* w, const char* a) {
    while (*w && *a) {
        if (*w != (uint16_t)(unsigned char)*a) return 0;
        w++; a++;
    }
    return (*w == 0 && *a == 0);
}

static int fs_is_transient_overlay(void* fg_hwnd) {
    if (!fg_hwnd) return 1;
    uint32_t fg_pid = 0;
    GetWindowThreadProcessId(fg_hwnd, &fg_pid);
    if (fg_pid == GetCurrentProcessId()) return 1;

    uint16_t cls[64];
    my_memzero(cls, sizeof(cls));
    if (GetClassNameW(fg_hwnd, cls, 64) > 0) {
        /* Ignore Windows 10/11 volume/brightness flyout OSD, taskbar, notifications, Game Bar */
        if (wcs_eq_ascii(cls, "NativeHWNDHost") ||
            wcs_eq_ascii(cls, "Shell_TrayWnd") ||
            wcs_eq_ascii(cls, "Shell_SecondaryTrayWnd") ||
            wcs_eq_ascii(cls, "NotifyIconOverflowWindow") ||
            wcs_eq_ascii(cls, "TopLevelWindowForOverflowXamlIsland") ||
            wcs_eq_ascii(cls, "XamlExplorerHostIslandWindow") ||
            wcs_eq_ascii(cls, "Windows.UI.Core.CoreWindow") ||
            wcs_eq_ascii(cls, "ApplicationFrameWindow")) {
            return 1;
        }
    }
    return 0;
}

static uint32_t fs_watch_thread(void* param) {
    (void)param;
    while (!__atomic_load_n(&g_fs_stop, __ATOMIC_ACQUIRE)) {
        Sleep(100u);
        if (__atomic_load_n(&g_fs_stop, __ATOMIC_ACQUIRE)) break;
        if (!__atomic_load_n(&g_fs.active, __ATOMIC_ACQUIRE)) continue;

        AcquireSRWLockExclusive(&g_fs_lock);
        if (!g_fs.active || !g_fs.hwnd) {
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }
        void* fg_hwnd = GetForegroundWindow();
        int iconic = IsIconic(g_fs.hwnd);
        int fg = (!iconic && fg_hwnd == g_fs.hwnd);
        uint32_t now = GetTickCount();

        if (!fg) {
            /* If not minimized and foreground is NULL, same process, or Windows volume/OSD flyout,
             * stay in fullscreen mode so pressing Volume Up/Down NEVER flashes black! */
            if (!iconic && fs_is_transient_overlay(fg_hwnd)) {
                g_fs.lost_fg_since = 0;
                ReleaseSRWLockExclusive(&g_fs_lock);
                continue;
            }
            if (g_fs.was_fg) {
                uint32_t wait_ms = iconic ? 150u : 500u;
                if (g_fs.lost_fg_since == 0) {
                    g_fs.lost_fg_since = now ? now : 1u;
                } else if ((uint32_t)(now - g_fs.lost_fg_since) >= wait_ms) {
                    g_fs.was_fg = 0;
                    g_fs.lost_fg_since = 0;
                    g_fs.mismatch_since = 0;
                    fs_restore_desktop_locked();
                }
            }
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }

        g_fs.lost_fg_since = 0;

        /* Foreground: verify window did not switch to windowed mode */
        uint32_t style = (uint32_t)GetWindowLongW(g_fs.hwnd, GWL_STYLE_W);
        if ((style & (WS_CAPTION_W | WS_THICKFRAME_W)) != 0) {
            fs_restore_desktop_locked();
            __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
            g_fs.swapchain = 0;
            layer_log("fs_fix: disarmed (window gained caption/border)");
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }

        if (!g_fs.was_fg) {
            /* Real focus regain (Alt-Tab back in): only switch if display mode actually differs */
            g_fs.was_fg = 1;
            g_fs.seen_fg = 1;
            g_fs.last_fg_regain_ms = now ? now : 1u;
            g_fs.mismatch_since = 0;
            g_fs.auto_recoveries = 0;
            fs_apply_mode_locked(0);
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }

        /* Single-shot recovery if OS display unexpectedly reverted while foreground (never loops) */
        if (g_fs.auto_recoveries < 1u) {
            const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
            DEVMODEW_Min cur;
            my_memzero(&cur, sizeof(cur));
            cur.dmSize = (uint16_t)sizeof(cur);
            if (EnumDisplaySettingsW(dev, ENUM_CURRENT_SETTINGS_W, &cur)) {
                if (cur.dmPelsWidth != g_fs.w || cur.dmPelsHeight != g_fs.h) {
                    if (g_fs.mismatch_since == 0) {
                        g_fs.mismatch_since = now ? now : 1u;
                    } else if ((uint32_t)(now - g_fs.mismatch_since) >= 350u &&
                               (g_fs.last_apply_ms == 0 || (uint32_t)(now - g_fs.last_apply_ms) >= 1500u)) {
                        g_fs.mismatch_since = 0;
                        g_fs.auto_recoveries++;
                        fs_apply_mode_locked(0);
                    }
                } else {
                    g_fs.mismatch_since = 0;
                }
            }
        }
        ReleaseSRWLockExclusive(&g_fs_lock);
    }
    return 0;
}

static void fs_ensure_watcher_locked(void) {
    if (g_fs_thread) return;
    __atomic_store_n(&g_fs_stop, 0, __ATOMIC_RELEASE);
    g_fs_thread = CreateThread((void*)0, 0, fs_watch_thread, (void*)0, 0, (uint32_t*)0);
}

static void fs_on_swapchain_created(VkSwapchainKHR sc, VkSurfaceKHR surf, uint32_t w, uint32_t h) {
    AcquireSRWLockExclusive(&g_fs_lock);
    void* hwnd = fs_lookup_surface_locked(surf);
    if (!hwnd) { ReleaseSRWLockExclusive(&g_fs_lock); return; }

    uint16_t dev[32];
    my_memzero(dev, sizeof(dev));
    RECT_Min mon_rc = { 0, 0, 0, 0 };
    if (!fs_get_monitor_dev(hwnd, dev, &mon_rc)) { ReleaseSRWLockExclusive(&g_fs_lock); return; }

    DEVMODEW_Min reg;
    my_memzero(&reg, sizeof(reg));
    reg.dmSize = (uint16_t)sizeof(reg);
    if (!EnumDisplaySettingsW(dev, ENUM_REGISTRY_SETTINGS_W, &reg) || reg.dmPelsWidth == 0) {
        ReleaseSRWLockExclusive(&g_fs_lock);
        return;
    }

    uint32_t style = (uint32_t)GetWindowLongW(hwnd, GWL_STYLE_W);
    int is_borderless_style = ((style & (WS_CAPTION_W | WS_THICKFRAME_W)) == 0);
    int is_sub_native = ((w < reg.dmPelsWidth || h < reg.dmPelsHeight) &&
                         w <= reg.dmPelsWidth && h <= reg.dmPelsHeight &&
                         w >= 640u && h >= 480u);
    int fg = (GetForegroundWindow() == hwnd && !IsIconic(hwnd));
    uint32_t now = GetTickCount();
    uint32_t best_hz = 0;

    if (is_borderless_style && is_sub_native && fs_find_best_hz(dev, w, h, reg.dmDisplayFrequency, &best_hz)) {
        int res_changed = (!g_fs.active || g_fs.w != w || g_fs.h != h);
        wcs_copy32(g_fs.dev_name, dev);
        g_fs.swapchain = sc;
        g_fs.surface = surf;
        g_fs.hwnd = hwnd;
        g_fs.w = w;
        g_fs.h = h;
        g_fs.hz = best_hz;
        g_fs.nat_w = reg.dmPelsWidth;
        g_fs.nat_h = reg.dmPelsHeight;
        g_fs.nat_hz = reg.dmDisplayFrequency;
        g_fs.mismatch_since = 0;
        g_fs.auto_recoveries = 0;
        g_fs.was_fg = fg;
        if (fg) g_fs.seen_fg = 1;
        __atomic_store_n(&g_fs.active, 1, __ATOMIC_RELEASE);
        fs_ensure_crash_guard();
        fs_ensure_watcher_locked();
        layer_log("fs_fix: armed for sub-native fullscreen swapchain");
        /* Promote BeamNG's temporary CDS_FULLSCREEN mode to stable non-persistent dynamic mode */
        if (fg) fs_apply_mode_locked(res_changed || !g_fs.applied);
    } else if (g_fs.active && is_borderless_style &&
               w == reg.dmPelsWidth && h == reg.dmPelsHeight &&
               (!fg || !g_fs.was_fg || (g_fs.last_fg_regain_ms != 0 && (uint32_t)(now - g_fs.last_fg_regain_ms) < 4000u))) {
        /* Swapchain rebuilt at native desktop res while Alt-Tabbed out (or right during Alt-Tab return):
         * keep armed at the user's chosen sub-native fullscreen target! */
        g_fs.swapchain = sc;
        g_fs.surface = surf;
        g_fs.hwnd = hwnd;
        if (fg) {
            g_fs.was_fg = 1;
            g_fs.seen_fg = 1;
            g_fs.mismatch_since = 0;
            g_fs.auto_recoveries = 0;
            layer_log("fs_fix: focus-regain native swapchain -> restoring target fullscreen mode");
            fs_apply_mode_locked(1);
        } else {
            g_fs.was_fg = 0;
            layer_log("fs_fix: background native swapchain (kept armed for Alt-Tab return)");
        }
    } else {
        if (g_fs.active || g_fs.applied) {
            fs_restore_desktop_locked();
            __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
            g_fs.swapchain = 0;
            layer_log("fs_fix: disarmed (native/windowed swapchain)");
            if (is_borderless_style && w == reg.dmPelsWidth && h == reg.dmPelsHeight) {
                RECT_Min nrc = { 0, 0, (int32_t)w, (int32_t)h };
                uint16_t tmp_dev[32];
                fs_get_monitor_dev(hwnd, tmp_dev, &nrc);
                SetWindowPos(hwnd, (void*)0, nrc.left, nrc.top,
                             (int32_t)w, (int32_t)h, SWP_NOZORDER_W | SWP_NOACTIVATE_W | SWP_ASYNCWINDOWPOS_W);
            }
        }
    }
    ReleaseSRWLockExclusive(&g_fs_lock);
}

static void fs_shutdown_cleanup(int from_dll_detach) {
    __atomic_store_n(&g_fs_stop, 1, __ATOMIC_RELEASE);
    void* th = (void*)0;
    AcquireSRWLockExclusive(&g_fs_lock);
    th = g_fs_thread;
    g_fs_thread = (void*)0;
    if (g_fs.active || g_fs.applied) {
        fs_restore_desktop_locked();
        __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
        g_fs.swapchain = 0;
    }
    ReleaseSRWLockExclusive(&g_fs_lock);
    if (th) {
        if (!from_dll_detach) WaitForSingleObject(th, 250u);
        CloseHandle(th);
    }
}

static VkLayerInstanceCreateInfo* find_instance_link_info(const void* pCreateInfo) {
    const VkBaseInStructure* cur = ((const VkBaseInStructure*)pCreateInfo)->pNext;
    while (cur) {
        if (cur->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO) {
            VkLayerInstanceCreateInfo* info = (VkLayerInstanceCreateInfo*)cur;
            if (info->function == VK_LAYER_LINK_INFO) return info;
        }
        cur = cur->pNext;
    }
    return (VkLayerInstanceCreateInfo*)0;
}

static VkLayerDeviceCreateInfo* find_device_link_info(const void* pCreateInfo) {
    const VkBaseInStructure* cur = ((const VkBaseInStructure*)pCreateInfo)->pNext;
    while (cur) {
        if (cur->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO) {
            VkLayerDeviceCreateInfo* info = (VkLayerDeviceCreateInfo*)cur;
            if (info->function == VK_LAYER_LINK_INFO) return info;
        }
        cur = cur->pNext;
    }
    return (VkLayerDeviceCreateInfo*)0;
}

VK_LAYER_EXPORT PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char* pName);
VK_LAYER_EXPORT PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char* pName);

static VkResult my_vkCreateInstance(const void* pCreateInfo, const void* pAllocator, VkInstance* pInstance) {
    init_config();
    VkLayerInstanceCreateInfo* chain = find_instance_link_info(pCreateInfo);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr fpGipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    chain->u.pLayerInfo = chain->u.pLayerInfo->pNext;
    PFN_vkCreateInstance fpCreateInstance = (PFN_vkCreateInstance)fpGipa((VkInstance)0, "vkCreateInstance");
    if (!fpCreateInstance) return VK_ERROR_INITIALIZATION_FAILED;

    VkInstanceCreateInfo mod_ici;
    VkApplicationInfo mod_app;
    const void* use_ici = pCreateInfo;
    if (g_async_submit && pCreateInfo) {
        const VkInstanceCreateInfo* orig = (const VkInstanceCreateInfo*)pCreateInfo;
        if (orig->pApplicationInfo && orig->pApplicationInfo->pApplicationName &&
            my_stricmp(orig->pApplicationInfo->pApplicationName, "BeamNG") == 0) {
            mod_ici = *orig; mod_app = *orig->pApplicationInfo;
            mod_app.pApplicationName = "BeamNG_Async";
            mod_ici.pApplicationInfo = &mod_app;
            use_ici = &mod_ici;
            layer_log("vkCreateInstance: async-submit enabled (BeamNG -> BeamNG_Async)");
        }
    }

    VkResult res = fpCreateInstance(use_ici, pAllocator, pInstance);
    if (res == VK_SUCCESS && pInstance && *pInstance) {
        void* key = get_dispatch_key(*pInstance);
        AcquireSRWLockExclusive(&g_table_lock);
        for (int i = 0; i < MAX_SLOTS; ++i) {
            if (g_instances[i].key == (void*)0 || g_instances[i].key == key) {
                g_instances[i].key = key;
                g_instances[i].instance = *pInstance;
                g_instances[i].next_gipa = fpGipa;
                g_instances[i].next_destroy_instance = (PFN_vkDestroyInstance)fpGipa(*pInstance, "vkDestroyInstance");
                g_instances[i].next_enum_dev_ext = (PFN_vkEnumerateDeviceExtensionProperties)fpGipa(*pInstance, "vkEnumerateDeviceExtensionProperties");
                g_instances[i].next_get_fmt_props = (PFN_vkGetPhysicalDeviceFormatProperties)fpGipa(*pInstance, "vkGetPhysicalDeviceFormatProperties");
                g_instances[i].next_get_fmt_props2 = (PFN_vkGetPhysicalDeviceFormatProperties2)fpGipa(*pInstance, "vkGetPhysicalDeviceFormatProperties2");
                if (!g_instances[i].next_get_fmt_props2) {
                    g_instances[i].next_get_fmt_props2 = (PFN_vkGetPhysicalDeviceFormatProperties2)fpGipa(*pInstance, "vkGetPhysicalDeviceFormatProperties2KHR");
                }
                g_instances[i].next_create_win32_surface = (PFN_vkCreateWin32SurfaceKHR)fpGipa(*pInstance, "vkCreateWin32SurfaceKHR");
                g_instances[i].next_destroy_surface = (PFN_vkDestroySurfaceKHR)fpGipa(*pInstance, "vkDestroySurfaceKHR");
                break;
            }
        }
        ReleaseSRWLockExclusive(&g_table_lock);
    }
    return res;
}

static int is_blocked_diag_ext(const char* name) {
    if (!g_no_diag || !name) return 0;
    return my_strcmp(name, "VK_NV_device_diagnostic_checkpoints") == 0 ||
           my_strcmp(name, "VK_EXT_device_address_binding_report") == 0;
}

static VkResult my_vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice,
                                                       const char* pLayerName,
                                                       uint32_t* pPropertyCount,
                                                       VkExtensionProperties* pProperties) {
    init_config();
    InstanceEntry* inst = physicalDevice ? find_instance(get_dispatch_key(physicalDevice)) : (InstanceEntry*)0;
    if (!inst || !inst->next_enum_dev_ext) return VK_ERROR_INITIALIZATION_FAILED;
    if (!g_no_diag || pLayerName != (const char*)0) {
        return inst->next_enum_dev_ext(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }
    uint32_t total = 0;
    VkResult r = inst->next_enum_dev_ext(physicalDevice, pLayerName, &total, (VkExtensionProperties*)0);
    if (r != VK_SUCCESS || total == 0 || total > 512) {
        return inst->next_enum_dev_ext(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }
    static VkExtensionProperties tmp[512];
    AcquireSRWLockExclusive(&g_table_lock);
    r = inst->next_enum_dev_ext(physicalDevice, pLayerName, &total, tmp);
    if (r != VK_SUCCESS) { ReleaseSRWLockExclusive(&g_table_lock); return r; }
    uint32_t kept = 0;
    for (uint32_t i = 0; i < total; ++i) if (!is_blocked_diag_ext(tmp[i].extensionName)) kept++;
    if (!pProperties) { *pPropertyCount = kept; ReleaseSRWLockExclusive(&g_table_lock); return VK_SUCCESS; }
    uint32_t cap = *pPropertyCount, out = 0;
    for (uint32_t i = 0; i < total && out < cap; ++i) {
        if (!is_blocked_diag_ext(tmp[i].extensionName)) pProperties[out++] = tmp[i];
    }
    ReleaseSRWLockExclusive(&g_table_lock);
    *pPropertyCount = out;
    return (out < kept) ? 5 : VK_SUCCESS;
}

static void my_vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice physicalDevice, int32_t format,
                                                   VkFormatProperties* pFormatProperties) {
    init_config();
    InstanceEntry* inst = physicalDevice ? find_instance(get_dispatch_key(physicalDevice)) : (InstanceEntry*)0;
    if (!inst || !inst->next_get_fmt_props) return;
    inst->next_get_fmt_props(physicalDevice, format, pFormatProperties);
    if (g_no_bloom && format == 122 && pFormatProperties) {
        pFormatProperties->linearTilingFeatures &= ~0x02u;
        pFormatProperties->optimalTilingFeatures &= ~0x02u;
    }
}

static void my_vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice physicalDevice, int32_t format,
                                                    VkFormatProperties2* pFormatProperties) {
    init_config();
    InstanceEntry* inst = physicalDevice ? find_instance(get_dispatch_key(physicalDevice)) : (InstanceEntry*)0;
    if (!inst || !inst->next_get_fmt_props2) return;
    inst->next_get_fmt_props2(physicalDevice, format, pFormatProperties);
    if (g_no_bloom && format == 122 && pFormatProperties) {
        pFormatProperties->formatProperties.linearTilingFeatures &= ~0x02u;
        pFormatProperties->formatProperties.optimalTilingFeatures &= ~0x02u;
    }
}

static VkResult my_vkCreateWin32SurfaceKHR(VkInstance instance,
                                           const VkWin32SurfaceCreateInfoKHR* pCreateInfo,
                                           const void* pAllocator,
                                           VkSurfaceKHR* pSurface) {
    InstanceEntry* inst = instance ? find_instance(get_dispatch_key(instance)) : (InstanceEntry*)0;
    if (!inst) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkCreateWin32SurfaceKHR next_fn = inst->next_create_win32_surface;
    if (!next_fn && inst->next_gipa) next_fn = (PFN_vkCreateWin32SurfaceKHR)inst->next_gipa(instance, "vkCreateWin32SurfaceKHR");
    if (!next_fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = next_fn(instance, pCreateInfo, pAllocator, pSurface);
    if (r == VK_SUCCESS && g_fix_fs_res && pCreateInfo && pSurface && *pSurface && pCreateInfo->hwnd) {
        fs_record_surface(*pSurface, pCreateInfo->hwnd);
    }
    return r;
}

static void my_vkDestroySurfaceKHR(VkInstance instance, VkSurfaceKHR surface, const void* pAllocator) {
    InstanceEntry* inst = instance ? find_instance(get_dispatch_key(instance)) : (InstanceEntry*)0;
    if (g_fix_fs_res && surface) {
        AcquireSRWLockExclusive(&g_fs_lock);
        if (g_fs.surface == surface && (g_fs.active || g_fs.applied)) {
            fs_restore_desktop_locked();
            __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
            g_fs.swapchain = 0;
            g_fs.surface = 0;
        }
        for (int i = 0; i < MAX_SURFACES; ++i) {
            if (g_surfaces[i].surface == surface) {
                g_surfaces[i].surface = 0;
                g_surfaces[i].hwnd = (void*)0;
            }
        }
        ReleaseSRWLockExclusive(&g_fs_lock);
    }
    if (!inst) return;
    PFN_vkDestroySurfaceKHR next_fn = inst->next_destroy_surface;
    if (!next_fn && inst->next_gipa) next_fn = (PFN_vkDestroySurfaceKHR)inst->next_gipa(instance, "vkDestroySurfaceKHR");
    if (next_fn) next_fn(instance, surface, pAllocator);
}

static void my_vkDestroyInstance(VkInstance instance, const void* pAllocator) {
    if (!instance) return;
    if (g_fix_fs_res) fs_shutdown_cleanup(0);
    void* key = get_dispatch_key(instance);
    PFN_vkDestroyInstance next_fn = (PFN_vkDestroyInstance)0;
    AcquireSRWLockExclusive(&g_table_lock);
    for (int i = 0; i < MAX_SLOTS; ++i) {
        if (g_instances[i].key == key) {
            next_fn = g_instances[i].next_destroy_instance;
            my_memzero(&g_instances[i], sizeof(g_instances[i]));
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_table_lock);
    if (next_fn) next_fn(instance, pAllocator);
}

static VkResult my_vkCreateDevice(VkPhysicalDevice physicalDevice, const void* pCreateInfo,
                                  const void* pAllocator, VkDevice* pDevice) {
    init_config();
    VkLayerDeviceCreateInfo* chain = find_device_link_info(pCreateInfo);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr fpGipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr   fpGdpa = chain->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    chain->u.pLayerInfo = chain->u.pLayerInfo->pNext;

    InstanceEntry* inst = physicalDevice ? find_instance(get_dispatch_key(physicalDevice)) : (InstanceEntry*)0;
    VkInstance vkInst = inst ? inst->instance : (VkInstance)0;

    PFN_vkCreateDevice fpCreateDevice = (PFN_vkCreateDevice)fpGipa(vkInst, "vkCreateDevice");
    if (!fpCreateDevice) fpCreateDevice = (PFN_vkCreateDevice)fpGipa((VkInstance)0, "vkCreateDevice");
    if (!fpCreateDevice) return VK_ERROR_INITIALIZATION_FAILED;

    VkResult res = fpCreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
    if (res == VK_SUCCESS && pDevice && *pDevice) {
        VkDevice dev = *pDevice;
        void* key = get_dispatch_key(dev);
        AcquireSRWLockExclusive(&g_table_lock);
        for (int i = 0; i < MAX_SLOTS; ++i) {
            if (g_devices[i].key == (void*)0 || g_devices[i].key == key) {
                DeviceEntry* e = &g_devices[i];
                my_memzero(e, sizeof(*e));
                e->key = key; e->device = dev; e->next_gdpa = fpGdpa;
                e->next_destroy_device               = (PFN_vkDestroyDevice)fpGdpa(dev, "vkDestroyDevice");
                e->next_create_graphics_pipelines    = (PFN_vkCreateGraphicsPipelines)fpGdpa(dev, "vkCreateGraphicsPipelines");
                e->next_create_compute_pipelines     = (PFN_vkCreateComputePipelines)fpGdpa(dev, "vkCreateComputePipelines");
                e->next_create_pipeline_cache        = (PFN_vkCreatePipelineCache)fpGdpa(dev, "vkCreatePipelineCache");
                e->next_destroy_pipeline_cache       = (PFN_vkDestroyPipelineCache)fpGdpa(dev, "vkDestroyPipelineCache");
                e->next_merge_pipeline_caches        = (PFN_vkMergePipelineCaches)fpGdpa(dev, "vkMergePipelineCaches");
                e->next_get_pipeline_cache_data      = (PFN_vkGetPipelineCacheData)fpGdpa(dev, "vkGetPipelineCacheData");
                e->next_create_descriptor_set_layout = (PFN_vkCreateDescriptorSetLayout)fpGdpa(dev, "vkCreateDescriptorSetLayout");
                e->next_create_descriptor_pool       = (PFN_vkCreateDescriptorPool)fpGdpa(dev, "vkCreateDescriptorPool");
                e->next_update_descriptor_sets       = (PFN_vkUpdateDescriptorSets)fpGdpa(dev, "vkUpdateDescriptorSets");
                e->next_cmd_pipeline_barrier         = (PFN_vkCmdPipelineBarrier)fpGdpa(dev, "vkCmdPipelineBarrier");
                e->next_cmd_pipeline_barrier2        = (PFN_vkCmdPipelineBarrier2)fpGdpa(dev, "vkCmdPipelineBarrier2");
                if (!e->next_cmd_pipeline_barrier2) {
                    e->next_cmd_pipeline_barrier2    = (PFN_vkCmdPipelineBarrier2)fpGdpa(dev, "vkCmdPipelineBarrier2KHR");
                }
                e->next_bcb      = (PFN_vkBeginCommandBuffer)fpGdpa(dev, "vkBeginCommandBuffer");
                e->next_ecb      = (PFN_vkEndCommandBuffer)fpGdpa(dev, "vkEndCommandBuffer");
                e->next_rcb      = (PFN_vkResetCommandBuffer)fpGdpa(dev, "vkResetCommandBuffer");
                e->next_cpyb     = (PFN_vkCmdCopyBuffer)fpGdpa(dev, "vkCmdCopyBuffer");
                e->next_fillb    = (PFN_vkCmdFillBuffer)fpGdpa(dev, "vkCmdFillBuffer");
                e->next_updb     = (PFN_vkCmdUpdateBuffer)fpGdpa(dev, "vkCmdUpdateBuffer");
                e->next_b2i      = (PFN_vkCmdCopyBufferToImage)fpGdpa(dev, "vkCmdCopyBufferToImage");
                e->next_i2b      = (PFN_vkCmdCopyImageToBuffer)fpGdpa(dev, "vkCmdCopyImageToBuffer");
                e->next_cimg     = (PFN_vkCmdCopyImage)fpGdpa(dev, "vkCmdCopyImage");
                e->next_blit     = (PFN_vkCmdBlitImage)fpGdpa(dev, "vkCmdBlitImage");
                e->next_clrc     = (PFN_vkCmdClearColorImage)fpGdpa(dev, "vkCmdClearColorImage");
                e->next_clrds    = (PFN_vkCmdClearDepthStencilImage)fpGdpa(dev, "vkCmdClearDepthStencilImage");
                e->next_brp      = (PFN_vkCmdBeginRenderPass)fpGdpa(dev, "vkCmdBeginRenderPass");
                e->next_disp     = (PFN_vkCmdDispatch)fpGdpa(dev, "vkCmdDispatch");
                e->next_dispi    = (PFN_vkCmdDispatchIndirect)fpGdpa(dev, "vkCmdDispatchIndirect");
                e->next_draw     = (PFN_vkCmdDraw)fpGdpa(dev, "vkCmdDraw");
                e->next_drawi    = (PFN_vkCmdDrawIndexed)fpGdpa(dev, "vkCmdDrawIndexed");
                e->next_drawind  = (PFN_vkCmdDrawIndirect)fpGdpa(dev, "vkCmdDrawIndirect");
                e->next_drawiind = (PFN_vkCmdDrawIndexedIndirect)fpGdpa(dev, "vkCmdDrawIndexedIndirect");
                e->next_exec     = (PFN_vkCmdExecuteCommands)fpGdpa(dev, "vkCmdExecuteCommands");
                e->next_acq      = (PFN_vkAcquireNextImageKHR)fpGdpa(dev, "vkAcquireNextImageKHR");
                e->next_qsub     = (PFN_vkQueueSubmit)fpGdpa(dev, "vkQueueSubmit");
                e->next_create_swapchain  = (PFN_vkCreateSwapchainKHR)fpGdpa(dev, "vkCreateSwapchainKHR");
                e->next_destroy_swapchain = (PFN_vkDestroySwapchainKHR)fpGdpa(dev, "vkDestroySwapchainKHR");
                InitializeSRWLock(&e->pcache_lock);
                __atomic_store_n(&g_primary_dev, e, __ATOMIC_RELEASE);
                break;
            }
        }
        ReleaseSRWLockExclusive(&g_table_lock);
        layer_log("vkCreateDevice OK (v6.1.1: bindless16k+fsr3+async+nodiag+baropt+copybatch+t2t+waitstage+fsres)");
    }
    return res;
}

static void my_vkDestroyDevice(VkDevice device, const void* pAllocator) {
    if (!device) return;
    if (g_fix_fs_res) fs_shutdown_cleanup(0);
    void* key = get_dispatch_key(device);
    PFN_vkDestroyDevice next_fn = (PFN_vkDestroyDevice)0;
    AcquireSRWLockExclusive(&g_table_lock);
    for (int i = 0; i < MAX_SLOTS; ++i) {
        if (g_devices[i].key == key) {
            if (__atomic_load_n(&g_primary_dev, __ATOMIC_RELAXED) == &g_devices[i]) {
                __atomic_store_n(&g_primary_dev, (DeviceEntry*)0, __ATOMIC_RELEASE);
            }
            next_fn = g_devices[i].next_destroy_device;
            my_memzero(&g_devices[i], sizeof(g_devices[i]));
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_table_lock);
    if (next_fn) next_fn(device, pAllocator);
}

/* --- Fix #1: Pipeline Cache Synchronization / Skip --- */
static VkResult my_vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache pipelineCache,
                                             uint32_t createInfoCount, const void* pCreateInfos,
                                             const void* pAllocator, VkPipeline* pPipelines) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_graphics_pipelines) return VK_ERROR_INITIALIZATION_FAILED;
    if (g_mode == 2 || pipelineCache == VK_NULL_HANDLE)
        return e->next_create_graphics_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    if (g_mode == 1) {
        AcquireSRWLockExclusive(&e->pcache_lock);
        VkResult r = e->next_create_graphics_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
        ReleaseSRWLockExclusive(&e->pcache_lock);
        return r;
    }
    AcquireSRWLockShared(&e->pcache_lock);
    VkResult r = e->next_create_graphics_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    ReleaseSRWLockShared(&e->pcache_lock);
    return r;
}

static VkResult my_vkCreateComputePipelines(VkDevice device, VkPipelineCache pipelineCache,
                                            uint32_t createInfoCount, const void* pCreateInfos,
                                            const void* pAllocator, VkPipeline* pPipelines) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_compute_pipelines) return VK_ERROR_INITIALIZATION_FAILED;
    if (g_mode == 2 || pipelineCache == VK_NULL_HANDLE)
        return e->next_create_compute_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    if (g_mode == 1) {
        AcquireSRWLockExclusive(&e->pcache_lock);
        VkResult r = e->next_create_compute_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
        ReleaseSRWLockExclusive(&e->pcache_lock);
        return r;
    }
    AcquireSRWLockShared(&e->pcache_lock);
    VkResult r = e->next_create_compute_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    ReleaseSRWLockShared(&e->pcache_lock);
    return r;
}

static VkResult my_vkCreatePipelineCache(VkDevice device, const void* pCreateInfo,
                                         const void* pAllocator, VkPipelineCache* pPipelineCache) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_pipeline_cache) return VK_ERROR_INITIALIZATION_FAILED;
    AcquireSRWLockExclusive(&e->pcache_lock);
    VkResult r = e->next_create_pipeline_cache(device, pCreateInfo, pAllocator, pPipelineCache);
    ReleaseSRWLockExclusive(&e->pcache_lock);
    return r;
}

static void my_vkDestroyPipelineCache(VkDevice device, VkPipelineCache pipelineCache, const void* pAllocator) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_destroy_pipeline_cache) return;
    AcquireSRWLockExclusive(&e->pcache_lock);
    e->next_destroy_pipeline_cache(device, pipelineCache, pAllocator);
    ReleaseSRWLockExclusive(&e->pcache_lock);
}

static VkResult my_vkMergePipelineCaches(VkDevice device, VkPipelineCache dstCache,
                                         uint32_t srcCacheCount, const VkPipelineCache* pSrcCaches) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_merge_pipeline_caches) return VK_ERROR_INITIALIZATION_FAILED;
    if (g_mode == 2) return VK_SUCCESS;
    AcquireSRWLockExclusive(&e->pcache_lock);
    VkResult r = e->next_merge_pipeline_caches(device, dstCache, srcCacheCount, pSrcCaches);
    ReleaseSRWLockExclusive(&e->pcache_lock);
    return r;
}

static VkResult my_vkGetPipelineCacheData(VkDevice device, VkPipelineCache pipelineCache,
                                          size_t* pDataSize, void* pData) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_get_pipeline_cache_data) return VK_ERROR_INITIALIZATION_FAILED;
    if (g_mode == 2) { if (pDataSize) *pDataSize = 0; return VK_SUCCESS; }
    AcquireSRWLockExclusive(&e->pcache_lock);
    VkResult r = e->next_get_pipeline_cache_data(device, pipelineCache, pDataSize, pData);
    ReleaseSRWLockExclusive(&e->pcache_lock);
    return r;
}

/* --- Fix #2 & #3: Bindless 16k Cap + FSR 3.1.4 Descriptor Pool Cap --- */
static VkResult my_vkCreateDescriptorSetLayout(VkDevice device,
                                               const VkDescriptorSetLayoutCreateInfo* pCreateInfo,
                                               const void* pAllocator,
                                               VkDescriptorSetLayout* pSetLayout) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_descriptor_set_layout) return VK_ERROR_INITIALIZATION_FAILED;
    if (pCreateInfo && pCreateInfo->pBindings && pCreateInfo->bindingCount > 0 && pCreateInfo->bindingCount <= 64) {
        int needs_cap = 0;
        for (uint32_t i = 0; i < pCreateInfo->bindingCount; ++i) {
            if (pCreateInfo->pBindings[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE &&
                pCreateInfo->pBindings[i].descriptorCount > INTEL_BINDLESS_IMG_CAP) { needs_cap = 1; break; }
        }
        if (needs_cap) {
            VkDescriptorSetLayoutBinding mod_b[64];
            for (uint32_t i = 0; i < pCreateInfo->bindingCount; ++i) {
                mod_b[i] = pCreateInfo->pBindings[i];
                if (mod_b[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE &&
                    mod_b[i].descriptorCount > INTEL_BINDLESS_IMG_CAP) mod_b[i].descriptorCount = INTEL_BINDLESS_IMG_CAP;
            }
            VkDescriptorSetLayoutCreateInfo mod_ci = *pCreateInfo; mod_ci.pBindings = mod_b;
            return e->next_create_descriptor_set_layout(device, &mod_ci, pAllocator, pSetLayout);
        }
    }
    return e->next_create_descriptor_set_layout(device, pCreateInfo, pAllocator, pSetLayout);
}

static VkResult try_create_scaled_pool(DeviceEntry* e, VkDevice device, const VkDescriptorPoolCreateInfo* orig,
                                       uint32_t newMaxSets, const void* pAllocator, VkDescriptorPool* pDescriptorPool) {
    VkDescriptorPoolSize scaled[32];
    uint32_t cnt = orig->poolSizeCount;
    if (cnt > 32) return VK_ERROR_FRAGMENTATION;
    uint32_t origMax = orig->maxSets ? orig->maxSets : 1;
    for (uint32_t i = 0; i < cnt; ++i) {
        scaled[i].type = orig->pPoolSizes[i].type;
        uint64_t per = ((uint64_t)orig->pPoolSizes[i].descriptorCount * (uint64_t)newMaxSets + (uint64_t)(origMax - 1)) / (uint64_t)origMax;
        if (per == 0 && orig->pPoolSizes[i].descriptorCount > 0) per = 1;
        scaled[i].descriptorCount = (uint32_t)per;
    }
    VkDescriptorPoolCreateInfo ci = *orig; ci.maxSets = newMaxSets; ci.pPoolSizes = scaled;
    return e->next_create_descriptor_pool(device, &ci, pAllocator, pDescriptorPool);
}

static VkResult try_create_capped_pool(DeviceEntry* e, VkDevice device, const VkDescriptorPoolCreateInfo* orig,
                                       uint32_t maxPerEntry, const void* pAllocator, VkDescriptorPool* pDescriptorPool) {
    VkDescriptorPoolSize capped[32];
    uint32_t cnt = orig->poolSizeCount;
    if (cnt > 32) return VK_ERROR_OUT_OF_HOST_MEMORY;
    for (uint32_t i = 0; i < cnt; ++i) {
        capped[i].type = orig->pPoolSizes[i].type;
        capped[i].descriptorCount = orig->pPoolSizes[i].descriptorCount > maxPerEntry ? maxPerEntry : orig->pPoolSizes[i].descriptorCount;
    }
    VkDescriptorPoolCreateInfo ci = *orig; ci.pPoolSizes = capped;
    return e->next_create_descriptor_pool(device, &ci, pAllocator, pDescriptorPool);
}

static VkResult my_vkCreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo,
                                          const void* pAllocator, VkDescriptorPool* pDescriptorPool) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_descriptor_pool) return VK_ERROR_INITIALIZATION_FAILED;

    VkDescriptorPoolSize adj_sizes[32]; VkDescriptorPoolCreateInfo adj_ci;
    const VkDescriptorPoolCreateInfo* eff = pCreateInfo;
    if (pCreateInfo && pCreateInfo->pPoolSizes && pCreateInfo->poolSizeCount > 0 && pCreateInfo->poolSizeCount <= 32 &&
        (pCreateInfo->flags & VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT) && pCreateInfo->maxSets > 0) {
        int modified = 0; uint64_t newTotal = 0;
        for (uint32_t i = 0; i < pCreateInfo->poolSizeCount; ++i) {
            adj_sizes[i] = pCreateInfo->pPoolSizes[i];
            if (adj_sizes[i].type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
                uint32_t perSet = adj_sizes[i].descriptorCount / pCreateInfo->maxSets;
                if (perSet > INTEL_BINDLESS_IMG_CAP + 512u) {
                    adj_sizes[i].descriptorCount = (INTEL_BINDLESS_IMG_CAP + 256u) * pCreateInfo->maxSets;
                    modified = 1;
                }
            }
            newTotal += adj_sizes[i].descriptorCount;
        }
        if (modified) {
            adj_ci = *pCreateInfo; adj_ci.pPoolSizes = adj_sizes; eff = &adj_ci;
            if (newTotal > 524288ULL && adj_ci.maxSets > 1) {
                uint64_t perSetTotal = (newTotal + adj_ci.maxSets - 1) / adj_ci.maxSets;
                uint32_t fitSets = (uint32_t)(524288ULL / (perSetTotal ? perSetTotal : 1));
                if (fitSets < 1) fitSets = 1;
                if (fitSets < adj_ci.maxSets && try_create_scaled_pool(e, device, &adj_ci, fitSets, pAllocator, pDescriptorPool) == VK_SUCCESS)
                    return VK_SUCCESS;
            }
            if (e->next_create_descriptor_pool(device, &adj_ci, pAllocator, pDescriptorPool) == VK_SUCCESS)
                return VK_SUCCESS;
        }
    }
    VkResult r = e->next_create_descriptor_pool(device, eff, pAllocator, pDescriptorPool);
    if (r == VK_SUCCESS) return r;
    if ((r == VK_ERROR_FRAGMENTATION || r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY) &&
        eff && eff->pPoolSizes && eff->poolSizeCount > 0 && eff->poolSizeCount <= 32) {
        if (!(eff->flags & VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT)) {
            static const uint32_t caps[] = { 65536, 32768, 16384, 8192 };
            for (int k = 0; k < 4; ++k) if (try_create_capped_pool(e, device, eff, caps[k], pAllocator, pDescriptorPool) == VK_SUCCESS) return VK_SUCCESS;
        }
        if (eff->maxSets > 1) {
            uint32_t cur = eff->maxSets;
            for (int step = 0; step < 8 && cur > 1; ++step) {
                cur /= 2; if (cur == 0) cur = 1;
                if (try_create_scaled_pool(e, device, eff, cur, pAllocator, pDescriptorPool) == VK_SUCCESS) return VK_SUCCESS;
            }
        }
    }
    return r;
}

static void my_vkUpdateDescriptorSets(VkDevice device, uint32_t wc, const VkWriteDescriptorSet* writes,
                                      uint32_t cc, const VkCopyDescriptorSet* copies) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_update_descriptor_sets) return;
    int needs_w = 0, needs_c = 0;
    if (writes && wc > 0) {
        for (uint32_t i = 0; i < wc; ++i)
            if (writes[i].descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && (writes[i].dstArrayElement + writes[i].descriptorCount) > INTEL_BINDLESS_IMG_CAP) { needs_w = 1; break; }
    }
    if (copies && cc > 0) {
        for (uint32_t i = 0; i < cc; ++i)
            if ((copies[i].srcArrayElement + copies[i].descriptorCount) > INTEL_BINDLESS_IMG_CAP || (copies[i].dstArrayElement + copies[i].descriptorCount) > INTEL_BINDLESS_IMG_CAP) { needs_c = 1; break; }
    }
    if (!needs_w && !needs_c) { e->next_update_descriptor_sets(device, wc, writes, cc, copies); return; }
    if (needs_w && writes && wc > 0) {
        VkWriteDescriptorSet ch[64]; uint32_t out = 0;
        for (uint32_t i = 0; i < wc; ++i) {
            VkWriteDescriptorSet w = writes[i];
            if (w.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && (w.dstArrayElement + w.descriptorCount) > INTEL_BINDLESS_IMG_CAP) {
                if (w.dstArrayElement >= INTEL_BINDLESS_IMG_CAP) continue;
                w.descriptorCount = INTEL_BINDLESS_IMG_CAP - w.dstArrayElement;
            }
            ch[out++] = w; if (out == 64) { e->next_update_descriptor_sets(device, out, ch, 0, (const VkCopyDescriptorSet*)0); out = 0; }
        }
        if (out > 0) e->next_update_descriptor_sets(device, out, ch, 0, (const VkCopyDescriptorSet*)0);
    } else if (writes && wc > 0) {
        e->next_update_descriptor_sets(device, wc, writes, 0, (const VkCopyDescriptorSet*)0);
    }
    if (needs_c && copies && cc > 0) {
        VkCopyDescriptorSet cc_buf[64]; uint32_t out = 0;
        for (uint32_t i = 0; i < cc; ++i) {
            VkCopyDescriptorSet c = copies[i];
            if (c.srcArrayElement >= INTEL_BINDLESS_IMG_CAP || c.dstArrayElement >= INTEL_BINDLESS_IMG_CAP) continue;
            uint32_t lim = (INTEL_BINDLESS_IMG_CAP - c.srcArrayElement) < (INTEL_BINDLESS_IMG_CAP - c.dstArrayElement)
                         ? (INTEL_BINDLESS_IMG_CAP - c.srcArrayElement) : (INTEL_BINDLESS_IMG_CAP - c.dstArrayElement);
            if (c.descriptorCount > lim) c.descriptorCount = lim;
            cc_buf[out++] = c; if (out == 64) { e->next_update_descriptor_sets(device, 0, (const VkWriteDescriptorSet*)0, out, cc_buf); out = 0; }
        }
        if (out > 0) e->next_update_descriptor_sets(device, 0, (const VkWriteDescriptorSet*)0, out, cc_buf);
    } else if (copies && cc > 0) {
        e->next_update_descriptor_sets(device, 0, (const VkWriteDescriptorSet*)0, cc, copies);
    }
}

/* --- Fix #8: Command Buffer CopyBatch + T2T --- */
static VkResult my_bcb(VkCommandBuffer cb, const void* bi) {
    DeviceEntry* e = find_device(get_dispatch_key(cb));
    if (g_opt_copy_batch || g_opt_t2t) {
        CbTrack* t = get_cb_slot(cb, 1);
        if (t) { t->pending_t2t = 0; t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0; t->n_buckets = 0; }
    }
    return e->next_bcb(cb, bi);
}

static VkResult my_ecb(VkCommandBuffer cb) {
    DeviceEntry* e = find_device(get_dispatch_key(cb));
    if (g_opt_copy_batch || g_opt_t2t) {
        CbTrack* t = get_cb_slot(cb, 0);
        if (t) { flush_cb_all(e, t); release_cb_slot(cb); }
    }
    return e->next_ecb(cb);
}

static VkResult my_rcb(VkCommandBuffer cb, uint32_t fl) {
    DeviceEntry* e = find_device(get_dispatch_key(cb));
    if (g_opt_copy_batch || g_opt_t2t) release_cb_slot(cb);
    return e->next_rcb(cb, fl);
}

static void my_cpyb(VkCommandBuffer cb, VkBuffer src, VkBuffer dst, uint32_t rc, const VkBufferCopy* r) {
    DeviceEntry* e = find_device(get_dispatch_key(cb));
    if ((g_opt_copy_batch || g_opt_t2t) && r && rc > 0) {
        CbTrack* t = get_cb_slot(cb, 0);
        if (t) {
            int hazard = (t->dirty_non_cpyb != 0) || (t->n_writes + rc > MAX_RANGES) || (t->n_reads + rc > MAX_RANGES);
            if (!hazard) {
                for (uint32_t i = 0; i < rc; ++i) {
                    uint64_t ss = r[i].srcOffset, se = ss + r[i].size;
                    uint64_t ds = r[i].dstOffset, de = ds + r[i].size;
                    if (overlaps(src, ss, se, t->writes, t->n_writes) ||
                        overlaps(dst, ds, de, t->writes, t->n_writes) ||
                        overlaps(dst, ds, de, t->reads, t->n_reads)) { hazard = 1; break; }
                }
            }
            if (hazard) flush_cb_all(e, t);
            for (uint32_t i = 0; i < rc && t->n_writes < MAX_RANGES && t->n_reads < MAX_RANGES; ++i) {
                t->writes[t->n_writes].buf = dst; t->writes[t->n_writes].s = r[i].dstOffset; t->writes[t->n_writes].e = r[i].dstOffset + r[i].size; t->n_writes++;
                t->reads[t->n_reads].buf = src; t->reads[t->n_reads].s = r[i].srcOffset; t->reads[t->n_reads].e = r[i].srcOffset + r[i].size; t->n_reads++;
            }
            if (g_opt_copy_batch) {
                if (rc <= MAX_B_REGS) {
                    int bi = -1;
                    for (uint32_t b = 0; b < t->n_buckets; ++b) if (t->bkt[b].src == src && t->bkt[b].dst == dst) { bi = (int)b; break; }
                    if (bi < 0) {
                        if (t->n_buckets >= MAX_BUCKETS) flush_copy_buckets(e, t);
                        bi = (int)t->n_buckets++;
                        t->bkt[bi].src = src; t->bkt[bi].dst = dst; t->bkt[bi].n = 0;
                    }
                    CopyBucket* bk = &t->bkt[bi];
                    if (bk->n + rc > MAX_B_REGS) {
                        e->next_cpyb(cb, bk->src, bk->dst, bk->n, bk->regs);
                        bk->n = 0;
                    }
                    for (uint32_t i = 0; i < rc; ++i) {
                        if (bk->n > 0) {
                            VkBufferCopy* prev = &bk->regs[bk->n - 1];
                            if (prev->srcOffset + prev->size == r[i].srcOffset && prev->dstOffset + prev->size == r[i].dstOffset) {
                                prev->size += r[i].size;
                                continue;
                            }
                        }
                        bk->regs[bk->n++] = r[i];
                    }
                    return;
                }
                flush_copy_buckets(e, t);
            }
        }
    }
    e->next_cpyb(cb, src, dst, rc, r);
}

static inline void flush_for_other_cmd(DeviceEntry* e, VkCommandBuffer cb, int mark_dirty) {
    CbTrack* t = get_cb_slot(cb, 0);
    if (t) { flush_cb_all(e, t); if (mark_dirty) t->dirty_non_cpyb = 1; }
}
static void my_fillb(VkCommandBuffer cb, VkBuffer b, uint64_t o, uint64_t s, uint32_t d) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_fillb(cb,b,o,s,d); }
static void my_updb(VkCommandBuffer cb, VkBuffer b, uint64_t o, uint64_t s, const void* d) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_updb(cb,b,o,s,d); }
static void my_b2i(VkCommandBuffer cb, VkBuffer b, VkImage i, int32_t l, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_b2i(cb,b,i,l,c,r); }
static void my_i2b(VkCommandBuffer cb, VkImage i, int32_t l, VkBuffer b, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_i2b(cb,i,l,b,c,r); }
static void my_cimg(VkCommandBuffer cb, VkImage s, int32_t sl, VkImage d, int32_t dl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_cimg(cb,s,sl,d,dl,c,r); }
static void my_blit(VkCommandBuffer cb, VkImage s, int32_t sl, VkImage d, int32_t dl, uint32_t c, const void* r, int32_t f) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_blit(cb,s,sl,d,dl,c,r,f); }
static void my_clrc(VkCommandBuffer cb, VkImage i, int32_t l, const void* cl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_clrc(cb,i,l,cl,c,r); }
static void my_clrds(VkCommandBuffer cb, VkImage i, int32_t l, const void* cl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_clrds(cb,i,l,cl,c,r); }
static void my_brp(VkCommandBuffer cb, const void* bi, uint32_t c) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_brp(cb,bi,c); }
static void my_disp(VkCommandBuffer cb, uint32_t x, uint32_t y, uint32_t z) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_disp(cb,x,y,z); }
static void my_dispi(VkCommandBuffer cb, VkBuffer b, uint64_t o) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_dispi(cb,b,o); }
static void my_draw(VkCommandBuffer cb, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_draw(cb,a,b,c,d); }
static void my_drawi(VkCommandBuffer cb, uint32_t a, uint32_t b, uint32_t c, int32_t d, uint32_t f) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_drawi(cb,a,b,c,d,f); }
static void my_drawind(VkCommandBuffer cb, VkBuffer b, uint64_t o, uint32_t c, uint32_t s) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_drawind(cb,b,o,c,s); }
static void my_drawiind(VkCommandBuffer cb, VkBuffer b, uint64_t o, uint32_t c, uint32_t s) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_drawiind(cb,b,o,c,s); }
static void my_exec(VkCommandBuffer cb, uint32_t n, const VkCommandBuffer* scb) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_exec(cb,n,scb); }
static void my_bar2(VkCommandBuffer cb, const void* dep) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_cmd_pipeline_barrier2) e->next_cmd_pipeline_barrier2(cb, dep); }

/* --- Fix #6 + #8: Pipeline Barrier Narrowing + T2T Deferral --- */
static void my_vkCmdPipelineBarrier(
    VkCommandBuffer cmd, uint32_t srcStage, uint32_t dstStage, uint32_t depFlags,
    uint32_t mbCnt, const VkMemoryBarrier* pMB,
    uint32_t bmbCnt, const VkBufferMemoryBarrier* pBMB,
    uint32_t imbCnt, const VkImageMemoryBarrier* pIMB)
{
    DeviceEntry* e = find_device(get_dispatch_key(cmd));
    if (!e || !e->next_cmd_pipeline_barrier) return;

    if (g_opt_copy_batch || g_opt_t2t) {
        CbTrack* t = get_cb_slot(cmd, 0);
        if (t) {
            if (g_opt_t2t && srcStage == 0x1000u && dstStage == 0x1000u &&
                mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
                (pMB[0].srcAccessMask == 0x1800u || pMB[0].srcAccessMask == 0x1000u) &&
                pMB[0].dstAccessMask == 0x1000u && !t->dirty_non_cpyb) {
                t->pending_t2t = 1; t->pending_dep = depFlags;
                return;
            }
            flush_copy_buckets(e, t);
            if (g_opt_t2t) {
                if ((srcStage & (0x1000u | 0x10000u)) && mbCnt > 0 && pMB && (pMB[0].srcAccessMask & (0x1000u | 0x10000u))) {
                    t->pending_t2t = 0; t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
                } else if (t->pending_t2t) {
                    emit_t2t_now(e, t->cb, t->pending_dep);
                    t->pending_t2t = 0; t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
                }
            }
        }
    }

    if (g_opt_barriers >= 1) {
        if (srcStage == 0x800u && dstStage == 0x10000u &&
            mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
            pMB[0].srcAccessMask == 0x40u && pMB[0].dstAccessMask == 0x8045u) {
            VkMemoryBarrier mb = pMB[0]; mb.dstAccessMask = 0x086fu;
            e->next_cmd_pipeline_barrier(cmd, 0x800u, 0x188eu, depFlags, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
            return;
        }
        if (srcStage == 0x10000u && dstStage == 0x10000u &&
            bmbCnt == 0 && imbCnt > 0 && imbCnt <= 8 && pIMB &&
            (mbCnt == 0 || (mbCnt == 1 && pMB && pMB[0].srcAccessMask == 0 && pMB[0].dstAccessMask == 0))) {
            int all_5to6 = 1, all_6to5 = 1;
            for (uint32_t i = 0; i < imbCnt; ++i) {
                if (!(pIMB[i].oldLayout == 5 && pIMB[i].newLayout == 6 && pIMB[i].srcAccessMask == 0x20u && pIMB[i].dstAccessMask == 0x800u)) all_5to6 = 0;
                if (!(pIMB[i].oldLayout == 6 && pIMB[i].newLayout == 5 && pIMB[i].srcAccessMask == 0x800u && pIMB[i].dstAccessMask == 0x20u)) all_6to5 = 0;
            }
            if (all_5to6) { e->next_cmd_pipeline_barrier(cmd, 0x0888u, 0x1000u, depFlags, 0, (const VkMemoryBarrier*)0, 0, (const VkBufferMemoryBarrier*)0, imbCnt, pIMB); return; }
            if (all_6to5) { e->next_cmd_pipeline_barrier(cmd, 0x1000u, 0x0888u, depFlags, 0, (const VkMemoryBarrier*)0, 0, (const VkBufferMemoryBarrier*)0, imbCnt, pIMB); return; }
        }
        if (srcStage == 0x1000u && dstStage == 0x188au &&
            mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
            pMB[0].srcAccessMask == 0x1000u && pMB[0].dstAccessMask == 0x18009u) {
            VkMemoryBarrier mb = pMB[0]; mb.dstAccessMask = 0x186bu;
            e->next_cmd_pipeline_barrier(cmd, 0x1000u, 0x188au, depFlags, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
            return;
        }
        if (srcStage == 0x1000u && dstStage == 0x1004u &&
            mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
            pMB[0].srcAccessMask == 0x1000u && pMB[0].dstAccessMask == 0x8002u) {
            VkMemoryBarrier mb = pMB[0]; mb.dstAccessMask = 0x0806u;
            e->next_cmd_pipeline_barrier(cmd, 0x1000u, 0x1004u, depFlags, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
            return;
        }
        if (g_opt_barriers >= 2 && srcStage == 0x1f88u && (dstStage == 0x1888u || dstStage == 0x0888u) &&
            mbCnt == 0 && bmbCnt == 0 && imbCnt > 0 && imbCnt <= 8 && pIMB) {
            int all_1to5 = 1;
            for (uint32_t i = 0; i < imbCnt; ++i) {
                if (!(pIMB[i].oldLayout == 1 && pIMB[i].newLayout == 5 && pIMB[i].srcAccessMask == 0x11000u && pIMB[i].dstAccessMask == 0x20u)) { all_1to5 = 0; break; }
            }
            if (all_1to5) {
                VkImageMemoryBarrier mod_i[8];
                for (uint32_t i = 0; i < imbCnt; ++i) { mod_i[i] = pIMB[i]; mod_i[i].srcAccessMask = 0x1040u; }
                e->next_cmd_pipeline_barrier(cmd, 0x1800u, dstStage, depFlags, 0, (const VkMemoryBarrier*)0, 0, (const VkBufferMemoryBarrier*)0, imbCnt, mod_i);
                return;
            }
        }
    }
    e->next_cmd_pipeline_barrier(cmd, srcStage, dstStage, depFlags, mbCnt, pMB, bmbCnt, pBMB, imbCnt, pIMB);
}

static VkResult my_acq(VkDevice d, VkSwapchainKHR sw, uint64_t to, VkSemaphore sem, VkFence f, uint32_t* idx) {
    DeviceEntry* e = find_device(get_dispatch_key(d));
    VkResult r = e->next_acq(d, sw, to, sem, f, idx);
    if (g_opt_wait_stage && (r == VK_SUCCESS || r == 1000001003) && sem) record_acq_sem(sem);
    return r;
}

static VkResult my_qsub(VkQueue q, uint32_t sc, const VkSubmitInfo* si, VkFence f) {
    DeviceEntry* e = find_device(get_dispatch_key(q));
    if (g_opt_wait_stage && si && sc > 0 && sc <= 8) {
        int mod = 0; VkSubmitInfo msi[8]; uint32_t mm[8][8];
        for (uint32_t i = 0; i < sc; ++i) {
            msi[i] = si[i];
            if (si[i].waitSemaphoreCount > 0 && si[i].waitSemaphoreCount <= 8 && si[i].pWaitSemaphores && si[i].pWaitDstStageMask) {
                int sm = 0;
                for (uint32_t j = 0; j < si[i].waitSemaphoreCount; ++j) {
                    uint32_t m = si[i].pWaitDstStageMask[j];
                    if (m == 0x10000u && consume_acq_sem(si[i].pWaitSemaphores[j])) { m = 0x1400u; sm = 1; }
                    mm[i][j] = m;
                }
                if (sm) { msi[i].pWaitDstStageMask = mm[i]; mod = 1; }
            }
        }
        if (mod) return e->next_qsub(q, sc, msi, f);
    }
    return e->next_qsub(q, sc, si, f);
}

static VkResult my_vkCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo,
                                        const void* pAllocator, VkSwapchainKHR* pSwapchain) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_swapchain) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = e->next_create_swapchain(device, pCreateInfo, pAllocator, pSwapchain);
    if (r == VK_SUCCESS && g_fix_fs_res && pCreateInfo && pSwapchain && *pSwapchain) {
        fs_on_swapchain_created(*pSwapchain, pCreateInfo->surface,
                                pCreateInfo->imageExtent.width, pCreateInfo->imageExtent.height);
    }
    return r;
}

static void my_vkDestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const void* pAllocator) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (g_fix_fs_res && swapchain) {
        AcquireSRWLockExclusive(&g_fs_lock);
        if (g_fs.swapchain == swapchain) g_fs.swapchain = 0;
        ReleaseSRWLockExclusive(&g_fs_lock);
    }
    if (e && e->next_destroy_swapchain) e->next_destroy_swapchain(device, swapchain, pAllocator);
}

VK_LAYER_EXPORT PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char* pName) {
    if (!pName) return (PFN_vkVoidFunction)0;
    if (my_strcmp(pName, "vkGetDeviceProcAddr") == 0)          return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (my_strcmp(pName, "vkDestroyDevice") == 0)              return (PFN_vkVoidFunction)my_vkDestroyDevice;
    if (my_strcmp(pName, "vkMergePipelineCaches") == 0)        return (PFN_vkVoidFunction)my_vkMergePipelineCaches;
    if (my_strcmp(pName, "vkGetPipelineCacheData") == 0)       return (PFN_vkVoidFunction)my_vkGetPipelineCacheData;
    if (my_strcmp(pName, "vkCreateDescriptorSetLayout") == 0)  return (PFN_vkVoidFunction)my_vkCreateDescriptorSetLayout;
    if (my_strcmp(pName, "vkCreateDescriptorPool") == 0)       return (PFN_vkVoidFunction)my_vkCreateDescriptorPool;
    if (my_strcmp(pName, "vkUpdateDescriptorSets") == 0)       return (PFN_vkVoidFunction)my_vkUpdateDescriptorSets;
    if (g_opt_barriers || g_opt_t2t || g_opt_copy_batch) {
        if (my_strcmp(pName, "vkCmdPipelineBarrier") == 0)     return (PFN_vkVoidFunction)my_vkCmdPipelineBarrier;
    }
    if (g_opt_t2t || g_opt_copy_batch) {
        if (my_strcmp(pName, "vkBeginCommandBuffer") == 0)     return (PFN_vkVoidFunction)my_bcb;
        if (my_strcmp(pName, "vkEndCommandBuffer") == 0)       return (PFN_vkVoidFunction)my_ecb;
        if (my_strcmp(pName, "vkResetCommandBuffer") == 0)     return (PFN_vkVoidFunction)my_rcb;
        if (my_strcmp(pName, "vkCmdCopyBuffer") == 0)          return (PFN_vkVoidFunction)my_cpyb;
        if (my_strcmp(pName, "vkCmdFillBuffer") == 0)          return (PFN_vkVoidFunction)my_fillb;
        if (my_strcmp(pName, "vkCmdUpdateBuffer") == 0)        return (PFN_vkVoidFunction)my_updb;
        if (my_strcmp(pName, "vkCmdCopyBufferToImage") == 0)   return (PFN_vkVoidFunction)my_b2i;
        if (my_strcmp(pName, "vkCmdCopyImageToBuffer") == 0)   return (PFN_vkVoidFunction)my_i2b;
        if (my_strcmp(pName, "vkCmdCopyImage") == 0)           return (PFN_vkVoidFunction)my_cimg;
        if (my_strcmp(pName, "vkCmdBlitImage") == 0)           return (PFN_vkVoidFunction)my_blit;
        if (my_strcmp(pName, "vkCmdClearColorImage") == 0)     return (PFN_vkVoidFunction)my_clrc;
        if (my_strcmp(pName, "vkCmdClearDepthStencilImage") == 0) return (PFN_vkVoidFunction)my_clrds;
        if (my_strcmp(pName, "vkCmdPipelineBarrier2") == 0 ||
            my_strcmp(pName, "vkCmdPipelineBarrier2KHR") == 0) return (PFN_vkVoidFunction)my_bar2;
    }
    if (g_opt_copy_batch) {
        if (my_strcmp(pName, "vkCmdBeginRenderPass") == 0)     return (PFN_vkVoidFunction)my_brp;
        if (my_strcmp(pName, "vkCmdDispatch") == 0)            return (PFN_vkVoidFunction)my_disp;
        if (my_strcmp(pName, "vkCmdDispatchIndirect") == 0)    return (PFN_vkVoidFunction)my_dispi;
        if (my_strcmp(pName, "vkCmdDraw") == 0)                return (PFN_vkVoidFunction)my_draw;
        if (my_strcmp(pName, "vkCmdDrawIndexed") == 0)         return (PFN_vkVoidFunction)my_drawi;
        if (my_strcmp(pName, "vkCmdDrawIndirect") == 0)        return (PFN_vkVoidFunction)my_drawind;
        if (my_strcmp(pName, "vkCmdDrawIndexedIndirect") == 0) return (PFN_vkVoidFunction)my_drawiind;
        if (my_strcmp(pName, "vkCmdExecuteCommands") == 0)     return (PFN_vkVoidFunction)my_exec;
    }
    if (g_opt_wait_stage) {
        if (my_strcmp(pName, "vkAcquireNextImageKHR") == 0)    return (PFN_vkVoidFunction)my_acq;
        if (my_strcmp(pName, "vkQueueSubmit") == 0)            return (PFN_vkVoidFunction)my_qsub;
    }
    if (g_fix_fs_res) {
        if (my_strcmp(pName, "vkCreateSwapchainKHR") == 0)     return (PFN_vkVoidFunction)my_vkCreateSwapchainKHR;
        if (my_strcmp(pName, "vkDestroySwapchainKHR") == 0)    return (PFN_vkVoidFunction)my_vkDestroySwapchainKHR;
    }
    if (g_mode != 2) {
        if (my_strcmp(pName, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)my_vkCreateGraphicsPipelines;
        if (my_strcmp(pName, "vkCreateComputePipelines") == 0)  return (PFN_vkVoidFunction)my_vkCreateComputePipelines;
        if (my_strcmp(pName, "vkCreatePipelineCache") == 0)     return (PFN_vkVoidFunction)my_vkCreatePipelineCache;
        if (my_strcmp(pName, "vkDestroyPipelineCache") == 0)    return (PFN_vkVoidFunction)my_vkDestroyPipelineCache;
    }
    if (!device) return (PFN_vkVoidFunction)0;
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_gdpa) return (PFN_vkVoidFunction)0;
    return e->next_gdpa(device, pName);
}

VK_LAYER_EXPORT PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char* pName) {
    if (!pName) return (PFN_vkVoidFunction)0;
    if (my_strcmp(pName, "vkGetInstanceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (my_strcmp(pName, "vkCreateInstance") == 0)      return (PFN_vkVoidFunction)my_vkCreateInstance;
    if (my_strcmp(pName, "vkDestroyInstance") == 0)     return (PFN_vkVoidFunction)my_vkDestroyInstance;
    if (my_strcmp(pName, "vkCreateDevice") == 0)        return (PFN_vkVoidFunction)my_vkCreateDevice;
    if (my_strcmp(pName, "vkEnumerateDeviceExtensionProperties") == 0) return (PFN_vkVoidFunction)my_vkEnumerateDeviceExtensionProperties;
    if (my_strcmp(pName, "vkGetPhysicalDeviceFormatProperties") == 0)  return (PFN_vkVoidFunction)my_vkGetPhysicalDeviceFormatProperties;
    if (my_strcmp(pName, "vkGetPhysicalDeviceFormatProperties2") == 0 ||
        my_strcmp(pName, "vkGetPhysicalDeviceFormatProperties2KHR") == 0) return (PFN_vkVoidFunction)my_vkGetPhysicalDeviceFormatProperties2;
    if (g_fix_fs_res) {
        if (my_strcmp(pName, "vkCreateWin32SurfaceKHR") == 0)  return (PFN_vkVoidFunction)my_vkCreateWin32SurfaceKHR;
        if (my_strcmp(pName, "vkDestroySurfaceKHR") == 0)      return (PFN_vkVoidFunction)my_vkDestroySurfaceKHR;
    }
    if (my_strcmp(pName, "vkGetDeviceProcAddr") == 0)   return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (!instance) return (PFN_vkVoidFunction)0;
    InstanceEntry* inst = find_instance(get_dispatch_key(instance));
    if (!inst || !inst->next_gipa) return (PFN_vkVoidFunction)0;
    return inst->next_gipa(instance, pName);
}

VK_LAYER_EXPORT VkResult vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* pVersionStruct) {
    if (!pVersionStruct || pVersionStruct->sType != 1) return VK_ERROR_INITIALIZATION_FAILED;
    if (pVersionStruct->loaderLayerInterfaceVersion > 2) pVersionStruct->loaderLayerInterfaceVersion = 2;
    pVersionStruct->pfnGetInstanceProcAddr       = vkGetInstanceProcAddr;
    pVersionStruct->pfnGetDeviceProcAddr         = vkGetDeviceProcAddr;
    pVersionStruct->pfnGetPhysicalDeviceProcAddr = (PFN_GetPhysicalDeviceProcAddr)0;
    return VK_SUCCESS;
}

int DllMain(void* hinstDLL, uint32_t fdwReason, void* lpvReserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
    } else if (fdwReason == DLL_PROCESS_DETACH && lpvReserved == (void*)0) {
        if (g_fix_fs_res) fs_shutdown_cleanup(1);
    }
    return 1;
}
