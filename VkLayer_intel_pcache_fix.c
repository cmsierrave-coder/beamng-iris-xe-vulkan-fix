/*
 * VK_LAYER_INTEL_pcache_fix (Production Build v6.2.1)
 * Fixes ten Intel Gen12 Iris Xe (igvk64.dll) / BeamNG.drive v0.41+ Vulkan bugs & bottlenecks:
 *   1. Pipeline cache concurrency crash & slow shader loading (igvk64.dll):
 *      - Deadlock-free per-VkPipelineCache SRWLOCK hierarchy (INTEL_PCACHE_FIX_MODE=exclusive default;
 *        also supports sync|skip) allowing parallel compilation across distinct caches while strictly
 *        serializing same-cache access and global cache create/merge/serialize/destroy.
 *      - Persistent private VkPipelineCache for VK_NULL_HANDLE pipelines (INTEL_NULL_PCACHE=1 default),
 *        fixing AMD FSR 3.1.4 recompiling compute shaders (~400ms) on every create/resize, persisted
 *        atomically on vkGetPipelineCacheData / vkDestroySwapchainKHR / vkDestroyDevice (up to 32 MiB).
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
 *   6. Spec-clean Gen12 pipeline barrier narrowing (INTEL_OPT_BARRIERS=1 default; 0=off):
 *      Narrows BeamNG's overly broad ALL_COMMANDS / MEMORY_READ barriers (Patterns 1-4) strictly on
 *      graphics-capable command buffers with 1-cycle all_qfam_gfx fast path and full spec compliance.
 *   7. Optional DX12 Bloom-parity mode (INTEL_NO_BLOOM=1, default 0 = Bloom ON):
 *      Clears VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT (0x02) on VK_FORMAT_B10G11R11_UFLOAT_PACK32 (122) so
 *      BeamNG skips PostFxBloom cleanly in C++ (+2-3% FPS, ~0.4% daylight RGB diff, matches DX12).
 *   8. Near-zero-CPU CopyBuffer batching + T2T barrier elision + acquire wait-stage narrowing:
 *      - Zero draw-call interception (vkCmdDraw* unhooked; render pass entry already flushes copies/T2T).
 *      - Lazy CbTrack allocation + 1 KiB compact key table + 128-bit active bitmask (g_cb_used[2]):
 *        non-copy CBs take zero locks and touch zero CbTrack payloads on Begin/End/Reset/PoolReset.
 *      - INTEL_OPT_COPY_BATCH=1 (default): Multi-bucket vkCmdCopyBuffer coalescing & contiguous slice
 *        merging with full Vulkan 1.2/1.3 command flush coverage and zero CbTrack slot leaks.
 *      - INTEL_OPT_T2T=1 (default): Byte-range hazard-tracked deferral/elision of redundant
 *        TRANSFER->TRANSFER global memory barriers with strict src+dst absorption & overflow safety.
 *      - INTEL_OPT_WAIT_STAGE=1 (default): Narrows swapchain vkAcquireNextImageKHR semaphore wait stage
 *        in vkQueueSubmit from ALL_COMMANDS (0x10000) to TRANSFER|COMPUTE|COLOR_ATTACHMENT_OUTPUT (0x1C00)
 *        with read-guarded atomic CAS.
 *   9. Rebuilt Ghost-immune Fullscreen resolution-switch & Alt-Tab mode-recovery (INTEL_FIX_FS_RES=1):
 *      Never hijacks Borderless Windowed, never triggers synchronous double-switches, immune to DWM
 *      "Ghost" / IsHungAppWindow loading freezes and Windows 11 OSD flyouts, cleanly restores native
 *      desktop on real Alt-Tab (including UWP/Settings/Desktop) and exit, with lock-free DllMain detach.
 *  10. Zero Volume-OSD / DWM FSE black flashes (INTEL_NO_FSE=1 default):
 *      Auto-enables VK_EXT_full_screen_exclusive (+ VK_KHR_get_surface_capabilities2) and chains
 *      VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT on swapchains so Windows 11 DWM never drops out of FSE.
 *
 * Zero-CRT freestanding Win64 DLL with near-zero per-frame CPU overhead.
 */

#include <stdint.h>
#include <stddef.h>

typedef struct { void* Ptr; } SRWLOCK;
#define SRWLOCK_INIT { (void*)0 }

#define GENERIC_READ              0x80000000u
#define GENERIC_WRITE             0x40000000u
#define FILE_APPEND_DATA          0x0004u
#define FILE_SHARE_READ           0x0001u
#define FILE_SHARE_WRITE          0x0002u
#define CREATE_ALWAYS             2u
#define OPEN_EXISTING             3u
#define OPEN_ALWAYS               4u
#define FILE_ATTRIBUTE_DIRECTORY  0x00000010u
#define FILE_ATTRIBUTE_NORMAL     0x00000080u
#define INVALID_FILE_ATTRIBUTES   0xFFFFFFFFu
#define INVALID_HANDLE_VALUE      ((void*)(intptr_t)-1)
#define MOVEFILE_REPLACE_EXISTING 0x00000001u
#define MEM_COMMIT                0x00001000u
#define MEM_RESERVE               0x00002000u
#define MEM_RELEASE               0x00008000u
#define PAGE_READWRITE            0x00000004u
#define DLL_PROCESS_DETACH        0u
#define DLL_PROCESS_ATTACH        1u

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

#define ENUM_CURRENT_SETTINGS_W    0xFFFFFFFFu
#define ENUM_REGISTRY_SETTINGS_W   0xFFFFFFFEu
#define DM_BITSPERPEL_W            0x00040000u
#define DM_PELSWIDTH_W             0x00080000u
#define DM_PELSHEIGHT_W            0x00100000u
#define DM_DISPLAYFREQUENCY_W      0x00400000u
#define GWL_STYLE_W                (-16)
#define GWL_EXSTYLE_W              (-20)
#define WS_CAPTION_W               0x00C00000u
#define WS_THICKFRAME_W            0x00040000u
#define WS_EX_TOOLWINDOW_W         0x00000080u
#define WS_EX_NOACTIVATE_W         0x08000000u
#define SWP_NOZORDER_W             0x0004u
#define SWP_NOACTIVATE_W           0x0010u
#define SWP_ASYNCWINDOWPOS_W       0x4000u
#define SW_MINIMIZE_W              6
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
__declspec(dllimport) int      ReadFile(void* hFile, void* lpBuffer, uint32_t nNumberOfBytesToRead,
                                        uint32_t* lpNumberOfBytesRead, void* lpOverlapped);
__declspec(dllimport) int      WriteFile(void* hFile, const void* lpBuffer, uint32_t nNumberOfBytesToWrite,
                                         uint32_t* lpNumberOfBytesWritten, void* lpOverlapped);
__declspec(dllimport) int      GetFileSizeEx(void* hFile, int64_t* lpFileSize);
__declspec(dllimport) uint32_t GetFileAttributesA(const char* lpFileName);
__declspec(dllimport) int      MoveFileExA(const char* lpExistingFileName, const char* lpNewFileName, uint32_t dwFlags);
__declspec(dllimport) int      DeleteFileA(const char* lpFileName);
__declspec(dllimport) void*    VirtualAlloc(void* lpAddress, size_t dwSize, uint32_t flAllocationType, uint32_t flProtect);
__declspec(dllimport) int      VirtualFree(void* lpAddress, size_t dwSize, uint32_t dwFreeType);
__declspec(dllimport) void*    GetModuleHandleA(const char* lpModuleName);
typedef void (*PFN_Win32Proc)(void);
__declspec(dllimport) PFN_Win32Proc GetProcAddress(void* hModule, const char* lpProcName);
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
__declspec(dllimport) int      IsWindow(void* hWnd);
__declspec(dllimport) int      IsIconic(void* hWnd);
__declspec(dllimport) int      IsHungAppWindow(void* hWnd);
__declspec(dllimport) int      ShowWindowAsync(void* hWnd, int nCmdShow);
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

static int my_str_copy(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0 || !src) return 0;
    size_t i = 0;
    while (src[i] && i + 1 < cap) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
    return src[i] == '\0';
}

static int my_str_append(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0 || !src) return 0;
    size_t len = my_strlen(dst);
    if (len >= cap) return 0;
    size_t i = 0;
    while (src[i] && len + i + 1 < cap) { dst[len + i] = src[i]; i++; }
    dst[len + i] = '\0';
    return src[i] == '\0';
}

/* Vulkan 1.3 types (Windows x64 LLP64) */
typedef int32_t  VkResult;
typedef void*    VkInstance;
typedef void*    VkPhysicalDevice;
typedef void*    VkDevice;
typedef void*    VkQueue;
typedef void*    VkCommandBuffer;
typedef uint64_t VkCommandPool;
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
typedef uint64_t VkEvent;
typedef uint64_t VkQueryPool;
typedef uint32_t VkDescriptorPoolCreateFlags;
typedef int32_t  VkDescriptorType;

#define VK_SUCCESS                      0
#define VK_INCOMPLETE                   5
#define VK_SUBOPTIMAL_KHR               1000001003
#define VK_ERROR_OUT_OF_HOST_MEMORY     (-1)
#define VK_ERROR_OUT_OF_DEVICE_MEMORY   (-2)
#define VK_ERROR_INITIALIZATION_FAILED  (-3)
#define VK_ERROR_FRAGMENTATION          (-1000161000)
#define VK_NULL_HANDLE                  0

#define VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE                 2
#define VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT  0x00000002u
#define INTEL_BINDLESS_IMG_CAP 16384u

#define VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO             17
#define VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO            47
#define VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO              48
#define VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2             1000059000
#define VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT 1000255000
#define VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT                  2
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

typedef struct VkDeviceCreateInfo {
    int32_t sType; const void* pNext; uint32_t flags; uint32_t queueCreateInfoCount;
    const void* pQueueCreateInfos;
    uint32_t enabledLayerCount; const char* const* ppEnabledLayerNames;
    uint32_t enabledExtensionCount; const char* const* ppEnabledExtensionNames;
    const void* pEnabledFeatures;
} VkDeviceCreateInfo;

typedef struct VkPipelineCacheCreateInfo {
    int32_t sType; const void* pNext; uint32_t flags;
    size_t initialDataSize; const void* pInitialData;
} VkPipelineCacheCreateInfo;

typedef struct VkSurfaceFullScreenExclusiveInfoEXT_Min {
    int32_t sType; void* pNext; int32_t fullScreenExclusive;
} VkSurfaceFullScreenExclusiveInfoEXT_Min;

typedef struct VkExtent3D {
    uint32_t width; uint32_t height; uint32_t depth;
} VkExtent3D;

typedef struct VkQueueFamilyProperties {
    uint32_t queueFlags; uint32_t queueCount; uint32_t timestampValidBits;
    VkExtent3D minImageTransferGranularity;
} VkQueueFamilyProperties;

typedef struct VkCommandPoolCreateInfo {
    int32_t sType; const void* pNext; uint32_t flags; uint32_t queueFamilyIndex;
} VkCommandPoolCreateInfo;

typedef struct VkCommandBufferAllocateInfo {
    int32_t sType; const void* pNext; VkCommandPool commandPool;
    int32_t level; uint32_t commandBufferCount;
} VkCommandBufferAllocateInfo;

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

_Static_assert(sizeof(VkDeviceCreateInfo) == 72, "VkDeviceCreateInfo size mismatch");
_Static_assert(offsetof(VkDeviceCreateInfo, enabledExtensionCount) == 48, "VkDeviceCreateInfo enabledExtensionCount offset mismatch");
_Static_assert(offsetof(VkDeviceCreateInfo, ppEnabledExtensionNames) == 56, "VkDeviceCreateInfo ppEnabledExtensionNames offset mismatch");
_Static_assert(sizeof(VkPipelineCacheCreateInfo) == 40, "VkPipelineCacheCreateInfo size mismatch");
_Static_assert(offsetof(VkPipelineCacheCreateInfo, initialDataSize) == 24, "VkPipelineCacheCreateInfo initialDataSize offset mismatch");
_Static_assert(offsetof(VkPipelineCacheCreateInfo, pInitialData) == 32, "VkPipelineCacheCreateInfo pInitialData offset mismatch");
_Static_assert(sizeof(VkSurfaceFullScreenExclusiveInfoEXT_Min) == 24, "VkSurfaceFullScreenExclusiveInfoEXT_Min size mismatch");
_Static_assert(offsetof(VkSurfaceFullScreenExclusiveInfoEXT_Min, fullScreenExclusive) == 16, "VkSurfaceFullScreenExclusiveInfoEXT_Min fullScreenExclusive offset mismatch");
_Static_assert(sizeof(VkQueueFamilyProperties) == 24, "VkQueueFamilyProperties size mismatch");
_Static_assert(offsetof(VkQueueFamilyProperties, queueFlags) == 0, "VkQueueFamilyProperties queueFlags offset mismatch");
_Static_assert(sizeof(VkCommandPoolCreateInfo) == 24, "VkCommandPoolCreateInfo size mismatch");
_Static_assert(offsetof(VkCommandPoolCreateInfo, queueFamilyIndex) == 20, "VkCommandPoolCreateInfo queueFamilyIndex offset mismatch");
_Static_assert(sizeof(VkCommandBufferAllocateInfo) == 32, "VkCommandBufferAllocateInfo size mismatch");
_Static_assert(offsetof(VkCommandBufferAllocateInfo, commandPool) == 16, "VkCommandBufferAllocateInfo commandPool offset mismatch");
_Static_assert(offsetof(VkCommandBufferAllocateInfo, commandBufferCount) == 28, "VkCommandBufferAllocateInfo commandBufferCount offset mismatch");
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
typedef VkResult (*PFN_vkEnumerateInstanceExtensionProperties)(const char*, uint32_t*, VkExtensionProperties*);
typedef VkResult (*PFN_vkCreateDevice)(VkPhysicalDevice, const void*, const void*, VkDevice*);
typedef void     (*PFN_vkDestroyDevice)(VkDevice, const void*);
typedef void     (*PFN_vkGetPhysicalDeviceFormatProperties)(VkPhysicalDevice, int32_t, VkFormatProperties*);
typedef void     (*PFN_vkGetPhysicalDeviceFormatProperties2)(VkPhysicalDevice, int32_t, VkFormatProperties2*);
typedef void     (*PFN_vkGetPhysicalDeviceQueueFamilyProperties)(VkPhysicalDevice, uint32_t*, VkQueueFamilyProperties*);
typedef VkResult (*PFN_vkEnumerateDeviceExtensionProperties)(VkPhysicalDevice, const char*, uint32_t*, VkExtensionProperties*);
typedef VkResult (*PFN_vkCreateGraphicsPipelines)(VkDevice, VkPipelineCache, uint32_t, const void*, const void*, VkPipeline*);
typedef VkResult (*PFN_vkCreateComputePipelines)(VkDevice, VkPipelineCache, uint32_t, const void*, const void*, VkPipeline*);
typedef VkResult (*PFN_vkCreatePipelineCache)(VkDevice, const VkPipelineCacheCreateInfo*, const void*, VkPipelineCache*);
typedef void     (*PFN_vkDestroyPipelineCache)(VkDevice, VkPipelineCache, const void*);
typedef VkResult (*PFN_vkMergePipelineCaches)(VkDevice, VkPipelineCache, uint32_t, const VkPipelineCache*);
typedef VkResult (*PFN_vkGetPipelineCacheData)(VkDevice, VkPipelineCache, size_t*, void*);
typedef VkResult (*PFN_vkCreateDescriptorSetLayout)(VkDevice, const VkDescriptorSetLayoutCreateInfo*, const void*, VkDescriptorSetLayout*);
typedef VkResult (*PFN_vkCreateDescriptorPool)(VkDevice, const VkDescriptorPoolCreateInfo*, const void*, VkDescriptorPool*);
typedef void     (*PFN_vkUpdateDescriptorSets)(VkDevice, uint32_t, const VkWriteDescriptorSet*, uint32_t, const VkCopyDescriptorSet*);
typedef VkResult (*PFN_vkCreateCommandPool)(VkDevice, const VkCommandPoolCreateInfo*, const void*, VkCommandPool*);
typedef void     (*PFN_vkDestroyCommandPool)(VkDevice, VkCommandPool, const void*);
typedef VkResult (*PFN_vkResetCommandPool)(VkDevice, VkCommandPool, uint32_t);
typedef VkResult (*PFN_vkAllocateCommandBuffers)(VkDevice, const VkCommandBufferAllocateInfo*, VkCommandBuffer*);
typedef void     (*PFN_vkFreeCommandBuffers)(VkDevice, VkCommandPool, uint32_t, const VkCommandBuffer*);
typedef void     (*PFN_vkCmdPipelineBarrier)(VkCommandBuffer, uint32_t, uint32_t, uint32_t, uint32_t, const VkMemoryBarrier*, uint32_t, const VkBufferMemoryBarrier*, uint32_t, const VkImageMemoryBarrier*);
typedef void     (*PFN_vkCmdPipelineBarrier2)(VkCommandBuffer, const void*);
typedef VkResult (*PFN_vkBeginCommandBuffer)(VkCommandBuffer, const void*);
typedef VkResult (*PFN_vkEndCommandBuffer)(VkCommandBuffer);
typedef VkResult (*PFN_vkResetCommandBuffer)(VkCommandBuffer, uint32_t);
typedef void     (*PFN_vkCmdCopyBuffer)(VkCommandBuffer, VkBuffer, VkBuffer, uint32_t, const VkBufferCopy*);
typedef void     (*PFN_vkCmdCopyBuffer2)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdFillBuffer)(VkCommandBuffer, VkBuffer, uint64_t, uint64_t, uint32_t);
typedef void     (*PFN_vkCmdUpdateBuffer)(VkCommandBuffer, VkBuffer, uint64_t, uint64_t, const void*);
typedef void     (*PFN_vkCmdCopyBufferToImage)(VkCommandBuffer, VkBuffer, VkImage, int32_t, uint32_t, const void*);
typedef void     (*PFN_vkCmdCopyBufferToImage2)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdCopyImageToBuffer)(VkCommandBuffer, VkImage, int32_t, VkBuffer, uint32_t, const void*);
typedef void     (*PFN_vkCmdCopyImageToBuffer2)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdCopyImage)(VkCommandBuffer, VkImage, int32_t, VkImage, int32_t, uint32_t, const void*);
typedef void     (*PFN_vkCmdCopyImage2)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdBlitImage)(VkCommandBuffer, VkImage, int32_t, VkImage, int32_t, uint32_t, const void*, int32_t);
typedef void     (*PFN_vkCmdBlitImage2)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdResolveImage)(VkCommandBuffer, VkImage, int32_t, VkImage, int32_t, uint32_t, const void*);
typedef void     (*PFN_vkCmdResolveImage2)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdCopyQueryPoolResults)(VkCommandBuffer, VkQueryPool, uint32_t, uint32_t, VkBuffer, uint64_t, uint64_t, uint32_t);
typedef void     (*PFN_vkCmdClearColorImage)(VkCommandBuffer, VkImage, int32_t, const void*, uint32_t, const void*);
typedef void     (*PFN_vkCmdClearDepthStencilImage)(VkCommandBuffer, VkImage, int32_t, const void*, uint32_t, const void*);
typedef void     (*PFN_vkCmdBeginRenderPass)(VkCommandBuffer, const void*, uint32_t);
typedef void     (*PFN_vkCmdBeginRenderPass2)(VkCommandBuffer, const void*, const void*);
typedef void     (*PFN_vkCmdBeginRendering)(VkCommandBuffer, const void*);
typedef void     (*PFN_vkCmdDispatch)(VkCommandBuffer, uint32_t, uint32_t, uint32_t);
typedef void     (*PFN_vkCmdDispatchIndirect)(VkCommandBuffer, VkBuffer, uint64_t);
typedef void     (*PFN_vkCmdExecuteCommands)(VkCommandBuffer, uint32_t, const VkCommandBuffer*);
typedef void     (*PFN_vkCmdSetEvent)(VkCommandBuffer, VkEvent, uint32_t);
typedef void     (*PFN_vkCmdSetEvent2)(VkCommandBuffer, VkEvent, const void*);
typedef void     (*PFN_vkCmdWaitEvents)(VkCommandBuffer, uint32_t, const VkEvent*, uint32_t, uint32_t, uint32_t, const VkMemoryBarrier*, uint32_t, const VkBufferMemoryBarrier*, uint32_t, const VkImageMemoryBarrier*);
typedef void     (*PFN_vkCmdWaitEvents2)(VkCommandBuffer, uint32_t, const VkEvent*, const void*);
typedef void     (*PFN_vkCmdResetEvent)(VkCommandBuffer, VkEvent, uint32_t);
typedef void     (*PFN_vkCmdResetEvent2)(VkCommandBuffer, VkEvent, uint64_t);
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
static int g_mode = 1;           /* 1=exclusive (v6.2 default), 0=sync, 2=skip */
static int g_null_pcache = 1;    /* v6.2: persistent private VkPipelineCache for VK_NULL_HANDLE (FSR 3.1.4) */
static int g_no_fse = 1;         /* v6.2: VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT (zero OSD black flashes) */
static int g_async_submit = 1;
static int g_no_diag = 1;
static int g_opt_barriers = 1;   /* v6.2: 1=spec-clean Patterns 1-4 (default), 0=off */
static int g_no_bloom = 0;       /* opt-in DX12 Bloom-parity skip */
static int g_opt_copy_batch = 1; /* multi-bucket vkCmdCopyBuffer coalescing & contiguous merge */
static int g_opt_t2t = 1;        /* byte-range hazard-tracked T2T barrier elision */
static int g_opt_wait_stage = 1; /* swapchain acquire wait-stage narrowing (0x1C00) */
static int g_fix_fs_res = 1;     /* Ghost-immune fullscreen resolution-switch & Alt-Tab recovery */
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
        g_null_pcache    = env_bool("INTEL_NULL_PCACHE", 1);
        g_no_fse         = env_bool("INTEL_NO_FSE", 1);
        g_async_submit   = env_bool("INTEL_ASYNC_SUBMIT", 1);
        g_no_diag        = env_bool("INTEL_NO_DIAG", 1);
        g_no_bloom       = env_bool("INTEL_NO_BLOOM", 0);
        g_opt_copy_batch = env_bool("INTEL_OPT_COPY_BATCH", 1);
        g_opt_t2t        = env_bool("INTEL_OPT_T2T", 1);
        g_opt_wait_stage = env_bool("INTEL_OPT_WAIT_STAGE", 1);
        g_fix_fs_res     = env_bool("INTEL_FIX_FS_RES", 1);
        my_memzero(buf, sizeof(buf));
        if (GetEnvironmentVariableA("INTEL_OPT_BARRIERS", buf, sizeof(buf)) > 0) {
            if (buf[0] == '0' || my_stricmp(buf, "false") == 0 || my_stricmp(buf, "off") == 0) g_opt_barriers = 0;
            else if (buf[0] == '1' || buf[0] == '2' || my_stricmp(buf, "true") == 0 || my_stricmp(buf, "on") == 0) g_opt_barriers = 1;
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
#define MAX_PCACHES 64
#define MAX_CMD_POOLS 128
#define NULL_PCACHE_MAX_BYTES (32u * 1024u * 1024u)

typedef struct {
    VkPipelineCache cache;
    SRWLOCK lock;
} PcacheSlot;

typedef struct {
    VkCommandPool pool;
    uint8_t is_gfx;
} CmdPoolSlot;

typedef struct InstanceEntry {
    void* key; VkInstance instance;
    int has_surface_caps2;
    PFN_vkGetInstanceProcAddr next_gipa;
    PFN_vkDestroyInstance next_destroy_instance;
    PFN_vkEnumerateDeviceExtensionProperties next_enum_dev_ext;
    PFN_vkGetPhysicalDeviceFormatProperties next_get_fmt_props;
    PFN_vkGetPhysicalDeviceFormatProperties2 next_get_fmt_props2;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties next_get_qfam_props;
    PFN_vkCreateWin32SurfaceKHR next_create_win32_surface;
    PFN_vkDestroySurfaceKHR next_destroy_surface;
} InstanceEntry;

typedef struct DeviceEntry {
    /* Hot fields packed at top of struct (first cache lines) */
    void* key; VkDevice device; VkInstance instance;
    int has_fse_ext;
    int has_swapchain_ext;
    int all_qfam_gfx;          /* 1 if ALL queue families have VK_QUEUE_GRAPHICS_BIT (Intel Iris Xe) */
    uint32_t qfam_gfx_mask;
    uint32_t gfx_extra_stages; /* optional GEOMETRY (0x40) | TESSELLATION (0x30) if enabled */
    PFN_vkCmdPipelineBarrier next_cmd_pipeline_barrier;
    PFN_vkCmdCopyBuffer next_cpyb;
    PFN_vkUpdateDescriptorSets next_update_descriptor_sets;
    PFN_vkQueueSubmit next_qsub;
    PFN_vkAcquireNextImageKHR next_acq;
    PFN_vkBeginCommandBuffer next_bcb;
    PFN_vkEndCommandBuffer next_ecb;
    PFN_vkResetCommandBuffer next_rcb;
    PFN_vkCmdBeginRenderPass next_brp;
    PFN_vkCmdDispatch next_disp;
    PFN_vkCmdDispatchIndirect next_dispi;
    PFN_vkCmdExecuteCommands next_exec;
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
    PFN_vkCreateCommandPool next_create_cmd_pool;
    PFN_vkDestroyCommandPool next_destroy_cmd_pool;
    PFN_vkResetCommandPool next_reset_cmd_pool;
    PFN_vkAllocateCommandBuffers next_alloc_cbs;
    PFN_vkFreeCommandBuffers next_free_cbs;
    PFN_vkCmdPipelineBarrier2 next_cmd_pipeline_barrier2;
    PFN_vkCmdPipelineBarrier2 next_cmd_pipeline_barrier2_khr;
    PFN_vkCmdCopyBuffer2 next_cpyb2;
    PFN_vkCmdCopyBuffer2 next_cpyb2_khr;
    PFN_vkCmdFillBuffer next_fillb;
    PFN_vkCmdUpdateBuffer next_updb;
    PFN_vkCmdCopyBufferToImage next_b2i;
    PFN_vkCmdCopyBufferToImage2 next_b2i2;
    PFN_vkCmdCopyBufferToImage2 next_b2i2_khr;
    PFN_vkCmdCopyImageToBuffer next_i2b;
    PFN_vkCmdCopyImageToBuffer2 next_i2b2;
    PFN_vkCmdCopyImageToBuffer2 next_i2b2_khr;
    PFN_vkCmdCopyImage next_cimg;
    PFN_vkCmdCopyImage2 next_cimg2;
    PFN_vkCmdCopyImage2 next_cimg2_khr;
    PFN_vkCmdBlitImage next_blit;
    PFN_vkCmdBlitImage2 next_blit2;
    PFN_vkCmdBlitImage2 next_blit2_khr;
    PFN_vkCmdResolveImage next_resolve;
    PFN_vkCmdResolveImage2 next_resolve2;
    PFN_vkCmdResolveImage2 next_resolve2_khr;
    PFN_vkCmdCopyQueryPoolResults next_copy_qpr;
    PFN_vkCmdClearColorImage next_clrc;
    PFN_vkCmdClearDepthStencilImage next_clrds;
    PFN_vkCmdBeginRenderPass2 next_brp2;
    PFN_vkCmdBeginRenderPass2 next_brp2_khr;
    PFN_vkCmdBeginRendering next_brend;
    PFN_vkCmdBeginRendering next_brend_khr;
    PFN_vkCmdSetEvent next_set_ev;
    PFN_vkCmdSetEvent2 next_set_ev2;
    PFN_vkCmdSetEvent2 next_set_ev2_khr;
    PFN_vkCmdWaitEvents next_wait_ev;
    PFN_vkCmdWaitEvents2 next_wait_ev2;
    PFN_vkCmdWaitEvents2 next_wait_ev2_khr;
    PFN_vkCmdResetEvent next_rst_ev;
    PFN_vkCmdResetEvent2 next_rst_ev2;
    PFN_vkCmdResetEvent2 next_rst_ev2_khr;
    PFN_vkCreateSwapchainKHR next_create_swapchain;
    PFN_vkDestroySwapchainKHR next_destroy_swapchain;
    SRWLOCK pcache_lock;
    PcacheSlot pcaches[MAX_PCACHES];
    VkPipelineCache null_pcache;
    SRWLOCK null_pcache_lock;
    volatile int null_pcache_dirty;
    volatile int null_pcache_hit_logged;
    size_t null_pcache_saved_sz;
    char null_pcache_path[320];
    SRWLOCK pool_lock;
    CmdPoolSlot cmd_pools[MAX_CMD_POOLS];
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

__attribute__((noinline)) static DeviceEntry* find_device_slow(void* key) {
    AcquireSRWLockShared(&g_table_lock);
    for (int i = 0; i < MAX_SLOTS; ++i) {
        if (g_devices[i].key == key) { ReleaseSRWLockShared(&g_table_lock); return &g_devices[i]; }
    }
    ReleaseSRWLockShared(&g_table_lock);
    return (DeviceEntry*)0;
}

static inline DeviceEntry* find_device(void* key) {
    DeviceEntry* p = __atomic_load_n(&g_primary_dev, __ATOMIC_ACQUIRE);
    if (__builtin_expect(p != (DeviceEntry*)0 && p->key == key, 1)) return p;
    return find_device_slow(key);
}

/* --- Persistent Private VkPipelineCache Helpers (Fix #1 / FSR 3.1.4) --- */
static int build_null_pcache_path(char* out, size_t cap) {
    char base[260];
    my_memzero(base, sizeof(base));
    if (GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof(base)) > 0) {
        char dir[300];
        my_memzero(dir, sizeof(dir));
        if (my_str_copy(dir, sizeof(dir), base) &&
            my_str_append(dir, sizeof(dir), "\\BeamNG\\BeamNG.drive\\current\\temp\\shaders")) {
            uint32_t attr = GetFileAttributesA(dir);
            if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if (my_str_copy(out, cap, dir) && my_str_append(out, cap, "\\intel_vk_null_pcache.bin")) {
                    return 1;
                }
            }
        }
    }
    my_memzero(base, sizeof(base));
    if (GetEnvironmentVariableA("TEMP", base, sizeof(base)) > 0) {
        size_t len = my_strlen(base);
        while (len > 0 && (base[len - 1] == '\\' || base[len - 1] == '/')) base[--len] = '\0';
        if (my_str_copy(out, cap, base) && my_str_append(out, cap, "\\intel_vk_null_pcache.bin")) {
            return 1;
        }
    }
    out[0] = '\0';
    return 0;
}

static VkPipelineCache create_null_pcache(VkDevice dev, PFN_vkCreatePipelineCache fpCreate,
                                          const char* path, size_t* out_loaded_sz) {
    if (out_loaded_sz) *out_loaded_sz = 0;
    if (!fpCreate) return VK_NULL_HANDLE;
    void* blob = (void*)0;
    size_t blob_sz = 0;

    if (path && path[0]) {
        void* h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, (void*)0,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, (void*)0);
        if (h != INVALID_HANDLE_VALUE) {
            int64_t fsz = 0;
            if (GetFileSizeEx(h, &fsz) && fsz > 0 && (uint64_t)fsz <= NULL_PCACHE_MAX_BYTES) {
                blob = VirtualAlloc((void*)0, (size_t)fsz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                if (blob) {
                    size_t total = 0;
                    uint8_t* p = (uint8_t*)blob;
                    while (total < (size_t)fsz) {
                        uint32_t want = (uint32_t)((size_t)fsz - total);
                        uint32_t got = 0;
                        if (!ReadFile(h, p + total, want, &got, (void*)0) || got == 0) break;
                        total += got;
                    }
                    if (total == (size_t)fsz) {
                        blob_sz = total;
                    } else {
                        VirtualFree(blob, 0, MEM_RELEASE);
                        blob = (void*)0;
                    }
                }
            }
            CloseHandle(h);
        }
    }

    VkPipelineCache pc = VK_NULL_HANDLE;
    VkPipelineCacheCreateInfo ci;
    my_memzero(&ci, sizeof(ci));
    ci.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    ci.initialDataSize = blob_sz;
    ci.pInitialData = blob;

    VkResult r = fpCreate(dev, &ci, (const void*)0, &pc);
    if (r == VK_SUCCESS && pc != VK_NULL_HANDLE) {
        if (out_loaded_sz) *out_loaded_sz = blob_sz;
        layer_log(blob_sz > 0 ? "null_pcache: loaded persistent blob" : "null_pcache: created fresh cache");
    } else if (blob_sz > 0) {
        ci.initialDataSize = 0;
        ci.pInitialData = (const void*)0;
        pc = VK_NULL_HANDLE;
        r = fpCreate(dev, &ci, (const void*)0, &pc);
        if (r == VK_SUCCESS && pc != VK_NULL_HANDLE) {
            layer_log("null_pcache: blob rejected, created fresh cache");
        } else {
            pc = VK_NULL_HANDLE;
        }
    } else {
        pc = VK_NULL_HANDLE;
    }

    if (blob) VirtualFree(blob, 0, MEM_RELEASE);
    return pc;
}

static int save_null_pcache_blob(VkDevice dev, VkPipelineCache pc, const char* path,
                                 PFN_vkGetPipelineCacheData fpGetData, size_t* io_saved_sz) {
    if (pc == VK_NULL_HANDLE || !path || !path[0] || !fpGetData) {
        layer_log("null_pcache: save skipped (missing handle/path/fn)");
        return 0;
    }
    size_t sz = 0;
    VkResult r = fpGetData(dev, pc, &sz, (void*)0);
    if (r != VK_SUCCESS) {
        layer_log("null_pcache: save skipped (vkGetPipelineCacheData size query failed)");
        return 0;
    }
    if (sz == 0) {
        layer_log("null_pcache: save skipped (size == 0)");
        return 0;
    }
    if (sz > NULL_PCACHE_MAX_BYTES) {
        layer_log("null_pcache: save skipped (size > 32 MiB cap)");
        return 0;
    }
    if (io_saved_sz && *io_saved_sz > 0 && sz == *io_saved_sz) {
        layer_log("null_pcache: unchanged (skipped redundant save)");
        return 1;
    }
    void* buf = VirtualAlloc((void*)0, sz, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!buf) {
        layer_log("null_pcache: save skipped (VirtualAlloc failed)");
        return 0;
    }
    int saved = 0;
    size_t cap = sz;
    r = fpGetData(dev, pc, &cap, buf);
    if (r == VK_SUCCESS && cap > 0 && cap <= sz) {
        char tmp_path[328];
        my_memzero(tmp_path, sizeof(tmp_path));
        if (my_str_copy(tmp_path, sizeof(tmp_path), path) &&
            my_str_append(tmp_path, sizeof(tmp_path), ".tmp")) {
            void* h = CreateFileA(tmp_path, GENERIC_WRITE, 0, (void*)0,
                                  CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, (void*)0);
            if (h != INVALID_HANDLE_VALUE) {
                size_t written_total = 0;
                const uint8_t* p = (const uint8_t*)buf;
                while (written_total < cap) {
                    uint32_t chunk = (uint32_t)(cap - written_total);
                    uint32_t wrote = 0;
                    if (!WriteFile(h, p + written_total, chunk, &wrote, (void*)0) || wrote == 0) break;
                    written_total += wrote;
                }
                CloseHandle(h);
                if (written_total == cap && MoveFileExA(tmp_path, path, MOVEFILE_REPLACE_EXISTING)) {
                    if (io_saved_sz) *io_saved_sz = cap;
                    layer_log("null_pcache: saved persistent blob");
                    saved = 1;
                } else {
                    DeleteFileA(tmp_path);
                    layer_log("null_pcache: save failed (WriteFile/MoveFileExA)");
                }
            } else {
                layer_log("null_pcache: save failed (CreateFileA tmp)");
            }
        }
    } else {
        layer_log("null_pcache: save failed (vkGetPipelineCacheData read)");
    }
    VirtualFree(buf, 0, MEM_RELEASE);
    return saved;
}

static void save_null_pcache_if_dirty(DeviceEntry* e, VkDevice dev) {
    if (!e || e->null_pcache == VK_NULL_HANDLE) return;
    if (!__atomic_load_n(&e->null_pcache_dirty, __ATOMIC_ACQUIRE)) return;
    AcquireSRWLockExclusive(&e->null_pcache_lock);
    if (__atomic_load_n(&e->null_pcache_dirty, __ATOMIC_ACQUIRE)) {
        if (save_null_pcache_blob(dev, e->null_pcache, e->null_pcache_path,
                                  e->next_get_pipeline_cache_data, &e->null_pcache_saved_sz)) {
            __atomic_store_n(&e->null_pcache_dirty, 0, __ATOMIC_RELEASE);
        }
    }
    ReleaseSRWLockExclusive(&e->null_pcache_lock);
}

/* --- Fix #6 + #8: Command Buffer Metadata (pool + is_gfx) --- */
#define CB_META_SLOTS 1024
typedef struct {
    VkCommandBuffer cb;
    VkCommandPool pool;
    void* dev_key;
    uint8_t is_gfx;
} CbMeta;

static SRWLOCK g_cb_meta_lock = SRWLOCK_INIT;
static CbMeta  g_cb_meta[CB_META_SLOTS];

static void cb_meta_add_batch(uint32_t count, const VkCommandBuffer* cbs,
                              VkCommandPool pool, void* dev_key, uint8_t is_gfx) {
    if (!cbs || count == 0) return;
    AcquireSRWLockExclusive(&g_cb_meta_lock);
    for (uint32_t n = 0; n < count; ++n) {
        VkCommandBuffer cb = cbs[n];
        if (!cb) continue;
        uint32_t h = (uint32_t)(((uintptr_t)cb >> 4) ^ ((uintptr_t)cb >> 12)) & (CB_META_SLOTS - 1);
        int free_idx = -1;
        for (uint32_t k = 0; k < CB_META_SLOTS; ++k) {
            uint32_t i = (h + k) & (CB_META_SLOTS - 1);
            if (g_cb_meta[i].cb == cb) {
                g_cb_meta[i].pool = pool;
                g_cb_meta[i].dev_key = dev_key;
                g_cb_meta[i].is_gfx = is_gfx;
                free_idx = -2;
                break;
            }
            if (free_idx == -1 && g_cb_meta[i].cb == (VkCommandBuffer)0) free_idx = (int)i;
        }
        if (free_idx >= 0) {
            g_cb_meta[free_idx].cb = cb;
            g_cb_meta[free_idx].pool = pool;
            g_cb_meta[free_idx].dev_key = dev_key;
            g_cb_meta[free_idx].is_gfx = is_gfx;
        }
    }
    ReleaseSRWLockExclusive(&g_cb_meta_lock);
}

static void cb_meta_lookup(VkCommandBuffer cb, VkCommandPool* out_pool, uint8_t* out_is_gfx) {
    *out_pool = VK_NULL_HANDLE;
    *out_is_gfx = 0;
    if (!cb) return;
    uint32_t h = (uint32_t)(((uintptr_t)cb >> 4) ^ ((uintptr_t)cb >> 12)) & (CB_META_SLOTS - 1);
    AcquireSRWLockShared(&g_cb_meta_lock);
    for (uint32_t k = 0; k < CB_META_SLOTS; ++k) {
        uint32_t i = (h + k) & (CB_META_SLOTS - 1);
        if (g_cb_meta[i].cb == cb) {
            *out_pool = g_cb_meta[i].pool;
            *out_is_gfx = g_cb_meta[i].is_gfx;
            break;
        }
    }
    ReleaseSRWLockShared(&g_cb_meta_lock);
}

__attribute__((noinline)) static int cb_meta_is_gfx(VkCommandBuffer cb) {
    VkCommandPool p = VK_NULL_HANDLE;
    uint8_t gfx = 0;
    cb_meta_lookup(cb, &p, &gfx);
    return (int)gfx;
}

static void cb_meta_remove_batch(uint32_t count, const VkCommandBuffer* cbs) {
    if (!cbs || count == 0) return;
    AcquireSRWLockExclusive(&g_cb_meta_lock);
    for (uint32_t n = 0; n < count; ++n) {
        VkCommandBuffer cb = cbs[n];
        if (!cb) continue;
        uint32_t h = (uint32_t)(((uintptr_t)cb >> 4) ^ ((uintptr_t)cb >> 12)) & (CB_META_SLOTS - 1);
        for (uint32_t k = 0; k < CB_META_SLOTS; ++k) {
            uint32_t i = (h + k) & (CB_META_SLOTS - 1);
            if (g_cb_meta[i].cb == cb) {
                g_cb_meta[i].cb = (VkCommandBuffer)0;
                g_cb_meta[i].pool = VK_NULL_HANDLE;
                g_cb_meta[i].dev_key = (void*)0;
                g_cb_meta[i].is_gfx = 0;
                break;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_cb_meta_lock);
}

static void cb_meta_remove_pool(VkCommandPool pool) {
    if (!pool) return;
    AcquireSRWLockExclusive(&g_cb_meta_lock);
    for (uint32_t i = 0; i < CB_META_SLOTS; ++i) {
        if (g_cb_meta[i].pool == pool) {
            g_cb_meta[i].cb = (VkCommandBuffer)0;
            g_cb_meta[i].pool = VK_NULL_HANDLE;
            g_cb_meta[i].dev_key = (void*)0;
            g_cb_meta[i].is_gfx = 0;
        }
    }
    ReleaseSRWLockExclusive(&g_cb_meta_lock);
}

static void cb_meta_remove_device(void* dev_key) {
    if (!dev_key) return;
    AcquireSRWLockExclusive(&g_cb_meta_lock);
    for (uint32_t i = 0; i < CB_META_SLOTS; ++i) {
        if (g_cb_meta[i].dev_key == dev_key) {
            g_cb_meta[i].cb = (VkCommandBuffer)0;
            g_cb_meta[i].pool = VK_NULL_HANDLE;
            g_cb_meta[i].dev_key = (void*)0;
            g_cb_meta[i].is_gfx = 0;
        }
    }
    ReleaseSRWLockExclusive(&g_cb_meta_lock);
}

/* --- Fix #8: Lazy Per-CB CopyBuffer Batcher + T2T Tracker (1 KiB Key Table + 128-bit Bitmask) --- */
#define CB_SLOTS 128
#define MAX_BUCKETS 4
#define MAX_B_REGS 96
#define MAX_RANGES 192
typedef struct { VkBuffer buf; uint64_t s, e; } BufRange;
typedef struct { VkBuffer src, dst; uint32_t n; VkBufferCopy regs[MAX_B_REGS]; } CopyBucket;
typedef struct {
    VkCommandBuffer cb;
    uint8_t is_gfx;
    uint32_t pending_t2t, pending_dep, pending_src_access, dirty_non_cpyb;
    uint32_t n_writes, n_reads;
    uint32_t n_buckets;
    BufRange writes[MAX_RANGES];
    BufRange reads[MAX_RANGES];
    CopyBucket bkt[MAX_BUCKETS];
} CbTrack;

static SRWLOCK         g_cb_lock = SRWLOCK_INIT;
static uint64_t        g_cb_used[2];          /* 128-bit active bitmask (16 bytes) */
static VkCommandBuffer g_cb_keys[CB_SLOTS];   /* 1 KiB compact lookup keys */
static VkCommandPool   g_cb_pools[CB_SLOTS];  /* 1 KiB compact pool handles */
static void*           g_cb_devs[CB_SLOTS];   /* 1 KiB compact device keys */
static CbTrack         g_cbs[CB_SLOTS];       /* heavy payload, touched ONLY on key hit */

static inline CbTrack* find_cb_slot_fast(VkCommandBuffer cb) {
    uint64_t m0 = __atomic_load_n(&g_cb_used[0], __ATOMIC_ACQUIRE);
    uint64_t m1 = __atomic_load_n(&g_cb_used[1], __ATOMIC_ACQUIRE);
    if (__builtin_expect((m0 | m1) == 0ULL, 1)) return (CbTrack*)0;
    while (m0) {
        uint32_t i = (uint32_t)__builtin_ctzll(m0);
        m0 &= (m0 - 1ULL);
        if (__atomic_load_n(&g_cb_keys[i], __ATOMIC_ACQUIRE) == cb) return &g_cbs[i];
    }
    while (m1) {
        uint32_t i = 64u + (uint32_t)__builtin_ctzll(m1);
        m1 &= (m1 - 1ULL);
        if (__atomic_load_n(&g_cb_keys[i], __ATOMIC_ACQUIRE) == cb) return &g_cbs[i];
    }
    return (CbTrack*)0;
}

__attribute__((noinline)) static CbTrack* alloc_cb_slot(VkCommandBuffer cb, DeviceEntry* e) {
    if (!cb) return (CbTrack*)0;
    VkCommandPool pool = VK_NULL_HANDLE;
    uint8_t is_gfx = (e && e->all_qfam_gfx) ? 1u : 0u;
    if (!is_gfx) {
        cb_meta_lookup(cb, &pool, &is_gfx);
    } else {
        uint8_t tmp_gfx = 0;
        cb_meta_lookup(cb, &pool, &tmp_gfx);
    }
    void* dev_key = e ? e->key : get_dispatch_key(cb);

    AcquireSRWLockExclusive(&g_cb_lock);
    /* Re-check active bits in case already allocated */
    uint64_t m0 = g_cb_used[0], m1 = g_cb_used[1];
    while (m0) {
        uint32_t i = (uint32_t)__builtin_ctzll(m0);
        m0 &= (m0 - 1ULL);
        if (g_cb_keys[i] == cb) { ReleaseSRWLockExclusive(&g_cb_lock); return &g_cbs[i]; }
    }
    while (m1) {
        uint32_t i = 64u + (uint32_t)__builtin_ctzll(m1);
        m1 &= (m1 - 1ULL);
        if (g_cb_keys[i] == cb) { ReleaseSRWLockExclusive(&g_cb_lock); return &g_cbs[i]; }
    }
    int idx = -1;
    uint64_t f0 = ~g_cb_used[0];
    if (f0) {
        idx = __builtin_ctzll(f0);
    } else {
        uint64_t f1 = ~g_cb_used[1];
        if (f1) idx = 64 + __builtin_ctzll(f1);
    }
    if (idx < 0) {
        ReleaseSRWLockExclusive(&g_cb_lock);
        return (CbTrack*)0;
    }
    CbTrack* t = &g_cbs[idx];
    t->cb = cb;
    t->is_gfx = is_gfx;
    t->pending_t2t = 0; t->pending_dep = 0; t->pending_src_access = 0x1000u;
    t->dirty_non_cpyb = 0; t->n_writes = 0; t->n_reads = 0; t->n_buckets = 0;
    g_cb_pools[idx] = pool;
    g_cb_devs[idx] = dev_key;
    __atomic_store_n(&g_cb_keys[idx], cb, __ATOMIC_RELEASE);
    __atomic_fetch_or(&g_cb_used[idx >> 6], 1ULL << (idx & 63), __ATOMIC_RELEASE);
    ReleaseSRWLockExclusive(&g_cb_lock);
    return t;
}

__attribute__((noinline)) static void release_cb_slot_slow(VkCommandBuffer cb) {
    AcquireSRWLockExclusive(&g_cb_lock);
    for (uint32_t w = 0; w < 2u; ++w) {
        uint64_t m = g_cb_used[w];
        while (m) {
            uint32_t b = (uint32_t)__builtin_ctzll(m);
            m &= (m - 1ULL);
            uint32_t i = (w << 6) | b;
            if (g_cb_keys[i] == cb) {
                __atomic_fetch_and(&g_cb_used[w], ~(1ULL << b), __ATOMIC_RELEASE);
                __atomic_store_n(&g_cb_keys[i], (VkCommandBuffer)0, __ATOMIC_RELEASE);
                g_cb_pools[i] = VK_NULL_HANDLE;
                g_cb_devs[i] = (void*)0;
                g_cbs[i].cb = (VkCommandBuffer)0;
                g_cbs[i].pending_t2t = 0; g_cbs[i].n_writes = 0; g_cbs[i].n_reads = 0;
                g_cbs[i].dirty_non_cpyb = 0; g_cbs[i].n_buckets = 0;
                ReleaseSRWLockExclusive(&g_cb_lock);
                return;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_cb_lock);
}

static inline void release_cb_slot(VkCommandBuffer cb) {
    if (__builtin_expect(find_cb_slot_fast(cb) != (CbTrack*)0, 0)) {
        release_cb_slot_slow(cb);
    }
}

static void release_cb_slots_for_pool(VkCommandPool pool) {
    if (!pool) return;
    uint64_t m0 = __atomic_load_n(&g_cb_used[0], __ATOMIC_ACQUIRE);
    uint64_t m1 = __atomic_load_n(&g_cb_used[1], __ATOMIC_ACQUIRE);
    if (__builtin_expect((m0 | m1) == 0ULL, 1)) return;
    int any = 0;
    while (m0) {
        uint32_t i = (uint32_t)__builtin_ctzll(m0);
        m0 &= (m0 - 1ULL);
        if (g_cb_pools[i] == pool) { any = 1; break; }
    }
    if (!any) {
        while (m1) {
            uint32_t i = 64u + (uint32_t)__builtin_ctzll(m1);
            m1 &= (m1 - 1ULL);
            if (g_cb_pools[i] == pool) { any = 1; break; }
        }
    }
    if (!any) return;

    AcquireSRWLockExclusive(&g_cb_lock);
    for (uint32_t w = 0; w < 2u; ++w) {
        uint64_t m = g_cb_used[w];
        while (m) {
            uint32_t b = (uint32_t)__builtin_ctzll(m);
            m &= (m - 1ULL);
            uint32_t i = (w << 6) | b;
            if (g_cb_pools[i] == pool) {
                __atomic_fetch_and(&g_cb_used[w], ~(1ULL << b), __ATOMIC_RELEASE);
                __atomic_store_n(&g_cb_keys[i], (VkCommandBuffer)0, __ATOMIC_RELEASE);
                g_cb_pools[i] = VK_NULL_HANDLE;
                g_cb_devs[i] = (void*)0;
                g_cbs[i].cb = (VkCommandBuffer)0;
                g_cbs[i].pending_t2t = 0; g_cbs[i].n_writes = 0; g_cbs[i].n_reads = 0;
                g_cbs[i].dirty_non_cpyb = 0; g_cbs[i].n_buckets = 0;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_cb_lock);
}

static void release_cb_slots_for_device(void* dev_key) {
    if (!dev_key) return;
    uint64_t m0 = __atomic_load_n(&g_cb_used[0], __ATOMIC_ACQUIRE);
    uint64_t m1 = __atomic_load_n(&g_cb_used[1], __ATOMIC_ACQUIRE);
    if ((m0 | m1) == 0ULL) return;
    AcquireSRWLockExclusive(&g_cb_lock);
    for (uint32_t w = 0; w < 2u; ++w) {
        uint64_t m = g_cb_used[w];
        while (m) {
            uint32_t b = (uint32_t)__builtin_ctzll(m);
            m &= (m - 1ULL);
            uint32_t i = (w << 6) | b;
            if (g_cb_devs[i] == dev_key) {
                __atomic_fetch_and(&g_cb_used[w], ~(1ULL << b), __ATOMIC_RELEASE);
                __atomic_store_n(&g_cb_keys[i], (VkCommandBuffer)0, __ATOMIC_RELEASE);
                g_cb_pools[i] = VK_NULL_HANDLE;
                g_cb_devs[i] = (void*)0;
                g_cbs[i].cb = (VkCommandBuffer)0;
                g_cbs[i].pending_t2t = 0; g_cbs[i].n_writes = 0; g_cbs[i].n_reads = 0;
                g_cbs[i].dirty_non_cpyb = 0; g_cbs[i].n_buckets = 0;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_cb_lock);
}

__attribute__((noinline)) static void flush_copy_buckets_slow(DeviceEntry* e, CbTrack* t) {
    for (uint32_t i = 0; i < t->n_buckets; ++i) {
        if (t->bkt[i].n > 0) e->next_cpyb(t->cb, t->bkt[i].src, t->bkt[i].dst, t->bkt[i].n, t->bkt[i].regs);
    }
    t->n_buckets = 0;
}

static inline void flush_copy_buckets(DeviceEntry* e, CbTrack* t) {
    if (t && __builtin_expect(t->n_buckets != 0, 0)) {
        flush_copy_buckets_slow(e, t);
    }
}

static inline void emit_t2t_now(DeviceEntry* e, VkCommandBuffer cb, uint32_t dep, uint32_t src_acc) {
    VkMemoryBarrier mb = { 46, (const void*)0, src_acc ? src_acc : 0x1000u, 0x1000u };
    e->next_cmd_pipeline_barrier(cb, 0x1000u, 0x1000u, dep, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
}

__attribute__((noinline)) static void flush_cb_all_slow(DeviceEntry* e, CbTrack* t) {
    if (t->n_buckets) flush_copy_buckets_slow(e, t);
    if (t->pending_t2t) {
        emit_t2t_now(e, t->cb, t->pending_dep, t->pending_src_access);
        t->pending_t2t = 0;
        t->pending_src_access = 0x1000u;
    }
    t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
}

static inline void flush_cb_all(DeviceEntry* e, CbTrack* t) {
    if (!t) return;
    if (__builtin_expect(t->n_buckets != 0 || t->pending_t2t != 0, 0)) {
        flush_cb_all_slow(e, t);
    } else {
        t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
    }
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
        /* Read-guarded CAS: 0 atomic RMW bus locks on misses */
        if (__atomic_load_n(&g_acq_sems[i], __ATOMIC_ACQUIRE) == s) {
            VkSemaphore exp = s;
            if (__atomic_compare_exchange_n(&g_acq_sems[i], &exp, (VkSemaphore)0, 0,
                                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                return 1;
            }
        }
    }
    return 0;
}

static void clear_acq_sems(void) {
    for (uint32_t i = 0; i < ACQ_SEM_SLOTS; ++i) {
        __atomic_store_n(&g_acq_sems[i], (VkSemaphore)0, __ATOMIC_RELEASE);
    }
}

/* --- Fix #9: Rebuilt Ghost-Immune Fullscreen Resolution-Switch & Alt-Tab Recovery --- */
#define MAX_SURFACES 16
typedef struct {
    VkSurfaceKHR surface;
    VkInstance instance;
    void* hwnd;
} SurfaceSlot;

typedef struct {
    volatile int active;
    volatile int applied;
    int was_fg;
    int seen_fg;
    VkInstance instance;
    VkDevice device;
    VkSwapchainKHR swapchain;
    VkSurfaceKHR surface;
    void* hwnd;
    uint32_t w, h, hz;
    uint32_t nat_w, nat_h, nat_hz;
    uint32_t mismatch_since;
    uint32_t last_apply_ms;
    uint32_t last_fg_regain_ms;
    uint32_t lost_fg_since;
    uint32_t regain_since;
    uint32_t fg_stable_since;
    uint32_t auto_recoveries;
    int was_iconic;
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

static int wcs_eq_ascii(const uint16_t* w, const char* a) {
    while (*w && *a) {
        if (*w != (uint16_t)(unsigned char)*a) return 0;
        w++; a++;
    }
    return (*w == 0 && *a == 0);
}

static void fs_record_surface(VkInstance inst, VkSurfaceKHR surf, void* hwnd) {
    if (!surf || !hwnd) return;
    AcquireSRWLockExclusive(&g_fs_lock);
    for (int i = 0; i < MAX_SURFACES; ++i) {
        if (g_surfaces[i].surface == surf || g_surfaces[i].surface == 0) {
            g_surfaces[i].surface = surf;
            g_surfaces[i].instance = inst;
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

static int fs_is_ghost_hwnd(void* hwnd) {
    if (!hwnd) return 0;
    uint16_t cls[64];
    my_memzero(cls, sizeof(cls));
    if (GetClassNameW(hwnd, cls, 64) > 0) {
        if (wcs_eq_ascii(cls, "Ghost")) return 1;
    }
    return 0;
}

static void fs_apply_mode_locked(void) {
    const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
    DEVMODEW_Min cur;
    my_memzero(&cur, sizeof(cur));
    cur.dmSize = (uint16_t)sizeof(cur);
    int need_switch = 1;
    if (EnumDisplaySettingsW(dev, ENUM_CURRENT_SETTINGS_W, &cur)) {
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
        int32_t r = ChangeDisplaySettingsExW(dev, &dm, (void*)0, 0, (void*)0);
        if (r == 0) {
            __atomic_store_n(&g_fs.applied, 1, __ATOMIC_RELEASE);
            g_fs.last_apply_ms = GetTickCount();
            layer_log("fs_fix: applied dynamic display mode");
        }
    } else {
        __atomic_store_n(&g_fs.applied, 1, __ATOMIC_RELEASE);
    }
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
    if (!__atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE) && !g_fs.active) return;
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
    __atomic_store_n(&g_fs.applied, 0, __ATOMIC_RELEASE);
}

static int32_t fs_unhandled_exception(void* ep) {
    if (__atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE) || __atomic_load_n(&g_fs.active, __ATOMIC_ACQUIRE)) {
        const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
        ChangeDisplaySettingsExW(dev, (DEVMODEW_Min*)0, (void*)0, 0, (void*)0);
        __atomic_store_n(&g_fs.applied, 0, __ATOMIC_RELEASE);
    }
    return g_prev_uef ? g_prev_uef(ep) : 0;
}

static void fs_ensure_crash_guard(void) {
    int exp = 0;
    if (__atomic_compare_exchange_n(&g_uef_installed, &exp, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        g_prev_uef = SetUnhandledExceptionFilter(fs_unhandled_exception);
    }
}

static int fs_is_task_view_immediate_cls(const uint16_t* cls) {
    return wcs_eq_ascii(cls, "ForegroundStaging") ||
           wcs_eq_ascii(cls, "XamlExplorerHostIslandWindow") ||
           wcs_eq_ascii(cls, "MultitaskingViewFrame") ||
           wcs_eq_ascii(cls, "TaskSwitcherWnd");
}

static int fs_is_shell_switcher_cls(const uint16_t* cls) {
    return fs_is_task_view_immediate_cls(cls) ||
           wcs_eq_ascii(cls, "Shell_TrayWnd") ||
           wcs_eq_ascii(cls, "Shell_SecondaryTrayWnd") ||
           wcs_eq_ascii(cls, "ControlCenterWindow");
}

static int fs_is_task_view_immediate_hwnd(void* hwnd) {
    if (!hwnd) return 0;
    uint16_t cls[64];
    my_memzero(cls, sizeof(cls));
    if (GetClassNameW(hwnd, cls, 64) > 0) {
        return fs_is_task_view_immediate_cls(cls);
    }
    return 0;
}

static int fs_is_transient_overlay(void* fg_hwnd) {
    if (!fg_hwnd) return 1;
    uint32_t fg_pid = 0;
    GetWindowThreadProcessId(fg_hwnd, &fg_pid);
    if (fg_pid == GetCurrentProcessId()) return 1;

    uint16_t cls[64];
    my_memzero(cls, sizeof(cls));
    int has_cls = (GetClassNameW(fg_hwnd, cls, 64) > 0);
    if (has_cls) {
        /* Desktop (Progman/WorkerW) and Task View / Shell switchers MUST trigger clean desktop restore,
         * even if they carry WS_EX_TOOLWINDOW or WS_EX_NOACTIVATE (e.g. ForegroundStaging=0x08200088)! */
        if (wcs_eq_ascii(cls, "Progman") || wcs_eq_ascii(cls, "WorkerW")) return 0;
        if (fs_is_shell_switcher_cls(cls)) return 0;
        if (wcs_eq_ascii(cls, "Ghost")) return 1;
    }

    uint32_t ex = (uint32_t)GetWindowLongW(fg_hwnd, GWL_EXSTYLE_W);
    if ((ex & (WS_EX_NOACTIVATE_W | WS_EX_TOOLWINDOW_W)) != 0) return 1;

    if (has_cls) {
        /* Volume/Brightness/Input OSD flyouts only (Task View / Shell switcher classes deliberately excluded) */
        if (wcs_eq_ascii(cls, "NativeHWNDHost") ||
            wcs_eq_ascii(cls, "NotifyIconOverflowWindow") ||
            wcs_eq_ascii(cls, "TopLevelWindowForOverflowXamlIsland") ||
            wcs_eq_ascii(cls, "Xaml_WindowedPopupClass") ||
            wcs_eq_ascii(cls, "Shell_InputSwitchTopLevelWindow") ||
            wcs_eq_ascii(cls, "Shell_LightDismissOverlay") ||
            wcs_eq_ascii(cls, "Windows.UI.Input.InputSite.WindowClass") ||
            wcs_eq_ascii(cls, "WinUIDesktopWin32WindowClass")) {
            return 1;
        }
    }
    return 0;
}

static uint32_t fs_watch_thread(void* param) {
    (void)param;
    while (!__atomic_load_n(&g_fs_stop, __ATOMIC_ACQUIRE)) {
        Sleep(50u);
        if (__atomic_load_n(&g_fs_stop, __ATOMIC_ACQUIRE)) break;
        if (!__atomic_load_n(&g_fs.active, __ATOMIC_ACQUIRE)) continue;

        AcquireSRWLockExclusive(&g_fs_lock);
        if (!g_fs.active || !g_fs.hwnd) {
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }
        void* fg_hwnd = GetForegroundWindow();
        int iconic = IsIconic(g_fs.hwnd);
        int exact_fg = (!iconic && fg_hwnd == g_fs.hwnd);
        uint16_t fg_cls[64];
        my_memzero(fg_cls, sizeof(fg_cls));
        int has_fg_cls = (fg_hwnd != (void*)0 && GetClassNameW(fg_hwnd, fg_cls, 64) > 0);
        int fg_is_ghost = (has_fg_cls && wcs_eq_ascii(fg_cls, "Ghost"));
        int fg_is_taskview_imm = (has_fg_cls && fs_is_task_view_immediate_cls(fg_cls));
        int fg_is_shell_sw = (has_fg_cls && fs_is_shell_switcher_cls(fg_cls));
        int hung = (!iconic && !fg_is_taskview_imm && IsHungAppWindow(g_fs.hwnd));
        int fg = (exact_fg || (!iconic && fg_is_ghost) || (g_fs.was_fg && hung));
        uint32_t now = GetTickCount();

        if (!exact_fg) {
            g_fs.fg_stable_since = 0;
        } else if (g_fs.fg_stable_since == 0) {
            g_fs.fg_stable_since = now ? now : 1u;
        }

        if (!fg) {
            g_fs.regain_since = 0;
            if (iconic) g_fs.was_iconic = 1;
            if (!iconic && fs_is_transient_overlay(fg_hwnd)) {
                g_fs.lost_fg_since = 0;
                ReleaseSRWLockExclusive(&g_fs_lock);
                continue;
            }
            if (g_fs.was_fg) {
                if (fg_is_taskview_imm) {
                    /* Match DX12: minimize game window asynchronously, wait up to 80ms for IsIconic
                     * so GetClientRect()==(0,0) before restoring 1920x1080 (zero throwaway 1080p
                     * swapchain/FSR3 rebuild and zero focus bounce-back)! */
                    g_fs.was_fg = 0;
                    g_fs.lost_fg_since = 0;
                    g_fs.mismatch_since = 0;
                    g_fs.fg_stable_since = 0;
                    void* hwnd_to_min = g_fs.hwnd;
                    int did_min = 0;
                    if (hwnd_to_min && IsWindow(hwnd_to_min) && !iconic) {
                        ShowWindowAsync(hwnd_to_min, SW_MINIMIZE_W);
                        did_min = 1;
                        layer_log("fs_fix: Task View/switcher -> ShowWindowAsync(SW_MINIMIZE)");
                    }
                    if (did_min) {
                        ReleaseSRWLockExclusive(&g_fs_lock);
                        for (int k = 0; k < 8; ++k) {
                            Sleep(10u);
                            if (__atomic_load_n(&g_fs_stop, __ATOMIC_ACQUIRE) ||
                                !IsWindow(hwnd_to_min) || IsIconic(hwnd_to_min)) {
                                break;
                            }
                        }
                        AcquireSRWLockExclusive(&g_fs_lock);
                        if (g_fs.active && !g_fs.was_fg && g_fs.hwnd == hwnd_to_min) {
                            if (IsIconic(hwnd_to_min)) g_fs.was_iconic = 1;
                            fs_restore_desktop_locked();
                        }
                    } else {
                        fs_restore_desktop_locked();
                    }
                } else {
                    uint32_t wait_ms = fg_is_shell_sw ? 150u : (iconic ? 200u : 750u);
                    if (g_fs.lost_fg_since == 0) {
                        g_fs.lost_fg_since = now ? now : 1u;
                    } else if ((uint32_t)(now - g_fs.lost_fg_since) >= wait_ms) {
                        g_fs.was_fg = 0;
                        g_fs.lost_fg_since = 0;
                        g_fs.mismatch_since = 0;
                        g_fs.fg_stable_since = 0;
                        fs_restore_desktop_locked();
                    }
                }
            }
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }

        g_fs.lost_fg_since = 0;

        uint32_t style = (uint32_t)GetWindowLongW(g_fs.hwnd, GWL_STYLE_W);
        if ((style & (WS_CAPTION_W | WS_THICKFRAME_W)) != 0) {
            fs_restore_desktop_locked();
            __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
            g_fs.swapchain = 0;
            g_fs.was_iconic = 0;
            layer_log("fs_fix: disarmed (window gained caption/border)");
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }

        if (!g_fs.was_fg) {
            /* Returning from minimized (SW_MINIMIZE): Windows only un-minimizes on explicit user return,
             * so apply target mode immediately (0ms settle) to beat BeamNG's render loop before it builds
             * a throwaway 1920x1080 swapchain. Keep 200ms settle for non-iconic returns! */
            int immediate_return = (exact_fg && g_fs.was_iconic);
            if (immediate_return) {
                g_fs.was_fg = 1;
                g_fs.seen_fg = 1;
                g_fs.was_iconic = 0;
                g_fs.regain_since = 0;
                g_fs.last_fg_regain_ms = now ? now : 1u;
                g_fs.fg_stable_since = now ? now : 1u;
                g_fs.mismatch_since = 0;
                g_fs.auto_recoveries = 0;
                fs_apply_mode_locked();
            } else if (g_fs.regain_since == 0) {
                g_fs.regain_since = now ? now : 1u;
            } else if ((uint32_t)(now - g_fs.regain_since) >= 200u) {
                g_fs.was_fg = 1;
                g_fs.seen_fg = 1;
                g_fs.was_iconic = 0;
                g_fs.regain_since = 0;
                g_fs.last_fg_regain_ms = now ? now : 1u;
                g_fs.fg_stable_since = exact_fg ? (now ? now : 1u) : 0;
                g_fs.mismatch_since = 0;
                g_fs.auto_recoveries = 0;
                fs_apply_mode_locked();
            }
            ReleaseSRWLockExclusive(&g_fs_lock);
            continue;
        }

        /* Single-shot recovery ONLY after >= 1000ms continuous exact foreground (never during Task View / transitions) */
        if (exact_fg && g_fs.auto_recoveries < 1u &&
            g_fs.fg_stable_since != 0 && (uint32_t)(now - g_fs.fg_stable_since) >= 1000u) {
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
                        fs_apply_mode_locked();
                    }
                } else {
                    g_fs.mismatch_since = 0;
                }
            }
        } else {
            g_fs.mismatch_since = 0;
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

static void fs_on_swapchain_created(VkInstance inst, VkDevice dev_vk, VkSwapchainKHR sc,
                                    VkSurfaceKHR surf, uint32_t w, uint32_t h) {
    AcquireSRWLockExclusive(&g_fs_lock);
    void* hwnd = fs_lookup_surface_locked(surf);
    if (!hwnd) { ReleaseSRWLockExclusive(&g_fs_lock); return; }

    if (g_fs.active && g_fs.hwnd && hwnd != g_fs.hwnd) {
        ReleaseSRWLockExclusive(&g_fs_lock);
        return;
    }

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

    DEVMODEW_Min cur;
    my_memzero(&cur, sizeof(cur));
    cur.dmSize = (uint16_t)sizeof(cur);
    int cur_ok = EnumDisplaySettingsW(dev, ENUM_CURRENT_SETTINGS_W, &cur);
    int cur_matches = (cur_ok && cur.dmPelsWidth == w && cur.dmPelsHeight == h);

    uint32_t style = (uint32_t)GetWindowLongW(hwnd, GWL_STYLE_W);
    int is_borderless_style = ((style & (WS_CAPTION_W | WS_THICKFRAME_W)) == 0);
    int is_sub_native = ((w < reg.dmPelsWidth || h < reg.dmPelsHeight) &&
                         w <= reg.dmPelsWidth && h <= reg.dmPelsHeight &&
                         w >= 640u && h >= 480u);
    void* fg_hwnd = GetForegroundWindow();
    int iconic = IsIconic(hwnd);
    if (g_fs.active && (iconic || w < 640u || h < 480u)) {
        /* Never disarm on Win32 minimized/stub swapchains (e.g. 8x8 or 199x34 while iconic) */
        g_fs.swapchain = sc;
        g_fs.surface = surf;
        g_fs.hwnd = hwnd;
        if (iconic) g_fs.was_iconic = 1;
        layer_log("fs_fix: minimized/stub swapchain (kept armed)");
        ReleaseSRWLockExclusive(&g_fs_lock);
        return;
    }
    int fg = (!iconic && (fg_hwnd == hwnd || fs_is_ghost_hwnd(fg_hwnd) || (!fs_is_task_view_immediate_hwnd(fg_hwnd) && IsHungAppWindow(hwnd))));
    uint32_t now = GetTickCount();
    uint32_t best_hz = 0;

    if (is_borderless_style && is_sub_native && (g_fs.active || cur_matches) &&
        fs_find_best_hz(dev, w, h, reg.dmDisplayFrequency, &best_hz)) {
        int res_changed = (!g_fs.active || g_fs.w != w || g_fs.h != h);
        wcs_copy32(g_fs.dev_name, dev);
        g_fs.instance = inst;
        g_fs.device = dev_vk;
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
        g_fs.regain_since = 0;
        g_fs.fg_stable_since = (!iconic && fg_hwnd == hwnd) ? (now ? now : 1u) : 0;
        if (res_changed) g_fs.auto_recoveries = 0;
        g_fs.was_fg = fg;
        g_fs.was_iconic = iconic;
        if (fg) g_fs.seen_fg = 1;
        __atomic_store_n(&g_fs.active, 1, __ATOMIC_RELEASE);
        fs_ensure_crash_guard();
        fs_ensure_watcher_locked();
        layer_log("fs_fix: armed for sub-native fullscreen swapchain");
        if (fg) fs_apply_mode_locked();
    } else if (g_fs.active && is_borderless_style &&
               w == reg.dmPelsWidth && h == reg.dmPelsHeight &&
               (!cur_matches || !fg || fg_hwnd != hwnd || !g_fs.was_fg ||
                !__atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE) ||
                (g_fs.last_fg_regain_ms != 0 && (uint32_t)(now - g_fs.last_fg_regain_ms) < 6000u) ||
                (g_fs.last_apply_ms != 0 && (uint32_t)(now - g_fs.last_apply_ms) < 6000u))) {
        g_fs.swapchain = sc;
        g_fs.surface = surf;
        g_fs.hwnd = hwnd;
        if (cur_ok && cur.dmPelsWidth == g_fs.w && cur.dmPelsHeight == g_fs.h) {
            /* Target fullscreen mode is already active; this 1920x1080 swapchain was stale/in-flight */
            g_fs.mismatch_since = 0;
            layer_log("fs_fix: stale in-flight native swapchain while target mode active (kept armed)");
        } else if (fg && (g_fs.was_fg || (g_fs.was_iconic && !iconic && fg_hwnd == hwnd))) {
            if (!g_fs.was_fg) {
                g_fs.was_fg = 1;
                g_fs.seen_fg = 1;
                g_fs.was_iconic = 0;
                g_fs.regain_since = 0;
                g_fs.last_fg_regain_ms = now ? now : 1u;
                g_fs.fg_stable_since = now ? now : 1u;
                g_fs.auto_recoveries = 0;
            }
            g_fs.mismatch_since = 0;
            layer_log("fs_fix: focus-regain native swapchain -> restoring target fullscreen mode");
            fs_apply_mode_locked();
        } else {
            /* Keep armed; if fg just returned, fs_watch_thread's settle will apply target mode cleanly */
            layer_log("fs_fix: background/transition native swapchain (kept armed for return)");
        }
    } else {
        if (g_fs.active || __atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE)) {
            fs_restore_desktop_locked();
            __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
            g_fs.swapchain = 0;
            g_fs.was_iconic = 0;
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

static void fs_shutdown_cleanup_scoped(VkInstance match_inst, VkDevice match_dev) {
    void* th = (void*)0;
    AcquireSRWLockExclusive(&g_fs_lock);
    int matches = 0;
    if (match_dev && g_fs.device == match_dev) matches = 1;
    if (match_inst && g_fs.instance == match_inst) matches = 1;
    if (!matches) {
        ReleaseSRWLockExclusive(&g_fs_lock);
        return;
    }
    __atomic_store_n(&g_fs_stop, 1, __ATOMIC_RELEASE);
    th = g_fs_thread;
    g_fs_thread = (void*)0;
    if (g_fs.active || __atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE)) {
        fs_restore_desktop_locked();
        __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
    }
    g_fs.swapchain = 0;
    g_fs.surface = 0;
    g_fs.hwnd = (void*)0;
    g_fs.device = (VkDevice)0;
    g_fs.instance = (VkInstance)0;
    g_fs.was_iconic = 0;
    ReleaseSRWLockExclusive(&g_fs_lock);
    if (th) {
        WaitForSingleObject(th, 250u);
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

static int ext_list_contains(uint32_t count, const char* const* names, const char* target) {
    if (!names || !target) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (names[i] && my_strcmp(names[i], target) == 0) return 1;
    }
    return 0;
}

static int instance_ext_supported(const char* target) {
    /* Resolve directly from vulkan-1.dll rather than calling downstream fpGipa(NULL, ...):
     * third-party layers such as RTSSVkLayer64.dll unconditionally dereference instance
     * for non-bootstrap pNames when instance == NULL. */
    void* vk_mod = GetModuleHandleA("vulkan-1.dll");
    if (!vk_mod) return 1;
    PFN_vkEnumerateInstanceExtensionProperties fpEnum =
        (PFN_vkEnumerateInstanceExtensionProperties)GetProcAddress(vk_mod, "vkEnumerateInstanceExtensionProperties");
    if (!fpEnum) return 1;
    uint32_t cnt = 0;
    if (fpEnum((const char*)0, &cnt, (VkExtensionProperties*)0) != VK_SUCCESS || cnt == 0) return 1;
    VkExtensionProperties* exts = (VkExtensionProperties*)VirtualAlloc(
        (void*)0, (size_t)cnt * sizeof(VkExtensionProperties), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!exts) return 0;
    int found = 0;
    VkResult r = fpEnum((const char*)0, &cnt, exts);
    if (r == VK_SUCCESS || r == VK_INCOMPLETE) {
        for (uint32_t i = 0; i < cnt; ++i) {
            if (my_strcmp(exts[i].extensionName, target) == 0) { found = 1; break; }
        }
    }
    VirtualFree(exts, 0, MEM_RELEASE);
    return found;
}

static int device_ext_supported(PFN_vkEnumerateDeviceExtensionProperties fpEnum,
                                VkPhysicalDevice phys, const char* target) {
    if (!fpEnum || !phys) return 0;
    uint32_t cnt = 0;
    if (fpEnum(phys, (const char*)0, &cnt, (VkExtensionProperties*)0) != VK_SUCCESS || cnt == 0) return 0;
    VkExtensionProperties* exts = (VkExtensionProperties*)VirtualAlloc(
        (void*)0, (size_t)cnt * sizeof(VkExtensionProperties), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!exts) return 0;
    int found = 0;
    VkResult r = fpEnum(phys, (const char*)0, &cnt, exts);
    if (r == VK_SUCCESS || r == VK_INCOMPLETE) {
        for (uint32_t i = 0; i < cnt; ++i) {
            if (my_strcmp(exts[i].extensionName, target) == 0) { found = 1; break; }
        }
    }
    VirtualFree(exts, 0, MEM_RELEASE);
    return found;
}

VK_LAYER_EXPORT PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char* pName);
VK_LAYER_EXPORT PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char* pName);

static VkResult my_vkCreateInstance(const void* pCreateInfo, const void* pAllocator, VkInstance* pInstance) {
    init_config();
    VkLayerInstanceCreateInfo* chain = find_instance_link_info(pCreateInfo);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr fpGipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    VkLayerInstanceLink* next_link = chain->u.pLayerInfo->pNext;
    chain->u.pLayerInfo = next_link;
    PFN_vkCreateInstance fpCreateInstance = (PFN_vkCreateInstance)fpGipa((VkInstance)0, "vkCreateInstance");
    if (!fpCreateInstance) return VK_ERROR_INITIALIZATION_FAILED;

    VkInstanceCreateInfo mod_ici;
    VkApplicationInfo mod_app;
    const char* inst_exts[64];
    int mod_used = 0;
    int orig_has_sc2 = 0;
    int has_sc2 = 0;
    int injected_inst_ext = 0;

    if (pCreateInfo) {
        const VkInstanceCreateInfo* orig = (const VkInstanceCreateInfo*)pCreateInfo;
        mod_ici = *orig;
        if (g_async_submit && orig->pApplicationInfo && orig->pApplicationInfo->pApplicationName &&
            my_stricmp(orig->pApplicationInfo->pApplicationName, "BeamNG") == 0) {
            mod_app = *orig->pApplicationInfo;
            mod_app.pApplicationName = "BeamNG_Async";
            mod_ici.pApplicationInfo = &mod_app;
            mod_used = 1;
            layer_log("vkCreateInstance: async-submit enabled (BeamNG -> BeamNG_Async)");
        }
        orig_has_sc2 = ext_list_contains(orig->enabledExtensionCount, orig->ppEnabledExtensionNames,
                                         "VK_KHR_get_surface_capabilities2");
        has_sc2 = orig_has_sc2;
        if (g_no_fse && !orig_has_sc2 &&
            ext_list_contains(orig->enabledExtensionCount, orig->ppEnabledExtensionNames, "VK_KHR_surface") &&
            orig->enabledExtensionCount <= 62u &&
            instance_ext_supported("VK_KHR_get_surface_capabilities2")) {
            uint32_t out_n = 0;
            for (uint32_t i = 0; i < orig->enabledExtensionCount; ++i) {
                inst_exts[out_n++] = orig->ppEnabledExtensionNames[i];
            }
            inst_exts[out_n++] = "VK_KHR_get_surface_capabilities2";
            uint32_t api_ver = orig->pApplicationInfo ? orig->pApplicationInfo->apiVersion : 0u;
            if (api_ver < 0x00401000u &&
                !ext_list_contains(orig->enabledExtensionCount, orig->ppEnabledExtensionNames,
                                   "VK_KHR_get_physical_device_properties2") &&
                instance_ext_supported("VK_KHR_get_physical_device_properties2")) {
                inst_exts[out_n++] = "VK_KHR_get_physical_device_properties2";
            }
            mod_ici.enabledExtensionCount = out_n;
            mod_ici.ppEnabledExtensionNames = inst_exts;
            mod_used = 1;
            has_sc2 = 1;
            injected_inst_ext = 1;
        }
    }

    VkResult res = fpCreateInstance(mod_used ? (const void*)&mod_ici : pCreateInfo, pAllocator, pInstance);
    if (res != VK_SUCCESS && injected_inst_ext && pCreateInfo) {
        const VkInstanceCreateInfo* orig = (const VkInstanceCreateInfo*)pCreateInfo;
        chain->u.pLayerInfo = next_link;
        mod_ici.enabledExtensionCount = orig->enabledExtensionCount;
        mod_ici.ppEnabledExtensionNames = orig->ppEnabledExtensionNames;
        has_sc2 = orig_has_sc2;
        injected_inst_ext = 0;
        res = fpCreateInstance(&mod_ici, pAllocator, pInstance);
    }
    if (res == VK_SUCCESS && injected_inst_ext) {
        layer_log("vkCreateInstance: enabled VK_KHR_get_surface_capabilities2 (Fix #10)");
    }

    if (res == VK_SUCCESS && pInstance && *pInstance) {
        VkInstance inst_h = *pInstance;
        void* key = get_dispatch_key(inst_h);
        PFN_vkDestroyInstance fn_di = (PFN_vkDestroyInstance)fpGipa(inst_h, "vkDestroyInstance");
        PFN_vkEnumerateDeviceExtensionProperties fn_ede = (PFN_vkEnumerateDeviceExtensionProperties)fpGipa(inst_h, "vkEnumerateDeviceExtensionProperties");
        PFN_vkGetPhysicalDeviceFormatProperties fn_fp = (PFN_vkGetPhysicalDeviceFormatProperties)fpGipa(inst_h, "vkGetPhysicalDeviceFormatProperties");
        PFN_vkGetPhysicalDeviceFormatProperties2 fn_fp2 = (PFN_vkGetPhysicalDeviceFormatProperties2)fpGipa(inst_h, "vkGetPhysicalDeviceFormatProperties2");
        if (!fn_fp2) fn_fp2 = (PFN_vkGetPhysicalDeviceFormatProperties2)fpGipa(inst_h, "vkGetPhysicalDeviceFormatProperties2KHR");
        PFN_vkGetPhysicalDeviceQueueFamilyProperties fn_qfp = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)fpGipa(inst_h, "vkGetPhysicalDeviceQueueFamilyProperties");
        PFN_vkCreateWin32SurfaceKHR fn_cws = (PFN_vkCreateWin32SurfaceKHR)fpGipa(inst_h, "vkCreateWin32SurfaceKHR");
        PFN_vkDestroySurfaceKHR fn_ds = (PFN_vkDestroySurfaceKHR)fpGipa(inst_h, "vkDestroySurfaceKHR");

        AcquireSRWLockExclusive(&g_table_lock);
        for (int i = 0; i < MAX_SLOTS; ++i) {
            if (g_instances[i].key == (void*)0 || g_instances[i].key == key) {
                g_instances[i].key = key;
                g_instances[i].instance = inst_h;
                g_instances[i].has_surface_caps2 = has_sc2;
                g_instances[i].next_gipa = fpGipa;
                g_instances[i].next_destroy_instance = fn_di;
                g_instances[i].next_enum_dev_ext = fn_ede;
                g_instances[i].next_get_fmt_props = fn_fp;
                g_instances[i].next_get_fmt_props2 = fn_fp2;
                g_instances[i].next_get_qfam_props = fn_qfp;
                g_instances[i].next_create_win32_surface = fn_cws;
                g_instances[i].next_destroy_surface = fn_ds;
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
    if (r != VK_SUCCESS || total == 0) {
        return inst->next_enum_dev_ext(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }
    VkExtensionProperties* tmp = (VkExtensionProperties*)VirtualAlloc(
        (void*)0, (size_t)total * sizeof(VkExtensionProperties), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!tmp) {
        return inst->next_enum_dev_ext(physicalDevice, pLayerName, pPropertyCount, pProperties);
    }
    r = inst->next_enum_dev_ext(physicalDevice, pLayerName, &total, tmp);
    if (r != VK_SUCCESS && r != VK_INCOMPLETE) {
        VirtualFree(tmp, 0, MEM_RELEASE);
        return r;
    }
    uint32_t kept = 0;
    for (uint32_t i = 0; i < total; ++i) {
        if (!is_blocked_diag_ext(tmp[i].extensionName)) kept++;
    }
    if (!pProperties) {
        *pPropertyCount = kept;
        VirtualFree(tmp, 0, MEM_RELEASE);
        return VK_SUCCESS;
    }
    uint32_t cap = *pPropertyCount, out = 0;
    for (uint32_t i = 0; i < total && out < cap; ++i) {
        if (!is_blocked_diag_ext(tmp[i].extensionName)) pProperties[out++] = tmp[i];
    }
    VirtualFree(tmp, 0, MEM_RELEASE);
    *pPropertyCount = out;
    return (out < kept) ? VK_INCOMPLETE : VK_SUCCESS;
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
        fs_record_surface(instance, *pSurface, pCreateInfo->hwnd);
    }
    return r;
}

static void my_vkDestroySurfaceKHR(VkInstance instance, VkSurfaceKHR surface, const void* pAllocator) {
    InstanceEntry* inst = instance ? find_instance(get_dispatch_key(instance)) : (InstanceEntry*)0;
    if (g_fix_fs_res && surface) {
        AcquireSRWLockExclusive(&g_fs_lock);
        if (g_fs.surface == surface && (g_fs.active || __atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE))) {
            fs_restore_desktop_locked();
            __atomic_store_n(&g_fs.active, 0, __ATOMIC_RELEASE);
            g_fs.swapchain = 0;
            g_fs.surface = 0;
        }
        for (int i = 0; i < MAX_SURFACES; ++i) {
            if (g_surfaces[i].surface == surface) {
                g_surfaces[i].surface = 0;
                g_surfaces[i].instance = (VkInstance)0;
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
    if (g_fix_fs_res) fs_shutdown_cleanup_scoped(instance, (VkDevice)0);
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

static uint32_t detect_enabled_gfx_extra_stages(const VkDeviceCreateInfo* dci) {
    if (!dci) return 0u;
    int has_geom = 0, has_tess = 0;
    if (dci->pEnabledFeatures) {
        const uint32_t* f = (const uint32_t*)dci->pEnabledFeatures;
        if (f[4]) has_geom = 1;
        if (f[5]) has_tess = 1;
    }
    const VkBaseInStructure* cur = (const VkBaseInStructure*)dci->pNext;
    while (cur) {
        if (cur->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
            const uint32_t* f = (const uint32_t*)((const uint8_t*)cur + 16);
            if (f[4]) has_geom = 1;
            if (f[5]) has_tess = 1;
        }
        cur = cur->pNext;
    }
    return (has_geom ? 0x0040u : 0u) | (has_tess ? 0x0030u : 0u);
}

static VkResult my_vkCreateDevice(VkPhysicalDevice physicalDevice, const void* pCreateInfo,
                                  const void* pAllocator, VkDevice* pDevice) {
    init_config();
    VkLayerDeviceCreateInfo* chain = find_device_link_info(pCreateInfo);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;

    PFN_vkGetInstanceProcAddr fpGipa = chain->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr   fpGdpa = chain->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    VkLayerDeviceLink* next_link = chain->u.pLayerInfo->pNext;
    chain->u.pLayerInfo = next_link;

    InstanceEntry* inst = physicalDevice ? find_instance(get_dispatch_key(physicalDevice)) : (InstanceEntry*)0;
    VkInstance vkInst = inst ? inst->instance : (VkInstance)0;
    int inst_has_sc2 = inst ? inst->has_surface_caps2 : 0;
    PFN_vkEnumerateDeviceExtensionProperties fpEnumDevExt = inst ? inst->next_enum_dev_ext : (PFN_vkEnumerateDeviceExtensionProperties)0;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties fpGetQfp = inst ? inst->next_get_qfam_props : (PFN_vkGetPhysicalDeviceQueueFamilyProperties)0;
    if (!fpGetQfp && fpGipa) {
        fpGetQfp = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)fpGipa(vkInst, "vkGetPhysicalDeviceQueueFamilyProperties");
    }

    PFN_vkCreateDevice fpCreateDevice = (PFN_vkCreateDevice)fpGipa(vkInst, "vkCreateDevice");
    if (!fpCreateDevice) fpCreateDevice = (PFN_vkCreateDevice)fpGipa((VkInstance)0, "vkCreateDevice");
    if (!fpCreateDevice) return VK_ERROR_INITIALIZATION_FAILED;

    /* Fix #6: Query physical device queue family graphics capability (lock-free + all_qfam_gfx fast path) */
    uint32_t qfam_gfx_mask = 0u;
    int all_qfam_gfx = 0;
    if (fpGetQfp && physicalDevice) {
        uint32_t qf_cnt = 0;
        fpGetQfp(physicalDevice, &qf_cnt, (VkQueueFamilyProperties*)0);
        if (qf_cnt > 0) {
            uint32_t check_cnt = qf_cnt > 32u ? 32u : qf_cnt;
            VkQueueFamilyProperties qfp[32];
            my_memzero(qfp, sizeof(qfp));
            fpGetQfp(physicalDevice, &check_cnt, qfp);
            all_qfam_gfx = (qf_cnt <= 32u) ? 1 : 0;
            for (uint32_t i = 0; i < check_cnt; ++i) {
                if ((qfp[i].queueFlags & 0x1u) != 0) qfam_gfx_mask |= (1u << i);
                else all_qfam_gfx = 0;
            }
        }
    }

    /* Fix #10: Auto-enable VK_EXT_full_screen_exclusive on swapchain devices when supported */
    VkDeviceCreateInfo mod_dci;
    const char* dev_exts[128];
    const void* use_dci = pCreateInfo;
    int has_swapchain = 0;
    int has_fse_ext = 0;
    int injected_fse = 0;
    uint32_t gfx_extra_stages = 0u;

    if (pCreateInfo) {
        const VkDeviceCreateInfo* orig = (const VkDeviceCreateInfo*)pCreateInfo;
        gfx_extra_stages = detect_enabled_gfx_extra_stages(orig);
        has_swapchain = ext_list_contains(orig->enabledExtensionCount, orig->ppEnabledExtensionNames, "VK_KHR_swapchain");
        int already_fse = ext_list_contains(orig->enabledExtensionCount, orig->ppEnabledExtensionNames, "VK_EXT_full_screen_exclusive");
        if (already_fse) {
            has_fse_ext = 1;
        } else if (g_no_fse && has_swapchain && inst_has_sc2 && orig->enabledExtensionCount < 128u &&
                   device_ext_supported(fpEnumDevExt, physicalDevice, "VK_EXT_full_screen_exclusive")) {
            mod_dci = *orig;
            for (uint32_t i = 0; i < orig->enabledExtensionCount; ++i) {
                dev_exts[i] = orig->ppEnabledExtensionNames[i];
            }
            dev_exts[orig->enabledExtensionCount] = "VK_EXT_full_screen_exclusive";
            mod_dci.enabledExtensionCount = orig->enabledExtensionCount + 1u;
            mod_dci.ppEnabledExtensionNames = dev_exts;
            use_dci = &mod_dci;
            has_fse_ext = 1;
            injected_fse = 1;
        }
    }

    VkResult res = fpCreateDevice(physicalDevice, use_dci, pAllocator, pDevice);
    if (res != VK_SUCCESS && injected_fse) {
        chain->u.pLayerInfo = next_link;
        has_fse_ext = 0;
        injected_fse = 0;
        res = fpCreateDevice(physicalDevice, pCreateInfo, pAllocator, pDevice);
    }

    if (res == VK_SUCCESS && pDevice && *pDevice) {
        VkDevice dev = *pDevice;
        void* key = get_dispatch_key(dev);

        /* Fix #1: Create persistent private VkPipelineCache for VK_NULL_HANDLE pipelines (outside g_table_lock) */
        VkPipelineCache null_pc = VK_NULL_HANDLE;
        size_t null_loaded_sz = 0;
        char null_path[320];
        my_memzero(null_path, sizeof(null_path));
        PFN_vkCreatePipelineCache fn_cpc = (PFN_vkCreatePipelineCache)fpGdpa(dev, "vkCreatePipelineCache");
        if (g_null_pcache && g_mode != 2 && fn_cpc) {
            if (build_null_pcache_path(null_path, sizeof(null_path))) {
                null_pc = create_null_pcache(dev, fn_cpc, null_path, &null_loaded_sz);
            } else {
                null_pc = create_null_pcache(dev, fn_cpc, (const char*)0, &null_loaded_sz);
            }
        }

        AcquireSRWLockExclusive(&g_table_lock);
        for (int i = 0; i < MAX_SLOTS; ++i) {
            if (g_devices[i].key == (void*)0 || g_devices[i].key == key) {
                DeviceEntry* e = &g_devices[i];
                my_memzero(e, sizeof(*e));
                e->key = key; e->device = dev; e->instance = vkInst;
                e->has_fse_ext = has_fse_ext;
                e->has_swapchain_ext = has_swapchain;
                e->all_qfam_gfx = all_qfam_gfx;
                e->qfam_gfx_mask = qfam_gfx_mask;
                e->gfx_extra_stages = gfx_extra_stages;
                e->next_gdpa = fpGdpa;
                e->next_destroy_device               = (PFN_vkDestroyDevice)fpGdpa(dev, "vkDestroyDevice");
                e->next_create_graphics_pipelines    = (PFN_vkCreateGraphicsPipelines)fpGdpa(dev, "vkCreateGraphicsPipelines");
                e->next_create_compute_pipelines     = (PFN_vkCreateComputePipelines)fpGdpa(dev, "vkCreateComputePipelines");
                e->next_create_pipeline_cache        = fn_cpc;
                e->next_destroy_pipeline_cache       = (PFN_vkDestroyPipelineCache)fpGdpa(dev, "vkDestroyPipelineCache");
                e->next_merge_pipeline_caches        = (PFN_vkMergePipelineCaches)fpGdpa(dev, "vkMergePipelineCaches");
                e->next_get_pipeline_cache_data      = (PFN_vkGetPipelineCacheData)fpGdpa(dev, "vkGetPipelineCacheData");
                e->next_create_descriptor_set_layout = (PFN_vkCreateDescriptorSetLayout)fpGdpa(dev, "vkCreateDescriptorSetLayout");
                e->next_create_descriptor_pool       = (PFN_vkCreateDescriptorPool)fpGdpa(dev, "vkCreateDescriptorPool");
                e->next_update_descriptor_sets       = (PFN_vkUpdateDescriptorSets)fpGdpa(dev, "vkUpdateDescriptorSets");
                e->next_create_cmd_pool              = (PFN_vkCreateCommandPool)fpGdpa(dev, "vkCreateCommandPool");
                e->next_destroy_cmd_pool             = (PFN_vkDestroyCommandPool)fpGdpa(dev, "vkDestroyCommandPool");
                e->next_reset_cmd_pool               = (PFN_vkResetCommandPool)fpGdpa(dev, "vkResetCommandPool");
                e->next_alloc_cbs                    = (PFN_vkAllocateCommandBuffers)fpGdpa(dev, "vkAllocateCommandBuffers");
                e->next_free_cbs                     = (PFN_vkFreeCommandBuffers)fpGdpa(dev, "vkFreeCommandBuffers");
                e->next_cmd_pipeline_barrier         = (PFN_vkCmdPipelineBarrier)fpGdpa(dev, "vkCmdPipelineBarrier");
                e->next_cmd_pipeline_barrier2        = (PFN_vkCmdPipelineBarrier2)fpGdpa(dev, "vkCmdPipelineBarrier2");
                e->next_cmd_pipeline_barrier2_khr    = (PFN_vkCmdPipelineBarrier2)fpGdpa(dev, "vkCmdPipelineBarrier2KHR");
                e->next_bcb      = (PFN_vkBeginCommandBuffer)fpGdpa(dev, "vkBeginCommandBuffer");
                e->next_ecb      = (PFN_vkEndCommandBuffer)fpGdpa(dev, "vkEndCommandBuffer");
                e->next_rcb      = (PFN_vkResetCommandBuffer)fpGdpa(dev, "vkResetCommandBuffer");
                e->next_cpyb     = (PFN_vkCmdCopyBuffer)fpGdpa(dev, "vkCmdCopyBuffer");
                e->next_cpyb2    = (PFN_vkCmdCopyBuffer2)fpGdpa(dev, "vkCmdCopyBuffer2");
                e->next_cpyb2_khr = (PFN_vkCmdCopyBuffer2)fpGdpa(dev, "vkCmdCopyBuffer2KHR");
                e->next_fillb    = (PFN_vkCmdFillBuffer)fpGdpa(dev, "vkCmdFillBuffer");
                e->next_updb     = (PFN_vkCmdUpdateBuffer)fpGdpa(dev, "vkCmdUpdateBuffer");
                e->next_b2i      = (PFN_vkCmdCopyBufferToImage)fpGdpa(dev, "vkCmdCopyBufferToImage");
                e->next_b2i2     = (PFN_vkCmdCopyBufferToImage2)fpGdpa(dev, "vkCmdCopyBufferToImage2");
                e->next_b2i2_khr = (PFN_vkCmdCopyBufferToImage2)fpGdpa(dev, "vkCmdCopyBufferToImage2KHR");
                e->next_i2b      = (PFN_vkCmdCopyImageToBuffer)fpGdpa(dev, "vkCmdCopyImageToBuffer");
                e->next_i2b2     = (PFN_vkCmdCopyImageToBuffer2)fpGdpa(dev, "vkCmdCopyImageToBuffer2");
                e->next_i2b2_khr = (PFN_vkCmdCopyImageToBuffer2)fpGdpa(dev, "vkCmdCopyImageToBuffer2KHR");
                e->next_cimg     = (PFN_vkCmdCopyImage)fpGdpa(dev, "vkCmdCopyImage");
                e->next_cimg2    = (PFN_vkCmdCopyImage2)fpGdpa(dev, "vkCmdCopyImage2");
                e->next_cimg2_khr = (PFN_vkCmdCopyImage2)fpGdpa(dev, "vkCmdCopyImage2KHR");
                e->next_blit     = (PFN_vkCmdBlitImage)fpGdpa(dev, "vkCmdBlitImage");
                e->next_blit2    = (PFN_vkCmdBlitImage2)fpGdpa(dev, "vkCmdBlitImage2");
                e->next_blit2_khr = (PFN_vkCmdBlitImage2)fpGdpa(dev, "vkCmdBlitImage2KHR");
                e->next_resolve     = (PFN_vkCmdResolveImage)fpGdpa(dev, "vkCmdResolveImage");
                e->next_resolve2    = (PFN_vkCmdResolveImage2)fpGdpa(dev, "vkCmdResolveImage2");
                e->next_resolve2_khr = (PFN_vkCmdResolveImage2)fpGdpa(dev, "vkCmdResolveImage2KHR");
                e->next_copy_qpr = (PFN_vkCmdCopyQueryPoolResults)fpGdpa(dev, "vkCmdCopyQueryPoolResults");
                e->next_clrc     = (PFN_vkCmdClearColorImage)fpGdpa(dev, "vkCmdClearColorImage");
                e->next_clrds    = (PFN_vkCmdClearDepthStencilImage)fpGdpa(dev, "vkCmdClearDepthStencilImage");
                e->next_brp      = (PFN_vkCmdBeginRenderPass)fpGdpa(dev, "vkCmdBeginRenderPass");
                e->next_brp2     = (PFN_vkCmdBeginRenderPass2)fpGdpa(dev, "vkCmdBeginRenderPass2");
                e->next_brp2_khr = (PFN_vkCmdBeginRenderPass2)fpGdpa(dev, "vkCmdBeginRenderPass2KHR");
                e->next_brend     = (PFN_vkCmdBeginRendering)fpGdpa(dev, "vkCmdBeginRendering");
                e->next_brend_khr = (PFN_vkCmdBeginRendering)fpGdpa(dev, "vkCmdBeginRenderingKHR");
                e->next_disp     = (PFN_vkCmdDispatch)fpGdpa(dev, "vkCmdDispatch");
                e->next_dispi    = (PFN_vkCmdDispatchIndirect)fpGdpa(dev, "vkCmdDispatchIndirect");
                e->next_exec     = (PFN_vkCmdExecuteCommands)fpGdpa(dev, "vkCmdExecuteCommands");
                e->next_set_ev     = (PFN_vkCmdSetEvent)fpGdpa(dev, "vkCmdSetEvent");
                e->next_set_ev2    = (PFN_vkCmdSetEvent2)fpGdpa(dev, "vkCmdSetEvent2");
                e->next_set_ev2_khr = (PFN_vkCmdSetEvent2)fpGdpa(dev, "vkCmdSetEvent2KHR");
                e->next_wait_ev     = (PFN_vkCmdWaitEvents)fpGdpa(dev, "vkCmdWaitEvents");
                e->next_wait_ev2    = (PFN_vkCmdWaitEvents2)fpGdpa(dev, "vkCmdWaitEvents2");
                e->next_wait_ev2_khr = (PFN_vkCmdWaitEvents2)fpGdpa(dev, "vkCmdWaitEvents2KHR");
                e->next_rst_ev     = (PFN_vkCmdResetEvent)fpGdpa(dev, "vkCmdResetEvent");
                e->next_rst_ev2    = (PFN_vkCmdResetEvent2)fpGdpa(dev, "vkCmdResetEvent2");
                e->next_rst_ev2_khr = (PFN_vkCmdResetEvent2)fpGdpa(dev, "vkCmdResetEvent2KHR");
                e->next_acq      = (PFN_vkAcquireNextImageKHR)fpGdpa(dev, "vkAcquireNextImageKHR");
                e->next_qsub     = (PFN_vkQueueSubmit)fpGdpa(dev, "vkQueueSubmit");
                e->next_create_swapchain  = (PFN_vkCreateSwapchainKHR)fpGdpa(dev, "vkCreateSwapchainKHR");
                e->next_destroy_swapchain = (PFN_vkDestroySwapchainKHR)fpGdpa(dev, "vkDestroySwapchainKHR");
                InitializeSRWLock(&e->pcache_lock);
                InitializeSRWLock(&e->null_pcache_lock);
                InitializeSRWLock(&e->pool_lock);
                e->null_pcache = null_pc;
                e->null_pcache_dirty = 0;
                e->null_pcache_hit_logged = 0;
                e->null_pcache_saved_sz = null_loaded_sz;
                my_str_copy(e->null_pcache_path, sizeof(e->null_pcache_path), null_path);

                DeviceEntry* cur_prim = __atomic_load_n(&g_primary_dev, __ATOMIC_RELAXED);
                if (!cur_prim || (!cur_prim->has_swapchain_ext && e->has_swapchain_ext)) {
                    __atomic_store_n(&g_primary_dev, e, __ATOMIC_RELEASE);
                }
                break;
            }
        }
        ReleaseSRWLockExclusive(&g_table_lock);
        if (injected_fse) layer_log("vkCreateDevice: enabled VK_EXT_full_screen_exclusive (Fix #10)");
        layer_log("vkCreateDevice OK (v6.2.1c: pcache_perlock+nullpc32m_dedup+bindless16k+fsr3+async+nodiag+baropt1+lazycb+nodrawhook+wait1c00+fsres_optb_minstub6s+nofse)");
    }
    return res;
}

static void my_vkDestroyDevice(VkDevice device, const void* pAllocator) {
    if (!device) return;
    if (g_fix_fs_res) fs_shutdown_cleanup_scoped((VkInstance)0, device);
    void* key = get_dispatch_key(device);
    release_cb_slots_for_device(key);
    cb_meta_remove_device(key);

    PFN_vkDestroyDevice next_fn = (PFN_vkDestroyDevice)0;
    PFN_vkGetPipelineCacheData fpGetData = (PFN_vkGetPipelineCacheData)0;
    PFN_vkDestroyPipelineCache fpDestroyPc = (PFN_vkDestroyPipelineCache)0;
    VkPipelineCache null_pc = VK_NULL_HANDLE;
    int null_dirty = 0;
    size_t null_saved_sz = 0;
    char null_path[320];
    my_memzero(null_path, sizeof(null_path));

    AcquireSRWLockExclusive(&g_table_lock);
    for (int i = 0; i < MAX_SLOTS; ++i) {
        if (g_devices[i].key == key) {
            next_fn = g_devices[i].next_destroy_device;
            fpGetData = g_devices[i].next_get_pipeline_cache_data;
            fpDestroyPc = g_devices[i].next_destroy_pipeline_cache;
            null_pc = g_devices[i].null_pcache;
            null_dirty = __atomic_load_n(&g_devices[i].null_pcache_dirty, __ATOMIC_ACQUIRE);
            null_saved_sz = g_devices[i].null_pcache_saved_sz;
            my_str_copy(null_path, sizeof(null_path), g_devices[i].null_pcache_path);
            int was_primary = (__atomic_load_n(&g_primary_dev, __ATOMIC_RELAXED) == &g_devices[i]);
            my_memzero(&g_devices[i], sizeof(g_devices[i]));
            if (was_primary) {
                DeviceEntry* next_prim = (DeviceEntry*)0;
                for (int j = 0; j < MAX_SLOTS; ++j) {
                    if (g_devices[j].key != (void*)0) {
                        if (!next_prim || (!next_prim->has_swapchain_ext && g_devices[j].has_swapchain_ext)) {
                            next_prim = &g_devices[j];
                        }
                    }
                }
                __atomic_store_n(&g_primary_dev, next_prim, __ATOMIC_RELEASE);
            }
            break;
        }
    }
    ReleaseSRWLockExclusive(&g_table_lock);

    /* Persist and destroy private VK_NULL_HANDLE pipeline cache BEFORE destroying VkDevice */
    if (null_pc != VK_NULL_HANDLE) {
        if (null_dirty) {
            save_null_pcache_blob(device, null_pc, null_path, fpGetData, &null_saved_sz);
        } else {
            layer_log("null_pcache: destroy (clean/already saved)");
        }
        if (fpDestroyPc) fpDestroyPc(device, null_pc, (const void*)0);
    }
    if (next_fn) next_fn(device, pAllocator);
}

/* --- Fix #1: Deadlock-Free Per-Cache SRWLOCK Hierarchy + Persistent VK_NULL_HANDLE Cache --- */
static PcacheSlot* find_pcache_slot_locked(DeviceEntry* e, VkPipelineCache cache) {
    for (int i = 0; i < MAX_PCACHES; ++i) {
        if (e->pcaches[i].cache == cache) return &e->pcaches[i];
    }
    return (PcacheSlot*)0;
}

static VkResult my_vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache pipelineCache,
                                             uint32_t createInfoCount, const void* pCreateInfos,
                                             const void* pAllocator, VkPipeline* pPipelines) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_graphics_pipelines) return VK_ERROR_INITIALIZATION_FAILED;
    if (g_mode == 2) {
        return e->next_create_graphics_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    }
    if (pipelineCache == VK_NULL_HANDLE) {
        if (e->null_pcache != VK_NULL_HANDLE) {
            AcquireSRWLockExclusive(&e->null_pcache_lock);
            VkResult r = e->next_create_graphics_pipelines(device, e->null_pcache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
            if (r == VK_SUCCESS) {
                __atomic_store_n(&e->null_pcache_dirty, 1, __ATOMIC_RELEASE);
                if (!__atomic_exchange_n(&e->null_pcache_hit_logged, 1, __ATOMIC_ACQ_REL)) {
                    layer_log("null_pcache: substituted on VK_NULL_HANDLE pipeline create");
                }
            }
            ReleaseSRWLockExclusive(&e->null_pcache_lock);
            return r;
        }
        return e->next_create_graphics_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    }
    if (g_mode == 1) {
        AcquireSRWLockShared(&e->pcache_lock);
        PcacheSlot* slot = find_pcache_slot_locked(e, pipelineCache);
        if (slot) {
            AcquireSRWLockExclusive(&slot->lock);
            VkResult r = e->next_create_graphics_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
            ReleaseSRWLockExclusive(&slot->lock);
            ReleaseSRWLockShared(&e->pcache_lock);
            return r;
        }
        ReleaseSRWLockShared(&e->pcache_lock);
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
    if (g_mode == 2) {
        return e->next_create_compute_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    }
    if (pipelineCache == VK_NULL_HANDLE) {
        if (e->null_pcache != VK_NULL_HANDLE) {
            AcquireSRWLockExclusive(&e->null_pcache_lock);
            VkResult r = e->next_create_compute_pipelines(device, e->null_pcache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
            if (r == VK_SUCCESS) {
                __atomic_store_n(&e->null_pcache_dirty, 1, __ATOMIC_RELEASE);
                if (!__atomic_exchange_n(&e->null_pcache_hit_logged, 1, __ATOMIC_ACQ_REL)) {
                    layer_log("null_pcache: substituted on VK_NULL_HANDLE pipeline create");
                }
            }
            ReleaseSRWLockExclusive(&e->null_pcache_lock);
            return r;
        }
        return e->next_create_compute_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
    }
    if (g_mode == 1) {
        AcquireSRWLockShared(&e->pcache_lock);
        PcacheSlot* slot = find_pcache_slot_locked(e, pipelineCache);
        if (slot) {
            AcquireSRWLockExclusive(&slot->lock);
            VkResult r = e->next_create_compute_pipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines);
            ReleaseSRWLockExclusive(&slot->lock);
            ReleaseSRWLockShared(&e->pcache_lock);
            return r;
        }
        ReleaseSRWLockShared(&e->pcache_lock);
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

static VkResult my_vkCreatePipelineCache(VkDevice device, const VkPipelineCacheCreateInfo* pCreateInfo,
                                         const void* pAllocator, VkPipelineCache* pPipelineCache) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_pipeline_cache) return VK_ERROR_INITIALIZATION_FAILED;
    if (g_mode == 2) return e->next_create_pipeline_cache(device, pCreateInfo, pAllocator, pPipelineCache);
    AcquireSRWLockExclusive(&e->pcache_lock);
    VkResult r = e->next_create_pipeline_cache(device, pCreateInfo, pAllocator, pPipelineCache);
    if (r == VK_SUCCESS && pPipelineCache && *pPipelineCache != VK_NULL_HANDLE) {
        PcacheSlot* dst = find_pcache_slot_locked(e, *pPipelineCache);
        if (!dst) {
            for (int i = 0; i < MAX_PCACHES; ++i) {
                if (e->pcaches[i].cache == VK_NULL_HANDLE) { dst = &e->pcaches[i]; break; }
            }
        }
        if (dst) {
            dst->cache = *pPipelineCache;
            InitializeSRWLock(&dst->lock);
        }
    }
    ReleaseSRWLockExclusive(&e->pcache_lock);
    return r;
}

static void my_vkDestroyPipelineCache(VkDevice device, VkPipelineCache pipelineCache, const void* pAllocator) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_destroy_pipeline_cache) return;
    if (g_mode == 2) {
        e->next_destroy_pipeline_cache(device, pipelineCache, pAllocator);
        return;
    }
    AcquireSRWLockExclusive(&e->pcache_lock);
    e->next_destroy_pipeline_cache(device, pipelineCache, pAllocator);
    if (pipelineCache != VK_NULL_HANDLE) {
        for (int i = 0; i < MAX_PCACHES; ++i) {
            if (e->pcaches[i].cache == pipelineCache) {
                e->pcaches[i].cache = VK_NULL_HANDLE;
                break;
            }
        }
    }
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
    /* Persist private VK_NULL_HANDLE cache alongside BeamNG's pipelinecache.vk.db flush */
    if (r == VK_SUCCESS && pData != (void*)0) {
        save_null_pcache_if_dirty(e, device);
    }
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
    if (__builtin_expect(!needs_w && !needs_c, 1)) { e->next_update_descriptor_sets(device, wc, writes, cc, copies); return; }
    if (needs_w && writes && wc > 0) {
        VkWriteDescriptorSet ch[16]; uint32_t out = 0;
        for (uint32_t i = 0; i < wc; ++i) {
            VkWriteDescriptorSet w = writes[i];
            if (w.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && (w.dstArrayElement + w.descriptorCount) > INTEL_BINDLESS_IMG_CAP) {
                if (w.dstArrayElement >= INTEL_BINDLESS_IMG_CAP) continue;
                w.descriptorCount = INTEL_BINDLESS_IMG_CAP - w.dstArrayElement;
            }
            ch[out++] = w; if (out == 16) { e->next_update_descriptor_sets(device, out, ch, 0, (const VkCopyDescriptorSet*)0); out = 0; }
        }
        if (out > 0) e->next_update_descriptor_sets(device, out, ch, 0, (const VkCopyDescriptorSet*)0);
    } else if (writes && wc > 0) {
        e->next_update_descriptor_sets(device, wc, writes, 0, (const VkCopyDescriptorSet*)0);
    }
    if (needs_c && copies && cc > 0) {
        VkCopyDescriptorSet cc_buf[16]; uint32_t out = 0;
        for (uint32_t i = 0; i < cc; ++i) {
            VkCopyDescriptorSet c = copies[i];
            if (c.srcArrayElement >= INTEL_BINDLESS_IMG_CAP || c.dstArrayElement >= INTEL_BINDLESS_IMG_CAP) continue;
            uint32_t lim = (INTEL_BINDLESS_IMG_CAP - c.srcArrayElement) < (INTEL_BINDLESS_IMG_CAP - c.dstArrayElement)
                         ? (INTEL_BINDLESS_IMG_CAP - c.srcArrayElement) : (INTEL_BINDLESS_IMG_CAP - c.dstArrayElement);
            if (c.descriptorCount > lim) c.descriptorCount = lim;
            cc_buf[out++] = c; if (out == 16) { e->next_update_descriptor_sets(device, 0, (const VkWriteDescriptorSet*)0, out, cc_buf); out = 0; }
        }
        if (out > 0) e->next_update_descriptor_sets(device, 0, (const VkWriteDescriptorSet*)0, out, cc_buf);
    } else if (copies && cc > 0) {
        e->next_update_descriptor_sets(device, 0, (const VkWriteDescriptorSet*)0, cc, copies);
    }
}

/* --- Fix #6 + #8: Command Pool & Command Buffer Lifecycle Tracking (Zero Slot Leaks) --- */
static VkResult my_vkCreateCommandPool(VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo,
                                       const void* pAllocator, VkCommandPool* pCommandPool) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_create_cmd_pool) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = e->next_create_cmd_pool(device, pCreateInfo, pAllocator, pCommandPool);
    if (r == VK_SUCCESS && !e->all_qfam_gfx && pCreateInfo && pCommandPool && *pCommandPool != VK_NULL_HANDLE) {
        uint32_t qfi = pCreateInfo->queueFamilyIndex;
        uint8_t is_gfx = (qfi < 32u && (e->qfam_gfx_mask & (1u << qfi)) != 0) ? 1u : 0u;
        AcquireSRWLockExclusive(&e->pool_lock);
        int free_idx = -1;
        for (int i = 0; i < MAX_CMD_POOLS; ++i) {
            if (e->cmd_pools[i].pool == *pCommandPool) {
                e->cmd_pools[i].is_gfx = is_gfx;
                free_idx = -2;
                break;
            }
            if (free_idx == -1 && e->cmd_pools[i].pool == VK_NULL_HANDLE) free_idx = i;
        }
        if (free_idx >= 0) {
            e->cmd_pools[free_idx].pool = *pCommandPool;
            e->cmd_pools[free_idx].is_gfx = is_gfx;
        }
        ReleaseSRWLockExclusive(&e->pool_lock);
    }
    return r;
}

static uint8_t lookup_pool_is_gfx(DeviceEntry* e, VkCommandPool pool) {
    if (!e) return 0u;
    if (e->all_qfam_gfx) return 1u;
    if (pool == VK_NULL_HANDLE) return 0u;
    uint8_t is_gfx = 0u;
    AcquireSRWLockShared(&e->pool_lock);
    for (int i = 0; i < MAX_CMD_POOLS; ++i) {
        if (e->cmd_pools[i].pool == pool) { is_gfx = e->cmd_pools[i].is_gfx; break; }
    }
    ReleaseSRWLockShared(&e->pool_lock);
    return is_gfx;
}

static void my_vkDestroyCommandPool(VkDevice device, VkCommandPool commandPool, const void* pAllocator) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (commandPool != VK_NULL_HANDLE) {
        release_cb_slots_for_pool(commandPool);
        cb_meta_remove_pool(commandPool);
        if (e && !e->all_qfam_gfx) {
            AcquireSRWLockExclusive(&e->pool_lock);
            for (int i = 0; i < MAX_CMD_POOLS; ++i) {
                if (e->cmd_pools[i].pool == commandPool) {
                    e->cmd_pools[i].pool = VK_NULL_HANDLE;
                    e->cmd_pools[i].is_gfx = 0u;
                    break;
                }
            }
            ReleaseSRWLockExclusive(&e->pool_lock);
        }
    }
    if (e && e->next_destroy_cmd_pool) e->next_destroy_cmd_pool(device, commandPool, pAllocator);
}

static VkResult my_vkResetCommandPool(VkDevice device, VkCommandPool commandPool, uint32_t flags) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_reset_cmd_pool) return VK_ERROR_INITIALIZATION_FAILED;
    if (commandPool != VK_NULL_HANDLE) {
        release_cb_slots_for_pool(commandPool);
    }
    return e->next_reset_cmd_pool(device, commandPool, flags);
}

static VkResult my_vkAllocateCommandBuffers(VkDevice device, const VkCommandBufferAllocateInfo* pAllocateInfo,
                                            VkCommandBuffer* pCommandBuffers) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (!e || !e->next_alloc_cbs) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult r = e->next_alloc_cbs(device, pAllocateInfo, pCommandBuffers);
    if (r == VK_SUCCESS && pAllocateInfo && pCommandBuffers && pAllocateInfo->commandBufferCount > 0) {
        uint8_t is_gfx = lookup_pool_is_gfx(e, pAllocateInfo->commandPool);
        cb_meta_add_batch(pAllocateInfo->commandBufferCount, pCommandBuffers,
                          pAllocateInfo->commandPool, e->key, is_gfx);
    }
    return r;
}

static void my_vkFreeCommandBuffers(VkDevice device, VkCommandPool commandPool,
                                    uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    if (pCommandBuffers && commandBufferCount > 0) {
        for (uint32_t i = 0; i < commandBufferCount; ++i) {
            if (pCommandBuffers[i]) release_cb_slot(pCommandBuffers[i]);
        }
        cb_meta_remove_batch(commandBufferCount, pCommandBuffers);
    }
    if (e && e->next_free_cbs) e->next_free_cbs(device, commandPool, commandBufferCount, pCommandBuffers);
}

/* --- Fix #8: Lazy Command Buffer CopyBatch + T2T --- */
static VkResult my_bcb(VkCommandBuffer cb, const void* bi) {
    DeviceEntry* e = find_device(get_dispatch_key(cb));
    /* Lazy allocation: do NOT allocate a CbTrack slot here; only clear if a stale slot exists */
    if (g_opt_copy_batch || g_opt_t2t) release_cb_slot(cb);
    return e->next_bcb(cb, bi);
}

static VkResult my_ecb(VkCommandBuffer cb) {
    DeviceEntry* e = find_device(get_dispatch_key(cb));
    if (g_opt_copy_batch || g_opt_t2t) {
        CbTrack* t = find_cb_slot_fast(cb);
        if (__builtin_expect(t != (CbTrack*)0, 0)) {
            flush_cb_all(e, t);
            release_cb_slot_slow(cb);
        }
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
        CbTrack* t = find_cb_slot_fast(cb);
        if (!t) t = alloc_cb_slot(cb, e);
        if (t) {
            if (rc > MAX_RANGES) {
                flush_cb_all(e, t);
                t->dirty_non_cpyb = 1;
                e->next_cpyb(cb, src, dst, rc, r);
                return;
            }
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
            if (t->n_writes + rc > MAX_RANGES || t->n_reads + rc > MAX_RANGES) {
                flush_cb_all(e, t);
                t->dirty_non_cpyb = 1;
                e->next_cpyb(cb, src, dst, rc, r);
                return;
            }
            for (uint32_t i = 0; i < rc; ++i) {
                t->writes[t->n_writes].buf = dst; t->writes[t->n_writes].s = r[i].dstOffset; t->writes[t->n_writes].e = r[i].dstOffset + r[i].size; t->n_writes++;
                t->reads[t->n_reads].buf = src; t->reads[t->n_reads].s = r[i].srcOffset; t->reads[t->n_reads].e = r[i].srcOffset + r[i].size; t->n_reads++;
            }
            if (g_opt_copy_batch) {
                if (rc <= MAX_B_REGS) {
                    int bi = -1;
                    for (uint32_t b = 0; b < t->n_buckets; ++b) if (t->bkt[b].src == src && t->bkt[b].dst == dst) { bi = (int)b; break; }
                    if (bi < 0) {
                        if (t->n_buckets >= MAX_BUCKETS) flush_copy_buckets_slow(e, t);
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
    CbTrack* t = find_cb_slot_fast(cb);
    if (__builtin_expect(t != (CbTrack*)0, 0)) {
        flush_cb_all(e, t);
        if (mark_dirty) t->dirty_non_cpyb = 1;
    }
}

/* Transfer / Clear / Resolve / Query-copy commands (mark_dirty = 1) */
static void my_cpyb2(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_cpyb2) e->next_cpyb2(cb,info); }
static void my_cpyb2_khr(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_cpyb2_khr) e->next_cpyb2_khr(cb,info); }
static void my_fillb(VkCommandBuffer cb, VkBuffer b, uint64_t o, uint64_t s, uint32_t d) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_fillb(cb,b,o,s,d); }
static void my_updb(VkCommandBuffer cb, VkBuffer b, uint64_t o, uint64_t s, const void* d) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_updb(cb,b,o,s,d); }
static void my_b2i(VkCommandBuffer cb, VkBuffer b, VkImage i, int32_t l, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_b2i(cb,b,i,l,c,r); }
static void my_b2i2(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_b2i2) e->next_b2i2(cb,info); }
static void my_b2i2_khr(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_b2i2_khr) e->next_b2i2_khr(cb,info); }
static void my_i2b(VkCommandBuffer cb, VkImage i, int32_t l, VkBuffer b, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_i2b(cb,i,l,b,c,r); }
static void my_i2b2(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_i2b2) e->next_i2b2(cb,info); }
static void my_i2b2_khr(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_i2b2_khr) e->next_i2b2_khr(cb,info); }
static void my_cimg(VkCommandBuffer cb, VkImage s, int32_t sl, VkImage d, int32_t dl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_cimg(cb,s,sl,d,dl,c,r); }
static void my_cimg2(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_cimg2) e->next_cimg2(cb,info); }
static void my_cimg2_khr(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_cimg2_khr) e->next_cimg2_khr(cb,info); }
static void my_blit(VkCommandBuffer cb, VkImage s, int32_t sl, VkImage d, int32_t dl, uint32_t c, const void* r, int32_t f) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_blit(cb,s,sl,d,dl,c,r,f); }
static void my_blit2(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_blit2) e->next_blit2(cb,info); }
static void my_blit2_khr(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_blit2_khr) e->next_blit2_khr(cb,info); }
static void my_resolve(VkCommandBuffer cb, VkImage s, int32_t sl, VkImage d, int32_t dl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_resolve(cb,s,sl,d,dl,c,r); }
static void my_resolve2(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_resolve2) e->next_resolve2(cb,info); }
static void my_resolve2_khr(VkCommandBuffer cb, const void* info) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); if (e->next_resolve2_khr) e->next_resolve2_khr(cb,info); }
static void my_copy_qpr(VkCommandBuffer cb, VkQueryPool qp, uint32_t fq, uint32_t qc, VkBuffer db, uint64_t off, uint64_t st, uint32_t fl) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_copy_qpr(cb,qp,fq,qc,db,off,st,fl); }
static void my_clrc(VkCommandBuffer cb, VkImage i, int32_t l, const void* cl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_clrc(cb,i,l,cl,c,r); }
static void my_clrds(VkCommandBuffer cb, VkImage i, int32_t l, const void* cl, uint32_t c, const void* r) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,1); e->next_clrds(cb,i,l,cl,c,r); }

/* RenderPass / Rendering / Dispatch / Execute / Sync2 / Events (mark_dirty = 0; vkCmdDraw* unhooked!) */
static void my_brp(VkCommandBuffer cb, const void* bi, uint32_t c) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_brp(cb,bi,c); }
static void my_brp2(VkCommandBuffer cb, const void* bi, const void* si) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_brp2) e->next_brp2(cb,bi,si); }
static void my_brp2_khr(VkCommandBuffer cb, const void* bi, const void* si) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_brp2_khr) e->next_brp2_khr(cb,bi,si); }
static void my_brend(VkCommandBuffer cb, const void* ri) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_brend) e->next_brend(cb,ri); }
static void my_brend_khr(VkCommandBuffer cb, const void* ri) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_brend_khr) e->next_brend_khr(cb,ri); }
static void my_disp(VkCommandBuffer cb, uint32_t x, uint32_t y, uint32_t z) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_disp(cb,x,y,z); }
static void my_dispi(VkCommandBuffer cb, VkBuffer b, uint64_t o) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_dispi(cb,b,o); }
static void my_exec(VkCommandBuffer cb, uint32_t n, const VkCommandBuffer* scb) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_exec(cb,n,scb); }
static void my_bar2(VkCommandBuffer cb, const void* dep) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_cmd_pipeline_barrier2) e->next_cmd_pipeline_barrier2(cb, dep); }
static void my_bar2_khr(VkCommandBuffer cb, const void* dep) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_cmd_pipeline_barrier2_khr) e->next_cmd_pipeline_barrier2_khr(cb, dep); }
static void my_set_ev(VkCommandBuffer cb, VkEvent ev, uint32_t sm) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_set_ev(cb,ev,sm); }
static void my_set_ev2(VkCommandBuffer cb, VkEvent ev, const void* dep) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_set_ev2) e->next_set_ev2(cb,ev,dep); }
static void my_set_ev2_khr(VkCommandBuffer cb, VkEvent ev, const void* dep) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_set_ev2_khr) e->next_set_ev2_khr(cb,ev,dep); }
static void my_wait_ev(VkCommandBuffer cb, uint32_t ec, const VkEvent* evs, uint32_t ss, uint32_t ds, uint32_t mbc, const VkMemoryBarrier* pmb, uint32_t bmbc, const VkBufferMemoryBarrier* pbmb, uint32_t imbc, const VkImageMemoryBarrier* pimb) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_wait_ev(cb,ec,evs,ss,ds,mbc,pmb,bmbc,pbmb,imbc,pimb); }
static void my_wait_ev2(VkCommandBuffer cb, uint32_t ec, const VkEvent* evs, const void* deps) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_wait_ev2) e->next_wait_ev2(cb,ec,evs,deps); }
static void my_wait_ev2_khr(VkCommandBuffer cb, uint32_t ec, const VkEvent* evs, const void* deps) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_wait_ev2_khr) e->next_wait_ev2_khr(cb,ec,evs,deps); }
static void my_rst_ev(VkCommandBuffer cb, VkEvent ev, uint32_t sm) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); e->next_rst_ev(cb,ev,sm); }
static void my_rst_ev2(VkCommandBuffer cb, VkEvent ev, uint64_t sm) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_rst_ev2) e->next_rst_ev2(cb,ev,sm); }
static void my_rst_ev2_khr(VkCommandBuffer cb, VkEvent ev, uint64_t sm) { DeviceEntry* e=find_device(get_dispatch_key(cb)); flush_for_other_cmd(e,cb,0); if (e->next_rst_ev2_khr) e->next_rst_ev2_khr(cb,ev,sm); }

/* --- Fix #6 + #8: Spec-Clean Pipeline Barrier Narrowing + Safe T2T Deferral --- */
static void my_vkCmdPipelineBarrier(
    VkCommandBuffer cmd, uint32_t srcStage, uint32_t dstStage, uint32_t depFlags,
    uint32_t mbCnt, const VkMemoryBarrier* pMB,
    uint32_t bmbCnt, const VkBufferMemoryBarrier* pBMB,
    uint32_t imbCnt, const VkImageMemoryBarrier* pIMB)
{
    DeviceEntry* e = find_device(get_dispatch_key(cmd));
    if (__builtin_expect(!e || !e->next_cmd_pipeline_barrier, 0)) return;

    CbTrack* t = (g_opt_copy_batch || g_opt_t2t) ? find_cb_slot_fast(cmd) : (CbTrack*)0;
    if (__builtin_expect(t != (CbTrack*)0, 0)) {
        if (g_opt_t2t && srcStage == 0x1000u && dstStage == 0x1000u &&
            mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
            (pMB[0].srcAccessMask == 0x1800u || pMB[0].srcAccessMask == 0x1000u) &&
            pMB[0].dstAccessMask == 0x1000u && !t->dirty_non_cpyb) {
            if (!t->pending_t2t) {
                t->pending_src_access = pMB[0].srcAccessMask;
                t->pending_dep = depFlags;
            } else {
                t->pending_src_access |= pMB[0].srcAccessMask;
                t->pending_dep |= depFlags;
            }
            t->pending_t2t = 1;
            return;
        }
        flush_copy_buckets(e, t);
        if (g_opt_t2t) {
            int covers_t2t = 0;
            if ((srcStage & (0x1000u | 0x10000u)) && (dstStage & (0x1000u | 0x10000u)) && mbCnt > 0 && pMB) {
                for (uint32_t i = 0; i < mbCnt; ++i) {
                    if ((pMB[i].srcAccessMask & (0x1000u | 0x10000u)) &&
                        (pMB[i].dstAccessMask & (0x1000u | 0x10000u))) {
                        covers_t2t = 1;
                        break;
                    }
                }
            }
            if (covers_t2t) {
                t->pending_t2t = 0; t->pending_src_access = 0x1000u;
                t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
            } else if (t->pending_t2t) {
                emit_t2t_now(e, t->cb, t->pending_dep, t->pending_src_access);
                t->pending_t2t = 0; t->pending_src_access = 0x1000u;
                t->n_writes = 0; t->n_reads = 0; t->dirty_non_cpyb = 0;
            }
        }
    }

    /* Fix #6: Spec-clean Patterns 1-4 strictly on graphics-capable CBs (1-cycle all_qfam_gfx fast path) */
    if (g_opt_barriers >= 1) {
        int is_gfx = __builtin_expect(e->all_qfam_gfx, 1) ? 1 : (t ? (int)t->is_gfx : cb_meta_is_gfx(cmd));
        if (is_gfx) {
            if (srcStage == 0x800u && dstStage == 0x10000u &&
                mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
                pMB[0].srcAccessMask == 0x40u && pMB[0].dstAccessMask == 0x8045u) {
                VkMemoryBarrier mb = pMB[0]; mb.dstAccessMask = 0x086fu;
                uint32_t dst_st = 0x188eu | e->gfx_extra_stages;
                e->next_cmd_pipeline_barrier(cmd, 0x800u, dst_st, depFlags, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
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
                uint32_t sh_st = 0x0888u | e->gfx_extra_stages;
                if (all_5to6) { e->next_cmd_pipeline_barrier(cmd, sh_st, 0x1000u, depFlags, 0, (const VkMemoryBarrier*)0, 0, (const VkBufferMemoryBarrier*)0, imbCnt, pIMB); return; }
                if (all_6to5) { e->next_cmd_pipeline_barrier(cmd, 0x1000u, sh_st, depFlags, 0, (const VkMemoryBarrier*)0, 0, (const VkBufferMemoryBarrier*)0, imbCnt, pIMB); return; }
            }
            if (srcStage == 0x1000u && dstStage == 0x188au &&
                mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
                pMB[0].srcAccessMask == 0x1000u && pMB[0].dstAccessMask == 0x18009u) {
                VkMemoryBarrier mb = pMB[0]; mb.dstAccessMask = 0x186bu;
                e->next_cmd_pipeline_barrier(cmd, 0x1000u, 0x188eu, depFlags, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
                return;
            }
            if (srcStage == 0x1000u && dstStage == 0x1004u &&
                mbCnt == 1 && bmbCnt == 0 && imbCnt == 0 && pMB &&
                pMB[0].srcAccessMask == 0x1000u && pMB[0].dstAccessMask == 0x8002u) {
                VkMemoryBarrier mb = pMB[0]; mb.dstAccessMask = 0x0806u;
                e->next_cmd_pipeline_barrier(cmd, 0x1000u, 0x1004u, depFlags, 1, &mb, 0, (const VkBufferMemoryBarrier*)0, 0, (const VkImageMemoryBarrier*)0);
                return;
            }
        }
    }
    e->next_cmd_pipeline_barrier(cmd, srcStage, dstStage, depFlags, mbCnt, pMB, bmbCnt, pBMB, imbCnt, pIMB);
}

static VkResult my_acq(VkDevice d, VkSwapchainKHR sw, uint64_t to, VkSemaphore sem, VkFence f, uint32_t* idx) {
    DeviceEntry* e = find_device(get_dispatch_key(d));
    VkResult r = e->next_acq(d, sw, to, sem, f, idx);
    if (g_opt_wait_stage && (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) && sem) record_acq_sem(sem);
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
                    if (m == 0x10000u && consume_acq_sem(si[i].pWaitSemaphores[j])) { m = 0x1C00u; sm = 1; }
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

    const VkSwapchainCreateInfoKHR* use_ci = pCreateInfo;
    VkSwapchainCreateInfoKHR mod_ci;
    VkSurfaceFullScreenExclusiveInfoEXT_Min fse_info;

    /* Fix #10: Prepend VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT if not already in pNext */
    if (g_no_fse && e->has_fse_ext && pCreateInfo) {
        int already_has_fse_info = 0;
        const VkBaseInStructure* cur = (const VkBaseInStructure*)pCreateInfo->pNext;
        while (cur) {
            if (cur->sType == VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT) {
                already_has_fse_info = 1;
                break;
            }
            cur = cur->pNext;
        }
        if (!already_has_fse_info) {
            fse_info.sType = VK_STRUCTURE_TYPE_SURFACE_FULL_SCREEN_EXCLUSIVE_INFO_EXT;
            fse_info.pNext = (void*)pCreateInfo->pNext;
            fse_info.fullScreenExclusive = VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT;
            mod_ci = *pCreateInfo;
            mod_ci.pNext = &fse_info;
            use_ci = &mod_ci;
        }
    }

    VkResult r = e->next_create_swapchain(device, use_ci, pAllocator, pSwapchain);
    if (r == VK_SUCCESS) {
        /* Pin active rendering device as g_primary_dev so find_device() never misses */
        __atomic_store_n(&g_primary_dev, e, __ATOMIC_RELEASE);
        if (g_opt_wait_stage) clear_acq_sems();
        if (use_ci == &mod_ci) layer_log("vkCreateSwapchainKHR: chained VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT");
        if (g_fix_fs_res && pCreateInfo && pSwapchain && *pSwapchain) {
            fs_on_swapchain_created(e->instance, device, *pSwapchain, pCreateInfo->surface,
                                    pCreateInfo->imageExtent.width, pCreateInfo->imageExtent.height);
        }
    }
    return r;
}

static void my_vkDestroySwapchainKHR(VkDevice device, VkSwapchainKHR swapchain, const void* pAllocator) {
    DeviceEntry* e = find_device(get_dispatch_key(device));
    /* Persist private VK_NULL_HANDLE cache on resize/shutdown even if vkDestroyDevice is skipped */
    if (e && g_null_pcache) save_null_pcache_if_dirty(e, device);
    if (g_opt_wait_stage) clear_acq_sems();
    if (g_fix_fs_res && swapchain) {
        AcquireSRWLockExclusive(&g_fs_lock);
        if (g_fs.swapchain == swapchain) g_fs.swapchain = 0;
        ReleaseSRWLockExclusive(&g_fs_lock);
    }
    if (e && e->next_destroy_swapchain) e->next_destroy_swapchain(device, swapchain, pAllocator);
}

VK_LAYER_EXPORT PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char* pName) {
    init_config();
    if (!pName) return (PFN_vkVoidFunction)0;
    if (my_strcmp(pName, "vkGetDeviceProcAddr") == 0)          return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (my_strcmp(pName, "vkDestroyDevice") == 0)              return (PFN_vkVoidFunction)my_vkDestroyDevice;
    if (my_strcmp(pName, "vkMergePipelineCaches") == 0)        return (PFN_vkVoidFunction)my_vkMergePipelineCaches;
    if (my_strcmp(pName, "vkGetPipelineCacheData") == 0)       return (PFN_vkVoidFunction)my_vkGetPipelineCacheData;
    if (my_strcmp(pName, "vkCreateDescriptorSetLayout") == 0)  return (PFN_vkVoidFunction)my_vkCreateDescriptorSetLayout;
    if (my_strcmp(pName, "vkCreateDescriptorPool") == 0)       return (PFN_vkVoidFunction)my_vkCreateDescriptorPool;
    if (my_strcmp(pName, "vkUpdateDescriptorSets") == 0)       return (PFN_vkVoidFunction)my_vkUpdateDescriptorSets;

    DeviceEntry* e = device ? find_device(get_dispatch_key(device)) : (DeviceEntry*)0;

    if (g_mode != 2 || g_null_pcache) {
        if (my_strcmp(pName, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)my_vkCreateGraphicsPipelines;
        if (my_strcmp(pName, "vkCreateComputePipelines") == 0)  return (PFN_vkVoidFunction)my_vkCreateComputePipelines;
        if (my_strcmp(pName, "vkCreatePipelineCache") == 0)     return (PFN_vkVoidFunction)my_vkCreatePipelineCache;
        if (my_strcmp(pName, "vkDestroyPipelineCache") == 0)    return (PFN_vkVoidFunction)my_vkDestroyPipelineCache;
    }

    if (g_opt_barriers || g_opt_t2t || g_opt_copy_batch) {
        if (my_strcmp(pName, "vkCmdPipelineBarrier") == 0)      return (PFN_vkVoidFunction)my_vkCmdPipelineBarrier;
        if (my_strcmp(pName, "vkCreateCommandPool") == 0)       return (PFN_vkVoidFunction)my_vkCreateCommandPool;
        if (my_strcmp(pName, "vkDestroyCommandPool") == 0)      return (PFN_vkVoidFunction)my_vkDestroyCommandPool;
        if (my_strcmp(pName, "vkResetCommandPool") == 0)        return (PFN_vkVoidFunction)my_vkResetCommandPool;
        if (my_strcmp(pName, "vkAllocateCommandBuffers") == 0)  return (PFN_vkVoidFunction)my_vkAllocateCommandBuffers;
        if (my_strcmp(pName, "vkFreeCommandBuffers") == 0)      return (PFN_vkVoidFunction)my_vkFreeCommandBuffers;
    }

    if (g_opt_t2t || g_opt_copy_batch) {
        if (my_strcmp(pName, "vkBeginCommandBuffer") == 0)      return (PFN_vkVoidFunction)my_bcb;
        if (my_strcmp(pName, "vkEndCommandBuffer") == 0)        return (PFN_vkVoidFunction)my_ecb;
        if (my_strcmp(pName, "vkResetCommandBuffer") == 0)      return (PFN_vkVoidFunction)my_rcb;
        if (my_strcmp(pName, "vkCmdCopyBuffer") == 0)           return (PFN_vkVoidFunction)my_cpyb;
        if (my_strcmp(pName, "vkCmdFillBuffer") == 0)           return (PFN_vkVoidFunction)my_fillb;
        if (my_strcmp(pName, "vkCmdUpdateBuffer") == 0)         return (PFN_vkVoidFunction)my_updb;
        if (my_strcmp(pName, "vkCmdCopyBufferToImage") == 0)    return (PFN_vkVoidFunction)my_b2i;
        if (my_strcmp(pName, "vkCmdCopyImageToBuffer") == 0)    return (PFN_vkVoidFunction)my_i2b;
        if (my_strcmp(pName, "vkCmdCopyImage") == 0)            return (PFN_vkVoidFunction)my_cimg;
        if (my_strcmp(pName, "vkCmdBlitImage") == 0)            return (PFN_vkVoidFunction)my_blit;
        if (my_strcmp(pName, "vkCmdResolveImage") == 0)         return (PFN_vkVoidFunction)my_resolve;
        if (my_strcmp(pName, "vkCmdCopyQueryPoolResults") == 0) return (PFN_vkVoidFunction)my_copy_qpr;
        if (my_strcmp(pName, "vkCmdClearColorImage") == 0)      return (PFN_vkVoidFunction)my_clrc;
        if (my_strcmp(pName, "vkCmdClearDepthStencilImage") == 0) return (PFN_vkVoidFunction)my_clrds;
        if (my_strcmp(pName, "vkCmdBeginRenderPass") == 0)      return (PFN_vkVoidFunction)my_brp;
        if (my_strcmp(pName, "vkCmdDispatch") == 0)             return (PFN_vkVoidFunction)my_disp;
        if (my_strcmp(pName, "vkCmdDispatchIndirect") == 0)     return (PFN_vkVoidFunction)my_dispi;
        if (my_strcmp(pName, "vkCmdExecuteCommands") == 0)      return (PFN_vkVoidFunction)my_exec;
        if (my_strcmp(pName, "vkCmdSetEvent") == 0)             return (PFN_vkVoidFunction)my_set_ev;
        if (my_strcmp(pName, "vkCmdWaitEvents") == 0)           return (PFN_vkVoidFunction)my_wait_ev;
        if (my_strcmp(pName, "vkCmdResetEvent") == 0)           return (PFN_vkVoidFunction)my_rst_ev;

        /* Vulkan 1.2/1.3 & KHR commands: only return hook if downstream driver supports the function */
        if (my_strcmp(pName, "vkCmdPipelineBarrier2") == 0)      return (!e || e->next_cmd_pipeline_barrier2) ? (PFN_vkVoidFunction)my_bar2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdPipelineBarrier2KHR") == 0)   return (!e || e->next_cmd_pipeline_barrier2_khr) ? (PFN_vkVoidFunction)my_bar2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdBeginRenderPass2") == 0)      return (!e || e->next_brp2) ? (PFN_vkVoidFunction)my_brp2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdBeginRenderPass2KHR") == 0)   return (!e || e->next_brp2_khr) ? (PFN_vkVoidFunction)my_brp2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdBeginRendering") == 0)        return (!e || e->next_brend) ? (PFN_vkVoidFunction)my_brend : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdBeginRenderingKHR") == 0)     return (!e || e->next_brend_khr) ? (PFN_vkVoidFunction)my_brend_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyBuffer2") == 0)           return (!e || e->next_cpyb2) ? (PFN_vkVoidFunction)my_cpyb2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyBuffer2KHR") == 0)        return (!e || e->next_cpyb2_khr) ? (PFN_vkVoidFunction)my_cpyb2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyBufferToImage2") == 0)    return (!e || e->next_b2i2) ? (PFN_vkVoidFunction)my_b2i2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyBufferToImage2KHR") == 0) return (!e || e->next_b2i2_khr) ? (PFN_vkVoidFunction)my_b2i2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyImageToBuffer2") == 0)    return (!e || e->next_i2b2) ? (PFN_vkVoidFunction)my_i2b2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyImageToBuffer2KHR") == 0) return (!e || e->next_i2b2_khr) ? (PFN_vkVoidFunction)my_i2b2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyImage2") == 0)            return (!e || e->next_cimg2) ? (PFN_vkVoidFunction)my_cimg2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdCopyImage2KHR") == 0)         return (!e || e->next_cimg2_khr) ? (PFN_vkVoidFunction)my_cimg2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdBlitImage2") == 0)            return (!e || e->next_blit2) ? (PFN_vkVoidFunction)my_blit2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdBlitImage2KHR") == 0)         return (!e || e->next_blit2_khr) ? (PFN_vkVoidFunction)my_blit2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdResolveImage2") == 0)         return (!e || e->next_resolve2) ? (PFN_vkVoidFunction)my_resolve2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdResolveImage2KHR") == 0)      return (!e || e->next_resolve2_khr) ? (PFN_vkVoidFunction)my_resolve2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdSetEvent2") == 0)             return (!e || e->next_set_ev2) ? (PFN_vkVoidFunction)my_set_ev2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdSetEvent2KHR") == 0)          return (!e || e->next_set_ev2_khr) ? (PFN_vkVoidFunction)my_set_ev2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdWaitEvents2") == 0)           return (!e || e->next_wait_ev2) ? (PFN_vkVoidFunction)my_wait_ev2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdWaitEvents2KHR") == 0)        return (!e || e->next_wait_ev2_khr) ? (PFN_vkVoidFunction)my_wait_ev2_khr : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdResetEvent2") == 0)           return (!e || e->next_rst_ev2) ? (PFN_vkVoidFunction)my_rst_ev2 : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkCmdResetEvent2KHR") == 0)        return (!e || e->next_rst_ev2_khr) ? (PFN_vkVoidFunction)my_rst_ev2_khr : (PFN_vkVoidFunction)0;
    }

    if (g_opt_wait_stage) {
        if (my_strcmp(pName, "vkAcquireNextImageKHR") == 0) return (!e || e->next_acq) ? (PFN_vkVoidFunction)my_acq : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkQueueSubmit") == 0)         return (PFN_vkVoidFunction)my_qsub;
    }

    if (g_fix_fs_res || g_no_fse || g_opt_wait_stage || g_null_pcache) {
        if (my_strcmp(pName, "vkCreateSwapchainKHR") == 0)  return (!e || e->next_create_swapchain) ? (PFN_vkVoidFunction)my_vkCreateSwapchainKHR : (PFN_vkVoidFunction)0;
        if (my_strcmp(pName, "vkDestroySwapchainKHR") == 0) return (!e || e->next_destroy_swapchain) ? (PFN_vkVoidFunction)my_vkDestroySwapchainKHR : (PFN_vkVoidFunction)0;
    }

    if (!e || !e->next_gdpa) return (PFN_vkVoidFunction)0;
    return e->next_gdpa(device, pName);
}

VK_LAYER_EXPORT PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char* pName) {
    init_config();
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

    /* Forward core device/pipeline hooks so direct gipa(instance, ...) lookups never bypass our layer */
    if (my_strcmp(pName, "vkDestroyDevice") == 0)         return (PFN_vkVoidFunction)my_vkDestroyDevice;
    if (my_strcmp(pName, "vkMergePipelineCaches") == 0)   return (PFN_vkVoidFunction)my_vkMergePipelineCaches;
    if (my_strcmp(pName, "vkGetPipelineCacheData") == 0)  return (PFN_vkVoidFunction)my_vkGetPipelineCacheData;
    if (g_mode != 2 || g_null_pcache) {
        if (my_strcmp(pName, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)my_vkCreateGraphicsPipelines;
        if (my_strcmp(pName, "vkCreateComputePipelines") == 0)  return (PFN_vkVoidFunction)my_vkCreateComputePipelines;
        if (my_strcmp(pName, "vkCreatePipelineCache") == 0)     return (PFN_vkVoidFunction)my_vkCreatePipelineCache;
        if (my_strcmp(pName, "vkDestroyPipelineCache") == 0)    return (PFN_vkVoidFunction)my_vkDestroyPipelineCache;
    }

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
    (void)lpvReserved;
    if (fdwReason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        /* Lock-free teardown under Loader Lock: NEVER acquire SRWLOCK or do file I/O here! */
        __atomic_store_n(&g_fs_stop, 1, __ATOMIC_RELEASE);
        if (g_fix_fs_res && __atomic_load_n(&g_fs.applied, __ATOMIC_ACQUIRE)) {
            const uint16_t* dev = g_fs.dev_name[0] ? g_fs.dev_name : (const uint16_t*)0;
            ChangeDisplaySettingsExW(dev, (DEVMODEW_Min*)0, (void*)0, 0, (void*)0);
            __atomic_store_n(&g_fs.applied, 0, __ATOMIC_RELEASE);
        }
        if (__atomic_exchange_n(&g_uef_installed, 0, __ATOMIC_ACQ_REL)) {
            SetUnhandledExceptionFilter(g_prev_uef);
        }
    }
    return 1;
}
