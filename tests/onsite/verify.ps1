#requires -Version 5.1
[CmdletBinding(DefaultParameterSetName = 'Environment')]
param(
    [Parameter(Mandatory = $true)] [string] $Exe,
    [Parameter(Mandatory = $true)] [string] $OutputDirectory,
    [Parameter(Mandatory = $true, ParameterSetName = 'Guided')] [switch] $Guide,
    [Parameter(Mandatory = $true, ParameterSetName = 'Login')]
    [ValidateSet('Enabled', 'Disabled')] [string] $LoginCheck
)

$ErrorActionPreference = 'Stop'

function Get-NativeApi {
    $assemblyName = [Reflection.AssemblyName]::new('ImgLabelOnsiteNative')
    $access = [Reflection.Emit.AssemblyBuilderAccess]::Run
    if ($PSVersionTable.PSEdition -eq 'Desktop') {
        $assembly = [AppDomain]::CurrentDomain.DefineDynamicAssembly($assemblyName, $access)
    } else {
        $assembly = [Reflection.Emit.AssemblyBuilder]::DefineDynamicAssembly($assemblyName, $access)
    }
    $module = $assembly.DefineDynamicModule($assemblyName.Name)
    $type = $module.DefineType('ImgLabelOnsiteNative', 'Public, Abstract, Sealed')
    $imports = @(
        @{ Name = 'GetNativeSystemInfo'; Dll = 'kernel32.dll'; Result = [void]; Args = @([IntPtr]) }
        @{ Name = 'GetSystemMetrics'; Result = [int]; Args = @([int]) }
        @{ Name = 'SetThreadDpiAwarenessContext'; Result = [IntPtr]; Args = @([IntPtr]) }
        @{ Name = 'EnumDisplayDevicesW'; Result = [int]; Args = @([string], [uint32], [IntPtr], [uint32]) }
        @{ Name = 'EnumDisplaySettingsW'; Result = [int]; Args = @([string], [int], [IntPtr]) }
        @{ Name = 'MonitorFromRect'; Result = [IntPtr]; Args = @([IntPtr], [uint32]) }
        @{ Name = 'GetScaleFactorForMonitor'; Dll = 'shcore.dll'; Result = [int]; Args = @([IntPtr], [int].MakeByRefType()) }
        @{ Name = 'GetClipboardSequenceNumber'; Result = [uint32]; Args = @() }
        @{ Name = 'OpenClipboard'; Result = [int]; Args = @([IntPtr]) }
        @{ Name = 'CloseClipboard'; Result = [int]; Args = @() }
        @{ Name = 'GetClipboardOwner'; Result = [IntPtr]; Args = @() }
        @{ Name = 'GetWindowThreadProcessId'; Result = [uint32]; Args = @([IntPtr], [uint32].MakeByRefType()) }
        @{ Name = 'EnumClipboardFormats'; Result = [uint32]; Args = @([uint32]) }
        @{ Name = 'GetClipboardFormatNameW'; Result = [int]; Args = @([uint32], [Text.StringBuilder], [int]) }
        @{ Name = 'GetClipboardData'; Result = [IntPtr]; Args = @([uint32]) }
        @{ Name = 'GlobalSize'; Dll = 'kernel32.dll'; Result = [UIntPtr]; Args = @([IntPtr]) }
        @{ Name = 'GlobalLock'; Dll = 'kernel32.dll'; Result = [IntPtr]; Args = @([IntPtr]) }
        @{ Name = 'GlobalUnlock'; Dll = 'kernel32.dll'; Result = [int]; Args = @([IntPtr]) }
    )
    foreach ($import in $imports) {
        $dll = if ($import.Dll) { $import.Dll } else { 'user32.dll' }
        $method = $type.DefinePInvokeMethod($import.Name, $dll, 'Public, Static, PinvokeImpl',
            'Standard', $import.Result, [type[]] $import.Args, 'Winapi', 'Unicode')
        $method.SetImplementationFlags($method.GetMethodImplementationFlags() -bor
            [Reflection.MethodImplAttributes]::PreserveSig)
    }
    $type.CreateType()
}

function Get-WindowsInfo {
    $version = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey('SOFTWARE\Microsoft\Windows NT\CurrentVersion')
    try {
        $major = $version.GetValue('CurrentMajorVersionNumber')
        $minor = $version.GetValue('CurrentMinorVersionNumber')
        $build = [int] $version.GetValue('CurrentBuildNumber')
        $revision = $version.GetValue('UBR')
        $release = $version.GetValue('DisplayVersion', $version.GetValue('ReleaseId'))
        $family = if ($version.GetValue('InstallationType') -ne 'Client' -or $major -ne 10 -or $build -lt 10240) {
            'OtherOrUnknown'
        } elseif ($build -ge 22000) { 'Windows11' } else { 'Windows10' }
    } finally {
        $version.Dispose()
    }

    # SYSTEM_INFO is at most 48 bytes in the supported Windows ABIs.
    $buffer = [Runtime.InteropServices.Marshal]::AllocHGlobal(48)
    try {
        $native::GetNativeSystemInfo($buffer)
        $architecture = switch ([Runtime.InteropServices.Marshal]::ReadInt16($buffer)) {
            0 { 'x86' }
            9 { 'x64' }
            12 { 'Arm64' }
            default { 'Unknown' }
        }
    } finally {
        [Runtime.InteropServices.Marshal]::FreeHGlobal($buffer)
    }
    [ordered]@{
        family = $family; release = $release; major = $major; minor = $minor; build = $build; revision = $revision
        architecture = $architecture
        listedPlatform = ($architecture -eq 'x64' -and $family -in @('Windows10', 'Windows11') -and $build -ge 15063)
        interactive = ([Environment]::UserInteractive -and $sessionId -ne 0)
        remoteSession = ($native::GetSystemMetrics(0x1000) -ne 0) # SM_REMOTESESSION
    }
}

function Measure-DisplayTopology($Monitors, [bool] $Incomplete) {
    $scales = @($Monitors | ForEach-Object { $_.scalePercent } | Where-Object { $null -ne $_ } | Sort-Object -Unique)
    $unknownDpi = @($Monitors | Where-Object { $null -eq $_.scalePercent }).Count -gt 0
    $mixed = if ($scales.Count -gt 1) { $true } elseif ($Incomplete -or !$Monitors.Count -or $unknownDpi) { $null } else { $false }
    $primary = $Monitors | Where-Object { $_.primary } | Select-Object -First 1
    $leftOfPrimary = $null
    $leftOfPrimaryMixedDpi = $null
    if ($primary) {
        $leftDisplay = @($Monitors | Where-Object { !$_.primary -and $_.left -lt $primary.left })
        if ($leftDisplay.Count) { $leftOfPrimary = $true }
        elseif (!$Incomplete) { $leftOfPrimary = $false }
        $differentLeft = @($leftDisplay | Where-Object { $null -ne $_.scalePercent -and $_.scalePercent -ne $primary.scalePercent })
        $unknownLeft = @($leftDisplay | Where-Object { $null -eq $_.scalePercent }).Count -gt 0
        if ($null -ne $primary.scalePercent -and $differentLeft.Count) { $leftOfPrimaryMixedDpi = $true }
        elseif (!$Incomplete -and (!$leftDisplay.Count -or ($null -ne $primary.scalePercent -and !$unknownLeft))) {
            $leftOfPrimaryMixedDpi = $false
        }
    }
    [ordered]@{
        geometryComplete = (!$Incomplete -and $Monitors.Count -gt 0); monitors = @($Monitors)
        mixedDpi = $mixed; leftOfPrimary = $leftOfPrimary; leftOfPrimaryMixedDpi = $leftOfPrimaryMixedDpi
    }
}

function Get-DisplayInfo {
    $marshal = [Runtime.InteropServices.Marshal]
    $deviceSize = 840 # DISPLAY_DEVICEW
    $modeSize = 220 # DEVMODEW
    $device = $marshal::AllocHGlobal($deviceSize)
    $mode = $marshal::AllocHGlobal($modeSize)
    $rect = $marshal::AllocHGlobal(16)
    $previousContext = [IntPtr]::Zero
    $incomplete = $false
    $monitors = [Collections.Generic.List[object]]::new()
    try {
        # Use physical coordinates for MonitorFromRect. EnumDisplaySettingsW already reports physical pixels.
        if ($windows.build -ge 15063) {
            $previousContext = $native::SetThreadDpiAwarenessContext([IntPtr] (-4)) # PER_MONITOR_AWARE_V2
        }
        for ([uint32] $index = 0; ; $index++) {
            $marshal::WriteInt32($device, $deviceSize)
            if (!$native::EnumDisplayDevicesW([NullString]::Value, $index, $device, 0)) { break }
            $flags = $marshal::ReadInt32($device, 324) # StateFlags
            if (!($flags -band 1) -or ($flags -band 8)) { continue } # Attached to desktop, excluding mirror drivers
            $deviceName = $marshal::PtrToStringUni([IntPtr]::Add($device, 4))
            $marshal::WriteInt16($mode, 68, $modeSize) # dmSize
            $marshal::WriteInt16($mode, 70, 0) # dmDriverExtra
            if (!$native::EnumDisplaySettingsW($deviceName, -1, $mode)) { $incomplete = $true; continue }
            $fields = $marshal::ReadInt32($mode, 72) # dmFields
            $width = $marshal::ReadInt32($mode, 172) # dmPelsWidth
            $height = $marshal::ReadInt32($mode, 176) # dmPelsHeight
            if (!($fields -band 0x20) -or $width -le 0 -or $height -le 0) { $incomplete = $true; continue }
            $left = $marshal::ReadInt32($mode, 76) # dmPosition.x
            $top = $marshal::ReadInt32($mode, 80) # dmPosition.y
            $scalePercent = $null
            if ($previousContext -ne [IntPtr]::Zero) {
                $marshal::WriteInt32($rect, 0, $left)
                $marshal::WriteInt32($rect, 4, $top)
                $marshal::WriteInt32($rect, 8, $left + $width)
                $marshal::WriteInt32($rect, 12, $top + $height)
                $monitor = $native::MonitorFromRect($rect, 0) # MONITOR_DEFAULTTONULL
                [int] $scale = 0
                if ($monitor -ne [IntPtr]::Zero -and $native::GetScaleFactorForMonitor($monitor, [ref] $scale) -eq 0 -and $scale -gt 0) {
                    $scalePercent = $scale
                }
            }
            $dpi = if ($null -ne $scalePercent) { 96 * $scalePercent / 100 } else { $null }
            $monitors.Add([ordered]@{
                index = $monitors.Count + 1; primary = [bool] ($flags -band 4)
                left = $left; top = $top; widthPx = $width; heightPx = $height
                scalePercent = $scalePercent; effectiveDpi = $dpi; negativeOrigin = ($left -lt 0 -or $top -lt 0)
            })
        }
    } finally {
        if ($previousContext -ne [IntPtr]::Zero) { $null = $native::SetThreadDpiAwarenessContext($previousContext) }
        $marshal::FreeHGlobal($rect)
        $marshal::FreeHGlobal($mode)
        $marshal::FreeHGlobal($device)
    }
    Measure-DisplayTopology $monitors.ToArray() $incomplete
}

function Test-ExePath([string] $Path) {
    if ($Path -notmatch '^(?:[a-z]:[\\/]|\\\\)') { return $false }
    try {
        [string]::Equals([IO.Path]::GetFullPath($Path), $exeFile.FullName, [StringComparison]::OrdinalIgnoreCase)
    } catch { $false }
}

function Get-AppInfo {
    $running = 'Absent'
    $name = [IO.Path]::GetFileNameWithoutExtension($exeFile.Name)
    foreach ($process in [Diagnostics.Process]::GetProcessesByName($name)) {
        try {
            if ($process.SessionId -ne $sessionId) { continue }
            $path = $process.MainModule.FileName
            if (!$path -and $running -ne 'MatchingExe') { $running = 'Unavailable' }
            if ($path -and (Test-ExePath $path)) { $running = 'MatchingExe' }
        } catch {
            if ($running -ne 'MatchingExe') { $running = 'Unavailable' }
        } finally {
            $process.Dispose()
        }
    }
    $runState = 'Missing'
    try {
        $runKey = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Software\Microsoft\Windows\CurrentVersion\Run')
        if ($null -ne $runKey) {
            try {
                $value = $runKey.GetValue('ImgLabel')
                if ($null -ne $value) {
                    $runState = 'DifferentOrInvalidCommand'
                    # 图注写入唯一的、带引号的 exe 路径，不附带参数。
                    if ($value -is [string] -and $value.Trim() -match '^(?:"([^"]+)"|([^"\s]+))$') {
                        $target = $Matches[1]
                        if (!$target) { $target = $Matches[2] }
                        if (Test-ExePath $target) { $runState = 'MatchesExe' }
                    }
                }
            } finally { $runKey.Dispose() }
        }
    } catch { $runState = 'Unavailable' }
    [ordered]@{ processInCurrentSession = $running; currentUserRun = $runState }
}

function Read-Findings([string] $Title, [string] $Instruction) {
    Write-Host "`n$Title"
    Write-Host $Instruction
    $answer = Read-Host 'P 已完成且符合 / F 已完成但不符合 / 其他键或回车 跳过'
    switch ($answer) {
        'P' { 'ReportedPass' }
        'F' { 'ReportedFail' }
        default { 'Unverified' }
    }
}

function New-ManualFinding([string] $Id, [string] $Report, $Observation = $null) {
    [ordered]@{ id = $Id; operatorReport = $Report; machineObservation = $Observation }
}

function Compare-Sequence([uint32] $Before, [uint32] $After) {
    if (!$Before -or !$After) { return 'Unavailable' }
    if ($Before -eq $After) { return 'Unchanged' }
    'Changed'
}

function ConvertFrom-ImageHeader([IntPtr] $Header, [uint64] $Length, [string] $Name) {
    $marshal = [Runtime.InteropServices.Marshal]
    if ($Name -eq 'PNG') {
        if ($length -lt 33 -or $marshal::ReadInt64($Header) -ne 0x0A1A0A0D474E5089L -or
            $marshal::ReadInt32($Header, 8) -ne 0x0D000000 -or $marshal::ReadInt32($Header, 12) -ne 0x52444849) { return }
        $width = [Net.IPAddress]::NetworkToHostOrder($marshal::ReadInt32($Header, 16))
        $height = [Net.IPAddress]::NetworkToHostOrder($marshal::ReadInt32($Header, 20))
    } else {
        if ($length -lt 12) { return }
        $size = $marshal::ReadInt32($Header)
        if ($size -eq 12) {
            $width = $marshal::ReadInt16($Header, 4) -band 0xFFFF
            $height = $marshal::ReadInt16($Header, 6) -band 0xFFFF
        } elseif ($size -ge 40 -and $size -le $length) {
            $width = $marshal::ReadInt32($Header, 4)
            $height = [Math]::Abs([long] $marshal::ReadInt32($Header, 8))
        } else { return }
    }
    if ($width -gt 0 -and $height -gt 0 -and $height -le [int]::MaxValue) {
        [ordered]@{ format = $Name; widthPx = $width; heightPx = $height }
    }
}

function Read-ImageHeader([uint32] $Format, [string] $Name) {
    $handle = $native::GetClipboardData($Format)
    if ($handle -eq [IntPtr]::Zero) { return }
    $length = $native::GlobalSize($handle).ToUInt64()
    $header = $native::GlobalLock($handle)
    if ($header -eq [IntPtr]::Zero) { return }
    try {
        ConvertFrom-ImageHeader $header $length $Name
    } finally { $null = $native::GlobalUnlock($handle) }
}

function Read-NewImageMetadata([uint32] $After) {
    $result = [ordered]@{ status = 'ClipboardBusy'; owner = $null; images = @() }
    if (!$native::OpenClipboard([IntPtr]::Zero)) { return $result }
    try {
        if ($native::GetClipboardSequenceNumber() -ne $After) {
            $result.status = 'SequenceChangedAgain'
            return $result
        }
        $owner = $native::GetClipboardOwner()
        $result.owner = 'NoOwnerWindow'
        if ($owner -ne [IntPtr]::Zero) {
            $result.owner = 'UnconfirmedOwner'
            [uint32] $ownerId = 0
            $null = $native::GetWindowThreadProcessId($owner, [ref] $ownerId)
            if ($ownerId) {
                $ownerProcess = $null
                try {
                    $ownerProcess = [Diagnostics.Process]::GetProcessById([int] $ownerId)
                    $ownerPath = $ownerProcess.MainModule.FileName
                    if ($ownerPath -and (Test-ExePath $ownerPath)) { $result.owner = 'MatchingExe' }
                    elseif ($ownerPath) { $result.owner = 'DifferentExe' }
                } catch { $result.owner = 'UnconfirmedOwner' }
                finally { if ($ownerProcess) { $ownerProcess.Dispose() } }
            }
            if ($result.owner -ne 'MatchingExe') {
                $result.status = 'ImageReadSkippedForOwner'
                return $result
            }
        }
        $result.status = 'NoSupportedImageFormat'
        $found = [Collections.Generic.List[object]]::new()
        $formatName = [Text.StringBuilder]::new(256)
        for ($format = $native::EnumClipboardFormats(0); $format; $format = $native::EnumClipboardFormats($format)) {
            $name = switch ($format) {
                8 { 'CF_DIB' }
                default {
                    if ($format -ge 0xC000 -and $native::GetClipboardFormatNameW($format, $formatName, $formatName.Capacity) -gt 0 -and
                        $formatName.ToString() -ieq 'PNG') { 'PNG' }
                }
            }
            if ($name) {
                $result.status = 'ImageHeaderUnavailable'
                $metadata = Read-ImageHeader $format $name
                if ($metadata) { $found.Add($metadata) }
                else { $found.Add([ordered]@{ format = $name; widthPx = $null; heightPx = $null }) }
            }
        }
        if ($native::GetClipboardSequenceNumber() -ne $After) { $result.status = 'SequenceChangedAgain' }
        else {
            $result.images = $found.ToArray()
            if ($found.Count -and @($found | Where-Object { $null -ne $_.widthPx }).Count) { $result.status = 'ImageMetadataObserved' }
        }
        $result
    } finally { $null = $native::CloseClipboard() }
}

function Measure-Cancel([string] $Id, [string] $Instruction) {
    $ready = Read-Host '准备好非敏感测试窗口后按回车开始此项，输入 S 跳过'
    if ($ready -ne '') { return (New-ManualFinding $Id 'Unverified') }
    $before = $native::GetClipboardSequenceNumber()
    $report = Read-Findings 'Esc 取消' $Instruction
    $after = $native::GetClipboardSequenceNumber()
    New-ManualFinding $Id $report ([ordered]@{
        before = $before; after = $after; sequence = Compare-Sequence $before $after
    })
}

function Invoke-GuidedChecks {
    Write-Host '请只使用合成或空白测试页面，期间勿复制其他内容。在 Codex 使用空草稿，粘贴后丢弃草稿。'
    $tray = Read-Findings '托盘入口' '请手动启动已核对的 EXE。确认只有「图注」托盘入口，可能位于隐藏图标中。'
    New-ManualFinding 'TrayOnly' $tray (Get-AppInfo)
    $hotkey = Read-Findings '真实全局快捷键' '切换至非敏感页面，用实体键盘按默认 Ctrl + Alt + X。确认画面冻结，可立即框选。长按或重复按唤醒键，确认会话不重置。按 Esc 返回前台。'
    New-ManualFinding 'PhysicalHotkey' $hotkey
    Measure-Cancel 'EscBeforeSelection' '从非敏感页面唤醒，在框选前按一次 Esc。确认覆盖层关闭，前台恢复。'
    Measure-Cancel 'EscDuringDrag' '唤醒，按住鼠标拖框，在松开鼠标前按一次 Esc。确认覆盖层关闭，重新唤醒没有残留。完成复查后取消该会话。'
    Measure-Cancel 'EscIncompleteReferenceGroup' '唤醒并框选，选择「参照修改」，只画参照框，按一次 Esc。确认覆盖层关闭，重开没有残留。完成复查后取消该会话。'
    Measure-Cancel 'EscMoveSourceOnly' '唤醒并框选，选择「移动」，只画起点，按一次 Esc。确认覆盖层关闭，重开没有残留。完成复查后取消该会话。'
    Measure-Cancel 'EscDuringImeEdit' '唤醒并框选，选择「增加 → 凭空增加」。用中文输入法组字时按一次 Esc。确认截图会话关闭，重开没有残留。关闭覆盖层后在前台编辑器按 Esc，核对前台收到 Esc。'

    $mixedReport = 'Unverified'
    if ($displays.leftOfPrimaryMixedDpi -eq $true) {
        $mixedReport = Read-Findings '双屏混合 DPI' '唤醒后从主屏左侧、缩放比例不同的副屏拖到主屏。使用各有明显边界的非敏感测试页。检查光标与图像边界吻合，添加标注核对工具栏和标签没有错位或裁切。按 Esc 返回后记录观察。'
    } else { Write-Host '当前未观测到与主屏缩放不同的左侧副屏。跳过跨屏人工项。' }
    New-ManualFinding 'MixedDpiCrossMonitorSelection' $mixedReport

    $ready = Read-Host '准备好非敏感测试页后按回车采样，输入 S 跳过完成和粘贴'
    if ($ready -ne '') {
        New-ManualFinding 'CompleteAndClipboard' 'Unverified'
        New-ManualFinding 'CodexPaste' 'Unverified'
        New-ManualFinding 'CodexPasteAfterExit' 'Unverified'
        return
    }
    $before = $native::GetClipboardSequenceNumber()
    $completed = Read-Findings '点击完成' '手动唤醒和框选。有左侧混合 DPI 环境时从缩放比例不同的副屏拖到主屏。画五类标注（设计不符、参照修改、删除、移动、增加）后点「完成」，回到此处。完成后覆盖层关闭且期间无其他复制才选 P。重试仍无法完成选 F。其他应用写过剪贴板则跳过。'
    $after = $native::GetClipboardSequenceNumber()
    $sequence = Compare-Sequence $before $after
    $image = [ordered]@{ status = 'ImageReadSkipped'; owner = $null; images = @() }
    if ($completed -eq 'ReportedPass' -and $sequence -eq 'Changed') { $image = Read-NewImageMetadata $after }
    New-ManualFinding 'CompleteAndClipboard' $completed ([ordered]@{ before = $before; after = $after; sequence = $sequence; image = $image })
    if ($image.status -ne 'ImageMetadataObserved') {
        Write-Host "图像元数据 $($image.status)。请保留此项结果，继续下一项前应重试场景。"
        New-ManualFinding 'CodexPaste' 'Unverified'
        New-ManualFinding 'CodexPasteAfterExit' 'Unverified'
        return
    }
    foreach ($format in $image.images) { Write-Host ('{0} {1} × {2} px' -f $format.format, $format.widthPx, $format.heightPx) }
    $pasted = Read-Findings 'Codex 粘贴' '去空草稿，按 Ctrl + V 一次。核对只有一张原尺寸选区图，含完整标注，无工具栏、遮罩或输入框，跨屏时拼接边界正确。丢弃草稿。'
    New-ManualFinding 'CodexPaste' $pasted ([ordered]@{ sequenceSinceComplete = Compare-Sequence $after ($native::GetClipboardSequenceNumber()) })
    if ($pasted -eq 'Unverified') {
        New-ManualFinding 'CodexPasteAfterExit' 'Unverified'
        return
    }
    $exitedPaste = Read-Findings '退出图注后再次粘贴' '在托盘手动退出图注。切换到另一个空 Codex 草稿，按 Ctrl + V 一次，核对仍可看到同一张图。丢弃草稿。'
    New-ManualFinding 'CodexPasteAfterExit' $exitedPaste ([ordered]@{
        sequenceSinceComplete = Compare-Sequence $after ($native::GetClipboardSequenceNumber()); app = Get-AppInfo
    })
}

if ($env:OS -ne 'Windows_NT') { throw '请在 Windows 中运行。' }
$exeFile = Get-Item -LiteralPath $Exe
if ($exeFile -isnot [IO.FileInfo] -or $exeFile.Extension -ine '.exe') { throw '请通过 -Exe 指定发行版 EXE 文件。' }
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$fileName = switch ($PSCmdlet.ParameterSetName) {
    'Guided' { 'onsite-guided.json' }
    'Login' { 'onsite-login-{0}.json' -f $LoginCheck.ToLowerInvariant() }
    default { 'onsite-environment.json' }
}
$evidencePath = Join-Path $outputPath $fileName
if (Test-Path -LiteralPath $evidencePath) { throw '证据文件已存在，请使用新的 -OutputDirectory。' }

$native = Get-NativeApi
$sessionId = [Diagnostics.Process]::GetCurrentProcess().SessionId
$sampleTime = [DateTime]::UtcNow.ToString('o')
$windows = Get-WindowsInfo
$app = Get-AppInfo
$displays = Get-DisplayInfo
$report = [ordered]@{
    schemaVersion = 1; mode = $PSCmdlet.ParameterSetName; sampledUtc = $sampleTime
    powerShellVersion = $PSVersionTable.PSVersion.ToString()
    releaseExe = [ordered]@{ bytes = $exeFile.Length; sha256 = (Get-FileHash -LiteralPath $exeFile.FullName -Algorithm SHA256).Hash }
    windows = $windows; displays = $displays; app = $app
    checks = @('TrayOnly', 'PhysicalHotkey', 'EscBeforeSelection', 'EscDuringDrag', 'EscIncompleteReferenceGroup',
        'EscMoveSourceOnly', 'EscDuringImeEdit',
        'MixedDpiCrossMonitorSelection', 'CompleteAndClipboard', 'CodexPaste', 'CodexPasteAfterExit',
        'LoginEnabled', 'LoginDisabled' | ForEach-Object { New-ManualFinding $_ 'Unverified' })
}
if ($Guide -or $LoginCheck) {
    if (!$windows.interactive -or [Console]::IsInputRedirected) { throw '引导需要当前交互桌面和可输入的 PowerShell 控制台。' }
    if ($Guide) {
        $report.checks = @(Invoke-GuidedChecks) + @($report.checks | Where-Object { $_.id -like 'Login*' })
    } else {
        Write-Host "签入后快照  进程 $($app.processInCurrentSession)  当前用户 Run $($app.currentUserRun)"
        $id = if ($LoginCheck -eq 'Enabled') { 'LoginEnabled' } else { 'LoginDisabled' }
        $instruction = if ($LoginCheck -eq 'Enabled') {
            '确认本次为启用登录自启动后的真实重新登录，签入后没有手动启动图注，图注静默驻留且显示托盘入口。未做真实重新登录时跳过。'
        } else {
            '确认本次为关闭登录自启动后的真实重新登录，等待启动项完成后仍未见图注，自登录起也没有手动启动它。未做真实重新登录时跳过。'
        }
        $manual = Read-Findings '真实登录' $instruction
        $report.checks = @($report.checks | Where-Object { $_.id -ne $id }) + @(New-ManualFinding $id $manual $app)
    }
}

[IO.Directory]::CreateDirectory($outputPath) | Out-Null
$json = $report | ConvertTo-Json -Depth 9
$bytes = [Text.UTF8Encoding]::new($false).GetBytes($json + "`n")
$file = [IO.File]::Open($evidencePath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
try { $file.Write($bytes, 0, $bytes.Length) }
finally { $file.Dispose() }
Write-Host "已写入 $fileName"
