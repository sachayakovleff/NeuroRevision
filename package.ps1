<#
.SYNOPSIS
Build a self-contained Release ZIP on Windows (Qt MinGW x64).
Add -Installer to also build a per-user Inno Setup installer.
This script does NOT install anything on the end user's computer.
#>
[CmdletBinding()]
param(
    [string]$QtRoot,
    [string]$MinGWRoot,
    [switch]$Installer,
    [string]$ISCCPath,
    [switch]$SkipSmokeTest
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = $PSScriptRoot
$cmakeText = Get-Content -LiteralPath (Join-Path $root 'CMakeLists.txt') -Raw
$versionMatch = [regex]::Match($cmakeText, 'project\(NeuroRevision\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)')
if (-not $versionMatch.Success) {
    throw 'Cannot find the release version in CMakeLists.txt.'
}
$version = $versionMatch.Groups[1].Value

function Invoke-Native {
    param([string]$File, [string[]]$Arguments)
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$File failed (exit code $LASTEXITCODE)." }
}
function Require-File {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Required file not found: $Path" }
}
function Save-Hash {
    param([string]$Path)
    $hash = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    $name = [IO.Path]::GetFileName($Path)
    [IO.File]::WriteAllText("$Path.sha256", "$hash  $name`n", [Text.Encoding]::ASCII)
}

if (-not $QtRoot) {
    foreach ($candidate in @($env:QT_ROOT_DIR, $env:QTDIR, 'C:\Qt\6.12.1\mingw_64')) {
        if ($candidate -and (Test-Path -LiteralPath (Join-Path $candidate 'bin\windeployqt.exe'))) {
            $QtRoot = $candidate
            break
        }
    }
}
if (-not $QtRoot -and (Test-Path -LiteralPath 'C:\Qt')) {
    $kits = @(Get-ChildItem -LiteralPath 'C:\Qt' -Directory | Where-Object {
        $_.Name -match '^\d+\.\d+\.\d+$' -and (Test-Path -LiteralPath (Join-Path $_.FullName 'mingw_64\bin\windeployqt.exe'))
    } | Sort-Object { [version]$_.Name } -Descending)
    if ($kits.Count -gt 0) { $QtRoot = Join-Path $kits[0].FullName 'mingw_64' }
}
if (-not $QtRoot) { throw 'Qt MinGW kit not found. Run again with -QtRoot "C:\Qt\6.12.1\mingw_64".' }
$QtRoot = (Resolve-Path -LiteralPath $QtRoot).Path
$qtBin = Join-Path $QtRoot 'bin'
$windeploy = Join-Path $qtBin 'windeployqt.exe'
$qmake = Join-Path $qtBin 'qmake.exe'
Require-File $windeploy
Require-File $qmake
Require-File (Join-Path $QtRoot 'lib\cmake\Qt6\Qt6Config.cmake')
$spec = (& $qmake -query QMAKE_XSPEC | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $spec -notmatch 'g\+\+') { throw "This Windows script requires a Qt MinGW kit, not '$spec'." }
$qtVersion = (& $qmake -query QT_VERSION | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $qtVersion -notmatch '^6\.') { throw 'Cannot determine Qt 6 version.' }

if (-not $MinGWRoot) {
    $qtTools = Join-Path (Split-Path (Split-Path $QtRoot -Parent) -Parent) 'Tools'
    # Known pairing for the project owner's installed kit.
    if ($qtVersion -eq '6.12.1' -and (Test-Path -LiteralPath (Join-Path $qtTools 'mingw1510_64\bin\g++.exe'))) {
        $MinGWRoot = Join-Path $qtTools 'mingw1510_64'
    } elseif (Test-Path -LiteralPath $qtTools) {
        $compilers = @(Get-ChildItem -LiteralPath $qtTools -Directory | Where-Object {
            $_.Name -match '^mingw\d+_64$' -and (Test-Path -LiteralPath (Join-Path $_.FullName 'bin\g++.exe'))
        })
        if ($compilers.Count -eq 1) { $MinGWRoot = $compilers[0].FullName }
    }
}
if (-not $MinGWRoot) { throw 'Select the MinGW compiler matching your Qt kit with -MinGWRoot "C:\Qt\Tools\mingw1510_64".' }
$MinGWRoot = (Resolve-Path -LiteralPath $MinGWRoot).Path
$compilerBin = Join-Path $MinGWRoot 'bin'
$cxx = Join-Path $compilerBin 'g++.exe'
$make = Join-Path $compilerBin 'mingw32-make.exe'
Require-File $cxx
Require-File $make
$machine = (& $cxx -dumpmachine | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $machine -notmatch '^x86_64.*mingw') { throw "Unsupported compiler architecture: $machine" }

$cmakeCommand = Get-Command cmake.exe -ErrorAction SilentlyContinue
if ($cmakeCommand) { $cmake = $cmakeCommand.Source }
else { $cmake = 'C:\Qt\Tools\CMake_64\bin\cmake.exe' }
Require-File $cmake

if ($Installer) {
    if (-not $ISCCPath) {
        $iscc = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        if ($iscc) { $ISCCPath = $iscc.Source }
    }
    if (-not $ISCCPath) {
        foreach ($candidate in @(
            "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
            "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
            "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
        )) {
            if (Test-Path -LiteralPath $candidate -PathType Leaf) { $ISCCPath = $candidate; break }
        }
    }
    if (-not $ISCCPath) { throw 'Install Inno Setup 6.3+ on the build PC or use -ISCCPath. Omit -Installer to generate only the portable ZIP.' }
    $ISCCPath = (Resolve-Path -LiteralPath $ISCCPath).Path
    Require-File $ISCCPath
}

$dist = Join-Path $root 'dist'
$build = Join-Path $root 'build-dist\windows-x64'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
$stage = Join-Path $dist ('.stage-win-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
$baseName = "NeuroRevision-$version-windows-x64"
$zip = Join-Path $dist "$baseName.zip"
$oldPath = $env:Path
try {
    $env:Path = "$compilerBin;$qtBin;$oldPath"
    Write-Host "Qt $qtVersion ($QtRoot)"
    Write-Host "MinGW $MinGWRoot"
    Invoke-Native -File $cmake -Arguments @(
        '--fresh', '-S', $root, '-B', $build, '-G', 'MinGW Makefiles',
        "-DCMAKE_PREFIX_PATH=$QtRoot", "-DCMAKE_CXX_COMPILER=$cxx",
        "-DNEUROREVISION_UPDATE_REPOSITORY=$env:NEUROREVISION_UPDATE_REPOSITORY",
        "-DCMAKE_MAKE_PROGRAM=$make", '-DCMAKE_BUILD_TYPE=Release'
    )
    Invoke-Native -File $cmake -Arguments @('--build', $build, '--config', 'Release', '--parallel')
    $builtExe = Join-Path $build 'NeuroRevision.exe'
    Require-File $builtExe
    $exe = Join-Path $stage 'NeuroRevision.exe'
    Copy-Item -LiteralPath $builtExe -Destination $exe
    Invoke-Native -File $windeploy -Arguments @('--release', '--dir', $stage, '--plugindir', $stage, $exe)
    # App-local runtime, also when a deployment tool omits a MinGW DLL.
    foreach ($dll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
        $from = Join-Path $compilerBin $dll
        $to = Join-Path $stage $dll
        if (Test-Path -LiteralPath $from -PathType Leaf) {
            Copy-Item -LiteralPath $from -Destination $to -Force
        }
    }
    foreach ($required in @('Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Sql.dll', 'Qt6Network.dll', 'tls\qschannelbackend.dll',
        'platforms\qwindows.dll', 'sqldrivers\qsqlite.dll', 'imageformats\qjpeg.dll')) {
        Require-File (Join-Path $stage $required)
    }
    # Keep Qt searching for the plugins beside the executable.
    [IO.File]::WriteAllText((Join-Path $stage 'qt.conf'), "[Paths]`nPrefix=.`nPlugins=.`n", [Text.Encoding]::ASCII)
    Copy-Item -LiteralPath (Join-Path $root 'packaging\THIRD_PARTY_NOTICES.txt') -Destination $stage
    [IO.File]::WriteAllText((Join-Path $stage 'qt-version.txt'), "Qt $qtVersion`n", [Text.Encoding]::ASCII)
    $licenseDir = Join-Path $QtRoot 'LICENSES'
    if (Test-Path -LiteralPath $licenseDir -PathType Container) {
        Copy-Item -LiteralPath $licenseDir -Destination (Join-Path $stage 'Qt-LICENSES') -Recurse
    }

    [IO.File]::WriteAllText((Join-Path $stage 'neurorevision-portable.txt'), "NeuroRevision portable v1`n", [Text.Encoding]::ASCII)
    $managed = @(Get-ChildItem -LiteralPath $stage -Recurse -File | ForEach-Object {
        $_.FullName.Substring($stage.Length + 1).Replace('\','/')
    })
    $managed += 'neurorevision-files.txt'
    [IO.File]::WriteAllLines((Join-Path $stage 'neurorevision-files.txt'), [string[]]$managed, ([Text.UTF8Encoding]::new($false)))

    if (-not $SkipSmokeTest) {
        Write-Host 'Checking the deployed EXE without Qt/MinGW on PATH...'
        $clean = @('Path','QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QT_QPA_PLATFORM','QML2_IMPORT_PATH','QML_IMPORT_PATH','QT_DEBUG_PLUGINS')
        $saved = @{}
        try {
            foreach ($key in $clean) {
                $saved[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
                [Environment]::SetEnvironmentVariable($key, $null, 'Process')
            }
            $env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
            $process = Start-Process -FilePath $exe -WorkingDirectory $stage -ArgumentList '--check-installation' -PassThru
            if (-not $process.WaitForExit(30000)) {
                $process.Kill()
                throw 'Deployment smoke test did not finish in 30 seconds.'
            }
            if ($process.ExitCode -ne 0) { throw "Deployment smoke test failed: $($process.ExitCode)." }
        } finally {
            foreach ($key in $clean) {
                if ($saved.ContainsKey($key)) { [Environment]::SetEnvironmentVariable($key, $saved[$key], 'Process') }
            }
        }
    } else { Write-Warning 'Runtime smoke test skipped. Test the ZIP on a clean Windows PC before sharing.' }

    # Generate only the program package, never the user's database.
    # Place the temporary ZIP outside the stage to avoid including itself.
    $temporaryZip = Join-Path $dist ('.partial-' + [Guid]::NewGuid().ToString('N') + '.zip')
    try {
        Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $temporaryZip -CompressionLevel Optimal
        Move-Item -LiteralPath $temporaryZip -Destination $zip -Force
    } finally {
        if (Test-Path -LiteralPath $temporaryZip) { Remove-Item -LiteralPath $temporaryZip -Force }
    }
    Save-Hash $zip
    Write-Host "Portable ZIP: $zip"
    if ($Installer) {
        Invoke-Native -File $ISCCPath -Arguments @(
            "/DAppVersion=$version", "/DStageDir=$stage", "/DOutputDir=$dist",
            (Join-Path $root 'packaging\NeuroRevision.iss')
        )
        $setup = Join-Path $dist "$baseName-Setup.exe"
        Require-File $setup
        Save-Hash $setup
        Write-Host "Installer: $setup"
    }
} finally {
    $env:Path = $oldPath
    # Delete only the uniquely named temporary staging directory.
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}
