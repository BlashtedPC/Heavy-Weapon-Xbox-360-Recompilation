[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GameRoot,
    [Parameter(Mandatory)][string]$MetadataRoot,
    [switch]$VerifyOnly,
    [string]$SdkTool
)
$ErrorActionPreference='Stop'
$manifest=Get-Content -LiteralPath "$PSScriptRoot\heavy-weapon-58410810.json" -Raw | ConvertFrom-Json
$stock=@($manifest.files | Where-Object path -eq 'default.xex')
$imageItems=@($manifest.files | Where-Object path -Match '^Images/Live/Ach_\d\d\.png$')
if($stock.Count -ne 1 -or $imageItems.Count -ne 12){throw 'Unexpected Heavy Weapon input manifest'}
$exe=Join-Path $GameRoot 'default.xex'
if(!$VerifyOnly){
    if((Get-FileHash -LiteralPath $exe).Hash -ne $stock.sha256){throw 'Unsupported executable for achievement metadata'}
    if(Test-Path -LiteralPath $MetadataRoot){throw 'Metadata output must be a new private folder'}
    if(!$SdkTool){throw 'Select the verified local ReXGlue SDK tool for achievement metadata generation.'}
    $sdkTool=[IO.Path]::GetFullPath($SdkTool)
    if((Get-FileHash -LiteralPath $sdkTool).Hash -ne 'B6E19C9D863368BB459F1DD63DFAE93928F1C594BFEDB8BDD22B4D7E7F958C03'){
        throw 'Unexpected pinned ReXGlue tool'
    }
    & $sdkTool init achievements $exe --output-dir $MetadataRoot
    if($LASTEXITCODE){throw 'ReXGlue could not read the original achievement metadata'}
}
# The SDK adds a source-path and time comment. Require an inert preamble and pin the catalog body.
$catalog=[IO.File]::ReadAllText((Join-Path $MetadataRoot 'achievements.toml')).Replace([string][char]13+[char]10,[string][char]10)
$header='[[achievements]]'
$index=$catalog.IndexOf($header,[StringComparison]::Ordinal)
if($index -lt 0 -or $catalog.Substring(0,$index) -notmatch '\A(?:[ \t]*(?:#[^\n]*)?\n)*\z'){
    throw 'Invalid achievement metadata preamble'
}
$canonical=[Text.Encoding]::UTF8.GetBytes($catalog.Substring($index).TrimEnd())
$sha=[Security.Cryptography.SHA256]::Create()
try {$digest=[BitConverter]::ToString($sha.ComputeHash($canonical)).Replace('-','')} finally {$sha.Dispose()}
if($digest -ne 'A49BDB6790C2FAC82151C4D604D90DCB3BA80D5DDEEA44D4C1A1C2E3613534B8'){
    throw 'Unexpected local achievement metadata'
}

foreach($item in $imageItems){
    $number=[int]([IO.Path]::GetFileNameWithoutExtension($item.path).Substring(4))
    if((Get-FileHash -LiteralPath (Join-Path $MetadataRoot "icons\$number.png")).Hash -ne $item.sha256){
        throw "Unexpected stock artwork for achievement $number"
    }
}
$title=$manifest.files | Where-Object path -eq 'Images/title_image.png'
if((Get-FileHash -LiteralPath (Join-Path $MetadataRoot 'icons\title.png')).Hash -ne $title.sha256){throw 'Unexpected stock title artwork'}

