# Checks that every program and library in a folder is built with the
# exploit mitigations of the release (docs/milestones/M32-performance-settings.md,
# 設計重點 7): address space randomization with high entropy (ASLR), no code
# run from data (DEP), Control Flow Guard (CFG) and compatibility with
# hardware shadow stacks (CET). Windows enables CFG and CET for a process only
# when its program is marked, and CFG then checks the calls of the libraries
# that are marked too.
#
# Reads the PE headers itself: the release workflow has no dumpbin. Run by
# scripts/package-windows.ps1 on the package's folder; alone:
#   powershell -File scripts\check-mitigations.ps1 <folder>
# Fails, listing what each file lacks, when any file lacks one.

param(
    [Parameter(Mandatory = $true)] [string] $Folder
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

# IMAGE_DLLCHARACTERISTICS_*
$HighEntropyVa = 0x0020
$DynamicBase = 0x0040
$NxCompat = 0x0100
$GuardCf = 0x4000
# IMAGE_DEBUG_TYPE_EX_DLLCHARACTERISTICS, and its CET_COMPAT
$DebugTypeExCharacteristics = 20
$ExCetCompat = 0x0001

# What the file lacks of the mitigations: an empty list when it has them all.
function Get-MissingMitigations([string] $Path) {
    $bytes = [System.IO.File]::ReadAllBytes($Path)
    $u16 = { param($at) [BitConverter]::ToUInt16($bytes, $at) }
    $u32 = { param($at) [BitConverter]::ToUInt32($bytes, $at) }
    $pe = [BitConverter]::ToInt32($bytes, 0x3C)
    if ((& $u32 $pe) -ne 0x00004550) {
        return @('a PE header')
    }
    $coff = $pe + 4
    $sectionCount = & $u16 ($coff + 2)
    $optionalSize = & $u16 ($coff + 16)
    $optional = $coff + 20
    if ((& $u16 $optional) -ne 0x20B) {
        return @('64 bits (PE32+)')
    }
    $characteristics = & $u16 ($optional + 70)
    $missing = New-Object System.Collections.Generic.List[string]
    if (($characteristics -band $DynamicBase) -eq 0) { $missing.Add('ASLR (/DYNAMICBASE)') }
    if (($characteristics -band $HighEntropyVa) -eq 0) { $missing.Add('high entropy ASLR (/HIGHENTROPYVA)') }
    if (($characteristics -band $NxCompat) -eq 0) { $missing.Add('DEP (/NXCOMPAT)') }
    if (($characteristics -band $GuardCf) -eq 0) { $missing.Add('CFG (/guard:cf)') }

    # CET: an entry of the debug directory (data directory 6), where the
    # linker writes the extended characteristics. The directory is found
    # through the section that holds its address.
    $cet = $false
    $debugRva = & $u32 ($optional + 112 + 6 * 8)
    $debugSize = & $u32 ($optional + 112 + 6 * 8 + 4)
    if ($debugRva -ne 0) {
        $sections = $optional + $optionalSize
        $debugAt = -1
        for ($i = 0; $i -lt $sectionCount; ++$i) {
            $section = $sections + 40 * $i
            $virtualSize = & $u32 ($section + 8)
            $virtualAddress = & $u32 ($section + 12)
            $rawSize = & $u32 ($section + 16)
            $rawAt = & $u32 ($section + 20)
            if ($debugRva -ge $virtualAddress -and
                $debugRva -lt $virtualAddress + [Math]::Max($virtualSize, $rawSize)) {
                $debugAt = $rawAt + ($debugRva - $virtualAddress)
                break
            }
        }
        if ($debugAt -ge 0) {
            for ($entry = $debugAt; $entry + 28 -le $debugAt + $debugSize; $entry += 28) {
                if ((& $u32 ($entry + 12)) -eq $DebugTypeExCharacteristics) {
                    $dataAt = & $u32 ($entry + 24)
                    $cet = ((& $u32 $dataAt) -band $ExCetCompat) -ne 0
                }
            }
        }
    }
    if (-not $cet) { $missing.Add('CET compatibility (/CETCOMPAT)') }
    return $missing.ToArray()
}

$Folder = (Resolve-Path $Folder).Path
$files = @(Get-ChildItem $Folder -Recurse -File -Include *.exe, *.dll)
if ($files.Count -eq 0) {
    throw "no programs or libraries in $Folder"
}
$failures = New-Object System.Collections.Generic.List[string]
foreach ($file in $files) {
    $missing = @(Get-MissingMitigations $file.FullName)
    if ($missing.Count -gt 0) {
        $failures.Add(('{0}: {1}' -f $file.FullName.Substring($Folder.Length).TrimStart('\'),
                      ($missing -join ', ')))
    }
}
if ($failures.Count -gt 0) {
    throw ("{0} of {1} files lack exploit mitigations:`n  {2}" -f $failures.Count, $files.Count,
           ($failures -join "`n  "))
}
Write-Host "All $($files.Count) programs and libraries have ASLR, DEP, CFG and CET compatibility."
