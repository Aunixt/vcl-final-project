# Package only the known Release executable, sample meshes and user guide.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build'
$exe = Join-Path $build 'mingw/x86_64/release/pd_viewer.exe'
$dest = Join-Path $build 'D5-Viewer-Win64.zip'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Build pd_viewer in Release mode first' }
$folder = Join-Path $build ('package-' + [guid]::NewGuid().ToString('N'))
$models = Join-Path $folder 'assets/meshes'
New-Item -ItemType Directory -Path $models -Force | Out-Null
Copy-Item -LiteralPath $exe -Destination $folder
Copy-Item -LiteralPath (Join-Path $root 'docs/quickstart.txt') -Destination $folder
foreach ($name in 'arch.mesh','bellows.mesh','gear.mesh','beam.obj') {
    Copy-Item -LiteralPath (Join-Path $root "assets/meshes/$name") -Destination $models
}
Compress-Archive -Path (Join-Path $folder '*') -DestinationPath $dest -Force
Write-Output $dest
