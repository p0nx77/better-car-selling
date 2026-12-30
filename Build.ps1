$ErrorActionPreference = 'Stop'
$project = $PSScriptRoot
$sdk = Join-Path $project 'third-party\vise'
$build = Join-Path $project 'build'
$release = Join-Path $project 'release'
New-Item -ItemType Directory -Force -Path $build,$release | Out-Null
$plugin = Join-Path $build 'Better car selling.asi'
& (Join-Path $project 'tools\Build-ViseAsi.cmd') (Join-Path $project 'src\plugin.cpp') $plugin $build $sdk (Join-Path $project 'src\Better car selling.rc')
if ($LASTEXITCODE -ne 0) { throw "ASI build failed ($LASTEXITCODE)." }

$stage = Join-Path $build 'package'
$pluginDirectory = Join-Path $stage 'plugins'
New-Item -ItemType Directory -Force -Path $pluginDirectory | Out-Null
Copy-Item -LiteralPath $plugin -Destination $pluginDirectory -Force
Copy-Item -LiteralPath (Join-Path $project 'Better car selling.ini') -Destination $pluginDirectory -Force
Copy-Item -LiteralPath (Join-Path $project 'README.txt') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $sdk 'LICENSE') -Destination (Join-Path $stage 'VISE-SDK-LICENSE.txt') -Force
$archive = Join-Path $release 'Better car selling-1.4.3.zip'
Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $archive -Force
Write-Output $archive
