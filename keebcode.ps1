# Launch from the project to use as KeebCode's workspace.
$ErrorActionPreference = 'Stop'
$workspace = (Get-Item -LiteralPath (Get-Location).ProviderPath).FullName
if ($workspace -eq [IO.Path]::GetPathRoot($workspace) -or $workspace -eq $HOME) {
    throw 'Choose a project folder, not a drive root or home directory.'
}
$source = Join-Path $PSScriptRoot '.keebcode'
$config = Join-Path $source 'config'
foreach ($file in 'models.toml', 'settings.toml') {
    if (-not (Test-Path -LiteralPath (Join-Path $config $file) -PathType Leaf)) {
        throw "Missing $file in $config"
    }
}

$mode = 'container'
$launchArgs = @($args)
if ($launchArgs.Count -and $launchArgs[0] -in @('--container', '--windows')) {
    $mode = $launchArgs[0].Substring(2)
    $launchArgs = @($launchArgs | Select-Object -Skip 1)
}
$remote = $false
if ($launchArgs.Count -and $launchArgs[0] -eq '--remote') {
    $remote = $true
    $launchArgs = @($launchArgs | Select-Object -Skip 1)
}
if ($launchArgs.Count -gt 1 -or ($launchArgs.Count -eq 1 -and
    $launchArgs[0] -notin @('--probe', '--smoke', '--version')) -or
    ($remote -and $launchArgs.Count)) {
    throw 'Usage: keebcode.ps1 [--container | --windows] [--remote | --probe | --smoke | --version]'
}

if ($mode -eq 'windows') {
    $destination = Join-Path $env:USERPROFILE '.keebcode'
    $nativeConfig = Join-Path $destination 'config'
    New-Item -ItemType Directory -Path $nativeConfig -Force | Out-Null
    foreach ($file in 'models.toml', 'settings.toml', 'SYSTEM.md') {
        $from = Join-Path $config $file
        $target = Join-Path $nativeConfig $file
        if ((Test-Path -LiteralPath $target) -and
            ((Get-Item -LiteralPath $target -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Cannot replace linked config item: $target"
        }
        if ($file -eq 'SYSTEM.md' -and -not (Test-Path -LiteralPath $from)) {
            # An absent optional prompt must not leave a previous launch's prompt active.
            if (Test-Path -LiteralPath $target -PathType Leaf) { Remove-Item -LiteralPath $target -Force }
            continue
        }
        if (-not (Test-Path -LiteralPath $from -PathType Leaf) -or
            ((Get-Item -LiteralPath $from -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Expected a regular config file: $from"
        }
        Copy-Item -LiteralPath $from -Destination $target -Force
    }
    $skillSource = Join-Path $source 'skills'
    $nativeSkills = Join-Path $destination 'skills'
    if (-not (Test-Path -LiteralPath $skillSource -PathType Container)) {
        throw "Missing skills folder in $source"
    }
    New-Item -ItemType Directory -Path $nativeSkills -Force | Out-Null
    foreach ($root in $skillSource, $nativeSkills) {
        if ((Get-Item -LiteralPath $root -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Cannot synchronize linked skills folder: $root"
        }
        foreach ($item in Get-ChildItem -LiteralPath $root -Recurse -Force) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Cannot synchronize linked skills item: $($item.FullName)"
            }
        }
    }
    $nativeSkillsPrefix = [IO.Path]::GetFullPath($nativeSkills).TrimEnd('\', '/') + '\'
    $sourceSkills = @{}
    foreach ($item in Get-ChildItem -LiteralPath $skillSource -File -Recurse -Force) {
        $relative = $item.FullName.Substring($skillSource.Length).TrimStart('\', '/')
        $sourceSkills[$relative] = $true
        $target = Join-Path $nativeSkills $relative
        if (-not [IO.Path]::GetFullPath($target).StartsWith(
            $nativeSkillsPrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Skill target outside ${nativeSkills}: $target"
        }
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $item.FullName -Destination $target -Force
    }
    foreach ($item in Get-ChildItem -LiteralPath $nativeSkills -File -Recurse -Force) {
        $relative = $item.FullName.Substring($nativeSkills.Length).TrimStart('\', '/')
        if ($sourceSkills.ContainsKey($relative)) { continue }
        if (-not [IO.Path]::GetFullPath($item.FullName).StartsWith(
            $nativeSkillsPrefix, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Skill item outside ${nativeSkills}: $($item.FullName)"
        }
        Remove-Item -LiteralPath $item.FullName -Force
    }
    # History is seeded only when absent; existing records are retained.
    foreach ($folder in 'history') {
        $from = Join-Path $source $folder
        $to = Join-Path $destination $folder
        New-Item -ItemType Directory -Path $to -Force | Out-Null
        if (-not (Test-Path -LiteralPath $from -PathType Container)) { continue }
        foreach ($item in Get-ChildItem -LiteralPath $from -File -Recurse -Force) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Cannot copy linked config item: $($item.FullName)"
            }
            $relative = $item.FullName.Substring($source.Length).TrimStart('\', '/')
            $target = Join-Path $destination $relative
            if (Test-Path -LiteralPath $target) { continue }
            New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
            Copy-Item -LiteralPath $item.FullName -Destination $target
        }
    }
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'scripts\build-windows.ps1')
    if ($LASTEXITCODE -ne 0) { throw 'Build KeebCode for Windows failed.' }
    $binary = Join-Path $PSScriptRoot 'bin\keebcode.exe'
    $before = $env:KEEBCODE_REMOTE
    $code = 1
    try {
        if ($remote) {
            $env:KEEBCODE_REMOTE = '1'
            Write-Host 'Remote on port 8081. Open http://<this-PC-LAN-IP>:8081/remote. Use /remote to turn off.'
        }
        & $binary @launchArgs
        $code = $LASTEXITCODE
    } finally {
        if ($null -eq $before) { Remove-Item Env:KEEBCODE_REMOTE -ErrorAction SilentlyContinue }
        else { $env:KEEBCODE_REMOTE = $before }
    }
    exit $code
}

function Test-KeebImage([string] $Reference) {
    $found = docker image ls --quiet --filter "reference=$Reference"
    if ($LASTEXITCODE -ne 0) { throw 'Cannot query the local Docker image store.' }
    return [bool]$found
}
if (-not (Test-KeebImage 'keebcode:dev')) {
    docker compose --project-directory $PSScriptRoot --file (Join-Path $PSScriptRoot 'compose.yml') build keebcode
    if ($LASTEXITCODE -ne 0) { throw 'Build KeebCode or load a keebcode:dev image before launching.' }
}
$remoteArgs = @()
if ($remote) {
    $remoteArgs = @('--publish', '0.0.0.0:8081:8081', '--env', 'KEEBCODE_REMOTE=1')
    Write-Host 'Remote on port 8081. Open http://<this-PC-LAN-IP>:8081/remote. Use /remote to turn off.'
}
$terminal = @()
if ([IO.Path]::DirectorySeparatorChar -eq '\' -and $env:WT_SESSION -and $launchArgs.Count -eq 0) {
    $terminal = @('--env', 'KEEBCODE_WIN32_INPUT=1')
}
$projectName = (Split-Path -Leaf $workspace).ToLowerInvariant() -creplace '[^a-z0-9._-]+', '_'
if ($projectName -eq '' -or $projectName -eq '.' -or $projectName -eq '..') { $projectName = 'project' }
$target = "/projects/$projectName"
$mount = @('--volume', "${workspace}:${target}", '--workdir', $target)
docker compose --project-directory $PSScriptRoot --file (Join-Path $PSScriptRoot 'compose.yml') run --pull never @terminal @remoteArgs @mount --rm keebcode @launchArgs
exit $LASTEXITCODE
