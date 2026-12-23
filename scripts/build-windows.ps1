# Run in a child PowerShell so Visual Studio's build environment does not alter the caller.
$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repository '.build\windows'
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere)) { throw 'Install Visual Studio C++ build tools for --windows.' }
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$instance = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property instanceId
if (-not $installation -or -not $instance) { throw 'Visual Studio C++ build tools are missing.' }
$module = Join-Path $installation 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll'
$cmake = Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninja = Join-Path $installation 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
foreach ($item in $module, $cmake, $ninja) {
    if (-not (Test-Path -LiteralPath $item -PathType Leaf)) { throw "Missing Visual Studio build tool: $item" }
}
Import-Module $module
Enter-VsDevShell -VsInstanceId $instance -SkipAutomaticLocation -Arch amd64 -HostArch amd64 | Out-Null
& $cmake -S $repository -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF "-DCMAKE_MAKE_PROGRAM=$ninja"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake --build $build --target keebcode --parallel 4
exit $LASTEXITCODE
