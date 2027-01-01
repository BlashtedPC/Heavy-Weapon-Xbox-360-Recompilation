# Turns this source folder into a runnable setup package, taking only the runtime DLLs from the release ZIP.
param([Parameter(Mandatory)][string]$ReleaseZip)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead([IO.Path]::GetFullPath($ReleaseZip))
$sha = [Security.Cryptography.SHA256]::Create()
try {
    foreach ($entry in $zip.Entries) {
        $target = Join-Path $PSScriptRoot $entry.FullName
        if ($entry.FullName -like 'runtime/*' -or $entry.FullName -like 'vr/*') {
            New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $target, $true)
        } elseif ($entry.FullName -ne 'heavy_weapon_prepare.exe') {
            $stream = $entry.Open()
            try { $expected = [BitConverter]::ToString($sha.ComputeHash($stream)) } finally { $stream.Dispose() }
            if (!(Test-Path -LiteralPath $target) -or $expected -ne [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($target)))) {
                throw "Source differs from the release: $($entry.FullName)"
            }
        }
    }
} finally { $zip.Dispose(); $sha.Dispose() }
$llvm = Join-Path $env:ProgramFiles 'LLVM\bin'
if (!(Test-Path (Join-Path $llvm 'clang-cl.exe'))) { throw 'Install LLVM (clang-cl) to compile the launcher helper, from a Developer PowerShell.' }
Push-Location "$PSScriptRoot\prepare"
try {
    & "$llvm\llvm-rc.exe" -FO helper.res HeavyWeaponPrepare.rc
    if ($LASTEXITCODE) { throw 'The launcher helper resource did not compile.' }
    & "$llvm\clang-cl.exe" -nologo -O2 -MT -EHsc -utf-8 -std:c++17 HeavyWeaponPrepare.cpp helper.res "-Fe$PSScriptRoot\heavy_weapon_prepare.exe" -link user32.lib -SUBSYSTEM:CONSOLE -MANIFEST:EMBED -MANIFESTINPUT:HeavyWeaponPrepare.manifest "-MANIFESTUAC:level='asInvoker' uiAccess='false'"
    if ($LASTEXITCODE) { throw 'The launcher helper did not compile.' }
    Remove-Item helper.res, *.obj -ErrorAction SilentlyContinue
} finally { Pop-Location }
Write-Host 'Source matches the release. Run "Setup Heavy Weapon.cmd".'
