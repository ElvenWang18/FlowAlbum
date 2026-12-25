# FlowAlbum Windows One-Click Installer Packaging Script
# Usage: pwsh -File scripts/package_installer.ps1

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $repoRoot "build\mingw-release"
$stageDir = Join-Path $repoRoot "build\dist_stage\FlowAlbum"
$issPath  = Join-Path $repoRoot "installer\FlowAlbum.iss"

# 1. Ensure Qt 6.8.3 MinGW toolchain is first on PATH
$env:PATH = "D:\Qt\Tools\mingw1310_64\bin;D:\Qt\6.8.3\mingw_64\bin;" + $env:PATH

Push-Location $repoRoot
try {
    Write-Host "[1/4] Building Release binary..." -ForegroundColor Cyan
    cmake --build --preset mingw-release -j

    Write-Host "[2/4] Staging self-contained Qt runtime..." -ForegroundColor Cyan
    if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
    Copy-Item (Join-Path $buildDir "FlowAlbum.exe") -Destination $stageDir

    windeployqt --release --qmldir qml --no-translations --no-system-d3d-compiler (Join-Path $stageDir "FlowAlbum.exe")

    foreach ($dll in @("libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll")) {
        $src = Join-Path "D:\Qt\Tools\mingw1310_64\bin" $dll
        if ((Test-Path $src) -and !(Test-Path (Join-Path $stageDir $dll))) {
            Copy-Item $src -Destination $stageDir
        }
    }
    $d3d = Join-Path $buildDir "D3Dcompiler_47.dll"
    if ((Test-Path $d3d) -and !(Test-Path (Join-Path $stageDir "D3Dcompiler_47.dll"))) {
        Copy-Item $d3d -Destination $stageDir
    }
    Get-ChildItem (Join-Path $stageDir "sqldrivers") -Exclude "qsqlite.dll" -ErrorAction SilentlyContinue | Remove-Item -Force

    Write-Host "[3/4] Compiling Inno Setup installer..." -ForegroundColor Cyan
    $iscc = @(
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
        "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
        "C:\Program Files\Inno Setup 6\ISCC.exe"
    ) | Where-Object { Test-Path $_ } | Select-Object -First 1

    if (-not $iscc) {
        throw "Inno Setup 6 (ISCC.exe) not found. Install via: winget install JRSoftware.InnoSetup"
    }

    & $iscc $issPath
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC.exe exited with code $LASTEXITCODE"
    }

    Write-Host "[4/4] Cleaning temporary staging directory..." -ForegroundColor Cyan
    Remove-Item (Join-Path $repoRoot "build\dist_stage") -Recurse -Force -ErrorAction SilentlyContinue

    Get-ChildItem (Join-Path $repoRoot "build\FlowAlbum-Setup-*.exe") | Select-Object FullName, @{N="SizeMB";E={[math]::Round($_.Length/1MB,2)}}
} finally {
    Pop-Location
}
