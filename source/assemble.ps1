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
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $csc -nologo -optimize -target:exe "-out:$PSScriptRoot\heavy_weapon_prepare.exe" "$PSScriptRoot\prepare\HeavyWeaponPrepare.cs"
if ($LASTEXITCODE) { throw 'The launcher helper did not compile.' }
Write-Host 'Source matches the release. Run "Setup Heavy Weapon.cmd".'
