# FlowAlbum Windows One-Click Installer Packaging Script
# Usage: pwsh -File scripts/package_installer.ps1 [-QtDir "C:\Qt\6.8.3\mingw_64"] [-MinGwBin "C:\Qt\Tools\mingw1310_64\bin"]

param(
    [string]$QtDir = $env:QT6_DIR,
    [string]$MinGwBin = $env:MINGW_BIN
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $repoRoot "build\mingw-release"
$stageDir = Join-Path $repoRoot "build\dist_stage\FlowAlbum"
$issPath  = Join-Path $repoRoot "installer\FlowAlbum.iss"

# Auto-discover Qt 6 MinGW & GCC toolchain if not explicitly supplied via parameters / env vars
if (-not $QtDir) {
    $QtDir = @(
        "C:\Qt\6.8.3\mingw_64",
        "D:\Qt\6.8.3\mingw_64"
    ) + (Get-ChildItem -Path "C:\Qt\6.*\mingw_64", "D:\Qt\6.*\mingw_64" -Directory -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object { $_.FullName }) |
        Where-Object { $_ -and (Test-Path (Join-Path $_ "bin\windeployqt.exe")) } |
        Select-Object -First 1
}
if (-not $MinGwBin) {
    $MinGwBin = @(
        "C:\Qt\Tools\mingw1310_64\bin",
        "D:\Qt\Tools\mingw1310_64\bin"
    ) + (Get-ChildItem -Path "C:\Qt\Tools\mingw*\bin", "D:\Qt\Tools\mingw*\bin" -Directory -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object { $_.FullName }) |
        Where-Object { $_ -and (Test-Path (Join-Path $_ "g++.exe")) } |
        Select-Object -First 1
}

if ($MinGwBin -and (Test-Path $MinGwBin)) {
    $env:PATH = "$MinGwBin;" + $env:PATH
}
if ($QtDir -and (Test-Path (Join-Path $QtDir "bin"))) {
    $env:PATH = "$(Join-Path $QtDir 'bin');" + $env:PATH
    $env:CMAKE_PREFIX_PATH = $QtDir
}

Push-Location $repoRoot
try {
    Write-Host "[1/4] Building Release binary..." -ForegroundColor Cyan
    cmake --build --preset mingw-release -j

    Write-Host "[2/4] Staging self-contained Qt runtime..." -ForegroundColor Cyan
    if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
    Copy-Item (Join-Path $buildDir "FlowAlbum.exe") -Destination $stageDir

    windeployqt --release --qmldir qml --no-translations --no-system-d3d-compiler (Join-Path $stageDir "FlowAlbum.exe")

    if ($MinGwBin) {
        foreach ($dll in @("libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll")) {
            $src = Join-Path $MinGwBin $dll
            if ((Test-Path $src) -and !(Test-Path (Join-Path $stageDir $dll))) {
                Copy-Item $src -Destination $stageDir
            }
        }
    }
    # Bundle in-process FFmpeg audio-only runtime DLLs (universal format decoding, zero CLI spawn)
    foreach ($pattern in @("avcodec-*.dll", "avformat-*.dll", "swresample-*.dll", "avutil-*.dll")) {
        Get-ChildItem (Join-Path $buildDir $pattern) -ErrorAction SilentlyContinue | ForEach-Object {
            Copy-Item $_.FullName -Destination $stageDir -Force
        }
    }
    $d3d = Join-Path $buildDir "D3Dcompiler_47.dll"
    if ((Test-Path $d3d) -and !(Test-Path (Join-Path $stageDir "D3Dcompiler_47.dll"))) {
        Copy-Item $d3d -Destination $stageDir
    }
    Get-ChildItem (Join-Path $stageDir "sqldrivers") -Exclude "qsqlite.dll" -ErrorAction SilentlyContinue | Remove-Item -Force

    # Verify standalone zero-PATH launchability before building installer
    Write-Host "[2.5/4] Verifying standalone clean-PATH launch..." -ForegroundColor Cyan
    $oldPath = $env:PATH
    try {
        $env:PATH = "C:\Windows\System32;C:\Windows"
        $probeDir = Join-Path $env:TEMP "FlowAlbum_StageProbe"
        New-Item -ItemType Directory -Force -Path $probeDir | Out-Null
        $proc = Start-Process -FilePath (Join-Path $stageDir "FlowAlbum.exe") -ArgumentList @("--data-dir", $probeDir) -PassThru
        Start-Sleep -Milliseconds 1800
        if ($proc.HasExited) {
            throw "Standalone staged FlowAlbum.exe exited prematurely with code $($proc.ExitCode)"
        }
        $proc.CloseMainWindow() | Out-Null
        Start-Sleep -Milliseconds 600
        if (!$proc.HasExited) { $proc.Kill() }
        Remove-Item $probeDir -Recurse -Force -ErrorAction SilentlyContinue
    } finally {
        $env:PATH = $oldPath
    }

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
