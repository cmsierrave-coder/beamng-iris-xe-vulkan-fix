# BeamNG.drive Intel Iris Xe Vulkan Fix (v6.1)

A lightweight, zero-CRT Windows x64 Vulkan implicit layer (`VkLayer_intel_pcache_fix.dll`) and custom launcher that fixes crashes, exploding triangle artifacts, AMD FSR 3 initialization errors, and GPU under-utilization in **BeamNG.drive (v0.41+)** on **Intel Gen12 Iris Xe** integrated GPUs (`igvk64.dll`) — without modifying any game files or lowering graphics quality.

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

## What It Fixes (9 Fixes in v6.1)

| # | Issue on Intel Iris Xe (`igvk64.dll`) | Fix in `VkLayer_intel_pcache_fix` | Toggle (Env Var) |
|---|---|---|---|
| **1** | Pipeline cache crash in `vkGetPipelineCacheData` / `vkMergePipelineCaches` | Skips or synchronizes broken Intel pipeline cache serialization | `INTEL_PCACHE_FIX_MODE=skip\|sync\|exclusive` (`skip`) |
| **2** | Bindless descriptor heap overflow (`VK_ERROR_FRAGMENTATION` → crash / exploding triangles) — BeamNG requests `16 × 65,792 = 1,052,672` sampled images, exceeding Intel's `1,048,576` hardware limit | Caps the bindless `SAMPLED_IMAGE` array from `65,536` to `16,384` slots (~4× West Coast USA's actual ~4,100 textures), scales the pool while preserving all 16 sets, and clamps out-of-range startup dummy writes | Always on |
| **3** | AMD FSR 3.1.4 Vulkan init failure (`error 0x3` / `VK_ERROR_OUT_OF_HOST_MEMORY`) — `amd_fidelityfx_vk.dll` requests `5 × 1,024,000` descriptors | Preserves `maxSets=2000` while capping per-type descriptor pool counts so FSR 3.1.4 initializes cleanly on Vulkan | Always on |
| **4** | Forced synchronous `vkDeviceWaitIdle()` on every `vkQueueSubmit()` (~86% GPU ceiling) — `igvk64.dll` has a hardcoded `"BeamNG"` app profile workaround | Rewrites `VkApplicationInfo.pApplicationName` from `"BeamNG"` → `"BeamNG_Async"`, restoring standard async Vulkan pipelining and **98–100% GPU utilization** | `INTEL_ASYNC_SUBMIT=1` (default `1`) |
| **5** | Redundant `VK_NV_device_diagnostic_checkpoints` / address binding report overhead | Hides NV diagnostic extensions during device extension enumeration | `INTEL_NO_DIAG=1` (default `1`) |
| **6** | ~105 overly broad `ALL_COMMANDS` / `MEMORY_READ` / `MEMORY_WRITE` pipeline barriers per frame triggering unnecessary Gen12 `PIPE_CONTROL` flushes | Narrows five verified barrier patterns to their exact spec-required stages/accesses (+ lock-free primary-device dispatch) | `INTEL_OPT_BARRIERS=2` (`2`=full, `1`=conservative, `0`=off) |
| **7** | **Opt-in DX12 Bloom Parity:** On Iris Xe, BeamNG's DX12 renderer automatically skips `PostFxBloom` (`R11G11B10_FLOAT` lacks UAV typed load), whereas Vulkan runs the full ~1.1 ms compute Bloom mip chain | Opt-in `INTEL_NO_BLOOM=1` clears `VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT` on `VK_FORMAT_B10G11R11_UFLOAT_PACK32`, cleanly triggering BeamNG's native C++ Bloom-skip path (**+2–3% FPS**, ~0.4% daylight RGB diff, matches DX12) | `INTEL_NO_BLOOM=0` (default **OFF**; checkbox in launcher) |
| **8** | Hundreds of tiny 112-byte `vkCmdCopyBuffer` commands (~673/frame) + ~36 redundant `TRANSFER→TRANSFER` global barriers + `ALL_COMMANDS` swapchain acquire wait stage | Multi-bucket `vkCmdCopyBuffer` batching & contiguous slice merging + byte-range hazard-tracked `T2T` barrier elision + narrowing swapchain acquire semaphore wait stage to `COLOR_ATTACHMENT_OUTPUT\|TRANSFER` | `INTEL_OPT_COPY_BATCH=1`, `INTEL_OPT_T2T=1`, `INTEL_OPT_WAIT_STAGE=1` (all default `1`) |
| **9** | Sub-native Fullscreen resolution changes & Alt-Tab leave BeamNG Vulkan stuck in a top-left box or reverting to `1080p` | Zero-overhead focus watcher promotes temporary `CDS_FULLSCREEN` switches to a non-persistent dynamic display mode, aligns the borderless window to `(0, 0, w, h)`, restores native desktop on Alt-Tab out / exit / crash, and re-applies your chosen resolution on Alt-Tab back in | `INTEL_FIX_FS_RES=1` (default `1`) |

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

---

## Quick Start

### Option A — Ready-to-Use Release Zip (Recommended)
1. Download `beamng-iris-xe-vulkan-fix-win64.zip` from **[Releases](../../releases)** and extract it anywhere (for example `C:\Tools\beamng-iris-xe-vulkan-fix\`).
2. Double-click **`beamng-launcher.cmd`** (it automatically detects your Steam `BeamNG.drive.exe` across all Steam library folders, or lets you browse to it once).
3. Click **`Launch (Vulkan v6.1 - Bloom ON)`** or **`Launch (Vulkan v6.1 - Bloom OFF, +2-3% FPS)`** (DX12 parity).

### Option B — Integrate Directly into Steam
In Steam → right-click **BeamNG.drive** → **Properties** → **General** → **Launch Options**:
```text
"C:\Tools\beamng-iris-xe-vulkan-fix\beamng-launcher.cmd" %command%
```
Now clicking **Play** in Steam opens the custom launcher directly.

### What the Launcher Sets Automatically for Vulkan v6.1
- Launches with `-gfx vk -luamimalloc`
- Loads `VkLayer_intel_pcache_fix.dll` via `VK_ADD_IMPLICIT_LAYER_PATH`
- Separate one-click buttons for **Bloom ON** (`INTEL_NO_BLOOM=0`) and **Bloom OFF** (`INTEL_NO_BLOOM=1`, +2–3% FPS, matches DX12)
- Enables fullscreen resolution & Alt-Tab recovery (`INTEL_FIX_FS_RES=1`) with an exit display-mode restore safety net
- Disables Steam's Vulkan overlay & Fossilize layers (`DISABLE_VK_LAYER_VALVE_steam_overlay_1=1`, `DISABLE_VK_LAYER_VALVE_steam_fossilize_1=1`) which add overhead/stutter on Intel Iris Xe
- Optional checkbox (unchecked by default): **Vulkan: Disable RTSS Overlay Layer** (`DISABLE_RTSS_LAYER=1`)
- Also includes **DirectX 12 - Intel Safe** (`-nogfxgpuupload -nogfxindirectconstants -nogfxgpudriven -luamimalloc`) and **DirectX 11** fallbacks.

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
