param(
  [Parameter(Mandatory = $true)][string]$Project,
  [string]$Configuration = 'Development'
)

# Installs this package from source into a project the way the editor's Package Manager does for a local source
# (Use Local Source / Add Local Package): <project>/Plugins/<id>/<version> with the manifest, bundle, binaries, assets
# and localization, a PackageSource.txt pointing back here, and an entry in <project>/Editor/Packages.ddl.
# Build the package first (plasmabuild build RigLogicPlugin, EditorPluginRigLogic).

$PSNativeCommandUseErrorActionPreference = $false
$ErrorActionPreference = 'Stop'

$package = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$manifest = Get-Content -Raw -LiteralPath (Join-Path $package 'Package.plPackage')
$id = [regex]::Match($manifest, '%Id\{"([^"]+)"\}').Groups[1].Value
$version = [regex]::Match($manifest, '%Version\{"([^"]+)"\}').Groups[1].Value
if (-not $id -or -not $version) { throw 'Package.plPackage has no %Id or %Version.' }

$bin = "Bin/Windows_x64_$Configuration"
if (-not (Test-Path -LiteralPath (Join-Path $package $bin))) { throw "No binaries at $bin. Build the package first." }

$target = Join-Path $Project "Plugins/$id/$version"
if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
New-Item -ItemType Directory -Force -Path $target | Out-Null

Copy-Item -LiteralPath (Join-Path $package 'Package.plPackage') -Destination $target
Get-ChildItem -LiteralPath $package -Filter '*.plPluginBundle' | Copy-Item -Destination $target
foreach ($dir in 'Assets', 'Localization', 'EditorIcons', 'Branding') {
  $src = Join-Path $package $dir
  if (Test-Path -LiteralPath $src) { Copy-Item -LiteralPath $src -Destination $target -Recurse }
}

New-Item -ItemType Directory -Force -Path (Join-Path $target $bin) | Out-Null
Get-ChildItem -LiteralPath (Join-Path $package $bin) -File | Where-Object { $_.Extension -in '.dll', '.lib', '.pdb' } |
  Copy-Item -Destination (Join-Path $target $bin)

# the engine's DDL reader rejects a byte order mark, which Windows PowerShell's utf8 encoding writes
$utf8 = New-Object System.Text.UTF8Encoding $false
[IO.File]::WriteAllText((Join-Path $target 'PackageSource.txt'), $package, $utf8)

# the project's package list
$list = Join-Path $Project 'Editor/Packages.ddl'
New-Item -ItemType Directory -Force -Path (Split-Path $list) | Out-Null
$text = if (Test-Path -LiteralPath $list) { [IO.File]::ReadAllText($list).TrimStart([char]0xFEFF) } else { '' }
if ($text -notmatch [regex]::Escape("%Id{`"$id`"}")) {
  $text += "Package`n{`n`tstring %Id{`"$id`"}`n`tstring %Version{`"$version`"}`n}`n"
}
[IO.File]::WriteAllText($list, $text, $utf8)

Write-Output "Installed $id@$version into $target"
