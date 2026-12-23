# Builds the portable archive: dist\Pikeyni-<version>-portable-x64.zip
param([string]$Toolchain = $env:PIKEYNI_TOOLCHAIN)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

& .\build.ps1 -Toolchain $Toolchain

$version = (Get-Item build\Pikeyni.exe).VersionInfo.FileVersion
$folder = 'dist\Pikeyni'
if (Test-Path $folder) { Remove-Item -Recurse -Force $folder }
New-Item -ItemType Directory -Force $folder | Out-Null
Copy-Item build\Pikeyni.exe $folder
Copy-Item LICENSE "$folder\LICENSE.txt"
Copy-Item res\portable.txt $folder

$zip = "dist\Pikeyni-$version-portable-x64.zip"
Compress-Archive -Path $folder -DestinationPath $zip -Force
"Packaged $((Get-Item $zip).FullName)"
