# Installs the Windows installer without asking, checks what it did, installs
# it again with fewer tasks ticked, opens pictures with the installed program,
# tries to remove it while it runs (refused), removes it and checks that
# nothing is left
# (docs/milestones/M20-packaging-release.md, M21-post-1.0-fixes.md). For CI only: it changes the
# current user's file types, Start menu and list of installed programs, so it
# refuses to run outside GitHub Actions.
#
#   pwsh scripts/test-windows-installer.ps1 -Setup <Tsuzuku-...-setup.exe>

param(
    [Parameter(Mandatory = $true)] [string] $Setup
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ($env:GITHUB_ACTIONS -ne 'true') {
    throw 'this test installs Tsuzuku for the current user: run it in CI only'
}

$Root = Split-Path -Parent $PSScriptRoot
$dir = Join-Path ([System.IO.Path]::GetTempPath()) 'tsuzuku-installed'
$log = Join-Path ([System.IO.Path]::GetTempPath()) 'tsuzuku-setup.log'
$log_again = Join-Path ([System.IO.Path]::GetTempPath()) 'tsuzuku-setup-again.log'
$classes = 'HKCU:\Software\Classes'

function Assert([bool] $Condition, [string] $Message) {
    if (-not $Condition) {
        throw $Message
    }
}

# Runs a program and waits for it at most two minutes: one that hangs fails
# the job at once, not at its time limit (M20 code review).
function Invoke-Waited([string] $What, [string] $FilePath, [string[]] $Arguments) {
    $process = Start-Process -FilePath $FilePath -PassThru -ArgumentList $Arguments
    $null = $process.Handle  # kept, or ExitCode is lost once it ends
    if (-not $process.WaitForExit(120000)) {
        $process.Kill()
        throw "$What did not end within two minutes"
    }
    return $process
}

function Get-OpenWith([string] $Extension) {
    $key = "$classes\$Extension\OpenWithProgids"
    if (-not (Test-Path $key)) {
        return @()
    }
    return @((Get-Item $key).GetValueNames())
}

Write-Host "== Installing $Setup for the current user"
$process = Invoke-Waited 'the installer' $Setup @(
    '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER',
    "/DIR=`"$dir`"", '/TASKS="folders,images,comics"', "/LOG=`"$log`"")
Assert ($process.ExitCode -eq 0) "the installer failed (exit code $($process.ExitCode)); see $log"

Write-Host '== Checking the installation'
Assert (Test-Path "$dir\tsuzuku.exe") 'tsuzuku.exe is not installed'
Assert (Test-Path "$dir\THIRD-PARTY-NOTICES.txt") 'the third-party notices are not installed'
Assert (-not (Test-Path "$dir\portable.ini")) 'the installed program is in portable mode'
$shortcut = Join-Path ([Environment]::GetFolderPath('Programs')) 'Tsuzuku.lnk'
Assert (Test-Path $shortcut) "no shortcut in the Start menu ($shortcut)"
Assert ((Get-OpenWith '.jpg') -contains 'Tsuzuku.Image') '.jpg is not registered'
Assert ((Get-OpenWith '.cbz') -contains 'Tsuzuku.Comic') '.cbz is not registered'
Assert (-not ((Get-OpenWith '.zip') -contains 'Tsuzuku.Archive')) '.zip is registered, but its task was not ticked'
Assert (Test-Path "$classes\Directory\shell\Tsuzuku\command") 'no "Open with Tsuzuku" for folders'
$command = (Get-Item "$classes\Tsuzuku.Comic\shell\open\command").GetValue('')
Assert ($command -eq "`"$dir\tsuzuku.exe`" `"%1`"") "the comic archives open with: $command"
$registered = (Get-Item 'HKCU:\Software\RegisteredApplications').GetValue('Tsuzuku')
Assert ($registered -eq 'Software\Tsuzuku\Capabilities') 'not in Default apps'

Write-Host '== Installing again with fewer tasks ticked'
# What the first install registered for the tasks not ticked now is removed,
# the rest kept (M20-R2, docs/milestones/M21-post-1.0-fixes.md).
$process = Invoke-Waited 'the installer, again' $Setup @(
    '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER',
    "/DIR=`"$dir`"", '/TASKS="images"', "/LOG=`"$log_again`"")
Assert ($process.ExitCode -eq 0) "installing again failed (exit code $($process.ExitCode)); see $log_again"
$associations = Get-Item 'HKCU:\Software\Tsuzuku\Capabilities\FileAssociations'
Assert ((Get-OpenWith '.jpg') -contains 'Tsuzuku.Image') '.jpg is no longer registered'
Assert ($associations.GetValue('.jpg') -eq 'Tsuzuku.Image') '.jpg is no longer in Default apps'
Assert (-not ((Get-OpenWith '.cbz') -contains 'Tsuzuku.Comic')) '.cbz is still registered, but its task was not ticked'
Assert ($null -eq $associations.GetValue('.cbz')) '.cbz is still in Default apps, but its task was not ticked'
Assert (-not (Test-Path "$classes\Directory\shell\Tsuzuku")) '"Open with Tsuzuku" is still on folders, but its task was not ticked'

Write-Host '== Opening pictures with the installed program'
$shot = Join-Path ([System.IO.Path]::GetTempPath()) 'tsuzuku-installed.png'
$opened = Invoke-Waited 'the installed program' "$dir\tsuzuku.exe" @(
    '--screenshot', "`"$shot`"", "`"$(Join-Path $Root 'tests\images\jpeg')`"")
Assert ($opened.ExitCode -eq 0 -and (Test-Path $shot)) "the installed program failed (exit code $($opened.ExitCode))"

Write-Host '== Removing it while it runs'
# The uninstaller asks that it be closed first (M31.5): with its message
# boxes suppressed it ends there, removing nothing. It looks for the mutex
# the running program holds (src/core/RunningMark.h), as this does.
Add-Type -Namespace TsuzukuTest -Name Native -MemberDefinition @'
[DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
public static extern IntPtr OpenMutex(uint access, bool inherit, string name);
[DllImport("kernel32.dll")]
public static extern bool CloseHandle(IntPtr handle);
'@
function Test-RunningMark {
    $handle = [TsuzukuTest.Native]::OpenMutex(0x00100000, $false, 'TsuzukuRunning')  # SYNCHRONIZE
    if ($handle -eq [IntPtr]::Zero) {
        return $false
    }
    $null = [TsuzukuTest.Native]::CloseHandle($handle)
    return $true
}
$running = Start-Process -FilePath "$dir\tsuzuku.exe" -PassThru -ArgumentList @(
    "`"$(Join-Path $Root 'tests\images\jpeg')`"")
$null = $running.Handle  # kept, or ExitCode is lost once it ends
$deadline = (Get-Date).AddMinutes(1)
while (-not (Test-RunningMark) -and -not $running.HasExited -and (Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 200
}
Assert (Test-RunningMark) 'the installed program did not start, or holds no mark'
$refused = Invoke-Waited 'the uninstaller, while it runs' "$dir\unins000.exe" @(
    '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
Assert ($refused.ExitCode -ne 0) 'the uninstaller went on while the program runs'
Assert (Test-Path "$dir\tsuzuku.exe") 'the uninstaller removed the running program'
Assert ((Get-OpenWith '.jpg') -contains 'Tsuzuku.Image') 'the uninstaller removed the types of the running program'
# Closed as a user closes it; ended if it has no window to close.
$running.Refresh()
if (-not $running.CloseMainWindow() -or -not $running.WaitForExit(60000)) {
    $running.Kill()
    $null = $running.WaitForExit(60000)
}
Assert (-not (Test-RunningMark)) 'the mark is still there after the program ended'

Write-Host '== Removing it'
$removed = Invoke-Waited 'the uninstaller' "$dir\unins000.exe" @(
    '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
Assert ($removed.ExitCode -eq 0) "the uninstaller failed (exit code $($removed.ExitCode))"
# The uninstaller runs on from a copy of itself: wait for it to finish.
$deadline = (Get-Date).AddMinutes(2)
while ((Test-Path "$dir\tsuzuku.exe") -and (Get-Date) -lt $deadline) {
    Start-Sleep -Milliseconds 500
}
Assert (-not (Test-Path "$dir\tsuzuku.exe")) 'the program is still there after removing it'
Assert (-not (Test-Path $shortcut)) 'the Start menu shortcut is still there'
Assert (-not ((Get-OpenWith '.cbz') -contains 'Tsuzuku.Comic')) '.cbz is still registered'
Assert (-not (Test-Path "$classes\Tsuzuku.Comic")) 'the comic archives kind is still there'
Assert (-not (Test-Path "$classes\Directory\shell\Tsuzuku")) '"Open with Tsuzuku" is still on folders'
Assert ($null -eq (Get-Item 'HKCU:\Software\RegisteredApplications').GetValue('Tsuzuku')) 'still in Default apps'
Write-Host 'The installer installs, opens and removes Tsuzuku.'
