# Starts the built game.
[CmdletBinding()]
param([string]$InstallRoot, [switch]$Wait)
$ErrorActionPreference = 'Stop'
$package = Split-Path $PSScriptRoot -Parent
$install = if ($InstallRoot) { [IO.Path]::GetFullPath($InstallRoot) } else { Join-Path $package 'Installed' }
$app = Join-Path $install 'app'
if (!(Test-Path -LiteralPath (Join-Path $app 'heavy_weapon.exe'))) { throw 'Run "Setup Heavy Weapon.cmd" first.' }
$data = Join-Path $install 'data'
# Lets the Guide offer "Update and Restart" (not under RecompLauncher, which updates itself).
if (!$InstallRoot) { $env:HEAVY_WEAPON_UPDATE_SCRIPT = Join-Path $PSScriptRoot 'Update.ps1' }
$arguments = @("--title.game_root=`"$install\game`"", "--title.metadata_root=`"$install\metadata`"",
    "--app.root=`"$data`"", "--app.user_root=`"$data\user`"", "--app.cache_root=`"$data\cache`"",
    "--app.log_root=`"$data\logs`"", "--app.config_file=`"$data\heavy_weapon.toml`"")
Start-Process -FilePath (Join-Path $app 'heavy_weapon.exe') -WorkingDirectory $app -ArgumentList $arguments -Wait:$Wait
