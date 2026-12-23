# Builds build\Pikeyni.exe with MinGW-w64 (w64devkit).
#   .\build.ps1            build the application
#   .\build.ps1 -Test      build and run the tests
# Compiler: pass -Toolchain, set PIKEYNI_TOOLCHAIN, or have g++ on PATH.
param(
    [string]$Toolchain = $env:PIKEYNI_TOOLCHAIN,
    [switch]$Test
)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

if ($Toolchain) { $env:PATH = "$Toolchain\bin;$env:PATH" }
if (-not (Get-Command g++ -ErrorAction SilentlyContinue)) {
    throw 'g++ not found. Install w64devkit and pass -Toolchain <folder>.'
}
New-Item -ItemType Directory -Force build | Out-Null

$flags = @('-std=c++20', '-O2', '-DUNICODE', '-D_UNICODE', '-DNOMINMAX',
    '-D_WIN32_WINNT=0x0A00', '-finput-charset=UTF-8', '-Iengine', '-Isrc', '-static',
    '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections', '-s')
$engine = (Get-ChildItem engine\*.cpp).FullName

function Invoke-Tool([string]$tool, [string[]]$arguments) {
    & $tool @arguments
    if ($LASTEXITCODE -ne 0) { throw "$tool failed ($LASTEXITCODE)" }
}

# The UniKey engine is third party code: built once, without its warnings.
$objects = foreach ($source in $engine) {
    $object = "build\$([IO.Path]::GetFileNameWithoutExtension($source)).o"
    Invoke-Tool g++ ($flags + @('-w', '-c', $source, '-o', $object))
    $object
}

if ($Test) {
    Invoke-Tool g++ ($flags + @('-Wall') + $objects + @('src\core\core.cpp', 'src\core\rich.cpp', 'tests\core_test.cpp', '-o', 'build\core_test.exe'))
    Invoke-Tool .\build\core_test.exe @()
    return
}

Invoke-Tool windres @('-c', '65001', '-Ires', 'res\app.rc', '-O', 'coff', '-o', 'build\app.res')
$sources = @('src\main.cpp', 'src\core\core.cpp', 'src\core\rich.cpp', 'src\win\hook.cpp', 'src\win\system.cpp',
    'src\ui\canvas.cpp', 'src\ui\settings_window.cpp')
$libs = @('-ld2d1', '-ldwrite', '-ldwmapi', '-lcomdlg32', '-lshell32', '-lole32', '-luuid',
    '-ladvapi32', '-lgdi32', '-luser32')
Invoke-Tool g++ ($flags + @('-Wall', '-municode', '-mwindows') + $sources + $objects +
    @('build\app.res', '-o', 'build\Pikeyni.exe') + $libs)

$exe = Get-Item build\Pikeyni.exe
"Built $($exe.FullName) ($([math]::Round($exe.Length / 1KB)) KB)"
