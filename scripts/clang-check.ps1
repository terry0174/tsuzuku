<#
.SYNOPSIS
Checks the project's sources with clang-cl, syntax only, before CI runs.

.DESCRIPTION
MSVC accepts some code that GCC and Clang refuse; CI's macOS and Linux builds
then fail (docs/milestones/M4-image-decoding.md, 工作紀錄). This script runs
the compile command of every source of src, tests and tools in
compile_commands.json again with clang-cl, the Clang of Build Tools in MSVC
mode, syntax only, with the same definitions, include folders and warnings
(/W4 is -Wall -Wextra for clang-cl, and /WX makes them errors).

It finds what Clang warns about and MSVC does not, for example a range-for
loop that copies (-Wrange-loop-construct). It cannot find everything: in MSVC
mode Clang accepts some code it refuses elsewhere (a Q_DECLARE_METATYPE after
the type was used), and GCC has warnings of its own (-Wmissing-field-initializers
for designated initializers). CI stays the final check.

Run it through the build script, which builds first (generated headers) and
finds clang-cl:
  scripts\build.cmd clang-check [preset]
#>
param(
    [string]$BuildDir = 'build\dev',
    [Parameter(Mandatory = $true)][string]$ClangCl,
    [int]$Jobs = [Environment]::ProcessorCount
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path.Replace('\', '/').TrimEnd('/')
$database = Join-Path $BuildDir 'compile_commands.json'
if (-not (Test-Path -LiteralPath $database)) {
    throw "$database not found: configure the preset first"
}

# The project's own sources; not the files Qt generates (moc, resources).
$checks = @()
foreach ($entry in (Get-Content -LiteralPath $database -Raw -Encoding UTF8 | ConvertFrom-Json)) {
    $file = $entry.file.Replace('\', '/')
    $ours = $file.StartsWith("$root/src/", 'OrdinalIgnoreCase') -or
        $file.StartsWith("$root/tests/", 'OrdinalIgnoreCase') -or
        $file.StartsWith("$root/tools/", 'OrdinalIgnoreCase')
    if (-not $ours -or $file -match '_autogen|/\.qt/') {
        continue
    }
    # The command without the compiler and its outputs.
    $command = $entry.command.Trim()
    if ($command.StartsWith('"')) {
        $command = $command.Substring($command.IndexOf('"', 1) + 1)
    } else {
        $command = $command.Substring($command.IndexOf(' ') + 1)
    }
    $command = $command -replace '/Fo\S+', '' -replace '/Fd\S+', '' -replace '/FS', ''
    $checks += [pscustomobject]@{
        File = $file.Substring($root.Length + 1)
        Directory = $entry.directory
        Arguments = "$command -fsyntax-only -Wno-unknown-argument -Wno-unused-command-line-argument"
    }
}
if ($checks.Count -eq 0) {
    throw "No sources of the project in $database"
}

# Several at a time; each one's output is read as it comes, so that a full
# pipe never blocks clang-cl.
$pending = New-Object System.Collections.Queue
foreach ($check in $checks) {
    $pending.Enqueue($check)
}
$running = @()
$failed = @()
while ($pending.Count -gt 0 -or $running.Count -gt 0) {
    while ($running.Count -lt $Jobs -and $pending.Count -gt 0) {
        $check = $pending.Dequeue()
        $info = New-Object System.Diagnostics.ProcessStartInfo $ClangCl, $check.Arguments
        $info.WorkingDirectory = $check.Directory
        $info.UseShellExecute = $false
        $info.RedirectStandardOutput = $true
        $info.RedirectStandardError = $true
        $process = [System.Diagnostics.Process]::Start($info)
        $running += [pscustomobject]@{
            Check = $check
            Process = $process
            Output = $process.StandardOutput.ReadToEndAsync()
            Errors = $process.StandardError.ReadToEndAsync()
        }
    }
    Start-Sleep -Milliseconds 50
    $still = @()
    foreach ($job in $running) {
        if (-not $job.Process.HasExited) {
            $still += $job
            continue
        }
        $job.Process.WaitForExit()
        if ($job.Process.ExitCode -ne 0) {
            $failed += $job.Check.File
            Write-Host "FAILED: $($job.Check.File)"
            ($job.Output.Result + "`n" + $job.Errors.Result) -split "`r?`n" |
                Where-Object { $_ -match 'error|warning' } |
                Select-Object -First 10 |
                ForEach-Object { Write-Host "  $_" }
        }
    }
    $running = $still
}

if ($failed.Count -gt 0) {
    Write-Host "clang-cl found problems in $($failed.Count) of $($checks.Count) files."
    exit 1
}
Write-Host "clang-cl found no problems in $($checks.Count) files."
exit 0
