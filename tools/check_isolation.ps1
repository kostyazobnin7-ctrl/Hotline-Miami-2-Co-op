param([Parameter(Mandatory=$true)][string]$OutputPath)
$ErrorActionPreference = 'Stop'
# Read-only inspection, no feature installation, elevation, or application launch.
$os = Get-CimInstance Win32_OperatingSystem
$cpu = @(Get-CimInstance Win32_Processor)
$system = Get-CimInstance Win32_ComputerSystem
$features = @(Get-CimInstance Win32_OptionalFeature | Where-Object {
    $_.Name -match 'Containers-DisposableClientVM|Microsoft-Hyper-V|VirtualMachinePlatform|Microsoft-Windows-Subsystem-Linux'
} | Select-Object Name,InstallState)
$disks = @(Get-CimInstance Win32_LogicalDisk -Filter 'DriveType=3' | Select-Object DeviceID,FreeSpace,Size)
$blockers = @()
if (-not (Test-Path -LiteralPath "$env:WINDIR\System32\WindowsSandbox.exe")) { $blockers += 'WindowsSandbox.exe missing' }
if (-not ($features | Where-Object { $_.Name -eq 'Containers-DisposableClientVM' -and $_.InstallState -eq 1 })) { $blockers += 'Sandbox feature disabled' }
if (-not ($cpu | Where-Object VirtualizationFirmwareEnabled)) { $blockers += 'Firmware virtualization reported disabled' }
$systemDisk = $disks | Where-Object { $_.DeviceID -eq $env:SystemDrive }
if ($systemDisk.FreeSpace -lt 8GB) { $blockers += 'System disk below diagnostic policy reserve (8 GiB)' }
@{
    observed_at = (Get-Date).ToString('o'); os = $os.Caption; version = $os.Version
    hypervisor_present = $system.HypervisorPresent
    cpu = @($cpu | Select-Object VirtualizationFirmwareEnabled,SecondLevelAddressTranslationExtensions,NumberOfLogicalProcessors)
    features = $features; disks = $disks; blockers = $blockers
    sandbox_ready = ($blockers.Count -eq 0)
    policy_note = '8 GiB reserve is diagnostic policy, not the Microsoft minimum. Game copy is additional.'
    elevated = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    game_launched = $false; sandbox_launched = $false
} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $OutputPath -Encoding UTF8
