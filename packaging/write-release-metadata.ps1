param(
    [string]$Repository = "choomploow-byte/snake",
    [string]$OutputPath = "",
    [switch]$CopyVsixToReleases
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$version = (Get-Content -Raw (Join-Path $repoRoot "VERSION")).Trim()
$releaseDir = Join-Path $repoRoot "releases"
$installerName = "Snake-Setup-$version-Windows-x64.exe"
$vsixName = "snake-language-$version.vsix"
$installerPath = Join-Path $releaseDir $installerName
$sourceVsixPath = Join-Path $repoRoot "tools\vscode-snake\$vsixName"
$releaseVsixPath = Join-Path $releaseDir $vsixName

if (-not (Test-Path -LiteralPath $installerPath)) {
    throw "Missing installer asset: $installerPath"
}
if (-not (Test-Path -LiteralPath $sourceVsixPath)) {
    & powershell -ExecutionPolicy Bypass -File (Join-Path $repoRoot "tools\vscode-snake\package-vsix.ps1") | Out-Host
}
if (-not (Test-Path -LiteralPath $sourceVsixPath)) {
    throw "Missing VSIX asset: $sourceVsixPath"
}

New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null
if ($CopyVsixToReleases -or -not (Test-Path -LiteralPath $releaseVsixPath)) {
    Copy-Item -LiteralPath $sourceVsixPath -Destination $releaseVsixPath -Force
}

$installerHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $installerPath).Hash.ToLowerInvariant()
$vsixHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $releaseVsixPath).Hash.ToLowerInvariant()
$tag = "v$version"
$baseUrl = "https://github.com/$Repository/releases/download/$tag"

$metadata = @"
format=snake-release-v1
version=$version
platform=Windows
architecture=x64
installer_url=$baseUrl/$installerName
installer_sha256=$installerHash
vsix_url=$baseUrl/$vsixName
vsix_sha256=$vsixHash
release_notes_url=https://github.com/$Repository/releases/tag/$tag
"@

if (-not $OutputPath) {
    $OutputPath = Join-Path $repoRoot "updater\latest-windows-x64.metadata"
}

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutputPath) | Out-Null
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText($OutputPath, $metadata + [Environment]::NewLine, $utf8NoBom)
Write-Host "Wrote $OutputPath"
Write-Host "Installer SHA-256: $installerHash"
Write-Host "VSIX SHA-256: $vsixHash"
