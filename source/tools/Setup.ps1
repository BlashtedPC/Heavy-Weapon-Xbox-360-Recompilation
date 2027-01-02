# Builds Heavy Weapon on this PC from your own copy of the game. Nothing is uploaded.
[CmdletBinding()]
param(
    [string]$Game,          # your game: the folder with default.xex, or the STFS package file
    [string]$SdkZip,
    [string]$XexTool,       # another XexTool to use instead of the included one
    [string]$InstallRoot,   # where to build; default: Installed, next to this package
    [ValidateRange(0,32)][int]$Jobs = 0,
    [switch]$AcceptVsLicense,      # install missing Microsoft build tools
    [switch]$PromptForBuildTools   # ask first when run by hand
)
$ErrorActionPreference = 'Stop'
$package = Split-Path $PSScriptRoot -Parent
$version = '1.2.1'
$install = if ($InstallRoot) { [IO.Path]::GetFullPath($InstallRoot) } else { Join-Path $package 'Installed' }
$sdkUrl = 'https://github.com/rexglue/rexglue-sdk/releases/download/v0.16.0/rexglue-sdk-0.16.0-win-amd64.zip'
$sdkSha = '1156440A4F7B765B6B2542B4FCCDF530103ECA9FFC0C89E8CE92D188CF0E5577'

function Invoke-Step([string]$What, [string]$Program, [string[]]$Arguments) {
    Write-Host "== $What"
    # Tools print normal messages on stderr; only the exit code means failure.
    $ErrorActionPreference = 'Continue'
    & $Program @Arguments
    if ($LASTEXITCODE) { throw "$What failed (exit $LASTEXITCODE)." }
}

# 1. Build tools: find them, or install the missing ones once Microsoft's terms are accepted
. (Join-Path $PSScriptRoot 'windows-build-tools.ps1')
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$toolchain = $null
if ($PromptForBuildTools -and !$AcceptVsLicense) {
    $toolchain = Find-RecompBuildTools $vswhere
    if (!$toolchain) {
        Add-Type -AssemblyName System.Windows.Forms
        $choice = [Windows.Forms.MessageBox]::Show(
            "Heavy Weapon needs Microsoft Visual Studio Build Tools to build on this PC.`r`n`r`nMicrosoft license terms: https://visualstudio.microsoft.com/license-terms/`r`n`r`nChoose Yes to accept the terms and install the missing tools.",
            'Install Microsoft build tools?', 'YesNo', 'Question')
        $AcceptVsLicense = $choice -eq 'Yes'
    }
}
if (!$toolchain) { $toolchain = Get-RecompBuildTools -AcceptVsLicense:$AcceptVsLicense }
$cmake = $toolchain.CMake
$ninja = $toolchain.Ninja
$clang = $toolchain.ClangXX

# 2. Your game
$ready = Join-Path $install 'install-ready.txt'
if ((Test-Path -LiteralPath $ready) -and (Get-Content -LiteralPath $ready -Raw).Trim() -eq $version) {
    Write-Host "Heavy Weapon $version is already set up in $install."
    return
}
$installedGame = Join-Path $install 'game'
if (!$Game -and (Test-Path -LiteralPath (Join-Path $installedGame 'default.xex'))) { $Game = $installedGame }  # an update
if (!$Game) {
    Add-Type -AssemblyName System.Windows.Forms
    $pick = New-Object System.Windows.Forms.OpenFileDialog
    $pick.Title = 'Select your Heavy Weapon game: default.xex, or the game package file'
    $pick.Filter = 'All files|*.*'
    if ($pick.ShowDialog() -ne 'OK') { throw 'No game selected.' }
    $Game = if ((Split-Path $pick.FileName -Leaf) -eq 'default.xex') { Split-Path $pick.FileName } else { $pick.FileName }
}
$Game = [IO.Path]::GetFullPath($Game)

# 3. ReXGlue 0.16.0 SDK (downloaded once, always checked against the pinned hash)
if (!$SdkZip) { $SdkZip = Join-Path $package 'rexglue-sdk-0.16.0-win-amd64.zip' }
if (!(Test-Path -LiteralPath $SdkZip)) {
    Write-Host '== Downloading the official ReXGlue 0.16.0 SDK (116 MB)'
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -UseBasicParsing -Uri $sdkUrl -OutFile "$SdkZip.part"
    Move-Item -LiteralPath "$SdkZip.part" -Destination $SdkZip
}
if ((Get-FileHash -LiteralPath $SdkZip).Hash -ne $sdkSha) { throw 'That is not the official ReXGlue 0.16.0 Windows SDK ZIP.' }

New-Item -ItemType Directory -Force -Path $install | Out-Null
Remove-Item -LiteralPath $ready -ErrorAction SilentlyContinue
foreach ($name in 'sdk', 'port', 'obj', 'metadata', 'extract') {
    if (Test-Path -LiteralPath (Join-Path $install $name)) { Remove-Item -LiteralPath (Join-Path $install $name) -Recurse -Force }
}
Write-Host '== Unpacking the SDK'
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory($SdkZip, (Join-Path $install 'sdk'))
$sdk = Join-Path $install 'sdk\win-amd64'

$source = $Game
if (Test-Path -LiteralPath $Game -PathType Leaf) {
    if ((Split-Path $Game -Leaf) -eq 'default.xex') { $source = Split-Path $Game }
    else {
        $source = Join-Path $install 'extract'
        Invoke-Step 'Unpacking your game package' (Join-Path $sdk 'bin\rexglue.exe') @('vfs', 'dump', $Game, $source)
        $xex = Get-ChildItem -LiteralPath $source -Recurse -File -Filter default.xex | Select-Object -First 1
        if (!$xex) { throw 'That file is not a Heavy Weapon game package.' }
        $source = $xex.DirectoryName
    }
}
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'heavy-weapon-58410810.json') -Raw | ConvertFrom-Json
# A game package holds an encrypted default.xex; the build needs it decrypted. Your files are not changed.
$xexPath = Join-Path $source 'default.xex'
if (Test-Path -LiteralPath $xexPath) {
    $header = [IO.File]::ReadAllBytes($xexPath)
    $word = { param($at, $size) $n = 0; foreach ($i in 0..($size - 1)) { $n = $n * 256 + $header[$at + $i] }; $n }
    $encrypted = $false
    if ($header.Length -gt 24 -and [Text.Encoding]::ASCII.GetString($header, 0, 4) -eq 'XEX2') {
        foreach ($i in 0..((& $word 20 4) - 1)) {
            if ((& $word (24 + $i * 8) 4) -eq 0x3FF) { $encrypted = (& $word ((& $word (28 + $i * 8) 4) + 4) 2) -ne 0 }
        }
    }
    if ($encrypted) {
        if (!$XexTool) {
            $XexTool = @($PSScriptRoot, $package, (Split-Path $Game)) | ForEach-Object { Join-Path $_ 'xextool.exe' } |
                Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
        }
        if (!$XexTool) {
            Add-Type -AssemblyName System.Windows.Forms
            $pick = New-Object System.Windows.Forms.OpenFileDialog
            $pick.Title = 'Your default.xex is encrypted: select xextool.exe (XexTool by xorloser)'
            $pick.Filter = 'xextool.exe|xextool.exe'
            if ($pick.ShowDialog() -ne 'OK') { throw 'Your default.xex is encrypted. Extract the whole package again and run Setup.' }
            $XexTool = $pick.FileName
        }
        $xexPath = Join-Path $install 'extract\decrypted.xex'
        New-Item -ItemType Directory -Force -Path (Split-Path $xexPath) | Out-Null
        Invoke-Step 'Decrypting your default.xex' ([IO.Path]::GetFullPath($XexTool)) @('-e', 'u', '-o', $xexPath, (Join-Path $source 'default.xex'))
    }
}
foreach ($file in $manifest.files) {
    $path = if ($file.path -eq 'default.xex') { $xexPath } else { Join-Path $source $file.path }
    if (!(Test-Path -LiteralPath $path)) { throw "Your game is missing $($file.path)." }
    if ((Get-FileHash -LiteralPath $path).Hash -ne $file.sha256) { throw "$($file.path) is not the supported version of Heavy Weapon." }
}
Write-Host "== Game verified ($($manifest.files.Count) files)"
if ($source -ne $installedGame) {
    if (Test-Path -LiteralPath $installedGame) { Remove-Item -LiteralPath $installedGame -Recurse -Force }
    foreach ($file in $manifest.files) {
        $target = Join-Path $installedGame $file.path
        New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
        $from = if ($file.path -eq 'default.xex') { $xexPath } else { Join-Path $source $file.path }
        Copy-Item -LiteralPath $from -Destination $target
    }
}
if (Test-Path -LiteralPath (Join-Path $install 'extract')) { Remove-Item -LiteralPath (Join-Path $install 'extract') -Recurse -Force }
Copy-Item -LiteralPath (Join-Path $package 'port') -Destination (Join-Path $install 'port') -Recurse

Write-Host '== Reading your achievement list'
Invoke-Step 'Checking the achievement list' 'powershell.exe' @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
    (Join-Path $PSScriptRoot 'New-HeavyWeaponTitleMetadata.ps1'), '-GameRoot', (Join-Path $install 'game'),
    '-MetadataRoot', (Join-Path $install 'metadata'), '-SdkTool', (Join-Path $sdk 'bin\rexglue.exe'))

# 4. Translate and compile
if (!$env:INCLUDE) { throw 'The Visual Studio build environment could not be loaded.' }
foreach ($name in 'REXSDK_DIR', 'rexglue_DIR', 'CMAKE_TOOLCHAIN_FILE', 'SDL3_DIR') { Remove-Item "Env:$name" -ErrorAction SilentlyContinue }
if (!$Jobs) {
    $freeGB = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB
    # One job per processor thread, as far as free memory allows (about 2.5 GB each, 4 GB left for Windows).
    $Jobs = [int][Math]::Max(1, [Math]::Min([Math]::Min(32, [Environment]::ProcessorCount), [Math]::Floor(($freeGB - 4) / 2.5)))
}
$sdkArg = $sdk.Replace('\', '/')
$obj = Join-Path $install 'obj'
Invoke-Step 'Preparing the build' $cmake @('-S', (Join-Path $install 'port'), '-B', $obj, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
    "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_C_COMPILER=$($toolchain.Clang.Replace('\','/'))", "-DCMAKE_CXX_COMPILER=$($clang.Replace('\','/'))", "-DCMAKE_PREFIX_PATH=$sdkArg", "-DHEAVY_WEAPON_SDK_ROOT=$sdkArg")
try {
    Invoke-Step "Compiling Heavy Weapon with $Jobs job(s); this may take a couple minutes" $cmake @('--build', $obj, '--target', 'heavy_weapon', '--parallel', "$Jobs")
} catch {
    if ($Jobs -le 1) { throw }
    # Usually memory running short. What was already built is kept.
    $Jobs = [int][Math]::Floor($Jobs / 2)
    Invoke-Step "Trying again with $Jobs job(s)" $cmake @('--build', $obj, '--target', 'heavy_weapon', '--parallel', "$Jobs")
}

$app = Join-Path $install 'app'
if (Test-Path -LiteralPath $app) {
    # Keep the last build until the next update, as a way back.
    if (Test-Path -LiteralPath "$app.previous") { Remove-Item -LiteralPath "$app.previous" -Recurse -Force }
    Move-Item -LiteralPath $app -Destination "$app.previous"
}
New-Item -ItemType Directory -Force -Path $app, (Join-Path $install 'data') | Out-Null
Get-ChildItem -LiteralPath $obj -File | Where-Object Extension -In '.exe', '.dll' | Copy-Item -Destination $app
if (!(Test-Path -LiteralPath (Join-Path $app 'heavy_weapon.exe'))) { throw 'The build finished without heavy_weapon.exe.' }
# The patched ReXGlue runtime (HDR, colour vision, high contrast, mono audio); source in Licensing.Windows.zip.
Get-ChildItem -LiteralPath (Join-Path $package 'runtime') -Filter *.dll | Copy-Item -Destination $app -Force
Copy-Item -LiteralPath (Join-Path $package 'vr') -Destination (Join-Path $app 'vr') -Recurse
foreach ($name in 'Music\Playlists', 'DLC\Mods') { New-Item -ItemType Directory -Force -Path (Join-Path $install "data\$name") | Out-Null }
Set-Content -LiteralPath $ready -Value $version
Write-Host ''
Write-Host "Heavy Weapon $version is ready. Use `"Start Heavy Weapon.cmd`"."
