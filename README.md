# BeamNG.drive Intel Iris Xe Vulkan Fix (v6.2.1)

A lightweight, zero-CRT Windows x64 Vulkan implicit layer (`VkLayer_intel_pcache_fix.dll`) and custom launcher that fixes crashes, exploding triangle artifacts, slow cold/warm shader loading, fullscreen/Volume-OSD black flashes, AMD FSR 3 initialization errors, and GPU under-utilization in **BeamNG.drive (v0.41+)** on **Intel Gen12 Iris Xe** integrated GPUs (`igvk64.dll`) — without modifying any game files or lowering graphics quality.

> [!NOTE]
> Independent community project — not affiliated with BeamNG GmbH or Intel. Zero game files are modified; the layer is loaded purely per-launch via `VK_ADD_IMPLICIT_LAYER_PATH` and unloads completely when you close the game.

---

## Screenshots (Intel Iris Xe G7 80EU, `1280×720`, FSR 3 50%)

| ETK Driver Experience Center — Bloom ON (`99% GPU @ 1150 MHz`) | ETK Driver Experience Center — Opt-in Bloom OFF (`100% GPU @ 1150 MHz`) |
|---|---|
| ![ETK Driver Experience Center — Bloom ON](docs/screenshots/driver_training_bloom_on.png) | ![ETK Driver Experience Center — Bloom OFF](docs/screenshots/driver_training_bloom_off.png) |

**West Coast USA — Artifact-free Vulkan (`99% GPU @ 1200 MHz`, `56 °C`, zero exploding triangles):**

![West Coast USA on Intel Iris Xe Vulkan](docs/screenshots/west_coast_usa_vulkan.png)

---

## What It Fixes (10 Fixes in v6.2.1)

| # | Issue on Intel Iris Xe (`igvk64.dll`) | Fix in `VkLayer_intel_pcache_fix` | Toggle (Env Var) |
|---|---|---|---|
| **1** | Pipeline cache crash in `vkGetPipelineCacheData` / `vkMergePipelineCaches` (plus `skip` mode left `pipelinecache.vk.db` empty, causing 5× slower loads; and FSR 3.1.4 passes `VK_NULL_HANDLE`, recompiling shaders on every create/resize) | **Per-`VkPipelineCache` SRWLOCK hierarchy** (`exclusive` default) allows parallel compilation across separate caches while serializing same-cache access and cleanly persisting `pipelinecache.vk.db`, plus a **persistent private pipeline cache** (`intel_vk_null_pcache.bin`) automatically substituted for `VK_NULL_HANDLE` pipelines (dramatically speeding up FSR 3.1.4 rebuilds) | `INTEL_PCACHE_FIX_MODE=exclusive\|sync\|skip` (`exclusive`), `INTEL_NULL_PCACHE=1` (`1`) |
| **2** | Bindless descriptor heap overflow (`VK_ERROR_FRAGMENTATION` → crash / exploding triangles) — BeamNG requests `16 × 65,792 = 1,052,672` sampled images, exceeding Intel's `1,048,576` hardware limit | Caps the bindless `SAMPLED_IMAGE` array from `65,536` to `16,384` slots (~4× West Coast USA's actual ~4,100 textures), scales the pool while preserving all 16 sets, and clamps out-of-range startup dummy writes | Always on |
| **3** | AMD FSR 3.1.4 Vulkan init failure (`error 0x3` / `VK_ERROR_OUT_OF_HOST_MEMORY`) — `amd_fidelityfx_vk.dll` requests `5 × 1,024,000` descriptors | Preserves `maxSets=2000` while capping per-type descriptor pool counts so FSR 3.1.4 initializes cleanly on Vulkan | Always on |
| **4** | Forced synchronous `vkQueueSubmit()` / `vkDeviceWaitIdle()` (~86% GPU ceiling) — `igvk64.dll` has a hardcoded `"BeamNG"` app profile workaround | Rewrites `VkApplicationInfo.pApplicationName` from `"BeamNG"` → `"BeamNG_Async"`, restoring standard async Vulkan pipelining and **98–100% GPU utilization** | `INTEL_ASYNC_SUBMIT=1` (`1`) |
| **5** | Redundant `VK_NV_device_diagnostic_checkpoints` / address binding report overhead | Hides NV diagnostic extensions during device extension enumeration | `INTEL_NO_DIAG=1` (`1`) |
| **6** | Overly broad `ALL_COMMANDS` / `MEMORY_READ` / `MEMORY_WRITE` pipeline barriers per frame triggering unnecessary Gen12 `PIPE_CONTROL` flushes | **Spec-clean narrowing** of four verified barrier patterns (hazardous Pattern 5 removed; Pattern 1 widens to `TESSELLATION\|GEOMETRY_SHADER` and applies only to graphics-capable command buffers; Pattern 3 includes `VERTEX_INPUT` for `INDEX_READ` compliance) + lock-free primary-device dispatch | `INTEL_OPT_BARRIERS=1` (`1`=spec-clean, `0`=off; default `1`) |
| **7** | **Opt-in DX12 Bloom Parity:** On Iris Xe, BeamNG's DX12 renderer automatically skips `PostFxBloom` (`R11G11B10_FLOAT` lacks UAV typed load), whereas Vulkan runs the full ~1.1 ms compute Bloom mip chain | Opt-in `INTEL_NO_BLOOM=1` clears `VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT` on `VK_FORMAT_B10G11R11_UFLOAT_PACK32`, cleanly triggering BeamNG's native C++ Bloom-skip path (**+2–3% FPS**, ~0.4% daylight RGB diff, matches DX12) | `INTEL_NO_BLOOM=0` (default **OFF**; dedicated button in launcher) |
| **8** | Hundreds of tiny 112-byte `vkCmdCopyBuffer` commands (~673/frame) + redundant `TRANSFER→TRANSFER` global barriers + `ALL_COMMANDS` swapchain acquire wait stage | **Spec-clean, near-zero-CPU** multi-bucket `vkCmdCopyBuffer` batching & contiguous slice merging (unhooked `vkCmdDraw*`, lazy `CbTrack` + 128-bit active bitmask, full Vulkan 1.2/1.3 command flush coverage, zero CB slot leaks) + hazard-tracked `T2T` barrier elision + read-guarded atomic swapchain acquire wait-stage narrowing to `TRANSFER\|COLOR_ATTACHMENT_OUTPUT\|COMPUTE_SHADER` | `INTEL_OPT_COPY_BATCH=1`, `INTEL_OPT_T2T=1`, `INTEL_OPT_WAIT_STAGE=1` (all default `1`) |
| **9** | Sub-native Fullscreen resolution changes, loading hangs (`Ghost` windows), `Win+Tab` / 3-finger Task View, & Alt-Tab leave BeamNG Vulkan stuck in a top-left box, flashing black, or bouncing out of Task View | **Rebuilt, Ghost-immune & DX12-parity Task View** focus watcher (`IsHungAppWindow` + `"Ghost"` / `WS_EX_NOACTIVATE` / `WS_EX_TOOLWINDOW` transient-overlay filtering) scoped to the owning instance/device/HWND — never hijacks Borderless Windowed mode, ignores loading hangs and Windows Volume OSD, immediately minimizes (`ShowWindowAsync(SW_MINIMIZE)`) and restores native desktop on `Win+Tab` / 3-finger Task View (matching DX12's 2-flip fluidity with zero bounce-back), cleanly restores on Alt-Tab/UWP/exit/crash (lock-free `DLL_PROCESS_DETACH`), and re-applies fullscreen on return | `INTEL_FIX_FS_RES=1` (`1`) |
| **10** | Windows 11 + Intel WSI drops out of Fullscreen Exclusive / DirectFlip on Volume OSD or desktop notifications, causing black flashes and breaking `PrintWindow`/OBS capture | Automatically enables `VK_KHR_get_surface_capabilities2` + `VK_EXT_full_screen_exclusive` when supported by `igvk64.dll` and prepends `VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT` to `VkSwapchainCreateInfoKHR::pNext`, keeping smooth DWM flip presentation with **zero Volume-OSD black flashes** and crisp `PrintWindow`/OBS capture | `INTEL_NO_FSE=1` (`1`) |

### Environment Variables Reference

| Variable | Default | Description |
|---|---|---|
| `ENABLE_INTEL_PCACHE_FIX` | *(required=`1`)* | Enables the implicit Vulkan layer when set to `1` |
| `INTEL_PCACHE_FIX_MODE` | `exclusive` | Pipeline cache mode: `exclusive` (per-cache SRWLOCK, fast warm loads), `sync` (merge/serialize lock only), or `skip` (no-op cache serialization) |
| `INTEL_NULL_PCACHE` | `1` | Persistent private `VkPipelineCache` (`intel_vk_null_pcache.bin`) for `VK_NULL_HANDLE` pipelines such as AMD FSR 3.1.4 compute shaders |
| `INTEL_NO_FSE` | `1` | Requests `VK_EXT_full_screen_exclusive` with `VK_FULL_SCREEN_EXCLUSIVE_DISALLOWED_EXT` to eliminate Volume-OSD / DWM FSE black flashes |
| `INTEL_OPT_BARRIERS` | `1` | `1` = spec-clean barrier narrowing (Patterns 1–4 on graphics CBs); `0` = off |
| `INTEL_ASYNC_SUBMIT` | `1` | Rewrites app name from `"BeamNG"` to `"BeamNG_Async"` to bypass Intel's forced sync-submit profile |
| `INTEL_NO_DIAG` | `1` | Hides NV diagnostic checkpoint / address-binding extensions |
| `INTEL_OPT_COPY_BATCH` | `1` | Multi-bucket `vkCmdCopyBuffer` batching and contiguous slice merging |
| `INTEL_OPT_T2T` | `1` | Byte-range hazard-tracked `TRANSFER→TRANSFER` global barrier elision |
| `INTEL_OPT_WAIT_STAGE` | `1` | Narrows swapchain acquire semaphore wait stage to `TRANSFER\|COLOR_ATTACHMENT_OUTPUT\|COMPUTE_SHADER` |
| `INTEL_FIX_FS_RES` | `1` | Ghost-immune sub-native Fullscreen resolution & Alt-Tab mode recovery |
| `INTEL_NO_BLOOM` | `0` | Opt-in DX12 Bloom-skip parity (`1` = disable compute Bloom for +2–3% FPS; `0` = Bloom ON) |
| `INTEL_PCACHE_FIX_LOG` | *(unset)* | Optional file path to write detailed layer diagnostic logs |

---

## Verified Benchmarks

Tested on **Dell Inspiron 15 3520 — Intel Core i5-1135G7 (Tiger Lake 4C/8T), Intel Iris Xe G7 80EU (`0x8086:0x9a49`), 12 GB Flex-Channel DDR4-2667, Windows 11 Pro, Intel Driver `32.0.101.7095`**, `1280×720`, Low Lighting/Shadows, SSAO Off, **FSR 3.1.4 (50%)**, `driver_training` (Scintilla Drag), visually verified artifact-free on both `driver_training` and `west_coast_usa`:

| Configuration | Avg FPS | Min / P10 FPS | GPU Usage | CPU Usage | Notes |
|---|---|---|---|---|---|
| Stock Vulkan (unpatched) | `0` (crash) | — | — | — | Bindless overflow + pcache crash + FSR 3 error `0x3` |
| Vulkan v1 (crash/bindless/FSR 3 fix only) | `~18.5` | — | `~86%` | — | Throttled by Intel's sync-submit `"BeamNG"` profile |
| Vulkan v3 (`BeamNG_Async` + no diag) | `20.48` | `— / 19.35` | `96.1%` | — | Restored async Vulkan pipelining |
| Vulkan v4 (`+ INTEL_OPT_BARRIERS=2`) | `21.79` | `— / 20.95` | `97.5%` | — | Narrowed ~105 overly broad Gen12 barriers/frame |
| DX12 Intel-Safe (`2.2 GHz` CPU cap, Bloom auto-off) | `23.50` | `22.6 / 22.8` | `98.8%` | **`88.9%`** | Nearly double the CPU load of Vulkan |
| **Vulkan v5 + `-luamimalloc` (Bloom ON)** | `23.76` | `23.5 / 23.5` | `97.9%` | **`43.5%`** | Beats DX12 even with Bloom ON at half the CPU |
| **Vulkan v5 + `INTEL_NO_BLOOM=1` (DX12 Parity)** | `24.28` | `23.7 / 24.0` | `97.8–100%` | **`44.1%`** | Exact DX12 Bloom-skip parity (+2.2% FPS) |
| **Vulkan v6 (`+ CopyBatch + T2T + WaitStage`)** | **`+0.10 to +0.45`** over v5 (`3/3` A-B wins) | **`+0.1 to +0.6` min** | **`98.4%`** (`97–100%`) | **`43.7%`** | Tighter frame pacing & GPU utilization, zero visual change |

*(On top of this, disabling VBS / booting without Hyper-V adds another ~2–6% FPS depending on RAM config.)*

### Verified v6.2 Improvements (Before vs After)

Verified live on **BeamNG.drive v0.41** (`Fullscreen 1366×768 / 1360×768 @ 120 Hz`, FSR 3 `0.41`, Lighting High, SSAO ON, `-vehicle scintilla`) + `VK_LAYER_KHRONOS_validation` smoke check:

| Metric | Before (v6.1.1 / `skip` mode) | After (**v6.2**) |
|---|---|---|
| **`johnson_valley` load time** (heavy stress map) | **`245 s`** stall (`81 s` + `40 s` freezes) | **`30.1 s` reported / `53.8 s` total** (Cold) · **`30.6 s` / `57.6 s`** (Warm) — **4.6×–8× faster, 0 freezes** |
| **`driver_training` load time** | Slow (`pipelinecache.vk.db` stuck at `45 B`) | **`10.7 s` reported / `31.3 s` total** (Cold) · **`11.3 s` / `32.6 s`** (Warm) |
| **`pipelinecache.vk.db` persistence** | Stuck at `45 B` (`skip` mode) | **`35.7 MB`** clean persistent growth across sessions (`exit 0`) |
| **`intel_vk_null_pcache.bin` (FSR 3.1.4)** | None (`615–1792 ms` rebuild spikes) | **`275 KB`** saved & reloaded (`232–328 ms` recreate) |
| **Loading `"Ghost"` window flashes** | Frequent black flips | **`0` display flips** across `10–17` `Ghost` events per run |
| **Volume Up/Down OSD** | Black screen flash (FSE drop) | **`0` flips, `0` black frames** + crisp `PrintWindow` / `ImageGrab` capture |
| **`Win+Tab` / 3-finger Task View → App → BeamNG** | Black-screen storm / Task View bounce-back | **Exactly `2` flips** (`SW_MINIMIZE`, `0` extra flips switching apps, `~203 ms` return, `0` black frames — matches DX12 Safe!) |
| **Khronos Vulkan Validation Layer** | Barrier/wait-stage VUIDs | **`0` layer VUIDs** (0 barrier, 0 wait-stage, 0 swapchain/FSE, 0 pcache, 0 CopyBuffer/T2T/CB errors) |

### What's New in v6.2.1
- **Zero-Throwaway `Win+Tab` / 3-Finger Task View Transitions:** Waits briefly (`IsIconic`) after `ShowWindowAsync(SW_MINIMIZE)` before restoring `1920×1080` so BeamNG skips outgoing throwaway `1920×1080` swapchain & FSR 3 rebuilds, and adds minimized-stub (`199×34`) and stale in-flight native swapchain guards on return — verified **`disp_flips = 2`, `disarms = 0`, `black = 0`**.
- **FSR 3 Cache Write Deduplication (`null_pcache_saved_sz`):** Compares queried cache blob size before serializing `intel_vk_null_pcache.bin`, skipping redundant `275 KB` SSD writes across Alt-Tab / `Win+Tab` / shutdown when the cache hasn't grown.
- **Verified Head-to-Head (`1360×768`, vanilla `scintilla`, FSR 3 `0.41`, Lighting High, SSAO ON, Sharpness `0.20`):** Vulkan `v6.2` achieves **`24.36 FPS`** (`46.18 ms` RTSS frametime, **`10.17 s`** level load) vs clean DX12 Safe's **`23.09 FPS`** (`54.12 ms` RTSS frametime, **`14.48 s`** level load).

---

## Quick Start

### Option A — Ready-to-Use Release Zip (Recommended)
1. Download `beamng-iris-xe-vulkan-fix-win64.zip` from **[Releases](../../releases)** and extract it anywhere (for example `C:\Tools\beamng-iris-xe-vulkan-fix\`).
2. Double-click **`beamng-launcher.cmd`** (it automatically detects your Steam `BeamNG.drive.exe` across all Steam library folders, or lets you browse to it once).
3. Click **`Launch (Vulkan v6.2.1 - Bloom ON)`** or **`Launch (Vulkan v6.2.1 - Bloom OFF, +2-3% FPS)`** (DX12 parity).

### Option B — Integrate Directly into Steam
In Steam → right-click **BeamNG.drive** → **Properties** → **General** → **Launch Options**:
```text
"C:\Tools\beamng-iris-xe-vulkan-fix\beamng-launcher.cmd" %command%
```
Now clicking **Play** in Steam opens the custom launcher directly.

### What the Launcher Sets Automatically for Vulkan v6.2.1
- Launches with `-gfx vk -luamimalloc`
- Loads `VkLayer_intel_pcache_fix.dll` via `VK_ADD_IMPLICIT_LAYER_PATH`
- Enables per-cache exclusive pipeline caching (`INTEL_PCACHE_FIX_MODE=exclusive`) + persistent FSR 3.1.4 `VK_NULL_HANDLE` caching (`INTEL_NULL_PCACHE=1`) for fast warm map loads
- Disallows disruptive Windows Fullscreen Exclusive (`INTEL_NO_FSE=1`) to eliminate Volume-OSD black flashes
- Enables spec-clean barrier narrowing (`INTEL_OPT_BARRIERS=1`) plus CopyBatch, T2T elision, and swapchain wait-stage optimizations (`INTEL_OPT_COPY_BATCH=1`, `INTEL_OPT_T2T=1`, `INTEL_OPT_WAIT_STAGE=1`)
- Separate one-click buttons for **Bloom ON** (`INTEL_NO_BLOOM=0`) and **Bloom OFF** (`INTEL_NO_BLOOM=1`, +2–3% FPS, matches DX12)
- Enables Ghost-immune fullscreen resolution, DX12-parity `Win+Tab` / 3-finger Task View (`SW_MINIMIZE`), & Alt-Tab recovery (`INTEL_FIX_FS_RES=1`) with an exit display-mode restore safety net
- Built-in live **Vulkan Cache Status** indicator (`v6.2.1 DLL` check + live sizes of `pipelinecache.vk.db` and `intel_vk_null_pcache.bin`) and a safety-checked **Clear Vulkan Shader Cache** button (Yes/No confirmation + running-game guard for post-driver-update maintenance)
- Disables Steam's Vulkan overlay, Steam Fossilize, and the Epic Online Services Vulkan overlay (`DISABLE_VK_LAYER_VALVE_steam_overlay_1=1`, `DISABLE_VK_LAYER_VALVE_steam_fossilize_1=1`, `EOS_OVERLAY_DISABLE_VULKAN_WIN64=1`) which add overhead/stutter on Intel Iris Xe
- Optional checkbox (unchecked by default): **Vulkan: Disable RTSS Overlay Layer** (`DISABLE_RTSS_LAYER=1`)
- Automatically clears all Vulkan layer and override environment variables when launching **DirectX 12 - Intel Safe** (`-nogfxgpuupload -nogfxindirectconstants -nogfxgpudriven -luamimalloc`), **DirectX 11**, or the **Official Launcher**.

> [!TIP]
> **FSR 3.1.4 RCAS Sharpening Tip:** If the image looks overly sharp or haloed on Vulkan compared to DX12 when using AMD FSR 3, try lowering **Upscaling Sharpness** (`GraphicUpscalingSharpness`) to **`0.15–0.25`** in BeamNG's Graphics settings.

---

## Building From Source

The layer is a single freestanding C file (`VkLayer_intel_pcache_fix.c`, zero CRT dependency, only links `kernel32` and `user32`) compiled with **MinGW-w64 GCC**:

```cmd
build.cmd
```

Or manually:
```cmd
gcc -O2 -Wall -Wextra -Werror -fno-builtin -nostdlib -mno-stack-arg-probe -shared "-Wl,--entry=DllMain" -o VkLayer_intel_pcache_fix.dll VkLayer_intel_pcache_fix.c -lkernel32 -luser32
```

Every commit is also compiled automatically by GitHub Actions ([`.github/workflows/build.yml`](.github/workflows/build.yml)) with `-Wall -Wextra -Werror` so you can verify or download CI artifacts directly.

---

## Optional Advanced System Tweaks (Intel Iris Xe Laptops)

These are **not** required for the Vulkan layer to work, and are documented separately because they involve Windows/hardware settings:

1. **Optional GPU TDR Timeout (`reg/Increase_GPU_TDR_10s.reg`):** Increases Windows `TdrDelay` / `TdrDdiDelay` from 2s to 10s to prevent false driver resets during heavy shader compilation (revert anytime with `reg/Revert_GPU_TDR_Default.reg`).
2. **Windows Defender Exclusions:** Excluding your BeamNG install folder and `%LOCALAPPDATA%\BeamNG\BeamNG.drive` reduces asset streaming stutters.
3. **CPU Turbo Cap on Power/Current-Limited Laptops (ThrottleStop):** On 15–28 W Tiger Lake laptops where Iris Xe is starved of power/current by CPU turbo bursts, capping CPU Speed Shift Max around `2.2–2.6 GHz` (e.g., `Speed Shift Max = 22` + `PL4 = 1023` in ThrottleStop) keeps CPU load under ~50% on Vulkan while letting Iris Xe hold `+80–100 MHz` higher sustained clocks.
4. **Disabling VBS / Core Isolation (Memory Integrity):** Can yield an extra ~2–6% FPS on integrated GPUs with unified memory.
   > [!WARNING]
   > If your Windows Hello PIN was created while VBS-backed Windows Hello was active, turning VBS off will cause Windows to block your old PIN on the next reboot (*"PIN is no longer available due to a change to the security settings"*). Make sure you know your Microsoft/local account password before changing VBS so you can sign in and re-create your PIN once.

---

## License

[MIT](LICENSE)
