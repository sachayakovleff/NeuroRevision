# The application prepends all variables as quoted literals, then launches
# this trusted, embedded script in a separate PowerShell process.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$success = $false
$log = Join-Path $work 'update.log'
$dir = Split-Path -Parent $app

# Portable updates replace only files listed in the product manifests.
# Never delete the containing directory or user-created files.
function Relative-File([string]$name) {
    if ($name -notmatch '^[A-Za-z0-9_./ -]+$' -or
        $name.StartsWith('/') -or @($name -split '/' | Where-Object { $_ -in @('', '.', '..') }).Count -gt 0) {
        throw "Unsafe package file name: $name"
    }
    $parts = $name -split '/'
    $cursor = $dir
    foreach ($part in $parts) {
        $cursor = Join-Path $cursor $part
        if (Test-Path -LiteralPath $cursor) {
            $item = Get-Item -LiteralPath $cursor -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "A package file path is a reparse point: $cursor"
            }
        }
    }
    return $cursor
}
function Ensure-Parent([string]$path) {
    $parent = Split-Path -Parent $path
    if (!(Test-Path -LiteralPath $parent -PathType Container)) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
}
function Portable-Update {
    $extract = Join-Path $work 'new'
    $backup = Join-Path $work 'backup'
    New-Item -ItemType Directory -Force -Path $extract,$backup | Out-Null
    Expand-Archive -LiteralPath $package -DestinationPath $extract
    $manifestName = 'neurorevision-files.txt'
    $newManifest = Join-Path $extract $manifestName
    foreach ($required in @('NeuroRevision.exe','neurorevision-portable.txt',$manifestName,'Qt6Core.dll','Qt6Network.dll','platforms\qwindows.dll','sqldrivers\qsqlite.dll')) {
        if (!(Test-Path -LiteralPath (Join-Path $extract $required) -PathType Leaf)) { throw "Invalid portable package: $required" }
    }
    $oldFiles = @(Get-Content -LiteralPath (Join-Path $dir $manifestName))
    $newFiles = @(Get-Content -LiteralPath $newManifest)
    $affected = @($oldFiles + $newFiles | Sort-Object -Unique)
    if ($affected.Count -gt 3000 -or $newFiles.Count -lt 7) { throw 'Invalid portable manifest.' }
    $existed = @{}
    # Stage a full backup of managed files before changing any of them.
    foreach ($name in $affected) {
        $dest = Relative-File $name
        if (Test-Path -LiteralPath $dest) {
            if (!(Test-Path -LiteralPath $dest -PathType Leaf)) { throw "Expected a file, not a directory: $dest" }
            # Do not silently overwrite an unrelated file not owned by the old package.
            if ($oldFiles -notcontains $name) { throw "New package file collides with an unrelated file: $dest" }
            $saved = Join-Path $backup $name
            Ensure-Parent $saved
            Copy-Item -LiteralPath $dest -Destination $saved
            $existed[$name] = $true
        }
        if ($newFiles -contains $name) {
            if (!(Test-Path -LiteralPath (Join-Path $extract $name) -PathType Leaf)) {
                throw "Missing file in update: $name"
            }
        }
    }
    $changed = New-Object 'System.Collections.Generic.List[string]'
    try {
        foreach ($name in $affected) {
            $dest = Relative-File $name
            $changed.Add($name)
            if ($newFiles -contains $name) {
                Ensure-Parent $dest
                Copy-Item -LiteralPath (Join-Path $extract $name) -Destination $dest -Force
            } elseif ($existed.ContainsKey($name)) {
                Remove-Item -LiteralPath $dest -Force
            }
        }
    } catch {
        # Restore only files that may have been modified.
        foreach ($name in $changed) {
            try {
                $dest = Relative-File $name
                if ($existed.ContainsKey($name)) {
                    Copy-Item -LiteralPath (Join-Path $backup $name) -Destination $dest -Force
                } elseif (Test-Path -LiteralPath $dest -PathType Leaf) {
                    Remove-Item -LiteralPath $dest -Force
                }
            } catch { Add-Content -LiteralPath $log -Value "Rollback error for ${name}: $_" }
        }
        throw
    }
}

try {
    if ((Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expected) {
        throw 'Package hash changed after download.'
    }
    $parentProcess = Get-Process -Id $appPid -ErrorAction SilentlyContinue
    if ($parentProcess) {
        Wait-Process -InputObject $parentProcess -Timeout 45 -ErrorAction Stop
    }
    if ($mode -eq 'installed') {
        # The existing per-user Inno Setup installation identity is preserved.
        $arguments = @('/SP-', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART',
            '/NORESTARTAPPLICATIONS', '/NOCLOSEAPPLICATIONS', '/RESTARTEXITCODE=10',
            ('/DIR="' + $dir + '"'), ('/LOG="' + $log + '"'))
        $process = Start-Process -FilePath $package -ArgumentList $arguments -Wait -PassThru
        if ($process.ExitCode -ne 0) { throw "Installer exit code: $($process.ExitCode)" }
    } elseif ($mode -eq 'portable') {
        Portable-Update
    } else { throw 'Unknown installation mode.' }
    $success = $true
} catch {
    Add-Content -LiteralPath $log -Value ("Update failed: " + $_.Exception.Message)
}
try {
    $argsToApp = @('--skip-update')
    if (!$success) { $argsToApp += '--update-failed' }
    if (Test-Path -LiteralPath $app -PathType Leaf) {
        Start-Process -FilePath $app -WorkingDirectory $dir -ArgumentList $argsToApp
    }
} catch { Add-Content -LiteralPath $log -Value "Restart failed: $_"; $success = $false }
if ($success) {
    Set-Location -LiteralPath ([IO.Path]::GetTempPath())
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
