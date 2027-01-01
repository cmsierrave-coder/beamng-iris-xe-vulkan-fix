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
$form.Size = New-Object System.Drawing.Size(420, 498)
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
$subtitle.Text = "Intel Iris Xe Custom Launcher (Vulkan v6.1 Fix / DX12 Safe)"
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
    -Text "Launch (Vulkan v6.1 - Bloom ON)" `
    -Top 198 `
    -BgColor ([System.Drawing.Color]::FromArgb(0, 114, 224)) `
    -HoverColor ([System.Drawing.Color]::FromArgb(20, 142, 255)) `
    -LaunchArgs @("-gfx", "vk", "-luamimalloc") `
    -VulkanFix $true `
    -NoBloom $false

$btnVulkanNoBloom = New-LaunchButton `
    -Text "Launch (Vulkan v6.1 - Bloom OFF, +2-3% FPS)" `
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
        $env:INTEL_PCACHE_FIX_MODE = "skip"
        $env:INTEL_ASYNC_SUBMIT = "1"
        $env:INTEL_NO_DIAG = "1"
        $env:INTEL_OPT_BARRIERS = "2"
        $env:INTEL_OPT_COPY_BATCH = "1"
        $env:INTEL_OPT_T2T = "1"
        $env:INTEL_OPT_WAIT_STAGE = "1"
        $env:INTEL_FIX_FS_RES = "1"
        $env:INTEL_NO_BLOOM = if ($script:VulkanNoBloom) { "1" } else { "0" }
        $env:DISABLE_VK_LAYER_VALVE_steam_overlay_1 = "1"
        $env:DISABLE_VK_LAYER_VALVE_steam_fossilize_1 = "1"
        if ($chkNoRtss.Checked) {
            $env:DISABLE_RTSS_LAYER = "1"
        } else {
            Remove-Item Env:DISABLE_RTSS_LAYER -ErrorAction SilentlyContinue
        }
    } else {
        Remove-Item Env:ENABLE_INTEL_PCACHE_FIX -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_PCACHE_FIX_MODE -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_ASYNC_SUBMIT -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_NO_DIAG -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_BARRIERS -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_COPY_BATCH -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_T2T -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_OPT_WAIT_STAGE -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_FIX_FS_RES -ErrorAction SilentlyContinue
        Remove-Item Env:INTEL_NO_BLOOM -ErrorAction SilentlyContinue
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
