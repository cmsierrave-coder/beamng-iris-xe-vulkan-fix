param(
    [string]$GameExe = "",
    [switch]$NoWait
)

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

function Find-BeamNGExe {
    param([string]$Requested)

    if (-not [string]::IsNullOrWhiteSpace($Requested) -and (Test-Path -LiteralPath $Requested)) {
        return $Requested
    }

    $cfgFile = Join-Path $PSScriptRoot "launcher-config.txt"
    if (Test-Path -LiteralPath $cfgFile) {
        $saved = (Get-Content -LiteralPath $cfgFile -TotalCount 1 -ErrorAction SilentlyContinue)
        if (-not [string]::IsNullOrWhiteSpace($saved) -and (Test-Path -LiteralPath $saved.Trim())) {
            return $saved.Trim()
        }
    }

    $candidates = New-Object System.Collections.Generic.List[string]
    $steamPaths = New-Object System.Collections.Generic.List[string]

    foreach ($regPath in @("HKCU:\Software\Valve\Steam", "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam", "HKLM:\SOFTWARE\Valve\Steam")) {
        try {
            $props = Get-ItemProperty -Path $regPath -ErrorAction SilentlyContinue
            foreach ($propName in @("SteamPath", "InstallPath")) {
                $val = $props.$propName
                if (-not [string]::IsNullOrWhiteSpace($val)) {
                    $norm = $val.Replace('/', '\').TrimEnd('\')
                    if (-not $steamPaths.Contains($norm)) { $steamPaths.Add($norm) }
                }
            }
        } catch {}
    }

    foreach ($sp in $steamPaths) {
        $candidates.Add((Join-Path $sp "steamapps\common\BeamNG.drive\BeamNG.drive.exe"))
        $vdf = Join-Path $sp "steamapps\libraryfolders.vdf"
        if (Test-Path -LiteralPath $vdf) {
            try {
                $vdfText = Get-Content -LiteralPath $vdf -Raw -ErrorAction SilentlyContinue
                foreach ($m in [regex]::Matches($vdfText, '"path"\s+"([^"]+)"')) {
                    $lib = $m.Groups[1].Value.Replace('\\', '\').TrimEnd('\')
                    $candidates.Add((Join-Path $lib "steamapps\common\BeamNG.drive\BeamNG.drive.exe"))
                }
            } catch {}
        }
    }

    foreach ($fallback in @(
        "C:\Program Files (x86)\Steam\steamapps\common\BeamNG.drive\BeamNG.drive.exe",
        "C:\SteamLibrary\steamapps\common\BeamNG.drive\BeamNG.drive.exe",
        "D:\SteamLibrary\steamapps\common\BeamNG.drive\BeamNG.drive.exe",
        "E:\SteamLibrary\steamapps\common\BeamNG.drive\BeamNG.drive.exe"
    )) {
        $candidates.Add($fallback)
    }

    foreach ($c in $candidates) {
        if (Test-Path -LiteralPath $c) { return $c }
    }

    $dlg = New-Object System.Windows.Forms.OpenFileDialog
    $dlg.Title = "Locate BeamNG.drive.exe"
    $dlg.Filter = "BeamNG.drive.exe|BeamNG.drive.exe|Executable (*.exe)|*.exe"
    if ($dlg.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK -and (Test-Path -LiteralPath $dlg.FileName)) {
        try { Set-Content -LiteralPath $cfgFile -Value $dlg.FileName -Encoding UTF8 } catch {}
        return $dlg.FileName
    }
    return $null
}

$GameExe = Find-BeamNGExe -Requested $GameExe
if ([string]::IsNullOrWhiteSpace($GameExe) -or -not (Test-Path -LiteralPath $GameExe)) {
    [System.Windows.Forms.MessageBox]::Show(
        "Could not locate BeamNG.drive.exe.`nPass its path as an argument or select it when prompted.",
        "BeamNG.drive Iris Xe Launcher",
        [System.Windows.Forms.MessageBoxButtons]::OK,
        [System.Windows.Forms.MessageBoxIcon]::Warning
    ) | Out-Null
    exit 1
}

$script:ChosenArgs = $null
$script:UseVulkanFix = $false
$script:VulkanNoBloom = $false
$script:ShouldLaunch = $false

$form = New-Object System.Windows.Forms.Form
$form.Text = "BeamNG.drive Launcher"
$form.Size = New-Object System.Drawing.Size(420, 578)
$form.StartPosition = "CenterScreen"
$form.FormBorderStyle = "FixedDialog"
$form.MaximizeBox = $false
$form.MinimizeBox = $false
$form.BackColor = [System.Drawing.Color]::FromArgb(24, 24, 28)
$form.ForeColor = [System.Drawing.Color]::White
$form.Font = New-Object System.Drawing.Font("Segoe UI", 9.5)

$iconPath = Join-Path (Split-Path $GameExe -Parent) "icon-beamng.ico"
if (Test-Path -LiteralPath $iconPath) {
    try { $form.Icon = New-Object System.Drawing.Icon($iconPath) } catch {}
}

$title = New-Object System.Windows.Forms.Label
$title.Text = "BeamNG.drive"
$title.Font = New-Object System.Drawing.Font("Segoe UI", 15, [System.Drawing.FontStyle]::Bold)
$title.ForeColor = [System.Drawing.Color]::FromArgb(0, 132, 255)
$title.Location = New-Object System.Drawing.Point(22, 16)
$title.AutoSize = $true
$form.Controls.Add($title)

$subtitle = New-Object System.Windows.Forms.Label
$subtitle.Text = "Intel Iris Xe Custom Launcher (Vulkan v6.2.1 Fix / DX12 Safe)"
$subtitle.Font = New-Object System.Drawing.Font("Segoe UI", 9)
$subtitle.ForeColor = [System.Drawing.Color]::FromArgb(180, 180, 190)
$subtitle.Location = New-Object System.Drawing.Point(24, 48)
$subtitle.AutoSize = $true
$form.Controls.Add($subtitle)

function New-LaunchButton {
    param(
        [string]$Text,
        [int]$Top,
        [System.Drawing.Color]$BgColor,
        [System.Drawing.Color]$HoverColor,
        [string[]]$LaunchArgs,
        [bool]$VulkanFix = $false,
        [bool]$NoBloom = $false
    )
    $btn = New-Object System.Windows.Forms.Button
    $btn.Text = $Text
    $btn.Location = New-Object System.Drawing.Point(24, $Top)
    $btn.Size = New-Object System.Drawing.Size(356, 48)
    $btn.FlatStyle = [System.Windows.Forms.FlatStyle]::Flat
    $btn.FlatAppearance.BorderSize = 1
    $btn.FlatAppearance.BorderColor = [System.Drawing.Color]::FromArgb(65, 65, 75)
    $btn.FlatAppearance.MouseOverBackColor = $HoverColor
    $btn.BackColor = $BgColor
    $btn.ForeColor = [System.Drawing.Color]::White
    $btn.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
    $btn.Cursor = [System.Windows.Forms.Cursors]::Hand
    $btn.Tag = @{ Args = $LaunchArgs; VulkanFix = $VulkanFix; NoBloom = $NoBloom }
    $btn.Add_Click({
        $script:ChosenArgs = $this.Tag.Args
        $script:UseVulkanFix = $this.Tag.VulkanFix
        $script:VulkanNoBloom = $this.Tag.NoBloom
        $script:ShouldLaunch = $true
        $form.Close()
    })
    $form.Controls.Add($btn)
    return $btn
}

$btnDx12Safe = New-LaunchButton `
    -Text "Launch (DirectX 12 - Intel Safe)" `
    -Top 82 `
    -BgColor ([System.Drawing.Color]::FromArgb(42, 42, 50)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(60, 60, 72)) `
    -LaunchArgs @("-gfx", "d3d12", "-luamimalloc", "-nogfxgpuupload", "-nogfxindirectconstants", "-nogfxgpudriven")

$btnDx12Breadcrumbs = New-LaunchButton `
    -Text "Launch (DirectX 12 - Safe + Crash Log)" `
    -Top 140 `
    -BgColor ([System.Drawing.Color]::FromArgb(42, 42, 50)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(60, 60, 72)) `
    -LaunchArgs @("-gfx", "d3d12", "breadcrumbs", "-luamimalloc", "-nogfxgpuupload", "-nogfxindirectconstants", "-nogfxgpudriven")

$btnVulkan = New-LaunchButton `
    -Text "Launch (Vulkan v6.2.1 - Bloom ON)" `
    -Top 198 `
    -BgColor ([System.Drawing.Color]::FromArgb(0, 114, 224)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(20, 142, 255)) `
    -LaunchArgs @("-gfx", "vk", "-luamimalloc") `
    -VulkanFix $true `
    -NoBloom $false

$btnVulkanNoBloom = New-LaunchButton `
    -Text "Launch (Vulkan v6.2.1 - Bloom OFF, +2-3% FPS)" `
    -Top 256 `
    -BgColor ([System.Drawing.Color]::FromArgb(0, 88, 178)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(16, 118, 220)) `
    -LaunchArgs @("-gfx", "vk", "-luamimalloc") `
    -VulkanFix $true `
    -NoBloom $true

$btnDx11 = New-LaunchButton `
    -Text "Launch (DirectX 11 - Fallback)" `
    -Top 314 `
    -BgColor ([System.Drawing.Color]::FromArgb(42, 42, 50)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(60, 60, 72)) `
    -LaunchArgs @("-gfx", "dx11", "-luamimalloc")

$btnOfficial = New-LaunchButton `
    -Text "Open Official BeamNG Launcher (Support Tools)" `
    -Top 372 `
    -BgColor ([System.Drawing.Color]::FromArgb(32, 32, 38)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(52, 52, 62)) `
    -LaunchArgs @()
$btnOfficial.Font = New-Object System.Drawing.Font("Segoe UI", 9.5)

$chkNoRtss = New-Object System.Windows.Forms.CheckBox
$chkNoRtss.Text = "Vulkan: Disable RTSS Overlay Layer (when OSD not needed)"
$chkNoRtss.Location = New-Object System.Drawing.Point(24, 430)
$chkNoRtss.Size = New-Object System.Drawing.Size(370, 22)
$chkNoRtss.ForeColor = [System.Drawing.Color]::FromArgb(210, 210, 220)
$chkNoRtss.BackColor = $form.BackColor
$chkNoRtss.Checked = $false
$form.Controls.Add($chkNoRtss)

function Format-CacheSize {
    param([long]$Bytes)
    if ($Bytes -ge 1MB) {
        return [string]::Format([System.Globalization.CultureInfo]::InvariantCulture, "{0:0.0} MB", ($Bytes / 1MB))
    } elseif ($Bytes -ge 1KB) {
        return [string]::Format([System.Globalization.CultureInfo]::InvariantCulture, "{0:0} KB", [Math]::Round($Bytes / 1KB))
    } else {
        return "$Bytes B"
    }
}

$localAppData = if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
    $env:LOCALAPPDATA
} else {
    [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
}
$script:ShaderCacheDir = Join-Path $localAppData "BeamNG\BeamNG.drive\current\temp\shaders"
$script:VkCachePath    = Join-Path $script:ShaderCacheDir "pipelinecache.vk.db"
$script:NullCachePath  = Join-Path $script:ShaderCacheDir "intel_vk_null_pcache.bin"
$script:LayerDllPath   = Join-Path $PSScriptRoot "VkLayer_intel_pcache_fix.dll"

$divider = New-Object System.Windows.Forms.Panel
$divider.Location = New-Object System.Drawing.Point(24, 460)
$divider.Size = New-Object System.Drawing.Size(356, 1)
$divider.BackColor = [System.Drawing.Color]::FromArgb(52, 52, 62)
$form.Controls.Add($divider)

$script:LblCacheStatus = New-Object System.Windows.Forms.Label
$script:LblCacheStatus.Location = New-Object System.Drawing.Point(24, 469)
$script:LblCacheStatus.Size = New-Object System.Drawing.Size(366, 18)
$script:LblCacheStatus.AutoSize = $false
$script:LblCacheStatus.AutoEllipsis = $true
$script:LblCacheStatus.Font = New-Object System.Drawing.Font("Segoe UI", 8.5)
$script:LblCacheStatus.ForeColor = [System.Drawing.Color]::FromArgb(175, 178, 190)
$form.Controls.Add($script:LblCacheStatus)

function Update-VulkanCacheStatus {
    $dllOk = Test-Path -LiteralPath $script:LayerDllPath
    $dllTag = if ($dllOk) { "v6.2.1 DLL OK" } else { "v6.2.1 DLL MISSING" }

    $vkSize = 0L
    $hasVk = $false
    if (Test-Path -LiteralPath $script:VkCachePath) {
        try {
            $vkSize = (Get-Item -LiteralPath $script:VkCachePath -ErrorAction Stop).Length
            $hasVk = $true
        } catch {}
    }

    $nullSize = 0L
    $hasNull = $false
    if (Test-Path -LiteralPath $script:NullCachePath) {
        try {
            $nullSize = (Get-Item -LiteralPath $script:NullCachePath -ErrorAction Stop).Length
            $hasNull = $true
        } catch {}
    }

    if ($hasVk -and $hasNull) {
        $cacheText = "{0} + FSR3 {1}" -f (Format-CacheSize $vkSize), (Format-CacheSize $nullSize)
    } elseif ($hasVk) {
        $cacheText = "{0} + FSR3 empty" -f (Format-CacheSize $vkSize)
    } elseif ($hasNull) {
        $cacheText = "Main empty + FSR3 {0}" -f (Format-CacheSize $nullSize)
    } else {
        $cacheText = "Empty (will build on first run)"
    }

    $script:LblCacheStatus.Text = "$dllTag | Vulkan Cache: $cacheText"
    if (-not $dllOk) {
        $script:LblCacheStatus.ForeColor = [System.Drawing.Color]::FromArgb(245, 130, 110)
    } elseif ($hasVk -or $hasNull) {
        $script:LblCacheStatus.ForeColor = [System.Drawing.Color]::FromArgb(155, 212, 175)
    } else {
        $script:LblCacheStatus.ForeColor = [System.Drawing.Color]::FromArgb(175, 178, 190)
    }
}

$btnClearCache = New-Object System.Windows.Forms.Button
$btnClearCache.Text = "Clear Vulkan Shader Cache"
$btnClearCache.Location = New-Object System.Drawing.Point(24, 494)
$btnClearCache.Size = New-Object System.Drawing.Size(356, 30)
$btnClearCache.FlatStyle = [System.Windows.Forms.FlatStyle]::Flat
$btnClearCache.FlatAppearance.BorderSize = 1
$btnClearCache.FlatAppearance.BorderColor = [System.Drawing.Color]::FromArgb(65, 65, 75)
$btnClearCache.FlatAppearance.MouseOverBackColor = [System.Drawing.Color]::FromArgb(72, 42, 46)
$btnClearCache.BackColor = [System.Drawing.Color]::FromArgb(38, 38, 46)
$btnClearCache.ForeColor = [System.Drawing.Color]::FromArgb(225, 225, 232)
$btnClearCache.Font = New-Object System.Drawing.Font("Segoe UI", 9)
$btnClearCache.Cursor = [System.Windows.Forms.Cursors]::Hand
$btnClearCache.Add_Click({
    if (Get-Process -Name "BeamNG.drive.x64" -ErrorAction SilentlyContinue) {
        [System.Windows.Forms.MessageBox]::Show(
            "BeamNG.drive.x64.exe is currently running.`n`nClose the game completely before clearing the Vulkan shader cache.",
            "BeamNG.drive Is Running",
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Warning
        ) | Out-Null
        return
    }

    $existing = @($script:VkCachePath, $script:NullCachePath) | Where-Object { Test-Path -LiteralPath $_ }
    if ($existing.Count -eq 0) {
        Update-VulkanCacheStatus
        [System.Windows.Forms.MessageBox]::Show(
            "Vulkan shader cache is already empty.",
            "Clear Vulkan Shader Cache",
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Information
        ) | Out-Null
        return
    }

    $confirm = [System.Windows.Forms.MessageBox]::Show(
        "Delete the Vulkan shader cache files?`n`n  - pipelinecache.vk.db`n  - intel_vk_null_pcache.bin`n`nOnly use this after an Intel GPU driver update or if you experience corrupted shaders. Your next map load will be slower while caches rebuild.",
        "Clear Vulkan Shader Cache",
        [System.Windows.Forms.MessageBoxButtons]::YesNo,
        [System.Windows.Forms.MessageBoxIcon]::Warning,
        [System.Windows.Forms.MessageBoxDefaultButton]::Button2
    )
    if ($confirm -ne [System.Windows.Forms.DialogResult]::Yes) {
        return
    }

    if (Get-Process -Name "BeamNG.drive.x64" -ErrorAction SilentlyContinue) {
        [System.Windows.Forms.MessageBox]::Show(
            "BeamNG.drive.x64.exe is currently running.`n`nClose the game completely before clearing the Vulkan shader cache.",
            "BeamNG.drive Is Running",
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Warning
        ) | Out-Null
        return
    }

    $failedFiles = New-Object System.Collections.Generic.List[string]
    foreach ($f in @($script:VkCachePath, $script:NullCachePath)) {
        if (Test-Path -LiteralPath $f) {
            try {
                Remove-Item -LiteralPath $f -Force -ErrorAction Stop
            } catch {
                $failedFiles.Add((Split-Path $f -Leaf))
            }
        }
    }

    Update-VulkanCacheStatus

    if ($failedFiles.Count -gt 0) {
        [System.Windows.Forms.MessageBox]::Show(
            ("Could not delete: {0}`nMake sure BeamNG.drive is closed and try again." -f ($failedFiles -join ", ")),
            "Clear Vulkan Shader Cache",
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Error
        ) | Out-Null
    }
})
$form.Controls.Add($btnClearCache)

Update-VulkanCacheStatus

$form.AcceptButton = $btnVulkan
$form.Add_KeyDown({
    if ($_.KeyCode -eq [System.Windows.Forms.Keys]::Escape) {
        $form.Close()
    }
})
$form.KeyPreview = $true

[void]$form.ShowDialog()
$form.Dispose()

if ($script:ShouldLaunch) {
    $gameDir = Split-Path $GameExe -Parent
    if ([string]::IsNullOrEmpty($env:SteamAppId)) { $env:SteamAppId = "284160" }
    if ([string]::IsNullOrEmpty($env:SteamGameId)) { $env:SteamGameId = "284160" }

    if ($script:UseVulkanFix) {
        $layerDll = Join-Path $PSScriptRoot "VkLayer_intel_pcache_fix.dll"
        if (-not (Test-Path -LiteralPath $layerDll)) {
            [System.Windows.Forms.MessageBox]::Show(
                "VkLayer_intel_pcache_fix.dll was not found in:`n$PSScriptRoot`n`nDownload the pre-built Release zip or run build.cmd first.",
                "Missing Vulkan Layer DLL",
                [System.Windows.Forms.MessageBoxButtons]::OK,
                [System.Windows.Forms.MessageBoxIcon]::Error
            ) | Out-Null
            exit 1
        }
        $env:VK_ADD_IMPLICIT_LAYER_PATH = $PSScriptRoot
        $env:ENABLE_INTEL_PCACHE_FIX = "1"
        $env:INTEL_PCACHE_FIX_MODE = "exclusive"
        $env:INTEL_NULL_PCACHE = "1"
        $env:INTEL_NO_FSE = "1"
        $env:INTEL_OPT_BARRIERS = "1"
        $env:INTEL_ASYNC_SUBMIT = "1"
        $env:INTEL_NO_DIAG = "1"
        $env:INTEL_OPT_COPY_BATCH = "1"
        $env:INTEL_OPT_T2T = "1"
        $env:INTEL_OPT_WAIT_STAGE = "1"
        $env:INTEL_FIX_FS_RES = "1"
        $env:INTEL_NO_BLOOM = if ($script:VulkanNoBloom) { "1" } else { "0" }
        $env:DISABLE_VK_LAYER_VALVE_steam_overlay_1 = "1"
        $env:DISABLE_VK_LAYER_VALVE_steam_fossilize_1 = "1"
        $env:EOS_OVERLAY_DISABLE_VULKAN_WIN64 = "1"
        if ($chkNoRtss.Checked) {
            $env:DISABLE_RTSS_LAYER = "1"
        } else {
            Remove-Item Env:DISABLE_RTSS_LAYER -ErrorAction SilentlyContinue
        }
    } else {
        Remove-Item Env:VK_ADD_IMPLICIT_LAYER_PATH -ErrorAction SilentlyContinue
        Remove-Item Env:ENABLE_INTEL_PCACHE_FIX -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_PCACHE_FIX_MODE -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_NULL_PCACHE -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_NO_FSE -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_BARRIERS -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_ASYNC_SUBMIT -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_NO_DIAG -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_COPY_BATCH -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_T2T -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_WAIT_STAGE -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_FIX_FS_RES -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_NO_BLOOM -ErrorAction SilentlyContinue
        Remove-Item Env:DISABLE_VK_LAYER_VALVE_steam_overlay_1 -ErrorAction SilentlyContinue
        Remove-Item Env:DISABLE_VK_LAYER_VALVE_steam_fossilize_1 -ErrorAction SilentlyContinue
        Remove-Item Env:EOS_OVERLAY_DISABLE_VULKAN_WIN64 -ErrorAction SilentlyContinue
        Remove-Item Env:DISABLE_RTSS_LAYER -ErrorAction SilentlyContinue
    }

    $startParams = @{
        FilePath         = $GameExe
        WorkingDirectory = $gameDir
    }
    if ($script:ChosenArgs -and $script:ChosenArgs.Count -gt 0) {
        $startParams.ArgumentList = $script:ChosenArgs
    }
    if (-not $NoWait) {
        $startParams.Wait = $true
    }
    try {
        Start-Process @startParams
    } finally {
        if ($script:UseVulkanFix -and -not $NoWait) {
            try {
                Add-Type -TypeDefinition 'using System; using System.Runtime.InteropServices; public class DispRestore { [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int ChangeDisplaySettingsExW(string d, IntPtr m, IntPtr h, uint f, IntPtr p); }' -ErrorAction SilentlyContinue
                [DispRestore]::ChangeDisplaySettingsExW($null, [IntPtr]::Zero, [IntPtr]::Zero, 0, [IntPtr]::Zero) | Out-Null
            } catch {}
        }
    }
}
