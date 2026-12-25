param()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    $cmake = (Get-Command cmake.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
    if (!$cmake) {
        $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path -LiteralPath $vswhere) {
            $vs = & $vswhere -latest -products '*' -version '[17.0,18.0)' -property installationPath
            if ($vs) { $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' }
        }
    }
    if (!$cmake -or !(Test-Path -LiteralPath $cmake)) { throw 'Install CMake 3.24+ or the VS 2022 CMake tools.' }
    if (Get-Command npm.cmd -ErrorAction SilentlyContinue) {
        npm.cmd --prefix ui ci --no-audit --no-fund
        if ($LASTEXITCODE) { throw 'npm ci failed' }
        npm.cmd --prefix ui run build
        if ($LASTEXITCODE) { throw 'UI build failed' }
    } elseif (!(Test-Path 'ui/dist/studio.html')) {
        throw 'Install Node.js to build the UI.'
    }
    & $cmake -S engine -B engine/build -G "Visual Studio 17 2022" -A x64
    if ($LASTEXITCODE) { throw 'CMake configure failed' }
    & $cmake --build engine/build --config Release --parallel 4 --target WallpaperCC
    if ($LASTEXITCODE) { throw 'C++ build failed' }
    $release = Join-Path $root 'engine/build/Release'
    Write-Host "Ready: $release/RotatingBlack.exe"
} finally {
    Pop-Location
}
