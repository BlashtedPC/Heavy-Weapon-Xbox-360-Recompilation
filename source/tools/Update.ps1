# Update and Restart: installs the latest GitHub release over this one and starts it again.
# Saves and settings in Installed\data are not touched.
[CmdletBinding()]
param([int]$WaitPid = 0)
$ErrorActionPreference = 'Stop'
$package = Split-Path $PSScriptRoot -Parent
try {
    if ($WaitPid) { Wait-Process -Id $WaitPid -Timeout 60 -ErrorAction SilentlyContinue }
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    $release = Invoke-RestMethod -UseBasicParsing -Uri 'https://api.github.com/repos/BlashtedPC/Heavy-Weapon-Xbox-360-Recompilation/releases/latest'
    if ($release.draft -or $release.prerelease -or $release.tag_name -notmatch '^v\d+\.\d+\.\d+$') { throw 'No stable release was found.' }
    $name = "HeavyWeaponRecomp-$($release.tag_name)-Windows-x64.zip"
    $asset = @($release.assets | Where-Object { $_.name -eq $name -and $_.state -eq 'uploaded' })[0]
    if (!$asset -or $asset.digest -notmatch '^sha256:[0-9a-f]{64}$') { throw "The release has no verified $name." }
    $temp = Join-Path ([IO.Path]::GetTempPath()) ("HeavyWeaponUpdate-" + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $temp | Out-Null
    $zip = Join-Path $temp $name
    Write-Host "Downloading $name ..."
    Invoke-WebRequest -UseBasicParsing -Uri $asset.browser_download_url -OutFile $zip
    if ((Get-FileHash -LiteralPath $zip).Hash -ne $asset.digest.Substring(7)) { throw 'The download did not match the release checksum.' }
    Expand-Archive -LiteralPath $zip -DestinationPath (Join-Path $temp 'new')
    Copy-Item -Path (Join-Path $temp 'new\*') -Destination $package -Recurse -Force
    Remove-Item -LiteralPath $temp -Recurse -Force
    & (Join-Path $package 'tools\Setup.ps1')
    & (Join-Path $package 'tools\Play.ps1')
} catch {
    Write-Host "Update failed: $($_.Exception.Message)"
    Write-Host 'Your current version and saves are unchanged or still in Installed.'
    Read-Host 'Press Enter to close'
    exit 1
}
